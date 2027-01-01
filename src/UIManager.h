#pragma once
#include <stdint.h>

#include "DisplayManager.h"
#include "PresetManager.h"

// Draws the controller screen from a BoardView (landscape 320 x 240):
//
//   [ BLE OK  MG-30         P 02A ]  header (links, position)
//   [ preset name                ]
//   +----------------------+------+
//   | SCENE 2          ON  | SW 4 |  one card:
//   |   (big drive icon)   | ON   |  drive of the current scene (switches 1-3)
//   |     T Scream         | (EQ) |  and the EQ block of switch 4
//   |                      | Para |
//   +----------------------+------+
//   [ last MIDI message          ]  bottom strip
//
// The card is redrawn only when its content changes.
class UIManager {
 public:
  explicit UIManager(DisplayManager& display) : display_(display) {}

  void begin();
  void render(const BoardView& view, bool bluetoothConnected, bool mg30LinkConnected,
              const char* lastMessage);

 private:
  void drawHeader(const BoardView& view, bool bluetoothConnected, bool mg30LinkConnected);
  void drawCard(const BoardView& view);
  void drawIconScaled(const uint16_t* icon, int x, int y, int scale);
  void drawStatus(const char* text);

  DisplayManager& display_;
  bool haveRendered_ = false;
  bool lastBle_ = false;
  bool lastMg30_ = false;
  BoardView lastView_;
  uint32_t lastHeaderHash_ = 0;
  uint32_t lastCardHash_ = 0;
  bool haveCardHash_ = false;
  char lastStatus_[48] = {0};
};
