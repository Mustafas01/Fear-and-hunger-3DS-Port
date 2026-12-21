#!/usr/bin/env python3
"""Export animation SE and flash cues from YOUR copy of the game.

RPG Maker MV stores Show Animation (event code 212) and Show Battle
Animation (code 337) timings in Animations.json. This sidecar keeps only
the cues the 3DS engine needs to play those effects later: sound-effect
names and flash colours. Animation display names and sprite frames are
not written.

Writes one optional battle file the engine can load if present:

  animations.txt
    # comments
    A <id> <frames> <cueCount>
    C <frame> <seName|-> <volume> <pitch> <pan> <flashScope> <r> <g> <b> <a> <duration>

flashScope is 0 none, 1 target, 2 screen, 3 hide target.
seName is "-" when the cue has no sound effect.
A cue is written when it has a named SE, a non-zero flashScope, or both.

Usage:
  python export_animations.py "path/to/game/www/data" out/battle
"""
import json
import os
import sys


def jload(path):
    with open(path, encoding="utf-8-sig") as f:
        return json.load(f)


def as_int(value, default=0):
    try:
        if value is None:
            return default
        return int(value)
    except (TypeError, ValueError):
        return default


def clamp_byte(value, default=0):
    n = as_int(value, default)
    if n < 0:
        return 0
    if n > 255:
        return 255
    return n


def se_fields(se):
    """Return (name, volume, pitch, pan) or None when there is no named SE."""
    if not isinstance(se, dict):
        return None
    name = se.get("name")
    if name is None:
        return None
    name = str(name).replace("\t", " ").replace("\r", " ").replace("\n", " ").strip()
    if not name:
        return None
    return (
        name,
        as_int(se.get("volume"), 90),
        as_int(se.get("pitch"), 100),
        as_int(se.get("pan"), 0),
    )


def flash_fields(timing):
    scope = as_int(timing.get("flashScope"), 0)
    if scope < 0:
        scope = 0
    if scope > 3:
        scope = 3
    color = timing.get("flashColor") or []
    if not isinstance(color, (list, tuple)):
        color = []
    r = clamp_byte(color[0], 255) if len(color) > 0 else 255
    g = clamp_byte(color[1], 255) if len(color) > 1 else 255
    b = clamp_byte(color[2], 255) if len(color) > 2 else 255
    a = clamp_byte(color[3], 255) if len(color) > 3 else 255
    duration = as_int(timing.get("flashDuration"), 0)
    if duration < 0:
        duration = 0
    return scope, r, g, b, a, duration


def cues_for(anim):
    timings = anim.get("timings")
    if not isinstance(timings, list):
        return []
    cues = []
    for index, timing in enumerate(timings):
        if not isinstance(timing, dict):
            continue
        se = se_fields(timing.get("se"))
        scope, r, g, b, a, duration = flash_fields(timing)
        if se is None and scope == 0:
            continue
        frame = as_int(timing.get("frame"), 0)
        if frame < 0:
            frame = 0
        if se is None:
            name, volume, pitch, pan = "-", 90, 100, 0
        else:
            name, volume, pitch, pan = se
        cues.append((frame, index, name, volume, pitch, pan, scope, r, g, b, a, duration))
    cues.sort(key=lambda row: (row[0], row[1]))
    return cues


def export_animations(data_dir, out_dir):
    src = os.path.join(data_dir, "Animations.json")
    raw = jload(src)
    if not isinstance(raw, list):
        raise ValueError("Animations.json must be a JSON array")

    os.makedirs(out_dir, exist_ok=True)
    dest = os.path.join(out_dir, "animations.txt")
    n_anims = 0
    n_cues = 0
    with open(dest, "w", encoding="utf-8", newline="\n") as f:
        f.write("# animations.txt\n")
        f.write("# Compact SE and flash cues for RPG Maker MV Show Animation (212)\n")
        f.write("# and Show Battle Animation (337). Display names and sprite frames\n")
        f.write("# are omitted. Lines starting with # are comments.\n")
        f.write("#\n")
        f.write("# A <id> <frames> <cueCount>\n")
        f.write("# C <frame> <seName|-> <volume> <pitch> <pan> <flashScope> <r> <g> <b> <a> <duration>\n")
        f.write("#\n")
        f.write("# flashScope: 0 none, 1 target, 2 screen, 3 hide target\n")
        f.write("# seName is \"-\" when the cue has no sound effect.\n")
        f.write("# A cue is written when it has a named SE, a non-zero flashScope, or both.\n")

        rows = []
        for index, anim in enumerate(raw):
            if not anim:
                continue
            if not isinstance(anim, dict):
                continue
            anim_id = as_int(anim.get("id"), index)
            if anim_id <= 0:
                continue
            frames = anim.get("frames")
            frame_count = len(frames) if isinstance(frames, list) else 0
            rows.append((anim_id, frame_count, cues_for(anim)))

        rows.sort(key=lambda row: row[0])
        for anim_id, frame_count, cues in rows:
            f.write("A\t%d\t%d\t%d\n" % (anim_id, frame_count, len(cues)))
            for cue in cues:
                frame, _index, name, volume, pitch, pan, scope, r, g, b, a, duration = cue
                f.write("C\t%d\t%s\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\n" % (
                    frame, name, volume, pitch, pan, scope, r, g, b, a, duration,
                ))
            n_anims += 1
            n_cues += len(cues)

    print("wrote animations.txt to", out_dir, "(%d animations, %d cues)" % (n_anims, n_cues))
    return dest


def main():
    if len(sys.argv) != 3:
        print(__doc__)
        sys.exit(1)
    export_animations(sys.argv[1], sys.argv[2])


if __name__ == "__main__":
    main()
