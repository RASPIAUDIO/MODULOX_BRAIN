# Complete installation of factory firmware

The Firmware panel contains a separate action **Factory Firmware Installation…**, usable in Chrome/Edge, with the same local server or offline Windows ZIP. Python is not needed in the browser. The local copy of esptool-js and the full image are included in the distribution.

This action replaces **the complete flash (16 or 32 MiB depending on the model)** of the Modulox: bootloader, partition table, firmware versions, patches, samples, waveforms and settings. It reproduces the contents of the supplied factory model. The data on the target card is lost. A/B backspace cannot find them. Patch files saved on the computer remain available.

<a name="parcours"></a>

## Course

1. Save the patches to keep on the computer.
2. Open **Factory firmware installation…** and read the warnings.
3. Unplug the USB, hold down the silver encoder, reconnect the USB-C plug at the top middle, then release the encoder. [See the gesture in GIF](modulox-boot.gif).
4. Click **Identify the Modulox in BOOT** and choose its programming port.
5. The editor first identifies the model by its memories and bus type, then loads only the corresponding image and checks it (size, SHA-256, partitioning, boot selection and firmware descriptor). It accepts known configurations 16/8 MiB and 32/16 MiB, and refuses unknown configurations, secure boot, a non-zero encryption counter, or security that it cannot verify. So far no flash bytes are written.
6. Check the displayed MAC, check the acceptance of complete replacement, then enter **DELETE**. Click **Erase and install factory image**.
7. The editor writes to address zero while retaining the image header settings. As the file covers the entire flash, it is replaced, without a separate prior erase command. It then checks the MD5 digest of the assembly on the card, expected in the manifest validated with the binary.
8. After checking, press RESET without BOOT if necessary, then use **Connect via USB** in the editor to check the boot and version.

Scheduling cannot be canceled after it is started. Closing the dialog is blocked during the operation. The browser asks for confirmation before leaving the tab. An interruption after the start of writing can leave a card unbootable: put it back in BOOT and restart this complete installation. Ordinary A/B fetch remains another action.

To program several cards, repeat the identification and confirmation for each Modulox. The DELETE text and box are never carried over from one card to the next. No eFuse or hardware MAC addresses are written.

<a name="image-fournie-et-publication"></a>

## Provided image and publication

The 16/8 image retained is the complete verified copy of the model, firmware 1.2.0 confirmed on A and 1.1.0 confirmed on B, with its data. This is not an application binary intended for the normal **Update** button.

Image 32/16 is reconstructed from its compilation and the resources of the 40 factory presets. It includes its octal bootloader, its two update slots and its 26 MB samples partition. Its first startup must be validated on hardware before using it in series. See `MODELES-MATERIELS.md` in the ZIP or `firmware/BOARDS.md` in the repository.

`python firmware/tools/publish_factory.py <dossier-export-complet>` publishes `editor/dist/factory/latest.json` and `modulox-usine-<version>.bin`. The script checks the SHA-256 of the export and its partitioning and requires a confirmed source, unencrypted and verified against its flash. Public metadata does not contain source MAC, ports, or machine paths. Republish these two files together and rebuild the ZIP with `editor/build-offline.ps1`.

The tests check image validation, hardware checks, consent, absence of any writing during identification, logical erasure of all 16 or 32 MiB, USB verification and cleaning. Destructive runs are tested with a simulated magazine. The model is not reflashed automatically.
