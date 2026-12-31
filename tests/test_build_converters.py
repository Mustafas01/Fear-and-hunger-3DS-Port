#!/usr/bin/env python3
"""Synthetic tests for the restored build_*.py converters. No real game assets."""
import json
import os
import struct
import sys
import tempfile
import unittest

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
sys.path.insert(0, ROOT)

import build_battle  # noqa: E402
import build_events  # noqa: E402
import build_pictures  # noqa: E402
import build_title  # noqa: E402
import build_world  # noqa: E402


def write_json(path, value):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8") as fh:
        json.dump(value, fh)


def make_png(path, size, color=(255, 0, 0, 255)):
    from PIL import Image
    os.makedirs(os.path.dirname(path), exist_ok=True)
    Image.new("RGBA", size, color).save(path)


def make_game(root):
    www = os.path.join(root, "www")
    data = os.path.join(www, "data")
    img = os.path.join(www, "img")
    os.makedirs(data)
    write_json(os.path.join(data, "System.json"), {
        "encryptionKey": "00" * 16,
        "gameTitle": "Test Quest",
        "startMapId": 1,
        "startX": 1,
        "startY": 1,
        "partyMembers": [1],
        "battleback1Name": "",
        "battleback2Name": "TestBack",
        "title1Name": "",
        "title2Name": "TestTitle",
        "terms": {
            "basic": ["Level", "Lv", "HP", "HP", "MP", "MP"],
            "messages": {"victory": "%1 won", "defeat": "%1 lost"},
        },
        "boat": {"characterName": ""},
        "ship": {"characterName": ""},
        "airship": {"characterName": ""},
    })
    write_json(os.path.join(data, "Tilesets.json"), [
        None,
        {
            "id": 1,
            "tilesetNames": ["", "", "", "", "TestA5", "TestB", "", "", ""],
            "flags": [0] * 8192,
        },
    ])
    write_json(os.path.join(data, "Actors.json"), [
        None,
        {
            "id": 1, "classId": 1, "name": "TestHead",
            "initialLevel": 1, "maxLevel": 5,
            "characterName": "$TestHero", "characterIndex": 0,
            "equips": [0, 0, 0, 0, 0],
        },
    ])
    write_json(os.path.join(data, "Classes.json"), [
        None,
        {
            "id": 1,
            "expParams": [30, 20, 30, 30],
            "params": [[lv for lv in range(100)] for _ in range(8)],
            "learnings": [{"level": 1, "skillId": 1}],
        },
    ])
    for name in ("Items.json", "Weapons.json", "Armors.json"):
        write_json(os.path.join(data, name), [None, {"id": 1, "name": "TestItem", "params": [0] * 8, "etypeId": 1}])
    write_json(os.path.join(data, "Skills.json"), [
        None,
        {
            "id": 1, "name": "TestSlash", "mpCost": 0, "tpCost": 0, "stypeId": 1,
            "scope": 1, "occasion": 1, "hitType": 1, "successRate": 100,
            "damage": {"type": 1, "elementId": 0, "variance": 20, "critical": False, "formula": "a.atk"},
            "effects": [{"code": 21, "dataId": 0, "value1": 1, "value2": 0}],
            "message1": " hits!",
        },
    ])
    write_json(os.path.join(data, "States.json"), [
        None,
        {
            "id": 1, "name": "Knockout", "restriction": 4, "autoRemovalTiming": 0,
            "minTurns": 1, "maxTurns": 1, "removeAtBattleEnd": False,
            "removeByDamage": False, "chanceByDamage": 100, "priority": 100,
            "message1": " falls", "message2": " falls",
            "traits": [],
        },
    ])
    write_json(os.path.join(data, "Enemies.json"), [
        None,
        {
            "id": 1, "name": "TestHead", "battlerName": "TestBattler",
            "params": [10, 0, 1, 1, 1, 1, 1, 1], "exp": 1, "gold": 2,
            "actions": [{"skillId": 1, "conditionType": 0, "conditionParam1": 0, "conditionParam2": 0, "rating": 5}],
            "dropItems": [{"kind": 1, "dataId": 1, "denominator": 2}],
        },
    ])
    write_json(os.path.join(data, "Troops.json"), [
        None,
        {
            "id": 1, "name": "TestTroop",
            "members": [{"enemyId": 1, "x": 10, "y": 20, "hidden": False}],
            "pages": [{
                "span": 1,
                "conditions": {
                    "actorHp": 50, "actorId": 1, "actorValid": False,
                    "enemyHp": 50, "enemyIndex": 0, "enemyValid": False,
                    "switchId": 1, "switchValid": False,
                    "turnA": 0, "turnB": 0, "turnEnding": False, "turnValid": False,
                },
                "list": [{"code": 0, "indent": 0, "parameters": []}],
            }],
        },
    ])
    write_json(os.path.join(data, "Map001.json"), {
        "width": 2, "height": 2, "tilesetId": 1,
        "data": [1536, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0],
        "specifyBattleback": True,
        "battleback1Name": "",
        "battleback2Name": "TestBack",
        "events": [
            None,
            {
                "id": 1, "x": 0, "y": 0,
                "pages": [{
                    "conditions": {
                        "actorId": 1, "actorValid": False, "itemId": 1, "itemValid": False,
                        "selfSwitchCh": "A", "selfSwitchValid": False,
                        "switch1Id": 1, "switch1Valid": False,
                        "switch2Id": 1, "switch2Valid": False,
                        "variableId": 1, "variableValid": False, "variableValue": 0,
                    },
                    "image": {
                        "characterName": "!TestNpc", "characterIndex": 0,
                        "direction": 2, "pattern": 1, "tileId": 0,
                    },
                    "trigger": 0, "priorityType": 1, "through": False,
                    "moveType": 0, "moveSpeed": 3, "moveFrequency": 3,
                    "walkAnime": True, "stepAnime": False, "directionFix": False,
                    "moveRoute": {"list": [{"code": 0}], "repeat": True, "skippable": False, "wait": False},
                    "list": [
                        {"code": 101, "indent": 0, "parameters": ["", 0, 0, 2]},
                        {"code": 401, "indent": 0, "parameters": ["Hello TestHead"]},
                        {"code": 231, "indent": 0, "parameters": [1, "TestPic", 0, 0, 0, 0, 100, 100, 255, 0]},
                        {"code": 0, "indent": 0, "parameters": []},
                    ],
                }],
            },
        ],
    })
    write_json(os.path.join(data, "CommonEvents.json"), [None])

    make_png(os.path.join(img, "tilesets", "TestA5.png"), (16, 16))
    make_png(os.path.join(img, "tilesets", "TestB.png"), (16, 16))
    make_png(os.path.join(img, "characters", "$TestHero.png"), (24, 32))
    make_png(os.path.join(img, "characters", "!TestNpc.png"), (24, 32))
    make_png(os.path.join(img, "pictures", "TestPic.png"), (20, 10))
    make_png(os.path.join(img, "pictures", "UnusedPic.png"), (8, 8))
    make_png(os.path.join(img, "battlebacks2", "TestBack.png"), (40, 30))
    make_png(os.path.join(img, "enemies", "TestBattler.png"), (18, 22))
    make_png(os.path.join(img, "titles2", "TestTitle.png"), (32, 24))
    return data


