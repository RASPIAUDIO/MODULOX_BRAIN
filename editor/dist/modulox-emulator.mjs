import { tr } from "./i18n.mjs";
import { chooseEmulatorBinary, emulatorBoards, emulatorVersions, loadEmulatorFlash } from "./modulox-emulator-image.mjs?v=2";
import { flashStorage } from "./modulox-emulator-storage.mjs";

const asset = path => new URL(`./modulox-emulator${path}`, import.meta.url);

export function initializeModuloxEmulator(panel, update, draw) {
  const byId = id => panel.querySelector(`#emulator-${id}`);
  const model = byId("model"), version = byId("version"), file = byId("file");
  const start = byId("start"), stop = byId("stop"), reset = byId("reset");
  const midi = byId("midi"), midiSelect = byId("midi-input");
  const warning = byId("warning"), diagnostics = byId("diagnostics");
  let active = false, session, access, midiInput;
  let status = "", lastKey;
  const held = new Set();
  for (const board of emulatorBoards) model.add(new Option(board.label, board.id));
  for (const release of emulatorVersions) version.add(new Option(release, release));

  function render() {
    panel.hidden = !active;
    start.disabled = Boolean(session);
    stop.disabled = !session || session.stopping;
    reset.disabled = !lastKey || Boolean(session);
    model.disabled = file.disabled = Boolean(session);
    version.disabled = Boolean(session || file.files[0]);
    midi.disabled = !session?.output || !navigator.requestMIDIAccess;
    midiSelect.hidden = !access;
    midiSelect.disabled = !session?.output;
    update(active, session?.output, status);
  }

  function notify(message) { status = message; render(); }

  function releaseInput() {
    for (const note of held) session?.output?.send([0x80 | (note >> 7), note & 127, 0]);
    held.clear();
  }

  function receiveMIDI(event) {
    const data = event.data;
    const kind = data[0] & 0xf0;
    if (!session?.output || !data.length || data.length > 3 || data[0] === 0xf0) return;
    if (data.length === 3 && (kind === 0x80 || kind === 0x90)) {
      const note = ((data[0] & 15) << 7) | data[1];
      if (kind === 0x90 && data[2]) held.add(note);
      else held.delete(note);
    }
    session?.output?.send(data);
  }

  function selectMIDI() {
    releaseInput();
    midiInput?.removeEventListener("midimessage", receiveMIDI);
    midiInput = access?.inputs.get(midiSelect.value);
    midiInput?.addEventListener("midimessage", receiveMIDI);
  }

  function listMIDI() {
    const previous = midiSelect.value;
    const inputs = [...access.inputs.values()].filter(input => input.state === "connected");
    midiSelect.replaceChildren(new Option(tr("Entrée MIDI"), ""), ...inputs.map(input => new Option(input.name, input.id)));
    midiSelect.value = inputs.some(input => input.id === previous) ? previous : inputs.length === 1 ? inputs[0].id : "";
    selectMIDI();
    render();
  }

  midi.onclick = async () => {
    try {
      if (!access) {
        access = await navigator.requestMIDIAccess();
        access.addEventListener("statechange", listMIDI);
      }
      listMIDI();
    } catch { warning.textContent = tr("Accès MIDI indisponible. Vérifie l’autorisation MIDI du site."); }
  };
  midiSelect.onchange = selectMIDI;
  window.addEventListener("blur", releaseInput);
  document.addEventListener("visibilitychange", () => { if (document.hidden) releaseInput(); });

  async function stopSession() {
    const current = session;
    if (!current || current.stopping) return;
    releaseInput();
    current.stopping = true;
    current.output = undefined;
    render();
    current.abort.abort();
    if (current.worker) {
      await new Promise(resolve => {
        const timer = setTimeout(done, 1500);
        function done() { clearTimeout(timer); resolve(); }
        current.onStop = done;
        current.worker.postMessage({ type: "stop" });
      });
      current.worker.terminate();
    }
    await current.audio?.close().catch(() => {});
    if (session === current) session = undefined;
    render();
  }

  function receive(current, message) {
    if (message.type === "stopped") { current.onStop?.(); return; }
    if (session !== current || current.stopping) return;
    if (message.type === "frame") draw(message.frame);
    if (message.type === "pcm") current.node?.port.postMessage(message.pcm, [message.pcm.buffer]);
    if (message.type === "ready") {
      current.output = {
        state: "connected", name: tr("Modulox émulé"),
        send(data) { current.worker.postMessage({ type: "midi", bytes: new Uint8Array(data) }); },
      };
      notify(tr("Modulox émulé · {0}", message.version));
    }
    if (message.type === "storage-warning") warning.textContent = tr("La sauvegarde locale de l’émulateur est indisponible.");
    if (message.type === "slow") warning.textContent = tr("L’émulation prend du retard sur cet ordinateur.");
    if (message.type === "error") fail(current, `${message.message}\n${message.log ?? ""}`);
  }

  async function fail(current, message) {
    if (session !== current || current.stopping) return;
    diagnostics.textContent = message;
    diagnostics.hidden = false;
    await stopSession();
    notify(tr("Le démarrage de l’émulateur a échoué."));
  }

  start.onclick = async () => {
    if (!active || session) return;
    const current = session = { abort: new AbortController() };
    warning.textContent = "";
    diagnostics.hidden = true;
    lastKey = undefined;
    notify(tr("Démarrage de l’émulateur…"));
    const request = (url, options) => fetch(url, { ...options, signal: current.abort.signal });
    const fetchAsset = async path => {
      const response = await request(asset(path));
      if (!response.ok) throw new Error(path);
      return response.arrayBuffer();
    };
    try {
      current.audio = new AudioContext({ sampleRate: 44100, latencyHint: "interactive" });
      await current.audio.resume();
      const board = emulatorBoards.find(item => item.id === model.value);
      const binary = await chooseEmulatorBinary(board, version.value, file.files[0], request);
      const [{ flash, key }, wasm, rom] = await Promise.all([
        loadEmulatorFlash(board, binary, request), fetchAsset(".wasm"), fetchAsset("-rom.bin"),
        current.audio.audioWorklet.addModule(asset("-audio.mjs")),
      ]);
      if (current.stopping || session !== current) return;
      lastKey = key;
      current.node = new AudioWorkletNode(current.audio, "modulox-emulator", { numberOfInputs: 0, outputChannelCount: [2] });
      current.node.connect(current.audio.destination);
      current.node.port.onmessage = () => {
        warning.textContent = tr("L’émulation prend du retard sur cet ordinateur.");
      };
      current.worker = new Worker(asset("-worker.mjs"), { type: "module" });
      current.worker.onmessage = event => receive(current, event.data);
      current.worker.onerror = error => fail(current, error.message);
      current.worker.postMessage({ type: "start", board, key, expected: { version: binary.version, buildId: binary.buildId }, flash, wasm, rom },
        [flash.buffer, wasm, rom]);
    } catch (error) {
      if (!current.stopping) await fail(current, error.message);
    }
  };
  stop.onclick = async () => { await stopSession(); notify(tr("Émulateur arrêté.")); };
  reset.onclick = async () => {
    if (!lastKey || session || !confirm(tr("Réinitialiser la mémoire de ce firmware émulé ?"))) return;
    try {
      await flashStorage(lastKey, "delete");
      notify(tr("Mémoire virtuelle réinitialisée."));
    } catch { warning.textContent = tr("La sauvegarde locale de l’émulateur est indisponible."); }
  };
  model.onchange = () => { file.value = ""; lastKey = undefined; render(); };
  file.onchange = version.onchange = () => { lastKey = undefined; render(); };

  return {
    get active() { return active; },
    async setActive(value) {
      if (active === value) return;
      active = value;
      if (!active) await stopSession();
      notify(active ? tr("Choisis un firmware puis démarre le Modulox.") : "");
    },
    panelKey(action) {
      if (session?.output) session.worker.postMessage({ type: "panel", action });
    },
  };
}
