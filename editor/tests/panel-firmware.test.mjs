import assert from "node:assert/strict";
import { readFile } from "node:fs/promises";
import vm from "node:vm";
import { geometry } from "../dist/device-screen.mjs";
import { validateRelease } from "../dist/firmware.mjs";
import { sloopUploadSample } from "../dist/sloop-samples.mjs";

const source = await readFile(new URL("../dist/felucca.mjs", import.meta.url), "utf8");
const panelCode = source.slice(source.indexOf("const $ ="), source.indexOf("const keys ="));
const model = "modulox-brain-s3-32m16m";
const layout = "ab-1.5m-32m-v1";
const makeRelease = (version, digit) => ({
  model, layout, chip: "esp32s3", protocol: 1, version, size: 1024,
  sha256: digit.repeat(64), buildId: digit.repeat(64), file: "modulox-" + version + ".bin",
});
const releases = {
  felucca: makeRelease("1.7.0-felucca.3", "a"),
  sloop: makeRelease("2.8.5-sloop.1", "b"),
};
const commands = [], installs = [];
const brainInfo = { model, layout, usbUpdate: true, buildId: "brain", running: "ota_0" };
const serialPort = product => ({
  getInfo: () => ({ usbProductId: product }),
  open: async () => {}, setSignals: async () => {}, close: async () => {},
});
let nextPort = serialPort(0x4009);
let active;
let recording = { active: false, error: false, slot: -1, frames: 0, peak: 0, saved: false };
const elements = new Map([
  ["felucca-firmware", { value: "felucca" }],
  ["felucca-lcd", { getContext: () => ({
    createImageData: (width, height) => ({ width, height }), clearRect: () => {},
  }) }],
  ["felucca-sample-slot", { value: "0", options: Array.from({ length: 4 }, () => ({})) }],
  ["felucca-sample-library", { value: "", replaceChildren: () => {} }],
]);
function element(id) {
  if (!elements.has(id)) elements.set(id, {});
  return elements.get(id);
}
const encoder = new TextEncoder();
const ctx = vm.createContext({
  document: { getElementById: element, hidden: true },
  navigator: { serial: { requestPort: async () => nextPort, addEventListener: () => {} } },
  tr: (message, ...values) => message.replace(/\{(\d+)\}/g, (_, i) => values[i]),
  fetch: async url => ({ ok: true, json: async () => releases[url.split("/").at(-1).split(".")[0]] }),
  validateRelease, geometry, TextDecoder, performance,
  setTimeout: () => undefined, clearTimeout: () => {}, resetKeys: () => {},
  fetchFirmwareInfo: async () => brainInfo,
  fetchFirmwareImage: async release => release,
  sloopRecording: async () => recording,
  sloopSampleSlots: async () => [{ label: "Mic" }],
  uploadFirmware: async (_port, release, sha, progress) => {
    installs.push([release.version, sha]);
    progress(1024, 1024);
  },
  feluccaRequest: async (_port, request) => {
    commands.push(request);
    if (request === "FLINFO") return encoder.encode(JSON.stringify(active));
    if (request === "FLACCEPT") active.pendingVerify = false;
    if (request === "FLRECSTART 0") recording = { ...recording, active: true, slot: 0 };
    if (request === "FLRECSTOP") recording = { ...recording, active: false, frames: 44100, peak: 1000 };
    return new Uint8Array();
  },
});
await vm.runInContext("(async () => {\n" + panelCode + "\nawait refreshChoice();\n})()", ctx);

const connect = element("felucca-connect");
const choice = element("felucca-firmware");
const install = element("felucca-install");
const back = element("felucca-return");
const dsp = element("felucca-dsp");
const lcd = element("felucca-lcd");
assert.equal(install.textContent, "Installer Felucca");
choice.value = "sloop";
await choice.onchange();
await connect.onclick();
assert.equal(install.disabled, false);
await install.onclick();
assert.deepEqual(installs[0], [releases.sloop.version, releases.sloop.sha256]);

