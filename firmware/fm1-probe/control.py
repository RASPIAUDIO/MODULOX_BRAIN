#!/usr/bin/env python3
"""Local web controller for the native FM-1 player."""

import argparse
import fcntl
import hashlib
import json
import os
import re
import signal
import subprocess
import tempfile
import threading
from http.server import BaseHTTPRequestHandler, HTTPServer
from pathlib import Path


PACKAGE_LIMIT = 16 * 1024 * 1024
DIGEST = re.compile(r"[0-9a-f]{64}")
ASSETS = {
    "/": ("control.html", "text/html; charset=utf-8"),
    "/control.css": ("control.css", "text/css; charset=utf-8"),
    "/control.js": ("control.js", "text/javascript; charset=utf-8"),
}
ROOT = Path(__file__).resolve().parent


def atomic_write(path, data):
    with tempfile.NamedTemporaryFile(dir=path.parent, delete=False) as pending:
        temporary = Path(pending.name)
        try:
            pending.write(data)
            pending.flush()
            os.fsync(pending.fileno())
            temporary.replace(path)
        finally:
            temporary.unlink(missing_ok=True)


def command(value):
    def integer(number, low, high):
        return type(number) is int and low <= number <= high

    if not isinstance(value, dict):
        raise ValueError("Commande invalide")
    kind, index, state = (value.get(key) for key in ("type", "id", "value"))
    if kind == "key" and integer(index, 0, 40) and type(state) is bool:
        return f"key {index} {int(state)}"
    if kind == "encoder" and integer(index, 0, 6) and integer(state, -16, 16):
        return f"encoder {index} {state}"
    if kind == "master" and integer(state, 0, 1023):
        return f"master {state}"
    if kind == "midi" and isinstance(state, list) and 1 <= len(state) <= 64:
        if all(integer(byte, 0, 255) for byte in state):
            return "midi " + " ".join(map(str, state))
    if kind in ("heartbeat", "release"):
        return kind
    raise ValueError("Commande invalide")


class Player:
    def __init__(self, binary, data, runtime, device):
        self.binary = binary
        self.data = data
        self.runtime = runtime
        self.device = device
        self.process = None
        self.session = None
        self.active = None
        self.hardware_used = False

    def firmware(self, digest):
        if not isinstance(digest, str) or not DIGEST.fullmatch(digest):
            raise ValueError("Identifiant de firmware invalide")
        return self.data / digest / "firmware.fwsc"

    def name(self, digest):
        metadata = self.firmware(digest).parent / "name.json"
        return json.loads(metadata.read_bytes()) if metadata.is_file() else digest[:12] + ".fwsc"

    def install(self, name, package):
        name = name.replace("\\", "/").rsplit("/", 1)[-1]
        if not name.lower().endswith(".fwsc") or not 1 <= len(name) <= 180:
            raise ValueError("Choisis un fichier .fwsc")
        if not 0 < len(package) <= PACKAGE_LIMIT:
            raise ValueError("Taille de paquet invalide")
        digest = hashlib.sha256(package).hexdigest()
        destination = self.firmware(digest)
        if not destination.exists():
            with tempfile.NamedTemporaryFile(dir=self.runtime, suffix=".fwsc") as upload:
                upload.write(package)
                upload.flush()
                check = subprocess.run(
                    [self.binary, upload.name, "--validate"], capture_output=True, timeout=15
                )
                if check.returncode:
                    raise ValueError("Paquet FM‑1 non reconnu")
            destination.parent.mkdir(exist_ok=True)
            atomic_write(destination, package)
        atomic_write(destination.parent / "name.json", json.dumps(name).encode())
        return digest

    def select(self, digest):
        image = self.firmware(digest)
        if not image.is_file():
            raise ValueError("Firmware introuvable")
        if self.active == digest and self.process is not None and self.process.poll() is None:
            return
        if self.device and self.hardware_used:
            raise ValueError("Le banc USB demande un nouveau démarrage pour changer de firmware")
        self.stop()
        self.session = Path(tempfile.mkdtemp(prefix="player-", dir=self.runtime))
        arguments = [
            self.binary, image, "--play", image.with_name("flash.bin"), self.session
        ]
        if self.device:
            arguments.append(self.device)
        with (self.session / "player.log").open("wb") as log:
            self.process = subprocess.Popen(
                arguments, stdin=subprocess.PIPE, stdout=log, stderr=subprocess.STDOUT
            )
        os.set_blocking(self.process.stdin.fileno(), False)
        self.active = digest
        self.hardware_used = self.device is not None
        atomic_write(self.data / "last", digest.encode("ascii"))

    def stop(self):
        if self.process is None:
            return 0
        self.process.stdin.close()
        try:
            self.process.wait(timeout=8)
        except subprocess.TimeoutExpired:
            self.process.kill()
            self.process.wait()
        result = self.process.returncode
        if self.device:
            log = self.session / "player.log"
            print(log.read_text(errors="replace").strip(), flush=True)
        self.process = None
        self.active = None
        return result

    def event(self, event):
        line = command(event)
        if self.process is None or self.process.poll() is not None:
            raise ValueError("Démarre un firmware avant de jouer")
        os.write(self.process.stdin.fileno(), (line + "\n").encode("ascii"))

    def status(self):
        running = self.process is not None and self.process.poll() is None
        view = {"active": self.active, "running": False, "starting": running, "hardware": bool(self.device)}
        if self.active:
            status = self.session / "status.json"
            if running and status.is_file():
                view.update(json.loads(status.read_bytes()), starting=False)
            elif not running:
                log = self.session / "player.log"
                with log.open("rb") as source:
                    source.seek(max(0, log.stat().st_size - 1000))
                    view["error"] = source.read().decode(errors="replace").strip()
        view["firmwares"] = [
            {"id": path.name, "name": self.name(path.name)}
            for path in sorted(self.data.iterdir())
            if DIGEST.fullmatch(path.name) and self.firmware(path.name).is_file()
        ]
        return view


