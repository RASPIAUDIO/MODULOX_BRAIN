"""Transfer the experimental image through the existing Brain A/B updater."""

import argparse
import hashlib
import json
import os
import subprocess
import sys
import time
from pathlib import Path

from serial import Serial, SerialException
from serial.tools.list_ports import comports


MODEL = "modulox-brain-s3-32m16m"
PROJECT = b"modulox_sine_32m16m"
BOARD_PROFILES = {
    PROJECT: (MODEL, "ab-1.5m-32m-v1"),
    b"modulox_sine": ("modulox-brain-s3", "ab-1.5m-v1"),
}
PROBE_VERSION = b"1.7.0-fm1-probe.1"
NATIVE_VERSION = b"1.7.0-felucca-native.1"
LINK_VERSION = b"1.7.0-fm1-link.1"
SERVICE_VERSION = b"1.7.0-fm1-bridge.1"
LOOPBACK_VERSION = b"1.7.0-fm1-midi.1"
ESPRESSIF = 0x303A
BRAIN_CDC = 0x4009
PROBE_CONSOLE = 0x1001
FELUCCA_SHA = "fdc33af18a8af69a5c4a490afe94e116a5b486608ebb0a17ecb6e539ee3c4ebe"
FELUCCA_183_SHA = "49af224db01eb1132b1f80b68788b62d949a8d2dae3b0ce10838c50bd43e34ec"


def enumerated_ports():
    for _ in range(3):
        try:
            return list(comports())
        except (FileNotFoundError, TypeError):
            # pySerial on Linux can see an ACM node whose USB sysfs files
            # disappear while the board switches USB modes.
            time.sleep(0.1)
    return []


def command(port, text):
    port.write((text + "\n").encode("ascii"))


def open_port(device, timeout, write_timeout):
    port = Serial(baudrate=115200, timeout=timeout, write_timeout=write_timeout)
    if os.name == "nt":
        port.rts = False
    port.port = device
    port.open()
    return port


def expect(port, wanted, context):
    received = port.readline().strip()
    if received != wanted:
        raise RuntimeError(f"{context}: expected {wanted!r}, received {received!r}")


def info(port):
    command(port, "FWINFO")
    header = port.readline().strip().split()
    if len(header) != 2 or header[0] != b"OK" or not header[1].isdigit():
        raise RuntimeError(f"Unexpected FWINFO reply: {header!r}")
    return json.loads(port.read(int(header[1])))


def transfer(port, image):
    # Configure the host timeout before flash erase can stall the USB device.
    port.timeout = 30
    command(port, f"FWBEGIN {len(image)} {hashlib.sha256(image).hexdigest()}")
    try:
        expect(port, b"OK 0", "FWBEGIN")
        port.timeout = 5
        for offset in range(0, len(image), 4096):
            part = image[offset:offset + 4096]
            command(port, f"FWCHUNK {offset} {len(part)}")
            expect(port, b"READY", f"FWCHUNK {offset}")
            port.write(part)
            expect(port, b"OK 0", f"FWCHUNK {offset} acknowledgement")
    except Exception:
        command(port, "FWABORT")
        raise
    command(port, "FWEND")
    expect(port, b"OK 0", "FWEND")


def send_package(console, package):
    for offset in range(0, len(package), 4096):
        part = package[offset:offset + 4096]
        console.write(part)
        received = console.readline().strip()
        while received == f"FM1 load {len(package)}".encode("ascii"):
            received = console.readline().strip()
        wanted = f"FM1 received {offset + len(part)}".encode("ascii")
        if received != wanted:
            raise RuntimeError(f"Felucca transfer {offset}: expected {wanted!r}, received {received!r}")


