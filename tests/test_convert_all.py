#!/usr/bin/env python3
"""Synthetic tests for convert_all.py. No real game assets."""
import json
import os
import subprocess
import sys
import tempfile
import unittest

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
sys.path.insert(0, ROOT)

import convert_all  # noqa: E402


def write_json(path, value):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8") as f:
        json.dump(value, f)


def write_text(path, text):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8") as f:
        f.write(text)


def make_game(root, layout="www"):
    """Build a tiny fake RPG Maker MV tree under root."""
    if layout == "www":
        www = os.path.join(root, "www")
    elif layout == "data":
        www = root
    else:
        raise ValueError(layout)
    data = os.path.join(www, "data")
    os.makedirs(data, exist_ok=True)
    os.makedirs(os.path.join(www, "audio"), exist_ok=True)
    os.makedirs(os.path.join(www, "js"), exist_ok=True)

    write_json(os.path.join(data, "CommonEvents.json"), [
        None,
        {
            "id": 1,
            "trigger": 0,
            "switchId": 1,
            "list": [{"code": 0, "indent": 0, "parameters": []}],
        },
    ])
    write_json(os.path.join(data, "States.json"), [
        None,
        {"id": 1, "traits": [{"code": 14, "dataId": 2, "value": 1}]},
    ])
    write_json(os.path.join(data, "Enemies.json"), [
        None,
        {"id": 1, "traits": [{"code": 14, "dataId": 2, "value": 1}]},
    ])
    write_json(os.path.join(data, "Classes.json"), [
        None,
        {"id": 1, "traits": [{"code": 51, "dataId": 1, "value": 0}]},
    ])
    write_json(os.path.join(data, "Actors.json"), [
        None,
        {"id": 1, "classId": 1},
    ])
    write_json(os.path.join(data, "Weapons.json"), [
        None,
        {"id": 1, "wtypeId": 1, "etypeId": 1, "traits": []},
    ])
    write_json(os.path.join(data, "Armors.json"), [
        None,
        {"id": 1, "atypeId": 1, "etypeId": 2, "traits": []},
    ])
    write_json(os.path.join(data, "Map001.json"), {
        "width": 2,
        "height": 2,
        "autoplayBgm": False,
        "autoplayBgs": False,
        "bgm": {"name": "", "volume": 90, "pitch": 100, "pan": 0},
        "bgs": {"name": "", "volume": 90, "pitch": 100, "pan": 0},
        "events": [
            None,
            {"id": 1, "x": 1, "y": 1, "note": "Light 80 #fff", "pages": []},
        ],
    })
    write_json(os.path.join(data, "System.json"), {
        "encryptionKey": "00" * 16,
        "titleBgm": {"name": "", "volume": 90, "pitch": 100, "pan": 0},
        "battleBgm": {"name": "", "volume": 90, "pitch": 100, "pan": 0},
        "victoryMe": {"name": "", "volume": 90, "pitch": 100, "pan": 0},
        "defeatMe": {"name": "", "volume": 90, "pitch": 100, "pan": 0},
        "gameoverMe": {"name": "", "volume": 90, "pitch": 100, "pan": 0},
        "sounds": [],
    })
    write_json(os.path.join(data, "Animations.json"), [
        None,
        {
            "id": 1,
            "name": "TestAnim",
            "frames": [{}, {}],
            "timings": [
                {
                    "frame": 0,
                    "flashScope": 1,
                    "flashColor": [255, 255, 255, 170],
                    "flashDuration": 6,
                    "se": {"name": "TestSeA", "volume": 90, "pitch": 100, "pan": 0},
                }
            ],
        },
        {
            "id": 2,
            "frames": [{}],
        },
    ])
    write_text(
        os.path.join(www, "js", "plugins.js"),
        'var $plugins = [{"name":"TerraxLighting","status":true,'
        '"parameters":{"Player radius":"240","Kill Switch":"B"}}];\n',
    )
    return data


class ConvertAllTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.game = os.path.join(self.tmp.name, "game")
        self.out = os.path.join(self.tmp.name, "out")
        os.makedirs(self.game)

    def tearDown(self):
        self.tmp.cleanup()

    def run_cli(self, *extra):
        cmd = [sys.executable, os.path.join(ROOT, "convert_all.py"), self.game, self.out]
        cmd.extend(extra)
        return subprocess.run(cmd, cwd=ROOT, capture_output=True, text=True)

    def test_detects_www_data_and_writes_sidecars(self):
        make_game(self.game, "www")
        result = self.run_cli()
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertTrue(os.path.isfile(os.path.join(self.out, "common_compiled.bin")))
        self.assertTrue(os.path.isfile(os.path.join(self.out, "common_index.bin")))
        self.assertTrue(os.path.isfile(os.path.join(self.out, "battle", "state_traits.txt")))
        self.assertTrue(os.path.isfile(os.path.join(self.out, "battle", "enemy_traits.txt")))
        self.assertTrue(os.path.isfile(os.path.join(self.out, "battle", "class_equips.txt")))
        self.assertTrue(os.path.isfile(os.path.join(self.out, "battle", "equip_meta.txt")))
        self.assertTrue(os.path.isfile(os.path.join(self.out, "battle", "actor_class.txt")))
        self.assertTrue(os.path.isfile(os.path.join(self.out, "battle", "animations.txt")))
        self.assertTrue(os.path.isfile(os.path.join(self.out, "audio", "system.txt")))
        lights = os.path.join(self.out, "maps", "Map001", "lights.txt")
        self.assertTrue(os.path.isfile(lights))
        with open(lights, encoding="utf-8") as f:
            body = f.read()
        self.assertIn("player 240\n", body)
        self.assertIn("kill B\n", body)
        with open(os.path.join(self.out, "battle", "animations.txt"), encoding="utf-8") as f:
            anims = f.read()
        self.assertIn("A\t1\t2\t1\n", anims)
        self.assertIn("TestSeA", anims)
        self.assertNotIn("TestAnim", anims)

    def test_detects_data_layout(self):
        make_game(self.game, "data")
        data_dir, www_dir, audio_root, plugins = convert_all.resolve_layout(self.game)
        self.assertEqual(data_dir, os.path.join(self.game, "data"))
        self.assertEqual(www_dir, self.game)
        self.assertEqual(audio_root, self.game)
        self.assertTrue(plugins and plugins.endswith(os.path.join("js", "plugins.js")))
        result = self.run_cli("--skip-audio")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertTrue(os.path.isfile(os.path.join(self.out, "battle", "animations.txt")))
        self.assertFalse(os.path.isfile(os.path.join(self.out, "audio", "system.txt")))

    def test_skip_audio_does_not_require_system_txt(self):
        make_game(self.game, "www")
        result = self.run_cli("--skip-audio")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("export_audio.py skipped", result.stdout)
        self.assertFalse(os.path.isfile(os.path.join(self.out, "audio", "system.txt")))
        self.assertTrue(os.path.isfile(os.path.join(self.out, "common_index.bin")))

    def test_check_only_verifies_without_exporting(self):
        make_game(self.game, "www")
        first = self.run_cli("--skip-audio")
        self.assertEqual(first.returncode, 0, first.stdout + first.stderr)
        marker = os.path.join(self.out, "battle", "animations.txt")
        with open(marker, encoding="utf-8") as f:
            before = f.read()
        os.remove(os.path.join(self.game, "www", "data", "Animations.json"))
        checked = self.run_cli("--skip-audio", "--check-only")
        self.assertEqual(checked.returncode, 0, checked.stdout + checked.stderr)
        self.assertNotIn("== export_common.py ==", checked.stdout)
        with open(marker, encoding="utf-8") as f:
            after = f.read()
        self.assertEqual(before, after)

    def test_check_only_reports_missing_files(self):
        make_game(self.game, "www")
        os.makedirs(self.out, exist_ok=True)
        result = self.run_cli("--skip-audio", "--check-only")
        self.assertNotEqual(result.returncode, 0)
        combined = result.stdout + result.stderr
        self.assertIn("MISSING  common_compiled.bin", combined)
        self.assertIn("MISSING  battle/animations.txt", combined)
        self.assertIn("MISSING  maps/Map001/lights.txt", combined)

    def test_missing_game_data_fails(self):
        result = self.run_cli("--skip-audio")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("could not find www/data or data", result.stderr)

    def test_exporter_failure_is_nonzero(self):
        make_game(self.game, "www")
        os.remove(os.path.join(self.game, "www", "data", "CommonEvents.json"))
        result = self.run_cli("--skip-audio")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("export_common.py failed", result.stderr)


if __name__ == "__main__":
    unittest.main()
