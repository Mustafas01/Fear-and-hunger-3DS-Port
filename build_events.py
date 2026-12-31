#!/usr/bin/env python3
"""Shared conversion helpers for the Fear & Hunger 3DS port.

Other PC scripts import this module, so it must sit next to them:

  build_world.py  build_battle.py  build_pictures.py  build_title.py

It compiles RPG Maker MV event pages into the FHEC v1 files the engine
loads, transliterates display text to ASCII, decrypts .rpgmvp images from
YOUR copy of the game, and writes .t3x textures (tex3ds when available,
otherwise a built-in writer).

No game data is stored in this repository.
"""
from __future__ import print_function

import json
import math
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import unicodedata

FHEC = b"FHEC"
VERSION = 1
TILE = 24
MV_TILE = 48
MAX_TEX = 1024

# sheets.txt / engine slot order: A5 B C D E A2 A4 A1 A3
SHEET_ORDER = (4, 5, 6, 7, 8, 1, 3, 0, 2)

# GPU texture formats used by citro3d / tex3ds -f
FMT_RGBA8 = 0
FMT_RGBA5551 = 2
FMT_RGBA4 = 4

_TRANSLATE = {
    "\u2018": "'",
    "\u2019": "'",
    "\u201a": "'",
    "\u201c": '"',
    "\u201d": '"',
    "\u201e": '"',
    "\u2013": "-",
    "\u2014": "-",
    "\u2212": "-",
    "\u2026": "...",
    "\u00a0": " ",
    "\u2022": "*",
    "\u00d7": "x",
    "\u00f7": "/",
}


def ascii_text(value):
    """Transliterate display text to ASCII for the 5x7 bitmap font."""
    if value is None:
        return ""
    if not isinstance(value, str):
        value = str(value)
    for src, dst in _TRANSLATE.items():
        value = value.replace(src, dst)
    decomposed = unicodedata.normalize("NFKD", value)
    out = []
    for ch in decomposed:
        if unicodedata.combining(ch):
            continue
        code = ord(ch)
        if code < 128:
            out.append(ch)
        elif ch in "\n\t":
            out.append(ch)
        else:
            out.append("?")
    return "".join(out)


def sanitize_name(name):
    """Match pictures.c / script.c: keep [A-Za-z0-9-_], else '_'."""
    if not name:
        return ""
    out = []
    for ch in name:
        if ("a" <= ch <= "z") or ("A" <= ch <= "Z") or ("0" <= ch <= "9") or ch in "-_":
            out.append(ch)
        else:
            out.append("_")
    return "".join(out)


def encode_json(value, ensure_ascii=False):
    return json.dumps(value, ensure_ascii=ensure_ascii, separators=(",", ":")).encode("utf-8")


def jload(path):
    with open(path, encoding="utf-8-sig") as fh:
        return json.load(fh)


def write_text(path, text):
    """Write text with CRLF so Windows and the reference dump match."""
    parent = os.path.dirname(path)
    if parent:
        os.makedirs(parent, exist_ok=True)
    if isinstance(text, bytes):
        data = text
    else:
        data = text.replace("\r\n", "\n").replace("\n", "\r\n").encode("utf-8")
    with open(path, "wb") as fh:
        fh.write(data)


def is_data_dir(path):
    return os.path.isfile(os.path.join(path, "System.json"))


def resolve_game(game):
    """Return dict with data_dir, img_dir, www_dir, audio roots.

    Accepts a Steam install (GAME/www/data), a www folder, or a bare data dir.
    """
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
        raise FileNotFoundError("could not find www/data or data under " + game)

    img_dir = None
    for candidate in (
        os.path.join(www_dir, "img") if www_dir else None,
        os.path.join(game, "www", "img"),
        os.path.join(game, "img"),
        os.path.join(os.path.dirname(data_dir), "img"),
    ):
        if candidate and os.path.isdir(candidate):
            img_dir = candidate
            break

    system = jload(os.path.join(data_dir, "System.json"))
    key_hex = system.get("encryptionKey") or ("00" * 16)
    try:
        key = bytes.fromhex(key_hex)
    except ValueError:
        key = b"\x00" * 16
    if len(key) < 16:
        key = key + b"\x00" * (16 - len(key))

    return {
        "game": game,
        "data_dir": data_dir,
        "www_dir": www_dir,
        "img_dir": img_dir,
        "system": system,
        "key": key[:16],
    }


