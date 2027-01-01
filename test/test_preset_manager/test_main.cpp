// Host tests for PresetManager (scene tiles, EQ tile, demo mode).
// Run with:  pio test -e native

#include <unity.h>

#include <cstdio>
#include <cstring>

#include "Mg30Protocol.h"
#include "PresetManager.h"

namespace {

Mg30Protocol::Preset makeScene(uint8_t part, uint8_t efxModel, bool efxOn, uint8_t eqModel,
                               bool eqOn, const char* name) {
  Mg30Protocol::Preset p;
  p.valid = true;
  p.command = Mg30Protocol::kCommandEditBuffer;
  p.program = 5;
  p.part = part;
  snprintf(p.name, sizeof(p.name), "%s", name);
  p.blocks[Mg30Protocol::kBlockEfx].model = efxModel;
  p.blocks[Mg30Protocol::kBlockEfx].on = efxOn;
  p.blocks[Mg30Protocol::kBlockEq].model = eqModel;
  p.blocks[Mg30Protocol::kBlockEq].on = eqOn;
  return p;
}

void loadThreeScenes(PresetManager& pm) {
  pm.onMg30Preset(makeScene(0, 5, true, 4, false, "Clean Blues"));   // T Scream
  pm.onMg30Preset(makeScene(1, 6, true, 4, true, "Clean Blues"));    // Blues Drv
  pm.onMg30Preset(makeScene(2, 8, false, 1, true, "Clean Blues"));   // Eat Dist, off
}

}  // namespace

void setUp(void) {}
void tearDown(void) {}

void test_no_data_shows_default_icons(void) {
  PresetManager pm;
  const BoardView v = pm.view();

  TEST_ASSERT_FALSE(v.hasPreset);
  TEST_ASSERT_FALSE(v.mg30Data);
  // Default pedal icons, but not hardware data and no on/off state.
  for (int s = 0; s < 3; ++s) {
    TEST_ASSERT_TRUE(v.scenes[s].valid);
    TEST_ASSERT_FALSE(v.scenes[s].fromHardware);
    TEST_ASSERT_FALSE(v.scenes[s].onKnown);
    TEST_ASSERT_EQUAL(5, v.scenes[s].model);
    TEST_ASSERT_EQUAL_STRING("T Scream", v.scenes[s].name);
  }
  TEST_ASSERT_TRUE(v.eq.valid);
  TEST_ASSERT_FALSE(v.eq.fromHardware);
  TEST_ASSERT_FALSE(v.eq.onKnown);
  TEST_ASSERT_EQUAL(1, v.eq.model);
  TEST_ASSERT_EQUAL_STRING("6-Band", v.eq.name);
  TEST_ASSERT_EQUAL(0, v.currentScene);
}

void test_eq_icon_when_no_mg30_data(void) {
  PresetManager pm;

  // Switch 4: CC 4 = 1 -> 6-Band ON (scene 1).
  TEST_ASSERT_TRUE(pm.onControlChange(4, 1));
  BoardView v = pm.view();
  TEST_ASSERT_TRUE(v.eq.valid);
  TEST_ASSERT_TRUE(v.eq.fromHardware);
  TEST_ASSERT_TRUE(v.eq.onKnown);
  TEST_ASSERT_TRUE(v.eq.on);
  TEST_ASSERT_EQUAL_STRING("6-Band", v.eq.name);

  // Switch 4 again: CC 4 = 65 -> 6-Band OFF.
  TEST_ASSERT_TRUE(pm.onControlChange(4, 65));
  v = pm.view();
  TEST_ASSERT_TRUE(v.eq.onKnown);
  TEST_ASSERT_FALSE(v.eq.on);

  // Scene 3: the icon and model stay, the state is not known yet.
  TEST_ASSERT_TRUE(pm.onControlChange(80, 2));
  v = pm.view();
  TEST_ASSERT_EQUAL(2, v.currentScene);
  TEST_ASSERT_TRUE(v.eq.valid);
  TEST_ASSERT_FALSE(v.eq.onKnown);
  TEST_ASSERT_EQUAL_STRING("6-Band", v.eq.name);
}


