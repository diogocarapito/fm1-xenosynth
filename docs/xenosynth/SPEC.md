# FM-1 Xenosynth — PRD & Technical Specification

Dec 22, 2026 · Diogo · exported from the live doc: https://claude.ai/artifact/M47zuTBTyc9qiXKreKNvrC

## Summary

FM-1 Xenosynth turns the FM-1 into an instrument for exploring tunings: every voice is a sum of 16 sine partials whose spacing you set, and the screen shows the **dissonance curve** of that timbre with the scale’s steps marked on it, so you can see which intervals of your tuning will sound smooth before you play them.

It runs inside the existing Felucca fork (fm1-xenosynth). Its sound engine keeps the short on-screen name XEN and replaces that engine’s current parameter set; Felucca’s envelope, FX, LFO, ARP, SEQ and global modes stay as they are.

### Goals

- Four knobs on page 1 define tuning and timbre: **octave ratio**, **divisions of the octave (EDO)**, **overtone ratio**, **overtone decay**.
- A live dissonance graph (Plomp–Levelt / Sethares model) with a tick on the x axis for every step of the tuning.
- 16 sine partials per voice; at least 4 voices, more where the CPU allows (target 8).
- SELECT steps through each menu’s sets of four parameters, PRESETS browses ready-made sounds, ALGORITHM changes track as in Felucca.

### Non-goals for this version

