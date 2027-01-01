#include "MIDIManager.h"

namespace {

// Number of data bytes that follow a status byte.
uint8_t dataLengthForStatus(uint8_t status) {
  if (status < 0xF0) {
    switch (status & 0xF0) {
      case 0xC0:  // Program Change
      case 0xD0:  // Channel Pressure
        return 1;
      default:
        return 2;
    }
  }
  switch (status) {
    case 0xF1:  // MIDI Time Code Quarter Frame
    case 0xF3:  // Song Select
      return 1;
    case 0xF2:  // Song Position Pointer
      return 2;
    default:
      return 0;
  }
}

}  // namespace

void MIDIManager::abortStream() {
  runningStatus_ = 0;
  activeStatus_ = 0;
  dataNeeded_ = 0;
  dataCount_ = 0;
  inSysEx_ = false;
  sysexTruncated_ = false;
  sysexLength_ = 0;
}

void MIDIManager::reset() { abortStream(); }

void MIDIManager::appendSysexByte(uint8_t value) {
  if (sysexLength_ < kSysExMax) {
    sysex_[sysexLength_++] = value;
  } else {
    sysexTruncated_ = true;
  }
}

void MIDIManager::feedBlePacket(const uint8_t* packet, size_t length) {
  ++packetCount_;
  // A packet starts with a header byte 10xxxxxx. A timestamp must follow it.
  if (packet == nullptr || length < 2 || (packet[0] & 0xC0) != 0x80) {
    ++malformedPacketCount_;
    return;
  }

  size_t i = 1;
  bool needTimestamp = true;     // first byte after the header must be a timestamp
  bool timestampAllowed = true;  // after a complete message, a high-bit byte is a timestamp

  while (i < length) {
    const uint8_t b = packet[i];

    if (needTimestamp) {
      if ((b & 0x80) == 0) {
        ++malformedPacketCount_;
        abortStream();
        return;
      }
      i++;
      needTimestamp = false;
      timestampAllowed = false;
      continue;
    }

    // Timestamps only come between messages. After a complete message, any
    // high-bit byte is a timestamp (0x80..0xFF). Running-status data bytes are
    // below 0x80 and fall through to the data path.
    if (timestampAllowed && (b & 0x80) != 0) {
      i++;
      timestampAllowed = false;
      continue;
    }

    if (inSysEx_) {
      i++;
      if (b == 0xF7) {
        appendSysexByte(b);
        inSysEx_ = false;
        emitSysEx();
        timestampAllowed = true;
      } else if ((b & 0x80) == 0) {
        appendSysexByte(b);
      }
      // A high-bit byte inside SysEx is a timestamp. Skip it.
      continue;
    }

    // A status byte is set and more data bytes are needed.
    if (activeStatus_ != 0 && dataCount_ < dataNeeded_) {
      if ((b & 0x80) == 0) {
        data_[dataCount_++] = b;
        i++;
        if (dataCount_ == dataNeeded_) {
          emitActive();
          timestampAllowed = true;
        }
        continue;
      }
      if (b >= 0xF8) {  // System Real-Time can come between data bytes
        i++;
        emitRealtime(b);
        continue;
      }
      // A new status byte came before the data bytes were complete.
      // Drop the partial message and handle this byte again below.
      activeStatus_ = 0;
      dataNeeded_ = 0;
      dataCount_ = 0;
    }

    // No message in progress.
    if ((b & 0x80) != 0) {
      i++;
      if (b >= 0xF8) {  // System Real-Time
        emitRealtime(b);
        continue;
      }
      startStatus(b);
      if (activeStatus_ == 0 && !inSysEx_) {
        timestampAllowed = true;  // one-byte system message, for example F6
      }
      continue;
    }

    // Data byte without a status byte: use the running status.
    if (runningStatus_ != 0) {
      activeStatus_ = runningStatus_;
      dataNeeded_ = dataLengthForStatus(activeStatus_);
      dataCount_ = 0;
      data_[dataCount_++] = b;
      i++;
      if (dataCount_ == dataNeeded_) {
        emitActive();
        timestampAllowed = true;
      }
      continue;
    }

    // Data byte with no status at all. Ignore it.
    ++strayByteCount_;
    i++;
  }
}

void MIDIManager::startStatus(uint8_t status) {
  dataNeeded_ = 0;
  dataCount_ = 0;
  data_[0] = 0;
  data_[1] = 0;

  if (status < 0xF0) {
    // Channel voice message. Running status stays valid.
    runningStatus_ = status;
    activeStatus_ = status;
    dataNeeded_ = dataLengthForStatus(status);
    return;
  }

  // System messages cancel the running status.
  runningStatus_ = 0;

  if (status == 0xF0) {
    activeStatus_ = 0;
    inSysEx_ = true;
    sysexTruncated_ = false;
    sysexLength_ = 0;
    appendSysexByte(0xF0);
    return;
  }

  if (status < 0xF8) {
    // System common message.
    activeStatus_ = status;
    dataNeeded_ = dataLengthForStatus(status);
    if (dataNeeded_ == 0) {
      emitActive();  // Tune Request, EOX without start
    }
    return;
  }

  emitRealtime(status);
}

void MIDIManager::emitActive() {
  const uint8_t status = activeStatus_;
  const uint8_t channel = (status & 0x0F) + 1;
  activeStatus_ = 0;
  dataNeeded_ = 0;
  dataCount_ = 0;
  ++messageCount_;

  if (listener_ == nullptr) {
    return;
  }

  if (status < 0xF0) {
    switch (status & 0xF0) {
      case 0x80:
        listener_->onNoteOff(channel, data_[0], data_[1]);
        return;
      case 0x90:
        if (data_[1] == 0) {
          listener_->onNoteOff(channel, data_[0], 0);  // Note On with velocity 0 = Note Off
        } else {
          listener_->onNoteOn(channel, data_[0], data_[1]);
        }
        return;
      case 0xB0:
        listener_->onControlChange(channel, data_[0], data_[1]);
        return;
      case 0xC0:
        listener_->onProgramChange(channel, data_[0]);
        return;
      default:
        break;
    }
  }

  MidiMessage message;
  message.kind = MidiKind::Other;
  message.status = status;
  message.channel = (status < 0xF0) ? channel : 0;
  message.data1 = data_[0];
  message.data2 = data_[1];
  listener_->onOther(message);
}

void MIDIManager::emitRealtime(uint8_t status) {
  ++messageCount_;
  if (listener_ == nullptr) {
    return;
  }
  MidiMessage message;
  message.kind = MidiKind::Other;
  message.status = status;
  listener_->onOther(message);
}

void MIDIManager::emitSysEx() {
  ++messageCount_;
  if (listener_ != nullptr) {
    listener_->onSysEx(sysex_, sysexLength_, sysexTruncated_);
  }
  sysexLength_ = 0;
  sysexTruncated_ = false;
}
