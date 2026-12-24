# XEN — additive xenharmonic engine

Pure-sine additive synthesis in any equal division of any period, with a
stretchable partial series: 16 sine partials a voice. Source:
`firmware/src/eng_xen.c`; the numbers other code needs (ratios, cents, the
starting partials) are declared in `firmware/src/eng_xen.h`. The design is
`docs/xenosynth/SPEC.md`; this page describes what is implemented now
(Milestones 1–3: the engine remap, the dissonance curve, the screen and
controls of the FM-1 Xenosynth).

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

The DECAY card shows the generic value bar: empty is sustain (every partial
lasts), full is pluck (the spec's sustain-to-pluck bar is that gauge).

## HOME pages 2 and 3 (SELECT)

**SELECT** steps HOME's pages (`XEN_HOME_PAGES` in `eng_xen.c`, a row of four
cards a page; the footer says `HOME 1/3`). HOME itself always opens page 1. Past
page 3 SELECT goes on as Felucca's SELECT PAGE round does: **MIXER**, **CLOCK**,
then HOME page 1 again (left: the other way, MIXER back to page 3). That is now
the way to MIXER and CLOCK on a XEN track, since HOME pressed on HOME steps the
graph's views (below); on track 4 (DRUM) SELECT is Felucca's HOME, MIXER, CLOCK
round.

| Page | Knob 1 | Knob 2 | Knob 3 | Knob 4 |
|---|---|---|---|---|
| 1 | OCT (*R*) | DIV (*N*) | OVTN (*S*) | DECAY (*k*) |
| 2 | TILT (*p*) | LOCK | **ALT** | **SKEW** |
| 3 | **DICE** | – | – | – |

![HOME page 2: TILT, LOCK, ALT +40 %, SKEW](xenosynth/screens/home_overtones_alt.png)
![HOME page 3: DICE](xenosynth/screens/home_page3_dice.png)
![SCOPE: ORGAN 31 at TILT 4.00, SKEW +60 %](xenosynth/screens/home_scope_skew.png)

### ALT (`P_E5`, knob 3 of page 2): alternating gaps

The gaps between successive partials alternate short-long-short-long. Every
second partial moves by *a* = value / 50 of a step of the series, so partial *n*
sits at index

    m_n = n − a  (n even),   m_n = n  (n odd),   f_n = f · m_n^log2(S)

- **Range** −45..45, shown as a signed percentage, 2 % a step: `+40 %` means the
  short gaps are 40 % shorter than a plain step and the long ones 40 % longer.
  At ±90 % (the ends) the short gap is a tenth of a step: no two partials ever
  meet or change order.
- **Direction**: right of 0 the first gap (partial 1 to 2) is the short one
  (short-long); left of 0 it is the long one (long-short). 0 is today's series,
  bit for bit.
- The fundamental stays put, and every pair of gaps is two plain steps, so
  OVTN's stretch is kept: the odd partials stay where they were; partial 2,
  an even one, is no longer at *S*.
- The levels (TILT, DECAY) still go by the partial's number *n*, so ALT moves
  pitches only.
- `eng_xen.c` `xen_index_log2` is the one place this asymmetry is made; another
  kind (a mode the knob might get later) would be another case there, and the
  voices, the graphs and the tests all go through it. log2 of the moved index
  comes from a 257-entry table (`XEN_LOG2M_Q16`, interpolated): pitches stay
  within 0.5 cent (`xen_test`: 141 partials, ALT −90..+90 %, worst 0.28 cent).
- **The graphs follow it**: OVERTONES and the SPECTRUM's partial marks take the
  moved partials from `xen_track_partials`; the DISSONANCE curve gets each
  partial's move as `xen_diss_in.shift_cq4` (`xen_track_shift`).

### SKEW (`P_E7`, knob 4 of page 2): asymmetric sine cycles

Each partial's cycle becomes two half-sines of different lengths: the short half
takes *d* = (1 − value / 50) / 2 of the cycle and is the taller one, the long
half takes the rest at *d* / (1 − *d*) of its height, so a cycle has no DC.

- **Range** −45..45, `+40 %` as for ALT: the short half 40 % shorter than half
  a cycle (*d* 0.30). At ±90 % it is 5 % of the cycle, a pulse-like wave.
- **Direction**: right of 0 the up half is the short, tall one; left of 0 the
  down half. 0 is the plain sine, bit for bit (the voices take the plain path;
  `tests/golden.txt` unchanged).