- Advanced sound-design menus (SCL and EDIT keep Felucca's own pages; see “Settled after review”).
- Changes to the envelope, FX, LFO, ARP, SEQ and GLOBAL pages.
- Non-equal scales (Scala files, just intonation tables) and per-partial editing.

## Music theory

The engine rests on one idea from William Sethares: whether an interval sounds smooth depends on the **timbre** as much as on the tuning, so a tuning and a timbre can be designed to fit each other. Four numbers define both.

### Tuning: equal divisions of a period

The **period** (“octave”) is the ratio *R* at which the scale repeats; 2/1 is the ordinary octave, 3/1 the tritave of Bohlen–Pierce. The period is split into *N* equal steps. Key *k* steps from the reference note sounds at:

```latex
f_k = f_{ref} \cdot R^{k/N} \qquad \text{step size} = \frac{1200 \log_2 R}{N} \text{ cents}
```

With *R* = 2 and *N* = 12 this is ordinary equal temperament (100 cents a step).

### Timbre: stretched overtones

Each note is the sum of 16 sine partials. Partial *n* of a note at *f* sounds at:

```latex
f_n = f \cdot n^{\log_2 S}
```

*S* is the **overtone ratio**: the ratio of partial 2 to partial 1. With *S* = 2 the partials are the harmonic series (f, 2f, 3f …). Any other *S* stretches (*S* > 2) or compresses (*S* < 2) every partial in the same way, so partial 4 sits at *S*² · f, partial 8 at *S*³ · f, and the spectrum keeps an internal “octave” of *S*.

Partial levels have two parts: a starting balance set by the **spectral tilt** *p* (page 2, default 1), and an **overtone decay** *k* (knob 4) that makes higher partials fade faster while the note sounds:

```latex
a_n(t) = n^{-p} \, e^{-k (n-1) t}
```

With *k* = 0 every partial lasts as long as the note: a rich, organ-like tone. Raising *k* lets the upper partials die away first, so each note starts bright and settles towards a pure sine, as plucked strings and bells do. The fundamental (*n* = 1) is never damped. *p* = 1 gives the 1/n balance of a sawtooth; *p* = 0 starts all partials equal.

### Sensory dissonance

Plomp and Levelt (1965) measured how rough two pure tones sound: roughness is zero at unison, peaks when they are about a quarter of a critical band apart, and fades as they separate further. Because the critical band widens with frequency, the same interval is rougher in a low register.

Sethares fitted that curve with two exponentials. For two partials at *f*₁ < *f*₂ with levels *a*₁, *a*₂:

```latex
d(f_1, f_2, a_1, a_2) = \min(a_1, a_2) \left( C_1 e^{A_1 s \Delta f} + C_2 e^{A_2 s \Delta f} \right), \quad s = \frac{D^*}{S_1 f_1 + S_2}, \quad \Delta f = f_2 - f_1
```

The constants are those of Sethares’ model as ported by endolith and used on the page you referenced: *D*\* = 0.24, *S*₁ = 0.0207, *S*₂ = 18.96, *C*₁ = 5, *C*₂ = −5, *A*₁ = −3.51, *A*₂ = −5.75.

The dissonance of an interval *r* between two notes of the same timbre is the sum of *d* over every pair of partials drawn from both notes (32 partials, 496 pairs). Plotting it for *r* from 1 to *R* gives the **dissonance curve**.

The curve uses the partial levels at the start of a note (*t* = 0), when the upper partials are strongest and roughness is greatest; the overtone decay therefore changes the sound but not the curve.

### Why the four knobs belong together

The curve dips wherever partials of the two notes coincide. For a harmonic timbre (*S* = 2) the dips fall at just ratios such as 3/2, 5/4 and 6/5, which is why 12-EDO’s near-just fifths and thirds sound smooth. Stretch the timbre and the dips move to stretched ratios, for example (3/2) raised to log₂ *S* for the fifth.

So the graph answers the question the instrument is built for: **do this tuning’s steps land in the dips of this timbre’s curve?** Setting *S* = *R* (the LOCK option) stretches timbre and tuning together, which keeps the dips on the scale whatever the period.

## Controls

The three left knobs navigate, knobs 1–4 edit the sound, and everything outside the sound engine behaves as in Felucca.

### Knobs

| Control | Function | Change from Felucca |
| --- | --- | --- |
| SELECT | Steps through the open menu’s sets of four parameters, one set per detent, as pressing that menu’s button again does (HOME: the Xenosynth pages; LFO, ENV, FX and the rest: their own pages) | Felucca’s SELECT sets the tempo by default; its SELECT PAGE mode already behaves like this and becomes the default. Tempo moves to GLO + SELECT and HOME > CLOCK |
| PRESETS | Steps through the ready-made sounds of the track’s engine: XEN sounds on tracks 1–3, DRUM kits on track 4; factory presets first, then saved ones | Felucca’s list spans every engine |
| ALGORITHM | Selects the track | Same as Felucca |
| KNOB 1–4 | The four parameters of the current set | Page content is new (below) |
| MASTER | Output volume | Same as Felucca |

### Page 1: tuning and timbre

| Knob | Parameter | Range | Step | Default | Screen shows |
| --- | --- | --- | --- | --- | --- |
| 1 | Octave ratio *R* (the period) | 1.10 to 4.00 | 5 cents near the octave, 0.05 beyond | 2.000 (2:1) | `2.000` |
| 2 | Divisions of the octave *N* (EDO) | 1 to 72 | 1 | 12 | `12 EDO` |
| 3 | Overtone ratio *S* | 1.10 to 4.00 | 5 cents near 2.000, 0.05 beyond | 2.000 (harmonic series) | `2.000`, or `HARM` at 2.000 |
| 4 | Overtone decay *k* | 0 to 100 % | 1 of 127 | 16 % | `16 %` with a sustain-to-pluck bar |

Between 1.741 and 2.378 (960 to 1500 cents) each detent moves a ratio by 5 cents. Outside that band it moves by 0.05, so 1.10, 3.000 (the tritave) and 4.000 stay reachable within Felucca’s 192 stored values.

Knob 4 sets how fast the upper partials die away while a note sounds. At 0 % every partial lasts as long as the note; at 100 % partial 2 falls to a third of its level in about 85 ms and partial 16 in under 6 ms, leaving a near-pure fundamental. The starting balance of the partials (spectral tilt) moves to page 2.

### Buttons

| Button | Behaviour |
| --- | --- |
| HOME | Page 1 of the Xenosynth knobs, with the dissonance graph |
| ENV, FX, LFO, ARP, SEQ, GLO | Unchanged from Felucca |
| SAVE, PLAY/STOP, REC | Unchanged from Felucca |
| OCT−, OCT+ | Move the keyboard by one period (*N* steps), not by 12 semitones |
| SCL, EDIT | Felucca's own: SCL (root, scale, quantize, chords) and EDIT (the engine's pages, VOICE, held: the engine and quick actions) |

