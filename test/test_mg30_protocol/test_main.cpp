// Host tests for the NUX MG-30 preset protocol decoder.
// Run with:  pio test -e native

#include <unity.h>

#include <cstring>
#include <vector>

#include "Mg30Protocol.h"
#include "mg30_real.h"

namespace {

const size_t kDataBytes = 220;   // reply without F0/F7
const size_t kPayloadBytes = 213;  // after the 7 header bytes

// Write one 7-bit slot into the 7-bit stream (mirror of the decoder).
void writeSlot(std::vector<uint8_t>& payload, uint16_t slot, uint8_t value) {
  const uint32_t startBit = 6u + 21u * (slot / 2u) + 8u * (slot % 2u);
  for (uint32_t i = 0; i < 7u; ++i) {
    const uint32_t bit = startBit + i;
    const uint32_t byteIndex = bit / 7u;
    const uint8_t bitIndex = (uint8_t)(6u - (bit % 7u));
    const uint8_t v = (uint8_t)((value >> (6u - i)) & 1u);
    if (v != 0) {
      payload[byteIndex] |= (uint8_t)(1u << bitIndex);
    } else {
      payload[byteIndex] &= (uint8_t)~(1u << bitIndex);
    }
  }
}

// Build a full reply frame from slot values.
std::vector<uint8_t> makeReply(uint8_t command, uint8_t program, uint8_t part,
                               uint8_t efxSlot, uint8_t eqSlot, const char* name) {
  std::vector<uint8_t> payload(kPayloadBytes, 0);
  writeSlot(payload, Mg30Protocol::kBlockEfx, efxSlot);
  writeSlot(payload, Mg30Protocol::kBlockEq, eqSlot);
  for (uint8_t i = 0; i < 16; ++i) {
    const uint8_t c = name[i] != '\0' ? (uint8_t)name[i] : 0;
    writeSlot(payload, (uint16_t)(106 + i), c);
    if (name[i] == '\0') break;
  }
  std::vector<uint8_t> frame;
  frame.push_back(0xF0);
  frame.push_back(0x43);
  frame.push_back(0x58);
  frame.push_back(0x70);
  frame.push_back(command);
  frame.push_back(0x02);
  frame.push_back(program);
  frame.push_back(part);
  frame.insert(frame.end(), payload.begin(), payload.end());
  frame.push_back(0xF7);
  return frame;
}

}  // namespace

void setUp(void) {}
void tearDown(void) {}

void test_read_request_bytes(void) {
  uint8_t out[32];
  const size_t n = Mg30Protocol::buildReadRequest(Mg30Protocol::kCommandEditBuffer, 5, 2, out,
                                                  sizeof(out));
  TEST_ASSERT_EQUAL_UINT32(15, n);
  const uint8_t expected[15] = {0xF0, 0x43, 0x58, 0x70, 0x0C, 0x00, 0x05, 0x02,
                                0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xF7};
  TEST_ASSERT_EQUAL_UINT8_ARRAY(expected, out, 15);
}

void test_read_request_refuses_small_buffer(void) {
  uint8_t out[8];
  TEST_ASSERT_EQUAL_UINT32(0, Mg30Protocol::buildReadRequest(0x0C, 0, 0, out, sizeof(out)));
}

void test_full_frame_length_and_header(void) {
  const std::vector<uint8_t> frame = makeReply(0x0C, 24, 1, 5, 4, "Clean Blues");
  TEST_ASSERT_EQUAL_UINT32(222, frame.size());
}

