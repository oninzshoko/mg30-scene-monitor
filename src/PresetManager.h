#pragma once
#include <stdint.h>

#include <mutex>

#include "Mg30Protocol.h"

// One display tile: SCENE 1..3 (the drive that is assigned to that scene) or EQ.
struct EffectTile {
  bool valid = false;         // model is known
  bool fromHardware = false;  // true: read live from the MG-30 or its CC; false: demo / table / manual / default
  bool fromTable = false;     // true: stored MG-30 preset data from Mg30PresetTable
  bool onKnown = false;       // true: on/off was reported; false: state unknown (badge "--")
  char name[20] = {0};        // model name, for example "T Scream"
  uint8_t model = 0;          // MG-30 model number
  bool on = false;
  bool current = false;       // scene tile that is selected now
};

// Everything the screen shows. Built from hardware data only, except when
// the demo is loaded.
struct BoardView {
  bool hasPreset = false;     // a preset is selected (PC seen or MG-30 data read)
  bool mg30Data = false;      // at least one scene was read from the MG-30
  bool tableData = false;     // stored MG-30 preset table data is shown (not live)
  bool demo = false;          // sample data, NOT from hardware
  uint8_t program = 0;        // 0..127
  int bank = -1;              // 0-based, -1 = unknown
  int slot = -1;              // 0..3 (A..D), -1 = unknown
  char presetName[17] = {0};  // MG-30 preset name, "-" when unknown
  int currentScene = 0;       // 0..2
  EffectTile scenes[3];
  EffectTile eq;
};

// Holds the three MG-30 scenes (S1..S3) of the current preset and turns them
// into the four tiles of the display.
//
// Data sources:
//  - MG-30 preset replies (part 0..2 = scene S1..S3): drive and EQ model
//  - Stored MG-30 preset table (Mg30PresetTable): saved values of the
//    selected preset, so the screen also works without the USB link
//  - Chocolate Plus CC (forwarded to the MG-30): scene select, drive switch,
//    EQ switch
// The display never invents values: stored data is marked as stored (fromTable).
class PresetManager {
 public:
  // Icon shown when there is no MG-30 data and no manual model (m command).
  static constexpr uint8_t kDefaultDriveModel = 5;  // T Scream
  static constexpr uint8_t kDefaultEqModel = 1;     // 6-Band

  PresetManager();

  // Scene CC (HardwareConfig::kMg30SceneCc) value that selects each scene.
  void setSceneCcValues(uint8_t s1Value, uint8_t s2Value, uint8_t s3Value);

  // Select the scene shown on the screen (0..2). Other values are ignored.
  void setCurrentScene(uint8_t scene);

  // A decoded MG-30 scene reply. part 0..2 = S1..S3.
  void onMg30Preset(const Mg30Protocol::Preset& preset);

  // Manual drive model shown for scene 0..2 when no MG-30 data is available.
  // model 1..20 = MG-30 EFX model, 0 = not set. Used only without MG-30 data.
  void setManualDrive(uint8_t scene, uint8_t model);
  uint8_t manualDrive(uint8_t scene) const;

  // Control Change from the Chocolate Plus. Returns true when it was used
  // here (scene select or EQ switch).
  bool onControlChange(uint8_t controller, uint8_t value);

  // Program Change from the Chocolate Plus: the old MG-30 data is now stale.
  void onProgramChange(uint8_t program);

  // Manual sample preset to check the screen without an MG-30. Marked as demo.
  void loadDemo();
  void clear();

  BoardView view() const;

 private:
  struct EqOverride {
    bool set = false;
    uint8_t model = 0;
    bool on = false;
  };
  struct EfxOverride {
    bool set = false;
    uint8_t model = 0;
    bool on = false;
  };

  mutable std::mutex mutex_;
  uint8_t sceneCcValues_[3] = {0, 1, 2};
  Mg30Protocol::Preset scenes_[3];  // decoded MG-30 scenes of the current preset
  bool hasPreset_ = false;
  bool mg30Data_ = false;
  bool demo_ = false;
  uint8_t program_ = 0;
  int currentScene_ = 0;
  EqOverride eqOverride_[3];
  EfxOverride efxOverride_[3];
  uint8_t lastEqModel_ = kDefaultEqModel;  // EQ model from the last CC 4

  Mg30Protocol::Preset demoScenes_[3];
  uint8_t manualDrive_[3] = {0, 0, 0};
};
