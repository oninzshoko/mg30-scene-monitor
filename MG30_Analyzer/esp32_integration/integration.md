# ESP32 integration of the MG-30 preset data

## What the ESP32 uses

The Chocolate Plus sends these messages to the ESP32 over BLE MIDI:

| Message | Meaning |
| --- | --- |
| PC `P` | The selected MG-30 program, 0..127 (01A = 0, 01B = 1, ...) |
| CC 80 = 0/1/2 | Scene S1/S2/S3 |
| CC 4 = model (+0x40 when off) | EQ block on switch 4 |

The ESP32 has no data link to the MG-30. It finds the drive of the current
patch and scene in a table kept in flash.

## Table

Files: `src/Mg30PresetTable.h`, `src/Mg30PresetTable.cpp`.
Generator: `tools/make_preset_table.py`.
Source: `MG30_Analyzer/patch_database/all_patches.json`, read from the MG-30
over USB MIDI with `tools/mg30_dump.py --all`.

For each program (0..127) and scene (0..2, = SysEx part 0..2):

* drive model: EFX block model number (1..20) and on/off state
* EQ model: EQ block model number (1..4) and on/off state
* preset name (16 characters)

Size: about 3 KB.

The values are the **stored (saved)** presets. Unsaved edits on the MG-30 are
not in the table. The edit buffer read command (0x0C) gave no reply on
firmware 5.0.2 during this extraction.

## Lookup order in `PresetManager::view()`

1. Live MG-30 SysEx data (USB host link), when present.
2. Manual drive model from the serial command `m S M`.
3. Stored preset table for the current program and scene.
4. Default icon (T Scream for drive, 6-Band for EQ), state unknown.

The EQ tile also takes the latest CC 4 (switch 4) value for the current scene.
A scene change (CC 80) looks up the table row of the new scene.

## Verify

* Serial: `q N` shows stored preset N (0..127) on the screen, without the
  Chocolate Plus. Example: `q 1` = 01B "MAIN OD STRAT".
* Serial log line: `UI card: SCENE n drive=<name> (ON/OFF) SW4 EQ=<name> (ON/OFF)`.
* Native tests: `/tmp/pio-venv/bin/pio test -e native`.

## Not done

* Authentic NUX artwork: the icons in `src/DriveIcons.h` are recreated, not
  NUX artwork.
* Knob values are not decoded from the SysEx data.
* Live changes of the drive model on the MG-30 (CC 2) do not update the table.
