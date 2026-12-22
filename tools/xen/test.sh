#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# The quick host tests for the XEN work (no toolchain): XEN itself, every engine's renders against
# tests/golden.txt, and the UI (engine lists, favourites, categories) with and without ADPCM.
# The full suite (tests/run_tests.sh) needs a firmware build first: the workflow runs it after one.
#   tools/xen/test.sh
set -e
cd "$(dirname "$0")/../.."
# A project .venv (Python 3.10+ with Pillow, fontTools, numpy) wins over the system python3.
[ -x .venv/bin/python ] && PY="${PYTHON:-.venv/bin/python}" || PY="${PYTHON:-python3}"
CC="${CC:-cc}"
OUT=build/host-xen
[ -f firmware/engines/src/felucca_engine.h ] || git submodule update --init
[ -f build/gen/felucca_tables.h ] || "$PY" tools/xen/gen.py
mkdir -p "$OUT" build/xen_demo
I="-Ibuild/gen -Ifirmware/src -Ifirmware/hal -Ifirmware/bsp/chip -Ifirmware/bsp/boards/fm1"
fail=0
run() { what=$1; shift; if "$@" > "$OUT/last.log" 2>&1; then echo "ok    $what"; else echo "FAIL  $what"; tail -20 "$OUT/last.log"; fail=1; fi; }

$CC -O2 -w $I -o "$OUT/xen_test" tests/xen_test.c -lm
run "XEN: ratio mapping, ranges, presets, partial pitches, levels, decay, keys, DICE, text, renders (build/xen_demo)" "$OUT/xen_test" build/xen_demo
$CC -O2 -w $I -o "$OUT/regress" tests/regress.c -lm
run "every engine's renders = tests/golden.txt" "$OUT/regress" tests/golden.txt tests/cpu_baseline.txt
$CC -O1 -w $I -o "$OUT/ui_test" tests/ui_test.c -lm
run "UI" "$OUT/ui_test"
$CC -O1 -w -DFELUCCA_ADPCM=1 $I -o "$OUT/ui_test_adpcm" tests/ui_test.c -lm
run "UI with ADPCM (XEN then engine 15)" "$OUT/ui_test_adpcm"
[ $fail -eq 0 ] && echo "xen tests: all ok" || { echo "xen tests: FAILED"; exit 1; }
