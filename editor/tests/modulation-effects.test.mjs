import assert from "node:assert/strict";
import { readFile } from "node:fs/promises";
import vm from "node:vm";
import { tr } from "../dist/i18n.mjs";
import { offlineCatalog, validatePatch, sharedAudioNodes, modulePaletteGroups, simpleEffectTypes } from "../dist/patch.mjs";
import { packPatch, unpackPatch } from "../dist/patch-files.mjs";
import { effectMemory, estimateResources } from "../dist/resources.mjs";

assert.equal(offlineCatalog.modulationEffects, true);
const source = await readFile(new URL("../dist/app.mjs", import.meta.url), "utf8");
for (const type of ["Phaser", "Flanger"]) {
  const patch = JSON.parse(await readFile(new URL(`../examples/INPUT-${type}.json`, import.meta.url), "utf8"));
  assert.equal(validatePatch(patch, offlineCatalog), "");
  const spec = offlineCatalog.modules.find(m => m.type === type);
  assert.equal(spec.limit, 1); assert.equal(spec.sharedEffect, true);
  assert.equal(spec.inputChannels, 2); assert.equal(spec.outputChannels, 2);
  assert.ok(modulePaletteGroups(offlineCatalog).find(g => g.id === "time").modules.includes(spec));
  assert.ok(sharedAudioNodes(patch, offlineCatalog).has("fx"));
  patch.midiLearn = [["fx", "Rate", 74], ["fx", "Feedback", 71]];
  const restored = (await unpackPatch(await packPatch(patch, { waves: new Map(), samples: new Map() }))).patch;
  assert.equal(validatePatch(restored, offlineCatalog), "");
  assert.deepEqual(restored.modules, patch.modules); assert.deepEqual(restored.midiLearn, patch.midiLearn);
  const duplicate = structuredClone(patch); duplicate.modules.push({ id: "extra", type, parameters: {} });
  assert.notEqual(validatePatch(duplicate, offlineCatalog), "");
  const mono = structuredClone(patch); mono.connections[1][0] = "mic";
  assert.notEqual(validatePatch(mono, offlineCatalog), "");
  for (const p of spec.parameters) {
    const invalid = structuredClone(patch); invalid.modules[2].parameters[p.name] = p.max + 1;
    assert.notEqual(validatePatch(invalid, offlineCatalog), "");
  }
  const ram = estimateResources(patch, offlineCatalog);
  assert.equal(ram.rows.find(r => r.type === type).bytes, type === "Flanger" ? 4096 : 0);
  // Execute the actual UI gate: legacy firmware may edit the draft, but cannot upload it.
  const nodes = new Map(), draft = { key: "draft-fx", patch };
  const context = { midiKeyboard: { setBusy() {} }, deviceScreen: { update() {} }, emulator: { active: false }, busy: "", port: {},
    currentFirmware: null, deviceCatalog: { ...offlineCatalog, modulationEffects: false },
    catalog: { ...offlineCatalog, patchManagement: true }, current: () => draft, activeDraft: () => draft,
    renderFirmware() {}, renderResources() {}, renderSampleDetail() {}, viewport: {}, canUpload: true,
    hasRead: true, tr, drafts: [draft], selection: { kind: "draft" }, navigator: { serial: {} },
    screen: "editor", editorView: "graph", draftStatus: () => "draft", selectedNode: undefined,
    resourceError: () => "", patchSampleError: () => "", factoryAbort: null, cableSource: null, simpleEffectTypes,
    $: id => { if (!nodes.has(id)) nodes.set(id, { setAttribute() {}, toggleAttribute() {} }); return nodes.get(id); } };
  vm.runInNewContext(source.slice(source.indexOf("function renderActions()"), source.indexOf("function samplerUnavailable()")), context);
  context.renderActions(); assert.equal(nodes.get("upload").disabled, true);
  assert.match(nodes.get("upload").title, /Phaser et Flanger/); assert.equal(nodes.get("details").inert, false);
  context.deviceCatalog.modulationEffects = true; context.renderActions(); assert.equal(nodes.get("upload").disabled, false);
}
assert.equal(effectMemory.Flanger.bytes, 4096);
console.log("PASS: Phaser/Flanger stereo/shared routing, limits, MIDI Learn and portable round-trip, RAM, legacy firmware upload gate");
