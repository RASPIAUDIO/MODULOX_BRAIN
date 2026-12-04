import assert from "node:assert/strict";
import test from "node:test";
import { fetchPatches, fetchSampleLibrary } from "../dist/protocol.mjs";

const encode = value => new TextEncoder().encode(value);
const firmware = { version: "1.9.0-dev", usbUpdate: true, pendingVerify: false };
const patch = { version: 3, name: "USB patch", padding: " ".repeat(2300) };
const json = body => `OK ${encode(body).length}\n${body}`;

function fakeDevice(catalogResponse, count, firmwareResponse, patchResponse) {
  let stream;
  const calls = [];
  const port = {
    readable: new ReadableStream({ start(controller) { stream = controller; } }),
    writable: new WritableStream({ write(bytes) {
      const command = new TextDecoder().decode(bytes).trim();
      calls.push(command);
      let response;
      if (command === "CATALOG") response = catalogResponse;
      else if (command === "FWINFO") response = firmwareResponse;
      else if (command === "LIST") {
        response = `OK ${count}\n` + Array.from({ length: count }, (_, i) => `${i} patch-${i}.json\n`).join("");
      } else if (command.startsWith("GET ")) response = patchResponse;
      else throw new Error(`Unexpected command ${command}`);
      const payload = encode(response);
      stream.enqueue(payload.subarray(0, 3));
      stream.enqueue(payload.subarray(3));
    } }),
  };
  return { port, calls };
}

for (const [failure, response] of [["rejected", "ERR\n"], ["malformed", json("42not JSON")]]) {
  test(`firmware update stays available when the catalog is ${failure}`, async () => {
    const { port, calls } = fakeDevice(response, 42, json(JSON.stringify(firmware)), json(JSON.stringify(patch)));
    const result = await fetchPatches(port);
    assert.equal(result.catalog, null);
    assert.deepEqual(result.firmware, firmware);
    assert.equal(result.entries.length, 42);
    assert.deepEqual(result.entries[41].patch, patch);
    assert.deepEqual(calls.slice(0, 3), ["CATALOG", "FWINFO", "LIST"]);
    assert.equal(port.readable.locked, false);
    assert.equal(port.writable.locked, false);
  });
}

test("legacy devices still allow patch reads without CATALOG or FWINFO", async () => {
  const { port } = fakeDevice("ERR\n", 1, "ERR\n", json('{"version":1}'));
  const { catalog, firmware, entries } = await fetchPatches(port);
  assert.equal(catalog, null);
  assert.equal(firmware, undefined);
  assert.equal(entries[0].patch.version, 1);
});

test("invalid patch JSON identifies the failing USB command", async () => {
  const { port } = fakeDevice("ERR\n", 1, "ERR\n", json("42not JSON"));
  await assert.rejects(fetchPatches(port), /JSON.*GET/);
});

test("USB catalogs tolerate a pause while the device reads flash", async ({ mock }) => {
  mock.timers.enable({ apis: ["setTimeout"] });
  let stream;
  const sample = { id: "0123456789abcd", name: "Kick", bytes: 21168 };
  for (const [command, response, read] of [
    ["CATALOG", json('{"modules":[],"maxPatches":64}'), fetchPatches],
    ["SLIST 0", json(JSON.stringify({ items: [sample], next: null })), fetchSampleLibrary],
  ]) {
    const sent = Promise.withResolvers();
    const port = {
      readable: new ReadableStream({ start(controller) { stream = controller; } }),
      writable: new WritableStream({ write(bytes) {
        const request = new TextDecoder().decode(bytes).trim();
        if (request === "LIST") {
          stream.enqueue(encode("OK 0\n"));
          return;
        }
        assert.equal(request, command);
        setTimeout(() => stream.enqueue(encode(response)), 12000);
        sent.resolve();
      } }),
    };
    const pending = read(port);
    await sent.promise;
    mock.timers.tick(12000);
    const result = await pending;
    if (command === "CATALOG") assert.equal(result.catalog.maxPatches, 64);
    else assert.deepEqual(result, [sample]);
    assert.equal(port.readable.locked, false);
    assert.equal(port.writable.locked, false);
  }
});