void test_three_scenes_give_three_drive_tiles(void) {
  PresetManager pm;
  loadThreeScenes(pm);
  const BoardView v = pm.view();

  TEST_ASSERT_TRUE(v.hasPreset);
  TEST_ASSERT_TRUE(v.mg30Data);
  TEST_ASSERT_FALSE(v.demo);
  TEST_ASSERT_EQUAL_STRING("Clean Blues", v.presetName);
  TEST_ASSERT_EQUAL(5, v.program);
  TEST_ASSERT_EQUAL(1, v.bank);
  TEST_ASSERT_EQUAL(1, v.slot);

  TEST_ASSERT_TRUE(v.scenes[0].valid);
  TEST_ASSERT_TRUE(v.scenes[0].fromHardware);
  TEST_ASSERT_EQUAL(5, v.scenes[0].model);
  TEST_ASSERT_EQUAL_STRING("T Scream", v.scenes[0].name);
  TEST_ASSERT_TRUE(v.scenes[0].on);
  TEST_ASSERT_TRUE(v.scenes[0].current);
  TEST_ASSERT_FALSE(v.scenes[1].current);

  TEST_ASSERT_EQUAL_STRING("Blues Drv", v.scenes[1].name);
  TEST_ASSERT_TRUE(v.scenes[1].on);

  TEST_ASSERT_EQUAL_STRING("Eat Dist", v.scenes[2].name);
  TEST_ASSERT_FALSE(v.scenes[2].on);
}

void test_unknown_drive_model_still_shows_number(void) {
  PresetManager pm;
  pm.onMg30Preset(makeScene(0, 21, true, 9, true, "Gen2 Tone"));
  const BoardView v = pm.view();

  TEST_ASSERT_TRUE(v.scenes[0].valid);
  TEST_ASSERT_EQUAL(21, v.scenes[0].model);
  TEST_ASSERT_EQUAL_STRING("EFX #21", v.scenes[0].name);
  TEST_ASSERT_EQUAL_STRING("EQ #9", v.eq.name);
}

void test_scene_cc_changes_current_scene(void) {
  PresetManager pm;
  loadThreeScenes(pm);

  TEST_ASSERT_TRUE(pm.onControlChange(80, 2));  // default map: 0=S1, 1=S2, 2=S3
  BoardView v = pm.view();
  TEST_ASSERT_EQUAL(2, v.currentScene);
  TEST_ASSERT_FALSE(v.scenes[0].current);
  TEST_ASSERT_TRUE(v.scenes[2].current);

  // EQ tile follows the current scene (S3: 6-Band on)
  TEST_ASSERT_EQUAL_STRING("6-Band", v.eq.name);
  TEST_ASSERT_TRUE(v.eq.on);

  TEST_ASSERT_TRUE(pm.onControlChange(80, 1));
  v = pm.view();
  TEST_ASSERT_EQUAL(1, v.currentScene);
  TEST_ASSERT_EQUAL_STRING("Para", v.eq.name);
  TEST_ASSERT_TRUE(v.eq.on);

  // Unknown scene value: no change
  TEST_ASSERT_FALSE(pm.onControlChange(80, 9));
  TEST_ASSERT_EQUAL(1, pm.view().currentScene);
}

void test_custom_scene_cc_values(void) {
  PresetManager pm;
  loadThreeScenes(pm);
  pm.setSceneCcValues(10, 20, 30);

  TEST_ASSERT_FALSE(pm.onControlChange(80, 0));
  TEST_ASSERT_TRUE(pm.onControlChange(80, 30));
  TEST_ASSERT_EQUAL(2, pm.view().currentScene);
  TEST_ASSERT_TRUE(pm.onControlChange(80, 10));
  TEST_ASSERT_EQUAL(0, pm.view().currentScene);
}

