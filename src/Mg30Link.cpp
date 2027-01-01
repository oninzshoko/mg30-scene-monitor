#include "Mg30Link.h"

#include "HardwareConfig.h"
#include "Logger.h"

namespace {
const uint32_t kMessageGapMs = 45;       // MG-30 drops messages faster than ~40 ms
const uint32_t kPollIntervalMs = 400;    // current preset/scene poll period
const uint32_t kCurrentTimeoutMs = 300;  // wait for one 0x15 reply
const uint8_t kMaxCurrentTries = 3;
const uint32_t kPartGapMs = 80;          // gap between the three scene read requests
const uint32_t kReplyTimeoutMs = 500;    // wait for one scene reply
const uint8_t kMaxReadTries = 3;
}  // namespace

void Mg30Link::begin() {
  logLine("MG-30: starting USB host on the native USB port...");
  if (!usb_.begin()) {
    logLine("MG-30: USB host start failed: %s", usb_.getLastError().c_str());
    return;
  }
  midiHandler.addTransport(&usb_);
  MIDIHandlerConfig cfg;
  cfg.maxEvents = 30;
  cfg.maxSysExSize = 512;  // scene reply is 222 bytes
  cfg.maxSysExEvents = 8;
  midiHandler.begin(cfg);
  begun_ = true;
  logLine("MG-30: USB host ready. Plug the MG-30 into the ESP32-S3 USB (OTG) port.");
}

void Mg30Link::queueProgramChange(uint8_t channel, uint8_t program) {
  std::lock_guard<std::mutex> lock(queueMutex_);
  const uint8_t next = (uint8_t)((queueHead_ + 1) % 16);
  if (next == queueTail_) {
    return;  // queue full
  }
  OutMessage& m = queue_[queueHead_];
  m.data[0] = (uint8_t)(0xC0 | ((channel - 1) & 0x0F));
  m.data[1] = (uint8_t)(program & 0x7F);
  m.data[2] = 0;
  m.length = 2;
  queueHead_ = next;
}

void Mg30Link::queueControlChange(uint8_t channel, uint8_t controller, uint8_t value) {
  std::lock_guard<std::mutex> lock(queueMutex_);
  const uint8_t next = (uint8_t)((queueHead_ + 1) % 16);
  if (next == queueTail_) {
    return;  // queue full
  }
  OutMessage& m = queue_[queueHead_];
  m.data[0] = (uint8_t)(0xB0 | ((channel - 1) & 0x0F));
  m.data[1] = (uint8_t)(controller & 0x7F);
  m.data[2] = (uint8_t)(value & 0x7F);
  m.length = 3;
  queueHead_ = next;
}

void Mg30Link::sendQueued() {
  for (;;) {
    OutMessage message;
    {
      std::lock_guard<std::mutex> lock(queueMutex_);
      if (queueTail_ == queueHead_) {
        return;
      }
      message = queue_[queueTail_];
      queueTail_ = (uint8_t)((queueTail_ + 1) % 16);
    }
    if (!sendRaw(message.data, message.length)) {
      // Not sent (throttle or USB not ready): put it back at the front.
      std::lock_guard<std::mutex> lock(queueMutex_);
      queueTail_ = (uint8_t)((queueTail_ + 15) % 16);
      queue_[queueTail_] = message;
      return;
    }
  }
}

void Mg30Link::requestScenes() {
  if (!usbConnected_) {
    return;
  }
  if (knownProgram_ < 0) {
    nextPollMs_ = millis();  // learn the current preset first
    return;
  }
  startSceneRead((uint8_t)knownProgram_);
}

void Mg30Link::startSceneRead(uint8_t program) {
  readProgram_ = (uint8_t)(program & 0x7F);
  loadedProgram_ = readProgram_;
  readPart_ = 0;
  readTries_ = 0;
  readState_ = ReadState::SendRequest;
  readStartMs_ = millis();
  scenesOk_ = 0;
  scenesFailed_ = 0;
}

