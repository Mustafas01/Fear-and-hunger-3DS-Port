# F&H 3DS Port

An unofficial, fan-made engine that runs **Fear & Hunger** on the Nintendo 3DS, written in C with devkitPro (libctru + citro2d).

It works like an RPG Maker MV runtime: a set of PC scripts converts the data from **your own copy** of the game into 3DS-friendly files, and the engine on the 3DS plays them. Maps, events, cutscenes, pictures, enemies, skills and battles all come from the game's own data.

> **This repository contains no game content.** No maps, text, images or audio from the game are included or distributed. You need a legitimately purchased copy (e.g. on Steam) to generate the data yourself. Please don't share converted game data or builds bundled with it.

---

## Features

**World**
- Every map with all 4 tile layers, autotiles (floors, walls, waterfalls), animated water and upper-layer tiles
- Map transfers, with each map stored in its own folder on the SD card
- Map events drawn with their own sprites, in the correct layer and depth order
- Event movement following RPG Maker MV: random wander, approach the player, custom routes and Set Move Route. Speed, frequency and step animation all work.
- Enemies that chase you and force the encounter when they touch you

**Events**
- A resumable interpreter with one interpreter per parallel event, like MV
- Conditional branches, loops, labels and common events
- Actor branches for class, skill, weapon and armor, plus timer start/stop and timer branches
- Break Loop exits event processing when there is no enclosing loop, matching MV
- Switches, variables and self switches, with self switches tracked per map
- Show Text and Show Choices, including the YEP message codes and speaker name boxes
- The gab window and the name input, which uses the 3DS system keyboard
- Pictures: show, move, tint and erase, plus screen tint, fade, flash and shake
- Player transparency, menu lock, and Change Battle Back
- Weather (rain, storm, snow) and Scroll Map on the top screen
- Show Animation / Show Battle Animation play SE and screen-flash cues from `battle/animations.txt`
- Party changes, actor names, nicknames and sprites, items, gold, HP/MP/EXP/level/states
- Game Over and Return to Title
- Saving and loading four SD-card slots; Change Save Access can lock Save while Load stays available
- Player move routes in cutscenes
- Audio: streamed BGM/BGS, ME with BGM pause/resume, and SE

**Battles**
- Front-view battles built from the game's own troops, enemies, skills, items and states
- Body-part targeting: each part is its own troop member, as in the original
- Head destruction follows the troop events: death-resist states keep a torso up until the head-death page removes them
- Damage formula evaluator, hit/evade, variance, guard and state turn counts
- Enemy AI that uses each enemy's own action patterns and ratings
- Troop battle events with turn, HP%, switch and turn-end conditions
- Victory EXP, gold and drops, plus escape and defeat handling
- Battle BGM, victory ME, and battle sound effects

**Menus**
- Title screen with the game's own art
- Inventory: use items with their real effects
- Skills: field-castable skills (MV occasion 0 or 2), ally targeting, MP/TP costs, and common-event effects
- Equipment screen: any party member, five MV slots, class restrictions, two-handed seals, locked slots, stat preview
- Status: name, nickname, level, EXP, HP/MP/TP, combat stats, gear, and active states
- Field HUD showing the leader's real HP/MP, using the game's own term names
- Script calls the game uses (`setCharacterImage`, `setBattlerImage`, `setFaceImage`, `setMaxHp`) and plugin commands for lighting, dash, gab, and choice text

**3DS**
- Built-in 5×7 bitmap font, which works on emulators without system font dumps
- Memory guards that free textures on real hardware; New 3DS speed-up
- Common events load on demand, so Old 3DS boot only reads a small trigger index
- Runs as `.3dsx` (Homebrew Launcher) or `.cia` (installable through FBI)
- Boot log warns when sidecar files or `dspfirm.cdc` are missing
- `convert_all.py` runs the full conversion pipeline in one step

## Status

