// Host tests for the BLE MIDI packet parser (MIDIManager).
// Run with:  pio test -e native

#include <unity.h>

#include <cstring>
#include <vector>

#include "MIDIManager.h"

namespace {

struct Recorded {
  MidiKind kind;
  uint8_t channel;
  uint8_t a;
  uint8_t b;
  std::vector<uint8_t> sysex;
  bool truncated;
};

class Recorder : public MidiListener {
 public:
  std::vector<Recorded> events;

  void onProgramChange(uint8_t channel, uint8_t program) override {
    events.push_back({MidiKind::ProgramChange, channel, program, 0, {}, false});
  }
  void onControlChange(uint8_t channel, uint8_t controller, uint8_t value) override {
    events.push_back({MidiKind::ControlChange, channel, controller, value, {}, false});
  }
  void onNoteOn(uint8_t channel, uint8_t note, uint8_t velocity) override {
    events.push_back({MidiKind::NoteOn, channel, note, velocity, {}, false});
  }
  void onNoteOff(uint8_t channel, uint8_t note, uint8_t velocity) override {
    events.push_back({MidiKind::NoteOff, channel, note, velocity, {}, false});
  }
  void onSysEx(const uint8_t* data, uint16_t length, bool truncated) override {
    events.push_back({MidiKind::SysEx, 0, 0, 0, std::vector<uint8_t>(data, data + length),
                      truncated});
  }
  void onOther(const MidiMessage& message) override {
    events.push_back({MidiKind::Other, message.channel, message.status, message.data1, {},
                      false});
  }
};

void feed(MIDIManager& midi, std::initializer_list<uint8_t> bytes) {
  const std::vector<uint8_t> packet(bytes);
  midi.feedBlePacket(packet.data(), packet.size());
}

}  // namespace

void setUp(void) {}
void tearDown(void) {}

void test_program_change(void) {
  MIDIManager midi;
  Recorder rec;
  midi.setListener(&rec);

  // header, timestamp, C0 (Program Change ch 1), program 4
  feed(midi, {0x80, 0x80, 0xC0, 0x04});

  TEST_ASSERT_EQUAL(1, rec.events.size());
  TEST_ASSERT_EQUAL(MidiKind::ProgramChange, rec.events[0].kind);
  TEST_ASSERT_EQUAL(1, rec.events[0].channel);
  TEST_ASSERT_EQUAL(4, rec.events[0].a);
  TEST_ASSERT_EQUAL(0, midi.malformedPacketCount());
}

void test_control_change_with_running_status_in_one_packet(void) {
  MIDIManager midi;
  Recorder rec;
  midi.setListener(&rec);

  // CC ch1 cc20=127, then timestamp, then cc21=0 using running status
  feed(midi, {0x80, 0x81, 0xB0, 0x14, 0x7F, 0x82, 0x15, 0x00});

  TEST_ASSERT_EQUAL(2, rec.events.size());
  TEST_ASSERT_EQUAL(MidiKind::ControlChange, rec.events[0].kind);
  TEST_ASSERT_EQUAL(20, rec.events[0].a);
  TEST_ASSERT_EQUAL(127, rec.events[0].b);
  TEST_ASSERT_EQUAL(MidiKind::ControlChange, rec.events[1].kind);
  TEST_ASSERT_EQUAL(21, rec.events[1].a);
  TEST_ASSERT_EQUAL(0, rec.events[1].b);
}

void test_control_change_on_channel_16(void) {
  MIDIManager midi;
  Recorder rec;
  midi.setListener(&rec);

  feed(midi, {0x80, 0x80, 0xBF, 0x40, 0x01});  // BF = CC ch 16

  TEST_ASSERT_EQUAL(1, rec.events.size());
  TEST_ASSERT_EQUAL(16, rec.events[0].channel);
  TEST_ASSERT_EQUAL(64, rec.events[0].a);
  TEST_ASSERT_EQUAL(1, rec.events[0].b);
}

