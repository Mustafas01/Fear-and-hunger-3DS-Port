"""Shared tileset flags, sheet names, and image helpers.

Image conversion reuses build_events.py (PR #14): tex3ds when it is on PATH,
otherwise the built-in .t3x writer. Metadata-only exports can run with the
Python standard library.
"""
import os
import struct

import build_events as ev

TS = ev.TILE                     # tile size on 3DS (original is 48)

# source/main.c sheet slots 0..8, as indices into MV tilesetNames
# (A1, A2, A3, A4, A5, B, C, D, E).
WORLD_SHEET_ORDER = ev.SHEET_ORDER


def find_tex3ds():
    return ev.find_tex3ds()


def load_image(www, folder, name, key=None):
    if key is None:
        import json
        with open(os.path.join(www, "data", "System.json"), encoding="utf-8-sig") as fh:
            key = bytes.fromhex(json.load(fh).get("encryptionKey", ""))
    img = ev.load_image(os.path.join(www, "img"), folder, name, key)
    if img is None:
        raise FileNotFoundError(os.path.join(www, "img", folder, name))
    return img


def p2(n):
    return ev.p2(n)


def to_t3x(img, out, slot, fmt, tex3ds=None):
    """Half-size BOX resize, then write .t3x with the world-builder path."""
    del tex3ds  # convert_image_to_t3x finds tex3ds or uses the built-in writer
    scaled = ev.scale_image(img, 0.5)
    ev.convert_image_to_t3x(scaled, os.path.join(out, slot + ".t3x"), fmt)
    return scaled.size


def tileset_flags(ts):
    return (list(ts["flags"]) + [0] * 8192)[:8192]


def pack_flags(flags):
    return struct.pack("<8192H", *flags)


def world_sheet_names(ts):
    names = list(ts.get("tilesetNames") or [])
    if len(names) > 9:
        raise ValueError("tileset has more than 9 image slots")
    names += [""] * (9 - len(names))
    result = []
    for idx in WORLD_SHEET_ORDER:
        name = names[idx] or ""
        if not name:
            result.append("-")
            continue
        if not isinstance(name, str):
            raise ValueError("tileset image name must be a string")
        encoded = name.encode("utf-8")
        if (len(encoded) > 60 or name == "-" or any(c.isspace() for c in name)
                or any(ord(c) < 32 for c in name)
                or any(c in name for c in '/\\:') or name in (".", "..")):
            raise ValueError(
                "tileset image name cannot be read by the world-mode engine "
                "(maximum 60 UTF-8 bytes, no whitespace or path separators): "
                + repr(name)
            )
        result.append(name)
    return result
