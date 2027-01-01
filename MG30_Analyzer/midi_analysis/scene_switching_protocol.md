# Scene switching protocol

Status: switch messages below were **captured** on this board. Read-back
behaviour of the MG-30 is **not verified** yet.

## 1. What each switch sends

Captured on the BLE link from the Chocolate Plus (`FootCtrlPlus`):

```
Switch 1 -> CC 80 = 0
Switch 2 -> CC 80 = 1
Switch 3 -> CC 80 = 2
Switch 4 -> CC  4 = 1   (EQ model 1 = 6-Band, ON)
Switch 4 -> CC  4 = 65  (EQ model 1, OFF: 1 + 0x40)
```

- Scene select uses **Control Change**, not Program Change and not SysEx.
- CC 80 does not say which drive model the scene has.
- Switch 4 (CC 4) does not change the selected scene.
- A drive bypass would arrive as CC 2 (EFX switch) with the off flag; not
  captured on this unit.

## 2. What the MG-30 does with a scene change

Not measured directly in this session (the MG-30 is not on the capture
link). Documented behaviour, to verify with a USB capture:

- A scene (S1..S3) stores a full block state for the preset (Pro Scene: each
  scene can also have different models). Selecting a scene loads that state,
  so the drive model, its on/off state and its knobs can change.
- The SysEx read uses `part` 0..2 for S1..S3 (command `0x0B` stored preset,
  `0x0C` edit buffer). Our firmware reads S1..S3 this way.
- Community notes (`bprofitt/nux_gen2_mcp` GEN2 notes) warn that "part" is
  not yet proven equal to "scene" for all cases. Test on this unit before
  trusting the table.

## 3. Can the MG-30 report the current configuration back?

| Question | Answer now |
|---|---|
| Does the MG-30 answer a SysEx read over USB? | **Yes** (0x0C edit buffer verified with real data in unit tests). |
| Can the ESP32 send that read in the current wiring? | **No.** The MG-30 USB-C port is plugged into the Chocolate Plus, not the ESP32. |
| Does the Chocolate Plus forward MG-30 data over BLE? | **No.** Captured traffic shows switch messages only. |
| Can the scene or drive be read back from the Chocolate Plus? | **No evidence.** Treat as no. |
| Is there another MG-30 output (MIDI DIN, etc.)? | **No MIDI DIN output** on the MG-30. USB is the only data port. |

## 4. Consequence for the display

The ESP32 has these inputs in the current wiring:

1. Preset change -> Program Change from the controller (the firmware already
   handles it in `PresetManager::onProgramChange`; capture not recorded yet).
2. Scene -> CC 80 = 0/1/2.
3. EQ on/off -> CC 4 = model (+0x40 off).

To show the correct drive artwork, the ESP32 needs a table:

```
patch (program 0..127) x scene (1..3) -> drive model id (1..20) and on/off
```

That table is built once from the MG-30 with `tools/mg30_dump.py` (USB to the
computer) and stored in the ESP32 firmware. The UI keeps reading only CC 80 /
CC 4 / PC, so the transfer method can change later without touching the UI.

Open checks (need the MG-30 on USB):

- Does the MG-30 send PC when a preset changes on the unit itself?
- Is "part" equal to "scene" on this unit's firmware? Compare the dump of
  part 0..2 with the MG-30 screen while pressing switches 1, 2, 3.
- Is there an event when a scene changes from the unit (0x15 report)?
