// M-VAVE Chocolate Plus smart preset display
// BLE central for the Chocolate Plus, MG-30 scene decoder and TFT scene screen.
//
// The screen shows four tiles:
//   SCENE 1, SCENE 2, SCENE 3  - the drive (EFX) model of each MG-30 scene
//   EQ                         - the EQ model of the current scene
// Data comes from the MG-30 (SysEx scene reads) and the Chocolate Plus (PC/CC).
// Without MG-30 data the tiles stay empty. 't' loads a clearly marked demo.

#include <Arduino.h>
#include <Preferences.h>

#include "BluetoothManager.h"
#include "ControllerState.h"
#include "DisplayManager.h"
#include "HardwareConfig.h"
#include "Logger.h"
#include "MIDIManager.h"
#include "Mg30Link.h"
#include "Mg30Protocol.h"
#include "PresetManager.h"
#include "UIManager.h"

namespace {

MIDIManager gMidi;
ControllerState gState;
PresetManager gPreset;
Mg30Link gLink(gPreset);
BluetoothManager gBluetooth(gMidi);

DisplayManager gDisplay;
UIManager gUi(gDisplay);
bool gDisplayReady = false;

// Print the current bank and preset state. Call after a preset or bank change,
// or from the serial command 'p'.
void printState(const char* reason) {
  const ControllerState::Snapshot s = gState.snapshot();

  if (!s.valid) {
    logLine("STATE  no preset yet  (%s)  last: %s", reason,
            s.lastMessage[0] != '\0' ? s.lastMessage : "-");
    return;
  }

  // Bank and preset are shown from 1, as on the controller screen.
  if (s.bankFromController) {
    logLine("STATE  Bank %d, Preset %d  (PC %u, ch %u)  [%s]  last: %s", s.bank + 1,
            s.preset + 1, s.program, s.channel, reason, s.lastMessage);
  } else {
    logLine("STATE  Bank %d, Preset %d of %u  (PC %u, ch %u)  [%s]  last: %s", s.bank + 1,
            s.preset + 1, s.programsPerBank, s.program, s.channel, reason, s.lastMessage);
  }
}

constexpr uint8_t kNoProgram = 255;

void saveProgram(uint8_t program) {
  Preferences prefs;
  if (!prefs.begin("mg30ui", false)) {
    return;
  }
  prefs.putUChar("prog", program);
  prefs.end();
}

void loadProgram() {
  Preferences prefs;
  if (!prefs.begin("mg30ui", true)) {
    return;
  }
  const uint8_t program = prefs.getUChar("prog", kNoProgram);
  prefs.end();
  if (program <= 127) {
    gPreset.onProgramChange(program);
    logLine("Stored MG-30 preset %02d%c loaded from the preset table.", program / 4 + 1,
            'A' + program % 4);
  }
}

// Prints decoded MIDI messages to serial and updates the state modules.
class SerialMidiLogger : public MidiListener {
 public:
  void onProgramChange(uint8_t channel, uint8_t program) override {
    char text[48];
    snprintf(text, sizeof(text), "PC %u on ch %u", program, channel);
    logLine("PC    ch=%2u  program=%3u", channel, program);
    gState.setLastMessage(text);
    gState.onProgramChange(channel, program);
    gPreset.onProgramChange(program);  // stored table content of this preset
    saveProgram(program);
    if (gLink.connected()) {
      gLink.queueProgramChange(channel, program);  // relay to the MG-30
    }
    printState("preset change");
  }

  void onControlChange(uint8_t channel, uint8_t controller, uint8_t value) override {
    char text[48];
    snprintf(text, sizeof(text), "CC %u = %u on ch %u", controller, value, channel);
    logLine("CC    ch=%2u  cc=%3u  value=%3u", channel, controller, value);
    gState.setLastMessage(text);
    gState.onControlChange(channel, controller, value);
    if (gLink.connected()) {
      gLink.queueControlChange(channel, controller, value);  // relay to the MG-30
    } else {
      logLine("MG-30: not connected, CC %u = %u not relayed", controller, value);
    }
    // Show the switch result at once (scene, drive or EQ). The MG-30 read
    // (poll + scene data) confirms it when the USB link is up.
    if (gPreset.onControlChange(controller, value)) {
      if (controller == HardwareConfig::kMg30SceneCc) {
        logLine("SCENE  display follows scene %d", gPreset.view().currentScene + 1);
      } else if (controller == HardwareConfig::kMg30EqCc) {
        logLine("EQ     display follows CC %u = %u", controller, value);
      }
    }
  }

  void onNoteOn(uint8_t channel, uint8_t note, uint8_t velocity) override {
    char text[48];
    snprintf(text, sizeof(text), "Note On %u vel %u on ch %u", note, velocity, channel);
    logLine("NOTE ON   ch=%2u  note=%3u  vel=%3u", channel, note, velocity);
    gState.setLastMessage(text);
  }