void test_eq_cc_updates_eq_tile_for_current_scene(void) {
  PresetManager pm;
  loadThreeScenes(pm);

  // Scene 1 (current): EQ was Para off in the read data.
  // CC 4 = 2 -> Align on (model 2, no off flag)
  TEST_ASSERT_TRUE(pm.onControlChange(4, 2));
  BoardView v = pm.view();
  TEST_ASSERT_EQUAL_STRING("Align", v.eq.name);
  TEST_ASSERT_TRUE(v.eq.on);
  TEST_ASSERT_TRUE(v.eq.fromHardware);

  // CC 4 = 2 + 64 = 66 -> Align off
  TEST_ASSERT_TRUE(pm.onControlChange(4, 2 | 0x40));
  v = pm.view();
  TEST_ASSERT_EQUAL_STRING("Align", v.eq.name);
  TEST_ASSERT_FALSE(v.eq.on);

  // Model 0 or model 5 is not a valid EQ switch value: ignored
  TEST_ASSERT_FALSE(pm.onControlChange(4, 0));
  TEST_ASSERT_FALSE(pm.onControlChange(4, 5));
  TEST_ASSERT_EQUAL_STRING("Align", pm.view().eq.name);

  // The override is per scene: switch to scene 2, read data shows Para on
  pm.onControlChange(80, 1);
  v = pm.view();
  TEST_ASSERT_EQUAL_STRING("Para", v.eq.name);
  TEST_ASSERT_TRUE(v.eq.on);
}

void test_other_cc_is_ignored(void) {
  PresetManager pm;
  loadThreeScenes(pm);

  TEST_ASSERT_FALSE(pm.onControlChange(6, 5));   // MOD block, not shown on the screen
  TEST_ASSERT_FALSE(pm.onControlChange(7, 50));  // DLY block, not shown on the screen
  TEST_ASSERT_FALSE(pm.onControlChange(0, 3));   // bank select belongs to ControllerState
  TEST_ASSERT_EQUAL(0, pm.view().currentScene);
}

void test_efx_cc_updates_current_scene_drive(void) {
  PresetManager pm;
  loadThreeScenes(pm);

  // Scene 1 drive is T Scream (5) on. CC 2 = 10 -> Crunch on (model 10).
  TEST_ASSERT_TRUE(pm.onControlChange(2, 10));
  BoardView v = pm.view();
  TEST_ASSERT_EQUAL(10, v.scenes[0].model);
  TEST_ASSERT_EQUAL_STRING("Crunch", v.scenes[0].name);
  TEST_ASSERT_TRUE(v.scenes[0].on);
  TEST_ASSERT_TRUE(v.scenes[0].fromHardware);

  // CC 2 = 10 + 0x40 = 74 -> Crunch off.
  TEST_ASSERT_TRUE(pm.onControlChange(2, 10 | 0x40));
  v = pm.view();
  TEST_ASSERT_EQUAL_STRING("Crunch", v.scenes[0].name);
  TEST_ASSERT_FALSE(v.scenes[0].on);

  // Other scenes are not touched by a CC 2 for the current scene.
  TEST_ASSERT_EQUAL_STRING("Blues Drv", v.scenes[1].name);
  TEST_ASSERT_EQUAL_STRING("Eat Dist", v.scenes[2].name);

  // Model 0 is not valid: ignored.
  TEST_ASSERT_FALSE(pm.onControlChange(2, 0));
  TEST_ASSERT_EQUAL_STRING("Crunch", pm.view().scenes[0].name);

  // Without MG-30 data a CC 2 does not change the default icon.
  PresetManager empty;
  TEST_ASSERT_FALSE(empty.onControlChange(2, 10));
  TEST_ASSERT_EQUAL(5, empty.view().scenes[0].model);
  TEST_ASSERT_EQUAL_STRING("T Scream", empty.view().scenes[0].name);
}

