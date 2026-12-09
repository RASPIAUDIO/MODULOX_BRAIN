import { initializeLanguage, tr } from "./i18n.mjs";
import { applyBands, geometry } from "./device-screen.mjs?v=7";
import { fetchFirmwareImage, validateRelease } from "./firmware.mjs";
import { feluccaRequest, fetchFirmwareInfo, uploadFirmware } from "./protocol.mjs?v=28";
import { readSample } from "./samples.mjs";
import { sloopLoadSample, sloopRecording, sloopSampleLibrary, sloopSampleSlots, sloopSaveRecording, sloopUploadSample } from "./sloop-samples.mjs";

await initializeLanguage();

const $ = name => document.getElementById("felucca-" + name);
const status = message => { $("status").textContent = message; };
const showError = message => {
  $("error").hidden = !message;
  $("error").textContent = message;
};
const vendor = 0x303a, brainProduct = 0x4009, panelProduct = 0x1001;
const model = "modulox-brain-s3-32m16m";
const filters = [brainProduct, panelProduct].map(usbProductId => ({ usbVendorId: vendor, usbProductId }));
const firmwares = { felucca: "Felucca", sloop: "Sloop" };
const releaseCache = new Map();
const firmwareChoice = $("firmware");
const selectedFirmware = () => firmwareChoice.value;
const canToggleDsp = () => device?.mode === "sloop" && [0, 1, 2].includes(device.dspMode);
const isPanel = () => Object.hasOwn(firmwares, device?.mode);
const mappingKey = "modulox.felucca.midi.v1";

let port, device, busy = false, screenTimer, screenJob, screen;
let awaitingMode, priorBrain;
let recording, sampleTimer;
const canvas = $("lcd");
const ctx = canvas.getContext("2d", { alpha: false });
let spec = geometry({ width: 280, height: 240, bandHeight: 8 });

async function loadRelease(mode) {
  if (!Object.hasOwn(firmwares, mode)) throw new Error(tr("Mise à jour incompatible ou manifeste invalide."));
  if (releaseCache.has(mode)) return releaseCache.get(mode);
  const response = await fetch("./firmware/s3-32m16m/" + mode + ".json", { cache: "no-store" });
  if (!response.ok) throw new Error(tr("Le firmware {0} est indisponible.", firmwares[mode]));
  const release = validateRelease(await response.json());
  if (release.model !== model || !release.version.split("-")[1]?.startsWith(mode + "."))
    throw new Error(tr("Mise à jour incompatible ou manifeste invalide."));
  releaseCache.set(mode, release);
  return release;
}

async function refreshChoice() {
  const mode = selectedFirmware();
  render();
  try { await loadRelease(mode); }
  catch (error) { if (mode === selectedFirmware()) showError(error.message); }
  render();
}

function render() {
  const mode = selectedFirmware();
  $("connect").disabled = busy || !navigator.serial;
  $("connect").textContent = port ? tr("Déconnecter") : awaitingMode ? tr("Connecter {0} en USB", firmwares[awaitingMode]) : tr("Connecter en USB");
  firmwareChoice.disabled = busy || Boolean(awaitingMode);
  $("install").textContent = tr("Installer {0}", firmwares[mode]);
  $("install").disabled = busy || isPanel() || !device?.usbUpdate || device.model !== model || device.pendingVerify || !releaseCache.has(mode);
  $("return").hidden = !isPanel();
  $("return").disabled = busy;
  $("dsp").hidden = !canToggleDsp();
  $("dsp").disabled = busy;
  $("dsp").ariaPressed = String(canToggleDsp() && device.dspMode !== 0);
  $("panel").disabled = busy || !isPanel() || !device.ready;
  $("jack-controls").hidden = !Number.isInteger(device?.jackLevel);
  $("session-note").hidden = isPanel() ? device.mode !== "sloop" : mode !== "sloop";
  renderSamples();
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
      if (device.model !== model) status(tr("Felucca et Sloop sont disponibles pour le Modulox Brain 32/16."));
      else if (awaitingMode) status(tr("Brain est actif. Tu peux relancer l’installation de {0}.", firmwares[awaitingMode]));
      else if (device.buildId === priorBrain?.buildId && device.running === priorBrain?.running)
        status(tr("Retour à Brain vérifié."));
      else status(tr("Brain {0} · prêt pour l’installation", device.version));
      awaitingMode = undefined;
      return;
    }
    const until = performance.now() + 2300;
    do {
      device = await readInfo(next);
      if (!isPanel() || device.model !== model || (awaitingMode && device.mode !== awaitingMode))
        throw new Error(tr("Sélectionne le port USB du firmware installé."));
      if (!device.ready) await new Promise(resolve => setTimeout(resolve, 150));
    } while (!device.ready && performance.now() < until);
    const active = firmwares[device.mode];
    if (!device.ready) throw new Error(tr("{0} démarre. Reconnecte le port dans un instant.", active));
    const screenSpec = device.mode === "felucca"
      ? geometry({ width: 280, height: 240, bandHeight: 8 }) : geometry(device);
    if (!screenSpec) throw new Error(tr("Réponse série invalide."));
    if (device.pendingVerify) {
      const release = await loadRelease(device.mode);
      if (device.buildId !== release.buildId || device.version !== release.version)
        throw new Error(tr("La version reçue diffère de celle du configurateur."));
      await feluccaRequest(next, "FLACCEPT");
      device = await readInfo(next);
      if (device.pendingVerify) throw new Error(tr("Le démarrage de {0} reste à confirmer.", active));
    }
    awaitingMode = undefined;
    firmwareChoice.value = device.mode;
    spec = screenSpec;
    canvas.width = spec.width;
    canvas.height = spec.height;
    if (device.jackLevel >= 0) {
      $("jack").value = device.jackLevel;
      $("jack-pct").value = device.jackLevel + " %";
    }
    screen = { frame: ctx.createImageData(spec.width, spec.height), since: 0, first: 0, anchor: 0, changed: false };
    status(tr("{0} connecté · son sur le Modulox", active));
    scheduleScreen();
    if ($("samples").open && samplesSupported()) {
      await refreshLibrary(next);
      await checkRecording(next);
    }
  } catch (error) {
    await disconnect(false);
    throw error;
  }
}