void test_decode_edit_buffer_scene(void) {
  // part 1 (scene 2), program 24 (07A), EFX = T Scream on (5), EQ = Para off (4 + 0x40)
  const std::vector<uint8_t> frame = makeReply(0x0C, 24, 1, 5, 4 | 0x40, "Clean Blues");

  Mg30Protocol::Preset preset;
  TEST_ASSERT_TRUE(Mg30Protocol::decodeReply(frame.data(), frame.size(), preset));

  TEST_ASSERT_TRUE(preset.valid);
  TEST_ASSERT_EQUAL(0x0C, preset.command);
  TEST_ASSERT_EQUAL(24, preset.program);
  TEST_ASSERT_EQUAL(1, preset.part);
  TEST_ASSERT_EQUAL_STRING("Clean Blues", preset.name);

  TEST_ASSERT_EQUAL(5, preset.blocks[Mg30Protocol::kBlockEfx].model);
  TEST_ASSERT_TRUE(preset.blocks[Mg30Protocol::kBlockEfx].on);
  TEST_ASSERT_EQUAL(4, preset.blocks[Mg30Protocol::kBlockEq].model);
  TEST_ASSERT_FALSE(preset.blocks[Mg30Protocol::kBlockEq].on);
  TEST_ASSERT_EQUAL(0, preset.blocks[Mg30Protocol::kBlockAmp].model);
  TEST_ASSERT_FALSE(preset.blocks[Mg30Protocol::kBlockAmp].on);
}

void test_decode_works_without_f0_f7(void) {
  std::vector<uint8_t> frame = makeReply(0x0B, 3, 0, 15, 1, "Wah");
  std::vector<uint8_t> data(frame.begin() + 1, frame.end() - 1);
  TEST_ASSERT_EQUAL_UINT32(220, data.size());

  Mg30Protocol::Preset preset;
  TEST_ASSERT_TRUE(Mg30Protocol::decodeReply(data.data(), data.size(), preset));
  TEST_ASSERT_EQUAL(15, preset.blocks[Mg30Protocol::kBlockEfx].model);
  TEST_ASSERT_EQUAL(1, preset.blocks[Mg30Protocol::kBlockEq].model);
  TEST_ASSERT_EQUAL_STRING("Wah", preset.name);
  TEST_ASSERT_EQUAL(0, preset.part);
}

void test_all_drive_models_decode(void) {
  for (uint8_t model = 1; model <= 20; ++model) {
    const std::vector<uint8_t> frame = makeReply(0x0C, 0, 0, model, 1, "X");
    Mg30Protocol::Preset preset;
    TEST_ASSERT_TRUE(Mg30Protocol::decodeReply(frame.data(), frame.size(), preset));
    TEST_ASSERT_EQUAL(model, preset.blocks[Mg30Protocol::kBlockEfx].model);
    TEST_ASSERT_TRUE(preset.blocks[Mg30Protocol::kBlockEfx].on);
    TEST_ASSERT_NOT_NULL(Mg30Protocol::efxModelName(model));
  }
  TEST_ASSERT_NULL(Mg30Protocol::efxModelName(0));
  TEST_ASSERT_NULL(Mg30Protocol::efxModelName(21));
}

void test_eq_models(void) {
  TEST_ASSERT_EQUAL_STRING("6-Band", Mg30Protocol::eqModelName(1));
  TEST_ASSERT_EQUAL_STRING("Align", Mg30Protocol::eqModelName(2));
  TEST_ASSERT_EQUAL_STRING("10-Band", Mg30Protocol::eqModelName(3));
  TEST_ASSERT_EQUAL_STRING("Para", Mg30Protocol::eqModelName(4));
  TEST_ASSERT_NULL(Mg30Protocol::eqModelName(5));
}

void test_drive_names(void) {
  TEST_ASSERT_EQUAL_STRING("Distortion+", Mg30Protocol::efxModelName(1));
  TEST_ASSERT_EQUAL_STRING("T Scream", Mg30Protocol::efxModelName(5));
  TEST_ASSERT_EQUAL_STRING("Blues Drv", Mg30Protocol::efxModelName(6));
  TEST_ASSERT_EQUAL_STRING("Eat Dist", Mg30Protocol::efxModelName(8));
  TEST_ASSERT_EQUAL_STRING("Muff Fuzz", Mg30Protocol::efxModelName(11));
  TEST_ASSERT_EQUAL_STRING("Touch Wah", Mg30Protocol::efxModelName(15));
  TEST_ASSERT_EQUAL_STRING("FULL-OD HP", Mg30Protocol::efxModelName(16));
  TEST_ASSERT_EQUAL_STRING("HORSEMAN", Mg30Protocol::efxModelName(17));
  TEST_ASSERT_EQUAL_STRING("NOB ODR", Mg30Protocol::efxModelName(18));
  TEST_ASSERT_EQUAL_STRING("RIV BLUEFLOG COMBO", Mg30Protocol::efxModelName(19));
  TEST_ASSERT_EQUAL_STRING("TURBO OD", Mg30Protocol::efxModelName(20));
}