void test_new_mg30_data_clears_eq_override(void) {
  PresetManager pm;
  loadThreeScenes(pm);
  pm.onControlChange(4, 2 | 0x40);  // override: Align off
  TEST_ASSERT_EQUAL_STRING("Align", pm.view().eq.name);

  // A fresh read of scene 1 says Para on: the read data wins.
  pm.onMg30Preset(makeScene(0, 5, true, 4, true, "Clean Blues"));
  const BoardView v = pm.view();
  TEST_ASSERT_EQUAL_STRING("Para", v.eq.name);
  TEST_ASSERT_TRUE(v.eq.on);
}

void test_program_change_clears_old_scene_data(void) {
  PresetManager pm;
  loadThreeScenes(pm);

  pm.onProgramChange(37);
  const BoardView v = pm.view();
  TEST_ASSERT_TRUE(v.hasPreset);
  TEST_ASSERT_FALSE(v.mg30Data);
  // Old live MG-30 data is gone. Stored preset table data for 37 (10B
  // "MAY P CLEAN") is used: T Scream in all scenes, bypassed.
  TEST_ASSERT_EQUAL_STRING("MAY P CLEAN", v.presetName);
  for (int s = 0; s < 3; ++s) {
    TEST_ASSERT_FALSE(v.scenes[s].fromHardware);
    TEST_ASSERT_TRUE(v.scenes[s].fromTable);
    TEST_ASSERT_TRUE(v.scenes[s].onKnown);
    TEST_ASSERT_FALSE(v.scenes[s].on);
    TEST_ASSERT_EQUAL(5, v.scenes[s].model);
    TEST_ASSERT_EQUAL_STRING("T Scream", v.scenes[s].name);
  }
  TEST_ASSERT_FALSE(v.eq.fromHardware);
  TEST_ASSERT_TRUE(v.eq.fromTable);
  TEST_ASSERT_TRUE(v.eq.onKnown);
  TEST_ASSERT_TRUE(v.eq.on);
  TEST_ASSERT_EQUAL(3, v.eq.model);
  TEST_ASSERT_EQUAL_STRING("10-Band", v.eq.name);
  TEST_ASSERT_EQUAL(37, v.program);
  TEST_ASSERT_EQUAL(9, v.bank);
  TEST_ASSERT_EQUAL(1, v.slot);
}

