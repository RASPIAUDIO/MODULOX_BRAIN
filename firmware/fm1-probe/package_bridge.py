#!/usr/bin/env python3
"""Assemble the Raspberry Pi player and both Modulox bridge images."""

import argparse
import hashlib
import subprocess
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZipFile, ZipInfo


ROOT = Path(__file__).resolve().parents[2]
PLAYER_FILES = (
    "control.py", "control.html", "control.css", "control.js", "run_ota.py",
    "modulox-fm1.service", "README.md",
)


def firmware_image(path, project):
    data = path.read_bytes()
    if not (
        288 <= len(data) <= 1_572_864
        and data[0] == 0xE9
        and data[12:14] == b"\x09\x00"
        and data[48:80].split(b"\0")[0] == b"1.7.0-fm1-bridge.1"
        and data[80:112].split(b"\0")[0] == project
    ):
        raise ValueError(f"{path.name} is not the expected Modulox bridge image")
    return data


def native_player(path):
    data = path.read_bytes()
    if len(data) < 64 or data[:6] != b"\x7fELF\x02\x01" or data[18:20] != b"\xb7\x00":
        raise ValueError("The player must be a little-endian Linux ARM64 executable")
    return data


def write_entry(archive, name, data, executable=False):
    entry = ZipInfo(name, date_time=(2020, 1, 1, 0, 0, 0))
    entry.create_system = 3
    entry.external_attr = (0o100755 if executable else 0o100644) << 16
    entry.compress_type = ZIP_DEFLATED
    archive.writestr(entry, data)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--arm64", required=True, type=Path)
    parser.add_argument("--bridge-16", required=True, type=Path)
    parser.add_argument("--bridge-32", required=True, type=Path)
    parser.add_argument("--engine-license", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args()
    fallback = ROOT / "firmware/fm1-probe"
    try:
        contents = {name: (fallback / name).read_bytes() for name in PLAYER_FILES}
        contents.update({
            "modulox-fm1-probe": native_player(args.arm64),
            "modulox_sine.bin": firmware_image(args.bridge_16, b"modulox_sine"),
            "modulox_sine_32m16m.bin": firmware_image(args.bridge_32, b"modulox_sine_32m16m"),
            "LICENSE": (ROOT / "LICENSE").read_bytes(),
            "LICENSE.fm1-emu": args.engine_license.read_bytes(),
        })
        files = subprocess.check_output(
            ["git", "ls-files", "-z", "--", "LICENSE", "firmware/fm1-probe", "firmware/boards",
             "firmware/main", "firmware/partitions.csv", "libraries/TFT_eSPI/Fonts",
             "libraries/TFT_eSPI/license.txt"], cwd=ROOT,
        )
        for name in (entry.decode("utf-8") for entry in files.split(b"\0") if entry):
            contents[f"source/{name}"] = (ROOT / name).read_bytes()
        contents["SHA256SUMS"] = "".join(
            f"{hashlib.sha256(data).hexdigest()}  {name}\n" for name, data in sorted(contents.items())
        ).encode("utf-8")
        # Exclusive creation keeps an existing kit intact.
        with ZipFile(args.output, mode="x") as archive:
            for name, data in sorted(contents.items()):
                write_entry(archive, name, data, name == "modulox-fm1-probe")
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        parser.exit(1, f"{error}\n")
    print(args.output)


if __name__ == "__main__":
    main()
