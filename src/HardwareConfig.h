#pragma once
#include <stddef.h>
#include <stdint.h>

// All fixed hardware and protocol values live here.
// Phase 1 uses only the Bluetooth values. The TFT values are for Phase 3 and later.
namespace HardwareConfig {

// ---------------------------------------------------------------- Bluetooth ----
static constexpr const char* kDeviceName = "ChocoDisplay";  // name this ESP32 shows on BLE

// BLE MIDI (MIDI over BLE). These UUIDs are from the MIDI over BLE standard.
static constexpr const char* kMidiServiceUuid = "03B80E5A-EDE8-4B33-A751-6CE34EC4C700";
static constexpr const char* kMidiCharacteristicUuid = "7772E5DB-3868-4112-A1A9-F2669D106BF3";

static constexpr uint8_t kPreferredMtu = 247;      // longer packets = less SysEx splitting
static constexpr uint32_t kScanSeconds = 4;        // one scan pass (blocking)
static constexpr uint32_t kReconnectDelayMs = 1500; // wait before the next connect try

// A device is a controller candidate when its name contains one of these parts
// (case does not matter), or when it advertises the BLE MIDI service.
// The Chocolate Plus is "FootCtrlPlus" and does not always advertise the MIDI service.
static constexpr const char* kNameFilters[] = {"footctrl", "chocolate", "mvave", "m-vave"};
static constexpr size_t kNameFilterCount = sizeof(kNameFilters) / sizeof(kNameFilters[0]);

// ------------------------------------------------------ MG-30 mapping ----
// NUX MG-30 control changes (reverse-engineered on firmware 5.0.2).
static constexpr uint8_t kMg30EfxCc = 2;    // EFX (drive) block switch
static constexpr uint8_t kMg30EqCc = 4;     // EQ block switch; value = model 1..4, +64 = off
static constexpr uint8_t kMg30SceneCc = 80; // "Scene" control (values 0/1/2 = S1/S2/S3)

// Value of the Scene CC that selects SCENE 1, SCENE 2 and SCENE 3.
// Default: 0, 1, 2. Check the serial log; change these numbers if your
// Chocolate Plus sends other values for scene 1, 2 and 3.
static constexpr uint8_t kSceneCcValueS1 = 0;
static constexpr uint8_t kSceneCcValueS2 = 1;
static constexpr uint8_t kSceneCcValueS3 = 2;

// ----------------------------------------------------- Display (Phase 3+) ----
// 2.8 inch TFT, 240 x 320 panel used in landscape: 320 x 240, ILI9341.
static constexpr int kScreenWidth = 320;
static constexpr int kScreenHeight = 240;

// Default SPI pins for ESP32-S3-DevKitC-1. Change these to match your wiring.
static constexpr int kTftSclk = 12;
static constexpr int kTftMosi = 11;
static constexpr int kTftMiso = 13;
static constexpr int kTftCs = 10;
static constexpr int kTftDc = 9;
static constexpr int kTftRst = 8;
static constexpr int kTftBacklight = 7;

}  // namespace HardwareConfig