bool Mg30Link::sendRaw(const uint8_t* data, size_t length) {
  if (!usbConnected_ || !usb_.isConnected()) {
    return false;
  }
  const uint32_t now = millis();
  if ((int32_t)(now - nextSendMs_) < 0) {
    return false;  // too soon after the previous message
  }
  if (!usb_.sendMidiMessage(data, length)) {
    return false;
  }
  nextSendMs_ = now + kMessageGapMs;
  return true;
}

void Mg30Link::finishPart(bool ok) {
  if (ok) {
    ++scenesOk_;
  } else {
    ++scenesFailed_;
  }
  ++readPart_;
  readTries_ = 0;
  if (readPart_ >= Mg30Protocol::kSceneCount) {
    readState_ = ReadState::Idle;
    nextPollMs_ = millis() + kPollIntervalMs;
    logLine("MG-30: scene read done (%lu ok, %lu failed)", (unsigned long)scenesOk_,
            (unsigned long)scenesFailed_);
  } else {
    readState_ = ReadState::SendRequest;
    readStartMs_ = millis() + kPartGapMs;
  }
}

void Mg30Link::processSceneRead() {
  if (readState_ == ReadState::Idle) {
    return;
  }
  const uint32_t now = millis();
  if ((int32_t)(now - readStartMs_) < 0) {
    return;
  }

  if (readState_ == ReadState::SendRequest) {
    uint8_t frame[Mg30Protocol::kRequestBytes];
    const size_t n = Mg30Protocol::buildReadRequest(Mg30Protocol::kCommandEditBuffer, readProgram_,
                                                    readPart_, frame, sizeof(frame));
    if (n > 0 && sendRaw(frame, n)) {
      readState_ = ReadState::WaitReply;
      replyDeadlineMs_ = millis() + kReplyTimeoutMs;
    }
    return;
  }

  if ((int32_t)(now - replyDeadlineMs_) >= 0) {
    if (++readTries_ < kMaxReadTries) {
      readState_ = ReadState::SendRequest;
    } else {
      logLine("MG-30: no reply for scene S%d (check USB link and MG-30 MIDI channel)",
              readPart_ + 1);
      finishPart(false);
    }
  }
}

void Mg30Link::handleCurrentState(uint8_t program, uint8_t scene) {
  const uint32_t now = millis();
  nextPollMs_ = now + kPollIntervalMs;

  if (program != knownProgram_ || loadedProgram_ != (int)program) {
    knownProgram_ = program;
    knownScene_ = scene;
    preset_.onProgramChange(program);  // drop the old preset data
    preset_.setCurrentScene(scene);
    logLine("MG-30: preset %02d%c scene %u", program / 4 + 1, 'A' + program % 4, scene + 1);
    startSceneRead(program);
  } else if ((int)scene != knownScene_) {
    knownScene_ = scene;
    preset_.setCurrentScene(scene);
    logLine("MG-30: scene %u selected", scene + 1);
  }
}

void Mg30Link::processMonitor() {
  if (!usbConnected_) {
    return;
  }
  const uint32_t now = millis();

  if (readState_ != ReadState::Idle) {
    processSceneRead();
    return;
  }

  if (!currentPending_) {
    if ((int32_t)(now - nextPollMs_) >= 0) {
      uint8_t frame[Mg30Protocol::kCurrentRequestBytes];
      const size_t n = Mg30Protocol::buildCurrentRequest(frame, sizeof(frame));
      if (n > 0 && sendRaw(frame, n)) {
        currentPending_ = true;
        currentTries_ = 1;
        currentDeadlineMs_ = now + kCurrentTimeoutMs;
      }
    }
    return;
  }

  if ((int32_t)(now - currentDeadlineMs_) >= 0) {
    if (currentTries_ < kMaxCurrentTries) {
      uint8_t frame[Mg30Protocol::kCurrentRequestBytes];
      const size_t n = Mg30Protocol::buildCurrentRequest(frame, sizeof(frame));
      if (n > 0 && sendRaw(frame, n)) {
        ++currentTries_;
        currentDeadlineMs_ = now + kCurrentTimeoutMs;
      }
    } else {
      currentPending_ = false;
      nextPollMs_ = now + kPollIntervalMs;
    }
  }
}

