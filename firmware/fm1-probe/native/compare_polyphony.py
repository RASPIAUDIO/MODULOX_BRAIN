"""Play and record the same Felucca 1.8.3 polyphony sweep on either board."""

import argparse
from contextlib import ExitStack
import csv
import json
from pathlib import Path
import re
import sys
import time
import wave

import numpy as np


NOTES = (48, 51, 55, 58, 62, 65, 69, 71)
RATE = 48_000
VELOCITY = 90
REST = 2.0
CC = {7: 86, 10: 64, 72: 38, 91: 70, 93: 60, 94: 20}


def phases(repeats):
    for note in NOTES:
        yield "reference", 0, (note,), 3.0
    for take in range(1, repeats + 1):
        for voices in range(1, len(NOTES) + 1):
            yield "sweep", take, NOTES[:voices], 6.0


class FeluccaPort:
    def __init__(self, serial, target, midi=None, midi_message=None):
        self.serial = serial
        self.target = target
        self.midi = midi
        self.midi_message = midi_message

    def request(self, command):
        self.serial.write((command + "\n").encode("ascii"))
        header = self.serial.readline().strip()
        if not header.startswith(b"FL OK "):
            raise RuntimeError(f"{command}: {header!r}")
        size = int(header.split()[2])
        data = self.serial.read(size)
        if len(data) != size:
            raise RuntimeError(f"{command}: réponse USB incomplète")
        return data

    def console(self, command):
        self.serial.reset_input_buffer()
        self.serial.write((command + "\r").encode("ascii"))
        data = self.serial.read_until(b"\r\n> ", size=8192)
        if not data.endswith(b"\r\n> "):
            raise RuntimeError(f"Console FM-1 sans réponse à {command}")
        return data.decode("ascii", errors="replace")

    def snapshot(self):
        if self.target == "s3":
            return json.loads(self.request("FLINFO"))
        info = {}
        for line in self.console("status").splitlines():
            key, space, value = line.partition(" ")
            if space:
                info[key] = int(value) if re.fullmatch(r"-?\d+", value) else value
        return info

    def send(self, status, a, b=0):
        if self.target == "s3":
            self.request(f"FLEVENT M {status} {a} {b}")
        else:
            self.midi.send(self.midi_message.from_bytes([status, a] if status == 0xC0 else [status, a, b]))

    def keepalive(self):
        if self.target == "s3":
            self.request("FLEVENT H 0 0 0")

    def panic(self):
        self.send(0xB0, 64, 0)
        self.send(0xB0, 120, 0)
        if self.target == "s3":
            self.request("FLEVENT R 0 0 0")

    def setup(self, fm1_core2):
        info = self.snapshot()
        if self.target == "fm1":
            if info.get("felucca", "").lstrip("v") != "1.8.3":
                raise RuntimeError(f"Felucca 1.8.3 requis, reçu {info.get('felucca')!r}")
            if (info.get("engine"), info.get("track"), info.get("playing"), info.get("bpm")) != (
                "ANALOG", 1, 0, 120
            ):
                raise RuntimeError("FM-1 : choisir ANALOG sur T1, arrêter PLAY et régler 120 BPM")
            if info.get("cpu2") != int(fm1_core2):
                setting = "ON" if fm1_core2 else "OFF"
                raise RuntimeError(f"FM-1 : mettre 2ND CORE sur {setting} et redémarrer")
        elif info.get("version") not in ("1.7.0-felucca.3", "1.7.0-felucca.4") or not info.get("ready") or info.get("pendingVerify"):
            raise RuntimeError("S3 : lancer et confirmer Felucca.3 ou Felucca.4 dans le configurateur")
        else:
            # Reset the S3's digital master to its boot value. Keep the separately calibrated jack level.
            self.request("FLEVENT V 576 0 0")

        self.panic()
        self.send(0xB0, 121, 0)
        self.send(0xC0, 1)  # Factory preset 1 (zero-based) of ANALOG: SOFT PAD, polyphonic.
        time.sleep(0.35)
        for control, value in CC.items():
            self.send(0xB0, control, value)
        time.sleep(0.35)
        info = self.snapshot()
        if self.target == "fm1" and info.get("preset") != "SOFT PAD":
            raise RuntimeError("FM-1 : le Program Change n'a pas chargé SOFT PAD sur T1. Vérifier le routage MIDI.")
        return info


