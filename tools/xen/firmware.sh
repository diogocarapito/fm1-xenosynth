#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# The firmware for a real FM-1, on this Mac (the GitHub workflow .github/workflows/xen.yml builds the same
# package in the cloud: download it from the run instead if you prefer).
#   tools/xen/firmware.sh            fetch what is missing, build build/xenosynth-X.Y.Z.fwsc
#   tools/xen/firmware.sh --serve    then serve the web installer for that package on http://localhost:8000/
# Needs: Docker Desktop running (the JieLi toolchain is Linux x86-64), Python 3 with Pillow and fontTools.
# Fetches once: JieLi's toolchain (~/.jieli/toolchain) and the AC79 SDK (~/fw-AC79_AIoT_SDK), as BUILDING.md.
set -e
cd "$(dirname "$0")/../.."
PY="${PYTHON:-python3}"
export JIELI_TOOLCHAIN="${JIELI_TOOLCHAIN:-$HOME/.jieli/toolchain}"
export AC79_SDK="${AC79_SDK:-$HOME/fw-AC79_AIoT_SDK}"

"$PY" -c 'import PIL, fontTools' 2>/dev/null || { echo "firmware: pip3 install Pillow fonttools"; exit 1; }
if [ "$(uname -s)" != Linux ] || [ "$(uname -m)" != x86_64 ]; then
    docker info >/dev/null 2>&1 || { echo "firmware: start Docker Desktop first"; exit 1; }
fi
[ -f firmware/engines/src/felucca_engine.h ] || git submodule update --init
[ -x "$JIELI_TOOLCHAIN/pi32v2/bin/clang" ] || sh tools/get_toolchain.sh "$(dirname "$JIELI_TOOLCHAIN")"
[ -f "$AC79_SDK/cpu/wl82/tools/uboot.boot" ] || git clone --depth 1 --branch AC79NN_SDK_V1.2.1_2023-12-13 \
    https://gitee.com/Jieli-Tech/fw-AC79_AIoT_SDK.git "$AC79_SDK"

# the version on the screen: upstream's, marked -xen (v1.8.6-xen); the package xenosynth-1.8.6.fwsc, identity FM-1_47186
# (tools/build.py: FM-1_47 and the version's digits, the fork's own)
VER=$(sed -n 's/^#define FELUCCA_VERSION "v\([^"]*\)".*/\1/p' firmware/src/felucca.c | head -n 1)
REL="${VER}-xen"
./build.sh --release "$REL"
PKG="build/xenosynth-$VER.fwsc"
echo "firmware: $PKG"

if [ "$1" = "--serve" ]; then
    rm -rf build/site
    "$PY" web/make_site.py "$PKG" "$VER" build/site
    echo "firmware: the installer for $VER on http://localhost:8000/webapp/installer/ (Chrome or Edge; Ctrl-C stops it)"
    ( sleep 1; command -v open >/dev/null 2>&1 && open "http://localhost:8000/webapp/installer/" ) &
    exec "$PY" -m http.server -d build/site --bind 127.0.0.1 8000
fi
