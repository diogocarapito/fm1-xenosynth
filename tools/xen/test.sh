#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# The quick host tests for the XEN work (no toolchain): XEN itself, its dissonance curve, HOME's spectrum analysis, every
# engine's renders against tests/golden.txt, and the UI (engine lists, favourites, categories) with and without ADPCM.
# The full suite (tests/run_tests.sh) needs a firmware build first: the workflow runs it after one.
#   tools/xen/test.sh
set -e
cd "$(dirname "$0")/../.."
# A project .venv (Python 3.10+ with Pillow, fontTools, numpy) wins over the system python3.
[ -x .venv/bin/python ] && PY="${PYTHON:-.venv/bin/python}" || PY="${PYTHON:-python3}"
CC="${CC:-cc}"
OUT=build/host-xen
[ -f firmware/engines/src/felucca_engine.h ] || git submodule update --init
# (build/gen again when the palettes' or the fonts' generator is newer: the XENO palette, UI_XENO_RAMP, Terminus)
[ -f build/gen/felucca_tables.h ] && [ -f build/gen/ui_fonts_terminus.h ] && [ -z "$(find tools/gen_ui_palettes.py \
    tools/gen_aa_font.py tools/gen_aa_keycaps.py tools/bdf_raster.py -newer build/gen/ui_fonts.h)" ] || "$PY" tools/xen/gen.py
mkdir -p "$OUT" build/xen_demo
I="-Ibuild/gen -Ifirmware/src -Ifirmware/hal -Ifirmware/bsp/chip -Ifirmware/bsp/boards/fm1"
fail=0
run() { what=$1; shift; if "$@" > "$OUT/last.log" 2>&1; then echo "ok    $what"; else echo "FAIL  $what"; tail -20 "$OUT/last.log"; fail=1; fi; }

$CC -O2 -w $I -o "$OUT/xen_test" tests/xen_test.c -lm
run "XEN: ratio mapping, ranges, presets, partial pitches, levels, decay, keys, DICE, text, renders (build/xen_demo)" "$OUT/xen_test" build/xen_demo
# The dissonance curve: its tables as committed = what the generator makes now; the reference's expected values
# (tools/xen/dissonance_reference.py, numpy) into build/, then the fixed-point curve against them.
"$PY" tools/gen_xen_diss_tables.py "$OUT/xen_diss_tables.h" > /dev/null
run "XEN dissonance tables: firmware/src/xen_diss_tables.h up to date (tools/gen_xen_diss_tables.py)" \
    cmp "$OUT/xen_diss_tables.h" firmware/src/xen_diss_tables.h
"$PY" tools/xen/dissonance_reference.py --test-header "$OUT/xen_diss_ref.h"
$CC -O2 -w -Ifirmware/src -I"$OUT" -o "$OUT/xen_diss_test" tests/xen_diss_test.c -lm
run "XEN dissonance curve: 20 settings against the double-precision reference, scheduling" "$OUT/xen_diss_test"
# HOME's SPECTRUM and SPECTROGRAM: their tables as committed, then the fixed-point FFT against a double-precision DFT
"$PY" tools/gen_xen_spec_tables.py "$OUT/xen_spec_tables.h" > /dev/null
run "XEN spectrum tables: firmware/src/xen_spec_tables.h up to date (tools/gen_xen_spec_tables.py)" \
    cmp "$OUT/xen_spec_tables.h" firmware/src/xen_spec_tables.h
$CC -O2 -w -Ifirmware/src -o "$OUT/xen_spec_test" tests/xen_spec_test.c -lm
run "XEN spectrum: the 2048-point FFT against a double-precision DFT (sines, two tones, the bass, loud, silence), columns, halves, views" "$OUT/xen_spec_test"
$CC -O2 -w $I -o "$OUT/regress" tests/regress.c -lm
run "every engine's renders = tests/golden.txt" "$OUT/regress" tests/golden.txt tests/cpu_baseline.txt
$CC -O1 -w $I -o "$OUT/ui_test" tests/ui_test.c -lm
run "UI (FM-1 Xenosynth: power-on tracks, HOME graph and views, SELECT pages, PRESETS by engine, SCL / EDIT as Felucca's, OCT)" "$OUT/ui_test"
$CC -O1 -w -DFELUCCA_XENOSYNTH=0 $I -o "$OUT/ui_test_felucca" tests/ui_test.c -lm
run "UI with FELUCCA_XENOSYNTH=0: Felucca's behaviour, all of its checks" "$OUT/ui_test_felucca"
$CC -O1 -w -DFELUCCA_ADPCM=1 $I -o "$OUT/ui_test_adpcm" tests/ui_test.c -lm
run "UI with ADPCM (XEN then engine 15)" "$OUT/ui_test_adpcm"
# FM-1 Xenosynth's own package identity (FM-1_47 + the version's digits): build.py, the package marker, the site, and
# the handshake's answers (bsp/chip/ota.c: plain NAME_ and three digits, the body 01 query the whole; the loader's whole)
run "identity: build.py FM-1_47XYZ / FM-1_47000 (Felucca's at 0), package marker, make_site.py, fm1pkg.js" \
    "$PY" tests/xen_identity_test.py
$CC -O1 -w "-DFELUCCA_ID=\"FM-1_47186\"" "-DWANT_PLAIN=\"FM-1_471\"" -o "$OUT/xen_identity_test" tests/xen_identity_test.c
run "identity: the firmware answers FM-1_471 (M-UPGRADE), FM-1_47186 to the full query" "$OUT/xen_identity_test"
$CC -O1 -w -DFELUCCA_LOADER "-DFELUCCA_ID=\"ota-FM-1_900\"" -o "$OUT/xen_identity_ldr" tests/xen_identity_test.c
run "identity: the update loader answers ota-FM-1_900 (hosts find ota-FM-1)" "$OUT/xen_identity_ldr"
$CC -O1 -w -Ibuild/gen -DFELUCCA_XENOSYNTH=1 -o "$OUT/settings_test" tests/settings_test.c
run "settings: XENO once on settings another firmware (Felucca, an older Xenosynth) saved, the user's palette kept after" "$OUT/settings_test"
$CC -O1 -w -Ibuild/gen -DFELUCCA_XENOSYNTH=0 -o "$OUT/settings_test_felucca" tests/settings_test.c
run "settings with FELUCCA_XENOSYNTH=0: the palette as saved, Xenosynth's mark kept" "$OUT/settings_test_felucca"
# The UI renders (tests/ui_render.c): every screen in every palette, the XEN HOME graph's included, the layout lint
mkdir -p "$OUT/ui_new/ppm"
$CC -O1 -w "-DFELUCCA_VERSION=\"XEN\"" $I -Itests -o "$OUT/ui_render" tests/ui_render.c -lm
run "UI renders: layout lint over every screen and palette (the XEN graph, SPECTRUM, SPECTROGRAM)" \
    "$OUT/ui_render" "$OUT/ui_new"
[ $fail -eq 0 ] && echo "xen tests: all ok" || { echo "xen tests: FAILED"; exit 1; }
