#pragma once
#include <Arduino.h>
#include <BLEClient.h>
#include <BLEDevice.h>
#include <BLEScan.h>

#include <mutex>
#include <string>
#include <vector>

#include "MIDIManager.h"

struct ScanEntry {
  std::string name;
  std::string address;
  int rssi = 0;
  bool midiService = false;  // advertises the BLE MIDI service
  bool nameMatch = false;    // name looks like a Chocolate / M-VAVE controller
};

// BLE central for the Chocolate Plus.
// It scans, connects, subscribes to the BLE MIDI characteristic, and passes
// every notification payload to MIDIManager. It never sends anything to the
// Chocolate Plus.
//
// Uses the BLE library that comes with the Arduino ESP32 core (3.x).
class BluetoothManager : private BLEAdvertisedDeviceCallbacks, private BLEClientCallbacks {
 public:
  explicit BluetoothManager(MIDIManager& midi) : midi_(midi) {}

  void begin();
  void loop();  // call from the main loop. A scan pass blocks for kScanSeconds.

  void requestRescan();      // scan again now, and keep auto-reconnect on
  bool connectTo(size_t index);  // connect to a device from the last scan list
  void disconnect();         // manual disconnect, no auto-reconnect

  bool isConnected() const { return connected_; }
  bool autoConnect() const { return autoConnect_; }
  void setAutoConnect(bool on);
  const std::vector<ScanEntry>& scanResults() const { return results_; }

 private:
  enum class State : uint8_t { Idle, ScanPending };

  struct FoundAddress {
    BLEAddress address;
    uint8_t type = 0;
  };

  // BLE callbacks
  void onResult(BLEAdvertisedDevice device) override;
  void onConnect(BLEClient* client) override;
  void onDisconnect(BLEClient* client) override;

  void onMidiNotify(uint8_t* data, size_t length);
  void startScan();
  void printScanResults() const;
  int bestCandidate() const;

  MIDIManager& midi_;

  State state_ = State::Idle;
  bool autoConnect_ = true;
  bool autoRetry_ = true;    // false after a manual disconnect
  bool connected_ = false;
  volatile bool linkLost_ = false;
  uint32_t nextRetryMs_ = 0;

  std::vector<ScanEntry> results_;
  std::vector<FoundAddress> addresses_;  // same index as results_
  std::mutex resultsMutex_;

  BLEScan* scan_ = nullptr;
  BLEClient* client_ = nullptr;
  BLERemoteCharacteristic* midiChar_ = nullptr;
};
