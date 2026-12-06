# Modulox Firmware Updates

<a name="usage-côté-utilisateur"></a>

## Install an update

On the editor's homepage, connect the Modulox via USB. The Firmware panel displays the installed version, available version, and boot confirmation. **Update** downloads the file published on the same server, checks its contents then requests confirmation before transfer. The same version can be reinstalled. A version proposed by the server which is older than the one installed is blocked. An explicitly chosen file allows a voluntary return to an old compatible version.

**Choose a file** opens a backup `.modulox-fw.json` containing manifest and image. This method works offline, including in the standalone Windows ZIP. No Python tools are needed for ordinary updates. The editor sends the image via the USB CDC already used for patches.

The transfer can be canceled before its final validation. An error, disconnection, or bad SHA drops the location being written and does not select its contents at startup. After validation, the Modulox restarts and the editor tries to reconnect it. If the browser asks you to choose the port again, click on Connect via USB. Success is only announced after rereading the version, full build ID and confirmed status. **Previous version** requests a rollback to the previous valid firmware. It may be factory firmware if no other OTA is valid.

<a name="organisation-de-la-flash-16-mio"></a>

## 16 MiB flash layout

Addresses of old partitions are explicitly preserved.

| Partition | Address | Size | Usage |
| --- | --- | --- | --- |
| nvs | 0x009000 | 24 KiB | Existing settings |
| phy_init | 0x00f000 | 4 KiB | Existing calibration |
| factory | 0x010000 | 1 MiB | Existing backup firmware |
| patches | 0x110000 | 128 KiB | Existing factory presets |
| userpatches | 0x130000 | 128 KiB | Existing personal patches |
| waves | 0x150000 | 640 KiB | Existing waveforms |
| otadata | 0x1f0000 | 8 KiB | Start selection and validation |
| samples | 0x200000 | 10 MiB | Existing samples |
| ota_0 (A) | 0xc00000 | 1.5 MiB | Firmware A |
| ota_1 (B) | 0xd80000 | 1.5 MiB | Firmware B |

The last MiB remains free. The current firmware is always preserved while writing the other location. The 1 MiB factory limit does not prevent future OTA firmwares from reaching 1.5 MiB: ESP-IDF warns if factory is too small but accepts an image that fits in the OTA partitions. The backup factory firmware must continue to fit in its partition.

<a name="confirmation-du-démarrage-et-rollback"></a>

## Start confirmation and rollback

The ESP-IDF bootloader is compiled with `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y`. The firmware calls `esp_ota_set_boot_partition()` only after checking the SHA-256, ESP-IDF validation of the image and completion of the write. The bootloader changes the new image from NEW to PENDING_VERIFY on its first boot.

A waiting image is confirmed after at least five seconds and after:

- access to patch, wave and sample stores, including PSRAM;
- codec configuration without I²C error;
- creation of control tasks;
- installation of TinyUSB, without requiring a computer to be connected;
- at least 100 I²S blocks written, with recent audio writing.

Confirmation uses `esp_ota_mark_app_valid_cancel_rollback()`. If it does not arrive within 30 seconds, a timer causes a restart. A panic, a watchdog reset or a reboot before confirmation also leads the bootloader to reject the pending image. A crash after confirmation does not automatically trigger a rollback: this protection concerns the first start. These checks do not prove sound quality or the absence of any functional bugs.

During a transfer, audio output is silent and note controls are ignored. Recordings, deletions and saves of patches are blocked. Active firmware is never overwritten by the USB protocol.

<a name="première-migration-dun-modulox-existant"></a>

## First migration of an existing Modulox

This step is a separate preparation operation. Older firmwares do not know A/B update commands. The script requires the Python ESP-IDF environment with `esptool` and access to the USB ROM port.

