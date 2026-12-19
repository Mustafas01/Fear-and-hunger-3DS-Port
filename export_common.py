#!/usr/bin/env python3
"""Compile CommonEvents.json from YOUR copy of the game.

Writes:
  common_compiled.bin   FHEC v1, same layout the engine already loads
  common_index.bin      FHCI v1 trigger table (id, trigger, switch, offset, size)

The 3DS loader reads the index at boot and parses a common event only when
it is called, autorun, or parallel. Existing FHEC files still work: the
engine can scan them if the index is missing.

No dialogue is printed.

Usage:
  python export_common.py "path/to/game/www/data" out
"""
import json
import os
import struct
import sys

FHEC = b"FHEC"
FHCI = b"FHCI"
VERSION = 1


def encode_json(value):
    return json.dumps(value, ensure_ascii=False, separators=(",", ":")).encode("utf-8")


def compile_common(data_dir, out_dir):
    src = os.path.join(data_dir, "CommonEvents.json")
    with open(src, encoding="utf-8-sig") as f:
        raw = json.load(f)

    events = [ce for ce in raw if ce]
    os.makedirs(out_dir, exist_ok=True)
    compiled = os.path.join(out_dir, "common_compiled.bin")
    index_path = os.path.join(out_dir, "common_index.bin")

    records = []
    with open(compiled, "wb") as out:
        out.write(struct.pack("<4sHHI", FHEC, VERSION, 0, len(events)))
        total_cmds = 0
        for ce in events:
            start = out.tell()
            event_id = int(ce.get("id", 0))
            commands = ce.get("list") or []
            trigger = int(ce.get("trigger", 0))
            switch_id = int(ce.get("switchId", 0))
            cond = {"trigger": trigger, "switchId": switch_id}
            cond_bytes = encode_json(cond)

            out.write(struct.pack("<HHHH", event_id, 0, 0, 1))
            out.write(struct.pack("<HHI", 0, len(commands), len(cond_bytes)))
            out.write(cond_bytes)
            for cmd in commands:
                params = encode_json(cmd.get("parameters") or [])
                out.write(struct.pack("<HhI", int(cmd.get("code", 0)),
                                      int(cmd.get("indent", 0)), len(params)))
                out.write(params)
                total_cmds += 1
            records.append((event_id, trigger, switch_id, start, out.tell() - start))

    with open(index_path, "wb") as idx:
        idx.write(struct.pack("<4sHH", FHCI, VERSION, len(records)))
        for event_id, trigger, switch_id, offset, size in records:
            idx.write(struct.pack("<HBBHII", event_id, trigger, 0, switch_id, offset, size))

    print("COMMON EVENT EXPORT COMPLETE")
    print(f"Events:     {len(events)}")
    print(f"Commands:   {total_cmds}")
    print(f"Compiled:   {compiled} ({os.path.getsize(compiled):,} bytes)")
    print(f"Index:      {index_path} ({os.path.getsize(index_path):,} bytes)")
    triggers = {}
    for _, trigger, _, _, _ in records:
        triggers[trigger] = triggers.get(trigger, 0) + 1
    print(f"Triggers:   {triggers}  (0 none, 1 autorun, 2 parallel)")


def main():
    if len(sys.argv) != 3:
        print('Usage: python export_common.py "<game>/www/data" <out folder>')
        sys.exit(1)
    compile_common(sys.argv[1], sys.argv[2])


if __name__ == "__main__":
    main()
