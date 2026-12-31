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
    write_json(os.path.join(data, "Classes.json"), [
        None,
        {
            "id": 1,
            "traits": [{"code": 51, "dataId": 1, "value": 0}],
            "expParams": [30, 20, 30, 30],
            "params": [[0] * 100 for _ in range(8)],
            "learnings": [],
        },
    ])
    write_json(os.path.join(data, "Skills.json"), [
        None,
        {
            "id": 1,
            "name": "TestSlash",
            "mpCost": 0,
            "tpCost": 0,
            "stypeId": 1,
            "scope": 1,
            "occasion": 1,
            "hitType": 1,
            "successRate": 100,
            "damage": {"type": 1, "elementId": -1, "variance": 20, "critical": False, "formula": "0"},
            "effects": [],
            "message1": "",
        },
    ])
    write_json(os.path.join(data, "Items.json"), [
        None,
        {
            "id": 1,
            "name": "TestTonic",
            "itypeId": 1,
            "consumable": True,
            "scope": 7,
            "occasion": 0,
            "hitType": 0,
            "successRate": 100,
            "damage": {"type": 0, "elementId": 0, "variance": 20, "critical": False, "formula": "0"},
            "effects": [],
            "message1": "",
        },
    ])
    write_json(os.path.join(data, "Weapons.json"), [
        None,
        {"id": 1, "name": "TestBlade", "wtypeId": 1, "etypeId": 1, "traits": [], "params": [0, 0, 1, 0, 0, 0, 0, 0]},
    ])
    write_json(os.path.join(data, "Armors.json"), [
        None,
        {"id": 1, "name": "TestMail", "atypeId": 1, "etypeId": 2, "traits": [], "params": [0] * 8},
    ])
    write_json(os.path.join(data, "Enemies.json"), [
        None,
        {
            "id": 1,
            "name": "TestHead",
            "battlerName": "TestBattler",
            "params": [10, 0, 1, 1, 1, 1, 1, 1],
            "exp": 0,
            "gold": 0,
            "actions": [],
            "dropItems": [],
            "traits": [{"code": 14, "dataId": 2, "value": 1}],
        },
    ])
    write_json(os.path.join(data, "Troops.json"), [
        None,
        {
            "id": 1,
            "name": "TestTroop",
            "members": [{"enemyId": 1, "x": 0, "y": 0, "hidden": False}],
            "pages": [{"conditions": {}, "span": 0, "list": [{"code": 0, "indent": 0, "parameters": []}]}],
        },
    ])
    write_json(os.path.join(data, "Tilesets.json"), [
        None,
        {
            "id": 1,
            "name": "TestSet",
            "tilesetNames": ["", "", "", "", "TestA5", "", "", "", ""],
            "flags": [0] * 8192,
        },
    ])
    write_json(os.path.join(data, "Actors.json"), [
        None,
        {
            "id": 1,
            "classId": 1,
            "name": "TestHead",
            "initialLevel": 1,
            "maxLevel": 10,
            "characterName": "TestHero",
            "characterIndex": 0,
            "equips": [1, 0, 0, 0, 0],
        },
    ])
    write_json(os.path.join(data, "Map001.json"), {
        "width": 2,
        "height": 2,
        "tilesetId": 1,
        "data": [0] * 16,
        "autoplayBgm": False,
        "autoplayBgs": False,
        "specifyBattleback": True,
        "battleback1Name": "",
        "battleback2Name": "TestBack",
        "bgm": {"name": "", "volume": 90, "pitch": 100, "pan": 0},
        "bgs": {"name": "", "volume": 90, "pitch": 100, "pan": 0},
        "events": [
            None,
            {
                "id": 1,
                "x": 1,
                "y": 1,
                "note": "Light 80 #fff",
                "pages": [{
                    "conditions": {
                        "actorId": 1, "actorValid": False, "itemId": 1, "itemValid": False,
                        "selfSwitchCh": "A", "selfSwitchValid": False,
                        "switch1Id": 1, "switch1Valid": False, "switch2Id": 1, "switch2Valid": False,
                        "variableId": 1, "variableValid": False, "variableValue": 0,
                    },
                    "image": {"characterName": "", "characterIndex": 0, "direction": 2, "pattern": 1, "tileId": 0},
                    "trigger": 0, "priorityType": 1, "through": False,
                    "moveType": 0, "moveSpeed": 3, "moveFrequency": 3,
                    "walkAnime": True, "stepAnime": False, "directionFix": False,
                    "moveRoute": {"list": [{"code": 0, "parameters": []}], "repeat": True, "skippable": False, "wait": False},
                    "list": [{"code": 0, "indent": 0, "parameters": []}],
                }],
            },
        ],
    })
    write_json(os.path.join(data, "System.json"), {
        "encryptionKey": "00" * 16,
        "gameTitle": "Test Quest",
        "startMapId": 1,
        "startX": 0,
        "startY": 0,
        "partyMembers": [1],
        "battleback1Name": "",
        "battleback2Name": "TestBack",
        "title1Name": "",
        "title2Name": "",
        "terms": {"basic": ["Level", "Lv", "HP", "HP", "MP", "MP"], "messages": {"victory": "%1 won"}},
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
        self.assertTrue(os.path.isfile(os.path.join(self.out, "start.txt")))
        self.assertTrue(os.path.isfile(os.path.join(self.out, "maps", "Map001", "map.bin")))
        self.assertTrue(os.path.isfile(os.path.join(self.out, "battle", "enemies.txt")))
        self.assertTrue(os.path.isfile(os.path.join(self.out, "pictures", "index.txt")))
        self.assertTrue(os.path.isfile(os.path.join(self.out, "title.txt")))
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
        self.assertNotIn("== build_world.py ==", checked.stdout)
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
        self.assertIn("MISSING  start.txt", combined)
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
