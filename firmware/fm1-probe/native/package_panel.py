"""Package the playable Felucca A/B image for the static configurator."""

import argparse
import hashlib
import json
from pathlib import Path


parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("image", type=Path)
parser.add_argument("editor_dist", type=Path)
args = parser.parse_args()
image = args.image.read_bytes()
version = "1.7.0-felucca.4"
if (
    not 288 <= len(image) <= 0x180000
    or image[0] != 0xE9
    or image[12:14] != b"\x09\x00"
    or image[32:36] != b"\x32\x54\xcd\xab"
    or image[48:80].split(b"\0")[0] != version.encode()
    or image[80:112].split(b"\0")[0] != b"modulox_sine_32m16m"
):
    parser.error("Expected the playable Felucca image for the Modulox 32/16")
filename = f"modulox-{version}.bin"
manifest = {
    "model": "modulox-brain-s3-32m16m",
    "hardwareProfile": "s3-32m16m",
    "chip": "esp32s3",
    "layout": "ab-1.5m-32m-v1",
    "protocol": 1,
    "version": version,
    "size": len(image),
    "sha256": hashlib.sha256(image).hexdigest(),
    "buildId": image[176:208].hex(),
    "file": filename,
    "source": "https://github.com/hugelton/Felucca/tree/d187f2fb33564db862219f3c155e629bd8ffd5f2",
}
output = args.editor_dist / "firmware" / manifest["hardwareProfile"]
output.mkdir(parents=True, exist_ok=True)
(output / filename).write_bytes(image)
(output / "felucca.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8", newline="\n")