- **Loudness: make-up gain** (2026-12-24). A skewed cycle has *d* / (1 − *d*)
  of the sine's power (*d* the short half), so on its own SKEW made a partial
  quieter (RMS −1.8 dB at ±20 %, −3.7 dB at ±40 %, −6 dB at ±60 %, −13 dB at
  ±90 %). Each skewed partial is now raised by √((1 − *d*) / *d*), at most
  +6 dB: its RMS is the plain sine's (within 0.1 dB, `xen_test`) up to ±60 %,
  and at ±90 % it is 6.8 dB under it. The gain goes by the skew the partial
  actually gets (the alias rule's, below), so the high partials that stay
  sines get none. It is in the two halves' levels (`XEN_SKEW_AS / AL`), so it
  costs nothing a sample. Headroom: the taller half now peaks up to 2 × the
  plain sine's peak; a voice's sum stays under 2^16 (into `voice_amp`, the
  most its Q15 product takes; `xen_test` checks the bound over every TILT), and
  g × a_h and sine × level in `xen_skew_block` stay in 32 bits. Why not more:
  that bound, and the master limiter (`fx.c master_out`, the one the mix
  already has), which takes back what a peakier wave gains. Measured (host,
  MASTER at the top, notes held 1 s): ORGAN 31, one note, RMS −16.4 dBFS at
  SKEW 0, −16.1 / −17.2 / −16.8 at ±20 / 40 / 60 % (before: −17.8 / −20.7 /
  −22.7), −22.5 at ±90 % (−28.3); 8 notes, the limiter at −5.9 dB on average
  at SKEW 0 and −8.4 dB at ±60 %, so the chord comes out 1.3 dB under its
  plain sound (2 dB before) and the limiter does not pump more than at 0 (its
  swing, 3 dB, is the same). GLASS 7 (quieter, no limiting): −19.1 dBFS at 0,
  −19.2 .. −18.6 up to ±60 %. The spectral normalisation (the 16 levels sum to
  1) is unchanged.
- **Aliasing**: a skewed sine's harmonics fall as 1/h² (its slope breaks where
  the halves meet), and there are more of them the shorter the short half. The
  short half always lasts at least 6 samples (a half-sine of at most FS / 12,
  3.7 kHz): a partial at *f* keeps at most 50 (1 − 12 *f* / FS) of the knob's
  value, so C4's fundamental keeps up to 45 (90 %), 1 kHz 36, 2 kHz 23, and
  from 3.7 kHz up a partial is a plain sine. The harmonics that fold back over
  22 kHz stay about 30 dB or more under their partial (−40 dB at moderate
  settings). Worked out per partial when a note starts or a value changes
  (`xen_skew_at`), from the partial's own pitch; a partial bent so far up that
  its short half is under 2 samples plays the plain sine.
- **How** (`xen_skew_block`, integers only): half *h*'s own phase is
  (ph >> 16) · k_h + b_h, a 16-bit phase times the half's reciprocal
  (`XEN_SKEW_KS / KL`, made by `tools/gen_xen_tables.py`), the way FORMANT
  shapes its glottal pulse; 32-bit products only. Inside a half that phase
  steps by a precomputed increment, so a sample costs the plain sine's plus a
  test of its top bit; where it leaves its half, the phase and the half's level
  start again from the partial's phase, so rounding never adds up. Within
  −60 dB of the ideal shape (−72 dB at ±40 %, −60 dB at ±90 %), the duty within 0.002 of the
  cycle, no DC (`xen_test`).