def map_ids(data_dir):
    ids = []
    for name in os.listdir(data_dir):
        if re.fullmatch(r"Map\d{3}\.json", name):
            ids.append(int(name[3:6]))
    ids.sort()
    return ids


def transliterate_value(value):
    if isinstance(value, str):
        return ascii_text(value)
    if isinstance(value, list):
        return [transliterate_value(v) for v in value]
    if isinstance(value, dict):
        return {k: transliterate_value(v) for k, v in value.items()}
    return value


def _route_num(params, index):
    if not params or index >= len(params):
        return 0
    value = params[index]
    if isinstance(value, bool):
        return int(value)
    if isinstance(value, (int, float)):
        return int(value)
    return 0


def _route_token(params, index):
    """Numeric token, or a sanitized sheet name for Change Image (code 41)."""
    if not params or index >= len(params):
        return "0"
    value = params[index]
    if isinstance(value, str):
        safe = sanitize_name(value)
        return safe if safe else "0"
    return str(_route_num(params, index))


def flatten_route(route_list):
    """Flatten an MV move-route list to 'code:p0:p1;...' (skip End)."""
    parts = []
    for step in route_list or []:
        if not isinstance(step, dict):
            continue
        code = int(step.get("code") or 0)
        if code == 0:
            continue
        params = step.get("parameters") or []
        if code == 41:
            parts.append("%d:%s:%s" % (code, _route_token(params, 0), _route_token(params, 1)))
        else:
            parts.append("%d:%d:%d" % (code, _route_num(params, 0), _route_num(params, 1)))
    return ";".join(parts)


def flatten_move_command(params):
    """Set Move Route (205): [charId, repeat, skip, wait, routeString]."""
    params = list(params or [])
    char_id = int(params[0]) if params else 0
    route = params[1] if len(params) > 1 and isinstance(params[1], dict) else {}
    repeat = 1 if route.get("repeat") else 0
    skip = 1 if route.get("skippable") else 0
    wait = 1 if route.get("wait") else 0
    return [char_id, repeat, skip, wait, flatten_route(route.get("list"))]


def page_conditions(page):
    """Map-page conditions JSON the events.c parser expects."""
    raw = page.get("conditions") or {}
    cond = {}
    for key in (
        "actorId",
        "actorValid",
        "itemId",
        "itemValid",
        "selfSwitchCh",
        "selfSwitchValid",
        "switch1Id",
        "switch1Valid",
        "switch2Id",
        "switch2Valid",
        "variableId",
        "variableValid",
        "variableValue",
    ):
        if key in raw:
            cond[key] = raw[key]
        elif key.endswith("Valid"):
            cond[key] = False
        elif key == "selfSwitchCh":
            cond[key] = "A"
        elif key == "variableValue":
            cond[key] = 0
        else:
            cond[key] = 1
    image = page.get("image") or {}
    move = page.get("moveRoute") or {}
    cond["trigger"] = int(page.get("trigger") or 0)
    cond["priority"] = int(page.get("priorityType") if page.get("priorityType") is not None else 1)
    cond["through"] = bool(page.get("through"))
    cond["imgName"] = sanitize_name(image.get("characterName") or "")
    cond["imgIndex"] = int(image.get("characterIndex") or 0)
    cond["imgDir"] = int(image.get("direction") or 2)
    cond["imgPattern"] = int(image.get("pattern") if image.get("pattern") is not None else 1)
    cond["tileId"] = int(image.get("tileId") or 0)
    cond["moveType"] = int(page.get("moveType") or 0)
    cond["moveSpeed"] = int(page.get("moveSpeed") or 3)
    cond["moveFreq"] = int(page.get("moveFrequency") or 3)
    cond["walkAnime"] = bool(page.get("walkAnime"))
    cond["stepAnime"] = bool(page.get("stepAnime"))
    cond["dirFix"] = bool(page.get("directionFix"))
    cond["route"] = flatten_route(move.get("list"))
    cond["routeRepeat"] = bool(move.get("repeat")) if "repeat" in move else True
    cond["routeSkip"] = bool(move.get("skippable"))
    return cond


def troop_conditions(page):
    raw = page.get("conditions") or {}
    cond = {}
    for key in (
        "actorHp",
        "actorId",
        "actorValid",
        "enemyHp",
        "enemyIndex",
        "enemyValid",
        "switchId",
        "switchValid",
        "turnA",
        "turnB",
        "turnEnding",
        "turnValid",
    ):
        if key in raw:
            cond[key] = raw[key]
        elif key.endswith("Valid") or key == "turnEnding":
            cond[key] = False
        elif key in ("actorHp", "enemyHp"):
            cond[key] = 50
        elif key in ("actorId", "switchId"):
            cond[key] = 1
        else:
            cond[key] = 0
    cond["span"] = int(page.get("span") or 0)
    return cond


