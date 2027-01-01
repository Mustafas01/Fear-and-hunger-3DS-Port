# Playtest checklist (Milestones 1–3)

Use this after `./qa.sh` is green. Converted game data stays on the SD card /
emulator `sdmc/3ds/fearmap/` and is never committed.

Record: build (`fear_map.3dsx` / `.cia`), device (Azahar, Citra, Old 3DS, New 3DS),
and whether `dspfirm.cdc` is present.

Real-hardware `ndsp` audio needs `sdmc:/3ds/dspfirm.cdc`, dumped via Rosalina.
The CIA keeps `APP_SYSTEM_MODE=64MB` for Old 3DS; New 3DS / New 3DS XL should
run in 124 MB mode (`APP_SYSTEM_MODE_EXT=124MB`) at 804 MHz with L2 cache on.

## Boot and data

- [ ] Title screen appears; New Game and Continue (if a save exists) work
- [ ] Missing `sdmc:/3ds/fearmap/` reports missing files on the amber status line, no hang
- [ ] Boot time on Old 3DS is acceptable with `common_index.bin` present
- [ ] Boot still works if `common_index.bin` is absent (FHEC scan fallback)
- [ ] Boot log warns when `battle/animations.txt`, `battle/state_traits.txt`, `battle/class_equips.txt`, or `dspfirm.cdc` is missing, and the game still starts
- [ ] New 3DS speed-up does not break Old 3DS timing

## Milestone 1 — field, battles, saves

- [ ] Walk, talk, autorun / parallel events, Show Text / Choices
- [ ] Player move route in a cutscene: player walks the route, Wait holds the event, then it resumes
- [ ] Body-part battle: destroy the watched head; troop event collapses the rest when the data says so
- [ ] Death-resist torso stays up at 0 HP until the head-death page removes the resist
- [ ] START save / load on slots 1–4; title Continue loads the same map, party, and position
- [ ] Saves from older slots (v1 / v2) still load after this build

## Milestone 2 — scripts, lighting, equipment

- [ ] Script image / Max HP changes stick after save and load
- [ ] `DisableDashing` blocks hold-B run; `EnableDashing` restores it
- [ ] Dark maps use `lights.txt`; player light, lamps (`Light on N`), Fire, Flashlight
- [ ] SELECT → Equip: party member L/R, five slots, class limits, two-hand seal, locked slot
- [ ] Event Change Equipment (including unequip) updates the bag and stats

## Milestone 3 — audio and common events

- [ ] Map BGM / BGS start on transfer; missing files stay silent
- [ ] Battle BGM, victory ME (BGM pauses then resumes), SE on hits
- [ ] Without `dspfirm.cdc`, the game runs in silence and does not freeze
- [ ] Autorun and parallel common events fire from their switches
- [ ] Calling a common event does not hitch for long on Old 3DS after the first parse

## MV parity batch 1

- [ ] Actor branches: Has Skill, Has Weapon, Has Armor, and class checks take the matching event path
- [ ] Change Transparency hides the player sprite; Change Menu Access blocks SELECT until the menu is enabled again
- [ ] Change Battle Back swaps the next fight's battlebacks
- [ ] Fadeout / Fadein, Flash Screen, and Shake Screen play and wait when the event asks
- [ ] Show Animation / Show Battle Animation play the exported SE and screen-flash cues from `battle/animations.txt`

## MV parity batch 2

- [ ] SELECT → Skills: field-castable skills (occasion 0/2) spend MP/TP, apply formulas/effects, and can launch a common event; battle-only skills stay greyed out
- [ ] Skills with single-ally scope ask for a party target when more than one member is present
- [ ] SELECT → Status: each party member shows name, nickname, level, EXP, HP/MP/TP, six combat stats, equipped gear, and active states
- [ ] Set Weather Effect draws rain / storm / snow on the top screen and clears for `none`
- [ ] Scroll Map pans the camera in the requested direction, then play resumes
- [ ] Change Nickname appears on the Status screen
- [ ] Change Save Access blocks START save (and Left/Right from save to load) while Load remains available
- [ ] Break Loop with no enclosing loop exits event processing instead of running later commands

## MV parity batch 3

- [ ] With a party of two or more, the other members walk in a line behind the leader and stay stacked after a transfer or load
- [ ] Change Player Followers (216) hides the line, then shows it again; the hide/show state survives save and load
- [ ] Gather Followers (217) walks everyone onto the player tile and the event waits until they arrive
- [ ] Change Tileset (282) swaps the map sheets and passability; walking and collision match the new tileset
- [ ] After a Change Tileset, START save / load restores the swapped tileset; a map transfer restores the destination map's own tileset
- [ ] Saves from older slots (v1 / v2 / v3) still load after this build

## Old 3DS memory / texture stress

- [ ] Cutscene picture thrashing: Show Picture many ids in a row; no crash, later pictures still appear
- [ ] Battle entry after a picture-heavy map: fight starts, sprites load or skip cleanly, return to field works
- [ ] Field → battle → field several times; GPU/linear memory on the boot log does not trend to zero
- [ ] Open inventory / equip / save UI during a long session; bottom screen stays drawn

## Hardware split

- [ ] Azahar or Citra: full checklist above
- [ ] Real Old 3DS: boot time, picture thrash, battle entry, audio with and without `dspfirm.cdc`
- [ ] Real New 3DS: same path at 804 MHz; confirm Old 3DS-only limits still hold when speed-up is off
