#include "DisplayManager.h"

#include "DriveIcons.h"

bool DisplayManager::begin() {
  tft_.init();
  // Landscape, 320 x 240. Rotation 1 and rotation 3 are 180 degrees apart.
  tft_.setRotation(3);
  tft_.fillScreen(TFT_BLACK);
  tft_.setSwapBytes(true);

  stripSprite_.setColorDepth(16);
  stripSprite_.setSwapBytes(false);
  if (stripSprite_.createSprite(HardwareConfig::kScreenWidth, kStripH) == nullptr) {
    return false;
  }

  ready_ = true;
  return true;
}

const uint16_t* DisplayManager::efxIcon(uint8_t model) const {
  // Order matches the MG-30 EFX model numbers and tools/make_icons.py.
  switch (model) {
    case 1: return DriveIcons::kIconDistortionPlus;
    case 2: return DriveIcons::kIconRcBoost;
    case 3: return DriveIcons::kIconAcBoost;
    case 4: return DriveIcons::kIconDistOne;
    case 5: return DriveIcons::kIconTScream;
    case 6: return DriveIcons::kIconBluesDrv;
    case 7: return DriveIcons::kIconMorningDrv;
    case 8: return DriveIcons::kIconEatDist;
    case 9: return DriveIcons::kIconRedDirt;
    case 10: return DriveIcons::kIconCrunch;
    case 11: return DriveIcons::kIconMuffFuzz;
    case 12: return DriveIcons::kIconKatana;
    case 13: return DriveIcons::kIconStSinger;
    case 14: return DriveIcons::kIconRedFuzz;
    case 15: return DriveIcons::kIconTouchWah;
    case 16: return DriveIcons::kIconFullOdHp;
    case 17: return DriveIcons::kIconHorseman;
    case 18: return DriveIcons::kIconNobOdr;
    case 19: return DriveIcons::kIconRivBlueflog;
    case 20: return DriveIcons::kIconTurboOd;
    default: return nullptr;
  }
}

const uint16_t* DisplayManager::eqIcon() const { return DriveIcons::kIconEq; }
