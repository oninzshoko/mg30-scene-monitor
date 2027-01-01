#include "UIManager.h"

#include <stdio.h>
#include <string.h>

#include "Logger.h"

namespace {

// Layout (320 x 240, landscape).
const int kHeaderH = 40;
const int kCardX = 2;
const int kCardY = 42;
const int kCardW = 316;
const int kCardH = 176;
const int kDriveW = 208;                 // left part of the card: current scene drive
const int kEqX = kCardX + kDriveW;       // 210, vertical divider and EQ part start
const int kEqW = kCardW - kDriveW;       // 108
const int kStatusY = 224;

// Colours (RGB565).
const uint16_t kColorBg = 0x0841;        // screen background
const uint16_t kColorHeader = 0x10A3;    // top bar
const uint16_t kColorTile = 0x18E5;      // card background
const uint16_t kColorBorder = 0x3A8A;    // divider line and plain borders
const uint16_t kColorAccent = 0xFDA0;    // card border (amber)
const uint16_t kColorText = 0xFFFF;
const uint16_t kColorDim = 0x8410;
const uint16_t kColorOn = 0x2C69;        // green badge
const uint16_t kColorOff = 0x4A49;       // grey badge
const uint16_t kColorWarn = 0xFB60;      // amber text

uint32_t hashStart() { return 2166136261u; }
uint32_t hashByte(uint32_t h, uint8_t b) { return (h ^ b) * 16777619u; }
uint32_t hashString(uint32_t h, const char* s) {
  while (s != nullptr && *s != '\0') {
    h = hashByte(h, (uint8_t)*s++);
  }
  return hashByte(h, 0);
}

void drawBadge(TFT_eSPI& t, int x, int y, int w, int h, bool valid, bool onKnown, bool on) {
  const bool lit = valid && onKnown && on;
  t.fillRoundRect(x, y, w, h, 4, lit ? kColorOn : kColorOff);
  t.setTextDatum(MC_DATUM);
  t.setTextFont(1);
  t.setTextColor(kColorText);
  t.drawString((valid && onKnown) ? (on ? "ON" : "OFF") : "--", x + w / 2, y + h / 2);
}

// Dim pedal outline for the empty state (no MG-30 data yet). It shows the
// icon style of the card without inventing a drive model.
void drawEmptyPedal(TFT_eSPI& t, int x, int y, int s, bool eq) {
  const int bx = x + s / 8;
  const int by = y + s / 16;
  const int bw = s - s / 4;
  const int bh = s - s / 8;
  t.fillRoundRect(bx, by, bw, bh, s / 12, kColorTile);
  t.drawRoundRect(bx, by, bw, bh, s / 12, kColorBorder);
  t.drawRoundRect(bx + 1, by + 1, bw - 2, bh - 2, s / 12, kColorBorder);
  if (eq) {
    // Four vertical sliders.
    for (int i = 0; i < 4; ++i) {
      const int sx = bx + bw * (i + 1) / 5;
      t.drawFastVLine(sx, by + bh / 6, bh * 7 / 12, kColorBorder);
      const int knobY = by + bh / 6 + bh * 7 / 12 * (i * 2 + 1) / 8;
      t.fillCircle(sx, knobY, s / 14, kColorDim);
    }
  } else {
    // Three knobs and a footswitch.
    for (int i = 0; i < 3; ++i) {
      const int kx = bx + bw * (i + 1) / 4;
      const int ky = by + bh / 4;
      t.fillCircle(kx, ky, s / 12, kColorDim);
      t.fillCircle(kx, ky, s / 24, kColorTile);
      t.drawFastVLine(kx, ky - s / 12, s / 12, kColorTile);
    }
    t.fillCircle(x + s / 2, by + bh * 4 / 5, s / 12, kColorDim);
    t.fillCircle(x + s / 2, by + bh * 4 / 5, s / 24, kColorTile);
  }
  // "no data" label on a small plate in the middle.
  t.fillRect(x + s / 2 - s / 4, y + s / 2 - s / 16, s / 2, s / 8, kColorTile);
  t.setTextDatum(MC_DATUM);
  t.setTextFont(1);
  t.setTextColor(kColorDim);
  t.drawString("no data", x + s / 2, y + s / 2);
}

}  // namespace

