import { createEmulatorEngine } from "./modulox-emulator-engine.mjs";
import { otaData } from "./modulox-emulator-image.mjs";
import { changedSectors, flashStorage, restoreSectors } from "./modulox-emulator-storage.mjs";

const hz = 240_000_000;
const pins = { menu: 0, left: 12, center: 1, right: 38, push: 39 };
const scheduler = new MessageChannel();
let machine, board, original, key, expected;
let running = false, ready = false, start, wallAnchor, guestAnchor;
let log = "", version, build, midiReady = false, seenFrame = false, lastFrame, lastSave = 0, saving;
const buttons = [];
const lastRelease = new Map();

function receive(message) {
  if (message instanceof Uint8Array) {
    seenFrame = true;
    lastFrame = message;
    return;
  }
  if (message.t !== "serial") return;
  log = (log + message.data).slice(-12000);
  version = [...log.matchAll(/App version:\s+([^\s\x1b]+)/g)].at(-1)?.[1] ?? version;
  build = [...log.matchAll(/ELF file SHA256:\s+([a-f0-9]+)/g)].at(-1)?.[1] ?? build;
  midiReady ||= log.includes("Modulox Sine USB MIDI ready");
}

function checkBoot(now) {
  if (version && (version !== expected.version || build && !expected.buildId.startsWith(build))) {
    throw new Error(`Firmware exécuté ${version}, image demandée ${expected.version}`);
  }
  const flash = machine.flash();
  const metadata = new DataView(flash.buffer, flash.byteOffset + otaData, 32);
  if (midiReady && seenFrame && build && metadata.getUint32(24, true) === 2) {
    ready = true;
    wallAnchor = now;
    guestAnchor = machine.cycles();
    postMessage({ type: "ready", version });
    return;
  }
  if (now - start > 45_000) throw new Error("Le démarrage du firmware n’a pas été confirmé.");
}

function applyButtons(cycles) {
  while (buttons.length && buttons[0].at <= cycles) {
    const { pin, down } = buttons.shift();
    machine.command({ t: "btn", pin, v: Number(down) });
  }
}

function press(action) {
  if (action === "cw" || action === "ccw") {
    // esp32sim's CLK-first detent is negative with the Modulox A/B pin order.
    machine.command({ t: "knob", d: action === "cw" ? -1 : 1 });
    return;
  }
  if (!Object.hasOwn(pins, action) || buttons.length >= 64) return;
  const pin = pins[action];
  const down = Math.max(machine.cycles(), (lastRelease.get(pin) ?? -hz) + hz * 0.025);
  const up = down + hz * 0.033;
  lastRelease.set(pin, up);
  buttons.push({ pin, down: true, at: down }, { pin, down: false, at: up });
  buttons.sort((a, b) => a.at - b.at);
}

function save() {
  if (!ready || saving) return saving;
  saving = flashStorage(key, "put", changedSectors(original, machine.flash(), board))
    .catch(() => postMessage({ type: "storage-warning" }))
    .finally(() => { saving = undefined; });
  return saving;
}

function tick() {
  if (!running) return;
  try {
    const now = performance.now();
    let cycles = machine.cycles();
    let target = ready ? guestAnchor + (now - wallAnchor + 85) / 1000 * hz : Infinity;
    if (ready && target - cycles > hz / 2) {
      wallAnchor = now;
      guestAnchor = cycles;
      target = cycles + hz * 0.085;
      postMessage({ type: "slow" });
    }
    do {
      applyButtons(cycles);
      if (cycles >= target) break;
      const limit = Math.max(1, Math.floor(Math.min(2_000_000, target - cycles, (buttons[0]?.at ?? Infinity) - cycles)));
      const error = machine.run(limit);
      if (error !== 0) throw new Error(`ESP32-S3 (${error})`);
      machine.drain(receive, pcm => { if (ready) postMessage({ type: "pcm", pcm }, [pcm.buffer]); });
      cycles = machine.cycles();
    } while (performance.now() - now < 10);
    if (!ready) checkBoot(now);
    if (lastFrame) {
      postMessage({ type: "frame", frame: lastFrame }, [lastFrame.buffer]);
      lastFrame = undefined;
    }
    if (ready && now - lastSave >= 4000) {
      lastSave = now;
      save();
    }
    if (cycles < target) scheduler.port2.postMessage(0);
    else setTimeout(tick, 3);
  } catch (error) {
    running = false;
    postMessage({ type: "error", message: error.message, log });
  }
}
scheduler.port1.onmessage = tick;

self.onmessage = async ({ data: message }) => {
  try {
    if (message.type === "start") {
      ({ board, key, expected } = message);
      original = message.flash;
      const flash = original.slice();
      try {
        restoreSectors(flash, await flashStorage(key, "get"), board);
      } catch {
        postMessage({ type: "storage-warning" });
      }
      machine = await createEmulatorEngine(message.wasm, new Uint8Array(message.rom), flash, board, text => {
        log = (log + text + "\n").slice(-12000);
      });
      start = performance.now();
      running = true;
      tick();
    } else if (message.type === "stop") {
      running = false;
      await saving;
      if (machine) {
        await save();
        machine.close();
        machine = undefined;
      }
      postMessage({ type: "stopped" });
    } else if (ready && running) {
      if (message.type === "panel") press(message.action);
      if (message.type === "midi") machine.midi(message.bytes);
    }
  } catch (error) {
    running = false;
    postMessage({ type: "error", message: error.message, log });
  }
};
