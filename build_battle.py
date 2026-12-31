#!/usr/bin/env python3
"""Convert enemies, troops, skills, states, items and battle images.

Reads YOUR copy of Fear & Hunger and writes battle/ plus per-map
battleback.txt. Run build_world.py first so the map folders exist.

  python build_battle.py "GAME" out
"""
from __future__ import print_function

import os
import sys

import build_events as ev


def effects_field(effects):
    parts = []
    for eff in effects or []:
        parts.append("%s:%s:%s:%s" % (
            ev.fmt_num(eff.get("code") or 0),
            ev.fmt_num(eff.get("dataId") or 0),
            ev.fmt_num(eff.get("value1") or 0),
            ev.fmt_num(eff.get("value2") or 0),
        ))
    return ";".join(parts) if parts else "-"


def action_line(obj, kind):
    damage = obj.get("damage") or {}
    if kind == "skill":
        mp_cost = int(obj.get("mpCost") or 0)
        tp_cost = int(obj.get("tpCost") or 0)
        stype = int(obj.get("stypeId") or 0)
    else:
        # useitems.txt reuses the skill columns: consumable, itypeId, 0
        mp_cost = 1 if obj.get("consumable") else 0
        tp_cost = int(obj.get("itypeId") or 0)
        stype = 0
    formula = damage.get("formula")
    if formula is None or formula == "":
        formula = "0"
    fields = [
        str(int(obj.get("id") or 0)),
        str(mp_cost),
        str(tp_cost),
        str(stype),
        str(int(obj.get("scope") or 0)),
        str(int(obj.get("occasion") or 0)),
        str(int(obj.get("hitType") or 0)),
        str(int(obj.get("successRate") or 0)),
        str(int(damage.get("type") or 0)),
        str(int(damage.get("elementId") or 0)),
        str(int(damage.get("variance") or 0)),
        "1" if damage.get("critical") else "0",
        effects_field(obj.get("effects")),
        ev.ascii_text(str(formula)),
        ev.dash(obj.get("message1") or ""),
        ev.ascii_text(obj.get("name") or "").rstrip(),
    ]
    return "\t".join(fields)


def enemy_line(enemy):
    params = list(enemy.get("params") or []) + [0] * 8
    actions = []
    for act in enemy.get("actions") or []:
        actions.append("%s:%s:%s:%s:%s" % (
            ev.fmt_num(act.get("skillId") or 0),
            ev.fmt_num(act.get("conditionType") or 0),
            ev.fmt_num(act.get("conditionParam1") or 0),
            ev.fmt_num(act.get("conditionParam2") or 0),
            ev.fmt_num(act.get("rating") or 0),
        ))
    drops = []
    for drop in enemy.get("dropItems") or []:
        kind = int(drop.get("kind") or 0)
        if kind == 0:
            continue
        drops.append("%d:%d:%d" % (
            kind,
            int(drop.get("dataId") or 0),
            int(drop.get("denominator") or 1),
        ))
    fields = [str(int(enemy.get("id") or 0))]
    fields.extend(str(int(params[i])) for i in range(8))
    fields.append(str(int(enemy.get("exp") or 0)))
    fields.append(str(int(enemy.get("gold") or 0)))
    fields.append(ev.sanitize_name(enemy.get("battlerName") or "") or "-")
    fields.append(";".join(actions) if actions else "-")
    fields.append(";".join(drops) if drops else "-")
    fields.append(ev.ascii_text(enemy.get("name") or ""))
    return "\t".join(fields)


def troop_line(troop):
    members = []
    for mem in troop.get("members") or []:
        members.append("%d:%d:%d:%d" % (
            int(mem.get("enemyId") or 0),
            int(mem.get("x") or 0),
            int(mem.get("y") or 0),
            1 if mem.get("hidden") else 0,
        ))
    return "%d\t%s\t%s" % (
        int(troop.get("id") or 0),
        ";".join(members) if members else "-",
        ev.ascii_text(troop.get("name") or ""),
    )


def state_line(state):
    fields = [
        str(int(state.get("id") or 0)),
        str(int(state.get("restriction") or 0)),
        str(int(state.get("autoRemovalTiming") or 0)),
        str(int(state.get("minTurns") or 0)),
        str(int(state.get("maxTurns") or 0)),
        "1" if state.get("removeAtBattleEnd") else "0",
        "1" if state.get("removeByDamage") else "0",
        str(int(state.get("chanceByDamage") or 0)),
        str(int(state.get("priority") or 0)),
        str(slip_percent(state)),
        ev.dash(state.get("message1") or ""),
        ev.dash(state.get("message2") or ""),
        ev.ascii_text(state.get("name") or ""),
    ]
    return "\t".join(fields)


def slip_percent(state):
    """MV trait 22 / dataId 7 is HP slip damage; stored as percent."""
    if "slipDamage" in state:
        return 1 if state.get("slipDamage") else 0
    total = 0.0
    for trait in state.get("traits") or []:
        if int(trait.get("code") or 0) == 22 and int(trait.get("dataId") or 0) == 7:
            total += float(trait.get("value") or 0)
    return int(round(total * 100.0))