- **Cost** (host, `cc -O2`, instructions per voice-sample, 8 notes held, the
  idle mix taken off): ORGAN 31 260 → 400 with all 16 partials skewed (notes
  36..59; 359 for 60..83, where the alias rule leaves the top partials plain);
  HARMONIC 12 108 → 149. SKEW at 0: unchanged (260 / 108; 330 / 130 before
  2026-12-24's `xen_sine` and paired partials, below). The make-up gain costs
  nothing a sample; ALT nothing either (it is worked out with the pitches).
- **The graphs do not show it**: DISSONANCE and OVERTONES model the 16
  partials as sines (their pitches and starting levels), so SKEW's harmonics
  and the lower fundamentals of skewed partials are not in them. SPECTRUM and
  SPECTROGRAM analyse the audio, so they show SKEW's harmonics as they sound.

### DICE (page 3)

DICE is an action, not a stored value: its card shows `-`, one detent right
(**ROLL**) makes a new random sound, one left (**NUDGE**) changes the current
one a little (`xen_dice_req`; the track's next audio block rolls and puts it
back to 0). A turn records no automation and takes no MIDI LEARN; the sound it
made is in the other values, so **SAVE** keeps it. ROLL also sets ALT in about
one roll of four (±8..40 %) and SKEW in one of five, gently (±6..24 %);
otherwise both 0. NUDGE moves ALT and SKEW a step where they are on.

### Storage (2026-12-23)

ALT and SKEW took the two stored slots DICE and the unused fifth one had:
`P_E5` (was PARTS, then unused and always 0) is ALT, `P_E7` (DICE, which springs
back to 0 within a block, so it is 0 in every saved sound) is SKEW. A user
preset or project saved before loads with ALT and SKEW at 0, the sound it had.
A MIDI LEARN entry or a matrix slot aimed at XEN's E8 (DICE) now reaches SKEW.
Sounds saved before Milestone 1's layout (PARTS in `P_E5`) were never supported
(clear the emulator's saved data, as below).

## HOME views (HOME pressed on HOME)

![DISSONANCE of HARMONIC 12, C E G struck one after another](xenosynth/screens/home_harmonic12_chord.png)
![OVERTONES of HARMONIC 12](xenosynth/screens/home_overtones_harmonic12.png)
![OVERTONES of 19 BELL](xenosynth/screens/home_overtones_19_bell.png)
![OVERTONES of 19 BELL, a key held a quarter second](xenosynth/screens/home_overtones_19_bell_decay.png)
![SPECTRUM of 19 BELL, a key held](xenosynth/screens/home_spectrum_19_bell.png)
![SPECTRUM of 19 BELL, three keys struck one after another](xenosynth/screens/home_spectrum_19_bell_chord.png)
![SPECTROGRAM of a 19 BELL arpeggio, then its chord struck one key after another](xenosynth/screens/home_spectrogram_19_bell.png)

**HOME pressed while on HOME** steps the graph under the cards, its name shown
a moment in the header: **DISSONANCE** (the graph below; XEN tracks only) →
**OVERTONES** (below; XEN tracks only) → **SCOPE** (Felucca's oscilloscope) →
**SPECTRUM** → **SPECTROGRAM** → back. On a track that is not XEN (track 4,
DRUM) the round is SCOPE → SPECTRUM → SPECTROGRAM. The view is a UI state (not
saved): it stays while other pages open and when the track changes;
DISSONANCE or OVERTONES chosen on a XEN track shows the scope on track 4 and
that view again on the XEN tracks. HOME pressed on any
other page goes HOME as before and never steps the view. With MENU > HOME
TRACKS on, HOME keeps Felucca's HOME, MIXER, CLOCK round (no view to step).
(`ui_xen.c` `xen_home_tap`, `ui_xen_spec.c`; the analysis `xen_spec.c`.)

- **OVERTONES** (`firmware/src/ui_xen_ovt.c`): the 16 partials of the selected
  track's sound as a line spectrum, worked out from its values (`eng_xen.c`
  `xen_track_partials`, `xen_track_atten`), not from the audio: it shows the
  timbre with no key held and follows KNOB 1–3, TILT and LOCK at once.
  - **x axis**: the partial's frequency ratio to the fundamental, log scale,
    fitted from 1 (x 12) to the 16th partial's 16^log2(*S*) (x 225), so the
    bars use the width for any *S* (1.46 times at *S* 1.10, 256 times at 4.00)
    and sit at the same places. Faint lines named under the plot: 1 2 4 8 …
    when the span is 8 times or more, 1 1.5 2 3 4 6 from 2 times, 1 1.2 1.4 …
    from 1.6 times, 1 1.1 1.2 … below.
  - **y axis**: the level in dB under the fundamental's, the loudest (the tilt
    lowers the others, the overtone decay never touches it): 0 dB at the top,
    −60 dB at the baseline, faint dotted lines every 12 dB.
  - **Bars**: 3 px wide. Felucca's palettes: THEME, the fundamental ACCENT;
    XENO: purple → pink → blue → turquoise from the fundamental up.
  - **Live**: while keys are held on the track, the levels of the lowest held
    note's voice as it sounds (`xen_voice_atten`: the tilt plus the decay so
    far, read from the voice), read every 4 UI frames (~15 Hz), the higher
    partials falling with DECAY; each bar's starting level stays above it as a
    faint column. With no key held, the starting levels.
  - **Labels**, two lines at a bar: the frequency ratio to the fundamental in
    the ratio labels' format (`1`, `2.35`, `10.2`, `256`), then the amplitude
    ratio *a*ₙ/*a*₁ in hundredths without the leading 0 (`1`, `.5`, `.33`,
    `.06`; under .005 `0`), live while keys are held. They take rows 24 px
    apart from the panel's top, as the held notes' labels do: a label takes
    the first of 3 rows where it fits (the stairs), lower partials first, right
    of its bar, or left at the right edge or when the right is blocked; never
    over another label, never within a pixel of another bar or another label's
    leader; a faint leader joins the row to the bar's top. A partial with no
    room has no label (HARMONIC 12: 1 2 3 4 6 9 13), nor one under −60 dB. The
    places come from the starting levels, so a decaying sound does not move
    them.
  - **Redraws**: the layout is worked out when *S*, TILT, LOCK or the track
    change; the panel is redrawn only when the values, the held notes or the
    live levels (a bar's height, an amplitude's text) change, at most ~15
    times a second while a note decays, never in silence. ~57 µs a redraw on
    the host. MENU > LARGE's strip: the bars only.
- **Signal**: the scope's (MENU > DISPLAY > SCOPE: OUT or MIX), at the full
  rate. While SPECTRUM or SPECTROGRAM shows, the audio side stores every
  sample in a 2048-sample ring (`fx.c` `xs_cap`: one store a sample, nothing
  else, and nothing at all while another view shows).
- **Analysis**, every other UI frame (the scope's pace): the ring's mean taken
  off, a Hann window, a 2048-point real FFT (a 1024-point complex one and the
  split; 46 ms, bins 21.5 Hz apart), the bins' power in dB from a log2 table,
  all in integers with 32-bit products only (`bsp/docs/CPU.md`). Within
  0.15 dB of a double-precision DFT above −70 dBFS (`tests/xen_spec_test.c`).
  Two equal tones resolve (a dip of 6 dB or more between them) from about
  2.8 bins apart, ~60 Hz: 100 Hz and 160 Hz show as two peaks, which 1024
  points merged into one. Each analysis is spread over two frames: the
  window and the first 9 of the FFT's 10 stages in one (`xs_begin`), the
  last stage, the split, the columns and the views in the next (`xs_end`),
  the frame that also redraws. The analyses start ~30 ms apart, so their
  46 ms windows overlap by about a third.
- **Axis**: 30 Hz to 16 kHz, log scale, on the dissonance graph's 224 columns;
  faint lines at 100 Hz, 1 kHz, 10 kHz, named under the graph. Below ~750 Hz
  bins are wider than columns (up to 25 columns a bin at 30 Hz): a column
  reads the parabola through three bins centred on the louder of the two bins
  either side of it, so a tone between bins peaks where it is and the curve
  has no step at a bin's edge. Higher up a column takes the loudest bin
  inside it.
- **Range**: 60 dB from the bottom to the top. The top follows the level as the
  scope auto-scales: 3 dB over the loudest column, in 6 dB steps, up at once,
  down a step after ~2 s with everything 9 dB under it, never under −24 dBFS.
- **SPECTRUM**: the levels as a filled curve (theme colour), fast up, falling
  0.75 dB a frame pair (~25 dB/s); the peaks held ~1 s as dots, then falling.
  On a XEN track with keys held, ACCENT marks at the 16 partials of each held
  note (C4 · *R*^((note − 60)/*N*) · *n*^log2(*S*), as the voices set them),
  so the stretched partials line up with the peaks: each note's marks on its
  row of the staircase below, its fundamental a bar with its ratio.
- **SPECTROGRAM**: a waterfall, the newest row at the top, a row every 4 UI
  frames (~60 ms; the loudest of its two analyses, as with 1024 points: the
  same rate), 47 rows of 2 px (~3 s).
  16 levels 4 dB apart on a ramp of the palette's colours: SURF → DIM → THEME
  → ACCENT, so it follows every palette (XENO: its own ramp, below). On a XEN track with keys held, a
  bar at each held note's fundamental with its ratio, as below.
- **Ratio labels** (all three views, XEN tracks, keys held;
  `firmware/src/ui_xen_notes.c`): each held note's fundamental has an ACCENT
  bar and, at its top, the note's frequency ratio:
  - **Relative to the lowest held note's fundamental**: the lowest reads `1`,
    the others the interval they make with it, from the notes' pitches as the
    keys tune them (the cents between the notes). In 12 EDO C E G read 1,
    1.26, 1.5; in 19 EDO six and eleven steps read 1.24 and 1.49. The three
    views show the same numbers.
  - **Format**: three significant figures, trailing zeros dropped: `1`,
    `1.26`, `1.5`, `10.2`, `24`, `131` (two decimals below 10, one below 100,
    then whole numbers). Worked in integers from the cents through the
    dissonance curve's exp2 table, rounded once (`xn_ratio_e4`,
    `xn_ratio_text`).
  - **Staircase**: up to **4** held notes, in the order they started (a
    chord's notes struck together count lowest first). The first note's label
    is on the panel's top row, each newer note's one row (11 px) lower, so
    labels never meet; rows 0–3 take the panel's y 0–43. A released note's
    row goes; the others keep their order and close up. A 5th note held gets
    no bar or label.
  - **Side**: in S (the smallest face), right of the bar, its ink a free pixel
    from it; left when the right would pass the plot's right edge, or would
    come within 2 px of another bar or tick and the left would not. The plot
    under a label is cleared, so it reads over the curve or the waterfall.
  - **The bars**: on the SPECTRUM and the SPECTROGRAM each note's bar is its
    row's height (11 px), at its fundamental's frequency (a fundamental below
    30 Hz: none); on the SPECTRUM the note's other 15 partials are 5 px marks
    on the same row. On the DISSONANCE graph: **Keys** below.
  - **Redraws**: the notes and the tuning (*N*, *R*; on the SPECTRUM *S* and
    LOCK too) are part of each view's signature: the labels are drawn only
    when the panel is redrawn anyway, so a held chord in silence still stops
    redrawing. Placing 4 labels at most takes a few text measurements and
    comparisons in the redraw; 6 B of `.bss`.
- **Redraws**: only when a level, a peak, the range, a row or the held notes move;
  in silence the views settle and stop redrawing.
- **Silence**: a capture ring of zeros skips the FFT (its bins are the
  floor the FFT of zeros gives), so a view at rest costs its columns only.
- **Cost**: ~21 µs and ~340 000 instructions an analysis on an Apple
  M-series host (`xen_spec_test`: `xs_begin` ~195 000, `xs_end` ~145 000), an
  estimated 1.1–2.8 ms on the FM-1's 360 MHz core (1.2–3 cycles a host
  instruction), so 0.65–1.6 ms in the frame with `xs_begin` and 0.5–1.2 ms in
  the one with `xs_end`; the panel's redraw ~50–60 µs on the host, like the
  piano roll's (to measure on the FM-1, milestone 4). RAM: 19 360 B in
  `.pool` (the ring 4 KiB, the analysis and the views' history 15 264 B: the
  bins' levels are written over the FFT's own buffer), ~24 B in `.bss`; was
  14 244 B with 1024 points.

## The dissonance graph (HOME)

![HOME on HARMONIC 12](xenosynth/screens/home_harmonic12.png)
![HOME on BOHLEN PIERCE](xenosynth/screens/home_bohlen_pierce.png)
![HOME on 19 BELL](xenosynth/screens/home_19_bell.png)

While the selected track plays XEN, HOME draws the dissonance curve of its
timbre in place of the oscilloscope (`firmware/src/ui_xen_graph.c`; the
numbers: `xen_diss.c`):

- **x**: one period, 0 to cents(*R*), 224 columns (x 8–231), so equal steps
  are evenly spaced. **y**: dissonance against the curve's own peak, 0 at the
  bottom. The curve uses the partials' levels at note start (tilt and LOCK
  count, the overtone decay does not) and all 16 partials.
- **Ticks**: one per step (*N* + 1) under the curve, the period's longest. A
  step within 6 cents of a dip is longer and in the palette's theme colour,
  the others MID; ticks closer than 3 px would keep only the accented ones
  long (with 224 columns that needs *N* > 74, so not within 1–72).
- **Dots** on the dips; the line under the ticks counts the steps in dips
  ("3 OF 12 STEPS IN DIPS"; unison is not counted, the period is).
- **Keys**: two or more keys held on the track: a cursor (ACCENT) at each
  interval above the lowest, within the period, and one at 0 for the lowest.
  At each cursor's top its note's ratio to the lowest (`1`, `1.26`, `1.5`;
  **Ratio labels** above): the cursor starts at its note's row of the
  staircase, each newer note's a row lower. The first 4 held notes, in the
  order they started; a note more than a period above the lowest is off the
  graph (no cursor, no label; the SPECTRUM and SPECTROGRAM still show it). One
  note alone: nothing (its `1` would only mark the left edge). MENU > LARGE's
  strip: the cursors as before, no labels.
- **Reference note**: the track's root, C4 + ROOT steps (as the keys play it).
- **Timing**: the UI loop starts the computation when *R*, *S*, the tilt,
  LOCK or the root change and works 64 columns a frame; the coarse curve is
  there in the first frame, the full one by the fourth, the old curve stays
  until then. *N* changes only the ticks, at once. The panel is redrawn only
  when the curve, the ticks or the keys held change. MENU > LARGE draws the
  curve and the ticks in its strip, without the count line.

## Controls (FM-1 Xenosynth, `FELUCCA_XENOSYNTH` = 1)

| Control | Does |
|---|---|
| HOME | on HOME: the graph's next view (DISSONANCE, OVERTONES, SCOPE, SPECTRUM, SPECTROGRAM); elsewhere HOME; held: the MENU |
| SELECT | HOME: XEN's pages, then MIXER and CLOCK (above); elsewhere the open menu's next page, as its button pressed again. MENU > CONTROL > SELECT BPM puts the tempo back on it |
| Tempo | GLO + SELECT, CLOCK (SELECT past HOME's pages and MIXER) KNOB 1, GLO + F4 TAP |
| PRESETS | the track's engine only: tracks 1–3 the eight XEN presets, then the user presets saved from XEN; track 4 the DRUM kits. The PRESETS page's ENG knob does nothing |
| ALGORITHM | the track |
| OCT− / OCT+ | the keys move by one period (*N* steps) |
| SCL, EDIT | Felucca's: SCL's pages (ROOT moves the keys by steps; XEN's keys skip the 12-note quantizer) and EDIT's (EDIT 1 / 2 = XEN's E0..E7: DIV OCT OVTN DECAY, TILT ALT LOCK SKEW; VOICE); held, their quick layers (EDIT + a key: the track's engine) |
| MIDI CC | Felucca's map (#103); on XEN CC74 is DECAY and CC71 SKEW (64 = 0) |
| Power-on | T1 HARMONIC 12, T2 19 BELL, T3 GLASS 7, T4 DRUM KIT (`engines.c` `TRK_DEF`) |

With `FELUCCA_XENOSYNTH=0` (core.h) all of this is Felucca's again (HOME on
HOME opens the MIXER, no SPECTRUM or SPECTROGRAM); the graph still replaces the
scope on a XEN track.

## The XENO palette (MENU > DISPLAY > COLOR)

The Xenosynth adds an 11th palette to Felucca's ten, **XENO**, and makes it the
default (a fresh boot, or settings that do not read back; CLEAR ALL leaves the
settings, as in Felucca). A palette stores five colours, the rest is derived as
for every palette (`tools/gen_ui_palettes.py`, `gfx.c` `palette_set`):

| Slot | Colour | Used for |
|---|---|---|
| color1: BG | `#1a0828` deep violet black | the background; SURF (cards, the graph's panel) is BG 12 % to THEME, a dark indigo |
| color2: THEME | `#2de2e6` turquoise | values, curves, gauges, selections |
| color3: TEXT | `#eee6ff` lavender white | text; MID, DIM, LINE are its blends with BG |
| primary: REC | `#ff4848` Felucca's red | REC and warnings |
| secondary: ACCENT | `#ff4fd8` pink | the one active thing: hot knob, cursor, playhead, the held notes' bars |

The XEN views add purple `#9b5de5` and blue `#4361ee` (`UI_XENO_RAMP`: purple,
pink, blue, turquoise) when XENO is the palette in use (not CUSTOM):

- **OVERTONES**: the bars from the fundamental up, purple → pink → blue →
  turquoise.
- **SPECTROGRAM**: SURF → blue → (purple, the blend) → pink → turquoise, so the
  ramp's lightness still rises with the level. Felucca's palettes keep SURF →
  DIM → THEME → ACCENT.

Its contrast passes the generator's checks (text 15.7:1 on BG, values 11.9:1,
the pink accent 5.6:1 on SURF) and the renders' lint. In RGB565 on the screen.
Stored settings name palettes by a tagged index; the editor's COLOR lists XENO
11th (CUSTOM, when one is stored, after it).

An update keeps the settings, so a FM-1 that ran Felucca would keep Felucca's
GREY. The Xenosynth therefore marks the settings it saves (byte
`favorites.factory[13][30]`, part of SLICE's favourites row that no preset
reaches: `0xA0` + the palette it saved last; `settings_persist.c`). On settings
without the mark (saved by Felucca, another firmware or a Xenosynth before the
mark) it switches to XENO **once** and saves that; CUSTOM's colours stay stored
(COLOR still offers CUSTOM) but are no longer in use. From then on the palette
the user picks, GREY included, is kept across power-ons and updates. Felucca
keeps the byte as saved; it reads XENO as GREY and saves GREY with any setting
it changes, so a mark of XENO under a stored GREY is read as XENO again, while
another palette picked under Felucca is kept. The browser's FM-1 does the same
with the settings kept in the browser.

The XEN views take their colours from the palette in use (the labels and bars
in ACCENT, the curve in THEME); only XENO adds the ramp above. With `FELUCCA_XENOSYNTH=0` it is not built: ten palettes,
GREY by default.

## The font: Terminus

The Xenosynth draws its text in Terminus 4.49.1 by Dimitar Toshkov Zhekov (SIL
OFL 1.1, `assets/fonts/terminus/`), a bitmap font, at its native sizes, in place
of Felucca's Inter Tight:

| Face | Terminus | Inter Tight (Felucca) | Used for |
|---|---|---|---|
| S | 6x12 (caps 8 rows) | 12 px / 400 (caps 9) | labels, hints, lists, the keycaps' labels |
| M | 8x16 bold (caps 10) | 15 px / 500 (caps 11) | values, headers, menu rows |
| L | 16x32 bold (caps 20) | 28 px / 600 (caps 21) | MENU > LARGE's values, titles |

Every pixel is ink or not and every character is a whole number of pixels wide,
so there are no phases and no kerning (`tools/bdf_raster.py` reads the BDF;
`tools/gen_aa_font.py --preset terminus` writes `build/gen/ui_fonts_terminus.h`,
which `ui_fonts.h` includes with `FELUCCA_XENOSYNTH`). Each face keeps the line
box (height, baseline) of the Inter face it replaces, so the layouts' baselines
stay; centring by the capitals' band (`CAP_IN`) adapts to the shorter caps. The
keycaps (`tools/gen_aa_keycaps.py --terminus`) are 14 px tall instead of 13, so
the 8 rows of caps sit in the middle, on the rows of the hint word beside them.
The tables cost 5.5 KB of flash instead of 42.8 KB. With `FELUCCA_XENOSYNTH=0`
Felucca keeps Inter Tight, pixel for pixel.

## EDIT pages

- **TUNE**: DIV (EDO), OCT, OVTN, DECAY (stored order `P_E0..P_E3`)
- **SPEC**: TILT, ALT, LOCK, SKEW (DICE is on HOME page 3 only: with
  `FELUCCA_XENOSYNTH=0` there is no DICE)

**TILT** (`P_E4`, page 2 in the spec): the spectral tilt *p* = 0.05 × value,
0.00–4.00, default 1.00 (shown `1.00`): partial *n* starts at n^−p. 1.00 is the
1/n balance of a sawtooth, 0.00 starts all partials equal.

`P_E5` is ALT, `P_E7` SKEW (above).

**LOCK ON** makes OVTN follow OCT, so the timbre is stretched exactly like the
tuning (Sethares' matched timbre: stretched chords stay consonant). While it is
on, HOME's OVTN card shows the S you hear (OCT's ratio; `HARM` only at 2.000)
with a lock icon. Turning **KNOB 3** lets LOCK go: the first detent starts S
from OCT's value and moves it one step, so there is no jump, and the screen
says **LOCK OFF**. With LFO held (MOMENTARY) LOCK comes back with S when LFO is
let go; a MIDI CC learned to OVTN turns LOCK off too. KNOB 1 keeps LOCK: S
follows R.

**DICE** (HOME page 3): ROLL picks 5–31 EDO, R 2.000 (3 in 10) or 1.83–2.22,
S 1.95–2.29 (or, 1 in 4, 2.31–3.45), decay 0–46 %, tilt 0.35–2.20, ALT and SKEW
now and then (above), and in 4 rolls of 10 S = R (a matched timbre, stored in S
so KNOB 3 still works); NUDGE moves R by 5 cents, S by up to 10 cents (S = R
stays matched), decay and tilt a little, ALT and SKEW a step where they are on,
EDO by one now and then. DICE never changes LOCK.

## Formulas

    note k:       f   = C4 · R^((k − 60) / N)
    partial n:    f_n = f · m_n^log2(S),  m_n = n − ALT / 50 for an even n, else n
    level:        a_n(t) = n^−p · e^−k(n−1)t,  the 16 starting levels normalised to sum to 1
    cycle:        two half-sines, the short one (1 − SKEW / 50) / 2 of it (SKEW 0: a sine)
    make-up:      a skewed partial × min(√((1 − d) / d), 1.995) (+6 dB), d = (1 − |SKEW| / 50) / 2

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
    void xen_partials(int32_t s_v, int32_t tilt_v, int32_t alt_v, uint16_t *lvl, int32_t *c16);
    int32_t xen_track_partials(const int16_t *p, uint16_t *lvl, int32_t *c16);
    int32_t xen_track_stretch(const int16_t *p);          /* cents(S), LOCK honoured */
    void xen_track_shift(const int16_t *p, int32_t *sh);  /* ALT's move of each partial, 1/16 cent */

