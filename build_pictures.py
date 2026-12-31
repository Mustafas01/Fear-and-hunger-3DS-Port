#!/usr/bin/env python3
"""Convert event pictures (cutscenes, menus) from YOUR copy of the game.

  python build_pictures.py "GAME" out

Writes pictures/*.t3x and pictures/index.txt. Index sizes are the original
MV pixel dimensions; the engine draws them at half scale.
"""
from __future__ import print_function

import os
import sys

import build_events as ev


def collect_picture_names(layout):
    names = []
    seen = set()

    def add(name):
        if name and name not in seen:
            seen.add(name)
            names.append(name)

    if layout["img_dir"]:
        for stem in ev.list_image_names(layout["img_dir"], "pictures"):
            add(stem)

    def walk(obj):
        if isinstance(obj, dict):
            if obj.get("code") in (231, 232):
                params = obj.get("parameters") or []
                if len(params) > 1 and isinstance(params[1], str):
                    add(params[1])
            for value in obj.values():
                walk(value)
        elif isinstance(obj, list):
            for value in obj:
                walk(value)

    data_dir = layout["data_dir"]
    for fname in os.listdir(data_dir):
        if fname.endswith(".json"):
            walk(ev.jload(os.path.join(data_dir, fname)))
    names_sorted = sorted(names, key=lambda s: ev.sanitize_name(s))
    return names_sorted


def build_pictures(game, out_dir):
    layout = ev.resolve_game(game)
    pic_dir = os.path.join(out_dir, "pictures")
    os.makedirs(pic_dir, exist_ok=True)
    if not layout["img_dir"]:
        print("WARNING: img/ folder not found; picture index will list names only")

    rows = []
    for name in collect_picture_names(layout):
        safe = ev.sanitize_name(name)
        if not safe:
            continue
        img = None
        if layout["img_dir"]:
            img = ev.load_image(layout["img_dir"], "pictures", name, layout["key"])
        if img is None:
            rows.append((safe, 0, 0))
            continue
        ow, oh = img.size
        scaled = ev.scale_image(img, 0.5)
        ev.convert_image_to_t3x(scaled, os.path.join(pic_dir, safe + ".t3x"), "rgba4444")
        rows.append((safe, ow, oh))

    ev.write_text(
        os.path.join(pic_dir, "index.txt"),
        "".join("%s %d %d\n" % row for row in rows),
    )
    print("PICTURE BUILD COMPLETE")
    print("Pictures:", len(rows))
    print("Output:", pic_dir)
    return 0


def main(argv=None):
    argv = sys.argv[1:] if argv is None else argv
    if len(argv) != 2:
        print('Usage: python build_pictures.py "GAME" out')
        return 1
    try:
        return build_pictures(argv[0], argv[1])
    except (FileNotFoundError, RuntimeError, OSError, ValueError) as err:
        print("ERROR:", err, file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