The early game is playable. See [Known issues](#known-issues) for the remaining gaps.

---

## Requirements

| What | Why |
|---|---|
| Fear & Hunger (your own copy) | the source of all game data |
| [devkitPro](https://devkitpro.org) with devkitARM, libctru and citro2d | building the 3DS binary |
| Python 3.8+ and Pillow (`py -m pip install pillow`) | the conversion scripts |
| `ffmpeg` (optional) | converting BGM/BGS/ME/SE to streamed WAV; without it the exporter copies `.ogg` |
| `tex3ds` (comes with devkitPro) | converting images to 3DS textures |
| `dspfirm.cdc` on the SD card | 3DS audio; without it the game runs in silence |
| *(CIA only)* `makerom` and `bannertool` in `cia/` or on `PATH` | packaging the `.cia` (`.exe` on Windows, native binaries on Linux) |
| *(QR install only)* `py -m pip install qrcode[pil]` | `serve_cia.py` |

A 3DS with custom firmware (Luma3DS) and the Homebrew Launcher or FBI. Azahar or Citra work for testing on PC.

---

## 1. Convert your game data

Run these from the repository folder, with `GAME` set to your install. For example:
`C:\Program Files (x86)\Steam\steamapps\common\Fear & Hunger`

```bat
py build_world.py     "GAME" out                 :: maps, tilesets, events, sprites, actors, start position
py build_battle.py    "GAME" out                 :: enemies, troops, skills, states, battle images & scripts
py export_traits.py   "GAME/www/data" out/battle :: state-resist traits used by body-part battles
py build_pictures.py  "GAME" out                 :: event pictures (cutscenes, menus)
py build_title.py     "GAME" out                 :: title screen art
py export_lights.py   "GAME/www/data" out        :: TerraxLighting notes -> maps/MapNNN/lights.txt
py export_equips.py   "GAME/www/data" out/battle :: class equip types, two-handed seals, locked slots
py export_common.py   "GAME/www/data" out        :: common events + boot index
py export_audio.py    "GAME" out                 :: BGM/BGS/ME/SE, system cues, map autoplay
py export_animations.py "GAME/www/data" out/battle :: SE and flash cues for Show Animation
py export_tilesets.py   "GAME/www/data" out        :: Change Tileset flags, sheets and textures
```

`convert_all.py` runs the full pipeline in order: world, battle, pictures, title, then the sidecar exporters. It accepts the game root, finds `www/data` or `data`, and writes the same files in the right folders:

```bat
py convert_all.py "GAME" out
py convert_all.py "GAME" out --skip-audio
py convert_all.py "GAME" out --check-only
```

`--skip-audio` leaves audio conversion for a later pass. `--check-only` verifies an existing `out` folder and exits non-zero if a required file is missing.

Order matters: run `build_world.py` before `build_battle.py`, which adds battle backgrounds to each map folder. Run `export_audio.py` (or `convert_all.py` without `--skip-audio`) after the maps exist so each `maps/MapNNN/` folder gets `audio.txt`. `build_events.py` has to sit next to these scripts because they import it. Image conversion needs Pillow. If `tex3ds` is on `PATH` it is used; otherwise the scripts write `.t3x` themselves.

`export_common.py` rebuilds `common_compiled.bin` and writes `common_index.bin`. Existing `common_compiled.bin` files still load; the engine scans them at boot if the index is missing. Re-run the exporter for the faster Old 3DS startup.

`export_animations.py` writes `battle/animations.txt`: each animation id, frame count, and its SE / flash timing cues. Display names and sprite frames are omitted. The engine loads this file for Show Animation (212) and Show Battle Animation (337).

### Change Tileset data

`export_tilesets.py` scans every map event page, common event and troop event for **Change Tileset (282)**, whose parameter 0 is the target tileset ID. It exports each distinct target once. Existing compiled events already preserve the command and its parameter. Run it after `build_world.py` so it can reuse existing shared textures if needed.

All paths below are relative to the converted output root (`sdmc:/3ds/fearmap/` on the SD card). Text files use UTF-8 and LF line endings.

- `tilesets/swaps.txt`: one `<mapId><TAB><tilesetId>;<tilesetId>...` row per map containing direct Change Tileset commands. IDs are unpadded decimal numbers. Map rows are sorted numerically, and each row's unique tileset IDs are sorted numerically. A final `*` row lists global targets from common and troop events. There is no header; empty rows are omitted, so a game without swaps produces an empty file. For preload planning, combine the current map's row with the `*` row.
- `tilesets/tileset_<id>.bin`: exactly 8,192 little-endian `uint16` flags, indexed by MV tile ID, with no header (16,384 bytes). This is identical to `maps/MapNNN/flags.bin`. Short MV arrays are zero-padded and arrays longer than 8,192 are truncated, as in `convert_map.py`.
- `tilesets/tileset_<id>_sheets.txt`: exactly nine lines in the same order as `maps/MapNNN/sheets.txt`: **A5, B, C, D, E, A2, A4, A1, A3**, corresponding to engine sheet slots 0–8. Each line contains an image basename without its extension. `-` means an empty slot.
- `tilesets/<imageName>.t3x`: shared texture loaded by the existing world-mode loader. PNG and encrypted RPGMVP images use the same conversion as `build_world.py`: half-size BOX resize, padding to power-of-two dimensions, and `build_events.convert_image_to_t3x` (`tex3ds` when it is on `PATH`, otherwise the built-in `.t3x` writer). Shared images are converted once per run.

If `img/tilesets/` is entirely absent, the exporter writes flags and metadata and warns about unavailable textures. If an individual image is missing, or Pillow is unavailable, an existing nonempty converted texture is reused; otherwise conversion fails. `convert_all.py --check-only` requires all metadata and, when `img/tilesets/` exists, the required textures. Re-exporting removes stale tileset flag and sheet files but preserves shared textures used by `build_world.py`.

On event 282, the engine loads the files named by parameter 0 into its current flag array and nine tileset texture slots, leaving the player sprite untouched. Map transfers restore the destination map's normal data; saved games must also store the active tileset ID to restore a changed tileset.

Copy everything in `out\` to the SD card at **`/3ds/fearmap/`**:

```
sdmc:/3ds/fearmap/
├── maps/MapNNN/        map.bin, flags.bin, events_compiled.bin, sheets.txt, battleback.txt, audio.txt, lights.txt
├── tilesets/           shared .t3x textures, swaps.txt, tileset_<id>.bin, tileset_<id>_sheets.txt
├── characters/  pictures/  audio/
├── battle/             enemies, skills, traits, equips, animations.txt
├── common_compiled.bin  common_index.bin  actors.bin  actorchars.txt  start.txt
├── actors.txt items.txt weapons.txt armors.txt party.txt
└── player.t3x player.bin title.t3x title.txt
```

## 2. Build

In the devkitPro MSYS shell:

```sh
make clean && make            # -> fear_map.3dsx
sh cia/build_cia.sh           # -> fear_map.cia (optional)
```

Host tests (no devkitPro required):

```sh
./qa.sh
```

Hardware and emulator notes: [docs/QA_CHECKLIST.md](docs/QA_CHECKLIST.md).

## 3. Install

### Install the CIA with FBI over Wi-Fi (QR code)

The QR code is generated on your PC at install time. **It is not a permanent QR image in this README**: it contains your PC's local network address, and the PC must keep serving the CIA while the 3DS downloads it.

1. Build the CIA first (see [Build](#2-build)), so `fear_map.cia` exists in the repository's root folder.
2. On your PC, open PowerShell or Command Prompt in the repository folder and install the QR-code dependency once:

   ```bat
   py -m pip install "qrcode[pil]"
   ```

3. Start the local CIA server:

   ```bat
   py cia\\serve_cia.py fear_map.cia
   ```

4. The script creates and opens `fbi_qr.png`. Keep the terminal window open.
5. On the 3DS, open **FBI → Remote Install → Scan QR Code** and scan the QR code displayed on your PC.
6. Keep the PC and 3DS on the same Wi-Fi/LAN. If FBI cannot connect, allow Python through Windows Firewall on **Private networks**.
7. When installation finishes, return to the PC and press **Ctrl+C** to stop the server.

The QR image is generated locally beside the CIA and is ignored by Git, so it will not be committed to the repository. Only use this temporary server on a trusted local network.

### Other install options

- **Homebrew Launcher:** copy `fear_map.3dsx` to `sdmc:/3ds/`.
- **Getting the game data onto the SD card without removing it:** use [ftpd](https://github.com/mtheall/ftpd) with an FTP client such as FileZilla (port 5000). On a New 3DS you can also use *microSD Management*, which needs the Windows SMB1 client turned on temporarily.
- **Emulator:** put the data in Azahar's `sdmc/3ds/fearmap/` folder and open the `.3dsx`.

---

## Controls

| Field | |
|---|---|
| D-pad / Circle Pad | move |
| hold **B** | run |
| **A** | check / talk / open |
| **SELECT** | field menu (Items / Skills / Equip / Status) |
| **START** | save (Left/Right switches to load; Save stays locked when events disable it) |
| **L + B** | force-stop a stuck event (debug) |
| **L + R** | test battle (debug) |

| Battle | |
|---|---|
| D-pad | choose command / target |
| **A** / **B** | confirm / back |

---

## How it works

```
your copy of the game ──(PC scripts)──► converted data on SD ──► 3DS engine
     www/data/*.json                    compact .bin / .txt         C, citro2d
     www/img/** (decrypted)             .t3x textures
     www/audio/**                       streamed .wav / .ogg
```

| Module | Role |
|---|---|
| `main.c` | main loop, map rendering, input, map loading, screen flow |
| `events.c` | event file loader, page conditions, interpreters, characters and movement, pictures |
| `battle.c` / `battlegfx.c` | battle rules and flow / top-screen battle drawing |
| `actors.c` | levels, EXP curves, parameters, states, names, sprites |
| `runtime.c` | switches, variables, self switches, party, inventory |
| `msgtext.c` | message escape codes, word wrap, reflow |
| `pictures.c`, `charsprites.c` | texture caches for pictures and character sheets |
| `ui.c` | everything on the bottom screen, with its own bitmap font |
| `gamedata.c` | name tables and actor sprite table |
| `save.c` | versioned SD-card saves (`saves/slotN.sav`) |
| `script.c` | MV Script calls and plugin commands |
| `lights.c` | TerraxLighting darkness from exported `lights.txt` |
| `audio.c` | streamed BGM/BGS/ME/SE (`ndsp`; silent if DSP or files are missing) |

The engine follows RPG Maker MV's own rules: page selection, interpreter flow, move routes, battle formulas and troop event spans. Converted data comes out the same as the original, so changes should stay faithful to MV behaviour.

## Known issues

- Death-resist traits need `export_traits.py` (or `convert_all.py`) after a battle export; without `state_traits.txt`, a torso at 0 HP still falls immediately
- Lighting needs `export_lights.py` (or `convert_all.py`); without `lights.txt` maps stay fully lit
- Equipment restrictions need `export_equips.py` (or `convert_all.py`); without those files any class can wear any item
- Audio needs `export_audio.py` (or `convert_all.py`) and `dspfirm.cdc`; missing files or a missing DSP firmware dump play silence
- Show Animation plays exported SE and screen-flash cues; animation sprites are not drawn
- Boot logs missing `animations.txt`, `state_traits.txt`, `class_equips.txt`, and `dspfirm.cdc`; the game continues
- Desktop-only plugins (Steam achievements, FilterController shaders) are ignored so events keep running

## Credits

- The original game: **Fear & Hunger** by Miro Haverinen. Support the original!
- devkitPro, libctru, citro2d / citro3d and tex3ds
- makerom (Project_CTR), bannertool, FBI and ftpd by their respective authors

## License

The port's own code — the C engine under `source/`, the Python converters, scripts, and tests — is Copyright (C) 2026 Mustafas01 and licensed under the GNU General Public License v3.0 or later (`GPL-3.0-or-later`). See [LICENSE](LICENSE) for the full terms.

Forks and derivative works must keep this copyright notice, credit the original project with a link to https://github.com/Mustafas01/Fear-and-hunger-3DS-Port, and be released under the GPL as well.

This license does **not** cover Fear & Hunger or any of its assets. Those belong to their rights holders and must never be committed or distributed. Players have to convert their own legally owned copy of the game.

Vendored third-party files keep their own licenses. For example, `source/stb_vorbis.inl` is dual-licensed MIT / public domain by Sean Barrett; its original license header is unchanged. This repository does not vendor devkitPro, libctru, citro2d, or citro3d; those libraries stay under their own licenses when you install them to build the port.
