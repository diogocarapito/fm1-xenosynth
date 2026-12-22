# XEN — additive xenharmonic engine

Pure-sine additive synthesis in any equal division of any period, with a
stretchable partial series: 16 sine partials a voice. Source:
`firmware/src/eng_xen.c`; the numbers other code needs (ratios, cents, the
starting partials) are declared in `firmware/src/eng_xen.h`. The design is
`docs/xenosynth/SPEC.md`; this page describes what is implemented now
(Milestone 1, the engine remap).

## HOME knobs (page 1)

| Knob | Card | Param | Range | Default | Shows |
|---|---|---|---|---|---|
| 1 | **OCT** | `P_E1` octave ratio *R* (the period) | 1.100–4.000 | 2.000 | `2.000` |
| 2 | **DIV** | `P_E0` divisions of the period *N* | 1–72 | 12 | `12 EDO` |
| 3 | **OVTN** | `P_E2` overtone ratio *S* (partial 2 ÷ partial 1) | 1.100–4.000 | 2.000 | `2.000`, `HARM` at 2.000 |
| 4 | **DECAY** | `P_E3` overtone decay *k* | 0–100 % | 16 % | `16 %` |

The two ratios are stored as −61..93:

| Stored | Ratio | Step |
|---|---|---|
| −61 … −49 | 1.10 … 1.70 | 0.05 |
| −48 … 60 | 1.741 … 2.378 (960 … 1500 cents) | 5 cents |
| 61 … 93 | 2.40 … 4.00 (3.000 at 73) | 0.05 |

0 is 2.000. Their cents come from a 155-entry table (`XEN_RATIO_C16`, 1/16
cent) and the shown ratio from a second one (`XEN_RATIO_MILLI`), both made by
`tools/gen_xen_tables.py`: no logarithm on the device.

The overtone decay sets how fast the upper partials die away while a note
sounds: *k* = 12 / 127 × value per second per partial index, so partial *n*
falls as e^−(n−1)kt. At 0 % every partial lasts as long as the note; at 100 %
partial 2 falls to a third in about 85 ms. The fundamental never decays.

## EDIT pages (until the Xenosynth UI replaces them)

- **TUNE**: DIV (EDO), OCT, OVTN, DECAY (stored order `P_E0..P_E3`)
- **SPEC**: TILT, –, LOCK, DICE

**TILT** (`P_E4`, page 2 in the spec): the spectral tilt *p* = 0.05 × value,
0.00–4.00, default 1.00 (shown `1.00`): partial *n* starts at n^−p. 1.00 is the
1/n balance of a sawtooth, 0.00 starts all partials equal.

`P_E5` is unused (it was PARTS: there are always 16 partials).

**LOCK ON** makes OVTN follow OCT, so the timbre is stretched exactly like the
tuning (Sethares' matched timbre: stretched chords stay consonant).

**DICE**: one detent right (**ROLL**) is a new random sound; one detent left
(**NUDGE**) changes the current one a little. It springs back to "-". The sound
it made lives in the other values, so **SAVE** keeps it as a user preset. ROLL
picks 5–31 EDO, R 2.000 (3 in 10) or 1.83–2.22, S 1.95–2.29 (or, 1 in 4,
2.31–3.45), decay 0–46 %, tilt 0.35–2.20, LOCK 4 in 10; NUDGE moves R by
5 cents, S by up to 10 cents, decay and tilt a little, EDO by one now and then.

## Formulas

    note k:       f   = C4 · R^((k − 60) / N)
    partial n:    f_n = f · n^log2(S)
    level:        a_n(t) = n^−p · e^−k(n−1)t,  the 16 starting levels normalised to sum to 1

The keys play steps from C4 + ROOT; OCT UP / DOWN move by one period (N steps).
MIDI notes in are steps too (note 60 = C4, each note one step).

Pitch: every partial within 0.5 cent (`tests/xen_test.c` checks 270 partials
across 20 tunings, EDO 1 to 72 and ratios 1.100 to 4.000; worst about 0.3 cent).
Starting levels within 0.1 dB of n^−p, the decay within 0.1 dB of e^−(n−1)kt.
Partials above the pitch table's top (~12.9 kHz) are left out; the levels are
normalised over all 16, so a high note is not louder than a low one.

## For the dissonance graph (`eng_xen.h`)

    int32_t xen_ratio_c16(int32_t v);    /* stored ratio -> cents, 1/16 cent (2.000: 19200) */
    int32_t xen_ratio_milli(int32_t v);  /* stored ratio -> ratio × 1000 (2.000: 2000) */
    void xen_partials(int32_t s_v, int32_t tilt_v, uint16_t *lvl, int32_t *c16);
    int32_t xen_track_partials(const int16_t *p, uint16_t *lvl, int32_t *c16);

`xen_partials` fills the 16 starting levels (Q15, summing to 32767) and pitch
offsets above partial 1 (1/16 cent) exactly as a voice starts with them;
`xen_track_partials` does it for a track's values (LOCK honoured) and returns
cents(R). All are `static` (Felucca compiles everything as one unit).

## Factory presets

| # | Name | R | N | S | Decay | Tilt | Category |
|---|---|---|---|---|---|---|---|
| 1 | HARMONIC 12 | 2.000 | 12 | 2.000 | 16 % | 1.00 | keys |
| 2 | STRETCH 12 | 2.000 | 12 | 2.047 | 16 % | 1.00 | keys |
| 3 | 10 OF 2.10 | 2.101 | 10 | 2.101 | 20 % | 1.00 | keys |
| 4 | BOHLEN PIERCE | 3.000 | 13 | 3.000 | 12 % | 0.80 | pad |
| 5 | 19 BELL | 2.000 | 19 | 2.351 | 39 % | 0.60 | pluck |
| 6 | SLENDRO 5 | 2.000 | 5 | 2.400 | 45 % | 0.55 | pluck |
| 7 | GLASS 7 | 1.949 | 7 | 1.949 | 8 % | 0.35 | pad |
| 8 | ORGAN 31 | 2.000 | 31 | 2.000 | 0 % | 1.40 | keys |

All with LOCK off (S stored explicitly). Envelopes and FX sends are those of
XEN's first presets.

## Building

    tools/xen/emu.sh                      # the virtual FM-1 on http://localhost:8790/
    tools/xen/test.sh                     # the quick tests, tests/xen_test.c included
    tools/xen/firmware.sh                 # the firmware package (Docker, JieLi toolchain, see XEN_FORK.md)
    python3 tools/gen_xen_tables.py       # only if you change the ratio mapping

`FELUCCA_XEN=0` builds without it. XEN is engine 14 (15 with `FELUCCA_ADPCM=1`);
user presets store the engine number, so keep that choice fixed. The layout
changed in Milestone 1: clear the emulator's saved data once if it holds XEN
sounds saved before.

## Still to do

- Milestone 3: the dissonance graph on HOME, the sustain-to-pluck bar on the
  DECAY card (the card shows the generic value bar for now), SELECT pages.
- On the hardware: `XEN_VCOST` (280) is scaled from host instruction counts
  against the other engines. Measure 8 voices × 16 partials on the FM-1.
- The web editor (web/) has its own engine list and does not show XEN yet.
