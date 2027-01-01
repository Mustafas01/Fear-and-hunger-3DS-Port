#!/usr/bin/env python3
"""Export tilesets used by RPG Maker MV Change Tileset (event code 282).

Writes these files under <out>/tilesets/:

  swaps.txt
    <mapId><TAB><tilesetId>[;<tilesetId>...]
    *<TAB><tilesetId>[;<tilesetId>...]
    UTF-8, LF line endings, no header. IDs are decimal without padding.
    Map rows are sorted by map ID; tileset IDs are unique and sorted.
    Each map row contains only direct code 282 commands from that map.
    The final * row contains code 282 targets from common events and troop
    events, which can affect any map. Rows without targets are omitted.

  tileset_<id>.bin
    Exactly 8192 little-endian uint16 values (16384 bytes), no header.
    Index = MV tile ID. Same layout as maps/MapNNN/flags.bin.
    Short MV flag arrays are padded with zero; extra entries are dropped.

  tileset_<id>_sheets.txt
    Nine UTF-8 LF-terminated lines, in the same order as maps/MapNNN/sheets.txt:
    A5, B, C, D, E, A2, A4, A1, A3 (engine slots 0..8).
    Each line is an image basename without extension, or "-" for an empty slot.

  <imageName>.t3x
    Shared rgba5551 texture, converted with build_events.convert_image_to_t3x
    (tex3ds when present, otherwise the built-in writer). Images are at half
    size and padded to power-of-two dimensions. Each distinct image is
    converted once. Existing shared textures from build_world.py are reused
    when Pillow or the source image is absent.

Only tilesets targeted by code 282 are exported. The original map tileset
remains in maps/MapNNN/. If the whole img/tilesets directory is absent, flags
and metadata are still written and a warning reports unavailable textures.
Individual missing images are errors unless a converted texture already exists.

Usage:
  python export_tilesets.py "path/to/game/www/data" out
  python export_tilesets.py "path/to/game/data" out --www-dir "path/to/game"
"""
import argparse
import json
import os
import re
import subprocess
import sys

import tileset_convert

MAP_RE = re.compile(r"^Map\d{3}\.json$")
GENERATED_RE = re.compile(r"^tileset_\d+(?:\.bin|_sheets\.txt)$")


def jload(path):
    with open(path, encoding="utf-8-sig") as f:
        return json.load(f)


def optional_list(path):
    if not os.path.isfile(path):
        return []
    value = jload(path) or []
    if not isinstance(value, list):
        raise ValueError(os.path.basename(path) + " must be a JSON array")
    return value


def add_targets(commands, targets, location):
    for command in commands or []:
        if not isinstance(command, dict) or command.get("code") != 282:
            continue
        params = command.get("parameters")
        if (not isinstance(params, list) or not params
                or type(params[0]) is not int or not 0 < params[0] <= 65535):
            raise ValueError("invalid Change Tileset parameter in " + location)
        targets.add(params[0])


def collect(data_dir):
    """Return map swaps, global swaps, and target tilesets by ID."""
    maps = {}
    global_targets = set()
    for name in sorted(os.listdir(data_dir)):
        if not MAP_RE.fullmatch(name):
            continue
        mp = jload(os.path.join(data_dir, name))
        if not mp:
            continue
        targets = set()
        for event in mp.get("events") or []:
            if not event:
                continue
            for page in event.get("pages") or []:
                if page:
                    add_targets(page.get("list"), targets, name)
        if targets:
            maps[int(name[3:6])] = sorted(targets)

    for common in optional_list(os.path.join(data_dir, "CommonEvents.json")):
        if common:
            add_targets(common.get("list"), global_targets, "CommonEvents.json")
    for troop in optional_list(os.path.join(data_dir, "Troops.json")):
        if troop:
            for page in troop.get("pages") or []:
                if page:
                    add_targets(page.get("list"), global_targets, "Troops.json")

    ids = set(global_targets)
    for targets in maps.values():
        ids.update(targets)
    tilesets = {}
    if ids:
        raw = jload(os.path.join(data_dir, "Tilesets.json"))
        if not isinstance(raw, list):
            raise ValueError("Tilesets.json must be a JSON array")
        for tid in sorted(ids):
            if tid >= len(raw) or not raw[tid]:
                raise ValueError("Change Tileset refers to missing tileset %d" % tid)
            tilesets[tid] = raw[tid]
    return maps, sorted(global_targets), tilesets


def default_www(data_dir):
    return os.path.dirname(os.path.abspath(data_dir))


def source_image(www, name):
    base = os.path.join(www, "img", "tilesets", name)
    for ext in (".rpgmvp", ".png"):
        if os.path.isfile(base + ext):
            return base + ext
    return None


def image_names(sheets):
    names = set()
    folded = {}
    for entries in sheets.values():
        for name in entries:
            if name == "-":
                continue
            previous = folded.setdefault(name.casefold(), name)
            if previous != name:
                raise ValueError("tileset image names collide on a case-insensitive SD card: "
                                 + repr(previous) + ", " + repr(name))
            names.add(name)
    return sorted(names)