def compile_commands(commands):
    out = []
    for cmd in commands or []:
        if not isinstance(cmd, dict):
            continue
        code = int(cmd.get("code") or 0)
        indent = int(cmd.get("indent") or 0)
        params = cmd.get("parameters") or []
        if code == 205:
            params = flatten_move_command(params)
        elif code == 402:
            # When [choice] labels stay as MV wrote them; JSON uses \\u escapes.
            params = list(params)
        else:
            params = transliterate_value(params)
        out.append((code, indent, params))
    return out


def write_fhec(path, map_id, events):
    """Write FHEC v1. events is a list of dicts with id,x,y,pages.

    Each page: {index, conditions (dict), commands: [(code, indent, params), ...]}
    """
    parent = os.path.dirname(path)
    if parent:
        os.makedirs(parent, exist_ok=True)
    with open(path, "wb") as out:
        out.write(struct.pack("<4sHHI", FHEC, VERSION, int(map_id), len(events)))
        for event in events:
            pages = event.get("pages") or []
            out.write(struct.pack(
                "<HHHH",
                int(event.get("id") or 0),
                int(event.get("x") or 0),
                int(event.get("y") or 0),
                len(pages),
            ))
            for page_number, page in enumerate(pages):
                commands = page.get("commands") or []
                cond_bytes = encode_json(page.get("conditions") or {})
                out.write(struct.pack(
                    "<HHI",
                    int(page.get("index", page_number)),
                    len(commands),
                    len(cond_bytes),
                ))
                out.write(cond_bytes)
                for code, indent, params in commands:
                    params_bytes = encode_json(params, ensure_ascii=(int(code) == 402))
                    out.write(struct.pack("<HhI", int(code), int(indent), len(params_bytes)))
                    out.write(params_bytes)


def compile_map_events(map_data, map_id, output_path):
    events = []
    for event in map_data.get("events") or []:
        if not event:
            continue
        pages = []
        for page_index, page in enumerate(event.get("pages") or []):
            pages.append({
                "index": page_index,
                "conditions": page_conditions(page),
                "commands": compile_commands(page.get("list")),
            })
        events.append({
            "id": int(event.get("id") or 0),
            "x": int(event.get("x") or 0),
            "y": int(event.get("y") or 0),
            "pages": pages,
        })
    write_fhec(output_path, map_id, events)
    return len(events)


def compile_troop_events(troops, output_path):
    events = []
    for troop in troops or []:
        if not troop:
            continue
        pages = []
        for page_index, page in enumerate(troop.get("pages") or []):
            pages.append({
                "index": page_index,
                "conditions": troop_conditions(page),
                "commands": compile_commands(page.get("list")),
            })
        events.append({
            "id": int(troop.get("id") or 0),
            "x": 0,
            "y": 0,
            "pages": pages,
        })
    write_fhec(output_path, 0, events)
    return len(events)


def p2(n):
    p = 1
    n = max(1, int(n))
    while p < n:
        p *= 2
    return p


def find_tex3ds():
    found = shutil.which("tex3ds")
    if found:
        return found
    for candidate in (
        r"C:\devkitPro\tools\bin\tex3ds.exe",
        "/opt/devkitpro/tools/bin/tex3ds",
    ):
        if os.path.isfile(candidate):
            return candidate
    return None


def require_pillow():
    try:
        from PIL import Image  # noqa: F401
    except ImportError:
        raise RuntimeError(
            "Pillow is required for image conversion. Install it with: "
            "python -m pip install pillow"
        )


def load_image(img_dir, folder, name, key):
    """Load img/<folder>/<name>.png or decrypt .rpgmvp. Returns RGBA Image."""
    require_pillow()
    from PIL import Image
    import io

    if not img_dir or not name:
        return None
    base = os.path.join(img_dir, folder, name)
    png = base + ".png"
    enc = base + ".rpgmvp"
    if os.path.isfile(png):
        return Image.open(png).convert("RGBA")
    if os.path.isfile(enc):
        data = bytearray(open(enc, "rb").read())
        if len(data) < 16:
            return None
        payload = data[16:]
        for i in range(min(16, len(payload))):
            payload[i] ^= key[i]
        return Image.open(io.BytesIO(bytes(payload))).convert("RGBA")
    # Some installs keep the original extension after the encrypted suffix.
    for ext in (".png_", ".rpgmvp"):
        alt = base + ext
        if os.path.isfile(alt) and alt != enc:
            return load_image(img_dir, folder, name + ext[:-4] if ext == ".png_" else name, key)
    return None


