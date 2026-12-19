#!/bin/sh
# build_cia.sh - turns fear_map.elf into fear_map.cia for FBI.
# Run from the project folder (the one with the Makefile), after `make`:
#   sh cia/build_cia.sh
#
# Works on Linux and on Windows (devkitPro MSYS2). Looks for:
#   makerom / makerom.exe
#   bannertool / bannertool.exe
# next to this script or on PATH.
set -e
cd "$(dirname "$0")/.."
ROOT="$(pwd)"
TOOLS="$ROOT/cia"
export PATH="$TOOLS:$PATH"

# Prefer native binaries on Linux and .exe tools on Windows/MSYS2.
case "$(uname -s 2>/dev/null || echo unknown)" in
    MINGW*|MSYS*|CYGWIN*|Windows_NT) TOOL_NAMES_SUFFIX=".exe" ;;
    *) TOOL_NAMES_SUFFIX="" ;;
esac

find_tool() {
    name="$1"
    if [ -n "$TOOL_NAMES_SUFFIX" ]; then
        set -- "$name.exe" "$name"
    else
        set -- "$name" "$name.exe"
    fi
    for cand in "$@"; do
        # Linux/macOS: do not pick a Windows .exe sitting in cia/.
        if [ -z "$TOOL_NAMES_SUFFIX" ] && [ "${cand%.exe}" != "$cand" ]; then
            continue
        fi
        if [ -x "$TOOLS/$cand" ]; then
            printf '%s\n' "$TOOLS/$cand"
            return 0
        fi
        if command -v "$cand" >/dev/null 2>&1; then
            command -v "$cand"
            return 0
        fi
    done
    return 1
}

ELF="$ROOT/fear_map.elf"
[ -f "$ELF" ] || { echo "fear_map.elf not found - run make first"; exit 1; }

MAKEROM="$(find_tool makerom)" || {
    echo "makerom not found (put makerom or makerom.exe in cia/, or install it on PATH)"
    exit 1
}
BANNERTOOL="$(find_tool bannertool)" || {
    echo "bannertool not found (put bannertool or bannertool.exe in cia/, or install it on PATH)"
    exit 1
}

mkdir -p "$ROOT/romfs"   # makerom expects a RomFS folder (it can stay empty)
"$BANNERTOOL" makebanner -i "$ROOT/cia/banner.png" -a "$ROOT/cia/silence.wav" -o "$ROOT/cia/banner.bnr"
"$BANNERTOOL" makesmdh -s "F&H 3DS port" -l "Personal homebrew port" -p "homebrew" \
    -i "$ROOT/cia/icon.png" -o "$ROOT/cia/icon.icn"

# Unique ID is in the homebrew range (0xFF000-0xFFFFF); change it if it
# clashes with another title you have installed.
"$MAKEROM" -f cia -o "$ROOT/fear_map.cia" -target t -exefslogo \
    -elf "$ELF" -rsf "$ROOT/cia/app.rsf" -icon "$ROOT/cia/icon.icn" -banner "$ROOT/cia/banner.bnr" \
    -DAPP_TITLE="FHPort" -DAPP_PRODUCT_CODE="CTR-H-FHPT" \
    -DAPP_UNIQUE_ID=0xFF3A7 -DAPP_ENCRYPTED=false -DAPP_USE_ON_SD=true \
    -DAPP_CATEGORY=Application -DAPP_ROMFS="$ROOT/romfs" \
    -DAPP_SYSTEM_MODE=64MB -DAPP_SYSTEM_MODE_EXT=Legacy \
    -DAPP_MEMORY_TYPE=Application -DAPP_CPU_SPEED=268MHz -DAPP_VERSION_MAJOR=1 \
    -DAPP_ENABLE_L2_CACHE=false

echo "built fear_map.cia"
