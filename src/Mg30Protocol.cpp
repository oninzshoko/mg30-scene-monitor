#include "Mg30Protocol.h"

#include <string.h>

namespace Mg30Protocol {

namespace {

const char* const kEfxNames[] = {
    nullptr,          // 0 = none
    "Distortion+",    // 1
    "RC Boost",       // 2
    "AC Boost",       // 3
    "Dist One",       // 4
    "T Scream",       // 5
    "Blues Drv",      // 6
    "Morning Drv",    // 7
    "Eat Dist",       // 8
    "Red Dirt",       // 9
    "Crunch",         // 10
    "Muff Fuzz",      // 11
    "Katana",         // 12
    "ST Singer",      // 13
    "Red Fuzz",       // 14
    "Touch Wah",      // 15
    "FULL-OD HP",     // 16 (GEN2)
    "HORSEMAN",       // 17 (GEN2)
    "NOB ODR",        // 18 (GEN2)
    "RIV BLUEFLOG COMBO",  // 19 (GEN2)
    "TURBO OD",       // 20 (GEN2)
};
const uint8_t kEfxModelCount = (uint8_t)(sizeof(kEfxNames) / sizeof(kEfxNames[0]) - 1);

const char* const kEqNames[] = {
    nullptr,     // 0 = none
    "6-Band",    // 1
    "Align",     // 2
    "10-Band",   // 3
    "Para",      // 4
};
const uint8_t kEqModelCount = (uint8_t)(sizeof(kEqNames) / sizeof(kEqNames[0]) - 1);

// Read one 7-bit slot from the 213-byte payload. The payload is a stream of
// 7-bit groups, MSB first: stream bit b is byte b / 7, bit 6 - (b % 7).
uint8_t readSlot(const uint8_t* payload, size_t payloadLength, uint16_t slot) {
  const uint32_t startBit = 6u + 21u * (slot / 2u) + 8u * (slot % 2u);
  uint8_t value = 0;
  for (uint32_t i = 0; i < 7u; ++i) {
    const uint32_t bit = startBit + i;
    const uint32_t byteIndex = bit / 7u;
    if (byteIndex >= payloadLength) {
      return 0;
    }
    const uint8_t bitIndex = (uint8_t)(6u - (bit % 7u));
    value = (uint8_t)((value << 1) | ((payload[byteIndex] >> bitIndex) & 1u));
  }
  return value;
}

}  // namespace

size_t buildReadRequest(uint8_t command, uint8_t program, uint8_t part, uint8_t* out,
                        size_t outCapacity) {
  if (out == nullptr || outCapacity < kRequestBytes) {
    return 0;
  }
  out[0] = 0xF0;
  out[1] = 0x43;  // 'C'
  out[2] = 0x58;  // 'X' (Cherub / NUX)
  out[3] = 0x70;
  out[4] = command;
  out[5] = kOpRead;
  out[6] = (uint8_t)(program & 0x7F);
  out[7] = (uint8_t)(part & 0x7F);
  for (size_t i = 8; i < 14; ++i) {
    out[i] = 0x00;
  }
  out[14] = 0xF7;
  return kRequestBytes;
}

size_t buildCurrentRequest(uint8_t* out, size_t outCapacity) {
  if (out == nullptr || outCapacity < kCurrentRequestBytes) {
    return 0;
  }
  out[0] = 0xF0;
  out[1] = 0x43;
  out[2] = 0x58;
  out[3] = 0x70;
  out[4] = kCommandCurrentState;
  out[5] = kOpRead;
  out[6] = 0xF7;
  return kCurrentRequestBytes;
}

bool decodeCurrentReply(const uint8_t* sysex, size_t length, uint8_t& program, uint8_t& scene) {
  if (sysex == nullptr) {
    return false;
  }
  const uint8_t* data = sysex;
  size_t dataLength = length;
  if (sysex[0] == 0xF0) {
    if (length != 15u || sysex[length - 1] != 0xF7) {
      return false;
    }
    data = sysex + 1;
    dataLength = 13u;
  }
  if (dataLength != 13u) {
    return false;
  }
  if (data[0] != 0x43 || data[1] != 0x58 || data[2] != 0x70) {
    return false;
  }
  if (data[3] != kCommandCurrentState || data[4] != kOpData) {
    return false;
  }
  const uint8_t p = data[5] & 0x7F;
  const uint8_t s = data[8] & 0x7F;
  if (s >= kSceneCount) {
    return false;
  }
  program = p;
  scene = s;
  return true;
}

bool decodeReply(const uint8_t* sysex, size_t length, Preset& out) {
  out = Preset();

  const uint8_t* data = sysex;
  size_t dataLength = length;

  if (sysex == nullptr) {
    return false;
  }
  if (sysex[0] == 0xF0) {
    if (length != (size_t)kPresetDataBytes + 2 || sysex[length - 1] != 0xF7) {
      return false;
    }
    data = sysex + 1;
    dataLength = kPresetDataBytes;
  }
  if (dataLength != kPresetDataBytes) {
    return false;
  }

  if (data[0] != 0x43 || data[1] != 0x58 || data[2] != 0x70) {
    return false;
  }
  const uint8_t command = data[3];
  if (command != kCommandStoredPreset && command != kCommandEditBuffer) {
    return false;
  }
  if (data[4] != kOpData) {
    return false;
  }
  const uint8_t part = data[6] & 0x7F;
  if (part >= kSceneCount) {
    return false;
  }

  const uint8_t* payload = data + 7;
  const size_t payloadLength = kPresetDataBytes - 7;  // 213 bytes

  out.valid = true;
  out.command = command;
  out.program = data[5] & 0x7F;
  out.part = part;

  // Block switches: slots 0..10.
  for (uint8_t block = 0; block < kBlockCount; ++block) {
    const uint8_t raw = readSlot(payload, payloadLength, block);
    out.blocks[block].model = raw & kModelMask;
    out.blocks[block].on = (out.blocks[block].model != 0) && ((raw & kOffFlag) == 0);
  }

  // Signal chain order: slots 94..105.
  for (uint8_t i = 0; i < kBlockCount + 1; ++i) {
    out.chain[i] = readSlot(payload, payloadLength, (uint16_t)(94 + i)) & 0x0F;
  }

  // Preset name: slots 106..121, ASCII.
  for (uint8_t i = 0; i < 16; ++i) {
    const uint8_t c = readSlot(payload, payloadLength, (uint16_t)(106 + i));
    if (c < 0x20 || c > 0x7E) {
      out.name[i] = '\0';
      break;
    }
    out.name[i] = (char)c;
  }
  out.name[16] = '\0';

  return true;
}

const char* efxModelName(uint8_t model) {
  return (model >= 1 && model <= kEfxModelCount) ? kEfxNames[model] : nullptr;
}

const char* eqModelName(uint8_t model) {
  return (model >= 1 && model <= kEqModelCount) ? kEqNames[model] : nullptr;
}

}  // namespace Mg30Protocol
