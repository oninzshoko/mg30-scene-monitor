#!/usr/bin/env python3
"""Read NUX MG-30 preset and scene data over USB MIDI and build the
MG30_Analyzer database files.

Connection: plug the MG-30 USB-C port into this computer with a data cable.
Close NUX QuickTone and any other MIDI program first. The MG-30 shows up as
an ALSA raw MIDI device (/dev/snd/midiC<card>D<dev>).

Protocol (reverse engineered, firmware 5.0.2 / GEN2; see
MG30_Analyzer/midi_analysis/midi_messages.md):
  request: F0 43 58 70 <cmd> 00 <program> <part> 00 00 00 00 00 00 F7  (15 bytes)
    cmd     0x0B = stored preset in the slot
            0x0C = edit buffer (the state loaded on the MG-30 now)
    program 0..127 = bank 1..32, slot A..D: program = (bank - 1) * 4 + slot
    part    0..2   = S1, S2, S3
  reply:   F0 43 58 70 <cmd> 02 <program> <part> <213 data bytes> F7 (222 bytes)

Output (default folder MG30_Analyzer/patch_database):
  all_patches.json         every read patch, its name, chain, blocks and scenes
  scene_configurations.json  one line per patch and scene, drive model first

Usage:
  python3 tools/mg30_dump.py --device /dev/snd/midiC1D0 --all
  python3 tools/mg30_dump.py --device /dev/snd/midiC1D0 --programs 0-3
  python3 tools/mg30_dump.py --edit            # edit buffer of the loaded preset
  python3 tools/mg30_dump.py --list            # show MIDI devices found
"""

import argparse
import glob
import json
import os
import re
import select
import sys
import time
import datetime

CMD_STORED = 0x0B
CMD_EDIT = 0x0C
REPLY_LEN = 222
PAYLOAD_LEN = 213

BLOCK_NAMES = [
    "wah", "cmp", "efx", "amp", "eq", "gate", "mod", "dly", "rvb", "ir",
    "send_return",
]
EFX_NAMES = {
    0: None, 1: "Distortion+", 2: "RC Boost", 3: "AC Boost", 4: "Dist One",
    5: "T Scream", 6: "Blues Drv", 7: "Morning Drv", 8: "Eat Dist",
    9: "Red Dirt", 10: "Crunch", 11: "Muff Fuzz", 12: "Katana",
    13: "ST Singer", 14: "Red Fuzz", 15: "Touch Wah", 16: "FULL-OD HP",
    17: "HORSEMAN", 18: "NOB ODR", 19: "RIV BLUEFLOG COMBO", 20: "TURBO OD",
}
EQ_NAMES = {0: None, 1: "6-Band", 2: "Align", 3: "10-Band", 4: "Para"}


# --------------------------------------------------------------------------
# MIDI port discovery
# --------------------------------------------------------------------------
def find_mg30_ports():
    """Return candidate raw MIDI device paths for the MG-30."""
    found = []
    try:
        with open("/proc/asound/cards", "r", encoding="utf-8",
                  errors="replace") as fh:
            cards_text = fh.read()
    except OSError:
        cards_text = ""
    for line in cards_text.splitlines():
        m = re.match(r"\s*(\d+)\s+\[([^\]]*)\]:\s*(.*)", line)
        if not m:
            continue
        card, short, driver = m.group(1), m.group(2), m.group(3)
        text = (short + " " + driver).lower()
        if "mg-30" in text or "mg30" in text or "nux" in text:
            for dev in glob.glob("/dev/snd/midiC%sD*" % card):
                found.append(dev)
    if not found:
        for dev in sorted(glob.glob("/dev/snd/midiC*D*")):
            found.append(dev)
    return found


def print_ports():
    try:
        with open("/proc/asound/cards", "r", encoding="utf-8",
                  errors="replace") as fh:
            print(fh.read())
    except OSError:
        print("(no /proc/asound/cards)")
    print("Raw MIDI devices:")
    for dev in sorted(glob.glob("/dev/snd/midiC*D*")):
        print("  " + dev)


# --------------------------------------------------------------------------
# Protocol
# --------------------------------------------------------------------------
def build_request(cmd, program, part):
    return bytes([0xF0, 0x43, 0x58, 0x70, cmd & 0x7F, 0x00,
                  program & 0x7F, part & 0x7F, 0, 0, 0, 0, 0, 0, 0xF7])