def list_image_names(img_dir, folder):
    names = []
    path = os.path.join(img_dir, folder) if img_dir else None
    if not path or not os.path.isdir(path):
        return names
    seen = set()
    for fn in os.listdir(path):
        lower = fn.lower()
        stem = None
        if lower.endswith(".png"):
            stem = fn[:-4]
        elif lower.endswith(".rpgmvp"):
            stem = fn[:-7]
        if stem and stem not in seen:
            seen.add(stem)
            names.append(stem)
    names.sort(key=lambda s: s.lower())
    return names


def scale_image(img, scale=0.5):
    require_pillow()
    from PIL import Image

    w, h = img.size
    nw = max(1, int(round(w * scale)))
    nh = max(1, int(round(h * scale)))
    if nw > MAX_TEX or nh > MAX_TEX:
        fit = min(MAX_TEX / float(nw), MAX_TEX / float(nh))
        nw = max(1, int(nw * fit))
        nh = max(1, int(nh * fit))
    if (nw, nh) != (w, h):
        img = img.resize((nw, nh), Image.BOX)
    return img


def pad_pot(img):
    require_pillow()
    from PIL import Image

    w, h = img.size
    canvas = Image.new("RGBA", (min(MAX_TEX, p2(w)), min(MAX_TEX, p2(h))), (0, 0, 0, 0))
    canvas.paste(img, (0, 0))
    return canvas


def _log2_dim(n):
    # Header stores log2(size) - 3 in 3 bits; size must be 8..1024 POT.
    v = 0
    x = n
    while x > 1:
        x >>= 1
        v += 1
    return v - 3


def _morton(x, y):
    n = 0
    for i in range(3):
        n |= ((x >> i) & 1) << (2 * i)
        n |= ((y >> i) & 1) << (2 * i + 1)
    return n


def _pack_pixel(rgba, fmt):
    r, g, b, a = rgba
    if fmt == FMT_RGBA8:
        # PICA GPU_RGBA8 is stored as A,B,G,R bytes.
        return bytes((a, b, g, r))
    if fmt == FMT_RGBA5551:
        value = ((r >> 3) << 11) | ((g >> 3) << 6) | ((b >> 3) << 1) | (1 if a >= 128 else 0)
        return struct.pack("<H", value)
    if fmt == FMT_RGBA4:
        value = ((r >> 4) << 12) | ((g >> 4) << 8) | ((b >> 4) << 4) | (a >> 4)
        return struct.pack("<H", value)
    raise ValueError("unsupported texture format %s" % fmt)


