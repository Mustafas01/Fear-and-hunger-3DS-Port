#!/usr/bin/env python3
"""Convert maps, tilesets, events, sprites, actors and the start position.

Reads YOUR copy of Fear & Hunger (Steam install, www folder, or data dir)
and writes the world files the 3DS engine loads from sdmc:/3ds/fearmap/.

  python build_world.py "GAME" out

Requires Pillow for images. Uses tex3ds when it is on PATH; otherwise a
built-in .t3x writer. Run this before build_battle.py.
"""
from __future__ import print_function

import os
import struct
import sys

import build_events as ev


def name_table(rows):
    lines = []
    for row in rows:
        if not row:
            lines.append("")
        else:
            lines.append(ev.ascii_text(row.get("name") or ""))
    return "\n".join(lines) + "\n"


def write_actors_bin(actors, classes, path):
    count = len(actors)
    with open(path, "wb") as fh:
        fh.write(struct.pack("<H", count))
        for actor in actors:
            if not actor:
                fh.write(struct.pack("<HHH", 0, 1, 99))
                fh.write(struct.pack("<100i", *([0] * 100)))
                fh.write(struct.pack("<800i", *([0] * 800)))
                continue
            class_id = int(actor.get("classId") or 0)
            init_level = int(actor.get("initialLevel") or 1)
            max_level = int(actor.get("maxLevel") or 99)
            klass = classes[class_id] if 0 <= class_id < len(classes) and classes[class_id] else None
            exp_params = (klass or {}).get("expParams") or [30, 20, 30, 30]
            params = (klass or {}).get("params") or [[0] * 100 for _ in range(8)]
            exp = [ev.mv_exp_for_level(lv, exp_params) for lv in range(100)]
            flat = []
            for p in range(8):
                row = list(params[p]) if p < len(params) else []
                row = (row + [0] * 100)[:100]
                flat.extend(int(v) for v in row)
            fh.write(struct.pack("<HHH", class_id, init_level, max_level))
            fh.write(struct.pack("<100i", *exp))
            fh.write(struct.pack("<800i", *flat))


def convert_tileset_sheet(layout, name, out_dir, converted):
    if not name or name in converted:
        return name in converted
    if not ev.image_exists(layout["img_dir"], "tilesets", name):
        return False
    img = ev.load_image(layout["img_dir"], "tilesets", name, layout["key"])
    if img is None:
        return False
    scaled = ev.scale_image(img, 0.5)
    ev.convert_image_to_t3x(
        scaled,
        os.path.join(out_dir, "tilesets", ev.sanitize_name(name) + ".t3x"),
        "rgba5551",
    )
    converted.add(name)
    return True


def convert_character(layout, raw_name, out_dir, index_rows, converted):
    safe = ev.sanitize_name(raw_name)
    if not safe or safe in converted:
        return
    img = ev.load_image(layout["img_dir"], "characters", raw_name, layout["key"])
    if img is None:
        return
    ow, oh = img.size
    scaled = ev.scale_image(img, 0.5)
    sw, sh = scaled.size
    prefix = ""
    for ch in raw_name:
        if ch in "!$":
            prefix += ch
        else:
            break
    single = 1 if "$" in prefix else 0
    obj = 1 if "!" in prefix else 0
    ev.convert_image_to_t3x(
        scaled,
        os.path.join(out_dir, "characters", safe + ".t3x"),
        "rgba4444",
    )
    index_rows.append((safe, sw, sh, single, obj))
    converted.add(safe)
    return ow, oh


