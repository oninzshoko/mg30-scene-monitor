#pragma once
#include <stdint.h>

#include <mutex>

// Tracks the bank and preset that the Chocolate Plus selects.
// It works only from MIDI Program Change and Control Change messages.
//
// Bank rules:
//  - Default: no Bank Select was seen. The bank comes from the Program Change
//    number and programsPerBank (4 for the usual A-D layout):
//      bank   = program / programsPerBank
//      preset = program % programsPerBank
//    This also follows bank changes from the E/F combos, because the next
//    Program Change has a number in the new bank.
//  - Bank Select: CC 0 (MSB) or CC 32 (LSB) was seen. The bank is the MSB value,
//    or MSB * 128 + LSB when CC 32 was also seen. The Program Change number is
//    the preset inside the bank (0..127). The last Bank Select stays active
//    until the next one.
//
// All bank and preset values here are 0-based. The display adds 1.
class ControllerState {
 public:
  struct Config {
    uint8_t programsPerBank = 4;  // presets that one bank holds (1..128)
  };

  struct Snapshot {
    bool valid = false;               // true after the first Program Change
    uint8_t channel = 0;              // MIDI channel of the last Program Change (1..16)
    uint8_t program = 0;              // raw Program Change number (0..127)
    int bank = -1;                    // 0-based bank, -1 when unknown
    int preset = -1;                  // 0-based preset inside the bank, -1 when unknown
    bool bankFromController = false;  // true: bank came from CC 0 / CC 32
    uint8_t bankSelectMsb = 0;
    uint8_t bankSelectLsb = 0;
    bool bankSelectPending = false;   // Bank Select arrived after the last Program Change
    uint8_t programsPerBank = 4;
    uint32_t presetChangeCount = 0;
    char lastMessage[48] = {0};        // short text of the last MIDI message seen
  };

  void setConfig(const Config& config);
  Config config() const;

  // Program Change: select a preset (and maybe a new bank).
  void onProgramChange(uint8_t channel, uint8_t program);

  // Control Change. Returns true when the message was a Bank Select (CC 0 or 32).
  bool onControlChange(uint8_t channel, uint8_t controller, uint8_t value);

  // Store a short text of the last MIDI message, for display.
  void setLastMessage(const char* text);

  void reset();

  Snapshot snapshot() const;

 private:
  mutable std::mutex mutex_;
  Config config_;
  bool valid_ = false;
  uint8_t channel_ = 0;
  uint8_t program_ = 0;
  int bank_ = -1;
  int preset_ = -1;
  bool bankFromController_ = false;
  bool bankSelectActive_ = false;
  bool bankSelectPending_ = false;
  bool bankSelectLsbSeen_ = false;
  uint8_t bankSelectMsb_ = 0;
  uint8_t bankSelectLsb_ = 0;
  uint32_t presetChangeCount_ = 0;
  char lastMessage_[48] = {0};
};