`xen_partials` fills the 16 starting levels (Q15, summing to 32767) and pitch
offsets above partial 1 (1/16 cent, ALT included) exactly as a voice starts
with them; `xen_track_partials` does it for a track's values (LOCK and ALT
honoured) and returns cents(R). SKEW is in none of them (it shapes each
partial's cycle, not its pitch). All are `static` (Felucca compiles everything
as one unit).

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

All with LOCK off (S stored explicitly), ALT and SKEW 0. Envelopes and FX sends
are those of XEN's first presets.

## Building

    tools/xen/emu.sh                      # the virtual FM-1 on http://localhost:8790/
    tools/xen/test.sh                     # the quick tests, tests/xen_test.c included
    tools/xen/firmware.sh                 # the firmware package (Docker, JieLi toolchain, see XEN_FORK.md)
    python3 tools/gen_xen_tables.py       # only if you change the ratio mapping

`FELUCCA_XEN=0` builds without it. XEN is engine 14 (15 with `FELUCCA_ADPCM=1`);
user presets store the engine number, so keep that choice fixed. The layout
changed in Milestone 1: clear the emulator's saved data once if it holds XEN
sounds saved before.

## The virtual FM-1: key latency and CPU (2026-12-24)

"The web has a delay on playing the note": measured, not guessed.

