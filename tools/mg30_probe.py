#!/usr/bin/env python3
"""Read-only probe for a NUX MG-30 connected by USB to this computer.

Sends the documented (reverse-engineered) SysEx scene read request and
decodes the reply. It never writes to the pedal.

Usage:
  python3 tools/mg30_probe.py                 # edit buffer, program 0, scenes 1-3
  python3 tools/mg30_probe.py --program 24
  python3 tools/mg30_probe.py --stored        # stored preset instead of edit buffer
  python3 tools/mg30_probe.py --raw           # also print raw reply hex
  python3 tools/mg30_probe.py --port hw:1,0
"""
import argparse
import subprocess
import sys

BLOCKS = ["WAH", "CMP", "EFX", "AMP", "EQ", "GATE", "MOD", "DLY", "RVB", "IR", "S/R"]
EFX_NAMES = [None, "Distortion+", "RC Boost", "AC Boost", "Dist One", "T Scream",
             "Blues Drv", "Morning Drv", "Eat Dist", "Red Dirt", "Crunch", "Muff Fuzz",
             "Katana", "ST Singer", "Red Fuzz", "Touch Wah"]
EQ_NAMES = [None, "6-Band", "Align", "10-Band", "Para"]


def read_slot(payload, slot):
    start = 6 + 21 * (slot // 2) + 8 * (slot % 2)
    value = 0
    for i in range(7):
        bit = start + i
        byte_index = bit // 7
        if byte_index >= len(payload):
            return 0
        bit_index = 6 - (bit % 7)
        value = (value << 1) | ((payload[byte_index] >> bit_index) & 1)
    return value


def build_request(command, program, part):
    return [0xF0, 0x43, 0x58, 0x70, command, 0x00, program, part,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xF7]


def parse_hex(text):
    data = []
    for token in text.replace("\n", " ").split():
        try:
            data.append(int(token, 16))
        except ValueError:
            pass
    return data


def read_scene(port, command, program, part):
    request = build_request(command, program, part)
    cmd = ["amidi", "-p", port, "-t", "1", "-S", " ".join("%02X" % b for b in request), "-d"]
    result = subprocess.run(cmd, capture_output=True, text=True, timeout=10)
    data = parse_hex(result.stdout)
    if result.stderr.strip():
        sys.stderr.write("amidi: " + result.stderr.strip() + "\n")
    # Find the reply frame: F0 43 58 70 <cmd> 02 ...
    for i in range(len(data) - 6):
        if (data[i] == 0xF0 and data[i + 1] == 0x43 and data[i + 2] == 0x58 and
                data[i + 3] == 0x70 and data[i + 4] == command and data[i + 5] == 0x02):
            # frame ends at F7
            for j in range(i + 6, len(data)):
                if data[j] == 0xF7:
                    return data[i:j + 1]
    return data


def decode(frame, raw=False):
    if len(frame) == 222 and frame[0] == 0xF0 and frame[-1] == 0xF7:
        data = frame[1:-1]
    elif len(frame) == 220:
        data = frame
    else:
        print("  unexpected reply length: %d bytes" % len(frame))
        if frame:
            print("  raw:", " ".join("%02X" % b for b in frame[:40]))
        return None
    if data[0:3] != [0x43, 0x58, 0x70]:
        print("  unexpected header")
        return None
    cmd, op, program, part = data[3], data[4], data[5], data[6]
    payload = data[7:]
    blocks = {}
    for index, name in enumerate(BLOCKS):
        raw_value = read_slot(payload, index)
        blocks[name] = (raw_value & 0x3F, (raw_value & 0x40) == 0 and (raw_value & 0x3F) != 0)
    name = ""
    for i in range(16):
        c = read_slot(payload, 106 + i)
        if c == 0:
            break
        name += chr(c) if 0x20 <= c <= 0x7E else "?"
    chain = [read_slot(payload, 94 + i) for i in range(12)]
    print("  reply: %d bytes, cmd=%02X op=%02X program=%d part=%d" % (len(frame), cmd, op, program, part))
    print("  name: %r" % name)
    efx_model, efx_on = blocks["EFX"]
    eq_model, eq_on = blocks["EQ"]
    efx_name = EFX_NAMES[efx_model] if efx_model < len(EFX_NAMES) else "EFX #%d" % efx_model
    eq_name = EQ_NAMES[eq_model] if eq_model < len(EQ_NAMES) else "EQ #%d" % eq_model
    print("  DRIVE (EFX): model=%d %s  %s" % (efx_model, efx_name, "ON" if efx_on else "off"))
    print("  EQ:          model=%d %s  %s" % (eq_model, eq_name, "ON" if eq_on else "off"))
    print("  blocks: " + "  ".join(
        "%s=%d%s" % (b, blocks[b][0], "" if blocks[b][1] else "off") for b in BLOCKS))
    print("  chain: " + ",".join(str(c) for c in chain))
    if raw:
        print("  hex:", " ".join("%02X" % b for b in frame))
    return name, blocks


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--port", default="hw:1,0,0")
    parser.add_argument("--program", type=int, default=0)
    parser.add_argument("--stored", action="store_true")
    parser.add_argument("--raw", action="store_true")
    args = parser.parse_args()

    command = 0x0B if args.stored else 0x0C
    print("port=%s command=%02X (%s) program=%d" %
          (args.port, command, "stored" if args.stored else "edit buffer", args.program))
    for part in range(3):
        print("--- scene S%d (part %d) ---" % (part + 1, part))
        frame = read_scene(args.port, command, args.program, part)
        for attempt in range(3):
            if len(frame) == 222:
                break
            frame = read_scene(args.port, command, args.program, part)
        decode(frame, raw=args.raw)
    return 0


if __name__ == "__main__":
    sys.exit(main())
