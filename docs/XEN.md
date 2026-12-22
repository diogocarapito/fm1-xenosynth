# XEN — additive xenharmonic engine

Pure-sine additive synthesis in any equal division of any period, with a
stretchable partial series. Source: `firmware/src/eng_xen.c`.

## HOME knobs (the four main parameters)

| Knob | Param | Range | Meaning |
|---|---|---|---|
| 1 | **EDO** | 1–99 | divisions of the period; one key = one step |
| 2 | **OCT** | 1.488–4.081 | the period as a ratio (2.000 = octave, 3.000 = tritave) |
| 3 | **OVTN** | 1.488–4.081 | partial 2 ÷ partial 1 (2.000 = harmonic series) |
| 4 | **DECAY** | 0–100 % | spectral tilt: partial n has level n^−(3 × DECAY) |

OCT and OVTN move in 0.002 steps between 1.920 and 2.080, then in coarser steps
(0.023 above, 0.018 below). 3.000 is exactly reachable for Bohlen–Pierce.

## EDIT pages

- **TUNE**: EDO, OCT, OVTN, DECAY
- **SPEC**: DAMP (higher partials die faster), PARTS (1–16 sines), LOCK, DICE

**LOCK ON** makes OVTN follow OCT, so the timbre is stretched exactly like the
tuning (Sethares' matched timbre: stretched chords stay consonant).

**DICE**: one detent right (**ROLL**) is a new random sound; one detent left
(**NUDGE**) changes the current one a little. It springs back to "-". The sound
it made lives in the other values, so **SAVE** keeps it as a user preset.

## Formulas

    note k:     f   = C4 · OCT^((k − 60) / EDO)
    partial n:  f_n = f · n^log2(OVTN)

The keys play steps from C4 + ROOT; OCT UP / DOWN move by one period (EDO steps).
MIDI notes in are steps too (note 60 = C4, each note one step).

Pitch accuracy: every partial within 0.5 cent (tests/xen_test.c checks 191
partials across 15 tunings).

## Building

    tools/xen/emu.sh                      # the virtual FM-1 on http://localhost:8790/
    tools/xen/test.sh                     # the quick tests, tests/xen_test.c included
    tools/xen/firmware.sh                 # the firmware package (Docker, JieLi toolchain, see XEN_FORK.md)
    python3 tools/gen_xen_tables.py       # only if you change the ratio mapping

`FELUCCA_XEN=0` builds without it. XEN is engine 14 (15 with `FELUCCA_ADPCM=1`);
user presets store the engine number, so keep that choice fixed.

## Still to check on the hardware

- CPU: `XEN_VCOST` (280) is scaled from host instruction counts against the
  other engines. Measure 8 voices × 16 partials on the FM-1 and lower PARTS
  or the cost if it drops notes.
- The web editor (web/) has its own engine list and does not show XEN yet;
  edit it on the device.