void test_stored_table_gives_drive_per_patch_and_scene(void) {
  PresetManager pm;
  // Program 1 = 01B "MAIN OD STRAT": S1 T Scream, S2 RIV BLUEFLOG COMBO,
  // S3 HORSEMAN, all on.
  pm.onProgramChange(1);
  BoardView v = pm.view();
  TEST_ASSERT_EQUAL_STRING("MAIN OD STRAT", v.presetName);
  TEST_ASSERT_EQUAL(5, v.scenes[0].model);
  TEST_ASSERT_EQUAL(19, v.scenes[1].model);
  TEST_ASSERT_EQUAL(17, v.scenes[2].model);
  TEST_ASSERT_EQUAL_STRING("RIV BLUEFLOG COMBO", v.scenes[1].name);
  TEST_ASSERT_EQUAL_STRING("HORSEMAN", v.scenes[2].name);
  for (int s = 0; s < 3; ++s) {
    TEST_ASSERT_TRUE(v.scenes[s].valid);
    TEST_ASSERT_TRUE(v.scenes[s].fromTable);
    TEST_ASSERT_TRUE(v.scenes[s].on);
    TEST_ASSERT_TRUE(v.scenes[s].onKnown);
  }

  // Scene switch follows the CC 80 value: the tile of that scene is shown.
  TEST_ASSERT_TRUE(pm.onControlChange(80, 1));
  v = pm.view();
  TEST_ASSERT_EQUAL(1, v.currentScene);
  TEST_ASSERT_EQUAL(19, v.scenes[v.currentScene].model);
  TEST_ASSERT_TRUE(pm.onControlChange(80, 2));
  v = pm.view();
  TEST_ASSERT_EQUAL(2, v.currentScene);
  TEST_ASSERT_EQUAL(17, v.scenes[v.currentScene].model);

  // Program 0 = 01A: T Scream, S1 bypassed, S2 and S3 on.
  pm.onProgramChange(0);
  v = pm.view();
  TEST_ASSERT_EQUAL_STRING("MAIN OD STRAT", v.presetName);
  TEST_ASSERT_FALSE(v.scenes[0].on);
  TEST_ASSERT_TRUE(v.scenes[1].on);
  TEST_ASSERT_TRUE(v.scenes[2].on);

  // Manual icon still wins over the table.
  PresetManager manual;
  manual.onProgramChange(1);
  manual.setManualDrive(1, 8);  // Eat Dist
  v = manual.view();
  TEST_ASSERT_FALSE(v.scenes[1].fromTable);
  TEST_ASSERT_FALSE(v.scenes[1].onKnown);
  TEST_ASSERT_EQUAL_STRING("Eat Dist", v.scenes[1].name);
  TEST_ASSERT_EQUAL(17, v.scenes[2].model);  // HORSEMAN, still from the table

  // Table data clears when the display is cleared.
  pm.clear();
  v = pm.view();
  TEST_ASSERT_FALSE(v.hasPreset);
  TEST_ASSERT_FALSE(v.scenes[0].fromTable);
  TEST_ASSERT_EQUAL_STRING("T Scream", v.scenes[0].name);  // default icon
}

void test_stored_table_follows_switches_without_mg30(void) {
  PresetManager pm;
  // Program 2 = 01C "MAIN OD STRAT": S1/S2 RIV BLUEFLOG COMBO, S3 ST Singer.
  pm.onProgramChange(2);
  BoardView v = pm.view();
  TEST_ASSERT_TRUE(v.tableData);
  TEST_ASSERT_FALSE(v.mg30Data);
  TEST_ASSERT_FALSE(v.demo);
  TEST_ASSERT_EQUAL_STRING("MAIN OD STRAT", v.presetName);
  TEST_ASSERT_TRUE(v.scenes[0].fromTable);
  TEST_ASSERT_TRUE(v.scenes[2].onKnown);

  // Scene select by CC 80, like the Chocolate Plus switches.
  TEST_ASSERT_TRUE(pm.onControlChange(80, 2));
  v = pm.view();
  TEST_ASSERT_EQUAL(2, v.currentScene);
  TEST_ASSERT_EQUAL_STRING("ST Singer", v.scenes[2].name);
  TEST_ASSERT_TRUE(v.scenes[2].fromTable);

  // EQ switch (CC 4) wins for the current scene.
  TEST_ASSERT_TRUE(pm.onControlChange(4, 2 | 0x40));
  v = pm.view();
  TEST_ASSERT_EQUAL_STRING("Align", v.eq.name);
  TEST_ASSERT_FALSE(v.eq.on);

  // Drive switch (CC 2) changes the drive tile of the current scene.
  TEST_ASSERT_TRUE(pm.onControlChange(2, 8 | 0x40));
  v = pm.view();
  TEST_ASSERT_EQUAL_STRING("Eat Dist", v.scenes[2].name);
  TEST_ASSERT_FALSE(v.scenes[2].on);
  TEST_ASSERT_TRUE(v.scenes[2].onKnown);
  TEST_ASSERT_FALSE(v.scenes[2].fromTable);

  // Other scenes keep their stored table data.
  TEST_ASSERT_EQUAL_STRING("RIV BLUEFLOG COMBO", v.scenes[0].name);
  TEST_ASSERT_TRUE(v.scenes[0].fromTable);

  // A new preset clears the switch overrides and uses that preset's table.
  pm.onProgramChange(1);
  v = pm.view();
  TEST_ASSERT_EQUAL_STRING("T Scream", v.scenes[0].name);
  TEST_ASSERT_EQUAL_STRING("HORSEMAN", v.scenes[2].name);
  TEST_ASSERT_TRUE(v.scenes[2].on);
  TEST_ASSERT_TRUE(v.tableData);
}