- **The path.** The page sends each key change to the AudioWorklet
  (`web/emu/worklet.js`), which runs the whole firmware: each 128-frame render
  quantum advances the device's clock, the audio ISR renders the I2S halves
  due, the main loop runs every 15 ms of device time and `ui_input` every
  millisecond between, as on the FM-1. A key goes in at the next quantum, the
  firmware takes it within a device millisecond and it sounds in the next half:
  0.05 ms of device time from `web_keys` to the first sample (Node).
- **CPU is not it.** The wasm runs the device at 0.1–1 % of real time on an
  Apple M-series Mac (Node and headless Chrome alike): a quantum with 8 XEN
  notes ~10–15 µs, one with a UI frame 15–35 µs by view (SPECTRUM the
  heaviest), the worst ~0.1–0.9 ms (a JIT or GC pause), against 2.9 ms per
  quantum. The recent views did not change that (2f282c1, before them: the same
  figures within a few µs).
- **The cause: the input queue.** Every change of the buttons or the keys waited
  `HOLD_MS` (24 ms of device time) behind the one before it, so a tap within
  one quantum still lasted a debounce. But that put the keys in single file:
  in headless Chrome, a 3-key chord typed 8 ms apart reached the firmware 0,
  9–17 and 20–32 ms late, and each note of a legato line (the next key 6 ms
  after the last one let go) 12–20 ms late. Now (`InputQueue`) each key's own
  changes are `HOLD_MS` apart (a tap still lasts 24 ms) but the keys do not
  wait for one another, and a buttons change goes in alone and in order (EDIT
  held, then a key: the next quantum): every chord and legato note goes in at
  the quantum it arrives (0 ms). `emu_test.mjs` checks the queue.
