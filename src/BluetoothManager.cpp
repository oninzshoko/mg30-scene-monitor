#include "BluetoothManager.h"

#include <algorithm>
#include <cctype>

#include "HardwareConfig.h"
#include "Logger.h"

namespace {

std::string toLower(const std::string& text) {
  std::string out = text;
  std::transform(out.begin(), out.end(), out.begin(),
                 [](unsigned char c) { return (char)std::tolower(c); });
  return out;
}

bool matchesKnownControllerName(const std::string& name) {
  const std::string lower = toLower(name);
  if (lower.empty()) {
    return false;
  }
  for (size_t i = 0; i < HardwareConfig::kNameFilterCount; ++i) {
    if (lower.find(HardwareConfig::kNameFilters[i]) != std::string::npos) {
      return true;
    }
  }
  return false;
}

}  // namespace

// ------------------------------------------------------------------ begin ----

void BluetoothManager::begin() {
  BLEDevice::init(HardwareConfig::kDeviceName);
  BLEDevice::setMTU(HardwareConfig::kPreferredMtu);

  scan_ = BLEDevice::getScan();
  scan_->setAdvertisedDeviceCallbacks(this, false, true);  // one result per device, parse names
  scan_->setActiveScan(true);                              // asks for names
  scan_->setInterval(100);
  scan_->setWindow(80);

  state_ = State::ScanPending;
  autoRetry_ = true;
}

// ------------------------------------------------------------------ flags ----

void BluetoothManager::requestRescan() {
  autoRetry_ = true;
  state_ = State::ScanPending;
}

void BluetoothManager::setAutoConnect(bool on) {
  autoConnect_ = on;
  autoRetry_ = on;
  if (on && !connected_) {
    state_ = State::ScanPending;
  }
}

void BluetoothManager::disconnect() {
  autoRetry_ = false;
  state_ = State::Idle;
  if (client_ != nullptr && connected_) {
    logLine("Disconnect requested by user");
    client_->disconnect();  // onDisconnect() clears the link
  }
}

// ------------------------------------------------------------- BLE callbacks ----

void BluetoothManager::onResult(BLEAdvertisedDevice device) {
  ScanEntry entry;
  entry.name = std::string(device.getName().c_str());
  entry.address = std::string(device.getAddress().toString().c_str());
  entry.rssi = device.getRSSI();
  entry.midiService = device.isAdvertisingService(BLEUUID(HardwareConfig::kMidiServiceUuid));
  entry.nameMatch = matchesKnownControllerName(entry.name);

  FoundAddress found;
  found.address = device.getAddress();
  found.type = device.getAddressType();

  std::lock_guard<std::mutex> lock(resultsMutex_);
  addresses_.push_back(found);
  results_.push_back(entry);
}

void BluetoothManager::onConnect(BLEClient* client) {
  (void)client;
}

void BluetoothManager::onDisconnect(BLEClient* client) {
  (void)client;
  if (connected_) {
    linkLost_ = true;
    logLine("BLE link lost");
  }
}

void BluetoothManager::onMidiNotify(uint8_t* data, size_t length) {
  midi_.feedBlePacket(data, length);
}

// ------------------------------------------------------------------ scan ----

void BluetoothManager::printScanResults() const {
  if (results_.empty()) {
    logLine("Scan finished. No BLE devices found.");
    return;
  }
  logLine("Scan finished. %u device(s):", (unsigned)results_.size());
  logLine("  #  RSSI  MIDI  NAME  ADDRESS");
  for (size_t i = 0; i < results_.size(); ++i) {
    const ScanEntry& e = results_[i];
    logLine("  %2u %4d  %s   %-20s  %s  %s", (unsigned)i, e.rssi,
            e.midiService ? "yes " : "no  ", e.name.empty() ? "(no name)" : e.name.c_str(),
            e.address.c_str(), e.nameMatch ? "<- controller name" : "");
  }
}

int BluetoothManager::bestCandidate() const {
  // Prefer: name match + MIDI service, then name match, then MIDI service.
  int best = -1;
  int bestScore = 0;
  for (size_t i = 0; i < results_.size(); ++i) {
    const ScanEntry& e = results_[i];
    const int score = (e.nameMatch ? 2 : 0) + (e.midiService ? 1 : 0);
    if (score > bestScore) {
      bestScore = score;
      best = (int)i;
    }
  }
  return best;
}