void UIManager::begin() {
  display_.tft().fillScreen(kColorBg);
  haveRendered_ = false;
}

void UIManager::drawHeader(const BoardView& view, bool bluetoothConnected,
                           bool mg30LinkConnected) {
  TFT_eSPI& t = display_.tft();
  t.fillRect(0, 0, HardwareConfig::kScreenWidth, kHeaderH, kColorHeader);

  // Line 1: link status and preset position.
  t.setTextFont(1);
  t.setTextDatum(TL_DATUM);
  t.setTextColor(bluetoothConnected ? kColorOn : kColorOff, kColorHeader);
  t.drawString(bluetoothConnected ? "BLE OK" : "BLE --", 4, 3);

  // MG-30: green = linked and scene data read, amber = linked but no data yet.
  const uint16_t mgColor = mg30LinkConnected ? (view.mg30Data ? kColorOn : kColorWarn) : kColorDim;
  t.setTextColor(mgColor, kColorHeader);
  t.drawString(mg30LinkConnected ? "MG-30" : "MG --", 46, 3);

  char position[12] = "P --";
  if (view.hasPreset && view.bank >= 0 && view.slot >= 0) {
    snprintf(position, sizeof(position), "P %02d%c", view.bank + 1, 'A' + view.slot);
  }
  t.setTextDatum(TR_DATUM);
  t.setTextFont(2);
  t.setTextColor(kColorText, kColorHeader);
  t.drawString(position, HardwareConfig::kScreenWidth - 4, 0);

  // Line 2: preset name, or the source label when there is no real data.
  char name[40];
  if (view.demo) {
    snprintf(name, sizeof(name), "DEMO  %s", view.presetName);
  } else if (view.mg30Data) {
    snprintf(name, sizeof(name), "%s", view.presetName);
  } else if (view.hasPreset) {
    // Preset name from the stored MG-30 preset table, when one is known.
    if (view.presetName[0] != '-' && view.presetName[0] != '\0') {
      if (view.tableData) {
        snprintf(name, sizeof(name), "STORED  %s", view.presetName);
      } else {
        snprintf(name, sizeof(name), "%s", view.presetName);
      }
    } else {
      snprintf(name, sizeof(name), "Preset %u  (no MG-30 data)", view.program);
    }
  } else {
    snprintf(name, sizeof(name), "Waiting for MG-30...");
  }
  t.setTextDatum(TL_DATUM);
  t.setTextFont(2);
  t.setTextColor(view.demo ? kColorWarn : kColorText, kColorHeader);
  // Shrink to fit when the text is too long.
  while (t.textWidth(name) > HardwareConfig::kScreenWidth - 10 && strlen(name) > 4) {
    name[strlen(name) - 1] = '\0';
  }
  t.drawString(name, 4, 20);
}

// Draws a 64 x 64 RGB565 icon at a whole-number scale (2 = 128 x 128).
// One row of the icon is copied into a small line buffer and written twice
// per source row, so no large sprite is needed.
void UIManager::drawIconScaled(const uint16_t* icon, int x, int y, int scale) {
  TFT_eSPI& t = display_.tft();
  const int size = DisplayManager::kIconSize;
  uint16_t row[DisplayManager::kIconSize * 2];
  t.setSwapBytes(true);
  for (int r = 0; r < size; ++r) {
    for (int c = 0; c < size; ++c) {
      const uint16_t px = icon[r * size + c];
      for (int s = 0; s < scale; ++s) {
        row[c * scale + s] = px;
      }
    }
    for (int s = 0; s < scale; ++s) {
      t.pushImage(x, y + r * scale + s, size * scale, 1, row);
    }
  }
}

