#pragma once
#include <Arduino.h>

#include <mutex>

#include "ESP32_Host_MIDI.h"
#include "Mg30Protocol.h"
#include "PresetManager.h"
#include "USBConnection.h"

// USB host link to the NUX MG-30 (relay + monitor).
//
//  - It relays the Program Change / Control Change messages that the
//    Chocolate Plus sends over Bluetooth to the MG-30, so the Chocolate Plus
//    keeps control of the scenes. The ESP32 originates no messages itself.
//  - It is read-only otherwise: it sends only read requests to the MG-30:
//      0x15  get the current preset number and scene number (polled)
//      0x0C  read the current scene data (image) of S1..S3 of that preset
//    and it listens to messages the MG-30 sends by itself (PC / CC).
//
// When the preset or the scene on the MG-30 changes, the display follows it.
class Mg30Link {
 public:
  explicit Mg30Link(PresetManager& preset) : preset_(preset) {}

  // Start the USB host. Call before BluetoothManager::begin().
  void begin();
  void task();

  bool connected() const { return usbConnected_; }

  // Queue a message received from the Chocolate Plus (BLE) for the MG-30.
  // Dropped while the MG-30 is not connected. These are only relayed
  // messages; the ESP32 never creates control messages itself.
  void queueProgramChange(uint8_t channel, uint8_t program);
  void queueControlChange(uint8_t channel, uint8_t controller, uint8_t value);

  // Read the scenes of the known current preset now ('g' test command).
  void requestScenes();

 private:
  struct OutMessage {
    uint8_t data[3];
    uint8_t length;
  };

  enum class ReadState : uint8_t { Idle, SendRequest, WaitReply };

  bool sendRaw(const uint8_t* data, size_t length);  // throttled
  void sendQueued();
  void processIncoming();
  void processMonitor();
  void processSceneRead();
  void finishPart(bool ok);
  void startSceneRead(uint8_t program);
  void handleCurrentState(uint8_t program, uint8_t scene);

  PresetManager& preset_;
  USBConnection usb_;

  bool begun_ = false;
  bool usbConnected_ = false;
  uint32_t nextSendMs_ = 0;  // message spacing for the MG-30

  // Relay queue (filled from the Bluetooth task, drained in task()).
  std::mutex queueMutex_;
  OutMessage queue_[16];
  uint8_t queueHead_ = 0;
  uint8_t queueTail_ = 0;

  // Current preset/scene poll (SysEx 0x15).
  bool currentPending_ = false;
  uint8_t currentTries_ = 0;
  uint32_t currentDeadlineMs_ = 0;
  uint32_t nextPollMs_ = 0;
  int knownProgram_ = -1;
  int knownScene_ = -1;
  int loadedProgram_ = -1;

  // Scene read sequencer (SysEx 0x0C, parts 0..2 = S1..S3).
  ReadState readState_ = ReadState::Idle;
  uint8_t readPart_ = 0;
  uint8_t readTries_ = 0;
  uint8_t readProgram_ = 0;
  uint32_t readStartMs_ = 0;
  uint32_t replyDeadlineMs_ = 0;
  uint32_t scenesOk_ = 0;
  uint32_t scenesFailed_ = 0;

  // Incoming queue positions.
  int64_t lastEventIndex_ = 0;
  int64_t lastSysExIndex_ = 0;
};
