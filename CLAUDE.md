# CLAUDE.md — FM-1 Xenosynth (fork of Felucca)

Custom firmware for the M-VAVE FM-1: Felucca 1.8.6 (GPL-3.0, by Hügelton Instruments) plus **XEN**, an
additive engine of 16 sine partials in any equal division of any period, with a dissonance graph on screen.
The product name is **FM-1 Xenosynth**; the engine's short on-screen name stays `XEN`.

## Source of truth

- **`docs/xenosynth/SPEC.md`** — PRD and technical spec (music theory, controls, graph, engine, tests,
  milestones, decisions). Exported from the live doc linked at its top; when they differ, ask which wins.
- `docs/XEN.md` describes the engine **as implemented today** (the earlier layout: EDO / OCT / OVTN / DECAY
  with 0.002 ratio steps, DAMP / PARTS / LOCK / DICE on EDIT). The spec replaces that layout; update
  `docs/XEN.md` as milestones land.
- `XEN_FORK.md` — how the fork, scripts, GitHub workflow and installing on a real FM-1 fit together.

## Work plan (spec, "Milestones")

1. Engine remap: page-1 mapping (ratios in 5-cent steps between 1.741 and 2.378, 0.05 beyond, range 1.10–4.00;
   EDO 1–72; knob 4 = overtone decay over time, the existing DAMP code; spectral tilt moves to page 2),
   16 fixed partials, the eight factory presets in the spec's table, `tests/xen_test.c` updated.
2. Dissonance core: fixed-point curve (224 columns, cross pairs, exp table) + `tests/xen_diss_test.c`
   against `tools/xen/dissonance_reference.py`.
3. Screen and controls behind `FELUCCA_XENOSYNTH`: HOME graph (`GR_XEN`, replaces the scope), SELECT =
   Felucca's SEL_PAGE behaviour by default, PRESETS filtered by the track's engine, tracks 1–3 XEN and
   track 4 DRUM (SCL and EDIT were disabled here; restored 2026-12-23).
4. On the FM-1: CPU measurement, voice cap (at least 4, target 8). Needs the user and the hardware.
5. Page 2: spectral tilt, DICE, LOCK, decay shapes.

Decided (2026-12-22): "Sel" in the original brief meant the SCL button. Reversed (2026-12-23): SCL and EDIT work as in Felucca again.
The first goal is a browser demo: milestones 1–3, playable in the virtual FM-1 (GitHub Pages).

## Commands

```sh
tools/xen/test.sh        # quick host tests: XEN, every engine's renders (tests/golden.txt), UI ± ADPCM (~1 min)
tools/xen/emu.sh         # virtual FM-1 on http://localhost:8790/ (rebuilds when sources changed; needs emcc)
tools/xen/emu.sh --build # rebuild only
.venv/bin/python tools/xen/gen.py # build/gen (tables, fonts) without JieLi's toolchain
tools/xen/firmware.sh    # firmware package build/xenosynth-X.Y.Z.fwsc, identity FM-1_47XYZ (Docker Desktop on macOS)
.venv/bin/python tools/gen_xen_tables.py       # after changing XEN's ratio mapping or tables
.venv/bin/python tools/gen_xen_diss_tables.py  # after changing the dissonance tables
sh tests/run_tests.sh    # Felucca's full suite: only after a firmware build (./build.sh)
```

Setup on macOS: `/opt/homebrew/bin/python3.12 -m venv .venv && .venv/bin/pip install Pillow fonttools numpy`, `brew install emscripten gh libraqm` (the system python3 is 3.9, too old; the scripts use `.venv` when present).
Single tests: see `tools/xen/test.sh` for the exact `cc` lines (include paths: build/gen, firmware/src,
firmware/hal, firmware/bsp/chip, firmware/bsp/boards/fm1).

## Where things are

| Path | What |
|---|---|
| `firmware/src/eng_xen.c`, `eng_xen.h`, `xen_tables.h` | the XEN engine, its helpers for the graph (`xen_partials`, `xen_track_partials`) and its generated tables |
| `firmware/src/xen_diss.c`, `xen_diss.h`, `xen_diss_tables.h` | the fixed-point dissonance curve, scheduled a few columns per UI frame (tables: `tools/gen_xen_diss_tables.py`, committed; test.sh checks they are current) |
| `firmware/src/core.h` | build flags (`FELUCCA_XEN`, add `FELUCCA_XENOSYNTH` here), engine numbers (`ENGI_XEN` = 14) |
| `firmware/src/engines.c`, `params.c`, `category.c`, `favorites.c`, `fx.c`, `midi_control.c`, `ui_layer.c` | the per-engine tables XEN is wired into |
| `firmware/src/ui_input.c`, `ui.c`, `ui_graph.c`, `ui_draw.c` | knobs and buttons, pages (`page_turn`), HOME scope (to become the graph) |
| `tests/xen_test.c`, `tests/regress.c`, `tests/ui_test.c`, `tests/ui_render.c` | the tests the XEN work touches |
| `web/emu/` | Felucca's browser emulator (the virtual FM-1) |
| `firmware/engines/`, `firmware/bsp/` | git submodules (Felucca-Engines MIT, felucca-bsp MPL-2.0): **do not edit** |

## Rules for changes

- Engines and the audio path are **integer-only** (no float/double), like every Felucca engine: Q15 levels,
  32-bit phases, lookup tables made by Python generators at build time. The graph runs in the UI loop, never
  in the audio interrupt, and takes at most ~4 ms per UI frame.
- Every engine parameter is stored as a value from −64 to 127 (user presets); design mappings to fit.
- Xenosynth-only behaviour goes behind `FELUCCA_XENOSYNTH` (default 1 in this fork) so Felucca's behaviour and
  tests still build and pass with it at 0.
- After any engine change run `tools/xen/test.sh`. Other engines' renders in `tests/golden.txt` must stay
  unchanged; regenerate only XEN's (`GOLDEN_UPDATE=1`) and say so in the commit.
- UI changes: check `tests/ui_render.c` lint (all 10 palettes) and look at the screen in the virtual FM-1.
- Follow Felucca's style: C99, SPDX header, comments in full sentences that say why; keep upstream files'
  changes small so `tools/xen/sync_upstream.sh` rebases cleanly.
- Never install firmware on the user's FM-1 or push to GitHub without asking.

## Model notes

Dissonance: Sethares, min of amplitudes, D* 0.24, S1 0.0207, S2 18.96, C1 5, C2 −5, A1 −3.51, A2 −5.75;
two notes of the same timbre, 16 × 16 cross pairs, x axis = cents from 0 to the period, reference = track root.
Partials: f_n = f · n^log2(S); levels a_n(t) = n^−p · e^−k(n−1)t.
