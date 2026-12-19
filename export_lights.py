#!/usr/bin/env python3
"""Export TerraxLighting event notes from YOUR copy of the game.

Writes one sidecar per map (no dialogue, no event names):

  lights.txt
    dark 0|1
    player <radius>
    kill <A-D|->
    <eventId> <x> <y> <radius> <r> <g> <b> <brightness> <switchId> <fire>

Usage:
  python export_lights.py "path/to/game/www/data" out
  python export_lights.py "path/to/game/www/data" out --plugins "path/to/game/www/js/plugins.js"
"""
import json
import os
import re
import sys

NOTE_RE = re.compile(
    r"^(Light|Fire)\s+(\d+)(?:\s+(#[0-9A-Fa-f]{3,6}))?(.*)$",
    re.I,
)


def parse_color(text):
    if not text:
        return 255, 255, 255
    h = text[1:]
    if len(h) == 3:
        h = "".join(c * 2 for c in h)
    if len(h) != 6:
        return 255, 255, 255
    return int(h[0:2], 16), int(h[2:4], 16), int(h[4:6], 16)


def parse_note(note):
    lights = []
    for raw in (note or "").splitlines():
        line = raw.strip()
        m = NOTE_RE.match(line)
        if not m:
            continue
        kind, radius, color, rest = m.group(1), int(m.group(2)), m.group(3), m.group(4) or ""
        r, g, b = parse_color(color)
        brightness = 0
        switch_id = 0
        tokens = rest.split()
        nums = []
        for tok in tokens:
            if tok[:1] in "Bb" and tok[1:].isdigit():
                brightness = int(tok[1:])
            elif tok[:1] in "Dd":
                continue
            elif tok.isdigit():
                nums.append(int(tok))
        if nums:
            switch_id = nums[-1]
        lights.append((radius, r, g, b, brightness, switch_id, 1 if kind.lower() == "fire" else 0))
    return lights


def plugin_defaults(plugins_js):
    radius, kill = 300, "C"
    if not plugins_js or not os.path.isfile(plugins_js):
        return radius, kill
    text = open(plugins_js, encoding="utf-8").read()
    m = re.search(r'"name"\s*:\s*"TerraxLighting".*?"parameters"\s*:\s*\{(.*?)\}', text, re.S)
    if not m:
        return radius, kill
    block = m.group(1)
    rm = re.search(r'"Player radius"\s*:\s*"(\d+)"', block)
    km = re.search(r'"Kill Switch"\s*:\s*"([^"]*)"', block)
    if rm:
        radius = int(rm.group(1))
    if km and km.group(1)[:1].upper() in "ABCD":
        kill = km.group(1)[:1].upper()
    elif km:
        kill = "-"
    return radius, kill


def main():
    if len(sys.argv) < 3:
        print(__doc__)
        sys.exit(1)
    data, out = sys.argv[1], sys.argv[2]
    plugins = None
    if "--plugins" in sys.argv:
        plugins = sys.argv[sys.argv.index("--plugins") + 1]
    else:
        guess = os.path.join(os.path.dirname(data.rstrip("/")), "js", "plugins.js")
        if os.path.isfile(guess):
            plugins = guess
    player_radius, kill = plugin_defaults(plugins)

    maps_dir = os.path.join(out, "maps")
    os.makedirs(maps_dir, exist_ok=True)
    n_maps = n_lights = 0
    for name in sorted(os.listdir(data)):
        if not re.fullmatch(r"Map\d{3}\.json", name):
            continue
        with open(os.path.join(data, name), encoding="utf-8") as f:
            mp = json.load(f)
        rows = []
        for ev in mp.get("events") or []:
            if not ev:
                continue
            for radius, r, g, b, bright, switch_id, fire in parse_note(ev.get("note")):
                rows.append((int(ev["id"]), int(ev["x"]), int(ev["y"]),
                             radius, r, g, b, bright, switch_id, fire))
        map_id = int(name[3:6])
        dest_dir = os.path.join(maps_dir, "Map%03d" % map_id)
        os.makedirs(dest_dir, exist_ok=True)
        dest = os.path.join(dest_dir, "lights.txt")
        with open(dest, "w", encoding="utf-8") as f:
            f.write("dark %d\n" % (1 if rows else 0))
            f.write("player %d\n" % player_radius)
            f.write("kill %s\n" % kill)
            for row in rows:
                f.write("%d %d %d %d %d %d %d %d %d %d\n" % row)
        n_maps += 1
        n_lights += len(rows)
    print("wrote lights.txt for %d maps (%d light notes)" % (n_maps, n_lights))


if __name__ == "__main__":
    main()