void test_rejects_bad_messages(void) {
  Mg30Protocol::Preset preset;
  const std::vector<uint8_t> frame = makeReply(0x0C, 0, 0, 5, 1, "X");

  // Wrong vendor byte
  std::vector<uint8_t> bad = frame;
  bad[2] = 0x59;
  TEST_ASSERT_FALSE(Mg30Protocol::decodeReply(bad.data(), bad.size(), preset));

  // Wrong command
  bad = makeReply(0x07, 0, 0, 5, 1, "X");
  TEST_ASSERT_FALSE(Mg30Protocol::decodeReply(bad.data(), bad.size(), preset));

  // Part out of range
  bad = makeReply(0x0C, 0, 3, 5, 1, "X");
  TEST_ASSERT_FALSE(Mg30Protocol::decodeReply(bad.data(), bad.size(), preset));

  // Too short / too long
  TEST_ASSERT_FALSE(Mg30Protocol::decodeReply(frame.data(), frame.size() - 1, preset));
  // Missing F7
  bad = frame;
  bad.back() = 0x00;
  TEST_ASSERT_FALSE(Mg30Protocol::decodeReply(bad.data(), bad.size(), preset));
  // Null
  TEST_ASSERT_FALSE(Mg30Protocol::decodeReply(nullptr, 0, preset));
}

void test_chain_order(void) {
  std::vector<uint8_t> payload(kPayloadBytes, 0);
  // Chain: WAH, CMP, EFX, AMP, EQ, GATE, MOD, DLY, RVB, IR, S/R, volume
  const uint8_t order[12] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
  for (uint8_t i = 0; i < 12; ++i) {
    writeSlot(payload, (uint16_t)(94 + i), order[i]);
  }
  // Swapped order variant
  writeSlot(payload, 94, 2);
  writeSlot(payload, 95, 1);

  std::vector<uint8_t> frame = {0x43, 0x58, 0x70, 0x0C, 0x02, 0x00, 0x00};
  frame.insert(frame.end(), payload.begin(), payload.end());

  Mg30Protocol::Preset preset;
  TEST_ASSERT_TRUE(Mg30Protocol::decodeReply(frame.data(), frame.size(), preset));
  TEST_ASSERT_EQUAL(2, preset.chain[0]);
  TEST_ASSERT_EQUAL(1, preset.chain[1]);
  TEST_ASSERT_EQUAL(3, preset.chain[3]);
  TEST_ASSERT_EQUAL(11, preset.chain[11]);
}

void test_real_mg30_reply_scene1(void) {
  // Captured from a real MG-30 (edit buffer, program 0, part 0).
  Mg30Protocol::Preset preset;
  TEST_ASSERT_TRUE(Mg30Protocol::decodeReply(kMg30RealScene1, sizeof(kMg30RealScene1), preset));

  TEST_ASSERT_TRUE(preset.valid);
  TEST_ASSERT_EQUAL(0x0C, preset.command);
  TEST_ASSERT_EQUAL(0, preset.program);
  TEST_ASSERT_EQUAL(0, preset.part);
  TEST_ASSERT_EQUAL_STRING("MAIN OD STRAT", preset.name);

  // Drive in scene 1: RC Boost (model 2), on.
  TEST_ASSERT_EQUAL(2, preset.blocks[Mg30Protocol::kBlockEfx].model);
  TEST_ASSERT_TRUE(preset.blocks[Mg30Protocol::kBlockEfx].on);
  TEST_ASSERT_EQUAL_STRING("RC Boost", Mg30Protocol::efxModelName(2));

  // EQ: 6-Band, off.
  TEST_ASSERT_EQUAL(1, preset.blocks[Mg30Protocol::kBlockEq].model);
  TEST_ASSERT_FALSE(preset.blocks[Mg30Protocol::kBlockEq].on);

  // Other blocks from the same reply.
  TEST_ASSERT_EQUAL(58, preset.blocks[Mg30Protocol::kBlockAmp].model);
  TEST_ASSERT_FALSE(preset.blocks[Mg30Protocol::kBlockAmp].on);
  TEST_ASSERT_EQUAL(7, preset.blocks[Mg30Protocol::kBlockDly].model);
  TEST_ASSERT_TRUE(preset.blocks[Mg30Protocol::kBlockDly].on);
  TEST_ASSERT_EQUAL(4, preset.blocks[Mg30Protocol::kBlockRvb].model);
  TEST_ASSERT_TRUE(preset.blocks[Mg30Protocol::kBlockRvb].on);

  // Signal chain starts with GATE, WAH, CMP and ends with DLY, RVB.
  TEST_ASSERT_EQUAL(5, preset.chain[0]);
  TEST_ASSERT_EQUAL(0, preset.chain[1]);
  TEST_ASSERT_EQUAL(1, preset.chain[2]);
  TEST_ASSERT_EQUAL(7, preset.chain[10]);
  TEST_ASSERT_EQUAL(8, preset.chain[11]);
}

