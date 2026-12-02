const $ = id => document.getElementById(id);
const keys = new Map();
const pointers = new Map();
const latched = new Set();
const computer = new Map();
const midiValues = new Map();
let active = null;
let revision;
let running = false;
let hold = false;
let learning = false;
let midi;
let mappings = {};
try { mappings = JSON.parse(localStorage.getItem('modulox-fm1-midi')) ?? {}; } catch {}

function error(message) {
  $('error').textContent = message;
  $('error').hidden = !message;
}

async function post(path, value, options = {}) {
  const response = await fetch('/api/' + path, {
    method: 'POST',
    body: options.file ?? JSON.stringify(value),
    headers: {
      'X-Modulox': '1',
      ...(options.file ? { 'X-Firmware-Name': JSON.stringify(options.file.name).replace(/[^\x20-\x7e]/g, c => '\\u' + c.charCodeAt(0).toString(16).padStart(4, '0')) } : {}),
    },
    keepalive: options.keepalive,
  });
  const body = await response.json();
  if (!response.ok) throw new Error(body.error);
  return body;
}

function act(operation) {
  error('');
  operation().catch(e => error(e.message));
}

let sending = Promise.resolve();
function send(type, id, value) {
  if (!running) return;
  sending = sending.then(() => post('event', { type, id, value })).catch(e => error(e.message));
}

function setKey(id, down) {
  keys.get(id)?.classList.toggle('active', down);
  send('key', id, down);
}

function release() {
  pointers.clear();
  computer.clear();
  latched.clear();
  for (const key of keys.values()) key.classList.remove('active');
  send('release');
}

function down(id) {
  if (hold && id >= 14) {
    if (latched.delete(id)) setKey(id, false);
    else { latched.add(id); setKey(id, true); }
  } else {
    setKey(id, true);
  }
}

function up(id) {
  if (!hold || id < 14) setKey(id, false);
}

function target(value, title) {
  $('targets').append(new Option(title, value));
}

function keyButton(id, title, container, appearance) {
  const button = document.createElement('button');
  button.type = 'button';
  button.textContent = title;
  if (appearance) button.classList.add(appearance);
  button.addEventListener('pointerdown', event => {
    if (event.button !== 0 || !running || pointers.has(event.pointerId)) return;
    event.preventDefault();
    pointers.set(event.pointerId, id);
    button.setPointerCapture(event.pointerId);
    down(id);
  });
  for (const action of ['pointerup', 'pointercancel', 'lostpointercapture']) {
    button.addEventListener(action, event => {
      if (pointers.delete(event.pointerId)) up(id);
    });
  }
  button.addEventListener('click', event => {
    if (event.detail !== 0 || !running) return;
    down(id);
    if (!hold || id < 14) setTimeout(() => up(id), 65);
  });
  keys.set(id, button);
  container.append(button);
  target('key:' + id, title);
}

['OCT−', 'OCT+', 'FX', 'SCL', 'ENV', 'LFO', 'EDIT', 'GLO', 'HOME', 'SAVE', 'ARP', 'SEQ', 'PLAY', 'REC']
  .forEach((label, index) => keyButton(index, label, $('buttons')));
const pitch = ['C', 'C♯', 'D', 'D♯', 'E', 'F', 'F♯', 'G', 'G♯', 'A', 'A♯', 'B'];
for (let note = 53; note <= 79; note++) {
  const letter = pitch[note % 12];
  keyButton(note - 39, letter + (Math.floor(note / 12) - 1), $('notes'), letter.includes('♯') ? 'sharp' : 'natural');
}
for (const [label, id] of [['Select', 0], ['Presets', 6], ['Algorithm', 1], ['Knob 1', 2], ['Knob 2', 3], ['Knob 3', 4], ['Knob 4', 5]]) {
  const knob = document.createElement('div');
  knob.className = 'encoder';
  knob.append(label);
  const steps = document.createElement('div');
  steps.className = 'steps';
  for (const step of [-1, 1]) {
    const button = document.createElement('button');
    button.type = 'button';
    button.textContent = step < 0 ? '−' : '+';
    button.setAttribute('aria-label', label + (step < 0 ? ' reculer' : ' avancer'));
    button.addEventListener('click', () => send('encoder', id, step));
    steps.append(button);
  }
  knob.append(steps);
  $('encoders').append(knob);
  target('encoder:' + id, label);
}
target('master:0', 'Master');

const keyboard = ['KeyA', 'KeyW', 'KeyS', 'KeyE', 'KeyD', 'KeyF', 'KeyT', 'KeyG', 'KeyY', 'KeyH', 'KeyU', 'KeyJ', 'KeyK'];
window.addEventListener('keydown', event => {
  if (!running || event.repeat || event.ctrlKey || event.metaKey || event.altKey
      || event.target.closest('button, input, select, summary')) return;
  const note = keyboard.indexOf(event.code);
  if (note < 0) return;
  event.preventDefault();
  const id = 21 + note;
  computer.set(event.code, id);
  down(id);
});
window.addEventListener('keyup', event => {
  if (computer.has(event.code)) {
    up(computer.get(event.code));
    computer.delete(event.code);
  }
});
document.addEventListener('visibilitychange', () => {
  if (document.hidden) release();
});
window.addEventListener('pagehide', () => {
  if (running) post('event', { type: 'release' }, { keepalive: true }).catch(() => {});
});
$('hold').onclick = () => {
  hold = !hold;
  $('hold').setAttribute('aria-pressed', hold);
  if (!hold) release();
};
$('release').onclick = release;
$('master').onchange = () => send('master', undefined, Number($('master').value));
function setSpeaker() {
  send('speaker', Number($('speaker-output').value), Number($('speaker-level').value));
}
$('speaker-output').onchange = setSpeaker;
$('speaker-level').oninput = () => { $('speaker-db').textContent = $('speaker-level').value + ' dB'; };
$('speaker-level').onchange = setSpeaker;