async function disconnect(releaseKeys = true) {
  if (!port) return;
  const previous = port;
  clearTimeout(screenTimer);
  clearTimeout(sampleTimer);
  const remote = releaseKeys && isPanel() && device.ready;
  port = device = screen = undefined;
  recording = undefined;
  $("sample-library").replaceChildren();
  $("sample-status").textContent = "";
  for (const [index, option] of Array.from($("sample-slot").options).entries()) option.textContent = "USR" + (index + 1);
  resetKeys();
  await screenJob?.catch(() => {});
  if (remote) await feluccaRequest(previous, "FLEVENT R 0 0 0").catch(() => {});
  await previous.close().catch(() => {});
  ctx.clearRect(0, 0, spec.width, spec.height);
}

firmwareChoice.onchange = () => { showError(""); return refreshChoice(); };
$("connect").onclick = () => {
  if (busy) return;
  if (port) return action(async () => { await disconnect(); status(tr("Connecte le Modulox en USB.")); });
  const selected = navigator.serial.requestPort({ filters: awaitingMode ? [filters[1], filters[0]] : filters });
  return action(() => connect(selected));
};

$("install").onclick = () => action(async () => {
  const current = port;
  const mode = selectedFirmware();
  if (!current || isPanel()) return;
  const release = await loadRelease(mode);
  const brain = await fetchFirmwareInfo(current);
  if (brain.pendingVerify || brain.busy) throw new Error(tr("Une mise à jour ou une vérification de démarrage est en cours."));
  const firmwareDraft = await fetchFirmwareImage(release, brain);
  priorBrain = brain;
  $("progress").hidden = false;
  $("progress").value = 0;
  try {
    await uploadFirmware(current, firmwareDraft, release.sha256, (done, total) => {
      $("progress").value = done / total;
      status(tr("Installation de {0} · {1} %", firmwares[mode], Math.round(done / total * 100)));
    });
    awaitingMode = mode;
    await disconnect(false);
    status(tr("{0} redémarre. Connecte son nouveau port USB pour terminer l’installation.", firmwares[mode]));
  } finally { $("progress").hidden = true; }
});

$("dsp").onclick = () => action(async () => {
  if (!port || !canToggleDsp() || !device.ready || device.pendingVerify) return;
  const current = port;
  const mode = device.dspMode ? 0 : 1;
  await feluccaRequest(current, "FLDSP " + mode);
  if (port === current) device.dspMode = mode;
});

const sampleStatus = message => { $("sample-status").textContent = message; };
const sampleSlot = () => Number($("sample-slot").value);
const samplesSupported = () => device?.mode === "sloop" && device.samples === true && device.ready;

function renderSamples() {
  $("samples").hidden = !samplesSupported();
  const active = recording?.active === true;
  const storage = device?.sampleStorage === true;
  $("rec").ariaPressed = String(active);
  $("rec").textContent = active ? tr("Arrêter la prise") : tr("Enregistrer le micro");
  $("rec").disabled = busy || device?.sampleStartup === true;
  $("rec-save").disabled = busy || !storage || active || !(recording?.slot >= 0) || recording.saved;
  $("rec-level").value = recording?.peak ?? 0;
  $("sample-slot").disabled = busy || active;
  $("sample-load").disabled = busy || active || !storage || !$("sample-library").value;
  $("sample-import").disabled = busy || active || !storage;
  $("sample-refresh").disabled = busy || active;
}

