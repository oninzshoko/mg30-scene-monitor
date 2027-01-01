# MG-30 Scene Monitor (ESP32-S3)

Read-only monitor for the NUX MG-30, with an M-VAVE Chocolate Plus as the controller.

- The Chocolate Plus stays the controller. It sends scene, drive and EQ switches over BLE.
- The ESP32 shows the current scene, drive and EQ on a 2.8 inch TFT (ILI9341, 240 x 320).
- The ESP32 reads the MG-30 over USB (host). It also relays switch messages from the
  Chocolate Plus to the MG-30. It does not create its own control messages.
- When the MG-30 is not on USB, the screen uses a stored MG-30 preset table.
  The header shows `STORED` so the data is not mistaken for live data.

## Hardware

- ESP32-S3-DevKitC-1 (N8R8 or N16R8)
- 2.8 inch TFT, ILI9341, 240 x 320, SPI (pins in `src/HardwareConfig.h`)
- NUX MG-30 on the ESP32-S3 USB (OTG) port (needs VBUS 5 V and host CC signaling:
  use a USB-C OTG adapter and a powered USB hub)
- M-VAVE Chocolate Plus over BLE

## Build and upload

Use PlatformIO:

```
pio run -e esp32-s3-devkitc-1
pio run -e esp32-s3-devkitc-1 -t upload --upload-port /dev/ttyACM0
pio test -e native
```

Serial monitor: 115200 baud on the UART USB-C port.

## Serial commands

| Command | Action |
| --- | --- |
| `p` | show current bank, preset and last message |
| `g` | read the MG-30 scenes now (USB) |
| `t` | show the demo preset (manual sample data) |
| `x` | clear the demo / MG-30 scene data |
| `s` | scan again and connect |
| `l` | list devices from the last scan |
| `c N` | connect to device N |
| `d` | disconnect (auto-reconnect stops) |
| `a` | toggle auto-connect |
| `i` | show packet and message counters |
| `m [S M]` | drive icon for scene S=1..3, model M=1..20 (0 = clear) |
| `q N` | show stored MG-30 preset N=0..127 (saved; loaded at boot) |
| `h` | show help |

Settings saved in flash (NVS namespace `mg30ui`): `prog` (last shown program) and
`d1..d3` (manual drive icons).

## Layout

- `src/` - firmware
  - `Mg30Protocol` - NUX SysEx messages (0x15 current preset/scene, 0x0C scene read)
  - `Mg30Link` - USB host link to the MG-30: relay queue and monitor poll/read
  - `Mg30PresetTable` - stored MG-30 preset table (128 patches x 3 scenes)
  - `PresetManager` - screen model: live data, stored table fallback, CC overrides
  - `BluetoothManager` - BLE scan/connect to the Chocolate Plus
  - `UIManager`, `DisplayManager`, `DriveIcons` - TFT screen
- `test/` - PlatformIO native unit tests
- `tools/` - helper scripts (preset table generator, icon tools, MG-30 dump/probe)
- `MG30_Analyzer/` - protocol notes, firmware analysis, patch database, drive assets

## Data notes

- Patch names, drive models and EQ models come from the MG-30 patch database in
  `MG30_Analyzer/patch_database/`. Unknown values stay unknown.
- `STORED` in the header means the tiles come from the stored table, not from the
  MG-30 over USB.
