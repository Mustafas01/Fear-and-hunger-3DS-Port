#!/usr/bin/env python3
"""Export equipment rules from YOUR copy of the game.

Writes optional battle files the engine loads if present (ids and numbers only):

  class_equips.txt   <classId> <wtype,wtype,...|-> <atype,atype,...|->
  equip_meta.txt     <kind 1 weapon / 2 armor> <id> <typeId> <etypeId> <sealMask> <lockSlot>
  actor_class.txt    <actorId> <classId>

sealMask bit N is set when the item seals equip slot N (1 weapon .. 5 accessory).
lockSlot is the etype this item locks, or 0.

Usage:
  python export_equips.py "path/to/game/www/data" out/battle
"""
import json
import os
import sys

TRAIT_EQUIP_WEAPON = 51
TRAIT_EQUIP_ARMOR = 52
TRAIT_LOCK_EQUIP = 53
TRAIT_SEAL_EQUIP = 54


def trait_ids(obj, code):
    ids = []
    for trait in obj.get("traits") or []:
        if trait.get("code") == code:
            did = int(trait.get("dataId") or 0)
            if did > 0 and did not in ids:
                ids.append(did)
    return ids


def seal_mask(obj):
    mask = 0
    for slot in trait_ids(obj, TRAIT_SEAL_EQUIP):
        if 1 <= slot <= 5:
            mask |= 1 << slot
    return mask


def lock_slot(obj):
    ids = trait_ids(obj, TRAIT_LOCK_EQUIP)
    return ids[0] if ids else 0


def csv(ids):
    return ",".join(str(i) for i in ids) if ids else "-"


def main():
    if len(sys.argv) != 3:
        print(__doc__)
        sys.exit(1)
    data, out = sys.argv[1], sys.argv[2]
    os.makedirs(out, exist_ok=True)

    classes = json.load(open(os.path.join(data, "Classes.json"), encoding="utf-8"))
    actors = json.load(open(os.path.join(data, "Actors.json"), encoding="utf-8"))
    weapons = json.load(open(os.path.join(data, "Weapons.json"), encoding="utf-8"))
    armors = json.load(open(os.path.join(data, "Armors.json"), encoding="utf-8"))

    with open(os.path.join(out, "class_equips.txt"), "w", encoding="utf-8") as f:
        for cl in classes:
            if not cl:
                continue
            f.write("%d\t%s\t%s\n" % (
                cl["id"],
                csv(trait_ids(cl, TRAIT_EQUIP_WEAPON)),
                csv(trait_ids(cl, TRAIT_EQUIP_ARMOR)),
            ))

    with open(os.path.join(out, "equip_meta.txt"), "w", encoding="utf-8") as f:
        for w in weapons:
            if not w:
                continue
            f.write("1\t%d\t%d\t%d\t%d\t%d\n" % (
                w["id"], int(w.get("wtypeId") or 0), int(w.get("etypeId") or 1),
                seal_mask(w), lock_slot(w),
            ))
        for a in armors:
            if not a:
                continue
            f.write("2\t%d\t%d\t%d\t%d\t%d\n" % (
                a["id"], int(a.get("atypeId") or 0), int(a.get("etypeId") or 0),
                seal_mask(a), lock_slot(a),
            ))

    with open(os.path.join(out, "actor_class.txt"), "w", encoding="utf-8") as f:
        for ac in actors:
            if not ac:
                continue
            f.write("%d\t%d\n" % (ac["id"], int(ac.get("classId") or 0)))

    print("wrote class_equips.txt, equip_meta.txt, actor_class.txt to", out)


if __name__ == "__main__":
    main()