def take_audio(args, device, folder):
    import sounddevice as sd

    audio = []
    overflow = []
    rows = []

    def record(data, frames, times, status):
        audio.append((times.inputBufferAdcTime, data.copy()))
        if status:
            overflow.append(str(status))

    with sd.InputStream(device=args.audio_input, channels=2, samplerate=RATE, dtype="int16", callback=record) as stream:
        time.sleep(0.5)
        for kind, take, notes, hold in phases(args.repeats):
            print(f"{kind} {take} • {len(notes)} voix • notes {notes}", flush=True)
            before = device.snapshot()
            for note in notes:
                device.send(0x90, note, VELOCITY)
            start = stream.time  # All notes have been sent.
            stop = time.monotonic() + hold
            while time.monotonic() < stop:
                device.keepalive()
                time.sleep(max(0, min(0.4, stop - time.monotonic())))
            end = stream.time
            # Take the load snapshot while notes are still held, and beyond the analysis window.
            after = device.snapshot()
            for note in notes:
                device.send(0x80, note)
            rows.append(dict(kind=kind, take=take, notes=notes, start=start, end=end, before=before, after=after))
            time.sleep(REST)

    if not audio or audio[0][0] <= 0:
        raise RuntimeError("L'entrée audio ne fournit pas d'horodatage ADC")
    start = audio[0][0]
    pcm = np.concatenate([block for _, block in audio])
    with wave.open(str(folder / "audio.wav"), "wb") as out:
        out.setparams((2, 2, RATE, 0, "NONE", "not compressed"))
        out.writeframes(pcm.astype("<i2", copy=False).tobytes())
    for row in rows:
        row["start"] -= start
        row["end"] -= start
    return pcm, rows, overflow


def peak_band(spectrum, centre, width):
    lo = max(1, int(np.ceil((centre - width) / 4)))
    hi = int(np.floor((centre + width) / 4)) + 1
    bin_index = lo + int(np.argmax(spectrum[:, lo:hi].mean(axis=0)))
    return bin_index * 4, spectrum[:, lo:hi].max(axis=1)


