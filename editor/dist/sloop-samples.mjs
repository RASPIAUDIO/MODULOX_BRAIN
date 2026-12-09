import { feluccaRequest } from "./protocol.mjs?v=28";
import { sampleChunkBytes } from "./samples.mjs";

const page = 32;
const entryBytes = 48;
const decoder = new TextDecoder();
const storage = { timeout: 30000 };

function entries(bytes) {
  const text = decoder.decode(bytes);
  if (!text) return [];
  return text.slice(0, -1).split("\n").map(line => {
    const [id, label] = line.split("\t");
    return { id, label };
  });
}

export async function sloopSampleLibrary(port) {
  const result = [];
  for (;;) {
    const batch = entries(await feluccaRequest(port, `FLSLIST ${result.length}`, page * entryBytes, storage));
    result.push(...batch);
    if (batch.length < page) return result.sort((a, b) => a.label.localeCompare(b.label));
  }
}

export async function sloopSampleSlots(port) {
  return entries(await feluccaRequest(port, "FLSLOTS", 4 * entryBytes));
}

export function sloopLoadSample(port, slot, id) {
  return feluccaRequest(port, `FLSLOAD ${slot} ${id}`, 0, storage);
}

export async function sloopUploadSample(port, { id, name, pcm }, progress) {
  const label = name.normalize("NFD").replace(/\p{Mark}/gu, "").replace(/[^\x20-\x7e]/g, "_").trim().slice(0, 31);
  await feluccaRequest(port, `FLSBEGIN ${id} ${pcm.byteLength} ${label}`);
  try {
    for (let offset = 0; offset < pcm.byteLength; offset += sampleChunkBytes) {
      const payload = pcm.subarray(offset, offset + sampleChunkBytes);
      await feluccaRequest(port, `FLSCHUNK ${offset} ${payload.byteLength}`, 0, { payload });
      progress?.(offset + payload.byteLength, pcm.byteLength);
    }
    await feluccaRequest(port, "FLSEND", 0, storage);
  } catch (error) {
    await feluccaRequest(port, "FLSABORT").catch(() => {});
    throw error;
  }
}

export async function sloopRecording(port) {
  return JSON.parse(decoder.decode(await feluccaRequest(port, "FLRECSTAT", 128)));
}

export const sloopSaveRecording = port => feluccaRequest(port, "FLRECSAVE", 0, storage);
