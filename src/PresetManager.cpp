#include "PresetManager.h"

#include <stdio.h>
#include <string.h>

#include "HardwareConfig.h"
#include "Mg30PresetTable.h"

PresetManager::PresetManager() {
  sceneCcValues_[0] = HardwareConfig::kSceneCcValueS1;
  sceneCcValues_[1] = HardwareConfig::kSceneCcValueS2;
  sceneCcValues_[2] = HardwareConfig::kSceneCcValueS3;
}

void PresetManager::setSceneCcValues(uint8_t s1Value, uint8_t s2Value, uint8_t s3Value) {
  std::lock_guard<std::mutex> lock(mutex_);
  sceneCcValues_[0] = s1Value;
  sceneCcValues_[1] = s2Value;
  sceneCcValues_[2] = s3Value;
}

void PresetManager::setCurrentScene(uint8_t scene) {
  if (scene >= Mg30Protocol::kSceneCount) {
    return;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  currentScene_ = scene;
}

void PresetManager::onMg30Preset(const Mg30Protocol::Preset& preset) {
  if (!preset.valid || preset.part >= Mg30Protocol::kSceneCount) {
    return;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  demo_ = false;
  scenes_[preset.part] = preset;
  mg30Data_ = true;
  hasPreset_ = true;
  program_ = preset.program;
  // New hardware data replaces the optimistic switch state for this scene.
  eqOverride_[preset.part].set = false;
  efxOverride_[preset.part] = EfxOverride();
}

void PresetManager::setManualDrive(uint8_t scene, uint8_t model) {
  if (scene >= Mg30Protocol::kSceneCount) {
    return;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  manualDrive_[scene] = model;
}

uint8_t PresetManager::manualDrive(uint8_t scene) const {
  if (scene >= Mg30Protocol::kSceneCount) {
    return 0;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  return manualDrive_[scene];
}

bool PresetManager::onControlChange(uint8_t controller, uint8_t value) {
  std::lock_guard<std::mutex> lock(mutex_);

  // Scene select (MG-30 "Scene" control change).
  if (controller == HardwareConfig::kMg30SceneCc) {
    for (int s = 0; s < 3; ++s) {
      if (value == sceneCcValues_[s]) {
        currentScene_ = s;
        return true;
      }
    }
    return false;
  }

  // EFX (drive) block switch. Value = model number (1..20), plus 0x40 when off.
  // Applied to the current scene when live MG-30 data or stored preset table
  // data (a known preset) is shown.
  if (controller == HardwareConfig::kMg30EfxCc) {
    const uint8_t model = value & Mg30Protocol::kModelMask;
    const bool on = (value & Mg30Protocol::kOffFlag) == 0;
    if (model >= 1 && !demo_ && (scenes_[currentScene_].valid || hasPreset_)) {
      EfxOverride& efx = efxOverride_[currentScene_];
      efx.set = true;
      efx.model = model;
      efx.on = on;
      return true;
    }
    return false;
  }

  // EQ block switch. Value = model number (1..4), plus 0x40 when the block is off.
  if (controller == HardwareConfig::kMg30EqCc) {
    const uint8_t model = value & Mg30Protocol::kModelMask;
    const bool on = (value & Mg30Protocol::kOffFlag) == 0;
    if (model >= 1 && model <= 4) {
      lastEqModel_ = model;
      EqOverride& eq = eqOverride_[currentScene_];
      eq.set = true;
      eq.model = model;
      eq.on = on;
      return true;
    }
  }
  return false;
}

void PresetManager::onProgramChange(uint8_t program) {
  std::lock_guard<std::mutex> lock(mutex_);
  program_ = program;
  hasPreset_ = true;
  demo_ = false;
  mg30Data_ = false;
  for (int s = 0; s < 3; ++s) {
    scenes_[s] = Mg30Protocol::Preset();
    eqOverride_[s] = EqOverride();
    efxOverride_[s] = EfxOverride();
  }
}

void PresetManager::loadDemo() {
  std::lock_guard<std::mutex> lock(mutex_);
  demo_ = true;
  hasPreset_ = true;
  mg30Data_ = false;
  program_ = 5;
  currentScene_ = 0;
  for (int s = 0; s < 3; ++s) {
    Mg30Protocol::Preset p;
    p.valid = true;
    p.command = Mg30Protocol::kCommandEditBuffer;
    p.program = program_;
    p.part = (uint8_t)s;
    snprintf(p.name, sizeof(p.name), "DEMO TONE");
    demoScenes_[s] = p;
    eqOverride_[s] = EqOverride();
  }
  demoScenes_[0].blocks[Mg30Protocol::kBlockEfx].model = 5;   // T Scream
  demoScenes_[0].blocks[Mg30Protocol::kBlockEfx].on = true;
  demoScenes_[1].blocks[Mg30Protocol::kBlockEfx].model = 6;   // Blues Drv
  demoScenes_[1].blocks[Mg30Protocol::kBlockEfx].on = true;
  demoScenes_[2].blocks[Mg30Protocol::kBlockEfx].model = 8;   // Eat Dist
  demoScenes_[2].blocks[Mg30Protocol::kBlockEfx].on = true;
  for (int s = 0; s < 3; ++s) {
    demoScenes_[s].blocks[Mg30Protocol::kBlockEq].model = 4;  // Para
    demoScenes_[s].blocks[Mg30Protocol::kBlockEq].on = (s == 0);
  }
}

void PresetManager::clear() {
  std::lock_guard<std::mutex> lock(mutex_);
  for (int s = 0; s < 3; ++s) {
    scenes_[s] = Mg30Protocol::Preset();
    eqOverride_[s] = EqOverride();
    efxOverride_[s] = EfxOverride();
    demoScenes_[s] = Mg30Protocol::Preset();
  }
  hasPreset_ = false;
  mg30Data_ = false;
  demo_ = false;
  program_ = 0;
  currentScene_ = 0;
}

BoardView PresetManager::view() const {
  std::lock_guard<std::mutex> lock(mutex_);

  BoardView v;
  v.hasPreset = hasPreset_;
  v.mg30Data = mg30Data_;
  v.demo = demo_;
  v.program = program_;
  v.bank = program_ / 4;
  v.slot = program_ % 4;
  v.currentScene = currentScene_;
  snprintf(v.presetName, sizeof(v.presetName), "-");

  const Mg30Protocol::Preset* source = demo_ ? demoScenes_ : scenes_;

  // Preset name: use the first valid scene (the name is the same in all scenes).
  for (int s = 0; s < 3; ++s) {
    if (source[s].valid && source[s].name[0] != '\0') {
      snprintf(v.presetName, sizeof(v.presetName), "%s", source[s].name);
      break;
    }
  }
  // No live MG-30 data: use the preset name from the stored preset table.
  if (v.presetName[0] == '-' && v.presetName[1] == '\0' && hasPreset_ && !demo_) {
    const char* tableName = Mg30PresetTable::name(program_);
    if (tableName != nullptr && tableName[0] != '\0') {
      snprintf(v.presetName, sizeof(v.presetName), "%s", tableName);
    }
  }

  // Scene tiles: drive (EFX block) of each scene.
  for (int s = 0; s < 3; ++s) {
    EffectTile& tile = v.scenes[s];
    tile.current = (s == currentScene_);
    const Mg30Protocol::Preset& preset = source[s];
    uint8_t model = 0;
    const EfxOverride& override = efxOverride_[s];
    if (!demo_ && override.set) {
      // Last EFX switch CC (CC 2) for this scene wins over read/table data.
      tile.valid = true;
      tile.fromHardware = true;
      tile.onKnown = true;
      model = override.model;
      tile.on = override.on;
    } else if (preset.valid) {
      const Mg30Protocol::Block& efx = preset.blocks[Mg30Protocol::kBlockEfx];
      tile.valid = true;
      tile.fromHardware = !demo_;
      tile.onKnown = true;
      model = efx.model;
      tile.on = efx.on;
    } else if (!demo_) {
      // No live MG-30 data in this wiring. Use, in order:
      //  1. the manual model (m command),
      //  2. the stored preset table for this program and scene,
      //  3. the default drive icon (state not known).
      tile.valid = true;
      tile.fromHardware = false;
      tile.onKnown = false;
      uint8_t tableModel = 0;
      bool tableOn = false;
      if (manualDrive_[s] != 0) {
        model = manualDrive_[s];
      } else if (hasPreset_ &&
                 Mg30PresetTable::drive(program_, (uint8_t)s, tableModel, tableOn)) {
        model = tableModel;
        tile.on = tableOn;
        tile.onKnown = true;
        tile.fromTable = true;
      } else {
        model = kDefaultDriveModel;
      }
    } else {
      continue;
    }
    tile.model = model;
    const char* name = Mg30Protocol::efxModelName(model);
    if (name != nullptr) {
      snprintf(tile.name, sizeof(tile.name), "%s", name);
    } else if (model != 0) {
      snprintf(tile.name, sizeof(tile.name), "EFX #%u", model);
    } else {
      snprintf(tile.name, sizeof(tile.name), "none");
    }
  }

  // EQ tile: current scene. A recent EQ switch CC wins over the read data.
  v.tableData = v.scenes[0].fromTable || v.scenes[1].fromTable || v.scenes[2].fromTable;
  const int scene = currentScene_;
  const EqOverride& override = eqOverride_[scene];
  const Mg30Protocol::Preset& preset = source[scene];
  EffectTile& eq = v.eq;
  if (override.set) {
    eq.valid = true;
    eq.fromHardware = true;
    eq.onKnown = true;
    eq.model = override.model;
    eq.on = override.on;
    const char* name = Mg30Protocol::eqModelName(override.model);
    snprintf(eq.name, sizeof(eq.name), "%s", name != nullptr ? name : "EQ");
  } else if (preset.valid) {
    const Mg30Protocol::Block& block = preset.blocks[Mg30Protocol::kBlockEq];
    eq.valid = true;
    eq.fromHardware = !demo_;
    eq.onKnown = true;
    eq.model = block.model;
    eq.on = block.on;
    const char* name = Mg30Protocol::eqModelName(block.model);
    if (name != nullptr) {
      snprintf(eq.name, sizeof(eq.name), "%s", name);
    } else if (block.model != 0) {
      snprintf(eq.name, sizeof(eq.name), "EQ #%u", block.model);
    } else {
      snprintf(eq.name, sizeof(eq.name), "none");
    }
  } else {
    uint8_t tableModel = 0;
    bool tableOn = false;
    if (hasPreset_ && Mg30PresetTable::eq(program_, (uint8_t)scene, tableModel, tableOn)) {
      // Stored EQ model of this preset and scene.
      eq.valid = true;
      eq.fromHardware = false;
      eq.fromTable = true;
      eq.onKnown = true;
      eq.model = tableModel;
      eq.on = tableOn;
      const char* name = Mg30Protocol::eqModelName(tableModel);
      snprintf(eq.name, sizeof(eq.name), "%s", name != nullptr ? name : "EQ");
      v.tableData = true;
    } else {
      // No MG-30 data: show the EQ model last seen on CC 4 (default 6-Band).
      // The on/off state of this scene is not known until switch 4 is pressed.
      eq.valid = true;
      eq.fromHardware = false;
      eq.onKnown = false;
      eq.model = lastEqModel_;
      const char* name = Mg30Protocol::eqModelName(lastEqModel_);
      snprintf(eq.name, sizeof(eq.name), "%s", name != nullptr ? name : "EQ");
    }
  }

  return v;
}