def equip_line(kind, obj):
    params = list(obj.get("params") or []) + [0] * 8
    etype = int(obj.get("etypeId") or (1 if kind == 1 else 2))
    fields = [str(kind), str(int(obj.get("id") or 0))]
    fields.extend(str(int(params[i])) for i in range(8))
    fields.append(str(etype))
    fields.append(ev.ascii_text(obj.get("name") or ""))
    return "\t".join(fields)


def actor_battle_line(actor, classes):
    equips = list(actor.get("equips") or []) + [0] * 5
    class_id = int(actor.get("classId") or 0)
    klass = classes[class_id] if 0 <= class_id < len(classes) and classes[class_id] else {}
    learns = []
    for learn in klass.get("learnings") or []:
        learns.append("%d:%d" % (int(learn.get("level") or 0), int(learn.get("skillId") or 0)))
    return "%d\t%s\t%s\t%s" % (
        int(actor.get("id") or 0),
        ":".join(str(int(equips[i])) for i in range(5)),
        ";".join(learns) if learns else "-",
        ev.ascii_text(actor.get("name") or ""),
    )


def terms_text(system):
    messages = ((system.get("terms") or {}).get("messages") or {})
    lines = []
    for key in sorted(messages):
        lines.append("%s\t%s" % (key, ev.ascii_text(messages[key] or "")))
    basic = (system.get("terms") or {}).get("basic") or []
    hp = basic[2] if len(basic) > 2 else "HP"
    mp = basic[4] if len(basic) > 4 else "MP"
    lines.append("termHp\t%s" % ev.ascii_text(hp))
    lines.append("termMp\t%s" % ev.ascii_text(mp))
    return "\n".join(lines) + "\n"


def convert_named_images(layout, folder, names, out_sub, fmt, store_original_size):
    rows = []
    os.makedirs(out_sub, exist_ok=True)
    for name in names:
        safe = ev.sanitize_name(name)
        if not safe:
            continue
        img = None
        if layout["img_dir"]:
            img = ev.load_image(layout["img_dir"], folder, name, layout["key"])
        if img is None:
            rows.append((safe, 0, 0))
            continue
        ow, oh = img.size
        scaled = ev.scale_image(img, 0.5)
        ev.convert_image_to_t3x(scaled, os.path.join(out_sub, safe + ".t3x"), fmt)
        if store_original_size:
            rows.append((safe, ow, oh))
        else:
            sw, sh = scaled.size
            rows.append((safe, sw, sh))
    ev.write_text(
        os.path.join(out_sub, "index.txt"),
        "".join("%s %d %d\n" % row for row in rows),
    )


