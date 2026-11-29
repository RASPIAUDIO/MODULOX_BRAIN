import { otaData, sectorSize } from "./modulox-emulator-image.mjs";

const ranges = board => [[0x9000, 0x6000], [0x130000, 0xc0000], [otaData, 0x2000], [0x200000, board.sampleBytes]];

export function restoreSectors(flash, sectors, board) {
  for (const sector of sectors ?? []) {
    const { offset, bytes } = sector;
    if (!Number.isInteger(offset) || offset % sectorSize || !(bytes instanceof Uint8Array) || bytes.length !== sectorSize ||
        !ranges(board).some(([start, length]) => offset >= start && offset + sectorSize <= start + length)) continue;
    flash.set(bytes, offset);
  }
}

export function changedSectors(previous, flash, board) {
  const sectors = [];
  const baseWords = new Uint32Array(previous.buffer, previous.byteOffset, previous.byteLength / 4);
  const liveWords = new Uint32Array(flash.buffer, flash.byteOffset, flash.byteLength / 4);
  for (const [start, length] of ranges(board)) {
    for (let offset = start; offset < start + length; offset += sectorSize) {
      for (let index = offset / 4; index < (offset + sectorSize) / 4; index++) {
        if (baseWords[index] === liveWords[index]) continue;
        sectors.push({ offset, bytes: flash.slice(offset, offset + sectorSize) });
        break;
      }
    }
  }
  return sectors;
}

function openDB() {
  return new Promise((resolve, reject) => {
    const request = indexedDB.open("modulox-emulator", 1);
    request.onupgradeneeded = () => request.result.createObjectStore("flash");
    request.onsuccess = () => resolve(request.result);
    request.onerror = () => reject(request.error);
  });
}

export async function flashStorage(key, operation, data) {
  const db = await openDB();
  try {
    return await new Promise((resolve, reject) => {
      const tx = db.transaction("flash", operation === "get" ? "readonly" : "readwrite");
      const store = tx.objectStore("flash");
      const request = operation === "get" ? store.get(key) : operation === "put" ? store.put(data, key) : store.delete(key);
      tx.oncomplete = () => resolve(request.result);
      tx.onabort = tx.onerror = () => reject(tx.error ?? request.error);
    });
  } finally {
    db.close();
  }
}
