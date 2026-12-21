#!/usr/bin/env python3
"""Convert sidecar data from YOUR copy of the game in one step.

Detects <game>/www/data or <game>/data, then runs the sidecar exporters
in order and checks that the engine files they produce are present.

  export_common.py
  export_traits.py
  export_equips.py
  export_lights.py
  export_animations.py
  export_audio.py          (skipped with --skip-audio)

No dialogue or names are printed. Map, battle, picture and title builders
are separate; this runner only writes the sidecar files those builders
do not produce.

Usage:
  python convert_all.py "path/to/game" out
  python convert_all.py "path/to/game" out --skip-audio
  python convert_all.py "path/to/game" out --check-only
"""
import argparse
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.abspath(__file__))
MAP_RE = re.compile(r"^Map\d{3}\.json$")

SIDECAR_FILES = (
    "common_compiled.bin",
    "common_index.bin",
    os.path.join("battle", "state_traits.txt"),
    os.path.join("battle", "enemy_traits.txt"),
    os.path.join("battle", "class_equips.txt"),
    os.path.join("battle", "equip_meta.txt"),
    os.path.join("battle", "actor_class.txt"),
    os.path.join("battle", "animations.txt"),
)
AUDIO_FILES = (
    os.path.join("audio", "system.txt"),
)


def is_data_dir(path):
    return os.path.isfile(os.path.join(path, "System.json")) or os.path.isfile(
        os.path.join(path, "CommonEvents.json")
    )


def resolve_layout(game):
    """Return data_dir, www_dir, audio_root, plugins_js for a game path."""
    game = os.path.abspath(game)
    data_dir = None
    www_dir = None

    www_data = os.path.join(game, "www", "data")
    nested_data = os.path.join(game, "data")
    if os.path.isdir(www_data) and is_data_dir(www_data):
        data_dir = www_data
        www_dir = os.path.join(game, "www")
    elif os.path.isdir(nested_data) and is_data_dir(nested_data):
        data_dir = nested_data
        www_dir = game
    elif os.path.isdir(game) and is_data_dir(game):
        data_dir = game
        parent = os.path.dirname(game)
        www_dir = parent if os.path.basename(game) == "data" else game
    else:
        raise FileNotFoundError(
            "could not find www/data or data under " + game
        )

    plugins = None
    for candidate in (
        os.path.join(www_dir, "js", "plugins.js"),
        os.path.join(os.path.dirname(data_dir), "js", "plugins.js"),
        os.path.join(game, "www", "js", "plugins.js"),
        os.path.join(game, "js", "plugins.js"),
    ):
        if os.path.isfile(candidate):
            plugins = candidate
            break

    audio_root = game
    if os.path.isdir(os.path.join(game, "www", "audio")):
        audio_root = game
    elif os.path.isdir(os.path.join(game, "audio")):
        audio_root = game
    elif www_dir and os.path.isdir(os.path.join(www_dir, "audio")):
        audio_root = www_dir
    elif os.path.basename(data_dir) == "data":
        parent = os.path.dirname(data_dir)
        if os.path.isdir(os.path.join(parent, "audio")):
            audio_root = parent
        elif os.path.basename(parent) == "www":
            audio_root = os.path.dirname(parent)

    return data_dir, www_dir, audio_root, plugins


def map_ids(data_dir):
    ids = []
    if not os.path.isdir(data_dir):
        return ids
    for name in sorted(os.listdir(data_dir)):
        if MAP_RE.fullmatch(name):
            ids.append(int(name[3:6]))
    return ids


def expected_files(data_dir, skip_audio):
    files = list(SIDECAR_FILES)
    if not skip_audio:
        files.extend(AUDIO_FILES)
    for map_id in map_ids(data_dir):
        files.append(os.path.join("maps", "Map%03d" % map_id, "lights.txt"))
    return files


def verify_output(out_dir, data_dir, skip_audio):
    missing = []
    present = []
    print("== manifest ==")
    for rel in expected_files(data_dir, skip_audio):
        path = os.path.join(out_dir, rel)
        if os.path.isfile(path):
            present.append(rel)
            print("present  " + rel.replace("\\", "/"))
        else:
            missing.append(rel)
            print("MISSING  " + rel.replace("\\", "/"))
    print("present: %d  missing: %d" % (len(present), len(missing)))
    return missing


def run_exporter(script, args):
    cmd = [sys.executable, os.path.join(ROOT, script)] + list(args)
    print("== %s ==" % script)
    result = subprocess.run(cmd, cwd=ROOT)
    if result.returncode != 0:
        raise RuntimeError("%s failed with exit code %d" % (script, result.returncode))


def convert(game, out_dir, skip_audio=False, check_only=False):
    data_dir, _www_dir, audio_root, plugins = resolve_layout(game)
    os.makedirs(out_dir, exist_ok=True)
    battle_dir = os.path.join(out_dir, "battle")

    if not check_only:
        os.makedirs(battle_dir, exist_ok=True)
        run_exporter("export_common.py", [data_dir, out_dir])
        run_exporter("export_traits.py", [data_dir, battle_dir])
        run_exporter("export_equips.py", [data_dir, battle_dir])
        light_args = [data_dir, out_dir]
        if plugins:
            light_args.extend(["--plugins", plugins])
        run_exporter("export_lights.py", light_args)
        run_exporter("export_animations.py", [data_dir, battle_dir])
        if skip_audio:
            print("== export_audio.py skipped ==")
        else:
            run_exporter("export_audio.py", [audio_root, out_dir])

    missing = verify_output(out_dir, data_dir, skip_audio)
    if missing:
        raise RuntimeError("missing %d required file(s)" % len(missing))
    print("CONVERT ALL COMPLETE")
    return 0


def parse_args(argv):
    parser = argparse.ArgumentParser(
        description="Run sidecar exporters for a converted Fear & Hunger data folder.",
    )
    parser.add_argument("game", help="game root, www folder, or data folder")
    parser.add_argument("out", help="output folder (copied later to sdmc:/3ds/fearmap/)")
    parser.add_argument(
        "--skip-audio",
        action="store_true",
        help="do not run export_audio.py or require audio/system.txt",
    )
    parser.add_argument(
        "--check-only",
        action="store_true",
        help="verify an existing output folder without re-exporting",
    )
    return parser.parse_args(argv)


def main(argv=None):
    args = parse_args(sys.argv[1:] if argv is None else argv)
    try:
        convert(args.game, args.out, skip_audio=args.skip_audio, check_only=args.check_only)
    except (FileNotFoundError, RuntimeError, OSError, ValueError) as err:
        print("ERROR:", err, file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
