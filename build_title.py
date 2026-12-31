#!/usr/bin/env python3
"""Convert the title screen art and game title from YOUR copy of the game.

  python build_title.py "GAME" out

Writes title.txt (the game name) and title.t3x.
"""
from __future__ import print_function

import os
import sys

import build_events as ev


def build_title(game, out_dir):
    layout = ev.resolve_game(game)
    os.makedirs(out_dir, exist_ok=True)
    system = layout["system"]
    title = ev.ascii_text(system.get("gameTitle") or "Fear & Hunger")
    ev.write_text(os.path.join(out_dir, "title.txt"), title + "\n")

    names = []
    for key in ("title1Name", "title2Name"):
        name = system.get(key) or ""
        if name and name not in names:
            names.append(name)

    if not layout["img_dir"]:
        print("WARNING: img/ folder not found; title.t3x not written")
        print("TITLE BUILD COMPLETE")
        return 0

    chosen = None
    chosen_name = None
    # Prefer title2 (foreground) when present, else title1.
    search = []
    if system.get("title2Name"):
        search.append(("titles2", system.get("title2Name")))
        search.append(("titles1", system.get("title2Name")))
    if system.get("title1Name"):
        search.append(("titles1", system.get("title1Name")))
        search.append(("titles2", system.get("title1Name")))
    for folder, name in search:
        img = ev.load_image(layout["img_dir"], folder, name, layout["key"])
        if img is not None:
            chosen = img
            chosen_name = name
            break

    if chosen is None:
        # Fall back to any titles2 image, then titles1.
        for folder in ("titles2", "titles1"):
            for stem in ev.list_image_names(layout["img_dir"], folder):
                img = ev.load_image(layout["img_dir"], folder, stem, layout["key"])
                if img is not None:
                    chosen = img
                    chosen_name = stem
                    break
            if chosen is not None:
                break

    if chosen is None:
        print("WARNING: no title image found")
        print("TITLE BUILD COMPLETE")
        return 0

    scaled = ev.scale_image(chosen, 0.5)
    ev.convert_image_to_t3x(scaled, os.path.join(out_dir, "title.t3x"), "rgba4444")
    print("TITLE BUILD COMPLETE")
    print("Title image:", chosen_name)
    print("Output:", out_dir)
    return 0


def main(argv=None):
    argv = sys.argv[1:] if argv is None else argv
    if len(argv) != 2:
        print('Usage: python build_title.py "GAME" out')
        return 1
    try:
        return build_title(argv[0], argv[1])
    except (FileNotFoundError, RuntimeError, OSError, ValueError) as err:
        print("ERROR:", err, file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
