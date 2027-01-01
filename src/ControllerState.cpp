#include "ControllerState.h"

#include <stdio.h>
#include <string.h>

void ControllerState::setConfig(const Config& config) {
  std::lock_guard<std::mutex> lock(mutex_);
  config_ = config;
  if (config_.programsPerBank == 0) {
    config_.programsPerBank = 1;
  }
}

ControllerState::Config ControllerState::config() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return config_;
}

void ControllerState::setLastMessage(const char* text) {
  std::lock_guard<std::mutex> lock(mutex_);
  snprintf(lastMessage_, sizeof(lastMessage_), "%s", text != nullptr ? text : "");
}

void ControllerState::onProgramChange(uint8_t channel, uint8_t program) {
  std::lock_guard<std::mutex> lock(mutex_);

  const uint8_t number = program & 0x7F;
  valid_ = true;
  channel_ = channel;
  program_ = number;

  if (bankSelectActive_) {
    // Bank Select mode: bank from CC 0 / CC 32, program is the preset in that bank.
    // With CC 0 alone, the bank is the MSB value. CC 32 adds the low part.
    bank_ = (int)bankSelectMsb_;
    if (bankSelectLsbSeen_) {
      bank_ = bank_ * 128 + (int)bankSelectLsb_;
    }
    preset_ = number;
    bankFromController_ = true;
  } else {
    // Default mode: derive the bank and the preset from the program number.
    bank_ = number / config_.programsPerBank;
    preset_ = number % config_.programsPerBank;
    bankFromController_ = false;
  }

  bankSelectPending_ = false;
  ++presetChangeCount_;
}

bool ControllerState::onControlChange(uint8_t channel, uint8_t controller, uint8_t value) {
  (void)channel;
  if (controller != 0 && controller != 32) {
    return false;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  if (controller == 0) {
    bankSelectMsb_ = value & 0x7F;
  } else {
    bankSelectLsb_ = value & 0x7F;
    bankSelectLsbSeen_ = true;
  }
  bankSelectActive_ = true;
  bankSelectPending_ = true;
  return true;
}

void ControllerState::reset() {
  std::lock_guard<std::mutex> lock(mutex_);
  valid_ = false;
  channel_ = 0;
  program_ = 0;
  bank_ = -1;
  preset_ = -1;
  bankFromController_ = false;
  bankSelectActive_ = false;
  bankSelectPending_ = false;
  bankSelectLsbSeen_ = false;
  bankSelectMsb_ = 0;
  bankSelectLsb_ = 0;
  presetChangeCount_ = 0;
  lastMessage_[0] = '\0';
}

ControllerState::Snapshot ControllerState::snapshot() const {
  std::lock_guard<std::mutex> lock(mutex_);
  Snapshot s;
  s.valid = valid_;
  s.channel = channel_;
  s.program = program_;
  s.bank = bank_;
  s.preset = preset_;
  s.bankFromController = bankFromController_;
  s.bankSelectMsb = bankSelectMsb_;
  s.bankSelectLsb = bankSelectLsb_;
  s.bankSelectPending = bankSelectPending_;
  s.programsPerBank = config_.programsPerBank;
  s.presetChangeCount = presetChangeCount_;
  memcpy(s.lastMessage, lastMessage_, sizeof(s.lastMessage));
  return s;
}
