// Host tests for ControllerState (bank and preset tracking).
// Run with:  pio test -e native

#include <unity.h>

#include "ControllerState.h"

void setUp(void) {}
void tearDown(void) {}

void test_starts_empty(void) {
  ControllerState state;
  const ControllerState::Snapshot s = state.snapshot();

  TEST_ASSERT_FALSE(s.valid);
  TEST_ASSERT_EQUAL(-1, s.bank);
  TEST_ASSERT_EQUAL(-1, s.preset);
  TEST_ASSERT_EQUAL_STRING("", s.lastMessage);
}

void test_program_change_gives_bank_and_preset(void) {
  ControllerState state;  // 4 presets per bank by default

  // PC 5 = bank 1 (0-based), preset 1 (0-based) -> display "Bank 2, Preset 2 of 4"
  state.onProgramChange(1, 5);

  const ControllerState::Snapshot s = state.snapshot();
  TEST_ASSERT_TRUE(s.valid);
  TEST_ASSERT_EQUAL(1, s.channel);
  TEST_ASSERT_EQUAL(5, s.program);
  TEST_ASSERT_EQUAL(1, s.bank);
  TEST_ASSERT_EQUAL(1, s.preset);
  TEST_ASSERT_FALSE(s.bankFromController);
  TEST_ASSERT_EQUAL(4, s.programsPerBank);
  TEST_ASSERT_EQUAL_UINT32(1, s.presetChangeCount);
}

void test_first_and_last_program_of_a_bank(void) {
  ControllerState state;

  state.onProgramChange(1, 0);  // Bank 1, Preset 1
  ControllerState::Snapshot s = state.snapshot();
  TEST_ASSERT_EQUAL(0, s.bank);
  TEST_ASSERT_EQUAL(0, s.preset);

  state.onProgramChange(1, 3);  // Bank 1, Preset 4
  s = state.snapshot();
  TEST_ASSERT_EQUAL(0, s.bank);
  TEST_ASSERT_EQUAL(3, s.preset);

  state.onProgramChange(1, 4);  // Bank 2, Preset 1
  s = state.snapshot();
  TEST_ASSERT_EQUAL(1, s.bank);
  TEST_ASSERT_EQUAL(0, s.preset);

  state.onProgramChange(1, 127);  // Bank 32, Preset 4
  s = state.snapshot();
  TEST_ASSERT_EQUAL(31, s.bank);
  TEST_ASSERT_EQUAL(3, s.preset);
  TEST_ASSERT_EQUAL_UINT32(4, s.presetChangeCount);
}

void test_bank_select_cc0_sets_bank_and_program_is_preset(void) {
  ControllerState state;

  TEST_ASSERT_TRUE(state.onControlChange(1, 0, 5));  // Bank Select MSB = 5
  TEST_ASSERT_TRUE(state.snapshot().bankSelectPending);
  TEST_ASSERT_FALSE(state.snapshot().valid);  // no preset yet

  state.onProgramChange(1, 9);  // preset 9 inside bank 5

  const ControllerState::Snapshot s = state.snapshot();
  TEST_ASSERT_TRUE(s.valid);
  TEST_ASSERT_TRUE(s.bankFromController);
  TEST_ASSERT_FALSE(s.bankSelectPending);
  TEST_ASSERT_EQUAL(5, s.bank);
  TEST_ASSERT_EQUAL(9, s.preset);
  TEST_ASSERT_EQUAL(5, s.bankSelectMsb);
  TEST_ASSERT_EQUAL(0, s.bankSelectLsb);
}

void test_bank_select_msb_and_lsb_combine(void) {
  ControllerState state;

  state.onControlChange(1, 0, 1);   // MSB = 1
  state.onControlChange(1, 32, 3);  // LSB = 3 -> bank = 1 * 128 + 3 = 131

  state.onProgramChange(1, 2);

  const ControllerState::Snapshot s = state.snapshot();
  TEST_ASSERT_TRUE(s.bankFromController);
  TEST_ASSERT_EQUAL(131, s.bank);
  TEST_ASSERT_EQUAL(2, s.preset);
}