  void onNoteOff(uint8_t channel, uint8_t note, uint8_t velocity) override {
    char text[48];
    snprintf(text, sizeof(text), "Note Off %u vel %u on ch %u", note, velocity, channel);
    logLine("NOTE OFF  ch=%2u  note=%3u  vel=%3u", channel, note, velocity);
    gState.setLastMessage(text);
  }

  void onSysEx(const uint8_t* data, uint16_t length, bool truncated) override {
    char text[48];
    snprintf(text, sizeof(text), "SysEx %u bytes%s", length, truncated ? " (cut)" : "");
    if (truncated) {
      logLine("SYSEX %u bytes (CUT at %u bytes)", length, (unsigned)MIDIManager::kSysExMax);
    } else {
      logLine("SYSEX %u bytes", length);
    }
    // Hex dump, 24 bytes per line.
    char line[80];
    for (uint16_t offset = 0; offset < length; offset += 24) {
      int pos = 0;
      const uint16_t end = (uint16_t)min((uint16_t)(offset + 24), length);
      for (uint16_t i = offset; i < end; ++i) {
        pos += snprintf(line + pos, sizeof(line) - (size_t)pos, " %02X", data[i]);
      }
      logLine("  %s", line);
    }
    gState.setLastMessage(text);
  }

  void onOther(const MidiMessage& message) override {
    char text[48];
    snprintf(text, sizeof(text), "Status 0x%02X data 0x%02X 0x%02X", message.status,
             message.data1, message.data2);
    logLine("OTHER status=0x%02X  data=0x%02X 0x%02X", message.status, message.data1,
            message.data2);
    gState.setLastMessage(text);
  }
};

SerialMidiLogger gLogger;

void renderScreen() {
  if (!gDisplayReady) {
    return;
  }
  const ControllerState::Snapshot s = gState.snapshot();
  const BoardView view = gPreset.view();
  gUi.render(view, gBluetooth.isConnected(), gLink.connected(), s.lastMessage);
}

void printHelp() {
  Serial.println();
  Serial.println("Commands:");
  Serial.println("  p     show current bank, preset and last message");
  Serial.println("  g     read the MG-30 scenes now (USB)");
  Serial.println("  t     show the demo preset on the screen (manual sample, not MG-30 data)");
  Serial.println("  x     clear the demo / MG-30 scene data");
  Serial.println("  s     scan again and connect");
  Serial.println("  l     list devices from the last scan");
  Serial.println("  c N   connect to device N from the last scan (for example: c 2)");
  Serial.println("  d     disconnect (auto-reconnect stops)");
  Serial.println("  a     toggle auto-connect");
  Serial.println("  i     show packet and message counters");
  Serial.println("  m [S M]  drive icon for scene S=1..3, model M=1..20 (0 = clear); no args = list");
  Serial.println("  q N   show stored MG-30 preset N=0..127 (saved; loaded at boot)");
  Serial.println("  h     show this help");
  Serial.println();
}

void printCounters() {
  logLine("Packets: %lu  messages: %lu  malformed packets: %lu  stray bytes: %lu",
          (unsigned long)gMidi.packetCount(), (unsigned long)gMidi.messageCount(),
          (unsigned long)gMidi.malformedPacketCount(), (unsigned long)gMidi.strayByteCount());
}

void printDeviceList() {
  const std::vector<ScanEntry>& list = gBluetooth.scanResults();
  if (list.empty()) {
    logLine("No scan results. Use 's' to scan.");
    return;
  }
  for (size_t i = 0; i < list.size(); ++i) {
    const ScanEntry& e = list[i];
    logLine("%2u  rssi=%4d  midi=%s  name=%s  address=%s", (unsigned)i, e.rssi,
            e.midiService ? "yes" : "no ", e.name.empty() ? "(none)" : e.name.c_str(),
            e.address.c_str());
  }
}

void saveManualDrives() {
  Preferences prefs;
  if (!prefs.begin("mg30ui", false)) {
    return;
  }
  prefs.putUChar("d1", gPreset.manualDrive(0));
  prefs.putUChar("d2", gPreset.manualDrive(1));
  prefs.putUChar("d3", gPreset.manualDrive(2));
  prefs.end();
}

void loadManualDrives() {
  Preferences prefs;
  if (!prefs.begin("mg30ui", true)) {
    return;
  }
  gPreset.setManualDrive(0, prefs.getUChar("d1", 0));
  gPreset.setManualDrive(1, prefs.getUChar("d2", 0));
  gPreset.setManualDrive(2, prefs.getUChar("d3", 0));
  prefs.end();
}

void applyManualDrive(uint8_t scene, uint8_t model) {
  gPreset.setManualDrive(scene, model);
  saveManualDrives();
  if (model == 0) {
    const char* def = Mg30Protocol::efxModelName(PresetManager::kDefaultDriveModel);
    logLine("Scene %u drive icon reset to default (%s).", (unsigned)scene + 1,
            def != nullptr ? def : "?");
    return;
  }
  const char* name = Mg30Protocol::efxModelName(model);
  logLine("Scene %u drive icon set to model %u (%s).", (unsigned)scene + 1, (unsigned)model,
          name != nullptr ? name : "unknown");
}

void printManualDrives() {
  for (int s = 0; s < 3; ++s) {
    const uint8_t model = gPreset.manualDrive((uint8_t)s);
    const char* name = Mg30Protocol::efxModelName(model);
    logLine("Scene %d drive icon: %s", s + 1,
            model == 0 ? "default" : (name != nullptr ? name : "unknown"));
  }
  for (int model = 1; model <= 20; ++model) {
    const char* name = Mg30Protocol::efxModelName((uint8_t)model);
    logLine("  %2d  %s", model, name != nullptr ? name : "?");
  }
  logLine("Use: m SCENE MODEL   (for example: m 1 5 = scene 1 shows T Scream)");
}

void handleSerialCommand(char* line) {
  // Trim spaces.
  while (*line == ' ') line++;
  if (*line == '\0') return;

  const char command = (char)tolower((unsigned char)line[0]);
  switch (command) {
    case 'p':
      printState("requested");
      break;
    case 'g':
      gLink.requestScenes();
      logLine("MG-30 scene read requested (USB %s).", gLink.connected() ? "connected" : "not connected");
      break;
    case 't':
      gPreset.loadDemo();
      logLine("Demo preset loaded. These tiles are MANUAL sample data, not MG-30 data.");
      break;
    case 'x':
      gPreset.clear();
      logLine("Display data cleared.");
      break;
    case 's':
      gBluetooth.requestRescan();
      logLine("Scan requested.");
      break;
    case 'l':
      printDeviceList();
      break;
    case 'c': {
      char* rest = line + 1;
      while (*rest == ' ') rest++;
      if (*rest == '\0') {
        logLine("Give a device number: c N");
        break;
      }
      const int index = atoi(rest);
      if (index < 0) {
        logLine("Give a device number: c N");
        break;
      }
      gBluetooth.connectTo((size_t)index);
      break;
    }
    case 'd':
      gBluetooth.disconnect();
      break;
    case 'a':
      gBluetooth.setAutoConnect(!gBluetooth.autoConnect());
      logLine("Auto-connect is now %s.", gBluetooth.autoConnect() ? "ON" : "OFF");
      break;
    case 'i':
      printCounters();
      break;
    case 'h':
    case '?':
      printHelp();
      break;
    case 'q': {
      // Test command: use the stored MG-30 preset table for program N.
      char* rest = line + 1;
      while (*rest == ' ') rest++;
      const int program = (*rest != '\0') ? atoi(rest) : -1;
      if (program < 0 || program > 127) {
        logLine("Use: q PROGRAM   (program 0..127, for example q 1 = 01B)");
        break;
      }
      gPreset.onProgramChange((uint8_t)program);
      saveProgram((uint8_t)program);
      logLine("TEST show preset %02d%c from the stored MG-30 table (saved)", program / 4 + 1,
              'A' + program % 4);
      break;
    }
    case 'm': {
      char* rest = line + 1;
      while (*rest == ' ') rest++;
      if (*rest == '\0') {
        printManualDrives();
        break;
      }
      int scene = 0;
      int model = -1;
      if (sscanf(rest, "%d %d", &scene, &model) != 2 || scene < 1 || scene > 3 || model < 0 ||
          model > 20) {
        logLine("Use: m SCENE MODEL   (scene 1..3, model 0..20, 0 = clear)");
        break;
      }
      applyManualDrive((uint8_t)(scene - 1), (uint8_t)model);
      break;
    }
    default:
      logLine("Unknown command '%c'. Type h for help.", line[0]);
      break;
  }
}

void pollSerial() {
  static char line[64];
  static size_t length = 0;

  while (Serial.available() > 0) {
    const char c = (char)Serial.read();
    if (c == '\r') continue;
    if (c == '\n') {
      line[length] = '\0';
      handleSerialCommand(line);
      length = 0;
    } else if (length < sizeof(line) - 1) {
      line[length++] = c;
    }
  }
}

}  // namespace

void setup() {
  Serial.begin(115200);
  delay(300);

  Serial.println();
  Serial.println("MG-30 scene monitor with Chocolate Plus relay");
  Serial.println("Chocolate Plus --BLE--> ESP32-S3 --USB--> MG-30");
  Serial.println("The ESP32 relays switch messages and reads the MG-30 scene data.");
  Serial.println("Nothing is sent to the Chocolate Plus. 't' shows a demo preset.");
  loadManualDrives();
  loadProgram();
  printHelp();

  gMidi.setListener(&gLogger);

  // USB host first, then Bluetooth (less risk of the BLE stack disturbing USB).
  gLink.begin();

  gDisplayReady = gDisplay.begin();
  if (gDisplayReady) {
    gUi.begin();
    renderScreen();
  } else {
    logLine("TFT init failed. Serial functions still work.");
  }

  gBluetooth.begin();
}

void loop() {
  pollSerial();
  gBluetooth.loop();
  gLink.task();

  static uint32_t lastRenderMs = 0;
  const uint32_t now = millis();
  if (now - lastRenderMs >= 100) {
    lastRenderMs = now;
    renderScreen();
  }
}