def read_slot(payload, slot):
    """Read one 7-bit slot from the 213-byte payload (stream of 7-bit groups,
    MSB first: stream bit b is byte b / 7, bit 6 - (b % 7))."""
    start_bit = 6 + 21 * (slot // 2) + 8 * (slot % 2)
    value = 0
    for i in range(7):
        bit = start_bit + i
        byte_index = bit // 7
        if byte_index >= len(payload):
            return 0
        bit_index = 6 - (bit % 7)
        value = (value << 1) | ((payload[byte_index] >> bit_index) & 1)
    return value & 0x7F


def decode_reply(data):
    """Decode a 220-byte reply (without F0/F7). Returns dict or None."""
    if len(data) != 220:
        return None
    if data[0] != 0x43 or data[1] != 0x58 or data[2] != 0x70:
        return None
    cmd = data[3]
    if cmd not in (CMD_STORED, CMD_EDIT):
        return None
    if data[4] != 0x02:
        return None
    part = data[6] & 0x7F
    if part > 2:
        return None
    payload = data[7:7 + PAYLOAD_LEN]

    blocks = []
    for i, name in enumerate(BLOCK_NAMES):
        raw = read_slot(payload, i)
        model = raw & 0x3F
        on = (model != 0) and ((raw & 0x40) == 0)
        blocks.append({"block": name, "model_id": model, "enabled": on,
                       "raw": raw})

    chain = [read_slot(payload, 94 + i) & 0x0F
             for i in range(len(BLOCK_NAMES) + 1)]

    name = ""
    for i in range(16):
        c = read_slot(payload, 106 + i)
        if c < 0x20 or c > 0x7E:
            break
        name += chr(c)

    return {
        "command": cmd,
        "program": data[5] & 0x7F,
        "part": part,
        "name": name,
        "blocks": blocks,
        "chain": chain,
        "payload_hex": payload.hex(),
    }


def request_scene(fd, cmd, program, part, timeout=1.0, retries=3):
    """Send one read request and return the decoded scene, or None."""
    req = build_request(cmd, program, part)
    for attempt in range(retries):
        os.write(fd, req)
        buf = b""
        deadline = time.time() + timeout
        while time.time() < deadline:
            ready, _, _ = select.select([fd], [], [], 0.1)
            if not ready:
                continue
            try:
                chunk = os.read(fd, 1024)
            except BlockingIOError:
                continue
            if not chunk:
                continue
            buf += chunk
            # Find a full SysEx frame.
            while True:
                start = buf.find(b"\xf0")
                if start < 0:
                    buf = b""
                    break
                end = buf.find(b"\xf7", start + 1)
                if end < 0:
                    buf = buf[start:]
                    break
                frame = buf[start:end + 1]
                buf = buf[end + 1:]
                if len(frame) == REPLY_LEN and frame[1:4] == b"\x43\x58\x70":
                    scene = decode_reply(frame[1:-1])
                    if (scene is not None and scene["command"] == cmd and
                            scene["program"] == (program & 0x7F) and
                            scene["part"] == part):
                        return scene
        time.sleep(0.05)
    return None


# --------------------------------------------------------------------------
# Database build
# --------------------------------------------------------------------------
def patch_label(program):
    return "%02d%s" % (program // 4 + 1, "ABCD"[program % 4])


def block_view(scene, name):
    for b in scene["blocks"]:
        if b["block"] == name:
            return b
    return None


def scene_entry(scene):
    efx = block_view(scene, "efx")
    eq = block_view(scene, "eq")
    blocks = []
    for b in scene["blocks"]:
        entry = {
            "block": b["block"],
            "model_id": b["model_id"],
            "enabled": b["enabled"],
        }
        if b["block"] == "efx":
            entry["model_name"] = EFX_NAMES.get(b["model_id"])
        elif b["block"] == "eq":
            entry["model_name"] = EQ_NAMES.get(b["model_id"])
        blocks.append(entry)
    return {
        "part": scene["part"],
        "scene_number": scene["part"] + 1,
        "drive": {
            "block": "efx",
            "model_id": efx["model_id"],
            "model": EFX_NAMES.get(efx["model_id"]),
            "enabled": efx["enabled"],
            "bypassed": not efx["enabled"],
        },
        "eq": {
            "block": "eq",
            "model_id": eq["model_id"],
            "model": EQ_NAMES.get(eq["model_id"]),
            "enabled": eq["enabled"],
        },
        "blocks": blocks,
        "chain": scene["chain"],
    }


def build_database(scenes_by_program, cmd, program_list, device):
    patches = []
    flat = []
    for program in program_list:
        parts = scenes_by_program.get(program, {})
        if not parts:
            continue
        name = ""
        for p in sorted(parts):
            if parts[p]["name"]:
                name = parts[p]["name"]
                break
        patch = {
            "patch_number": program + 1,
            "patch_label": patch_label(program),
            "program": program,
            "patch_name": name,
            "scenes": {},
        }
        for p in sorted(parts):
            scene = parts[p]
            entry = scene_entry(scene)
            patch["scenes"]["scene_%d" % (p + 1)] = entry
            flat.append({
                "program": program,
                "patch_label": patch_label(program),
                "patch_name": name,
                "scene": p + 1,
                "drive_model_id": entry["drive"]["model_id"],
                "drive_model": entry["drive"]["model"],
                "drive_enabled": entry["drive"]["enabled"],
                "eq_model_id": entry["eq"]["model_id"],
                "eq_model": entry["eq"]["model"],
                "eq_enabled": entry["eq"]["enabled"],
            })
        patches.append(patch)
    stamp = datetime.datetime.now(datetime.timezone.utc).strftime(
        "%Y-%m-%dT%H:%M:%SZ")
    common = {
        "source": "NUX MG-30 USB MIDI SysEx read (device)",
        "extracted_utc": stamp,
        "device_port": device,
        "command": "0x%02X (%s)" % (
            cmd, "stored preset" if cmd == CMD_STORED else "edit buffer"),
        "note": "Scene = SysEx part 0..2 (S1..S3). Drive = EFX block model. "
                "Parameters (knob values) are not decoded by this protocol.",
    }
    all_patches = dict(common)
    all_patches["patches"] = patches
    scene_confs = dict(common)
    scene_confs["scenes"] = flat
    return all_patches, scene_confs


def parse_programs(text, total=128):
    if not text:
        return list(range(total))
    out = []
    for part in text.split(","):
        part = part.strip()
        if "-" in part:
            a, b = part.split("-", 1)
            out.extend(range(int(a), int(b) + 1))
        elif part:
            out.append(int(part))
    return [p for p in out if 0 <= p < total]


def main():
    ap = argparse.ArgumentParser(description="Dump NUX MG-30 patches")
    ap.add_argument("--device", help="raw MIDI device, e.g. /dev/snd/midiC1D0")
    ap.add_argument("--all", action="store_true",
                    help="read all 128 stored programs (default)")
    ap.add_argument("--programs", help="program list, e.g. 0-7 or 0,4,8")
    ap.add_argument("--edit", action="store_true",
                    help="read the edit buffer (0x0C) of the loaded preset")
    ap.add_argument("--out", default="MG30_Analyzer/patch_database",
                    help="output folder")
    ap.add_argument("--list", action="store_true", help="list MIDI devices")
    ap.add_argument("--raw", help="also save all raw SysEx frames here")
    args = ap.parse_args()

    if args.list:
        print_ports()
        return 0

    device = args.device
    if not device:
        candidates = find_mg30_ports()
        if not candidates:
            print("No MIDI device found. Plug the MG-30 into the computer.")
            print_ports()
            return 2
        device = candidates[0]
    if not os.path.exists(device):
        print("Device not found:", device)
        print_ports()
        return 2
    print("Opening", device)

    try:
        fd = os.open(device, os.O_RDWR | os.O_NONBLOCK)
    except OSError as exc:
        print("Cannot open %s: %s" % (device, exc))
        print("Check that your user is in the group 'audio'.")
        return 2

    cmd = CMD_STORED
    if args.edit:
        cmd = CMD_EDIT
        programs = [0]
    else:
        programs = parse_programs(args.programs)

    scenes_by_program = {}
    raw_frames = []
    try:
        # Touch the port once so the device is awake.
        time.sleep(0.2)
        for program in programs:
            for part in range(3):
                scene = request_scene(fd, cmd, program, part)
                if scene is None:
                    print("  %s S%d: no reply" % (patch_label(program),
                                                  part + 1))
                    continue
                if args.edit:
                    program_idx = scene["program"]
                    scenes_by_program.setdefault(0, {})[scene["part"]] = scene
                    shown = scene["program"]
                else:
                    scenes_by_program.setdefault(program, {})[part] = scene
                    shown = program
                raw_frames.append({
                    "program": scene["program"], "part": part,
                    "command": scene["command"],
                    "payload_hex": scene["payload_hex"],
                })
                efx = block_view(scene, "efx")
                print("  %s S%d: drive=%s (%s, %s)  eq=%s (%s)" % (
                    patch_label(shown), part + 1,
                    EFX_NAMES.get(efx["model_id"]) or ("#%d" % efx["model_id"]),
                    efx["model_id"], "ON" if efx["enabled"] else "OFF",
                    EQ_NAMES.get(block_view(scene, "eq")["model_id"]) or
                    ("#%d" % block_view(scene, "eq")["model_id"]),
                    "ON" if block_view(scene, "eq")["enabled"] else "OFF"))
                sys.stdout.flush()
    finally:
        os.close(fd)

    if args.edit:
        out_programs = sorted(scenes_by_program.keys())
    else:
        out_programs = sorted(scenes_by_program.keys())

    all_patches, scene_confs = build_database(scenes_by_program, cmd,
                                              out_programs, device)
    os.makedirs(args.out, exist_ok=True)
    with open(os.path.join(args.out, "all_patches.json"), "w",
              encoding="utf-8") as fh:
        json.dump(all_patches, fh, indent=2)
        fh.write("\n")
    with open(os.path.join(args.out, "scene_configurations.json"), "w",
              encoding="utf-8") as fh:
        json.dump(scene_confs, fh, indent=2)
        fh.write("\n")
    if args.raw:
        with open(args.raw, "w", encoding="utf-8") as fh:
            json.dump(raw_frames, fh, indent=2)
    read = len(all_patches["patches"])
    print("Wrote %d patch(es), %d scene(s) to %s" % (
        read, len(scene_confs["scenes"]), args.out))
    if args.edit:
        print("Note: edit buffer only. Run with --all for all stored patches.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
