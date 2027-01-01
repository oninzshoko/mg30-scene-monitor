#pragma once
#include <TFT_eSPI.h>

#include "HardwareConfig.h"

// Low-level display: TFT driver, bottom strip sprite and the original drive icons.
// It has no preset logic. UIManager draws the screen with it.
class DisplayManager {
 public:
  static constexpr int kIconSize = 64;
  static constexpr int kStripH = 16;

  // Starts the ILI9341 and creates the strip sprite. Returns false on failure.
  bool begin();

  TFT_eSPI& tft() { return tft_; }
  TFT_eSprite& stripSprite() { return stripSprite_; }  // 320 x 16, RGB565

  // 64x64 RGB565 icon for a MG-30 EFX (drive) model number 1..20.
  // Returns nullptr for unknown models (no drive).
  const uint16_t* efxIcon(uint8_t model) const;

  // 64x64 RGB565 icon for the EQ tile.
  const uint16_t* eqIcon() const;

 private:
  TFT_eSPI tft_;
  TFT_eSprite stripSprite_{&tft_};
  bool ready_ = false;
};