async function refreshSlots(current) {
  const slots = await sloopSampleSlots(current);
  if (port !== current) return;
  for (const [index, option] of Array.from($("sample-slot").options).entries())
    option.textContent = slots[index]?.label ? `USR${index + 1} · ${slots[index].label}` : `USR${index + 1}`;
}

async function refreshLibrary(current, select = $("sample-library").value) {
  const until = performance.now() + 20000;
  let info = await readInfo(current);
  while (port === current && info.sampleStartup && performance.now() < until) {
    sampleStatus(tr("Ouverture de la bibliothèque Brain…"));
    await new Promise(resolve => setTimeout(resolve, 250));
    if (port !== current) return;
    info = await readInfo(current);
  }
  if (port !== current) return;
  device.sampleStorage = info.sampleStorage;
  device.sampleStartup = info.sampleStartup;
  if (info.sampleStartup) throw new Error(tr("La bibliothèque Brain est encore en cours d’ouverture."));
  sampleStatus("");
  const list = info.sampleStorage ? await sloopSampleLibrary(current) : [];
  if (port !== current) return;
  $("sample-library").replaceChildren(...list.map(({ id, label }) => new Option(label, id)));
  if (list.some(item => item.id === select)) $("sample-library").value = select;
  if (!info.sampleStorage) sampleStatus(tr("La partition samples est indisponible sur le Brain."));
  await refreshSlots(current);
}

async function checkRecording(current) {
  const state = await sloopRecording(current);
  if (port !== current) return;
  recording = state;
  renderSamples();
  if (state.active) {
    sampleStatus(tr("Prise micro en cours · {0} s", (state.frames / 44100).toFixed(1)));
    clearTimeout(sampleTimer);
    sampleTimer = setTimeout(() => checkRecording(current).catch(error => {
      if (port === current) showError(error.message);
    }), 200);
  } else if (state.error) {
    sampleStatus(tr("La prise micro a échoué. Les samples précédents sont disponibles."));
  } else if (state.slot >= 0) {
    sampleStatus(state.saved ? tr("Prise sauvée dans la bibliothèque Brain.") :
      tr("Prise disponible dans USR{0} · {1} s", state.slot + 1, (state.frames / 44100).toFixed(1)));
    await refreshSlots(current);
  }
}

$("samples").ontoggle = () => {
  if ($("samples").open && samplesSupported() && port)
    return action(async () => { const current = port; await refreshLibrary(current); await checkRecording(current); });
};
$("sample-refresh").onclick = () => action(async () => {
  sampleStatus("");
  await refreshLibrary(port);
});
$("sample-library").onchange = renderSamples;
$("sample-load").onclick = () => action(async () => {
  const current = port, slot = sampleSlot();
  await sloopLoadSample(current, slot, $("sample-library").value);
  await refreshSlots(current);
  sampleStatus(tr("Sample disponible dans USR{0}.", slot + 1));
});
$("sample-import").onclick = () => $("sample-file").click();
$("sample-file").onchange = () => {
  const file = $("sample-file").files[0];
  $("sample-file").value = "";
  if (!file || !port) return;
  return action(async () => {
    const current = port, slot = sampleSlot();
    const sample = await readSample(file);
    await sloopUploadSample(current, sample, (done, total) =>
      sampleStatus(tr("Import du WAV · {0} %", Math.round(100 * done / total))));
    await sloopLoadSample(current, slot, sample.id);
    await refreshLibrary(current, sample.id);
    sampleStatus(tr("WAV enregistré dans Brain et disponible dans USR{0}.", slot + 1));
  });
};
$("rec").onclick = () => action(async () => {
  const current = port;
  clearTimeout(sampleTimer);
  await feluccaRequest(current, recording?.active ? "FLRECSTOP" : `FLRECSTART ${sampleSlot()}`);
  await checkRecording(current);
});
$("rec-save").onclick = () => action(async () => {
  const current = port;
  await sloopSaveRecording(current);
  await refreshLibrary(current);
  await checkRecording(current);
});