void BluetoothManager::startScan() {
  {
    std::lock_guard<std::mutex> lock(resultsMutex_);
    results_.clear();
    addresses_.clear();
  }

  logLine("Scanning for BLE controllers (%lu s)...", (unsigned long)HardwareConfig::kScanSeconds);
  // This blocks for the scan time. Callbacks fill results_ during the scan.
  scan_->start(HardwareConfig::kScanSeconds, false);
  scan_->clearResults();
  printScanResults();
}

// --------------------------------------------------------------- connect ----

bool BluetoothManager::connectTo(size_t index) {
  FoundAddress found;
  std::string name;
  std::string addressText;

  {
    std::lock_guard<std::mutex> lock(resultsMutex_);
    if (index >= addresses_.size()) {
      logLine("No device with index %u. Use 'l' to list devices.", (unsigned)index);
      return false;
    }
    found = addresses_[index];
    name = results_[index].name;
    addressText = results_[index].address;
  }

  if (client_ == nullptr) {
    client_ = BLEDevice::createClient();
    client_->setClientCallbacks(this);
  }
  if (client_->isConnected()) {
    client_->disconnect();
    delay(150);
  }

  linkLost_ = false;
  connected_ = false;

  logLine("Connecting to #%u %s (%s)...", (unsigned)index,
          name.empty() ? "(no name)" : name.c_str(), addressText.c_str());
  if (!client_->connect(found.address, found.type, 5000)) {
    logLine("Connect failed.");
    state_ = State::Idle;
    nextRetryMs_ = millis() + HardwareConfig::kReconnectDelayMs;
    return false;
  }
  logLine("Connected. Link MTU = %u", (unsigned)client_->getMTU());

  BLERemoteService* service = client_->getService(BLEUUID(HardwareConfig::kMidiServiceUuid));
  if (service == nullptr) {
    logLine("BLE MIDI service not found on this device. Disconnecting.");
    client_->disconnect();
    state_ = State::Idle;
    return false;
  }

  BLERemoteCharacteristic* characteristic =
      service->getCharacteristic(BLEUUID(HardwareConfig::kMidiCharacteristicUuid));
  if (characteristic == nullptr) {
    logLine("BLE MIDI I/O characteristic not found. Disconnecting.");
    client_->disconnect();
    state_ = State::Idle;
    return false;
  }
  if (!characteristic->canNotify() && !characteristic->canIndicate()) {
    logLine("BLE MIDI characteristic cannot notify. Disconnecting.");
    client_->disconnect();
    state_ = State::Idle;
    return false;
  }

  midi_.reset();
  if (!characteristic->subscribe(
          true,
          [this](BLERemoteCharacteristic* c, uint8_t* data, size_t length, bool isNotify) {
            (void)c;
            (void)isNotify;
            this->onMidiNotify(data, length);
          })) {
    logLine("Subscribe to BLE MIDI notifications failed. Disconnecting.");
    client_->disconnect();
    state_ = State::Idle;
    return false;
  }

  midiChar_ = characteristic;
  connected_ = true;
  state_ = State::Idle;

  logLine("Listening for MIDI on BLE notifications. Nothing is sent to the controller.");
  logLine("Press a footswitch, or change a bank with E/F, to see messages.");
  return true;
}

// ------------------------------------------------------------------ loop ----

void BluetoothManager::loop() {
  // Link lost after a good connection.
  if (connected_ && (linkLost_ || !client_->isConnected())) {
    logLine("Disconnected from BLE device.");
    connected_ = false;
    linkLost_ = false;
    midiChar_ = nullptr;
    midi_.reset();
    nextRetryMs_ = millis() + HardwareConfig::kReconnectDelayMs;
    if (autoConnect_ && autoRetry_) {
      state_ = State::ScanPending;
    }
  }

  if (state_ == State::ScanPending) {
    startScan();
    if (autoConnect_ && autoRetry_) {
      const int index = bestCandidate();
      if (index >= 0) {
        connectTo((size_t)index);
      } else {
        logLine("No controller found. Retrying after a short wait.");
        nextRetryMs_ = millis() + HardwareConfig::kReconnectDelayMs;
      }
    }
    state_ = State::Idle;
    return;
  }

  // Auto-reconnect retry timer.
  if (!connected_ && autoConnect_ && autoRetry_ && (int32_t)(millis() - nextRetryMs_) >= 0) {
    state_ = State::ScanPending;
  }
}
