#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# The virtual FM-1: builds the browser emulator (web/emu) with this fork's firmware sources, XEN included,
# and serves it on http://localhost:8790/.
#   tools/xen/emu.sh            rebuild if a source is newer than build/emu, then serve
#   tools/xen/emu.sh --build    rebuild (always), don't serve
# Serving a ready build/emu needs only Python 3. Building needs Python 3 with Pillow and fontTools and
# Emscripten (macOS: brew install emscripten; pip3 install Pillow fonttools).
set -e
cd "$(dirname "$0")/../.."
# A project .venv (Python 3.10+ with Pillow, fontTools, numpy) wins over the system python3.
[ -x .venv/bin/python ] && PY="${PYTHON:-.venv/bin/python}" || PY="${PYTHON:-python3}"
PORT="${PORT:-8790}"
WASM=build/emu/felucca.wasm

build=0
[ "$1" = "--build" ] && build=1
[ -f "$WASM" ] || build=1
if [ $build = 0 ] && [ -n "$(find firmware web/emu tests/hostsim.c tools/build.py tools/gen_xen_tables.py tools/gen_ui_palettes.py tools/gen_aa_font.py tools/gen_aa_keycaps.py tools/bdf_raster.py assets \
        -newer "$WASM" -type f 2>/dev/null | head -n 1)" ]; then
    build=1
fi

if [ $build = 1 ]; then
    "$PY" -c 'import PIL, fontTools' 2>/dev/null || { echo "emu: pip3 install Pillow fonttools"; exit 1; }
    command -v emcc >/dev/null 2>&1 || { echo "emu: no emcc. On macOS: brew install emscripten"; exit 1; }
    [ -f firmware/engines/src/felucca_engine.h ] || git submodule update --init
    # build/gen (tables, fonts, icons, samples): once, and again when the generator or the assets change
    if [ ! -f build/gen/felucca_tables.h ] || [ -n "$(find tools/build.py tools/gen_xen_tables.py tools/gen_ui_palettes.py tools/gen_aa_font.py tools/gen_aa_keycaps.py tools/bdf_raster.py assets \
            -newer build/gen/felucca_tables.h -type f 2>/dev/null | head -n 1)" ]; then
        "$PY" tools/xen/gen.py
    fi
    EMU_PREVIEW=0 sh web/emu/build.sh
fi

[ "$1" = "--build" ] && exit 0
echo "emu: the virtual FM-1 on http://localhost:$PORT/  (Ctrl-C stops it)"
( sleep 1; command -v open >/dev/null 2>&1 && open "http://localhost:$PORT/" ) &
exec "$PY" -m http.server -d build/emu --bind 127.0.0.1 "$PORT"
