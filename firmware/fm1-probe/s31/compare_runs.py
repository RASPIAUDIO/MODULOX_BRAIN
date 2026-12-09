"""Compare complete S31 bench logs. First argument is the reference image's log."""
import argparse
import sys
from pathlib import Path


ANALOG_CRC = {
    "soft_pad_1_8": "88b70584",
    "saw_lead_1_8": "5d3bcfc3",
    "saw_lead_2_8": "6a5500e5",
}
FM6 = "fm6_organ_6"


def read_run(path):
    records = {}
    rate = clock = None
    results = []
    pcm_sequence = []
    for line in path.read_text(encoding="utf-8", errors="replace").splitlines():
        words = line.split()
        fields = dict(word.split("=", 1) for word in words if "=" in word)
        if words[:2] == ["FM1", "probe"] and "result" in fields:
            results.append(fields["result"])
        if words[:2] == ["Felucca", "native"]:
            if fields.get("slot") == "s31":
                clock = int(fields["clock_mhz"])
            if "rate" in fields:
                rate = int(fields["rate"])
        phase = fields.get("phase")
        if words[:2] == ["Felucca", "audio"] and phase:
            pcm_sequence.append((phase, fields["pcm_crc"]))
        if words[:1] == ["Felucca"] and (phase in ANALOG_CRC or phase == FM6):
            key = words[1]
            row = records.setdefault(phase, {})
            if key in row:
                raise ValueError(f"{path}: duplicate {phase}/{key}")
            row[key] = fields
    if results != ["0"] or clock != 320 or rate != 44100 or not ANALOG_CRC.keys() <= records.keys():
        raise ValueError(f"{path}: incomplete or failed 320 MHz / 44100 Hz run")
    for phase, row in records.items():
        native, poly, audio = row["native"], row["polyphony"], row["audio"]
        errors = [k for k in ("late", "underruns", "writes_failed", "shed", "midi_drops") if int(native[k])]
        voices = 6 if phase == FM6 else 8
        if errors or int(poly["clips"]) or int(poly["requested"]) != voices or int(poly["held_min"]) != voices:
            raise ValueError(f"{path}: {phase} failed timing, transport or polyphony checks")
        if int(poly["steady_frames"]) <= 0 or int(poly["steady_render_us"]) <= 0:
            raise ValueError(f"{path}: empty measurement for {phase}")
        if phase in ANALOG_CRC and audio["pcm_crc"] != ANALOG_CRC[phase]:
            raise ValueError(f"{path}: {phase} differs from the original PCM")
    return records, rate, pcm_sequence


def compare(paths):
    reference, rate, expected_pcm = read_run(paths[0])
    for path in paths:
        rows, _, pcm_sequence = read_run(path)
        if pcm_sequence != expected_pcm:
            raise ValueError(f"{path}: phase sequence or PCM differs from reference, including release tails")
        if rows.keys() != reference.keys():
            raise ValueError(f"{path}: different phase set from reference")
        print(path.name)
        for phase, row in rows.items():
            ref = reference[phase]
            poly, base = row["polyphony"], ref["polyphony"]
            if poly["steady_frames"] != base["steady_frames"] or row["audio"]["pcm_crc"] != ref["audio"]["pcm_crc"]:
                raise ValueError(f"{path}: {phase} PCM or steady frame count differs from reference")
            scale = rate / (10000 * int(poly["steady_frames"]))
            load = int(poly["steady_render_us"]) * scale
            delta = load - int(base["steady_render_us"]) * scale
            print(f"  {phase:16} {load:6.3f}%  {delta:+6.3f} pp  "
                  f"max {row['native']['render_max_us']} us  CRC {row['audio']['pcm_crc']}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("logs", nargs="+", type=Path)
    try:
        compare(parser.parse_args().logs)
    except (OSError, KeyError, ValueError) as error:
        sys.exit(str(error))