void Mg30Link::processIncoming() {
  // SysEx replies from the MG-30.
  const std::deque<MIDISysExEvent>& sysex = midiHandler.getSysExQueue();
  for (const MIDISysExEvent& event : sysex) {
    if (event.index <= lastSysExIndex_) {
      continue;
    }
    lastSysExIndex_ = event.index;
    if (event.source != &usb_ || event.data.empty()) {
      continue;
    }

    // Reply to the current preset/scene poll (0x15).
    uint8_t currentProgram = 0;
    uint8_t currentScene = 0;
    if (Mg30Protocol::decodeCurrentReply(event.data.data(), event.data.size(), currentProgram,
                                         currentScene)) {
      currentPending_ = false;
      handleCurrentState(currentProgram, currentScene);
      continue;
    }

    // Reply to a scene read (0x0C / 0x0B).
    Mg30Protocol::Preset preset;
    if (!Mg30Protocol::decodeReply(event.data.data(), event.data.size(), preset)) {
      continue;
    }

    const Mg30Protocol::Block& efx = preset.blocks[Mg30Protocol::kBlockEfx];
    const Mg30Protocol::Block& eq = preset.blocks[Mg30Protocol::kBlockEq];
    const char* driveName = Mg30Protocol::efxModelName(efx.model);
    const char* eqName = Mg30Protocol::eqModelName(eq.model);
    logLine("MG-30: S%d drive=%s (model %u, %s)  EQ=%s (model %u, %s)", preset.part + 1,
            driveName != nullptr ? driveName : "none", efx.model, efx.on ? "ON" : "off",
            eqName != nullptr ? eqName : "none", eq.model, eq.on ? "ON" : "off");

    preset_.onMg30Preset(preset);

    if (readState_ == ReadState::WaitReply && preset.part == readPart_) {
      finishPart(true);
    }
  }

  // Program Change and Control Change sent by the MG-30 itself
  // (for example when a preset, a scene or a block is changed on the pedal).
  const std::deque<MIDIEventData>& queue = midiHandler.getQueue();
  for (const MIDIEventData& event : queue) {
    if (event.index <= lastEventIndex_) {
      continue;
    }
    lastEventIndex_ = event.index;
    if (event.source != &usb_) {
      continue;
    }

    if (event.statusCode == MIDI_PROGRAM_CHANGE) {
      const uint8_t program = event.noteNumber & 0x7F;
      logLine("MG-30: preset changed on the pedal (PC %u)", program);
      nextPollMs_ = millis();  // read the new preset and scene now
    } else if (event.statusCode == MIDI_CONTROL_CHANGE) {
      const uint8_t controller = event.noteNumber & 0x7F;
      const uint8_t value = event.velocity7 & 0x7F;
      logLine("MG-30: CC %u = %u", controller, value);
      nextPollMs_ = millis();  // refresh the current preset and scene
      if (controller == HardwareConfig::kMg30SceneCc ||
          controller == HardwareConfig::kMg30EfxCc ||
          controller == HardwareConfig::kMg30EqCc) {
        preset_.onControlChange(controller, value);
      }
    }
  }
}

void Mg30Link::task() {
  if (!begun_) {
    return;
  }
  midiHandler.task();  // USB transport: drain packets, rebuild SysEx

  const bool nowConnected = usb_.isConnected();
  if (nowConnected != usbConnected_) {
    usbConnected_ = nowConnected;
    if (usbConnected_) {
      logLine("MG-30: USB connected.");
      knownProgram_ = -1;
      knownScene_ = -1;
      loadedProgram_ = -1;
      currentPending_ = false;
      readState_ = ReadState::Idle;
      nextPollMs_ = millis() + 200;
    } else {
      logLine("MG-30: USB disconnected.");
      readState_ = ReadState::Idle;
      currentPending_ = false;
    }
  }

  // Show USB host errors (open / descriptor / claim failures) on serial.
  static String lastUsbError;
  const String& usbError = usb_.getLastError();
  if (usbError != lastUsbError) {
    lastUsbError = usbError;
    if (usbError.length() > 0) {
      logLine("MG-30: USB error: %s", usbError.c_str());
    }
  }

  processIncoming();
  sendQueued();
  processMonitor();
}
