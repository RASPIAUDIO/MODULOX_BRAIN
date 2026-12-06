# Firmware 1.1.0

This version is prepared for installation by USB from the editor. The test card is not automatically flashed: it can remain in 1.0.0 until user testing. A/B partitioning and protocol remain the same.

## Navigation

- Modules of the same type follow each other in the menu, without changing their DSP identifiers, connections or MIDI Learn. Blocks without parameters (MIDI, Stereo, Mono) no longer clutter this list.
- The Modules, Categories and Patches lists display five lines of 38 pixels. The settings pages do not change.
- Press encoder: categories. Turn: browse. Central button: enter the category, then load the chosen patch.
- Press the encoder from the patches: return to categories. From categories: return to settings.
- User is always first, even if empty. Other empty categories are hidden. Each category indicates its number of patches.

In the editor, **Patch Settings → Category** chooses User, Bass, Lead, Pads, Keys, Pluck, Arp, FX or Drums. Save the local file and resend the patch to apply the grading on the Modulox. The 40 editor presets are classified. Patches already on the card without category remain in User: no automatic rewriting of data is done by the firmware.

<a name="capacité"></a>

## Capacity

Limit increased from 16 to **64 total patches** including factory samples. The static index increases from approximately 1.25 KiB to 5.25 KiB. Not all JSON is loaded into RAM. Partition `userpatches` remains at 128 KiB and its addresses are unchanged. PCM samples and cycles remain in their separate partitions.

The official ESP-IDF NVS generator validates a bank of 64 patches representing 90,199 bytes of JSON, as well as a bank of 64 copies of the largest preset of 114,048 bytes of JSON. These numbers include the category field, and the generated images fit in 128 KiB with NVS metadata. This is not a guarantee for 64 patches of maximum size: 64 × 4096 bytes does not fit in this partition. The firmware refuses a recording if the places or the flash are exhausted. A later modification enlarging the patches may require deleting one to save space.

The data remains readable by version 1.0 in the event of a rollback. However, this will only display its limit of 16 patches and will ignore the categories. The collation is included in the JSON, without compression format or new partition migration.

<a name="test-de-mise-à-jour"></a>

## Update test

1. Reload the editor, then connect the Modulox again in 1.0.0.
2. The Firmware panel should offer 1.1.0. Click on **Update**. Offline, choose `modulox-1.1.0.modulox-fw.json`.
3. After reboot, check **Installed: 1.1.0 · boot confirmed**.
4. Check the five menu lines and grouped oscillators.
5. Open categories: old patches can be found in User. Send a Bass preset and a Lead preset from the editor to reveal these categories, then load them from the device buttons.

Compilation and testing on PC precedes distribution. Visual validation on the Modulox screen and USB loading of this new version are left to user testing.