void UIManager::drawCard(const BoardView& view) {
  TFT_eSPI& t = display_.tft();
  t.setSwapBytes(true);

  // Card frame.
  t.fillRect(kCardX, kCardY, kCardW, kCardH, kColorTile);
  t.drawRect(kCardX, kCardY, kCardW, kCardH, kColorAccent);
  t.drawRect(kCardX + 1, kCardY + 1, kCardW - 2, kCardH - 2, kColorAccent);
  t.drawFastVLine(kEqX, kCardY + 6, kCardH - 12, kColorBorder);

  // ------------------------------------------------- left: current scene drive ----
  const int sceneIndex = (view.currentScene >= 0 && view.currentScene < 3) ? view.currentScene : 0;
  const EffectTile& drive = view.scenes[sceneIndex];
  logLine("UI     card: SCENE %d  drive=%s (%s)  SW4 EQ=%s (%s)", sceneIndex + 1,
          drive.valid ? drive.name : "--",
          drive.valid ? (drive.onKnown ? (drive.on ? "ON" : "OFF") : "--") : "--",
          view.eq.valid ? view.eq.name : "--",
          view.eq.valid ? (view.eq.onKnown ? (view.eq.on ? "ON" : "OFF") : "--") : "--");

  // Small "SCENE" label with a big scene number next to it.
  t.setTextDatum(TL_DATUM);
  t.setTextFont(2);
  t.setTextColor(kColorText);
  t.drawString("SCENE", kCardX + 6, kCardY + 7);
  char sceneNumber[4];
  snprintf(sceneNumber, sizeof(sceneNumber), "%d", sceneIndex + 1);
  t.setTextFont(4);
  t.drawString(sceneNumber, kCardX + 50, kCardY + 2);

  drawBadge(t, kCardX + kDriveW - 44 - 6, kCardY + 5, 44, 18, drive.valid, drive.onKnown, drive.on);

  // Big drive icon (128 x 128).
  const int iconSize = DisplayManager::kIconSize * 2;
  const int ix = kCardX + (kDriveW - iconSize) / 2;
  const int iy = kCardY + 28;
  const uint16_t* icon = drive.valid ? display_.efxIcon(drive.model) : nullptr;
  if (icon != nullptr) {
    drawIconScaled(icon, ix, iy, 2);
  } else if (drive.valid) {
    // Model has no icon yet (for example a new GEN2 drive model).
    t.fillRect(ix, iy, iconSize, iconSize, TFT_BLACK);
    t.setTextDatum(MC_DATUM);
    t.setTextFont(2);
    t.setTextColor(kColorWarn);
    t.drawString("?", ix + iconSize / 2, iy + iconSize / 2);
  } else {
    drawEmptyPedal(t, ix, iy, iconSize, false);
  }

  // Drive model name under the icon.
  char name[20];
  snprintf(name, sizeof(name), "%s", drive.valid ? drive.name : "--");
  t.setTextDatum(MC_DATUM);
  t.setTextFont(2);
  if (t.textWidth(name) > kDriveW - 12) {
    t.setTextFont(1);
    t.setTextSize(2);
  }
  while (t.textWidth(name) > kDriveW - 12 && strlen(name) > 2) {
    name[strlen(name) - 1] = '\0';
  }
  t.setTextColor(drive.valid ? kColorText : kColorDim);
  t.drawString(name, kCardX + kDriveW / 2, kCardY + kCardH - 12);
  t.setTextSize(1);

  // ------------------------------------------------- right: EQ on switch 4 ----
  const EffectTile& eq = view.eq;
  t.setTextDatum(TL_DATUM);
  t.setTextFont(2);
  t.setTextColor(kColorText);
  t.drawString("SW 4", kEqX + 8, kCardY + 5);
  drawBadge(t, kCardX + kCardW - 36 - 6, kCardY + 5, 36, 18, eq.valid, eq.onKnown, eq.on);

  t.setTextFont(2);
  t.setTextColor(kColorDim);
  t.drawString("EQ", kEqX + 8, kCardY + 27);

  // EQ icon (64 x 64) and model name.
  const int eqBoxX = kEqX + (kEqW - DisplayManager::kIconSize) / 2;
  const int eqBoxY = kCardY + 52;
  if (eq.valid) {
    t.setSwapBytes(true);
    t.pushImage(eqBoxX, eqBoxY, DisplayManager::kIconSize, DisplayManager::kIconSize,
                display_.eqIcon());
  } else {
    drawEmptyPedal(t, eqBoxX, eqBoxY, DisplayManager::kIconSize, true);
  }

  char eqName[16];
  snprintf(eqName, sizeof(eqName), "%s", eq.valid ? eq.name : "--");
  t.setTextDatum(MC_DATUM);
  t.setTextFont(2);
  while (t.textWidth(eqName) > kEqW - 10 && strlen(eqName) > 2) {
    eqName[strlen(eqName) - 1] = '\0';
  }
  t.setTextColor(eq.valid ? kColorText : kColorDim);
  t.drawString(eqName, kEqX + kEqW / 2, kCardY + kCardH - 24);
}