- **What is left is the browser's.** Keydown to the first sample out was
  30–35 ms in headless Chrome, of which `outputLatency` 32 ms (and `baseLatency`
  5.4 ms) is the audio device's; the page and the worklet add 0–3 ms. In a
  real browser it is the system's output latency (`latencyHint: "interactive"`
  already asks for the lowest): wired output is typically 10–30 ms, Bluetooth
  headphones 150–250 ms.
- **CPU, all the same** (2026-12-24, output unchanged bit for bit:
  `tests/golden.txt`, the screenshots). Host instructions, arm64,
  kernel-counted (the FM-1 at 360 MHz: ~1.2–3 cycles a host instruction):
  - XEN's partials: `xen_sine` is `sine_i` with the slope from a table
    (`XEN_SINE_D`, `tools/gen_xen_tables.py`; `xen_test` checks every phase
    against `sine_i`), and the plain sines go two to a pass over the block
    (`xen_sines2`: the voice's sum read and written once for both). A voice-sample:
    ORGAN 31 330 → 260, HARMONIC 12 130 → 108, all 16 skewed 448 → 400; an
    8-note chord's first 30 ms 2905 → 2376 a sample (the idle mix 375 in both).
    On the FM-1 the whole mix with 8 ORGAN 31 voices is then 2.9k–7.2k
    cycles of the 8163 a sample has (was 3.6k–8.9k: over at the slow end);
    with SKEW on every partial 4.2k–10.6k (milestone 4 measures it).
  - SPECTRUM and SPECTROGRAM: on a capture ring of silence (every sample 0)
    the FFT is skipped, its bins set to the floor the FFT of zeros gives
    (`xen_spec_test` checks both), so a view at rest costs ~75–90 k a frame
    instead of ~220–250 k. The SPECTROGRAM's redraw reads each row once
    (`xs_hist_row`) instead of a ring index a level: its worst frame 661 k →
    586 k (8 notes), the average 303 k → 285 k.
  - UI frames by view, 8 notes held (average / worst): DISSONANCE 25 k / 54 k,
    OVERTONES 59 k / 196 k, SCOPE 66 k / 141 k, SPECTRUM 325 k / 526 k,
    SPECTROGRAM 285 k / 586 k; a knob turn's curve recompute 430 k / 536 k
    (as before ALT). Against 2f282c1 (the 1024-point FFT): SPECTRUM 258 k /
    548 k, SPECTROGRAM 227 k / 693 k. On the FM-1 a key pressed during a frame
    waits for it to end: up to ~2–5 ms in the heaviest views (0.2–0.6 ms on
    DISSONANCE), then up to 1 ms for `ui_input` and a half (2.9 ms).

## Web editor

The web editor (`web/editor.html`) knows XEN as engine 14, listed after DRUM. It shows R and S as ratios
(2.000, S 2.000 as HARM), DIV in EDO, DECAY in %, TILT as p (1.00) and ALT and SKEW as signed percentages
(+40 %), as the device does (DICE is no parameter: the editor has none). Over the protocol these parameters arrive as plain numbers with no unit, so the editor
recognises them by label and range (`xenKind`). Its mock device (`?mock=1`) powers on like the
Xenosynth: XEN HARMONIC 12, 19 BELL and GLASS 7 on tracks 1 to 3, and DRUM on track 4. `web/test_web.mjs`
checks every XEN value it shows against the firmware's `param_format` (`tests/descdump.c` XENFMT).

## Still to do

- Milestone 5: decay shapes; more kinds of asymmetry for ALT (`xen_index_log2`).
- By ear and on the hardware: SKEW's alias rule (6 samples) and its make-up
  gain (the plain RMS, +6 dB at most), ALT's useful range; SKEW's
  cost on the FM-1 (host: up to +54 % a voice with every partial skewed,
  ORGAN 31 260 → 400; `XEN_VCOST` does not count it).
- On the hardware: `XEN_VCOST` (280) is scaled from host instruction counts
  against the other engines. Measure 8 voices × 16 partials on the FM-1.