nextPort = serialPort(0x1001);
active = { ...releases.sloop, mode: "sloop", ready: true, pendingVerify: true,
  width: 240, height: 240, bandHeight: 8, jackLevel: 65, dspMode: 0 };
await connect.onclick();
assert.equal(lcd.width, 240);
assert.equal(active.pendingVerify, false);
assert.equal(back.hidden, false);
assert.equal(install.disabled, true);
assert.equal(dsp.hidden, false);
assert.equal(dsp.ariaPressed, "false");
assert.equal(element("felucca-samples").hidden, true);
await dsp.onclick();
assert.equal(commands.at(-1), "FLDSP 1");
assert.equal(dsp.ariaPressed, "true");
await dsp.onclick();
assert.equal(commands.at(-1), "FLDSP 0");
assert.equal(dsp.ariaPressed, "false");
await back.onclick();
assert.ok(commands.includes("FLRETURN"));

choice.value = "felucca";
await choice.onchange();
nextPort = serialPort(0x4009);
await connect.onclick();
await install.onclick();
assert.deepEqual(installs[1], [releases.felucca.version, releases.felucca.sha256]);

nextPort = serialPort(0x1001);
active = { ...releases.felucca, mode: "felucca", ready: true, pendingVerify: true, buildId: "wrong" };
await connect.onclick();
assert.equal(active.pendingVerify, true);
assert.equal(commands.filter(cmd => cmd === "FLACCEPT").length, 1);
active.buildId = releases.felucca.buildId;
await connect.onclick();
assert.equal(active.pendingVerify, false);
assert.equal(lcd.width, 280);
assert.equal(dsp.hidden, true);
assert.equal(element("felucca-samples").hidden, true);

await back.onclick();
nextPort = serialPort(0x1001);
active = { ...releases.sloop, mode: "sloop", ready: true, pendingVerify: false, samples: true, sampleStorage: true,
  width: 240, height: 240, bandHeight: 8, jackLevel: 65, dspMode: 0 };
await connect.onclick();
const microphone = element("felucca-rec");
assert.equal(element("felucca-samples").hidden, false);
await microphone.onclick();
assert.equal(commands.at(-1), "FLRECSTART 0");
assert.equal(microphone.ariaPressed, "true");
await microphone.onclick();
assert.equal(commands.at(-1), "FLRECSTOP");
assert.equal(microphone.ariaPressed, "false");
assert.equal(element("felucca-rec-save").disabled, false);
assert.equal(element("felucca-sample-slot").options[0].textContent, "USR1 · Mic");

// Binary WAV payload must follow the ready frame, including bytes that look like line breaks.
let rx;
const received = [];
const utf8 = new TextDecoder();
const devicePort = {
  readable: new ReadableStream({ start(controller) { rx = controller; } }),
  writable: new WritableStream({
    write(data) {
      received.push(data.slice());
      const request = utf8.decode(data);
      rx.enqueue(encoder.encode(request.startsWith("FLSCHUNK ") ? "FL READY\n" : "FL OK 0\n"));
    },
  }),
};
const pcm = Uint8Array.from({ length: 4100 }, (_, i) => i % 256);
const progress = [];
await sloopUploadSample(devicePort, { id: "0123456789abcd", name: "Essai été", pcm }, done => progress.push(done));
assert.equal(utf8.decode(received[0]), "FLSBEGIN 0123456789abcd 4100 Essai ete\n");
assert.equal(utf8.decode(received[1]), "FLSCHUNK 0 4096\n");
assert.deepEqual(received[2], pcm.slice(0, 4096));
assert.equal(utf8.decode(received[3]), "FLSCHUNK 4096 4\n");
assert.deepEqual(received[4], pcm.slice(4096));
assert.equal(utf8.decode(received[5]), "FLSEND\n");
assert.deepEqual(progress, [4096, 4100]);