def measure(pcm, rows, target):
    import numpy.lib.stride_tricks as windows

    reference = {}
    counters = ("underruns", "i2sErrors") if target == "s3" else ("audio_late", "voices_shed", "voices_given_up")
    for row in rows:
        left, right = int((row["start"] + 1.2) * RATE), int((row["end"] - 0.3) * RATE)
        whole = pcm[int(row["start"] * RATE):int(row["end"] * RATE)]
        steady = pcm[left:right].astype(np.float32) / 32768
        if left < 0 or right > len(pcm) or len(steady) < RATE // 4:
            raise RuntimeError("Palier audio hors capture")
        # A quarter-second FFT gives 4 Hz bins. Keep both channels so stereo cancellation cannot hide a note.
        frames = windows.sliding_window_view(steady, RATE // 4, axis=0)[::RATE // 8]
        spectra = np.abs(np.fft.rfft(frames * np.hanning(RATE // 4))).max(axis=1)
        notes_ok = []
        for note in row["notes"]:
            expected = 440 * 2 ** ((note - 69) / 12)
            if row["kind"] == "reference":
                centre, amplitude = peak_band(spectra, expected, max(5, expected * 0.02))
                floor = np.median(spectra[:, 16:100])
                if np.median(amplitude) >= max(0.2, 8 * floor):
                    reference[note] = centre, np.median(amplitude)
            if note in reference:
                centre, amplitude = reference[note]
                _, detected = peak_band(spectra, centre, 4)
                if np.percentile(detected, 10) >= amplitude * 0.08:
                    notes_ok.append(note)

        # Flag candidate gaps and sharp impulses. The WAV and both counters remain available for review.
        blocks = steady[:(len(steady) // 480) * 480].reshape(-1, 480, 2)
        rms = np.sqrt(np.mean(blocks ** 2, axis=(1, 2)))
        dips = rms < 0.10 * np.median(rms)
        impulse = np.max(np.abs(np.diff(steady, n=2, axis=0)), axis=1)
        spikes = np.flatnonzero(impulse > max(0.018, 8 * np.percentile(impulse, 99.5)))
        clipped = int(np.count_nonzero(np.abs(whole.astype(np.int32)) >= 32765))
        delta = {key: row["after"][key] - row["before"][key] for key in counters}
        if target == "fm1":
            if (row["before"]["boots"] != row["after"]["boots"] or
                    row["before"]["uptime_ms"] >= row["after"]["uptime_ms"]):
                delta["restarted"] = 1
            if row["before"]["cpu2"] != row["after"]["cpu2"]:
                delta["core_mode_changed"] = 1
        if target == "s3" and row["before"]["blocks"] >= row["after"]["blocks"]:
            delta["restarted"] = 1
        result = "ok_a_ecouter"
        if clipped or len(notes_ok) < len(row["notes"]) or np.any(dips) or spikes.size or any(delta.values()):
            result = "a_investiguer"
        yield dict(kind=row["kind"], take=row["take"], requested=len(row["notes"]),
                   detected=len(notes_ok), missing=" ".join(str(n) for n in row["notes"] if n not in notes_ok),
                   audio_start_s=round(row["start"], 3), audio_end_s=round(row["end"], 3),
                   peak_dbfs=round(20 * np.log10(max(1, np.max(np.abs(whole.astype(np.int32)))) / 32768), 1),
                   clipped_samples=clipped, dips_10ms=int(np.count_nonzero(dips)), cpu_pct=row["after"].get("cpu_pct"),
                   impulse_candidates=int(spikes.size), counter_deltas=json.dumps(delta), result=result)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("target", choices=("fm1", "s3"), nargs="?")
    parser.add_argument("--serial", help="Port USB série de la carte")
    parser.add_argument("--midi-out", help="Nom exact de la sortie USB MIDI du FM-1")
    parser.add_argument("--audio-input", type=int, help="Index de l'entrée Line In stéréo")
    parser.add_argument("--output", type=Path, help="Nouveau dossier de résultats")
    parser.add_argument("--repeats", type=int, default=3, choices=range(1, 6))
    parser.add_argument("--fm1-core2", action="store_true", help="Exiger un essai FM-1 avec 2ND CORE actif")
    parser.add_argument("--devices", action="store_true", help="Lister les entrées audio et les sorties MIDI")
    args = parser.parse_args()
    if args.devices:
        import sounddevice as sd
        from serial.tools.list_ports import comports

        print(sd.query_devices())
        print("Série :", [port.device for port in comports()])
        try:
            import mido

            print("MIDI OUT :", mido.get_output_names())
        except ImportError:
            print("Pour lister le MIDI, installer mido et python-rtmidi.")
        return
    if not args.target or not args.serial or args.audio_input is None or not args.output:
        parser.error("Indiquer target, --serial, --audio-input et --output, ou utiliser --devices")
    if args.target == "fm1" and not args.midi_out:
        parser.error("Le FM-1 requiert --midi-out (voir --devices)")

    sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
    from run_ota import open_port

    args.output.mkdir()
    with ExitStack() as stack:
        serial = stack.enter_context(open_port(args.serial, 2, 2))
        midi = midi_message = None
        if args.target == "fm1":
            import mido

            midi = stack.enter_context(mido.open_output(args.midi_out))
            midi_message = mido.Message
        device = FeluccaPort(serial, args.target, midi, midi_message)
        # Read the boot prompt before issuing a bounded command, on either target.
        time.sleep(0.25)
        serial.reset_input_buffer()
        try:
            initial = device.setup(args.fm1_core2)
            settings = device.console("params") if args.target == "fm1" else None
            pcm, phases_measured, overflow = take_audio(args, device, args.output)
        finally:
            try:
                device.panic()
            except Exception as error:
                print(f"Libération des notes USB : {error}", file=sys.stderr)

    trace = dict(target=args.target, initial=initial, settings=settings, capture_errors=overflow, phases=phases_measured)
    (args.output / "trace.json").write_text(json.dumps(trace, indent=2), encoding="utf-8")
    results = list(measure(pcm, phases_measured, args.target))
    with (args.output / "paliers.csv").open("w", newline="", encoding="utf-8") as file:
        writer = csv.DictWriter(file, results[0].keys())
        writer.writeheader()
        writer.writerows(results)

    if overflow or any(row["result"] != "ok_a_ecouter" for row in results if row["kind"] == "reference"):
        print("Capture non concluante. Vérifier les références seules, le niveau et les erreurs de l'entrée audio.")
        return
    clean = 0
    for voices in range(1, len(NOTES) + 1):
        if any(row["result"] != "ok_a_ecouter" for row in results
               if row["kind"] == "sweep" and row["requested"] == voices):
            break
        clean = voices
    print(f"{clean} / {len(NOTES)} voix candidates sur {args.repeats} passage(s). Confirmer à l'écoute du WAV.")
    if clean == len(NOTES):
        print("Plafond logiciel atteint. La capacité au-delà de huit voix reste à mesurer.")


if __name__ == "__main__":
    main()