void UIManager::drawStatus(const char* text) {
  TFT_eSprite& s = display_.stripSprite();
  s.setSwapBytes(false);
  s.fillSprite(kColorBg);
  s.setTextDatum(ML_DATUM);
  s.setTextFont(1);
  s.setTextColor(kColorDim);

  char line[48];
  snprintf(line, sizeof(line), "%s", text != nullptr && text[0] != '\0' ? text : "-");
  while (s.textWidth(line) > HardwareConfig::kScreenWidth - 8 && strlen(line) > 2) {
    line[strlen(line) - 1] = '\0';
  }
  s.drawString(line, 4, DisplayManager::kStripH / 2);
  s.pushSprite(0, kStatusY);
}

void UIManager::render(const BoardView& view, bool bluetoothConnected, bool mg30LinkConnected,
                       const char* lastMessage) {
  // Header (links, preset position, preset name).
  uint32_t headerHash = hashStart();
  headerHash = hashByte(headerHash, bluetoothConnected ? 1 : 0);
  headerHash = hashByte(headerHash, mg30LinkConnected ? 1 : 0);
  headerHash = hashByte(headerHash, view.mg30Data ? 1 : 0);
  headerHash = hashByte(headerHash, view.tableData ? 1 : 0);
  headerHash = hashByte(headerHash, view.demo ? 1 : 0);
  headerHash = hashByte(headerHash, view.hasPreset ? 1 : 0);
  headerHash = hashByte(headerHash, view.program);
  headerHash = hashByte(headerHash, (uint8_t)view.bank);
  headerHash = hashByte(headerHash, (uint8_t)view.slot);
  headerHash = hashString(headerHash, view.presetName);
  if (!haveRendered_ || headerHash != lastHeaderHash_) {
    drawHeader(view, bluetoothConnected, mg30LinkConnected);
    lastHeaderHash_ = headerHash;
  }

  // One card: drive of the current scene + EQ on switch 4.
  const int sceneIndex = (view.currentScene >= 0 && view.currentScene < 3) ? view.currentScene : 0;
  const EffectTile& drive = view.scenes[sceneIndex];
  const EffectTile& eq = view.eq;

  uint32_t cardHash = hashStart();
  cardHash = hashByte(cardHash, (uint8_t)sceneIndex);
  cardHash = hashByte(cardHash, drive.valid ? 1 : 0);
  cardHash = hashByte(cardHash, drive.on ? 1 : 0);
  cardHash = hashByte(cardHash, drive.onKnown ? 1 : 0);
  cardHash = hashByte(cardHash, drive.fromHardware ? 1 : 0);
  cardHash = hashByte(cardHash, drive.model);
  cardHash = hashString(cardHash, drive.name);
  cardHash = hashByte(cardHash, eq.valid ? 1 : 0);
  cardHash = hashByte(cardHash, eq.on ? 1 : 0);
  cardHash = hashByte(cardHash, eq.onKnown ? 1 : 0);
  cardHash = hashByte(cardHash, eq.model);
  cardHash = hashString(cardHash, eq.name);
  if (!haveRendered_ || !haveCardHash_ || cardHash != lastCardHash_) {
    drawCard(view);
    lastCardHash_ = cardHash;
    haveCardHash_ = true;
  }

  // Bottom line: last MIDI message.
  char status[48];
  snprintf(status, sizeof(status), "%s", lastMessage != nullptr ? lastMessage : "");
  if (!haveRendered_ || strcmp(status, lastStatus_) != 0) {
    drawStatus(status);
    snprintf(lastStatus_, sizeof(lastStatus_), "%s", status);
  }

  lastBle_ = bluetoothConnected;
  lastMg30_ = mg30LinkConnected;
  lastView_ = view;
  haveRendered_ = true;
}