1. Compile normally: `powershell -ExecutionPolicy Bypass -File firmware/idf.ps1 build`.
2. Prepare distribution: `python firmware/tools/release.py`.
3. Close the editor USB connection. Unplug the Modulox, hold down the silver encoder, reconnect the USB, then release the encoder.
4. With Python ESP-IDF, launch `firmware/tools/migrate_ab.py --port COMx`.
5. The script first saves the 16 MiB in `firmware/backups`, with the MAC, SHA-256 and checksums of the protected partitions.
6. It refuses unknown partitioning, non-empty OTA pool, other chip model or corrupted kit. `--check-only` mode prepares and checks the plan without flash writing.
7. It only writes the bootloader, table and application A. It then rereads factory and the data partitions to compare them to the backup.
8. He selects A only after this comparison, writing NEW in the metadata. Reboot with RESET without holding BOOT if necessary.

Migration never launches `erase_flash` and never flashes `patches.bin`. It leaves the old factory firmware intact as a fallback. It only needs to be executed once. A backup reused with `--backup` must come from the same card and have its file `.device.json`. Backups remain private and are excluded from Git and distributed ZIPs.

For a new card in production, the complete ESP-IDF flash can initialize factory and presets. Subsequent client updates go via USB A/B.

<a name="récupération-depuis-chrome"></a>

## Recovery from Chrome

If the firmware stops responding, first choose a released version or update file, then **USB Recovery (BOOT)**. The dialog shows how to hold the silver encoder while USB-C plugging in. After releasing the encoder, select ROM port `303a:1001`.

The module uses a local copy of esptool-js 0.7.1 and pako 2.1.0, with their licenses in `editor/dist/vendor/esptool`. No CDN is used. It controls the ESP32-S3 model, flash size, A/B partitioning addresses and metadata. It keeps the most recent confirmed location, writes the other location and then rereads the image to check the SHA. It only then activates the new image, writing the alternate OTA sector. Factory and data are not written. If the software reset leaves the card in ROM mode, press RESET without BOOT, then reconnect the editor.

Recovery from Chrome does not transform an old partitioning: the initial migration remains necessary. In the workshop, a complete backup and esptool also allow restoration by USB ROM.

<a name="versions-et-publication"></a>

## Versions and release

`firmware/version.txt` is the SemVer version registered in the ESP-IDF descriptor. After compilation, `python firmware/tools/release.py` generates:

- `firmware/releases/<version>`: Image, manifest, standalone file, and migration kit;
- `editor/dist/firmware/latest.json`: version, model, layout, protocol, size, SHA-256, full ELF identifier, binary name and release notes;
- binary and `.modulox-fw.json` file in the same public folder.

Publishing `editor/dist` on the configurator’s HTTPS server is enough to offer this version to connected users. The manifest is consulted without sending the synth version or the patches to the server: the comparison is done in the browser. The standalone ZIP includes the version published at the time it was created. To discover a newer version from an old offline copy, you must obtain a new file or a new copy from the editor.

SHA-256 checks integrity. It does not replace a publication signature. The current system relies on trusted distribution (HTTPS or file provided by the manufacturer). Secure Boot and cryptographic signing are not enabled by this change.

<a name="tests-et-état-de-validation"></a>

## Tests and validation status

Self-tests: `node editor/tests/firmware.test.mjs`, `node editor/tests/firmware-recovery.test.mjs`, `python firmware/tests/migration_test.py` and `node editor/tests/offline.test.mjs`.

Tests carried out on the Modulox ESP32-S3 16 MiB / PSRAM 8 MiB: complete backup, comparison of all partitions protected during migration, first boot confirmed, voluntary abort, incorrect SHA rejected, successful USB transfer to the other location, explicit return to the previous firmware, automatic return after a deliberately unconfirmed image, then reinstallation and confirmation of the production firmware. The 16 patches present were reread after the tests. Chrome read the version and displayed “Up to date”. The last transfer click in Chrome was not automated because the browser control terminated the session due to lack of certainty about the URL. The same transfer protocol has been proven over USB by the CLI client. JavaScript ROM recovery is tested on its offline writing and import plans, but the full hardware procedure still needs validation in Chrome. No physical interruption during writing was caused during these tests.

The CMake option `MODULOX_ROLLBACK_TEST=ON` only creates a test image whose confirmation is intentionally inhibited and the delay reduced to seven seconds. The release generator refuses to publish this configuration. Return to OFF before compiling the output. `tools/usb_update.py --hardware-test --image <production.bin> --rollback-test-image <test.bin>` reproduces the USB tests, but rewrites the OTA locations: workshop use only.
