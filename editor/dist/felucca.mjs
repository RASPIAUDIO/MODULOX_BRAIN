import { initializeLanguage, tr } from "./i18n.mjs";
import { applyBands, geometry } from "./device-screen.mjs";
import { fetchFirmwareImage, validateRelease } from "./firmware.mjs";
import { feluccaRequest, fetchFirmwareInfo, uploadFirmware } from "./protocol.mjs";

await initializeLanguage();

const $ = name => document.getElementById("felucca-" + name);
const status = message => { $("status").textContent = message; };
const showError = message => {
  $("error").hidden = !message;
  $("error").textContent = message;
};
const vendor = 0x303a, brainProduct = 0x4009, feluccaProduct = 0x1001;
const model = "modulox-brain-s3-32m16m";
const filters = [brainProduct, feluccaProduct].map(usbProductId => ({ usbVendorId: vendor, usbProductId }));
const manifestUrl = "./firmware/s3-32m16m/felucca.json";
const mappingKey = "modulox.felucca.midi.v1";

let port, device, release, busy = false, firmwareDraft, screenTimer, screenJob, screen;
let needsFelucca = false, priorBrain;
const ctx = $("lcd").getContext("2d", { alpha: false });
const spec = geometry({ width: 280, height: 240, bandHeight: 8 });

function render() {
  $("connect").disabled = busy || !navigator.serial;
  $("connect").textContent = port ? tr("Déconnecter") : needsFelucca ? tr("Connecter Felucca en USB") : tr("Connecter en USB");
  $("install").disabled = busy || !device?.usbUpdate || device.model !== model || device.pendingVerify || !release;
  $("return").hidden = device?.mode !== "felucca";
  $("return").disabled = busy;
  $("panel").disabled = busy || device?.mode !== "felucca" || !device.ready;
}

async function action(work) {
  if (busy) return;
  busy = true;
  showError("");
  render();
  try { await work(); }
  catch (error) {
    if (error.name !== "NotFoundError") showError(error.message);
  } finally { busy = false; render(); }
}

function readInfo(current) {
  return feluccaRequest(current, "FLINFO", 512).then(bytes => JSON.parse(new TextDecoder().decode(bytes)));
}

async function connect(selected) {
  const next = await selected;
  await next.open({ baudRate: 115200, bufferSize: 16384 });
  port = next;
  try {
    await next.setSignals({ dataTerminalReady: true, requestToSend: false });
    if (next.getInfo().usbProductId === brainProduct) {
      device = await fetchFirmwareInfo(next);
      if (device.model !== model) status(tr("Felucca est disponible pour le Modulox Brain 32/16."));
      else if (needsFelucca) status(tr("Brain est actif. Tu peux relancer l’installation de Felucca."));
      else if (device.buildId === priorBrain?.buildId && device.running === priorBrain?.running)
        status(tr("Retour à Brain vérifié."));
      else status(tr("Brain {0} · prêt pour Felucca", device.version));
      needsFelucca = false;
      return;
    }
    const until = performance.now() + 2300;
    do {
      device = await readInfo(next);
      if (device.mode !== "felucca" || device.model !== model) throw new Error(tr("Sélectionne le port USB de Felucca."));
      if (!device.ready) await new Promise(resolve => setTimeout(resolve, 150));
    } while (!device.ready && performance.now() < until);
    if (!device.ready) throw new Error(tr("Felucca démarre. Reconnecte le port dans un instant."));
    if (device.pendingVerify) {
      if (!release || device.buildId !== release.buildId || device.version !== release.version)
        throw new Error(tr("La version Felucca reçue diffère de celle du configurateur."));
      await feluccaRequest(next, "FLACCEPT");
      device = await readInfo(next);
      if (device.pendingVerify) throw new Error(tr("Le démarrage de Felucca reste à confirmer."));
    }
    needsFelucca = false;
    screen = { frame: ctx.createImageData(spec.width, spec.height), since: 0, first: 0, anchor: 0, changed: false };
    status(tr("Felucca connecté · son sur le Modulox"));
    scheduleScreen();
  } catch (error) {
    await disconnect(false);
    throw error;
  }
}