### Keys

Each key plays the next step of the tuning: key *k* is step *k* above the track’s root, so a 26-key FM-1 spans 26 steps. In 12-EDO that is the usual chromatic layout; in 31-EDO it covers less than one octave. MIDI notes from an external controller map the same way: note 60 is the reference, each note one step.

## Dissonance graph

The HOME page draws the dissonance curve of the current timbre across one period, with a tick on the x axis for every step of the tuning, so the consonant steps of any setting show at a glance.

![12-EDO's fifth and fourth hit the dips; its thirds and sixth miss by 14-16 cents](dissonance_12edo.png)

*Computed with Sethares' model (min of amplitudes), 16 partials at 1/n, lower note C4, 0 to 1200 cents in 5-cent steps (`tools/xen/dissonance_reference.py`).*

The example is what the device would draw for the default sound: the curve’s dips sit at the just ratios, and the graph shows at once which equal steps reach them.

### What the graph shows

| Element | Requirement | Priority |
| --- | --- | --- |
| X axis | Interval above a reference note, from 1:1 to the period *R*, on a cents (log-frequency) scale so equal steps are evenly spaced | P0 |
| Step ticks | One tick per step (*N* + 1 including both ends) along the x axis; the period’s end tick longer | P0 |
| Y axis | Dissonance relative to the curve’s own peak, 0 at the baseline; no numbers on the device | P0 |
| Curve | Recomputed whenever *R*, *S* or the spectral tilt (page 2) change, using the levels at note start; on screen within 150 ms of the last knob detent | P0 |
| Steps in dips | A tick within 6 cents of a local minimum drawn in the accent colour; a line under the graph counts them (“5 of 12 steps in dips”) | P1 |
| Dip markers | A small dot on each local minimum deep enough to matter (rule in the tech spec) | P1 |
| Played intervals | While two or more keys are held, a vertical cursor at each sounding interval above the lowest held note | P2 |
| Dense tunings | When ticks would be closer than 3 px (*N* above about 70 for a 2:1 period), shorter ticks and only the accented ones at full height | P1 |

### Reference note

The curve depends on register: the same interval is rougher low down, because critical bands are relatively wider there. The graph is always computed at the track’s root note (C4, 261.63 Hz, by default), so it changes only when the sound or the root changes, not with what is being played.

### Layout on the 240 × 240 screen

- Header (track, transport, tempo, battery) and footer (engine, sound name, page) stay as in Felucca.
- The four knob cards stay at the top, showing page 1’s values.
- The graph takes the area of Felucca’s oscilloscope: about 224 × 132 px, with the step ticks along its bottom edge.
- Theme colours come from Felucca’s palette (MENU > COLOURS), so the graph follows all ten palettes.

## Tech spec: synthesis engine

The engine is the existing XEN engine (`firmware/src/eng_xen.c`), kept integer-only like every Felucca engine, with its parameters remapped to page 1 and its spectrum fixed at 16 partials.

### Signal path per voice

1. **Note to pitch.** Key *k* gives an offset in 1/16 cent: (*k* − 60) × cents(*R*) / *N*. Computed when the note starts or a page-1 value changes, never per sample.
2. **Partial pitches.** Partial *n* adds log₂(*n*) × cents(*S*). Each pitch becomes a phase increment through Felucca’s `pitch_inc` table plus its fine factor; bend, glide, TUNE and the pitch LFO shift all 16 partials together.
3. **Starting levels.** *a*ₙ = 2^(−*p* · log₂ *n*) from a 257-entry exp2 table, normalised so the 16 levels sum to 1 (a full chord of partials never clips).
4. **Overtone decay.** Each 32-sample block, partial *n*’s attenuation grows by (*n* − 1) × *k* × 32 / 44,100 nepers, held as a log₂ accumulator and turned into gain through the same exp2 table: the existing DAMP code, now on knob 4.
5. **Oscillators.** Per partial and sample: a 32-bit phase step, a sine read from Felucca’s 1024-point table with linear interpolation, one multiply-accumulate.
6. **Gain ramps.** Partial gains change once per block and ramp linearly inside it, so knob turns and the decay never click.
7. **Envelope and FX.** The voice’s sum goes through Felucca’s own amplitude envelope (`voice_amp`), then the track’s FX, unchanged.

Partials above the pitch table’s top (about 12.9 kHz) are left out, with the last semitone faded. Measured pitch error is under 0.5 cent for every partial (`tests/xen_test.c`, 191 partials across 15 tunings).

### Polyphony and CPU budget

| Item | Value |
| --- | --- |
| Partials per voice | 16, fixed |
| Voices per track | at least 4 (requirement), 8 (target, Felucca’s `NVOICE`) |
| Work at 44.1 kHz, one track | 4 voices: 2.8 M partial-samples/s; 8 voices: 5.6 M |
| Host cost (x86, callgrind) | about 230 instructions per sample per voice; Felucca’s ANALOG about 140, PHYS about 390 |
| Host cost (arm64, kernel-counted, Dec 24, 2026) | ORGAN 31 260, HARMONIC 12 108 instructions per sample per voice (330 / 130 before `xen_sine` and paired partials); SKEW on all 16 partials 400 / 149 |
| Device cost | not measured yet; `ENG_VCOST` for XEN is set to 280, an estimate |

The voice cap is set by measurement on the FM-1, not by guess:

1. Measure 8 voices × 16 partials on the device with Felucca’s CPU readout, one XEN track and then four.
2. If 8 voices overrun, set XEN’s `poly` limit to the largest count that holds with the second core on (Felucca’s `FELUCCA_CPU2`), never below 4.
3. Cheaper paths, in the order to try: skip partials whose level is below −72 dB (high decay values leave few audible partials); a 4096-point table without interpolation; render two tracks’ XEN voices on the second core.

### Engine parameters

| Parameter | Stored value | Meaning |
| --- | --- | --- |
| `P_E0` EDO | 1 to 72 | *N* |
| `P_E1` octave ratio | −61 to 93 | −48 to 60: 1200 + 5 × value cents (1.741 to 2.378); 61 to 93: 2.40 + 0.05 × (value − 61), up to 4.00 (3.00 at 73); −49 to −61: 1.70 + 0.05 × (value + 49), down to 1.10 |
| `P_E2` overtone ratio | −61 to 93 | *S*, same mapping as `P_E1` |
| `P_E3` overtone decay | 0 to 127 | *k* = 12 / 127 × value per second per partial index (0 to 12) |
| `P_E4` spectral tilt (page 2) | 0 to 80 | *p* = 0.05 × value (0.00 to 4.00), default 20 (1/n) |
| `P_E5` ALT (page 2) | −45 to 45 | every second partial moved by value / 50 of a step: *m*ₙ = *n* − value / 50 for an even *n*; shown 2 × value % |
| `P_E6` LOCK (page 2) | 0, 1 | *S* follows *R* |
| `P_E7` SKEW (page 2) | −45 to 45 | each cycle two half-sines, the short one (1 − value / 50) / 2 of it, with make-up gain (the sine's RMS, at most +6 dB); shown 2 × value % |

DICE (page 3) stores nothing: it is an action on the values above (2026-12-23).

All stored values stay inside Felucca’s −64 to 127 range for user presets. cents(*R*) and cents(*S*) come from a 155-entry table made by `tools/gen_xen_tables.py`, so the device never computes a logarithm.

## Tech spec: dissonance computation

The curve is computed in the UI loop, never in the audio interrupt: one value per pixel column, 256 partial pairs per column, integer arithmetic with lookup tables, spread over a few screen frames.

### Algorithm

1. **Inputs:** *R*, *S*, *the spectral tilt p*, the reference frequency *f*₀ (track root, default 261.63 Hz) and the 16 starting partial levels already computed for the synthesis engine.
2. **Columns:** *W* = 224 columns span 0 to cents(*R*); column *x* is the interval *r* = *R*^(*x* / (*W* − 1)).
3. **Pairs:** for each column, sum *d*(*f*ᵢ, *r* · *f*ⱼ, *a*ᵢ, *a*ⱼ) over the 16 × 16 cross pairs between the two notes. Pairs inside one note are the same for every *r*, so they are left out (they only shift the curve).
4. **Early exit:** a pair whose scaled spacing *s* · Δ*f* exceeds 6 contributes under 10⁻⁸ of a full-level pair and is skipped (table arguments of 16 or more count as 0); with stretched or sparse spectra this removes most pairs.
5. **Normalise:** divide by the largest column value; map 0..1 to the graph’s 132 px height.
6. **Dips:** column *x* is a dip when it is the lowest value within ±12 cents and at least 2 % of the peak below the higher edge of that window.
7. **Steps in dips:** step *k* is accented when a dip lies within 6 cents of *k* · cents(*R*) / *N*.

### Fixed-point form

| Quantity | Format | Source |
| --- | --- | --- |
| Partial frequencies | Hz in Q8, 16 entries per note | from the engine’s partial pitches |
| *s* = *D*\* / (*S*₁ *f* + *S*₂) | Q20 | computed once per partial of the lower note |
| e^(−*x*) | Q15, 256 entries over 0 ≤ *x* < 16, linear interpolation | new table in `gen_xen_tables.py` |
| Pair term | Q15 × Q15 → accumulated in 32 bits per column |  |
| Curve | 224 × int32 (896 bytes) + 224 × uint8 pixel rows | static in the UI |

### Cost and scheduling

- Worst case per redraw: 224 columns × 256 pairs = 57,344 pair terms, each two table reads and a few multiplies.
- The UI runs about 60 frames a second. The computation takes at most 4 ms of each frame: first every fourth column (a coarse curve within 2 frames), then the rest.
- Recompute only when *R*, *S*, *p* or *f*₀ change; *N* changes only the ticks, which redraw at once.
- A knob turn restarts the computation; the old curve stays on screen until the new coarse curve is ready.

### Drawing

The curve is drawn with the same column-span routine as Felucca’s HOME oscilloscope (`ui_graph.c`): for each column, a vertical run between this and the previous pixel row, so the line has no gaps. Ticks and dip dots are drawn after the curve, in the palette’s theme colour for accented steps and its secondary colour for the rest.

## Tech spec: UI and control changes

All Xenosynth behaviour sits behind one build flag, `FELUCCA_XENOSYNTH` (default 1 in the fork), so Felucca’s own behaviour and its tests stay reachable with the flag at 0.

| Change | Where | How |
| --- | --- | --- |
| SELECT steps through each menu’s parameter sets | `ui.c` `page_turn`, `ui_input.c` SELECT branch | Felucca’s `SEL_PAGE` mode already does this (`page_turn` cycles the open menu’s pages, as pressing its button again). The flag makes it the default on every menu; tempo moves to GLO + SELECT and HOME > CLOCK |
| PRESETS lists the track’s engine only | `ui_input.c` `presets_turn`, the preset list in `ui_graph.c` | Tracks 1–3: `ENGI_XEN` factory presets, then user presets whose engine is XEN. Track 4: DRUM kits |
| ALGORITHM selects the track | `ui_input.c` | Unchanged (`track_select`) |
| Page 1 knobs | `eng_xen.c` `.knob` and `.edit` | `{P_E0..P_E3}` remapped as in the engine parameter table |
| Value display | `params.c` | Ratios with three decimals (`2.000`), `HARM` at an overtone ratio of 2.000, decay in % with a sustain-to-pluck bar |
| HOME graph | new `GR_XEN` in `ui_graph.c`, HOME page entry in `ui.c` | Replaces the oscilloscope when the selected track’s engine is XEN |
| SCL and EDIT | unchanged Felucca code | Disabled from Dec 22 to Dec 23, 2026, then restored at the user's request |
| OCT− / OCT+ by period | `eng_xen.c` `xen_keys` | Already in place: the keys move by *N* steps per octave press |
| Tracks at power-on | `TRK_DEF` in `core.h` | Tracks 1–3 on XEN, track 4 on DRUM |
| XEN-only synth | follows from the PRESETS filter and EDIT disabled | No other synth engine can be picked; DRUM stays on track 4 for rhythm |

### Pages after page 1

SELECT counts pages from a table in `eng_xen.c`, so a new page is one more row of four cards. Page 2: TILT, LOCK, ALT, SKEW; page 3: DICE (2026-12-23).

### What stays as in Felucca

ENV, FX, LFO, ARP, SEQ, GLO, SAVE, PLAY/STOP, REC, the MENU, MIDI (including CC 20–27 to the knobs), projects, backups and the second core option.

## Tech spec: presets and storage

Eight factory presets ship with the engine and PRESETS steps through them first; sounds the user saves join the list after them, in Felucca’s 32 user preset slots.

### Factory presets

| # | Name | Octave ratio *R* | EDO *N* | Overtone ratio *S* | Decay *k* | Tilt *p* (page 2) | Stored E0–E4 | Character |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | HARMONIC 12 | 2.000 | 12 | 2.000 | 16 % | 1.00 | 12, 0, 0, 20, 20 | reference: ordinary tuning and timbre |
| 2 | STRETCH 12 | 2.000 | 12 | 2.047 (+40 cents) | 16 % | 1.00 | 12, 0, 8, 20, 20 | piano-like stretched partials in a plain tuning |
| 3 | 10 OF 2.10 | 2.101 | 10 | 2.101 | 20 % | 1.00 | 10, 17, 17, 25, 20 | stretched tuning with a matched timbre |
| 4 | BOHLEN PIERCE | 3.000 | 13 | 3.000 | 12 % | 0.80 | 13, 73, 73, 15, 16 | the tritave scale with its matched timbre |
| 5 | 19 BELL | 2.000 | 19 | 2.352 | 39 % | 0.60 | 19, 0, 56, 50, 12 | bright inharmonic bell |
| 6 | SLENDRO 5 | 2.000 | 5 | 2.400 | 45 % | 0.55 | 5, 0, 61, 57, 11 | gamelan-like metallophone |
| 7 | GLASS 7 | 1.949 | 7 | 1.949 | 8 % | 0.35 | 7, −9, −9, 10, 7 | compressed octave, matched, glassy pad |
| 8 | ORGAN 31 | 2.000 | 31 | 2.000 | 0 % | 1.40 | 31, 0, 0, 0, 28 | sustained organ in 31-EDO |

Envelopes and FX sends carry over from the current XEN presets. Each preset also keeps its browser category (keys, pad, pluck) in `category.c`.

### Storage

- A user preset stores the engine number (XEN = 14) and every parameter as a value from −64 to 127, as Felucca does; all of XEN’s ranges fit.
- The new ratio mapping (5-cent steps near 2:1, 0.05 beyond) and the move of the spectral balance to page 2 replace XEN’s earlier parameter layout. XEN has only run in the virtual FM-1 so far, so no stored sounds need converting; clear the emulator’s saved data once after the change.
- Backups use Felucca’s web editor (BACKUP > Save / Restore), unchanged.

### Generative sounds

The random sound function (DICE: one detent for a new random sound, the other way for a small change) lives on HOME page 3 (Dec 23, 2026; it was on page 2), now and then with ALT and SKEW too. Its results are saved like any sound, which is how a library of found sounds grows.

## Testing and validation

Every change is checked on the computer and in the virtual FM-1 before it reaches the device; the fork’s GitHub workflow runs the computer and emulator checks on each push.

| Test | Checks | Passes when |
| --- | --- | --- |
| `tests/xen_test.c` (extended) | Every partial’s pitch across tunings with the new ratio mapping; *starting levels against n^−p and decay rates against (n − 1) × k*; page-1 ranges; DICE stays in range | Pitch within 0.5 cent; levels within 0.1 dB; all values in range |
| `tests/xen_diss_test.c` (new) | The fixed-point curve against a double-precision reference for 20 settings of *R*, *S*, *p* | Every column within 1 % of the peak; dip columns within ±1 column; the same steps accented |
| `tests/ui_test.c` with `FELUCCA_XENOSYNTH=1` | SELECT pages, PRESETS lists only XEN, ALGORITHM selects tracks, SCL and EDIT open their pages and layers, OCT moves by *N* steps | All checks pass; with the flag at 0, Felucca’s own checks still pass |
| `tests/ui_render.c` | The HOME graph in all 10 palettes, dense tunings (*N* = 72), extreme ratios | No layout lint findings |
| `tests/regress.c` | Renders of every engine and preset | Felucca’s 98 renders unchanged; XEN’s new renders recorded once, then stable |
| Virtual FM-1 (`web/emu`) | Boot, PRESETS to an XEN sound, knob turns, chord audio, a screenshot of the graph | Graph matches a reference image; audio not silent and matches the native build bit for bit |
| FM-1 hardware | CPU at 4 and 8 voices on one and four tracks, graph redraw time, listening | No dropouts at the chosen voice cap; coarse curve on screen within 150 ms |

The emulator screenshot check reuses the approach already used for XEN: drive `felucca.wasm` from Node, read the 240 × 240 frame buffer, compare it with a stored image.

## Milestones

Each milestone ends in something you can play in the virtual FM-1; only the fourth needs the hardware.

1. **Engine remap.** Page-1 mapping (5-cent steps near 2:1), knob 4 as overtone decay over time, 16 fixed partials, the eight factory presets, `xen_test` updated. Done when the presets play in the virtual FM-1.
2. **Dissonance core.** The fixed-point curve function and `xen_diss_test` against the double-precision reference. Done when all 20 settings pass.
3. **Screen and controls.** The HOME graph, SELECT through each menu’s sets, PRESETS by track engine, tracks 1–3 on XEN and track 4 on DRUM, UI and render tests. Done when the graph follows the knobs in the virtual FM-1.
4. **On the FM-1.** Firmware build, CPU measurement, voice cap, listening. Done when 4 or more voices play without dropouts and the graph redraws in time.
5. **Page 2 (next).** Spectral tilt, DICE, LOCK and a choice of decay shapes. Done so far (Dec 23, 2026): page 2 = TILT, LOCK, ALT, SKEW; page 3 = DICE.

## Decisions

| Topic | Decision |
| --- | --- |
| SELECT | Steps through the open menu’s sets of four parameters, like pressing that menu’s button again; no longer sets the tempo |
| Knob 4 | Overtone decay over time: upper partials die faster; the spectral balance moves to page 2 |
| Ratio step | 5 cents per detent near the octave (0.05 beyond, to keep 1.10 to 4.00 in range) |
| Graph range | One period on the x axis |
| Graph register | Fixed at the track root |
| Tracks | 1–3 on XEN, 4 on DRUM for rhythm |
| Engines | XEN-only for synth tracks |
| Largest EDO | 72 |

### Settled after review

- **SCL button.** Confirmed (Dec 22, 2026): “Sel” in the original brief meant SCL; SCL and EDIT were disabled. Reversed (Dec 23, 2026): SCL and EDIT work as in Felucca again.
- **Page 2 and page 3 (Dec 23, 2026).** DICE moves to a new HOME page 3. Page 2 becomes TILT, LOCK, **ALT** (knob 3) and **SKEW** (knob 4), both bipolar with 0 the sound as before:
  - **ALT**: the gaps between successive partials alternate short-long-short-long; turning further widens the difference; one side of 0 short-long (right), the other long-short. The fundamental stays, and each pair of gaps is two plain steps, so *S*'s stretch is kept. Other kinds of asymmetry may come to this knob later.
  - **SKEW**: each sine cycle becomes two half-sines of different lengths, the shorter one higher (a longer up and shorter down, or the reverse): the same short-long idea inside one cycle. Right of 0 the up half is the short one. The cycle has no DC; at first the taller half kept the partial's level, so the sound got quieter (make-up gain since Dec 24, below); high partials are skewed less, so that the harmonics it adds do not alias.
  - **Storage**: ALT and SKEW take `P_E5` (unused) and `P_E7` (DICE's, always 0 at rest); DICE becomes an action with no stored value, so sounds saved before load with ALT and SKEW at 0.
  - The dissonance curve and OVERTONES include ALT (the moved partials); they model the 16 partials as sines, so SKEW's harmonics show only on SPECTRUM and SPECTROGRAM.
- **SKEW's make-up gain (Dec 24, 2026).** SKEW no longer makes the sound quieter: each skewed partial gets back the RMS the skew took (a skewed cycle has *d* / (1 − *d*) of the sine's power, *d* the short half), so its loudness is the plain sine's (within 0.1 dB) up to ±60 %. Beyond that the gain stays at **+6 dB**: at ±90 % a partial is 6.8 dB quieter (13 dB before). The cap is where a level times the gain still fits the engine's 32-bit products and a voice's sum stays under twice its plain peak, the most `voice_amp` takes; more would also mostly go to the master limiter, which already pulls a loud 8-note chord down 6 dB and works harder on SKEW's peakier wave (ORGAN 31, 8 notes, ±60 %: 8.4 dB). The gain follows the skew each partial actually gets, so the high partials the alias rule keeps plain get none. It is in the two half-sines' levels, so it costs nothing a sample; SKEW 0 is unchanged bit for bit.
- **The browser's note delay (Dec 24, 2026).** Measured in headless Chrome: the emulator's CPU is 0.1–1 % of real time, so not the cause; the input queue was: every key change waited 24 ms behind the one before, so a chord's 2nd and 3rd notes came 9–32 ms late and each legato note 12–20 ms late. Each key now keeps its own 24 ms debounce and the keys no longer wait for one another (`web/emu/worklet.js` `InputQueue`); what remains is the system's output latency. The XEN render and the SPECTRUM / SPECTROGRAM got cheaper with the same output (`docs/XEN.md`, "The virtual FM-1: key latency and CPU").

## Sources

- [Aatish Bhatia, dissonance explorer](https://aatishb.com/dissonance/): the interactive curve this graph follows; it uses William Sethares’ algorithm from *Tuning, Timbre, Spectrum, Scale*.
- [endolith, Python port of Sethares’ dissonance measure](https://gist.github.com/endolith/3066664): the model’s constants and the min-of-amplitudes rule.
- [Felucca](https://github.com/hugelton/Felucca) (GPL-3.0): the firmware this fork builds on; control behaviour checked in its `ui_input.c` (version 1.8.6).
- Plomp, R. and Levelt, W. J. M. (1965), *Tonal consonance and critical bandwidth*: the listening data behind the model (cited from memory, not opened).