def wait_for_rollback(previous, deadline, initial_consoles, package, stream=None, restore=None, install=False):
    print("Probe staged. Waiting for the temporary console and Brain rollback.", flush=True)
    earliest_return = time.monotonic() + 3
    with_console = False
    result = None
    stream_started = False
    budget_seen = False
    while time.monotonic() < deadline:
        ports = [port for port in enumerated_ports() if port.vid == ESPRESSIF]
        consoles = [port.device for port in ports if port.pid == PROBE_CONSOLE
                    and port.device not in initial_consoles]
        if len(consoles) == 1:
            if stream_started:
                time.sleep(0.25)
                continue
            try:
                ready = False
                with open_port(consoles[0], timeout=2, write_timeout=4) as console:
                    with_console = True
                    while time.monotonic() < deadline:
                        line = console.readline()
                        if line:
                            print(line.decode("utf-8", "replace").rstrip(), flush=True)
                            if not budget_seen and line.startswith(b"FM1 probe budget_s="):
                                seconds = line.strip().split(b"=", 1)[1]
                                if seconds.isdigit() and 1 <= int(seconds) <= 1800:
                                    deadline = max(deadline, time.monotonic() + int(seconds) + 60)
                                    budget_seen = True
                            if line.startswith(b"FM1 probe result="):
                                result = int(line.split(b"=", 1)[1].split()[0])
                            if stream and line.strip() == b"FM1 link ready":
                                ready = True
                                break
                            if package and line.strip() == f"FM1 load {len(package)}".encode("ascii"):
                                try:
                                    send_package(console, package)
                                    print("Original Felucca package delivered.", flush=True)
                                except RuntimeError as error:
                                    print(error, flush=True)
                        elif not any(port.device == consoles[0] for port in enumerated_ports()):
                            break
                if ready:
                    stream_started = True
                    try:
                        process = subprocess.run(
                            [*stream, consoles[0]], timeout=85, capture_output=install, text=install
                        )
                        result = process.returncode
                        if install:
                            print(process.stdout, end="", flush=True)
                            print(process.stderr, end="", file=sys.stderr, flush=True)
                            if result == 0 and "FM1 service confirmed" in process.stdout.splitlines():
                                print("The FM-1 bridge is now the selected OTA image. Brain remains available for rollback.", flush=True)
                                return 0
                            result = 1
                    except (OSError, subprocess.TimeoutExpired) as error:
                        print(f"FM1 stream error: {error}", flush=True)
                        result = 1
                    if restore:
                        try:
                            subprocess.run([restore, "--restore-brain", consoles[0]], timeout=12, check=True)
                        except (OSError, subprocess.SubprocessError) as error:
                            print(f"Immediate rollback unavailable. Waiting for the safety timer. {error}", flush=True)
                continue
            except SerialException:
                continue
        elif len(consoles) > 1:
            raise RuntimeError("Several new ESP32-S3 consoles appeared")
        if time.monotonic() < earliest_return:
            time.sleep(0.1)
            continue
        for port in ports:
            if port.pid != BRAIN_CDC:
                continue
            try:
                with open_port(port.device, timeout=2, write_timeout=2) as serial:
                    current = info(serial)
                if current.get("model") == previous["model"] and current.get("buildId") == previous["buildId"] and (
                    current.get("running") == previous["running"] and current.get("pendingVerify") is False
                ):
                    if not with_console:
                        print("Brain responded without a captured probe console.", flush=True)
                    print(f"Confirmed rollback to {current['version']} ({current['running']}).", flush=True)
                    return result if result is not None else 2
            except (SerialException, ValueError, RuntimeError):
                continue
        time.sleep(0.25)
    raise RuntimeError("The original Brain image did not reply before the deadline")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", required=True, help="Port of the connected Modulox Brain")
    parser.add_argument("--stream-executable", type=Path, help="Linux FM-1 probe executable for the USB link image")
    parser.add_argument("--web-port", type=int, help="Serve the playable web panel instead of the scripted benchmark")
    parser.add_argument("--web-data", type=Path, help="Persistent firmware directory for the web panel")
    bridge_mode = parser.add_mutually_exclusive_group()
    bridge_mode.add_argument("--service-trial", action="store_true", help="Test the reusable bridge while keeping Brain as the default")
    bridge_mode.add_argument("--service-install", action="store_true", help="Confirm the bridge as the boot image after a healthy stream")
    parser.add_argument("image", type=Path)
    parser.add_argument("--native-felucca", action="store_true", help="Run the autonomous Felucca trial")
    parser.add_argument("package", nargs="?", type=Path)
    args = parser.parse_args()
    image = args.image.read_bytes()
    package = b""
    if args.native_felucca:
        if args.package or args.stream_executable or args.web_port or args.web_data or args.service_trial or args.service_install:
            parser.error("The native Felucca trial takes only the OTA image and port")
    elif not args.package:
        parser.error("Select an original FM-1 package")
    elif not args.stream_executable:
        package = args.package.read_bytes()
        if hashlib.sha256(package).hexdigest() not in (FELUCCA_SHA, FELUCCA_183_SHA):
            parser.error("Expected the official Felucca 1.8.3 or 1.8.4 package for the S3 benchmark")
    elif not args.package.is_file():
        parser.error("Select a local FM-1 package for the native player")
    version = image[48:80].split(b"\0")[0]
    project = image[80:112].split(b"\0")[0]
    expected_version = NATIVE_VERSION if args.native_felucca else (
        LINK_VERSION if args.stream_executable else PROBE_VERSION
    )
    service_mode = args.service_trial or args.service_install
    if service_mode:
        if not args.web_port:
            parser.error("A bridge trial or installation requires --web-port")
        expected_version = SERVICE_VERSION
    if len(image) < 288 or image[0] != 0xE9 or image[12:14] != b"\x09\x00" or (
        (version != expected_version and not (args.service_trial and version == LOOPBACK_VERSION))
        or project not in BOARD_PROFILES
        or (version in (PROBE_VERSION, NATIVE_VERSION) and project != PROJECT)
    ):
        parser.error("Expected the dedicated FM-1 probe application image")
    stream = None
    if args.web_port and (not args.stream_executable or not args.web_data):
        parser.error("--web-port requires --stream-executable and --web-data")
    if args.stream_executable:
        executable = args.stream_executable.resolve()
        if not executable.is_file() or not os.access(executable, os.X_OK):
            parser.error("Select an executable FM-1 player (chmod +x on Linux)")
        if args.web_port:
            stream = [
                sys.executable, Path(__file__).with_name("control.py"), "--binary", executable,
                "--package", args.package.resolve(), "--port", str(args.web_port),
                "--data", args.web_data.resolve(), "--seconds", "24" if args.service_install else "69",
            ]
            if service_mode:
                stream.append("--continuous")
            if args.service_install:
                stream.append("--commission")
            stream.append("--device")
        else:
            stream = [executable, args.package.resolve(), "--link"]

    ports = enumerated_ports()
    target = next((port for port in ports if port.device.upper() == args.port.upper()), None)
    if not target or (target.vid, target.pid) != (ESPRESSIF, BRAIN_CDC):
        parser.error("Select the currently enumerated Modulox CDC port")
    initial_consoles = {port.device for port in ports
                        if (port.vid, port.pid) == (ESPRESSIF, PROBE_CONSOLE)}
    with open_port(target.device, timeout=4, write_timeout=4) as serial:
        previous = info(serial)
        expected_model, expected_layout = BOARD_PROFILES[project]
        if previous.get("model") != expected_model or previous.get("layout") != expected_layout or not (
            previous.get("memoryOk") and previous.get("usbUpdate")
            and previous.get("pendingVerify") is False and previous.get("busy") is False
            and previous.get("running") in ("ota_0", "ota_1") and previous.get("slotBytes", 0) >= len(image)
        ):
            raise RuntimeError(f"Incompatible or busy device: {previous}")
        print(f"Using {target.device}, {previous['version']} in {previous['running']}.", flush=True)
        transfer(serial, image)
        if not args.native_felucca:
            time.sleep(2.5)  # Wait for the reboot commanded by FWEND.
    restore = args.stream_executable.resolve() if service_mode else None
    deadline = time.monotonic() + (235 if restore else 140)
    return wait_for_rollback(previous, deadline, initial_consoles, package, stream, restore, args.service_install)


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, RuntimeError, SerialException) as error:
        sys.exit(str(error))
