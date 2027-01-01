#!/bin/sh
# Unified Milestone 1-3 host QA runner.
# Compiles host tests with ASan/UBSan, syntax-checks 3DS-only files against
# tests/stub, and runs hygiene checks. All fixtures are synthetic.
set -eu

ROOT="$(CDPATH= cd -- "$(dirname "$0")" && pwd)"
cd "$ROOT"

OUT="${TMPDIR:-/tmp}/fh_qa"
mkdir -p "$OUT"

CC="${CC:-gcc}"
CFLAGS="-Wall -Wextra -Werror -g -fsanitize=address,undefined"
HOST_SRC="source/events.c source/battle.c source/actors.c source/runtime.c \
source/gamedata.c source/msgtext.c source/rng.c source/save.c source/script.c \
source/lights.c source/audio.c source/followers.c source/tileswap.c"
LIBS="-lm"

fail() {
    echo "QA FAILED: $*" >&2
    exit 1
}

echo "== hygiene =="
if grep -n 'HELLO 3DS' source/ui.c >/dev/null; then
    fail "source/ui.c still draws HELLO 3DS"
fi
if grep -n '[^n]printf(' source/main.c >/dev/null; then
    fail "source/main.c still uses printf (use uiLog)"
fi
if grep -n 'consoleInit\|C2D_FontLoadSystem\|C2D_TextBuf' source/*.c source/*.h >/dev/null; then
    fail "forbidden console/system-font API is present"
fi
if ! grep -q 'TARGET		:=	fear_map' Makefile; then
    fail "Makefile TARGET is not fear_map"
fi
shebangs=$(grep -c '^#!/bin/sh' cia/build_cia.sh || true)
if [ "$shebangs" -ne 1 ]; then
    fail "cia/build_cia.sh body is duplicated or missing a shebang"
fi
if grep -n 'sdmc/3ds/fearmap' tests/*.c >/dev/null; then
    fail "host tests must not load converted game data from sdmc/"
fi
if grep -n 'sdmc/3ds/fearmap' tests/test_*.py >/dev/null; then
    fail "python tests must not load converted game data from sdmc/"
fi
if git rev-parse --is-inside-work-tree >/dev/null 2>&1; then
    tracked_data=$(git ls-files -- sdmc out output fearmap source/out build \
        fear_map.3dsx fear_map.cia fear_map.elf build.log \
        cia/banner.bnr cia/icon.icn cia/makerom.exe cia/bannertool.exe)
    if [ -n "$tracked_data" ]; then
        fail "converted game data or ignored build artifacts are tracked"
    fi
    if git ls-files | grep -E '\.(t3x|3dsx|cia|elf)$' >/dev/null; then
        fail "converted textures or 3DS build products are tracked"
    fi
fi
echo "hygiene ok"

echo "== host modules =="
$CC $CFLAGS -I source -fsyntax-only $HOST_SRC source/survival.c source/loot.c \
    source/combat.c tests/head_fixtures.c
$CC $CFLAGS -I source -c source/vorbis.c -o "$OUT/vorbis.o"

compile_run() {
    name="$1"
    shift
    echo "-- $name"
    # shellcheck disable=SC2086
    $CC $CFLAGS -I source -I tests "$@" $HOST_SRC $LIBS -o "$OUT/$name"
    "$OUT/$name"
}

echo "== host tests =="
compile_run test_head_destroy tests/test_head_destroy.c tests/head_fixtures.c
compile_run test_head_scan tests/test_head_scan.c tests/head_fixtures.c
compile_run test_player_route tests/test_player_route.c
compile_run test_saves tests/test_saves.c
compile_run test_script_plugin tests/test_script_plugin.c
compile_run test_equip tests/test_equip.c
compile_run test_common_lazy tests/test_common_lazy.c
compile_run test_audio tests/test_audio.c
compile_run test_parity tests/test_parity.c
compile_run test_parity2 tests/test_parity2.c
compile_run test_followers tests/test_followers.c
compile_run test_tileswap tests/test_tileswap.c

echo "== vorbis parse =="
if ! command -v ffmpeg >/dev/null 2>&1; then
    fail "ffmpeg is required to generate the synthetic silent OGG"
fi
ffmpeg -y -f lavfi -i anullsrc=r=22050:cl=mono -t 0.15 -c:a libvorbis \
    "$OUT/silence.ogg" >/dev/null 2>&1
$CC $CFLAGS -I source tests/test_vorbis.c "$OUT/vorbis.o" $LIBS -o "$OUT/test_vorbis"
"$OUT/test_vorbis" "$OUT/silence.ogg"

echo "-- test_texguard"
$CC $CFLAGS -I tests/stub -I source tests/test_texguard.c \
    source/pictures.c source/charsprites.c source/battlegfx.c $LIBS -o "$OUT/test_texguard"
"$OUT/test_texguard"

echo "== 3DS stub syntax =="
STUB="-I tests/stub -I source"
for f in source/main.c source/ui.c source/pictures.c source/charsprites.c \
         source/battlegfx.c source/followers.c source/tileswap.c; do
    echo "-- syntax $f"
    $CC -Wall -Wextra -Werror -fsyntax-only $STUB "$f"
done
echo "-- syntax source/audio.c (__3DS__)"
$CC -Wall -Wextra -Werror -fsyntax-only -D__3DS__ $STUB source/audio.c

echo "== python tests =="
if ! command -v python3 >/dev/null 2>&1; then
    fail "python3 is required for the conversion-pipeline tests"
fi
if ! python3 -c 'import PIL' >/dev/null 2>&1; then
    fail "Pillow is required for the conversion-pipeline tests (python3 -m pip install pillow)"
fi
python3 -m unittest discover -s tests -p 'test_*.py' -v

echo "== animations Python→C contract =="
CONTRACT="$OUT/anim_contract"
rm -rf "$CONTRACT"
mkdir -p "$CONTRACT/data" "$CONTRACT/battle"
python3 - "$CONTRACT" <<'PY'
import json, os, sys
root = sys.argv[1]
# Invented animation names only; no game assets.
anims = [
    None,
    {
        "id": 7,
        "name": "TestAnim",
        "frames": [{}, {}, {}, {}, {}, {}],
        "timings": [
            {
                "frame": 1,
                "flashScope": 0,
                "se": {"name": "TestSlash", "volume": 85, "pitch": 100, "pan": 0},
            },
            {
                "frame": 2,
                "flashScope": 2,
                "flashColor": [255, 40, 40, 180],
                "flashDuration": 10,
                "se": None,
            },
        ],
    },
]
with open(os.path.join(root, "data", "Animations.json"), "w", encoding="utf-8") as f:
    json.dump(anims, f)
PY
python3 export_animations.py "$CONTRACT/data" "$CONTRACT/battle"
if ! grep -q "$(printf 'A\t7\t')" "$CONTRACT/battle/animations.txt"; then
    fail "export_animations.py did not write tab-separated A records"
fi
"$OUT/test_parity" "$CONTRACT/"

echo "QA PASSED"
