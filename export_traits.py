#!/usr/bin/env python3
"""Export state-resist traits from YOUR copy of the game.

RPG Maker MV trait code 14 is State Resist. Fear & Hunger uses this so some
body parts stay up at 0 HP until a troop event removes the blocking state.

Writes two optional battle files the engine loads if present:
  state_traits.txt   <stateId> <resistedStateId>...
  enemy_traits.txt   <enemyId> <resistedStateId>...

No dialogue or names are written.

Usage:
  python export_traits.py "path/to/game/www/data" out/battle
"""
import json
import os
import sys

TRAIT_STATE_RESIST = 14


def resists(obj):
    ids = []
    for trait in obj.get("traits") or []:
        if trait.get("code") == TRAIT_STATE_RESIST:
            sid = int(trait.get("dataId") or 0)
            if sid > 0 and sid not in ids:
                ids.append(sid)
    return ids


def main():
    if len(sys.argv) != 3:
        print(__doc__)
        sys.exit(1)
    data, out = sys.argv[1], sys.argv[2]
    os.makedirs(out, exist_ok=True)

    states = json.load(open(os.path.join(data, "States.json"), encoding="utf-8"))
    enemies = json.load(open(os.path.join(data, "Enemies.json"), encoding="utf-8"))

    with open(os.path.join(out, "state_traits.txt"), "w", encoding="utf-8") as f:
        for st in states:
            if not st:
                continue
            ids = resists(st)
            if ids:
                f.write(str(st["id"]) + "\t" + "\t".join(str(i) for i in ids) + "\n")

    with open(os.path.join(out, "enemy_traits.txt"), "w", encoding="utf-8") as f:
        for en in enemies:
            if not en:
                continue
            ids = resists(en)
            if ids:
                f.write(str(en["id"]) + "\t" + "\t".join(str(i) for i in ids) + "\n")

    print("wrote state_traits.txt and enemy_traits.txt to", out)


if __name__ == "__main__":
    main()