void test_bank_select_stays_active_for_later_program_changes(void) {
  ControllerState state;

  state.onControlChange(1, 0, 2);
  state.onProgramChange(1, 0);  // bank 2, preset 0
  state.onProgramChange(1, 1);  // bank 2, preset 1 (no new Bank Select)

  const ControllerState::Snapshot s = state.snapshot();
  TEST_ASSERT_TRUE(s.bankFromController);
  TEST_ASSERT_EQUAL(2, s.bank);
  TEST_ASSERT_EQUAL(1, s.preset);
  TEST_ASSERT_EQUAL_UINT32(2, s.presetChangeCount);
}

void test_bank_select_lsb_only_sets_bank(void) {
  ControllerState state;

  state.onControlChange(1, 32, 7);  // LSB only -> bank 7
  state.onProgramChange(1, 0);

  const ControllerState::Snapshot s = state.snapshot();
  TEST_ASSERT_TRUE(s.bankFromController);
  TEST_ASSERT_EQUAL(7, s.bank);
  TEST_ASSERT_EQUAL(0, s.preset);
}

void test_other_cc_is_not_bank_select(void) {
  ControllerState state;

  TEST_ASSERT_FALSE(state.onControlChange(1, 7, 100));
  TEST_ASSERT_FALSE(state.onControlChange(1, 20, 127));
  TEST_ASSERT_FALSE(state.snapshot().bankSelectPending);
  TEST_ASSERT_FALSE(state.snapshot().bankFromController);

  state.onProgramChange(1, 4);  // still uses program-number bank rule
  const ControllerState::Snapshot s = state.snapshot();
  TEST_ASSERT_FALSE(s.bankFromController);
  TEST_ASSERT_EQUAL(1, s.bank);
  TEST_ASSERT_EQUAL(0, s.preset);
}

void test_configurable_programs_per_bank(void) {
  ControllerState state;
  ControllerState::Config config;
  config.programsPerBank = 8;
  state.setConfig(config);

  state.onProgramChange(1, 19);  // bank 2, preset 3

  const ControllerState::Snapshot s = state.snapshot();
  TEST_ASSERT_EQUAL(2, s.bank);
  TEST_ASSERT_EQUAL(3, s.preset);
  TEST_ASSERT_EQUAL(8, s.programsPerBank);
}

void test_zero_programs_per_bank_is_guarded(void) {
  ControllerState state;
  ControllerState::Config config;
  config.programsPerBank = 0;
  state.setConfig(config);

  state.onProgramChange(1, 9);

  const ControllerState::Snapshot s = state.snapshot();
  TEST_ASSERT_EQUAL(1, s.programsPerBank);
  TEST_ASSERT_EQUAL(9, s.bank);
  TEST_ASSERT_EQUAL(0, s.preset);
}

void test_last_message_and_reset(void) {
  ControllerState state;

  state.setLastMessage("PC 5 on ch 1");
  TEST_ASSERT_EQUAL_STRING("PC 5 on ch 1", state.snapshot().lastMessage);

  state.onProgramChange(1, 5);
  state.reset();

  const ControllerState::Snapshot s = state.snapshot();
  TEST_ASSERT_FALSE(s.valid);
  TEST_ASSERT_EQUAL(-1, s.bank);
  TEST_ASSERT_EQUAL(-1, s.preset);
  TEST_ASSERT_EQUAL_UINT32(0, s.presetChangeCount);
  TEST_ASSERT_EQUAL_STRING("", s.lastMessage);
}

void test_channel_is_recorded(void) {
  ControllerState state;
  state.onProgramChange(16, 0);
  TEST_ASSERT_EQUAL(16, state.snapshot().channel);
}

int main(int argc, char** argv) {
  (void)argc;
  (void)argv;
  UNITY_BEGIN();
  RUN_TEST(test_starts_empty);
  RUN_TEST(test_program_change_gives_bank_and_preset);
  RUN_TEST(test_first_and_last_program_of_a_bank);
  RUN_TEST(test_bank_select_cc0_sets_bank_and_program_is_preset);
  RUN_TEST(test_bank_select_msb_and_lsb_combine);
  RUN_TEST(test_bank_select_stays_active_for_later_program_changes);
  RUN_TEST(test_bank_select_lsb_only_sets_bank);
  RUN_TEST(test_other_cc_is_not_bank_select);
  RUN_TEST(test_configurable_programs_per_bank);
  RUN_TEST(test_zero_programs_per_bank_is_guarded);
  RUN_TEST(test_last_message_and_reset);
  RUN_TEST(test_channel_is_recorded);
  return UNITY_END();
}
