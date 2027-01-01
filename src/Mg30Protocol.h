#pragma once
#include <stddef.h>
#include <stdint.h>

// NUX MG-30 preset protocol. This protocol is not official. It was
// reverse-engineered on firmware 5.0.2 and documented by the projects
// bprofitt/nux_gen2_mcp and naikel/NUXFootSwitch. GEN2 firmware adds models
// with numbers this table does not know.
//
// Message header: 43 58 70 <cmd> <op> <program> <part> ...
//   op  0x00 = read request, 0x02 = data reply, 0x03 = acknowledge
//   cmd 0x0B = stored preset, 0x0C = edit buffer (current state, with unsaved edits)
//   program 0..127 = 32 banks x 4 slots: program = (bank - 1) * 4 + slot
//   part 0..2 = scene S1..S3
//
// Read request: F0 43 58 70 <cmd> 00 <program> <part> 00*6 F7          (15 bytes)
// Reply:        F0 43 58 70 <cmd> 02 <program> <part> <220 data bytes> F7  (222 bytes)
//
// The 220 data bytes start with the 7 header bytes above, without F0/F7.
// The next 213 bytes are a stream of 7-bit groups (MSB first) with 7-bit slots:
//   slots 0..10   block switches in this order:
//                 WAH, CMP, EFX (drive), AMP, EQ, GATE, MOD, DLY, RVB, IR, S/R
//                 value = model number, plus 0x40 when the block is off
//   slots 94..105 signal chain order (block index, 11 = volume block)
//   slots 106..121 preset name, ASCII, up to 16 characters
//   slot k starts at bit 6 + 21 * (k / 2) + 8 * (k % 2) of the 7-bit stream
namespace Mg30Protocol {

enum BlockIndex : uint8_t {
  kBlockWah = 0,
  kBlockComp = 1,
  kBlockEfx = 2,  // drive block
  kBlockAmp = 3,
  kBlockEq = 4,
  kBlockGate = 5,
  kBlockMod = 6,
  kBlockDly = 7,
  kBlockRvb = 8,
  kBlockIr = 9,
  kBlockSendReturn = 10,
  kBlockCount = 11,
};

static constexpr uint8_t kCommandStoredPreset = 0x0B;
static constexpr uint8_t kCommandEditBuffer = 0x0C;
static constexpr uint8_t kCommandCurrentState = 0x15;  // current preset and scene numbers
static constexpr uint8_t kOpRead = 0x00;
static constexpr uint8_t kOpData = 0x02;
static constexpr uint8_t kOpAcknowledge = 0x03;
static constexpr uint8_t kPresetDataBytes = 220;  // without F0 / F7
static constexpr size_t kRequestBytes = 15;       // with F0 / F7
static constexpr size_t kCurrentRequestBytes = 7;  // with F0 / F7
static constexpr uint8_t kSceneCount = 3;
static constexpr uint8_t kOffFlag = 0x40;
static constexpr uint8_t kModelMask = 0x3F;

struct Block {
  uint8_t model = 0;  // MG-30 model number, 0 = none
  bool on = false;
};

struct Preset {
  bool valid = false;
  uint8_t command = 0;  // kCommandStoredPreset or kCommandEditBuffer
  uint8_t program = 0;  // 0..127
  uint8_t part = 0;     // scene 0..2
  char name[17] = {0};
  Block blocks[kBlockCount];
  uint8_t chain[kBlockCount + 1] = {0};  // 11 blocks + volume block
};

// Build a "read scene data" request. command = kCommandEditBuffer for the
// current state of the loaded preset, kCommandStoredPreset for the saved slot.
// Returns the number of bytes written (15), or 0 when outCapacity is too small.
size_t buildReadRequest(uint8_t command, uint8_t program, uint8_t part, uint8_t* out,
                        size_t outCapacity);

// Decode a reply. Accepts the full SysEx frame (F0 ... F7, 222 bytes) or the
// 220 data bytes without F0/F7. Returns true and fills out on success.
bool decodeReply(const uint8_t* sysex, size_t length, Preset& out);

// Build a "get current preset and scene" request (read only):
//   F0 43 58 70 15 00 F7   (7 bytes)
size_t buildCurrentRequest(uint8_t* out, size_t outCapacity);

// Decode a 0x15 reply (current preset number 0..127 and scene 0..2).
// Real reply: F0 43 58 70 15 02 <program> 03 64 <scene> 00 00 00 00 00 F7
// Accepts the full frame (15 bytes) or the 13 data bytes without F0/F7.
bool decodeCurrentReply(const uint8_t* sysex, size_t length, uint8_t& program, uint8_t& scene);

// Drive model names for the EFX block (model numbers 1..15). nullptr = unknown.
const char* efxModelName(uint8_t model);
// EQ model names (model numbers 1..4). nullptr = unknown.
const char* eqModelName(uint8_t model);

}  // namespace Mg30Protocol
