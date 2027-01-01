# MG-30 MIDI messages

Status: this file mixes **captured** messages (from this board) and
**documented protocol facts** (community reverse engineering). Every line is
marked with its source. Nothing here is guessed.

## 1. Captured on this board (Chocolate Plus -> ESP32, BLE)

Capture from `/dev/ttyACM0`, 115200 baud. The Chocolate Plus connects as BLE
device `FootCtrlPlus` (address removed). The ESP32 only listens. The
Chocolate Plus also sends the same switch messages to the MG-30 over USB.

| Switch press | BLE message seen by ESP32 | Serial log line |
|---|---|---|
| Switch 1 | `B0 50 00` = CC 80, value 0 | `CC ch= 1 cc= 80 value= 0` -> `SCENE display follows scene 1` |
| Switch 2 | `B0 50 01` = CC 80, value 1 | `CC ch= 1 cc= 80 value= 1` -> `scene 2` |
| Switch 3 | `B0 50 02` = CC 80, value 2 | `CC ch= 1 cc= 80 value= 2` -> `scene 3` |
| Switch 4 (EQ on) | `B0 04 01` = CC 4, value 1 | `CC ch= 1 cc= 4 value= 1` -> `EQ display follows CC 4 = 1` |
| Switch 4 (EQ off) | `B0 04 41` = CC 4, value 65 | `CC ch= 1 cc= 4 value= 65` -> `EQ display follows CC 4 = 65` |

Facts from the capture:

- Channel is 1 (`0xB0`).
- Scene select is **Control Change 80**, values 0, 1, 2. No Program Change was
  sent on a scene switch.
- Switch 4 sends **Control Change 4**. Value 1 = EQ model 1 (6-Band), block
  on. Value 65 = 1 + 64, block off. This matches the MG-30 rule: value =
  model number, plus `0x40` when the block is off.
- Switch 4 does not change CC 80 and does not change the scene.
- The Chocolate Plus did **not** send the drive model, the drive on/off state
  or the preset name on any switch press.

Unverified / not captured yet:

- Program Change for a bank or preset change on the Chocolate Plus (the
  firmware accepts PC from the controller, but no capture was recorded).
- Messages from the MG-30 back to the Chocolate Plus. Unknown.

## 2. MG-30 SysEx preset read (documented, used by this project)

Source: community protocol notes (`bprofitt/nux_gen2_mcp`,
`voronkovd/nux-mg30-mcp`, `naikel/NUXFootSwitch`) and real replies checked in
`test/test_mg30_protocol/test_main.cpp` (`kMg30RealScene1`).

Request (15 bytes), computer or ESP32 USB host -> MG-30:

```
F0 43 58 70 <cmd> 00 <program> <part> 00 00 00 00 00 00 F7
```

| Field | Meaning |
|---|---|
| `43 58 70` | NUX / Cherub vendor bytes |
| `cmd` | `0x0B` = stored preset in the slot, `0x0C` = edit buffer (loaded state) |
| `program` | 0..127 = bank 1..32, slot A..D: `program = (bank-1)*4 + slot` |
| `part` | 0..2 = S1, S2, S3 |

Reply (222 bytes with F0/F7):

```
F0 43 58 70 <cmd> 02 <program> <part> <213 data bytes> F7
```

Decoded fields (see `src/Mg30Protocol.cpp`):

| Slot | Meaning |
|---|---|
| 0..10 | Block model: WAH, CMP, EFX (drive), AMP, EQ, GATE, MOD, DLY, RVB, IR, S/R. Value = model, plus `0x40` when the block is off |
| 94..105 | Signal chain order (block index, 11 = volume block) |
| 106..121 | Preset name, ASCII, up to 16 characters |

Slots are packed in a 7-bit stream: slot `k` starts at bit
`6 + 21*(k/2) + 8*(k%2)`, MSB first.

EFX (drive) model numbers: 1 Distortion+, 2 RC Boost, 3 AC Boost, 4 Dist One,
5 T Scream, 6 Blues Drv, 7 Morning Drv, 8 Eat Dist, 9 Red Dirt, 10 Crunch,
11 Muff Fuzz, 12 Katana, 13 ST Singer, 14 Red Fuzz, 15 Touch Wah,
16 FULL-OD HP, 17 HORSEMAN, 18 NOB ODR, 19 RIV BLUEFLOG COMBO, 20 TURBO OD
(16..20 = GEN2).

EQ model numbers: 1 6-Band, 2 Align, 3 10-Band, 4 Para.

Not decoded yet: knob values. Community notes give knob CC numbers per block
(EFX knobs = CC 18..23). Unknown how the SysEx reply stores knobs.

## 3. MG-30 block switch CC numbers (documented)

From `bprofitt/nux_gen2_mcp` `docs/PROTOCOL.md`: WAH 0, CMP 1, EFX 2, AMP 3,
EQ 4, GATE 5, MOD 6, DLY 7, RVB 8, IR 9, S/R 10. Values use the same rule:
model number, plus `0x40` for off.

This explains CC 4 from switch 4: it is the MG-30 EQ block switch CC.