void test_note_on_and_velocity_zero_is_note_off(void) {
  MIDIManager midi;
  Recorder rec;
  midi.setListener(&rec);

  feed(midi, {0x80, 0x80, 0x90, 0x3C, 0x64});              // Note On ch1 note 60 vel 100
  feed(midi, {0x80, 0x81, 0x80, 0x3C, 0x00});              // Note Off ch1 note 60
  feed(midi, {0x80, 0x82, 0x90, 0x3E, 0x00});              // Note On with vel 0 = Note Off

  TEST_ASSERT_EQUAL(3, rec.events.size());
  TEST_ASSERT_EQUAL(MidiKind::NoteOn, rec.events[0].kind);
  TEST_ASSERT_EQUAL(60, rec.events[0].a);
  TEST_ASSERT_EQUAL(100, rec.events[0].b);
  TEST_ASSERT_EQUAL(MidiKind::NoteOff, rec.events[1].kind);
  TEST_ASSERT_EQUAL(60, rec.events[1].a);
  TEST_ASSERT_EQUAL(MidiKind::NoteOff, rec.events[2].kind);
  TEST_ASSERT_EQUAL(62, rec.events[2].a);
  TEST_ASSERT_EQUAL(0, rec.events[2].b);
}

void test_sysex_split_across_two_packets(void) {
  MIDIManager midi;
  Recorder rec;
  midi.setListener(&rec);

  feed(midi, {0x80, 0x80, 0xF0, 0x7E, 0x00});
  TEST_ASSERT_EQUAL(0, rec.events.size());  // not complete yet

  feed(midi, {0x80, 0x81, 0x06, 0x01, 0xF7});
  TEST_ASSERT_EQUAL(1, rec.events.size());
  TEST_ASSERT_EQUAL(MidiKind::SysEx, rec.events[0].kind);
  TEST_ASSERT_EQUAL(false, rec.events[0].truncated);
  const std::vector<uint8_t> expected = {0xF0, 0x7E, 0x00, 0x06, 0x01, 0xF7};
  TEST_ASSERT_EQUAL(expected.size(), rec.events[0].sysex.size());
  TEST_ASSERT_TRUE(rec.events[0].sysex == expected);
}

void test_sysex_with_running_status_message_after(void) {
  MIDIManager midi;
  Recorder rec;
  midi.setListener(&rec);

  feed(midi, {0x80, 0x80, 0xF0, 0x7D, 0x01, 0xF7, 0x81, 0xC1, 0x02});

  TEST_ASSERT_EQUAL(2, rec.events.size());
  TEST_ASSERT_EQUAL(MidiKind::SysEx, rec.events[0].kind);
  TEST_ASSERT_EQUAL(4, rec.events[0].sysex.size());
  TEST_ASSERT_EQUAL(MidiKind::ProgramChange, rec.events[1].kind);
  TEST_ASSERT_EQUAL(2, rec.events[1].channel);
  TEST_ASSERT_EQUAL(2, rec.events[1].a);
}

void test_sysex_high_bytes_are_not_accepted_as_data(void) {
  MIDIManager midi;
  Recorder rec;
  midi.setListener(&rec);

  feed(midi, {0x80, 0x80, 0xF0, 0x7E, 0x00, 0xF7});

  TEST_ASSERT_EQUAL(1, rec.events.size());
  const std::vector<uint8_t> expected = {0xF0, 0x7E, 0x00, 0xF7};
  TEST_ASSERT_TRUE(rec.events[0].sysex == expected);
}

void test_timestamps_above_0xBF_between_messages(void) {
  MIDIManager midi;
  Recorder rec;
  midi.setListener(&rec);

  // Timestamp 0xFF, PC 0x05, timestamp 0xD0, CC7=64
  feed(midi, {0x80, 0xFF, 0xC0, 0x05, 0xD0, 0xB0, 0x07, 0x40});

  TEST_ASSERT_EQUAL(2, rec.events.size());
  TEST_ASSERT_EQUAL(MidiKind::ProgramChange, rec.events[0].kind);
  TEST_ASSERT_EQUAL(5, rec.events[0].a);
  TEST_ASSERT_EQUAL(MidiKind::ControlChange, rec.events[1].kind);
  TEST_ASSERT_EQUAL(7, rec.events[1].a);
  TEST_ASSERT_EQUAL(64, rec.events[1].b);
}