void test_current_state_request(void) {
  uint8_t out[16];
  const size_t n = Mg30Protocol::buildCurrentRequest(out, sizeof(out));
  TEST_ASSERT_EQUAL_UINT32(7, n);
  const uint8_t expected[7] = {0xF0, 0x43, 0x58, 0x70, 0x15, 0x00, 0xF7};
  TEST_ASSERT_EQUAL_UINT8_ARRAY(expected, out, 7);
  TEST_ASSERT_EQUAL_UINT32(0, Mg30Protocol::buildCurrentRequest(out, 6));
}

void test_current_state_reply(void) {
  // Real reply from the MG-30 while preset 01C (program 2), scene 2 (index 1).
  const uint8_t frame[15] = {0xF0, 0x43, 0x58, 0x70, 0x15, 0x02, 0x02,
                             0x03, 0x64, 0x01, 0x00, 0x00, 0x00, 0x00, 0xF7};
  uint8_t program = 99;
  uint8_t scene = 99;
  TEST_ASSERT_TRUE(Mg30Protocol::decodeCurrentReply(frame, sizeof(frame), program, scene));
  TEST_ASSERT_EQUAL(2, program);
  TEST_ASSERT_EQUAL(1, scene);

  // Same data without F0/F7.
  TEST_ASSERT_TRUE(Mg30Protocol::decodeCurrentReply(frame + 1, sizeof(frame) - 2, program, scene));
  TEST_ASSERT_EQUAL(2, program);
  TEST_ASSERT_EQUAL(1, scene);

  // Scene out of range, wrong command, wrong length.
  uint8_t bad[15];
  memcpy(bad, frame, sizeof(frame));
  bad[9] = 3;
  TEST_ASSERT_FALSE(Mg30Protocol::decodeCurrentReply(bad, sizeof(bad), program, scene));
  memcpy(bad, frame, sizeof(frame));
  bad[4] = 0x0C;
  TEST_ASSERT_FALSE(Mg30Protocol::decodeCurrentReply(bad, sizeof(bad), program, scene));
  TEST_ASSERT_FALSE(Mg30Protocol::decodeCurrentReply(frame, 14, program, scene));
}

int main(int argc, char** argv) {
  (void)argc;
  (void)argv;
  UNITY_BEGIN();
  RUN_TEST(test_read_request_bytes);
  RUN_TEST(test_read_request_refuses_small_buffer);
  RUN_TEST(test_full_frame_length_and_header);
  RUN_TEST(test_decode_edit_buffer_scene);
  RUN_TEST(test_decode_works_without_f0_f7);
  RUN_TEST(test_all_drive_models_decode);
  RUN_TEST(test_eq_models);
  RUN_TEST(test_drive_names);
  RUN_TEST(test_rejects_bad_messages);
  RUN_TEST(test_chain_order);
  RUN_TEST(test_real_mg30_reply_scene1);
  RUN_TEST(test_current_state_request);
  RUN_TEST(test_current_state_reply);
  return UNITY_END();
}
