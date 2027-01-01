#!/usr/bin/env python3
"""Synthetic tests for Change Tileset conversion. No real game assets."""
import contextlib
import importlib.util
import io
import json
import os
import runpy
import struct
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
sys.path.insert(0, ROOT)

import convert_all  # noqa: E402
import export_tilesets  # noqa: E402
import tileset_convert  # noqa: E402


def write_json(path, value):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8") as f:
        json.dump(value, f)


def read_bytes(path):
    with open(path, "rb") as f:
        return f.read()


def write_bytes(path, value):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(value)


def change(tid):
    return {"code": 282, "indent": 1, "parameters": [tid]}


def tilemap(*pages):
    return {
        "width": 1,
        "height": 1,
        "tilesetId": 1,
        "data": [0, 0, 0, 0],
        "events": [
            None,
            {"id": 1, "pages": [{"list": list(page)} for page in pages]},
        ],
    }


def tileset(flags, names):
    return {"flags": flags, "tilesetNames": names}


class ExportTilesetsTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.game = os.path.join(self.tmp.name, "game")
        self.data = os.path.join(self.game, "www", "data")
        self.out = os.path.join(self.tmp.name, "out")
        self.dest = os.path.join(self.out, "tilesets")
        self.images = os.path.join(self.game, "www", "img", "tilesets")
        names = ["Test" + slot for slot in
                 ("A1", "A2", "A3", "A4", "A5", "B", "C", "D", "E")]
        self.tilesets = [
            None,
            tileset([1], [""] * 9),
            tileset([0x1234, 0xFFFF, 16], names),
            tileset([3] * 8193, ["TestA1"] + [""] * 8),
            tileset([4], ["", "", "", "", "", "TestB"]),
            tileset([5], [""]),
        ]
        write_json(os.path.join(self.data, "Tilesets.json"), self.tilesets)
        write_json(os.path.join(self.data, "Map010.json"),
                   tilemap([change(3)], [change(2), change(3)]))
        write_json(os.path.join(self.data, "Map002.json"), tilemap([change(2)]))
        write_json(os.path.join(self.data, "Map003.json"),
                   tilemap([{"code": 283, "parameters": [1]}, {"code": 0, "parameters": []}]))
        write_json(os.path.join(self.data, "Map004.json"), None)
        write_json(os.path.join(self.data, "CommonEvents.json"),
                   [None, {"id": 1, "list": [change(4), change(2)]}])
        write_json(os.path.join(self.data, "Troops.json"),
                   [None, {"id": 1, "pages": [{"list": [change(5)]}]}])
        write_json(os.path.join(self.data, "System.json"),
                   {"encryptionKey": "2a" * 16, "startMapId": 2,
                    "startX": 0, "startY": 0, "partyMembers": [1]})
        write_json(os.path.join(self.data, "Actors.json"),
                   [None, {"characterName": "", "characterIndex": 0}])

    def tearDown(self):
        self.tmp.cleanup()

    def export(self):
        with contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()):
            return export_tilesets.export_tilesets(self.data, self.out)

    def make_images(self):
        os.makedirs(self.images, exist_ok=True)
        for name in export_tilesets.image_names({
            i: tileset_convert.world_sheet_names(t)
            for i, t in enumerate(self.tilesets) if t
        }):
            write_bytes(os.path.join(self.images, name + ".png"), b"synthetic")

    @contextlib.contextmanager
    def fake_conversion(self):
        import build_events
        calls = []

        def convert(img, path, fmt):
            calls.append((img, os.path.basename(path)[:-4], fmt))
            write_bytes(path, b"texture")

        def load(img_dir, folder, name, key):
            return name

        with mock.patch.object(export_tilesets, "conversion_tools", return_value=("build_events", None)), \
             mock.patch.object(build_events, "load_image", side_effect=load), \
             mock.patch.object(build_events, "scale_image", side_effect=lambda img, scale: img), \
             mock.patch.object(build_events, "convert_image_to_t3x", side_effect=convert):
            yield calls

    def test_maps_common_events_and_troops(self):
        self.export()
        self.assertEqual(
            read_bytes(os.path.join(self.dest, "swaps.txt")),
            b"2\t2\n10\t2;3\n*\t2;4;5\n",
        )
        binary = sorted(n for n in os.listdir(self.dest) if n.endswith(".bin"))
        self.assertEqual(binary, ["tileset_%d.bin" % i for i in range(2, 6)])

    def test_flags_and_engine_sheet_order(self):
        self.export()
        raw = read_bytes(os.path.join(self.dest, "tileset_2.bin"))
        self.assertEqual(len(raw), 16384)
        self.assertEqual(raw[:8], b"\x34\x12\xff\xff\x10\x00\x00\x00")
        flags = struct.unpack("<8192H", raw)
        self.assertEqual(flags[:3], (0x1234, 0xFFFF, 16))
        self.assertFalse(any(flags[3:]))
        long_flags = struct.unpack(
            "<8192H", read_bytes(os.path.join(self.dest, "tileset_3.bin")))
        self.assertEqual(long_flags, (3,) * 8192)
        self.assertEqual(
            read_bytes(os.path.join(self.dest, "tileset_2_sheets.txt")).decode().splitlines(),
            ["TestA5", "TestB", "TestC", "TestD", "TestE",
             "TestA2", "TestA4", "TestA1", "TestA3"],
        )
        self.assertEqual(
            read_bytes(os.path.join(self.dest, "tileset_4_sheets.txt")).decode().splitlines(),
            ["-", "TestB", "-", "-", "-", "-", "-", "-", "-"],
        )

    def test_textures_are_converted_once_and_shared(self):
        self.make_images()
        with self.fake_conversion() as calls:
            self.export()
        self.assertEqual(len(calls), 9)
        self.assertEqual({c[1] for c in calls}, set(self.tilesets[2]["tilesetNames"]))
        self.assertTrue(all(c[0] == c[1] and c[2] == "rgba5551" for c in calls))

    def test_reuses_existing_textures_without_tools(self):
        self.make_images()
        with self.fake_conversion():
            self.export()
        with mock.patch.object(export_tilesets, "conversion_tools",
                               return_value=(None, "Pillow")):
            self.export()
            os.remove(os.path.join(self.dest, "TestB.t3x"))
            with self.assertRaisesRegex(RuntimeError, "Pillow"):
                self.export()

    @unittest.skipUnless(importlib.util.find_spec("PIL"), "Pillow is not installed")
    def test_images_without_tex3ds_match_world_builder(self):
        from PIL import Image
        import build_events
        import build_world

        self.make_images()
        names = export_tilesets.image_names({
            i: tileset_convert.world_sheet_names(t)
            for i, t in enumerate(self.tilesets) if t
        })
        for name in names:
            Image.new("RGBA", (17, 16), (255, 0, 0, 255)).save(
                os.path.join(self.images, name + ".png"))
        with mock.patch.object(build_events, "find_tex3ds", return_value=None):
            self.export()
            world = os.path.join(self.tmp.name, "world")
            os.makedirs(os.path.join(world, "tilesets"))
            layout = {"img_dir": os.path.join(self.game, "www", "img"), "key": b""}
            converted = set()
            for name in names:
                with contextlib.redirect_stdout(io.StringIO()):
                    self.assertTrue(build_world.convert_tileset_sheet(
                        layout, name, world, converted))
                self.assertEqual(
                    read_bytes(os.path.join(self.dest, name + ".t3x")),
                    read_bytes(os.path.join(world, "tilesets", name + ".t3x")))

    def test_missing_image_directory_exports_metadata(self):
        err = io.StringIO()
        with contextlib.redirect_stderr(err), contextlib.redirect_stdout(io.StringIO()):
            export_tilesets.export_tilesets(self.data, self.out)
        self.assertIn("9 tileset texture(s) unavailable", err.getvalue())
        self.assertTrue(os.path.isfile(os.path.join(self.dest, "tileset_2.bin")))
        self.assertFalse(any(n.endswith(".t3x") for n in os.listdir(self.dest)))

    def test_missing_individual_image_fails(self):
        self.make_images()
        os.remove(os.path.join(self.images, "TestB.png"))
        with self.fake_conversion():
            with self.assertRaises(FileNotFoundError):
                self.export()
        self.assertFalse(os.path.exists(os.path.join(self.dest, "swaps.txt")))

    def test_invalid_targets_and_flags_fail(self):
        path = os.path.join(self.data, "Map002.json")
        for params in ([], [99], [0], ["2"], [True]):
            with self.subTest(params=params):
                write_json(path, tilemap([{"code": 282, "parameters": params}]))
                with self.assertRaises(ValueError):
                    self.export()
        write_json(path, tilemap([change(2)]))
        self.tilesets[2]["flags"] = [65536]
        write_json(os.path.join(self.data, "Tilesets.json"), self.tilesets)
        with self.assertRaisesRegex(ValueError, "uint16"):
            self.export()

    def test_unsupported_sheet_names_fail(self):
        for name in ("Test Name", "-", "../Test", "x" * 61):
            with self.subTest(name=name):
                with self.assertRaises(ValueError):
                    tileset_convert.world_sheet_names(tileset([], [name]))

    def test_reexport_removes_only_stale_generated_metadata(self):
        self.export()
        shared = os.path.join(self.dest, "TestExisting.t3x")
        write_bytes(shared, b"existing")
        for name in os.listdir(self.data):
            if name.startswith("Map"):
                os.remove(os.path.join(self.data, name))
        write_json(os.path.join(self.data, "CommonEvents.json"), [])
        write_json(os.path.join(self.data, "Troops.json"), [])
        os.remove(os.path.join(self.data, "Tilesets.json"))
        self.export()
        self.assertEqual(read_bytes(os.path.join(self.dest, "swaps.txt")), b"")
        self.assertEqual(sorted(os.listdir(self.dest)), ["TestExisting.t3x", "swaps.txt"])

    @unittest.skipUnless(importlib.util.find_spec("PIL"), "Pillow is not installed")
    def test_shared_image_conversion_without_tex3ds(self):
        """Encrypted tileset images convert with the built-in .t3x writer."""
        from PIL import Image
        import io as bytes_io
        import build_events

        raw = bytes_io.BytesIO()
        Image.new("RGBA", (96, 48), (255, 0, 0, 255)).save(raw, format="PNG")
        original = raw.getvalue()
        key = bytes.fromhex("2a" * 16)
        encrypted = b"H" * 16 + bytes(b ^ key[i] for i, b in enumerate(original[:16])) + original[16:]
        write_bytes(os.path.join(self.images, "TestEncrypted.rpgmvp"), encrypted)
        os.makedirs(self.dest, exist_ok=True)
        with mock.patch.object(build_events, "find_tex3ds", return_value=None):
            img = tileset_convert.load_image(
                os.path.join(self.game, "www"), "tilesets", "TestEncrypted")
            size = tileset_convert.to_t3x(
                img, self.dest, "TestEncrypted", "rgba5551")
        self.assertEqual(img.size, (96, 48))
        self.assertEqual(size, (48, 24))
        self.assertEqual(os.listdir(self.dest), ["TestEncrypted.t3x"])
        self.assertGreater(os.path.getsize(os.path.join(self.dest, "TestEncrypted.t3x")), 0)

    @unittest.skipUnless(importlib.util.find_spec("PIL"), "Pillow is not installed")
    def test_legacy_map_converter_matches_shared_output(self):
        from PIL import Image
        import build_events

        image_path = os.path.join(self.images, "TestB.png")
        os.makedirs(self.images, exist_ok=True)
        Image.new("RGBA", (96, 48), (255, 0, 0, 255)).save(image_path)
        mp = tilemap([change(4)])
        mp["tilesetId"] = 4
        write_json(os.path.join(self.data, "Map002.json"), mp)
        write_json(os.path.join(self.data, "Map010.json"), None)
        write_json(os.path.join(self.data, "CommonEvents.json"), [])
        write_json(os.path.join(self.data, "Troops.json"), [])
        self.tilesets[4]["tilesetNames"] += [""] * 3
        write_json(os.path.join(self.data, "Tilesets.json"), self.tilesets)

        with mock.patch.object(build_events, "find_tex3ds", return_value=None):
            self.export()
            legacy = os.path.join(self.tmp.name, "legacy")
            with mock.patch.object(sys, "argv", ["convert_map.py", self.game, "2", legacy]), \
                 contextlib.redirect_stdout(io.StringIO()):
                runpy.run_path(os.path.join(ROOT, "convert_map.py"), run_name="__main__")

        self.assertEqual(
            read_bytes(os.path.join(legacy, "flags.bin")),
            read_bytes(os.path.join(self.dest, "tileset_4.bin")),
        )
        self.assertEqual(
            read_bytes(os.path.join(legacy, "b.t3x")),
            read_bytes(os.path.join(self.dest, "TestB.t3x")),
        )

    def test_convert_all_order_and_required_outputs(self):
        self.make_images()
        steps = []

        def run(script, args):
            steps.append(script)
            if script == "export_tilesets.py":
                self.export()

        with self.fake_conversion(), \
             mock.patch.object(convert_all, "run_exporter", side_effect=run), \
             contextlib.redirect_stdout(io.StringIO()):
            with self.assertRaisesRegex(RuntimeError, "missing"):
                convert_all.convert(self.game, self.out, skip_audio=True)
        self.assertEqual(steps[-2:], ["export_animations.py", "export_tilesets.py"])

        expected = convert_all.expected_files(self.data, True)
        for name in ("swaps.txt", "tileset_2.bin", "tileset_2_sheets.txt", "TestB.t3x"):
            self.assertIn(os.path.join("tilesets", name), expected)
        for rel in expected:
            if not os.path.isfile(os.path.join(self.out, rel)):
                write_bytes(os.path.join(self.out, rel), b"test")
        cmd = [sys.executable, os.path.join(ROOT, "convert_all.py"),
               self.game, self.out, "--skip-audio", "--check-only"]
        result = subprocess.run(cmd, capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        for name in ("swaps.txt", "tileset_2.bin", "tileset_2_sheets.txt", "TestB.t3x"):
            path = os.path.join(self.out, "tilesets", name)
            content = read_bytes(path)
            os.remove(path)
            result = subprocess.run(cmd, capture_output=True, text=True)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("MISSING  tilesets/" + name, result.stdout)
            write_bytes(path, content)

    def test_cli_passes_image_root(self):
        with mock.patch.object(convert_all, "run_exporter") as run, \
             mock.patch.object(convert_all, "verify_output", return_value=[]), \
             contextlib.redirect_stdout(io.StringIO()):
            convert_all.convert(self.game, self.out, skip_audio=True)
        run.assert_any_call(
            "export_tilesets.py",
            [self.data, self.out, "--www-dir", os.path.join(self.game, "www")],
        )


if __name__ == "__main__":
    unittest.main()
