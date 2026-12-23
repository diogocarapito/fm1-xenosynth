# FM-1 Xenosynth

[![License: GPL-3.0-only](https://img.shields.io/badge/license-GPL--3.0--only-blue.svg)](LICENSE)

Microtonal additive synth firmware for the **M-VAVE FM-1**: **XEN**, 16 sine partials in any equal division of any
period, with a live **dissonance graph**, **spectrum** and **spectrogram** of the sound on the FM-1's screen. Play it in
the browser, no FM-1 needed: <https://diogocarapito.github.io/fm1-xenosynth/>.

> FM-1 Xenosynth is a fork of [Felucca](https://github.com/hugelton/Felucca) by Hügelton Instruments (GPL-3.0).
> Everything outside the XEN engine and its screens is Felucca's work; this fork is not supported by Hügelton.
> How the fork is put together (its scripts, the GitHub workflow, installing on a real FM-1): [XEN_FORK.md](XEN_FORK.md).

## FM-1 Xenosynth demo

**Play it in the browser: <https://diogocarapito.github.io/fm1-xenosynth/>** (the virtual FM-1, no hardware needed).

<img src="docs/xenosynth/screens/home_harmonic12.png" width="240" align="right"
     alt="HOME: the dissonance curve of HARMONIC 12, its 12 steps ticked, 3 of 12 in dips">

Tracks 1–3 play **XEN** (16 sine partials in any equal division of any period), track 4 DRUM. HOME draws the
**dissonance curve** of the sound across one period, a tick for each step of the tuning: the steps that land in
the curve's dips (the accented ticks, counted under the graph) are the intervals that sound smooth with this timbre.

- **KNOB 1** octave ratio *R* (the period), **KNOB 2** divisions (EDO, 1–72), **KNOB 3** overtone ratio *S*,
  **KNOB 4** overtone decay; the graph follows *R* and *S* at once.
- **HOME** pressed on HOME steps the graph: **DISSONANCE** → **OVERTONES** (the 16 partials as bars on a log ratio
  axis, each labelled with its frequency and amplitude ratio to the fundamental; with a key held they fall with
  the decay) → **SCOPE** → **SPECTRUM** (with keys held, marks at the notes' 16 partials) → **SPECTROGRAM** (a
  scrolling waterfall) → back.
- **SELECT**: page 2 of HOME (spectral tilt, LOCK *S* = *R*, **ALT**: the gaps between partials alternate
  short-long or long-short, **SKEW**: each sine's cycle a short tall half and a long shallow one), page 3 (**DICE**:
  a random sound), then MIXER and CLOCK; on other pages, the next page. The tempo: GLO + SELECT, or CLOCK.
- **PRESETS**: the eight XEN tunings (HARMONIC 12, BOHLEN PIERCE, 19 BELL …), then your saved XEN sounds;
  DRUM kits on track 4. **ALGORITHM**: the track.
- **OCT− / OCT+** move the keys by one period; each key is one step. **SCL** and **EDIT** work as in Felucca.
- Hold keys: each note's fundamental gets a bar labelled with its ratio to the lowest note held (C E G: 1, 1.26,
  1.5), each newer note a row lower; on DISSONANCE the bars are cursors at the intervals on the curve.
- **XENO**, the default palette (MENU > DISPLAY > COLOR, after Felucca's ten): violet black, turquoise, pink,
  with purple and blue in the OVERTONES bars and the SPECTROGRAM.
- **Terminus**, the bitmap font, for all the text on the screen and the keycaps: 6x12 labels, 8x16 bold values,
  16x32 bold big numbers, every pixel sharp (Felucca uses Inter Tight).

<img src="docs/xenosynth/screens/home_overtones_19_bell.png" width="240"
     alt="HOME, OVERTONES: 19 BELL's 16 partials as bars, purple to turquoise, 2.35 and 3.88 times the fundamental">
<img src="docs/xenosynth/screens/home_overtones_19_bell_decay.png" width="240"
     alt="HOME, OVERTONES: 19 BELL with a key held a quarter second, the upper partials decayed under their start">
<img src="docs/xenosynth/screens/home_spectrum_19_bell.png" width="240"
     alt="HOME, SPECTRUM: 19 BELL's stretched partials as separate peaks, the marks above where XEN puts them">
<img src="docs/xenosynth/screens/home_overtones_alt.png" width="240"
     alt="HOME page 2, OVERTONES: ALT +40 %, every second partial moved down, the gaps short-long">
<img src="docs/xenosynth/screens/home_scope_skew.png" width="240"
     alt="HOME page 2, SCOPE: SKEW +60 %, each cycle a short tall up half and a long shallow down half">

The design is [docs/xenosynth/SPEC.md](docs/xenosynth/SPEC.md), the engine [docs/XEN.md](docs/XEN.md).
<br clear="right">

## Felucca (upstream README)

Felucca's own README, as upstream has it. Its install links and support channels are Felucca's: for FM-1 Xenosynth,
use this fork's site and [XEN_FORK.md](XEN_FORK.md).

> **Felucca 1.x is now Legacy** and receives bug fixes as needed. **[Fune](https://github.com/hugelton/Fune)**, a small music studio for multiple platforms, is Hügelton's successor to Felucca ([web installer for the FM-1](https://hugelton.com/fune/install/)). Fune is currently not compatible with Felucca: songs, presets and plugins do not currently carry over.
>
> Before switching to Fune, save a full backup with the [web editor](https://hugelton.github.io/Felucca/webapp/editor/) (BACKUP > Save). To return to Felucca from Fune, put M-VAVE's official firmware back with their updater, then install Felucca with the [web installer](https://hugelton.github.io/Felucca/); restore the backup from the web editor (BACKUP > Restore).

Felucca is open-source custom synthesizer firmware for the **M-VAVE FM-1**.

The FM-1 is the only supported hardware target. This project does not provide, maintain, or accept requests for ports to other devices or software platforms.

### Install

**Stable release: 1.8.6.** Connect your FM-1 by USB and use the [web installer](https://hugelton.github.io/Felucca/) in Chrome or Edge. The installer offers a way back to the official V15 or V16 firmware. Back up your projects and presets before changing firmware.

**Newer FM-1 flash.** Some newer FM-1 units use UC25HQ80 flash (JEDEC ID `0xB36014`). 1.8.2 and later recognise it. On such a unit, 1.8.1 and earlier cannot start an update; see the [1.8.2 release notes](https://github.com/hugelton/Felucca/releases/tag/v1.8.2) for the way back through the official V15.

### Project resources

- [Web installer](https://hugelton.github.io/Felucca/)
- [Web editor](https://hugelton.github.io/Felucca/webapp/editor/) ([source](https://github.com/hugelton/Felucca-WebApp))
- [Try it in your browser](https://hugelton.github.io/Felucca/webapp/try/): a demo of the firmware, no FM-1 needed
- [Manual and release notes](https://github.com/hugelton/Felucca/wiki/Home)
- [Building from source](BUILDING.md)
- [Issue tracker](https://github.com/hugelton/Felucca/issues)

The firmware uses [Felucca-Engines](https://github.com/hugelton/Felucca-Engines) (MIT) for its built-in sound engines and [felucca-bsp](https://github.com/hugelton/felucca-bsp) (MPL-2.0) for the FM-1 hardware layer. Neither repository implies support for Felucca on other hardware.

### Development and support

Felucca focuses on the FM-1. Third-party modifications and ports are independent projects and are not tested or supported here. Contributions are considered at the maintainer's discretion; no development schedule or ongoing support is promised.

Earlier ports to other platforms (a desktop with SDL2, a libretro core, PortMaster, the M5Stack CoreS3) are kept for research on the [research/platforms](https://github.com/hugelton/Felucca/tree/research/platforms) branch. They come with no guarantee or support; fork the repository to use them.

Felucca is developed with the assistance of AI coding agents (code, tests, documentation, translation, maintenance). Design, features, sounds and direction are the maintainer's or the community's; no generative AI is used for music, icons or artwork. See [On AI-Assisted Development and Responsibility](https://github.com/hugelton/Felucca/discussions/166).

### Credits and licence

Felucca is free software under [GPL-3.0-only](LICENSE); the Hügelton Sample Pack is CC0 1.0. The engines and hardware layer retain their own licences. See [CREDITS.md](CREDITS.md) and [LICENSING.md](LICENSING.md).

M-VAVE and FM-1 are trademarks of their respective owners. Felucca is not affiliated with, endorsed by or supported by M-VAVE.

Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