async function disconnect(releaseKeys = true) {
  if (!port) return;
  const previous = port;
  clearTimeout(screenTimer);
  const remote = releaseKeys && device?.mode === "felucca" && device.ready;
  port = device = screen = undefined;
  resetKeys();
  await screenJob?.catch(() => {});
  if (remote) await feluccaRequest(previous, "FLEVENT R 0 0 0").catch(() => {});
  await previous.close().catch(() => {});
  ctx.clearRect(0, 0, spec.width, spec.height);
}

$("connect").onclick = () => {
  if (busy) return;
  if (port) return action(async () => { await disconnect(); status(tr("Connecte le Modulox en USB.")); });
  const selected = navigator.serial.requestPort({ filters: needsFelucca ? [filters[1], filters[0]] : filters });
  return action(() => connect(selected));
};

$("install").onclick = () => action(async () => {
  const current = port;
  const brain = await fetchFirmwareInfo(current);
  if (brain.pendingVerify || brain.busy) throw new Error(tr("Une mise à jour ou une vérification de démarrage est en cours."));
  firmwareDraft ??= await fetchFirmwareImage(release, brain);
  priorBrain = brain;
  $("progress").hidden = false;
  $("progress").value = 0;
  try {
    await uploadFirmware(current, firmwareDraft, release.sha256, (done, total) => {
      $("progress").value = done / total;
      status(tr("Installation de Felucca · {0} %", Math.round(done / total * 100)));
    });
    needsFelucca = true;
    await disconnect(false);
    status(tr("Felucca redémarre. Connecte son nouveau port USB pour terminer l’installation."));
  } finally { $("progress").hidden = true; }
});

$("return").onclick = () => action(async () => {
  await feluccaRequest(port, "FLEVENT R 0 0 0");
  await feluccaRequest(port, "FLRETURN");
  await disconnect(false);
  status(tr("Brain redémarre. Reconnecte le Modulox en USB."));
});

navigator.serial?.addEventListener("disconnect", event => {
  if (event.target !== port || busy) return;
  void action(async () => { await disconnect(false); status(tr("Modulox USB déconnecté.")); });
});

function scheduleScreen(delay = 0) {
  clearTimeout(screenTimer);
  if (screen && !document.hidden) screenTimer = setTimeout(pollScreen, delay);
}

async function pollScreen() {
  if (!screen || screenJob || document.hidden) return;
  const current = screen;
  screenJob = feluccaRequest(port, `FLSCREEN ${current.since} ${current.first}`, 6 + 2 * spec.bytesPerBand);
  try {
    const data = await screenJob;
    if (current !== screen || !data.length) return;
    const frame = applyBands(data, current.frame, current.first, !current.since, spec);
    if (current.first === 0) current.anchor = frame.revision;
    current.changed ||= frame.changed;
    current.first = frame.next === 255 ? 0 : frame.next;
    if (!current.first) {
      if (current.changed) ctx.putImageData(current.frame, 0, 0);
      current.changed = false;
      current.since = current.anchor;
    }
  } catch (error) {
    if (current === screen) {
      showError(error.message);
      await disconnect(false);
      status(tr("Modulox USB déconnecté."));
      render();
    }
  } finally {
    screenJob = undefined;
    scheduleScreen(screen?.first ? 4 : 120);
  }
}

function send(kind, a = 0, b = 0, c = 0) {
  if (busy || device?.mode !== "felucca" || !device.ready) return;
  const current = port;
  feluccaRequest(current, `FLEVENT ${kind} ${a} ${b} ${c}`).catch(error => {
    if (current === port) showError(error.message);
  });
}

const keys = new Map(), activeKeys = new Map(), mappedEncoders = new Map();
let hold = false, midiAccess, midiInput, learning = false, mappings = {};
try { mappings = JSON.parse(localStorage.getItem(mappingKey)) ?? {}; } catch {}

function resetKeys() {
  activeKeys.clear();
  for (const button of keys.values()) button.classList.remove("active");
}

function releaseAll() {
  resetKeys();
  send("R");
}

function setKey(id, source, down) {
  const active = activeKeys.get(id) ?? new Set();
  const wasDown = active.size > 0;
  if (down) active.add(source);
  else active.delete(source);
  if (active.size) activeKeys.set(id, active);
  else activeKeys.delete(id);
  const isDown = active.size > 0;
  if (wasDown === isDown) return;
  keys.get(id).classList.toggle("active", isDown);
  send(id[0], Number(id.slice(1)), Number(isDown));
}

function keyDown(id, source) {
  if (hold && id[0] === "N") setKey(id, "hold", !activeKeys.get(id)?.has("hold"));
  else setKey(id, source, true);
}