def collect_character_names(layout):
    names = []
    seen = set()

    def add(name):
        if name and name not in seen:
            seen.add(name)
            names.append(name)

    data_dir = layout["data_dir"]
    actors = ev.jload(os.path.join(data_dir, "Actors.json"))
    for actor in actors:
        if actor:
            add(actor.get("characterName") or "")
    system = layout["system"]
    for key in ("boat", "ship", "airship"):
        add((system.get(key) or {}).get("characterName") or "")

    def walk(obj):
        if isinstance(obj, dict):
            if obj.get("characterName"):
                add(obj.get("characterName"))
            if obj.get("code") == 322:
                params = obj.get("parameters") or []
                if len(params) > 1 and isinstance(params[1], str):
                    add(params[1])
            for value in obj.values():
                walk(value)
        elif isinstance(obj, list):
            for value in obj:
                walk(value)

    for fname in os.listdir(data_dir):
        if fname.endswith(".json"):
            walk(ev.jload(os.path.join(data_dir, fname)))

    if layout["img_dir"]:
        for stem in ev.list_image_names(layout["img_dir"], "characters"):
            add(stem)
    return names


def build_world(game, out_dir):
    layout = ev.resolve_game(game)
    data_dir = layout["data_dir"]
    os.makedirs(out_dir, exist_ok=True)
    os.makedirs(os.path.join(out_dir, "maps"), exist_ok=True)
    os.makedirs(os.path.join(out_dir, "tilesets"), exist_ok=True)
    os.makedirs(os.path.join(out_dir, "characters"), exist_ok=True)

    system = layout["system"]
    tilesets = ev.jload(os.path.join(data_dir, "Tilesets.json"))
    actors = ev.jload(os.path.join(data_dir, "Actors.json"))
    classes = ev.jload(os.path.join(data_dir, "Classes.json"))
    items = ev.jload(os.path.join(data_dir, "Items.json"))
    weapons = ev.jload(os.path.join(data_dir, "Weapons.json"))
    armors = ev.jload(os.path.join(data_dir, "Armors.json"))

    converted_sheets = set()
    images_ok = bool(layout["img_dir"])
    if not images_ok:
        print("WARNING: img/ folder not found; writing map data without textures")

    for map_id in ev.map_ids(data_dir):
        path = os.path.join(data_dir, "Map%03d.json" % map_id)
        if not os.path.isfile(path):
            continue
        md = ev.jload(path)
        folder = os.path.join(out_dir, "maps", "Map%03d" % map_id)
        os.makedirs(folder, exist_ok=True)

        width, height = int(md["width"]), int(md["height"])
        data = md.get("data") or []
        need = width * height * 4
        tiles = list(data[:need]) + [0] * max(0, need - len(data))
        with open(os.path.join(folder, "map.bin"), "wb") as fh:
            fh.write(struct.pack("<HH", width, height))
            fh.write(struct.pack("<%dH" % need, *[int(v) & 0xFFFF for v in tiles]))

        ts_id = int(md.get("tilesetId") or 0)
        tileset = tilesets[ts_id] if 0 <= ts_id < len(tilesets) and tilesets[ts_id] else {}
        flags = (list(tileset.get("flags") or []) + [0] * 8192)[:8192]
        with open(os.path.join(folder, "flags.bin"), "wb") as fh:
            fh.write(struct.pack("<8192H", *[int(v) & 0xFFFF for v in flags]))

        ev.compile_map_events(md, map_id, os.path.join(folder, "events_compiled.bin"))

        names = list(tileset.get("tilesetNames") or [])
        while len(names) < 9:
            names.append("")
        sheet_lines = []
        tileset_dir_present = bool(
            layout["img_dir"] and os.path.isdir(os.path.join(layout["img_dir"], "tilesets"))
        )
        for idx in ev.SHEET_ORDER:
            sheet = names[idx] or ""
            if not sheet:
                sheet_lines.append("-")
                continue
            if tileset_dir_present:
                if convert_tileset_sheet(layout, sheet, out_dir, converted_sheets):
                    sheet_lines.append(sheet)
                else:
                    sheet_lines.append("-")
            else:
                sheet_lines.append(sheet)
        ev.write_text(os.path.join(folder, "sheets.txt"), "\n".join(sheet_lines) + "\n")
        print("map %03d %dx%d events compiled" % (map_id, width, height))

    ev.write_text(os.path.join(out_dir, "actors.txt"), name_table(actors))
    ev.write_text(os.path.join(out_dir, "items.txt"), name_table(items))
    ev.write_text(os.path.join(out_dir, "weapons.txt"), name_table(weapons))
    ev.write_text(os.path.join(out_dir, "armors.txt"), name_table(armors))

    party = system.get("partyMembers") or [1]
    ev.write_text(os.path.join(out_dir, "party.txt"), "\n".join(str(int(i)) for i in party) + "\n")

    char_lines = []
    for actor in actors:
        if not actor:
            continue
        sheet = ev.sanitize_name(actor.get("characterName") or "") or "-"
        char_lines.append("%d %s %d" % (
            int(actor.get("id") or 0),
            sheet,
            int(actor.get("characterIndex") or 0),
        ))
    ev.write_text(os.path.join(out_dir, "actorchars.txt"), "\n".join(char_lines) + "\n")

    write_actors_bin(actors, classes, os.path.join(out_dir, "actors.bin"))

    start_map = int(system.get("startMapId") or 1)
    start_x = int(system.get("startX") or 0)
    start_y = int(system.get("startY") or 0)
    ev.write_text(os.path.join(out_dir, "start.txt"), "%d %d %d\n" % (start_map, start_x, start_y))

    # Character sheets used by events / actors.
    index_rows = []
    converted_chars = set()
    if images_ok:
        for raw in collect_character_names(layout):
            convert_character(layout, raw, out_dir, index_rows, converted_chars)
        index_rows.sort(key=lambda row: row[0].lower())
        ev.write_text(
            os.path.join(out_dir, "characters", "index.txt"),
            "".join("%s %d %d %d %d\n" % row for row in index_rows),
        )
    else:
        # Names only; sizes need the original images.
        lines = []
        for raw in collect_character_names(layout):
            safe = ev.sanitize_name(raw)
            if not safe:
                continue
            prefix = ""
            for ch in raw:
                if ch in "!$":
                    prefix += ch
                else:
                    break
            single = 1 if "$" in prefix else 0
            obj = 1 if "!" in prefix else 0
            lines.append("%s 0 0 %d %d\n" % (safe, single, obj))
        lines.sort(key=lambda row: row.split()[0].lower())
        ev.write_text(os.path.join(out_dir, "characters", "index.txt"), "".join(lines))

    # player.bin / player.t3x from the first party member.
    leader_id = int(party[0]) if party else 1
    leader = actors[leader_id] if 0 <= leader_id < len(actors) and actors[leader_id] else {}
    cname = leader.get("characterName") or ""
    cidx = int(leader.get("characterIndex") or 0)
    prefix = ""
    for ch in cname:
        if ch in "!$":
            prefix += ch
        else:
            break
    single = 1 if "$" in prefix else 0
    obj = 1 if "!" in prefix else 0
    fw = fh = 0
    if images_ok and cname:
        img = ev.load_image(layout["img_dir"], "characters", cname, layout["key"])
        if img is not None:
            scaled = ev.scale_image(img, 0.5)
            sw, sh = scaled.size
            fw = sw // 3 if single else sw // 12
            fh = sh // 4 if single else sh // 8
            ev.convert_image_to_t3x(scaled, os.path.join(out_dir, "player.t3x"), "rgba4444")
    with open(os.path.join(out_dir, "player.bin"), "wb") as fh_out:
        fh_out.write(struct.pack("<7H", start_x, start_y, cidx, single, obj, fw, fh))

    print("WORLD BUILD COMPLETE")
    print("Output:", out_dir)
    return 0


def main(argv=None):
    argv = sys.argv[1:] if argv is None else argv
    if len(argv) != 2:
        print('Usage: python build_world.py "GAME" out')
        return 1
    try:
        return build_world(argv[0], argv[1])
    except (FileNotFoundError, RuntimeError, OSError, ValueError) as err:
        print("ERROR:", err, file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
