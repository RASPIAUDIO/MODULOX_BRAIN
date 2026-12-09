"""Measure the current ModuloX patch through its serial protocol (pyserial)."""

import argparse
import json
import statistics
import time

import serial


def request(port, command, *, json_body=False):
    port.write(f"{command}\n".encode("ascii"))
    line = port.readline().strip()
    if not line.startswith(b"OK "):
        detail = line.decode(errors="replace") if line else "no reply"
        raise RuntimeError(f"{port.port}, {command}: {detail}")
    if not json_body:
        if line != b"OK 0":
            raise RuntimeError(f"{port.port}, {command}: unexpected reply {line!r}")
        return None

    size = int(line[3:])
    if not 0 < size <= 24576:
        raise RuntimeError(f"{port.port}, {command}: invalid body size {size}")
    body = port.read(size)
    if len(body) != size:
        raise RuntimeError(f"{port.port}, {command}: incomplete reply")
    return json.loads(body)


def measure(port_name, notes, windows):
    with serial.Serial(baudrate=115200, timeout=4, write_timeout=4) as port:
        port.port = port_name
        port.rts = False
        port.open()
        time.sleep(0.25)
        port.reset_input_buffer()
        firmware = request(port, "FWINFO", json_body=True)
        if not firmware["model"].startswith("modulox-brain-"):
            raise RuntimeError(f"{port_name}: expected a ModuloX device")

        started = []
        measured = []
        try:
            for note in notes:
                started.append(note)
                request(port, f"MIDI 144 {note} 96")
            time.sleep(2.2)
            for attempt in range(windows + 3):
                if attempt:
                    time.sleep(1.05)
                snapshot = request(port, "RESOURCES", json_body=True)
                if snapshot["cpuValid"]:
                    measured.append(snapshot)
                    if len(measured) == windows:
                        break
        finally:
            # Release every note even if the device stopped answering requests.
            if started:
                port.write("".join(f"MIDI 128 {note} 0\n" for note in started).encode("ascii"))
                port.flush()

    if len(measured) != windows:
        raise RuntimeError(f"{port_name}: only {len(measured)} valid audio windows")
    last = measured[-1]
    mean_load = statistics.median(window["cpuAverage"] for window in measured)
    deadline_us = 1_000_000 * last["blockFrames"] / last["sampleRate"]
    return {
        "model": firmware["model"],
        "version": firmware["version"],
        "cpuFrequencyMHz": last["cpuFrequencyMHz"],
        "sampleRate": last["sampleRate"],
        "blockFrames": last["blockFrames"],
        "midiControlFrames": last["midiControlFrames"],
        "notes": notes,
        "windows": len(measured),
        "cpuAveragePercent": round(mean_load, 1),
        "cpuPeakPercent": max(window["cpuPeak"] for window in measured),
        "renderUsPerBlock": round(deadline_us * mean_load / 100, 1),
        "overBudgetBlocks": sum(window["overBudgetBlocks"] for window in measured),
        "psramTotalBytes": last["psramTotal"],
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("port", help="USB serial port, e.g. COM12")
    parser.add_argument("--reference", help="serial port of a second ModuloX running the same patch")
    parser.add_argument("--notes", type=int, nargs="+", default=[69], help="MIDI notes (default: 69)")
    parser.add_argument("--windows", type=int, default=3, help="one-second windows per board (default: 3)")
    args = parser.parse_args()
    if not 1 <= args.windows <= 60 or len(set(args.notes)) != len(args.notes) or not all(0 <= n < 128 for n in args.notes):
        parser.error("use 1–60 windows and distinct MIDI notes between 0 and 127")
    if args.reference and args.reference.casefold() == args.port.casefold():
        parser.error("the target and reference ports must be different")

    try:
        target = measure(args.port, args.notes, args.windows)
        report = {"target": target}
        if args.reference:
            reference = measure(args.reference, args.notes, args.windows)
            report["reference"] = reference
            same_timing = all(target[key] == reference[key] for key in ("sampleRate", "blockFrames", "midiControlFrames"))
            if same_timing and target["renderUsPerBlock"]:
                report["referenceOverTargetRenderTime"] = round(reference["renderUsPerBlock"] / target["renderUsPerBlock"], 2)
        print(json.dumps(report, indent=2))
    except (OSError, RuntimeError, ValueError, KeyError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