def parse_t3x(path):
    data = open(path, "rb").read()
    if len(data) < 5 + 12 + 4:
        raise AssertionError("t3x too small")
    num = struct.unpack_from("<H", data, 0)[0]
    dim = data[2]
    fmt = data[3]
    mips = data[4]
    width = 1 << ((dim & 7) + 3)
    height = 1 << (((dim >> 3) & 7) + 3)
    sub = struct.unpack_from("<HHHHHH", data, 5)
    comp_off = 5 + 12 * num
    comp_type = data[comp_off]
    size = data[comp_off + 1] | (data[comp_off + 2] << 8) | (data[comp_off + 3] << 16)
    return {
        "num": num,
        "width": width,
        "height": height,
        "fmt": fmt,
        "mips": mips,
        "sub": sub,
        "comp_type": comp_type,
        "payload": size,
        "file_size": len(data),
        "comp_off": comp_off,
    }


class BuildConverterTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.game = os.path.join(self.tmp.name, "game")
        self.out = os.path.join(self.tmp.name, "out")
        os.makedirs(self.game)
        make_game(self.game)

    def tearDown(self):
        self.tmp.cleanup()

    def test_world_writes_engine_map_files(self):
        self.assertEqual(build_world.build_world(self.game, self.out), 0)
        folder = os.path.join(self.out, "maps", "Map001")
        raw = open(os.path.join(folder, "map.bin"), "rb").read()
        self.assertEqual(struct.unpack_from("<HH", raw), (2, 2))
        self.assertEqual(os.path.getsize(os.path.join(folder, "flags.bin")), 16384)
        events = open(os.path.join(folder, "events_compiled.bin"), "rb").read()
        self.assertEqual(events[:4], b"FHEC")
        self.assertEqual(struct.unpack_from("<H", events, 6)[0], 1)
        sheets = open(os.path.join(folder, "sheets.txt"), encoding="utf-8").read().splitlines()
        self.assertEqual(sheets[0], "TestA5")
        self.assertEqual(sheets[1], "TestB")
        self.assertTrue(os.path.isfile(os.path.join(self.out, "start.txt")))
        with open(os.path.join(self.out, "start.txt"), encoding="utf-8") as fh:
            self.assertEqual(fh.read().strip(), "1 1 1")
        chars = open(os.path.join(self.out, "characters", "index.txt"), encoding="utf-8").read()
        self.assertIn("_TestHero", chars)
        self.assertIn("_TestNpc", chars)
        self.assertTrue(os.path.isfile(os.path.join(self.out, "player.t3x")))
        self.assertTrue(os.path.isfile(os.path.join(self.out, "tilesets", "TestA5.t3x")))

    def test_battle_pictures_title(self):
        build_world.build_world(self.game, self.out)
        self.assertEqual(build_battle.build_battle(self.game, self.out), 0)
        self.assertEqual(build_pictures.build_pictures(self.game, self.out), 0)
        self.assertEqual(build_title.build_title(self.game, self.out), 0)
        enemies = open(os.path.join(self.out, "battle", "enemies.txt"), encoding="utf-8").read()
        self.assertIn("TestHead", enemies)
        self.assertIn("TestBattler", enemies)
        back = open(os.path.join(self.out, "maps", "Map001", "battleback.txt"), encoding="utf-8").read()
        self.assertEqual(back.strip(), "-\tTestBack")
        pics = open(os.path.join(self.out, "pictures", "index.txt"), encoding="utf-8").read()
        self.assertIn("TestPic 20 10", pics)
        self.assertIn("UnusedPic 8 8", pics)
        title = open(os.path.join(self.out, "title.txt"), encoding="utf-8").read()
        self.assertEqual(title.strip(), "Test Quest")
        self.assertTrue(os.path.isfile(os.path.join(self.out, "title.t3x")))
        troop = open(os.path.join(self.out, "battle", "troop_events.bin"), "rb").read()
        self.assertEqual(troop[:4], b"FHEC")

    def test_t3x_header_matches_loader_layout(self):
        build_world.build_world(self.game, self.out)
        path = os.path.join(self.out, "characters", "_TestHero.t3x")
        info = parse_t3x(path)
        self.assertEqual(info["num"], 1)
        self.assertGreaterEqual(info["width"], 8)
        self.assertGreaterEqual(info["height"], 8)
        self.assertLessEqual(info["width"], 1024)
        self.assertLessEqual(info["height"], 1024)
        self.assertEqual(info["width"] & (info["width"] - 1), 0)
        self.assertEqual(info["height"] & (info["height"] - 1), 0)
        self.assertIn(info["fmt"], (0, 2, 4))
        self.assertEqual(info["comp_type"] & 0x7F, 0)
        bpp = 4 if info["fmt"] == 0 else 2
        self.assertEqual(info["payload"], info["width"] * info["height"] * bpp)
        self.assertEqual(info["file_size"], info["comp_off"] + 4 + info["payload"])

    def test_ascii_and_route_flatten(self):
        self.assertEqual(build_events.ascii_text("Francóis"), "Francois")
        self.assertEqual(build_events.sanitize_name("!TestNpc"), "_TestNpc")
        flat = build_events.flatten_route([
            {"code": 41, "parameters": ["$TestHero", 2]},
            {"code": 15, "parameters": [10]},
            {"code": 0, "parameters": []},
        ])
        self.assertEqual(flat, "41:_TestHero:2;15:10:0")

    def test_resolve_bare_data_dir(self):
        layout = build_events.resolve_game(os.path.join(self.game, "www", "data"))
        self.assertTrue(layout["data_dir"].endswith("data"))
        self.assertTrue(layout["img_dir"].endswith("img"))


if __name__ == "__main__":
    unittest.main()