void test_new_mg30_data_clears_efx_override(void) {
  PresetManager pm;
  pm.onProgramChange(1);
  TEST_ASSERT_TRUE(pm.onControlChange(2, 8));  // Eat Dist on
  TEST_ASSERT_EQUAL_STRING("Eat Dist", pm.view().scenes[0].name);

  pm.onMg30Preset(makeScene(0, 5, true, 4, false, "Real Tone"));
  const BoardView v = pm.view();
  TEST_ASSERT_EQUAL_STRING("T Scream", v.scenes[0].name);
  TEST_ASSERT_TRUE(v.scenes[0].fromHardware);
  TEST_ASSERT_TRUE(v.scenes[0].on);
}

void test_invalid_preset_is_ignored(void) {
  PresetManager pm;
  Mg30Protocol::Preset bad;
  bad.valid = false;
  bad.part = 0;
  pm.onMg30Preset(bad);
  TEST_ASSERT_FALSE(pm.view().mg30Data);

  Mg30Protocol::Preset badPart = makeScene(0, 5, true, 4, true, "X");
  badPart.part = 3;
  pm.onMg30Preset(badPart);
  TEST_ASSERT_FALSE(pm.view().mg30Data);
}

void test_demo_is_marked_as_not_hardware(void) {
  PresetManager pm;
  pm.loadDemo();
  const BoardView v = pm.view();

  TEST_ASSERT_TRUE(v.demo);
  TEST_ASSERT_TRUE(v.hasPreset);
  TEST_ASSERT_FALSE(v.mg30Data);
  TEST_ASSERT_EQUAL_STRING("DEMO TONE", v.presetName);
  TEST_ASSERT_EQUAL_STRING("T Scream", v.scenes[0].name);
  TEST_ASSERT_EQUAL_STRING("Blues Drv", v.scenes[1].name);
  TEST_ASSERT_EQUAL_STRING("Eat Dist", v.scenes[2].name);
  TEST_ASSERT_FALSE(v.scenes[0].fromHardware);
  TEST_ASSERT_EQUAL_STRING("Para", v.eq.name);
  TEST_ASSERT_TRUE(v.eq.on);
  TEST_ASSERT_FALSE(v.eq.fromHardware);

  // Real MG-30 data replaces the demo.
  pm.onMg30Preset(makeScene(0, 5, true, 4, false, "Real Tone"));
  const BoardView real = pm.view();
  TEST_ASSERT_FALSE(real.demo);
  TEST_ASSERT_TRUE(real.mg30Data);
  TEST_ASSERT_EQUAL_STRING("Real Tone", real.presetName);
  TEST_ASSERT_TRUE(real.scenes[0].fromHardware);
}

void test_manual_drive_icons_when_no_mg30_data(void) {
  PresetManager pm;
  pm.setManualDrive(0, 5);  // T Scream
  pm.setManualDrive(2, 8);  // Eat Dist
  BoardView v = pm.view();

  TEST_ASSERT_FALSE(v.mg30Data);
  TEST_ASSERT_TRUE(v.scenes[0].valid);
  TEST_ASSERT_FALSE(v.scenes[0].fromHardware);
  TEST_ASSERT_FALSE(v.scenes[0].onKnown);
  TEST_ASSERT_EQUAL(5, v.scenes[0].model);
  TEST_ASSERT_EQUAL_STRING("T Scream", v.scenes[0].name);
  TEST_ASSERT_EQUAL_STRING("Eat Dist", v.scenes[2].name);
  TEST_ASSERT_EQUAL_STRING("T Scream", v.scenes[1].name);  // default

  // Scene select follows the switches.
  TEST_ASSERT_TRUE(pm.onControlChange(80, 2));
  TEST_ASSERT_EQUAL(2, pm.view().currentScene);
  TEST_ASSERT_TRUE(pm.view().scenes[2].current);

  // Model 0 goes back to the default icon.
  pm.setManualDrive(0, 0);
  TEST_ASSERT_TRUE(pm.view().scenes[0].valid);
  TEST_ASSERT_EQUAL_STRING("T Scream", pm.view().scenes[0].name);

  // Real MG-30 data wins over the manual icon.
  pm.onMg30Preset(makeScene(2, 6, true, 4, false, "Real Tone"));
  v = pm.view();
  TEST_ASSERT_TRUE(v.scenes[2].fromHardware);
  TEST_ASSERT_EQUAL_STRING("Blues Drv", v.scenes[2].name);
}

