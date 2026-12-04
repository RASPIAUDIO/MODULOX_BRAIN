import { tr } from "./i18n.mjs";
import { compareVersions, readFirmwareFile } from "./firmware.mjs";
import { fetchFactoryImage, fetchFactoryRelease } from "./factory-install.mjs";
import { otaCrc } from "./firmware-recovery.mjs";
import { boardAssetPath, boardProfiles } from "./hardware.mjs";

export const emulatorBoards = [boardProfiles["s3-32m16m"], boardProfiles["s3-16m8m"]];
export const emulatorVersions = ["1.9.0-dev", "1.8.0-dev", "1.7.0-dev.1", "1.3.3"];
export const otaData = 0x1f0000;
export const sectorSize = 4096;
const decoder = new TextDecoder();
const hex = bytes => Array.from(bytes, byte => byte.toString(16).padStart(2, "0")).join("");
const sha = async bytes => hex(new Uint8Array(await crypto.subtle.digest("SHA-256", bytes)));

export async function readEmulatorBinary(bytes, board) {
  const invalid = () => new Error(tr("Image ESP32-S3 du Modulox invalide ou incompatible."));
  if (!(bytes instanceof Uint8Array) || bytes.length < 288 || bytes.length > board.slotBytes) throw invalid();
  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  const str = (start, length) => decoder.decode(bytes.subarray(start, start + length)).split("\0")[0];
  if (bytes[0] !== 0xe9 || !bytes[1] || bytes[1] > 16 || view.getUint16(12, true) !== 9 ||
      view.getUint32(32, true) !== 0xabcd5432 || str(80, 32) !== board.project || bytes[23] !== 1) throw invalid();
  const version = str(48, 32);
  compareVersions(version, version);
  let end = 24, checksum = 0xef;
  for (let segment = 0; segment < bytes[1]; segment++) {
    if (end + 8 > bytes.length) throw invalid();
    const size = view.getUint32(end + 4, true);
    end += 8;
    if (end + size > bytes.length) throw invalid();
    for (const byte of bytes.subarray(end, end + size)) checksum ^= byte;
    end += size;
  }
  const footer = end | 15;
  if (footer + 33 !== bytes.length || bytes[footer] !== checksum ||
      hex(bytes.subarray(footer + 1)) !== await sha(bytes.subarray(0, footer + 1))) throw invalid();
  return { bytes, version, buildId: hex(bytes.subarray(176, 208)), sha256: await sha(bytes) };
}

export async function chooseEmulatorBinary(board, version, file, request = fetch) {
  if (file) {
    if (file.name.endsWith(".json")) {
      const { image } = await readFirmwareFile(file);
      return readEmulatorBinary(image, board);
    }
    if (file.size > board.slotBytes) throw new Error(tr("Fichier de firmware trop volumineux."));
    return readEmulatorBinary(new Uint8Array(await file.arrayBuffer()), board);
  }
  if (!emulatorVersions.includes(version)) throw new Error(tr("Version de firmware invalide."));
  const response = await request(boardAssetPath("firmware", board) + `modulox-${version}.bin`);
  if (!response.ok) throw new Error(tr("Le fichier de firmware est indisponible."));
  const binary = await readEmulatorBinary(new Uint8Array(await response.arrayBuffer()), board);
  if (binary.version !== version) throw new Error(tr("Version de firmware invalide."));
  return binary;
}

export function installVirtualFirmware(flash, binary, board) {
  if (flash.length !== board.flashBytes || binary.length > board.slotBytes) throw new Error(tr("Image ESP32-S3 du Modulox invalide ou incompatible."));
  flash.fill(0xff, board.ota0, board.ota0 + board.slotBytes);
  flash.set(binary, board.ota0);
  flash.fill(0xff, otaData, otaData + 2 * sectorSize);
  const record = new DataView(flash.buffer, flash.byteOffset + otaData, sectorSize);
  record.setUint32(0, 1, true);
  record.setUint32(24, 0, true); // ESP_OTA_IMG_NEW. The actual firmware must confirm its boot.
  record.setUint32(28, otaCrc(flash.subarray(otaData, otaData + 4)), true);
  return flash;
}

export async function loadEmulatorFlash(board, binary, request = fetch) {
  const factory = await fetchFactoryRelease(request, board.model);
  const flash = await fetchFactoryImage(factory, request);
  return { flash: installVirtualFirmware(flash, binary.bytes, board), key: `${board.id}:${factory.sha256}:${binary.sha256}` };
}
