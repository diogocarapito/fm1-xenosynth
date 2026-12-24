# FM-1 Xenosynth — a fork of Felucca

FM-1 Xenosynth is [Felucca](https://github.com/hugelton/Felucca) (GPL-3.0, by Hügelton Instruments) for the M-VAVE FM-1,
plus **XEN**: an additive engine of 16 sine partials in any equal division of any period, with a stretchable partial
series, a live dissonance graph, spectrum and spectrogram on HOME, random sound generation (DICE) and the FM-1's own
preset library. The engine is described in [docs/XEN.md](docs/XEN.md), the design in
[docs/xenosynth/SPEC.md](docs/xenosynth/SPEC.md).

Everything else is upstream Felucca, kept up to date by rebasing (below). This fork is not supported by Hügelton: report
its problems here, not on Felucca's tracker. The code keeps Felucca's names (`felucca.c`, `FELUCCA_*`, `felucca.wasm`,
the FM-1's USB name "Felucca") so that the rebase stays clean and Felucca's installer and editor still find the FM-1.

**Its own identity.** The package and the firmware are the fork's own: `xenosynth-X.Y.Z.fwsc`, identity
`FM-1_47XYZ` (`FM-1_47186` for 1.8.6; `FM-1_47000` for builds without `--release`), not Felucca's `FM-1_9XY`, as the
[Firmware Hub](https://thefirmwarehub.com/submit/) asks (`tools/build.py`, `FELUCCA_XENOSYNTH`; at 0 a build is
Felucca's `FM-1_9XY` again). The running firmware answers M-UPGRADE's plain handshake with `FM-1_471` (name, `_` and
three digits: M-UPGRADE 3.11 refuses more) and the installers' query with the body `01` with the whole `FM-1_47186`,
which they compare with the package after an install (`firmware/bsp/chip/ota.c`; `web/fm1ota.js` and
`tools/fm1_install.py` ask for it). The update loader keeps Felucca's `ota-FM-1_900`: hosts find a waiting loader by
`ota-FM-1`, M-UPGRADE takes it, and the hub resumes an interrupted update of the `FM-1_9NN` form (its notes on Felucca's loader).

## What is where

| Path | What |
|---|---|
| `firmware/src/eng_xen.c` | the XEN engine |
| `firmware/src/xen_tables.h` | its tables (made by `tools/gen_xen_tables.py`) |
| `firmware/src/xen_diss.c`, `ui_xen_graph.c` | the dissonance curve and HOME's graph of it |
| `firmware/src/ui_xen.c` | FM-1 Xenosynth's controls (`FELUCCA_XENOSYNTH` in `core.h`): HOME pages, PRESETS by engine |
| `tests/xen_test.c` | its tests: every partial's pitch, keys, DICE, the ratio display, preset renders |
| `web/emu/xen_screens.mjs` | the emulator on the XEN graph; writes `docs/xenosynth/screens/` |
| `tools/xen/` | this fork's scripts (below) |
| `.github/workflows/xen.yml` | GitHub: tests, the virtual FM-1, the firmware, the site |
| `docs/XEN.md` | the engine's manual |
| everything else | Felucca, as upstream |

## 1. The virtual FM-1

**Online:** `https://<you>.github.io/fm1-xenosynth/` once the fork is set up (step 3): the firmware in WebAssembly, in any
current browser. It powers on as the FM-1 Xenosynth: tracks 1–3 on XEN with the dissonance graph on HOME, track 4
DRUM (the controls: the README's "FM-1 Xenosynth demo"). A returning visitor's browser may restore the last session
(the autosave) over that: MENU > SYSTEM > CLEAR ALL, or clearing the site's data, gives the power-on tracks back.

**On this Mac:**

```sh
brew install emscripten
pip3 install Pillow fonttools
tools/xen/emu.sh                 # builds when the sources changed, serves http://localhost:8790/
```

`build/emu` is already built in this folder, so the first run only serves it. Edit `eng_xen.c`, run `emu.sh` again,
reload the page.

Controls (the **i** button on the page lists them): drag a knob up or right (or scroll over it) to turn it, click
buttons and keys; on the computer keyboard Z–' and Q–O
play the keys, 1–= the buttons FX … REC, [ ] OCT, ↑ ↓ SELECT, ← → ALGORITHM; Shift-click holds a button. A MIDI
controller plays through Web MIDI (Chrome or Edge; the checkbox under the panel maps CC 20–27 to the knobs).
The page keeps its "flash" (presets, projects) in the browser.

## 2. Tests

```sh
tools/xen/test.sh                # XEN, every engine's renders, the UI at FELUCCA_XENOSYNTH 1 and 0, the UI renders' lint
                                 # (about 2 minutes)
node web/emu/xen_screens.mjs build/emu/felucca.wasm   # after emu.sh --build: the emulator boots onto the XEN graph;
                                 # rewrites docs/xenosynth/screens/*.png
```

## 3. GitHub (once)

```sh
brew install gh && gh auth login
tools/xen/fork_setup.sh          # fork hugelton/Felucca as <you>/fm1-xenosynth, push, switch on Actions and Pages
```

`origin` becomes your fork and `upstream` Felucca. If your fork's **Actions** tab asks you to enable workflows (GitHub
does this for new forks), click the button, then *FM-1 Xenosynth > Run workflow*. Every push to `main` runs
`.github/workflows/xen.yml`:

- **tests**: `tools/xen/test.sh`, plus the preset renders as WAVs
- **emulator**: the virtual FM-1, checked against the native build bit for bit
- **firmware**: `xenosynth-X.Y.Z.fwsc` (identity `FM-1_47XYZ`, checked in the package), built with JieLi's toolchain
  and SDK, then Felucca's full test suite (downloadable from the run's *Artifacts*)
- **pages**: the site with the virtual FM-1, the installer for that package and the web editor

## 4. A real FM-1

1. **Back up** the FM-1 with the web editor (BACKUP > Save): your site's, or
   [Felucca's](https://hugelton.github.io/Felucca/webapp/editor/).
2. **Install** from your site's installer (Chrome or Edge, FM-1 on USB). It offers the way back to M-VAVE's
   official firmware too.
3. Or build and install from this Mac:

   ```sh
   tools/xen/firmware.sh --serve    # needs Docker Desktop running; fetches JieLi's toolchain and SDK once
   # then http://localhost:8000/webapp/installer/
   ```

   or with the command-line installer: `pip3 install mido python-rtmidi` and
   `python3 tools/fm1_install.py build/xenosynth-X.Y.Z.fwsc` (it should end with `done: the FM-1 runs FM-1_47XYZ`).

Installing firmware is at your own risk. Felucca 1.8.2 and later handle the newer UC25HQ80 flash. If an install
fails and the FM-1 no longer starts, see [FM-1-transporter](https://github.com/kurogedelic/FM-1-transporter).

**Presets:** XEN is engine 14. User presets store the engine number, so XEN sounds saved here are not valid sounds on
stock Felucca (and builds with `FELUCCA_ADPCM=1` move XEN to 15). Keep backups per firmware.

## 5. Following Felucca

```sh
tools/xen/sync_upstream.sh       # rebase on upstream/main, update submodules, run the tests, push
```

Felucca 1.x is in maintenance (bug fixes); Hügelton's successor is Fune, which does not read Felucca's songs or
presets.