void test_set_current_scene_from_monitor(void) {
  PresetManager pm;
  loadThreeScenes(pm);

  pm.setCurrentScene(2);
  BoardView v = pm.view();
  TEST_ASSERT_EQUAL(2, v.currentScene);
  TEST_ASSERT_TRUE(v.scenes[2].current);
  TEST_ASSERT_FALSE(v.scenes[0].current);
  TEST_ASSERT_EQUAL_STRING("Eat Dist", v.scenes[v.currentScene].name);
  TEST_ASSERT_EQUAL_STRING("6-Band", v.eq.name);
  TEST_ASSERT_TRUE(v.eq.on);

  pm.setCurrentScene(1);
  v = pm.view();
  TEST_ASSERT_EQUAL(1, v.currentScene);
  TEST_ASSERT_EQUAL_STRING("Blues Drv", v.scenes[v.currentScene].name);
  TEST_ASSERT_EQUAL_STRING("Para", v.eq.name);

  // Out of range: no change.
  pm.setCurrentScene(3);
  TEST_ASSERT_EQUAL(1, pm.view().currentScene);
}

void test_clear(void) {
  PresetManager pm;
  loadThreeScenes(pm);
  pm.clear();
  const BoardView v = pm.view();
  TEST_ASSERT_FALSE(v.hasPreset);
  TEST_ASSERT_FALSE(v.mg30Data);
  TEST_ASSERT_FALSE(v.scenes[0].fromHardware);
  TEST_ASSERT_TRUE(v.scenes[0].valid);  // default icon
  TEST_ASSERT_TRUE(v.eq.valid);         // default icon
}

int main(int argc, char** argv) {
  (void)argc;
  (void)argv;
  UNITY_BEGIN();
  RUN_TEST(test_no_data_shows_default_icons);
  RUN_TEST(test_eq_icon_when_no_mg30_data);
  RUN_TEST(test_three_scenes_give_three_drive_tiles);
  RUN_TEST(test_unknown_drive_model_still_shows_number);
  RUN_TEST(test_scene_cc_changes_current_scene);
  RUN_TEST(test_custom_scene_cc_values);
  RUN_TEST(test_eq_cc_updates_eq_tile_for_current_scene);
  RUN_TEST(test_other_cc_is_ignored);
  RUN_TEST(test_efx_cc_updates_current_scene_drive);
  RUN_TEST(test_new_mg30_data_clears_eq_override);
  RUN_TEST(test_program_change_clears_old_scene_data);
  RUN_TEST(test_stored_table_gives_drive_per_patch_and_scene);
  RUN_TEST(test_stored_table_follows_switches_without_mg30);
  RUN_TEST(test_new_mg30_data_clears_efx_override);
  RUN_TEST(test_invalid_preset_is_ignored);
  RUN_TEST(test_demo_is_marked_as_not_hardware);
  RUN_TEST(test_manual_drive_icons_when_no_mg30_data);
  RUN_TEST(test_set_current_scene_from_monitor);
  RUN_TEST(test_clear);
  return UNITY_END();
}