function saveMappings() {
  localStorage.setItem('modulox-fm1-midi', JSON.stringify(mappings));
}

function showMapping() {
  const assignment = mappings[$('targets').value];
  $('mapping').textContent = learning ? 'Joue une note ou tourne un contrôleur MIDI.' :
    assignment ? `${assignment.type === 0xb0 ? 'CC' : 'Note'} ${assignment.number} · canal ${assignment.channel + 1}` : 'Sans assignation';
}

function onMidi({ data }) {
  const [status, number, velocity = 0] = data;
  const message = status & 0xf0;
  const type = message === 0x80 ? 0x90 : message;
  const channel = status & 15;
  if (learning && (message === 0xb0 || (message === 0x90 && velocity > 0))) {
    mappings[$('targets').value] = { type, channel, number };
    saveMappings();
    learning = false;
    showMapping();
    return;
  }
  let assigned = false;
  for (const [control, mapping] of Object.entries(mappings)) {
    if (mapping.type !== type || mapping.channel !== channel || mapping.number !== number) continue;
    assigned = true;
    const [kind, index] = control.split(':');
    const id = Number(index);
    if (kind === 'key') {
      setKey(id, velocity > 0 && message !== 0x80);
    } else if (kind === 'master') {
      $('master').value = Math.round(velocity * 1023 / 127);
      send('master', undefined, Number($('master').value));
    } else if (type === 0xb0) {
      const previous = midiValues.get(control);
      midiValues.set(control, velocity);
      const difference = velocity - previous;
      if (previous !== undefined && difference) send('encoder', id, Math.sign(difference));
    } else if (message === 0x90 && velocity > 0) {
      send('encoder', id, 1);
    }
  }
  if (!assigned) send('midi', undefined, [...data].slice(0, 64));
}

$('connect-midi').onclick = () => act(async () => {
  if (!navigator.requestMIDIAccess) throw new Error('Ce navigateur ne propose pas Web MIDI.');
  midi ??= await navigator.requestMIDIAccess({ sysex: false });
  const attach = () => {
    for (const port of midi.inputs.values()) port.onmidimessage = onMidi;
    $('connect-midi').textContent = `${midi.inputs.size} entrée(s) MIDI`;
  };
  midi.onstatechange = attach;
  attach();
});
$('targets').onchange = () => { learning = false; showMapping(); };
$('learn').onclick = () => { learning = !learning; showMapping(); };
$('forget').onclick = () => { delete mappings[$('targets').value]; saveMappings(); showMapping(); };
showMapping();

const canvas = $('lcd').getContext('2d');
const image = canvas.createImageData(240, 240);
async function poll() {
  try {
    const state = await (await fetch('/api/status')).json();
    const select = $('packages');
    const selected = select.value;
    const options = JSON.stringify(state.firmwares);
    if (select.dataset.options !== options) {
      select.replaceChildren(new Option('Choisir un fichier .fwsc', ''));
      for (const entry of state.firmwares) select.add(new Option(entry.name, entry.id));
      select.value = selected || state.active || '';
      select.dataset.options = options;
    }
    if (active !== state.active) {
      revision = undefined;
      canvas.clearRect(0, 0, 240, 240);
      $('speaker-output').value = '0';
    }
    active = state.active;
    if (running && !state.running) release();
    running = !!state.running;
    $('status').textContent = running ? (state.hardware ? 'Modulox USB actif' : 'Aperçu du LCD')
      : state.starting ? 'Démarrage…' : 'En attente';
    if (state.error) error(state.error);
    $('speaker-controls').hidden = !running || !state.speakerControl;
    $('speaker-status').textContent = state.speakerFault ? 'Défaut du codec. Sélectionne Coupé avant de réessayer.'
      : state.speaker ? 'Actif' : '';
    $('midi-status').textContent = state.midiOutput ? 'Jacks MIDI IN et OUT actifs'
      : state.midiInput ? 'Jack MIDI IN actif' : '';
    if (running && state.frameVersion !== revision) {
      const frame = await fetch('/api/lcd');
      if (frame.ok && frame.status !== 204) {
        const pixels = new DataView(await frame.arrayBuffer());
        if (pixels.byteLength === 115200) {
          for (let i = 0; i < 57600; i++) {
            const value = pixels.getUint16(i * 2, true);
            image.data[i * 4] = ((value >> 11) & 31) * 255 / 31;
            image.data[i * 4 + 1] = ((value >> 5) & 63) * 255 / 63;
            image.data[i * 4 + 2] = (value & 31) * 255 / 31;
            image.data[i * 4 + 3] = 255;
          }
          canvas.putImageData(image, 0, 0);
          revision = state.frameVersion;
        }
      }
    }
  } catch (e) {
    $('status').textContent = 'Lecteur inaccessible';
    running = false;
  } finally {
    setTimeout(poll, 170);
  }
}

$('start').onclick = () => act(async () => {
  if (!$('packages').value) throw new Error('Choisis un firmware.');
  await post('start', $('packages').value);
});
$('stop').onclick = () => act(async () => {
  release();
  await sending;
  await post('stop', null);
});
$('upload').onchange = () => act(async () => {
  const file = $('upload').files[0];
  if (!file) return;
  const result = await post('import', null, { file });
  const select = $('packages');
  if (![...select.options].some(option => option.value === result.id)) select.add(new Option(file.name, result.id));
  select.value = result.id;
  $('upload').value = '';
});
setInterval(() => { if (!document.hidden) send('heartbeat'); }, 2500);
poll();