function keyUp(id, source) { setKey(id, source, false); }

function target(id, label) { $("target").add(new Option(label, id)); }

function addButton(container, id, label, sharp = false) {
  const button = document.createElement("button");
  button.type = "button";
  button.textContent = label;
  button.dataset.control = id;
  if (sharp) button.classList.add("sharp");
  button.onpointerdown = event => {
    if (event.button !== 0 || button.matches(":disabled")) return;
    event.preventDefault();
    button.focus({ preventScroll: true });
    button.setPointerCapture(event.pointerId);
    keyDown(id, "pointer:" + event.pointerId);
  };
  for (const name of ["pointerup", "pointercancel", "lostpointercapture"]) {
    button.addEventListener(name, event => keyUp(id, "pointer:" + event.pointerId));
  }
  button.onkeydown = event => {
    if (![" ", "Enter"].includes(event.key)) return;
    event.preventDefault();
    if (!event.repeat) keyDown(id, "button");
  };
  button.onkeyup = event => {
    if (![" ", "Enter"].includes(event.key)) return;
    event.preventDefault();
    keyUp(id, "button");
  };
  button.onblur = () => keyUp(id, "button");
  button.onclick = event => {
    if (event.detail !== 0 || activeKeys.get(id)?.has("button")) return;
    keyDown(id, "click");
    setTimeout(() => keyUp(id, "click"), 65);
  };
  keys.set(id, button);
  container.append(button);
  target(id, label);
}

const labels = ["FX", "SCL", "ENV", "LFO", "EDIT", "GLO", "HOME", "SAVE", "ARP", "SEQ", "PLAY", "REC", "OCT−", "OCT+"];
for (const index of [12, 13, ...Array.from({ length: 12 }, (_, i) => i)]) {
  addButton($("buttons"), "K" + index, labels[index]);
}

const pitchNames = ["C", "C♯", "D", "D♯", "E", "F", "F♯", "G", "G♯", "A", "A♯", "B"];
for (let key = 0; key < 27; key++) {
  const note = 53 + key;
  const pitch = pitchNames[note % 12];
  addButton($("keys"), "N" + key, pitch + (Math.floor(note / 12) - 1), pitch.includes("♯"));
}

const encoderLabels = ["Select", "Algorithm", "Presets", "Knob 1", "Knob 2", "Knob 3", "Knob 4"];
for (const index of [0, 2, 1, 3, 4, 5, 6]) {
  const control = document.createElement("div");
  control.className = "felucca-encoder";
  const label = document.createElement("span");
  label.textContent = encoderLabels[index];
  control.append(label);
  for (const step of [-1, 1]) {
    const button = document.createElement("button");
    button.type = "button";
    button.textContent = step < 0 ? "−" : "+";
    button.setAttribute("aria-label", step < 0 ? tr("{0} diminuer", label.textContent) : tr("{0} augmenter", label.textContent));
    button.onclick = () => send("E", index, step);
    control.append(button);
  }
  target("E" + index, label.textContent);
  $("encoders").append(control);
}
target("V0", "Master");

const piano = ["KeyA", "KeyW", "KeyS", "KeyE", "KeyD", "KeyF", "KeyT", "KeyG", "KeyY", "KeyH", "KeyU", "KeyJ", "KeyK"];
window.addEventListener("keydown", event => {
  const key = piano.indexOf(event.code);
  if ($("panel").disabled || key < 0 || event.repeat || event.ctrlKey || event.metaKey || event.altKey
      || event.target.closest("button,input,select,summary,a,textarea")) return;
  event.preventDefault();
  keyDown("N" + (key + 7), "computer");
});
window.addEventListener("keyup", event => {
  const key = piano.indexOf(event.code);
  if (key >= 0) keyUp("N" + (key + 7), "computer");
});
$("hold").onclick = () => {
  hold = !hold;
  $("hold").setAttribute("aria-pressed", String(hold));
  if (!hold) for (const id of [...activeKeys.keys()]) setKey(id, "hold", false);
};
$("release").onclick = releaseAll;
$("master").oninput = () => send("V", Number($("master").value));
function setSpeaker() {
  send("S", Number($("speaker").value), Number($("speaker-level").value));
}
$("speaker").onchange = setSpeaker;
$("speaker-level").oninput = () => { $("db").value = $("speaker-level").value + " dB"; };
$("speaker-level").onchange = setSpeaker;

