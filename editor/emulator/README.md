# Emulator Core

The configurator runs ESP32-S3 firmware in the browser with [esp32sim](https://github.com/mikroverk/esp32sim), at revision `4b7c61b5d300002189cbc4fe73ff98dddc7e586c`. The `esp32sim.patch` file saves the board and exposes the two I²S channels. `modulox.rs` describes the ST7789 LCD, GPIOs and control bus of the WM8960. Browser MIDI powers the firmware UART MIDI. The codec audio input remains silent in this beta.

To rebuild the files served in `editor/dist`, run `bash editor/emulator/build.sh` under Linux or WSL, with Git, curl and rustup. The script fixes the revision, compiler and SHA-256 of the ROM. It also accepts as an argument the path to `esp32s3_rev0_rom.elf` of an ESP-IDF installation. The kernel and ROM come with their licenses in `editor/dist/modulox-emulator-licenses.txt`.

The browser checks the application's format, template, and checksums. It places it as is in slot A of a verified factory image. The startup is declared ready when the expected build has produced a screen, initialized MIDI and confirmed its OTA slot. Modified sectors of data partitions are persisted in IndexedDB by model, factory image, and binary.