def build_battle(game, out_dir):
    layout = ev.resolve_game(game)
    data_dir = layout["data_dir"]
    battle_dir = os.path.join(out_dir, "battle")
    os.makedirs(battle_dir, exist_ok=True)
    os.makedirs(os.path.join(battle_dir, "battlebacks"), exist_ok=True)
    os.makedirs(os.path.join(battle_dir, "battlers"), exist_ok=True)

    system = layout["system"]
    enemies = ev.jload(os.path.join(data_dir, "Enemies.json"))
    troops = ev.jload(os.path.join(data_dir, "Troops.json"))
    skills = ev.jload(os.path.join(data_dir, "Skills.json"))
    items = ev.jload(os.path.join(data_dir, "Items.json"))
    states = ev.jload(os.path.join(data_dir, "States.json"))
    weapons = ev.jload(os.path.join(data_dir, "Weapons.json"))
    armors = ev.jload(os.path.join(data_dir, "Armors.json"))
    actors = ev.jload(os.path.join(data_dir, "Actors.json"))
    classes = ev.jload(os.path.join(data_dir, "Classes.json"))

    ev.write_text(
        os.path.join(battle_dir, "enemies.txt"),
        "".join(enemy_line(e) + "\n" for e in enemies if e),
    )
    ev.write_text(
        os.path.join(battle_dir, "troops.txt"),
        "".join(troop_line(t) + "\n" for t in troops if t),
    )
    ev.write_text(
        os.path.join(battle_dir, "skills.txt"),
        "".join(action_line(s, "skill") + "\n" for s in skills if s),
    )
    ev.write_text(
        os.path.join(battle_dir, "useitems.txt"),
        "".join(action_line(i, "item") + "\n" for i in items if i),
    )
    ev.write_text(
        os.path.join(battle_dir, "states.txt"),
        "".join(state_line(s) + "\n" for s in states if s),
    )
    equip_lines = [equip_line(1, w) for w in weapons if w]
    equip_lines.extend(equip_line(2, a) for a in armors if a)
    ev.write_text(os.path.join(battle_dir, "equips.txt"), "\n".join(equip_lines) + "\n")
    ev.write_text(
        os.path.join(battle_dir, "actors.txt"),
        "".join(actor_battle_line(a, classes) + "\n" for a in actors if a),
    )
    ev.write_text(os.path.join(battle_dir, "terms.txt"), terms_text(system))
    ev.compile_troop_events(troops, os.path.join(battle_dir, "troop_events.bin"))

    # Per-map battle backgrounds. Folders come from build_world.py.
    back_names = []
    seen = set()

    def add_back(name):
        if name and name not in seen:
            seen.add(name)
            back_names.append(name)

    add_back(system.get("battleback1Name") or "")
    add_back(system.get("battleback2Name") or "")

    maps_root = os.path.join(out_dir, "maps")
    for map_id in ev.map_ids(data_dir):
        path = os.path.join(data_dir, "Map%03d.json" % map_id)
        if not os.path.isfile(path):
            continue
        md = ev.jload(path)
        if md.get("specifyBattleback"):
            b1 = md.get("battleback1Name") or ""
            b2 = md.get("battleback2Name") or ""
        else:
            b1 = system.get("battleback1Name") or ""
            b2 = system.get("battleback2Name") or ""
        add_back(md.get("battleback1Name") or "")
        add_back(md.get("battleback2Name") or "")
        folder = os.path.join(maps_root, "Map%03d" % map_id)
        os.makedirs(folder, exist_ok=True)
        ev.write_text(
            os.path.join(folder, "battleback.txt"),
            "%s\t%s\n" % (b1 if b1 else "-", b2 if b2 else "-"),
        )

    battler_names = []
    seen_b = set()
    for enemy in enemies:
        if not enemy:
            continue
        name = enemy.get("battlerName") or ""
        if name and name not in seen_b:
            seen_b.add(name)
            battler_names.append(name)

    if not layout["img_dir"]:
        print("WARNING: img/ folder not found; writing battle tables without textures")

    convert_named_images(
        layout, "battlebacks1", back_names,
        os.path.join(battle_dir, "battlebacks"), "rgba4444", True,
    )
    # MV also stores battlebacks in battlebacks2; try that folder if needed.
    # convert_named_images already wrote index; fill missing from battlebacks2.
    missing = []
    index_path = os.path.join(battle_dir, "battlebacks", "index.txt")
    rows = []
    if os.path.isfile(index_path):
        with open(index_path, encoding="utf-8") as fh:
            for line in fh:
                parts = line.split()
                if len(parts) >= 3:
                    rows.append([parts[0], int(parts[1]), int(parts[2])])
    if layout["img_dir"]:
        new_rows = []
        for name, w, h in rows:
            if w == 0 and h == 0:
                img = ev.load_image(layout["img_dir"], "battlebacks2", name, layout["key"])
                if img is not None:
                    ow, oh = img.size
                    scaled = ev.scale_image(img, 0.5)
                    ev.convert_image_to_t3x(
                        scaled,
                        os.path.join(battle_dir, "battlebacks", name + ".t3x"),
                        "rgba4444",
                    )
                    new_rows.append((name, ow, oh))
                    continue
            new_rows.append((name, w, h))
        ev.write_text(
            os.path.join(battle_dir, "battlebacks", "index.txt"),
            "".join("%s %d %d\n" % row for row in new_rows),
        )

    convert_named_images(
        layout, "sv_enemies", battler_names,
        os.path.join(battle_dir, "battlers"), "rgba4444", True,
    )
    # Front-view battlers live in img/enemies when sv_enemies is absent.
    if layout["img_dir"]:
        battler_index = os.path.join(battle_dir, "battlers", "index.txt")
        rows = []
        with open(battler_index, encoding="utf-8") as fh:
            for line in fh:
                parts = line.split()
                if len(parts) >= 3:
                    rows.append([parts[0], int(parts[1]), int(parts[2])])
        new_rows = []
        for name, w, h in rows:
            if w == 0 and h == 0:
                img = ev.load_image(layout["img_dir"], "enemies", name, layout["key"])
                if img is not None:
                    ow, oh = img.size
                    scaled = ev.scale_image(img, 0.5)
                    ev.convert_image_to_t3x(
                        scaled,
                        os.path.join(battle_dir, "battlers", name + ".t3x"),
                        "rgba4444",
                    )
                    new_rows.append((name, ow, oh))
                    continue
            new_rows.append((name, w, h))
        ev.write_text(battler_index, "".join("%s %d %d\n" % row for row in new_rows))

    print("BATTLE BUILD COMPLETE")
    print("Output:", battle_dir)
    return 0


def main(argv=None):
    argv = sys.argv[1:] if argv is None else argv
    if len(argv) != 2:
        print('Usage: python build_battle.py "GAME" out')
        return 1
    try:
        return build_battle(argv[0], argv[1])
    except (FileNotFoundError, RuntimeError, OSError, ValueError) as err:
        print("ERROR:", err, file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