function showAssignment() {
  const mapping = mappings[$("target").value];
  $("learn").setAttribute("aria-pressed", String(learning));
  $("assignment").value = learning ? tr("Joue une note ou tourne un contrôleur MIDI.")
    : mapping ? tr("{0} {1} · canal {2}", mapping.type === 0xb0 ? "CC" : tr("Note"), mapping.number, mapping.channel + 1)
      : tr("Sans assignation");
}

function saveAssignments() {
  try { localStorage.setItem(mappingKey, JSON.stringify(mappings)); } catch {}
  showAssignment();
}

function midiEvent({ data }) {
  if ($("panel").disabled) return;
  const [message, number = 0, value = 0] = data;
  const channel = message & 15, rawType = message & 0xf0;
  const type = rawType === 0x80 ? 0x90 : rawType;
  const matches = saved => saved?.type === type && saved.channel === channel && saved.number === number;
  if (learning && (type === 0xb0 || (rawType === 0x90 && value > 0))) {
    for (const [id, saved] of Object.entries(mappings)) if (matches(saved)) delete mappings[id];
    mappings[$("target").value] = { type, channel, number };
    learning = false;
    saveAssignments();
    return;
  }
  const assignment = Object.keys(mappings).find(id => matches(mappings[id]));
  if (!assignment) {
    if ((message >= 0x80 && message <= 0xef) || [0xf8, 0xfa, 0xfb, 0xfc].includes(message)) send("M", message, number, value);
    return;
  }
  const kind = assignment[0], index = Number(assignment.slice(1));
  if (kind === "K" || kind === "N") {
    const down = rawType !== 0x80 && (type === 0xb0 ? value >= 64 : value > 0);
    setKey(assignment, "midi", down);
  } else if (kind === "V") {
    const master = Math.round(value * 1023 / 127);
    $("master").value = master;
    send("V", master);
  } else if (type === 0xb0) {
    const previous = mappedEncoders.get(assignment);
    mappedEncoders.set(assignment, value);
    if (previous !== undefined && value !== previous) send("E", index, Math.sign(value - previous));
  } else if (rawType === 0x90 && value > 0) send("E", index, 1);
}

function attachMidi() {
  if (midiInput) midiInput.onmidimessage = null;
  midiInput = midiAccess.inputs.get($("midi-input").value);
  if (midiInput) midiInput.onmidimessage = midiEvent;
}

function updateMidiInputs() {
  const previous = $("midi-input").value;
  const inputs = [...midiAccess.inputs.values()].filter(input => input.state !== "disconnected");
  $("midi-input").replaceChildren(...inputs.map(input => new Option(input.name, input.id)));
  if (inputs.some(input => input.id === previous)) $("midi-input").value = previous;
  else if (previous) releaseAll();
  $("midi-input").disabled = !inputs.length;
  attachMidi();
}
$("midi").onclick = async () => {
  try {
    if (!navigator.requestMIDIAccess) throw new Error(tr("Ce navigateur ne propose pas Web MIDI."));
    midiAccess ??= await navigator.requestMIDIAccess();
    midiAccess.onstatechange = updateMidiInputs;
    updateMidiInputs();
  } catch (error) { showError(error.message); }
};
$("midi-input").onchange = () => { releaseAll(); attachMidi(); };
$("target").onchange = () => { learning = false; showAssignment(); };
$("learn").onclick = () => { releaseAll(); learning = !learning; showAssignment(); };
$("forget").onclick = () => { delete mappings[$("target").value]; releaseAll(); saveAssignments(); };

document.addEventListener("visibilitychange", () => {
  if (document.hidden) releaseAll();
  scheduleScreen();
});
window.addEventListener("pagehide", releaseAll);
setInterval(() => { if (!document.hidden) send("H"); }, 1000);

showAssignment();
render();
if (!navigator.serial) showError(tr("Web Serial est indisponible. Ouvre le configurateur dans Chrome ou Edge."));
try {
  const response = await fetch(manifestUrl, { cache: "no-store" });
  if (!response.ok) throw new Error(tr("Le firmware Felucca est indisponible."));
  release = validateRelease(await response.json());
  if (release.model !== model) throw new Error(tr("Le firmware Felucca est indisponible."));
} catch (error) { showError(error.message); }
render();