def write_t3x_python(img, output_path, fmt=FMT_RGBA4):
    """Write an uncompressed .t3x the citro2d loader accepts."""
    require_pillow()
    img = img.convert("RGBA")
    w, h = img.size
    tw, th = p2(w), p2(h)
    if tw < 8:
        tw = 8
    if th < 8:
        th = 8
    if tw > MAX_TEX or th > MAX_TEX:
        raise ValueError("texture %dx%d exceeds 3DS max %d" % (tw, th, MAX_TEX))
    if (tw, th) != (w, h):
        from PIL import Image
        canvas = Image.new("RGBA", (tw, th), (0, 0, 0, 0))
        canvas.paste(img, (0, 0))
        img = canvas
        w, h = img.size

    pixels = img.load()
    bpp = 4 if fmt == FMT_RGBA8 else 2
    tiled = bytearray(tw * th * bpp)
    # Store bottom-up so V=0 is the bottom of the image, matching PICA UVs.
    for ty in range(0, th, 8):
        for tx in range(0, tw, 8):
            tile_base = ((ty // 8) * (tw // 8) + (tx // 8)) * 64 * bpp
            for y in range(8):
                for x in range(8):
                    src_x = tx + x
                    src_y = th - 1 - (ty + y)
                    rgba = pixels[src_x, src_y] if src_x < w and src_y >= 0 else (0, 0, 0, 0)
                    packed = _pack_pixel(rgba, fmt)
                    off = tile_base + _morton(x, y) * bpp
                    tiled[off:off + bpp] = packed

    # One subtexture covering the full POT canvas (tex3ds default).
    # UV stored as value/1024; V is flipped (top > bottom).
    sub_w, sub_h = tw, th
    left, right = 0, 1024
    top, bottom = 1024, 0

    width_log2 = _log2_dim(tw)
    height_log2 = _log2_dim(th)
    dim_byte = (width_log2 & 7) | ((height_log2 & 7) << 3)
    # packed: u16 numSubTextures, bitfield byte, format, mipmapLevels
    header = struct.pack("<H", 1) + bytes([dim_byte, fmt, 0])
    sub = struct.pack("<HHHHHH", sub_w, sub_h, left, top, right, bottom)
    # Fake (uncompressed) compression header: type 0, 24-bit LE size.
    size = len(tiled)
    if size >= (1 << 24):
        comp = bytes([0x80]) + struct.pack("<I", size) + b"\x00\x00\x00"
    else:
        comp = bytes([0x00, size & 0xFF, (size >> 8) & 0xFF, (size >> 16) & 0xFF])

    parent = os.path.dirname(output_path)
    if parent:
        os.makedirs(parent, exist_ok=True)
    with open(output_path, "wb") as fh:
        fh.write(header)
        fh.write(sub)
        fh.write(comp)
        fh.write(tiled)
    return tw, th


def convert_image_to_t3x(img, output_path, fmt_name="rgba4444", prefer_tex3ds=True):
    """Pad to POT and write .t3x. Uses tex3ds when it is on PATH."""
    padded = pad_pot(img)
    tex3ds = find_tex3ds() if prefer_tex3ds else None
    if prefer_tex3ds and not tex3ds:
        if not getattr(convert_image_to_t3x, "_warned", False):
            print("WARNING: tex3ds not on PATH; using the built-in .t3x writer")
            convert_image_to_t3x._warned = True
        # Fall back to the built-in writer so conversion still works.
        fmt = {
            "rgba8": FMT_RGBA8,
            "rgba5551": FMT_RGBA5551,
            "rgba4444": FMT_RGBA4,
            "rgba4": FMT_RGBA4,
        }.get(fmt_name, FMT_RGBA4)
        write_t3x_python(padded, output_path, fmt)
        return padded.size

    if tex3ds:
        parent = os.path.dirname(output_path) or "."
        os.makedirs(parent, exist_ok=True)
        fd, tmp = tempfile.mkstemp(suffix=".png", prefix="fh_", dir=parent)
        os.close(fd)
        try:
            padded.save(tmp)
            subprocess.run(
                [tex3ds, "-f", fmt_name, "-z", "none", "-o", output_path, tmp],
                check=True,
            )
        finally:
            try:
                os.remove(tmp)
            except OSError:
                pass
        return padded.size

    fmt = {
        "rgba8": FMT_RGBA8,
        "rgba5551": FMT_RGBA5551,
        "rgba4444": FMT_RGBA4,
        "rgba4": FMT_RGBA4,
    }.get(fmt_name, FMT_RGBA4)
    write_t3x_python(padded, output_path, fmt)
    return padded.size


def image_exists(img_dir, folder, name):
    if not img_dir or not name:
        return False
    base = os.path.join(img_dir, folder, name)
    return os.path.isfile(base + ".png") or os.path.isfile(base + ".rpgmvp")


def dash(value):
    text = ascii_text(value) if value is not None else ""
    return text if text else "-"


def fmt_num(value):
    if isinstance(value, bool):
        return "1" if value else "0"
    if isinstance(value, int):
        return str(value)
    if isinstance(value, float):
        if value == int(value):
            return str(int(value))
        text = ("%.6f" % value).rstrip("0").rstrip(".")
        return text
    try:
        f = float(value)
    except (TypeError, ValueError):
        return "0"
    return fmt_num(f)


def js_round(value):
    """JavaScript Math.round for non-negative EXP curves."""
    return int(math.floor(value + 0.5))


def mv_exp_for_level(level, exp_params):
    if level <= 1:
        return 0
    basis, extra, acc_a, acc_b = [float(x) for x in exp_params]
    if acc_b == 0:
        acc_b = 1.0
    return js_round(
        basis * (pow(level - 1, 0.9 + acc_a / 250.0)) * level * (level + 1)
        / (6.0 + pow(level, 2) / 50.0 / acc_b)
        + (level - 1) * extra
    )


if __name__ == "__main__":
    print(__doc__)
    print("Import this module from build_world.py / build_battle.py /")
    print("build_pictures.py / build_title.py. It is not a standalone converter.")
    sys.exit(0)