$("return").onclick = () => action(async () => {
  await feluccaRequest(port, "FLEVENT R 0 0 0").catch(() => {});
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
  if (busy || !isPanel() || !device.ready) return;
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
for (const [index, label] of labels.entries()) {
  addButton($(index < 12 ? "buttons" : "octave"), "K" + index, label);
}

const pitchNames = ["C", "C♯", "D", "D♯", "E", "F", "F♯", "G", "G♯", "A", "A♯", "B"];
let naturals = 0;
for (let key = 0; key < 27; key++) {
  const note = 53 + key;
  const pitch = pitchNames[note % 12];
  const sharp = pitch.includes("♯");
  const id = "N" + key;
  addButton($("keys"), id, pitch + (Math.floor(note / 12) - 1), sharp);
  const button = keys.get(id);
  button.style.gridRow = sharp ? 1 : 2;
  button.style.gridColumn = (sharp ? 2 * naturals : 2 * naturals++ + 1) + " / span 2";
}

function addDial(container, label, step, moveTo) {
  const control = document.createElement("div");
  control.className = "felucca-dial-control";
  const caption = document.createElement("span");
  caption.textContent = label;
  const button = document.createElement("button");
  button.type = "button";
  button.className = "felucca-dial";
  button.setAttribute("aria-label", label);
  button.title = label;
  if (moveTo) {
    button.setAttribute("role", "slider");
    button.setAttribute("aria-valuemin", "0");
    button.setAttribute("aria-valuemax", "1023");
  }
  let drag;
  button.onpointerdown = event => {
    if (event.button !== 0 || drag || button.matches(":disabled")) return;
    event.preventDefault();
    button.focus({ preventScroll: true });
    button.setPointerCapture(event.pointerId);
    drag = { id: event.pointerId, x: event.clientX, y: event.clientY, moved: false };
  };
  button.onpointermove = event => {
    if (drag?.id !== event.pointerId) return;
    const distance = event.clientX - drag.x + drag.y - event.clientY;
    const detents = Math.max(-32, Math.min(32, Math.trunc(distance / 8)));
    if (!detents) return;
    drag.x = event.clientX;
    drag.y = event.clientY;
    drag.moved = true;
    step(detents);
  };
  button.onpointerup = event => {
    if (drag?.id !== event.pointerId) return;
    const tap = !drag.moved;
    drag = undefined;
    if (tap) {
      const bounds = button.getBoundingClientRect();
      step(event.clientX < bounds.left + bounds.width / 2 ? -1 : 1);
    }
  };
  button.onpointercancel = button.onlostpointercapture = () => { drag = undefined; };
  button.addEventListener("wheel", event => {
    if (!event.deltaY || button.matches(":disabled")) return;
    event.preventDefault();
    step(-Math.sign(event.deltaY));
  }, { passive: false });
  button.onkeydown = event => {
    const key = event.key;
    const steps = { ArrowRight: 1, ArrowUp: 1, ArrowLeft: -1, ArrowDown: -1, PageUp: 4, PageDown: -4 };
    if (Object.hasOwn(steps, key)) {
      event.preventDefault();
      step(steps[key]);
    } else if (moveTo && (key === "Home" || key === "End")) {
      event.preventDefault();
      moveTo(key === "Home" ? 0 : 1023);
    }
  };
  button.onclick = event => { if (!moveTo && event.detail === 0) step(event.shiftKey ? -1 : 1); };
  control.append(caption, button);
  container.append(control);
  return button;
}

let master = 576;
const masterDial = addDial($("left-dials"), "Master", steps => setMaster(master + steps * 16), setMaster);
function paintMaster() {
  masterDial.style.setProperty("--turn", (-135 + master * 270 / 1023) + "deg");
  masterDial.setAttribute("aria-valuenow", master);
  masterDial.setAttribute("aria-valuetext", Math.round(master * 100 / 1023) + " %");
}
function setMaster(value) {
  master = Math.max(0, Math.min(1023, value));
  paintMaster();
  send("V", master);
}
paintMaster();
target("V0", "Master");

const encoderLabels = ["Select", "Algorithm", "Presets", "Knob 1", "Knob 2", "Knob 3", "Knob 4"];
const encoders = new Map();
function turnEncoder(index, steps) {
  const encoder = encoders.get(index);
  if (!encoder || !steps) return;
  encoder.angle = (encoder.angle + steps * 15) % 360;
  encoder.dial.style.setProperty("--turn", encoder.angle + "deg");
  send("E", index, steps);
}
for (const index of [0, 2, 1, 3, 4, 5, 6]) {
  const label = encoderLabels[index];
  const dial = addDial($(index < 3 ? "left-dials" : "right-dials"), label, steps => turnEncoder(index, steps));
  encoders.set(index, { dial, angle: 0 });
  target("E" + index, label);
}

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
$("jack").oninput = () => { $("jack-pct").value = $("jack").value + " %"; };
$("jack").onchange = () => send("J", Number($("jack").value));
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
    setMaster(Math.round(value * 1023 / 127));
  } else if (type === 0xb0) {
    const previous = mappedEncoders.get(assignment);
    mappedEncoders.set(assignment, value);
    if (previous !== undefined && value !== previous) turnEncoder(index, Math.sign(value - previous));
  } else if (rawType === 0x90 && value > 0) turnEncoder(index, 1);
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
await refreshChoice();