void test_running_status_continues_in_next_packet(void) {
  MIDIManager midi;
  Recorder rec;
  midi.setListener(&rec);

  feed(midi, {0x80, 0x80, 0xC0, 0x01});  // PC ch1 program 1
  feed(midi, {0x80, 0x81, 0x02});        // running status: PC program 2

  TEST_ASSERT_EQUAL(2, rec.events.size());
  TEST_ASSERT_EQUAL(MidiKind::ProgramChange, rec.events[0].kind);
  TEST_ASSERT_EQUAL(1, rec.events[0].a);
  TEST_ASSERT_EQUAL(MidiKind::ProgramChange, rec.events[1].kind);
  TEST_ASSERT_EQUAL(2, rec.events[1].a);
  TEST_ASSERT_EQUAL(0, midi.malformedPacketCount());
}

void test_packet_without_header_is_malformed(void) {
  MIDIManager midi;
  Recorder rec;
  midi.setListener(&rec);

  feed(midi, {0xC0, 0x04});  // no BLE MIDI header
  feed(midi, {0x80});        // header only, no timestamp
  feed(midi, {0x80, 0x40});  // low-bit byte where a timestamp must be

  TEST_ASSERT_EQUAL(0, rec.events.size());
  TEST_ASSERT_EQUAL(3, midi.malformedPacketCount());

  // A header and a timestamp with no MIDI bytes is legal and has no message.
  feed(midi, {0x80, 0xC0});
  TEST_ASSERT_EQUAL(0, rec.events.size());
  TEST_ASSERT_EQUAL(3, midi.malformedPacketCount());
}

void test_stray_data_byte_is_ignored(void) {
  MIDIManager midi;
  Recorder rec;
  midi.setListener(&rec);

  feed(midi, {0x80, 0x80, 0x40});  // data byte, no status yet

  TEST_ASSERT_EQUAL(0, rec.events.size());
  TEST_ASSERT_EQUAL(1, midi.strayByteCount());
  TEST_ASSERT_EQUAL(1, midi.packetCount());
}

void test_pitch_bend_reported_as_other(void) {
  MIDIManager midi;
  Recorder rec;
  midi.setListener(&rec);

  feed(midi, {0x80, 0x80, 0xE0, 0x00, 0x40});  // pitch bend ch1 center

  TEST_ASSERT_EQUAL(1, rec.events.size());
  TEST_ASSERT_EQUAL(MidiKind::Other, rec.events[0].kind);
  TEST_ASSERT_EQUAL(0xE0, rec.events[0].a);  // status in a for Other
  TEST_ASSERT_EQUAL(1, midi.messageCount());
}

void test_reset_clears_partial_sysex(void) {
  MIDIManager midi;
  Recorder rec;
  midi.setListener(&rec);

  feed(midi, {0x80, 0x80, 0xF0, 0x7E, 0x00});
  midi.reset();
  feed(midi, {0x80, 0x80, 0xC0, 0x03});

  TEST_ASSERT_EQUAL(1, rec.events.size());
  TEST_ASSERT_EQUAL(MidiKind::ProgramChange, rec.events[0].kind);
  TEST_ASSERT_EQUAL(3, rec.events[0].a);
}

int main(int argc, char** argv) {
  (void)argc;
  (void)argv;
  UNITY_BEGIN();
  RUN_TEST(test_program_change);
  RUN_TEST(test_control_change_with_running_status_in_one_packet);
  RUN_TEST(test_control_change_on_channel_16);
  RUN_TEST(test_note_on_and_velocity_zero_is_note_off);
  RUN_TEST(test_sysex_split_across_two_packets);
  RUN_TEST(test_sysex_with_running_status_message_after);
  RUN_TEST(test_sysex_high_bytes_are_not_accepted_as_data);
  RUN_TEST(test_timestamps_above_0xBF_between_messages);
  RUN_TEST(test_running_status_continues_in_next_packet);
  RUN_TEST(test_packet_without_header_is_malformed);
  RUN_TEST(test_stray_data_byte_is_ignored);
  RUN_TEST(test_pitch_bend_reported_as_other);
  RUN_TEST(test_reset_clears_partial_sysex);
  return UNITY_END();
}
