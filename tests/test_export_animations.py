#!/usr/bin/env python3
"""Synthetic tests for export_animations.py. No real game assets."""
import json
import os
import sys
import tempfile
import unittest

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
sys.path.insert(0, ROOT)

import export_animations  # noqa: E402


def write_json(path, value):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8") as f:
        json.dump(value, f)


def read_text(path):
    with open(path, encoding="utf-8") as f:
        return f.read()


class ExportAnimationsTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.data = os.path.join(self.tmp.name, "data")
        self.out = os.path.join(self.tmp.name, "battle")
        os.makedirs(self.data)

    def tearDown(self):
        self.tmp.cleanup()

    def export(self, animations):
        write_json(os.path.join(self.data, "Animations.json"), animations)
        export_animations.export_animations(self.data, self.out)
        return read_text(os.path.join(self.out, "animations.txt"))

    def test_exports_se_and_flash_cues(self):
        text = self.export([
            None,
            {
                "id": 1,
                "name": "TestHit",
                "frames": [{}, {}, {}],
                "timings": [
                    {
                        "frame": 0,
                        "flashScope": 1,
                        "flashColor": [255, 128, 0, 160],
                        "flashDuration": 5,
                        "se": {
                            "name": "TestSeA",
                            "volume": 80,
                            "pitch": 110,
                            "pan": -20,
                        },
                    },
                    {
                        "frame": 2,
                        "flashScope": 2,
                        "flashColor": [10, 20, 30, 40],
                        "flashDuration": 8,
                        "se": None,
                    },
                ],
            },
        ])
        self.assertIn("# animations.txt", text)
        self.assertIn("A\t1\t3\t2\n", text)
        self.assertIn("C\t0\tTestSeA\t80\t110\t-20\t1\t255\t128\t0\t160\t5\n", text)
        self.assertIn("C\t2\t-\t90\t100\t0\t2\t10\t20\t30\t40\t8\n", text)
        self.assertNotIn("TestHit", text)

    def test_skips_null_entries_and_missing_timings(self):
        text = self.export([
            None,
            {"id": 2, "frames": [{}], "timings": None},
            {"id": 3, "frames": []},
        ])
        self.assertIn("A\t2\t1\t0\n", text)
        self.assertIn("A\t3\t0\t0\n", text)
        self.assertNotIn("C\t", text)

    def test_ignores_null_se_and_empty_se_name(self):
        text = self.export([
            None,
            {
                "id": 4,
                "frames": [{}, {}],
                "timings": [
                    {"frame": 0, "flashScope": 0, "se": None},
                    {"frame": 1, "flashScope": 0, "se": {"name": "", "volume": 90}},
                    {"frame": 1, "flashScope": 0, "se": {"name": "   "}},
                    {
                        "frame": 1,
                        "flashScope": 3,
                        "flashDuration": 4,
                        "se": {"name": ""},
                    },
                ],
            },
        ])
        self.assertIn("A\t4\t2\t1\n", text)
        self.assertIn("C\t1\t-\t90\t100\t0\t3\t255\t255\t255\t255\t4\n", text)
        self.assertEqual(text.count("C\t"), 1)

    def test_sorts_cues_by_frame_and_is_deterministic(self):
        animations = [
            None,
            {
                "id": 9,
                "frames": [{}, {}, {}, {}],
                "timings": [
                    {
                        "frame": 3,
                        "flashScope": 0,
                        "se": {"name": "LaterSe", "volume": 70, "pitch": 90, "pan": 5},
                    },
                    {
                        "frame": 1,
                        "flashScope": 1,
                        "flashColor": [1, 2, 3, 4],
                        "flashDuration": 2,
                        "se": {"name": "EarlySe", "volume": 90, "pitch": 100, "pan": 0},
                    },
                ],
            },
            {
                "id": 5,
                "frames": [{}],
                "timings": [],
            },
        ]
        first = self.export(animations)
        second = self.export(animations)
        self.assertEqual(first, second)
        lines = [line for line in first.splitlines() if line and not line.startswith("#")]
        self.assertEqual(lines[0], "A\t5\t1\t0")
        self.assertEqual(lines[1], "A\t9\t4\t2")
        self.assertTrue(lines[2].startswith("C\t1\tEarlySe\t"))
        self.assertTrue(lines[3].startswith("C\t3\tLaterSe\t"))

    def test_cli_requires_two_arguments(self):
        with self.assertRaises(SystemExit) as raised:
            old = sys.argv
            try:
                sys.argv = ["export_animations.py"]
                export_animations.main()
            finally:
                sys.argv = old
        self.assertEqual(raised.exception.code, 1)


if __name__ == "__main__":
    unittest.main()