class Handler(BaseHTTPRequestHandler):
    def setup(self):
        super().setup()
        self.connection.settimeout(4)

    def respond(self, code, payload, kind):
        if kind == "application/json":
            payload = json.dumps(payload, ensure_ascii=False).encode()
        self.send_response(code)
        self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(len(payload)))
        self.send_header("Cache-Control", "no-store")
        self.send_header("X-Content-Type-Options", "nosniff")
        self.send_header("Content-Security-Policy", "default-src 'self'; frame-ancestors 'none'")
        self.end_headers()
        self.wfile.write(payload)

    def allowed(self, write=False):
        host = self.headers.get("Host")
        # Also validate Host for localhost connections, including an SSH port forward.
        if host not in self.server.hosts:
            return False
        return not write or (
            self.headers.get("X-Modulox") == "1"
            and self.headers.get("Origin") in (None, f"http://{host}")
        )

    def do_GET(self):
        if not self.allowed():
            self.respond(403, {"error": "Origine refusée"}, "application/json")
            return
        player = self.server.player
        if self.path in ASSETS:
            filename, kind = ASSETS[self.path]
            self.respond(200, (ROOT / filename).read_bytes(), kind)
        elif self.path == "/api/status":
            self.respond(200, player.status(), "application/json")
        elif self.path == "/api/lcd" and player.session and player.active:
            frame = player.session / "lcd.rgb565"
            if frame.is_file():
                self.respond(200, frame.read_bytes(), "application/octet-stream")
            else:
                self.respond(204, b"", "application/octet-stream")
        else:
            self.respond(404, {"error": "Page indisponible"}, "application/json")

    def do_POST(self):
        if not self.allowed(write=True):
            self.respond(403, {"error": "Origine refusée"}, "application/json")
            return
        player = self.server.player
        kind = "application/json"
        try:
            length = int(self.headers.get("Content-Length", -1))
            limit = PACKAGE_LIMIT if self.path == "/api/import" else 4096
            if not 0 <= length <= limit:
                raise ValueError("Taille de requête invalide")
            data = self.rfile.read(length)
            if len(data) != length:
                raise ValueError("Requête incomplète")
            if self.path == "/api/import":
                name = json.loads(self.headers.get("X-Firmware-Name", '""'))
                if not isinstance(name, str):
                    raise ValueError("Nom de firmware invalide")
                digest = player.install(name, data)
                self.respond(201, {"id": digest}, kind)
            elif self.path == "/api/start":
                player.select(json.loads(data))
                self.respond(200, {"ok": True}, kind)
            elif self.path == "/api/event":
                player.event(json.loads(data))
                self.respond(200, {"ok": True}, kind)
            elif self.path == "/api/stop":
                player.stop()
                self.respond(200, {"ok": True}, kind)
            else:
                self.respond(404, {"error": "Commande inconnue"}, kind)
        except (ValueError, subprocess.TimeoutExpired) as error:
            self.respond(400, {"error": str(error)}, kind)
        except OSError:
            self.respond(503, {"error": "Le lecteur ne répond pas"}, kind)

    def log_message(self, _format, *_args):
        pass


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--binary", required=True, type=Path)
    parser.add_argument("--data", type=Path, default=Path.home() / ".local/share/modulox-fm1")
    parser.add_argument("--port", type=int, default=8765)
    parser.add_argument("--device", help="USB serial console of an active Modulox link")
    parser.add_argument("--package", type=Path, help="Import and start a local package")
    parser.add_argument("--seconds", type=int, help="Stop after a timed USB bench session")
    args = parser.parse_args()
    args.data.mkdir(parents=True, exist_ok=True)
    runtime_base = "/dev/shm" if Path("/dev/shm").is_dir() else None
    with (args.data / "launcher.lock").open("a") as lock, tempfile.TemporaryDirectory(
        prefix="modulox-fm1-", dir=runtime_base
    ) as runtime:
        try:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError:
            parser.exit(1, "Un lecteur utilise déjà ce dossier de sauvegarde.\n")
        player = Player(args.binary.resolve(), args.data.resolve(), Path(runtime), args.device)
        with HTTPServer(("127.0.0.1", args.port), Handler) as server:
            server.player = player
            server.hosts = {f"{host}:{server.server_port}" for host in ("127.0.0.1", "localhost")}
            signal.signal(signal.SIGTERM, lambda *_: signal.raise_signal(signal.SIGINT))
            timer = None
            try:
                if args.package:
                    player.select(player.install(args.package.name, args.package.read_bytes()))
                elif (player.data / "last").is_file():
                    player.select((player.data / "last").read_text().strip())
                print(f"Modulox FM-1 control: http://127.0.0.1:{server.server_port}", flush=True)
                if args.seconds:
                    timer = threading.Timer(args.seconds, server.shutdown)
                    timer.daemon = True
                    timer.start()
                server.serve_forever()
            except KeyboardInterrupt:
                pass
            finally:
                if timer:
                    timer.cancel()
                result = player.stop()
            return result


if __name__ == "__main__":
    raise SystemExit(main())
