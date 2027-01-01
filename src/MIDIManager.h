#pragma once
#include <stddef.h>
#include <stdint.h>

// MIDI message types that the display cares about in Phase 1.
enum class MidiKind : uint8_t {
  ProgramChange,
  ControlChange,
  NoteOn,
  NoteOff,
  SysEx,
  Other,
};

struct MidiMessage {
  MidiKind kind = MidiKind::Other;
  uint8_t status = 0;   // full status byte
  uint8_t channel = 0;  // 1..16 for channel messages, 0 for system messages
  uint8_t data1 = 0;
  uint8_t data2 = 0;
};

// Receives decoded MIDI messages. Calls come from the Bluetooth callback task.
class MidiListener {
 public:
  virtual ~MidiListener() {}
  virtual void onProgramChange(uint8_t channel, uint8_t program) = 0;
  virtual void onControlChange(uint8_t channel, uint8_t controller, uint8_t value) = 0;
  virtual void onNoteOn(uint8_t channel, uint8_t note, uint8_t velocity) = 0;
  virtual void onNoteOff(uint8_t channel, uint8_t note, uint8_t velocity) = 0;
  // data = full SysEx message, including F0 and F7. Valid only during the call.
  virtual void onSysEx(const uint8_t* data, uint16_t length, bool truncated) = 0;
  virtual void onOther(const MidiMessage& message) = 0;
};

// Decodes BLE MIDI packets (MIDI over BLE 1.0) into MIDI messages.
// It knows nothing about Bluetooth, the controller, or the display.
//
// BLE MIDI packet layout:
//   [header 0x80..0xBF] [timestamp 0x80..0xFF] [MIDI bytes] [timestamp] [MIDI bytes] ...
// Running status is allowed, also across packets. SysEx can be split across packets.
class MIDIManager {
 public:
  static constexpr uint16_t kSysExMax = 1024;  // longer SysEx is cut and marked truncated

  void setListener(MidiListener* listener) { listener_ = listener; }

  // Feed one BLE notification payload (one BLE MIDI packet). Call from the BLE task.
  void feedBlePacket(const uint8_t* packet, size_t length);

  // Clear the stream state. Call on connect and on disconnect.
  void reset();

  uint32_t packetCount() const { return packetCount_; }
  uint32_t messageCount() const { return messageCount_; }
  uint32_t malformedPacketCount() const { return malformedPacketCount_; }
  uint32_t strayByteCount() const { return strayByteCount_; }

 private:
  void startStatus(uint8_t status);
  void emitActive();
  void emitRealtime(uint8_t status);
  void emitSysEx();
  void appendSysexByte(uint8_t value);
  void abortStream();

  MidiListener* listener_ = nullptr;
  uint32_t packetCount_ = 0;
  uint32_t messageCount_ = 0;
  uint32_t malformedPacketCount_ = 0;
  uint32_t strayByteCount_ = 0;

  // Running status and the message that is being collected.
  uint8_t runningStatus_ = 0;
  uint8_t activeStatus_ = 0;
  uint8_t dataNeeded_ = 0;
  uint8_t dataCount_ = 0;
  uint8_t data_[2] = {0, 0};

  // SysEx that spans one or more packets.
  bool inSysEx_ = false;
  bool sysexTruncated_ = false;
  uint16_t sysexLength_ = 0;
  uint8_t sysex_[kSysExMax];
};
