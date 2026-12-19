#!/usr/bin/env python3
"""Export audio from YOUR copy of Fear & Hunger for the 3DS engine.

Reads www/audio/{bgm,bgs,me,se} (and decrypts .rpgmvo / .rpgmvm when needed)
and writes streamed files the engine can play without loading a whole track:

  out/audio/bgm|bgs|me|se/<name>.wav   preferred (ffmpeg, 22050 Hz 16-bit)
  out/audio/.../<name>.ogg            copied if ffmpeg is missing
  out/audio/system.txt                title/battle/ME/SE names from System.json
  out/maps/MapNNN/audio.txt           map autoplay BGM/BGS
  out/audio/maps/MapNNN.txt           same data, if the map folder is absent

No audio is stored in the repository. Missing folders are skipped.

Usage:
  python export_audio.py "path/to/game" out
"""
import json
import os
import shutil
import subprocess
import sys

KINDS = ("bgm", "bgs", "me", "se")
AUDIO_EXTS = (".ogg", ".m4a", ".wav", ".rpgmvo", ".rpgmvm", ".ogg_", ".m4a_")


def jload(path):
    with open(path, encoding="utf-8-sig") as f:
        return json.load(f)


def find_www(game):
    if os.path.isdir(os.path.join(game, "www", "audio")):
        return os.path.join(game, "www")
    if os.path.isdir(os.path.join(game, "audio")):
        return game
    raise FileNotFoundError("www/audio not found under " + game)


def decrypt_rpgmv(data, key):
    buf = bytearray(data[16:] if len(data) > 16 else data)
    for i in range(min(16, len(buf))):
        buf[i] ^= key[i]
    return bytes(buf)


def locate_source(folder, name):
    if not name:
        return None
    for ext in (".ogg", ".m4a", ".wav", ".rpgmvo", ".rpgmvm"):
        path = os.path.join(folder, name + ext)
        if os.path.isfile(path):
            return path
    return None


def convert_one(src, dst_wav, dst_ogg, key):
    os.makedirs(os.path.dirname(dst_wav), exist_ok=True)
    raw_path = src
    tmp = None
    lower = src.lower()
    if lower.endswith(".rpgmvo") or lower.endswith(".rpgmvm"):
        data = decrypt_rpgmv(open(src, "rb").read(), key)
        tmp = dst_wav + ".src"
        with open(tmp, "wb") as f:
            f.write(data)
        raw_path = tmp
    ffmpeg = shutil.which("ffmpeg")
    ok = False
    if ffmpeg:
        cmd = [ffmpeg, "-y", "-i", raw_path, "-ac", "2", "-ar", "22050",
               "-sample_fmt", "s16", dst_wav]
        try:
            subprocess.run(cmd, check=True, stdout=subprocess.DEVNULL,
                           stderr=subprocess.DEVNULL)
            ok = os.path.isfile(dst_wav)
        except (subprocess.CalledProcessError, OSError):
            ok = False
    if not ok:
        # Keep a streamable original. The engine can decode .ogg with stb_vorbis.
        ext = ".ogg" if not lower.endswith(".wav") else ".wav"
        dest = dst_ogg if ext == ".ogg" else dst_wav
        if tmp:
            shutil.copyfile(tmp, dest)
        else:
            shutil.copyfile(src, dest)
        ok = True
    if tmp and os.path.isfile(tmp):
        os.remove(tmp)
    return ok


def spec_tuple(obj):
    obj = obj or {}
    name = obj.get("name") or "-"
    return name, int(obj.get("volume", 90)), int(obj.get("pitch", 100)), int(obj.get("pan", 0))


def export_audio(game, out_dir):
    www = find_www(game)
    data_dir = os.path.join(www, "data")
    system = jload(os.path.join(data_dir, "System.json"))
    key_hex = system.get("encryptionKey") or ("00" * 16)
    key = bytes.fromhex(key_hex)

    audio_out = os.path.join(out_dir, "audio")
    converted = 0
    missing = 0
    for kind in KINDS:
        src_dir = os.path.join(www, "audio", kind)
        if not os.path.isdir(src_dir):
            continue
        names = set()
        for fn in os.listdir(src_dir):
            stem, ext = os.path.splitext(fn)
            if ext.lower() in AUDIO_EXTS or fn.lower().endswith((".rpgmvo", ".rpgmvm")):
                names.add(stem)
        for name in sorted(names):
            src = locate_source(src_dir, name)
            if not src:
                missing += 1
                continue
            dst_wav = os.path.join(audio_out, kind, name + ".wav")
            dst_ogg = os.path.join(audio_out, kind, name + ".ogg")
            if convert_one(src, dst_wav, dst_ogg, key):
                converted += 1

    os.makedirs(audio_out, exist_ok=True)
    sys_path = os.path.join(audio_out, "system.txt")
    with open(sys_path, "w", encoding="utf-8") as f:
        for key_name in ("titleBgm", "battleBgm", "victoryMe", "defeatMe", "gameoverMe"):
            name, vol, pitch, pan = spec_tuple(system.get(key_name))
            f.write(f"{key_name} {name} {vol} {pitch} {pan}\n")
        sounds = system.get("sounds") or []
        for i, snd in enumerate(sounds):
            name, vol, pitch, pan = spec_tuple(snd)
            f.write(f"se {i} {name} {vol} {pitch} {pan}\n")

    maps_written = 0
    if os.path.isdir(data_dir):
        fallback = os.path.join(audio_out, "maps")
        os.makedirs(fallback, exist_ok=True)
        for fn in sorted(os.listdir(data_dir)):
            if not (fn.startswith("Map") and fn.endswith(".json") and fn != "MapInfos.json"):
                continue
            try:
                map_id = int(fn[3:6])
            except ValueError:
                continue
            mp = jload(os.path.join(data_dir, fn))
            bgm = spec_tuple(mp.get("bgm"))
            bgs = spec_tuple(mp.get("bgs"))
            auto_bgm = 1 if mp.get("autoplayBgm") else 0
            auto_bgs = 1 if mp.get("autoplayBgs") else 0
            body = (f"bgm {bgm[0]} {bgm[1]} {bgm[2]} {bgm[3]} {auto_bgm}\n"
                    f"bgs {bgs[0]} {bgs[1]} {bgs[2]} {bgs[3]} {auto_bgs}\n")
            map_dir = os.path.join(out_dir, "maps", f"Map{map_id:03d}")
            if os.path.isdir(map_dir):
                with open(os.path.join(map_dir, "audio.txt"), "w", encoding="utf-8") as f:
                    f.write(body)
            with open(os.path.join(fallback, f"Map{map_id:03d}.txt"), "w", encoding="utf-8") as f:
                f.write(body)
            maps_written += 1

    print("AUDIO EXPORT COMPLETE")
    print(f"Converted:  {converted}")
    print(f"Maps:       {maps_written}")
    print(f"System:     {sys_path}")
    if not shutil.which("ffmpeg"):
        print("ffmpeg not found: copied original .ogg/.wav instead of converting to WAV")
    if missing:
        print(f"Missing:    {missing}")


def main():
    if len(sys.argv) != 3:
        print('Usage: python export_audio.py "<game root>" <out folder>')
        sys.exit(1)
    export_audio(sys.argv[1], sys.argv[2])


if __name__ == "__main__":
    main()