def expected_files(data_dir, www=None):
    www = www or default_www(data_dir)
    _, _, tilesets = collect(data_dir)
    files = [os.path.join("tilesets", "swaps.txt")]
    sheets = {}
    for tid, ts in tilesets.items():
        files.append(os.path.join("tilesets", "tileset_%d.bin" % tid))
        files.append(os.path.join("tilesets", "tileset_%d_sheets.txt" % tid))
        sheets[tid] = tileset_convert.world_sheet_names(ts)
    if os.path.isdir(os.path.join(www, "img", "tilesets")):
        for name in image_names(sheets):
            files.append(os.path.join("tilesets", name + ".t3x"))
    return files


def conversion_tools():
    try:
        import PIL  # noqa: F401
    except ImportError:
        return None, "Pillow"
    # build_events uses tex3ds when available and otherwise writes .t3x itself.
    return "build_events", None


def export_tilesets(data_dir, out_dir, www=None):
    www = www or default_www(data_dir)
    maps, global_targets, tilesets = collect(data_dir)
    dest = os.path.join(out_dir, "tilesets")
    sheets = {}
    packed = {}
    for tid, ts in tilesets.items():
        sheets[tid] = tileset_convert.world_sheet_names(ts)
        flags = tileset_convert.tileset_flags(ts)
        if any(type(v) is not int or not 0 <= v <= 65535 for v in flags):
            raise ValueError("tileset %d has a flag outside uint16 range" % tid)
        packed[tid] = tileset_convert.pack_flags(flags)

    names = image_names(sheets)
    have_images = os.path.isdir(os.path.join(www, "img", "tilesets"))
    tex, missing_tool = conversion_tools() if have_images and names else (None, None)
    convert = []
    reused = 0
    unavailable = 0
    for name in names:
        src = source_image(www, name)
        existing = os.path.join(dest, name + ".t3x")
        has_existing = os.path.isfile(existing) and os.path.getsize(existing) > 0
        if src and tex:
            convert.append(name)
        elif has_existing:
            reused += 1
        elif not have_images:
            unavailable += 1
        elif not src:
            raise FileNotFoundError("missing tileset image: " +
                                    os.path.join(www, "img", "tilesets", name + ".png"))
        else:
            raise RuntimeError("converting tileset images requires " + str(missing_tool))

    os.makedirs(dest, exist_ok=True)
    key = None
    for name in convert:
        import build_events as ev
        if key is None:
            key = b""
            if source_image(www, name).endswith(".rpgmvp"):
                system = jload(os.path.join(data_dir, "System.json"))
                key = bytes.fromhex(system.get("encryptionKey", ""))
        img = ev.load_image(os.path.join(www, "img"), "tilesets", name, key)
        if img is None:
            raise FileNotFoundError("missing tileset image: " +
                                    os.path.join(www, "img", "tilesets", name + ".png"))
        texture = os.path.join(dest, name + ".t3x")
        ev.convert_image_to_t3x(ev.scale_image(img, 0.5), texture, "rgba5551")
        if not os.path.isfile(texture) or os.path.getsize(texture) == 0:
            raise RuntimeError("failed to write texture: " + name)

    for tid in tilesets:
        with open(os.path.join(dest, "tileset_%d.bin" % tid), "wb") as f:
            f.write(packed[tid])
        with open(os.path.join(dest, "tileset_%d_sheets.txt" % tid), "w",
                  encoding="utf-8", newline="\n") as f:
            f.write("".join(name + "\n" for name in sheets[tid]))

    with open(os.path.join(dest, "swaps.txt"), "w", encoding="utf-8", newline="\n") as f:
        for mid in sorted(maps):
            f.write("%d\t%s\n" % (mid, ";".join(str(t) for t in maps[mid])))
        if global_targets:
            f.write("*\t%s\n" % ";".join(str(t) for t in global_targets))

    keep = set()
    for tid in tilesets:
        keep.add("tileset_%d.bin" % tid)
        keep.add("tileset_%d_sheets.txt" % tid)
    for name in os.listdir(dest):
        path = os.path.join(dest, name)
        if GENERATED_RE.fullmatch(name) and name not in keep and os.path.isfile(path):
            os.remove(path)

    if unavailable:
        print("WARNING: img/tilesets is absent; %d tileset texture(s) unavailable. "
              "Flags and metadata were written; copy the required textures before playing."
              % unavailable, file=sys.stderr)
    print("wrote tilesets: %d maps with swaps, %d tilesets exported "
          "(%d textures converted, %d reused)" %
          (len(maps), len(tilesets), len(convert), reused))
    return dest


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("data", help="game data folder")
    parser.add_argument("out", help="output root folder")
    parser.add_argument("--www-dir", help="folder containing img/ (default: parent of data)")
    args = parser.parse_args(argv)
    try:
        export_tilesets(args.data, args.out, args.www_dir)
    except (OSError, ValueError, RuntimeError, subprocess.CalledProcessError) as err:
        print("ERROR:", err, file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
