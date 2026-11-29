import assert from "node:assert/strict";
import { readFile } from "node:fs/promises";
import test from "node:test";
import { boardAssetPath } from "../dist/hardware.mjs";
import { chooseEmulatorBinary, emulatorBoards, emulatorVersions, installVirtualFirmware, otaData, readEmulatorBinary } from "../dist/modulox-emulator-image.mjs";
import { changedSectors, restoreSectors } from "../dist/modulox-emulator-storage.mjs";

const dist = new URL("../dist/", import.meta.url);
const getImage = (board, version) => readFile(new URL(boardAssetPath("firmware", board) + `modulox-${version}.bin`, dist));

test("local application files are preserved and checked for both models", async () => {
  for (const board of emulatorBoards) {
    const other = emulatorBoards.find(profile => profile !== board);
    for (const version of emulatorVersions) {
      const image = await getImage(board, version);
      const file = new File([image], "firmware.bin");
      const binary = await chooseEmulatorBinary(board, "", file);
      assert.equal(binary.version, version);
      assert.deepEqual(binary.bytes, new Uint8Array(image));
      await assert.rejects(readEmulatorBinary(image, other), /incompatible/);

      const modified = Buffer.from(image);
      modified[modified.length - 1] ^= 1;
      await assert.rejects(readEmulatorBinary(modified, board), /incompatible/);

      const flash = new Uint8Array(board.flashBytes);
      installVirtualFirmware(flash, binary.bytes, board);
      assert.deepEqual(flash.subarray(board.ota0, board.ota0 + image.length), binary.bytes);
      assert.equal(flash[board.ota0 + image.length], 0xff);
      assert.equal(flash[board.ota1], 0);
      assert.equal(flash[otaData], 1);
      assert.equal(flash[otaData + 24], 0);
    }
  }
});

test("flash snapshots restore changed data sectors and protect executable slots", () => {
  for (const board of emulatorBoards) {
    const original = new Uint8Array(board.flashBytes);
    const guest = original.slice();
    const savedOffsets = [0x9000, 0x130000, 0x150000, otaData, 0x200000];
    for (const offset of [...savedOffsets, board.ota0]) guest[offset + 92] = 5;

    const changed = changedSectors(original, guest, board);
    assert.deepEqual(changed.map(sector => sector.offset), savedOffsets);
    restoreSectors(original, [...changed, { offset: board.ota0, bytes: changed[0].bytes }], board);
    assert.deepEqual(savedOffsets.map(offset => original[offset + 92]), [5, 5, 5, 5, 5]);
    assert.equal(original[board.ota0 + 92], 0);
  }
});
