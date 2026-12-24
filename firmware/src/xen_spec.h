/* SPDX-License-Identifier: GPL-3.0-only */
/* The Xenosynth HOME SPECTRUM and SPECTROGRAM's analysis (xen_spec.c): the levels of the scope's signal across a
 * log-frequency axis of 224 screen columns, 30 Hz .. 16 kHz, in integers. It only computes: the views (ui_xen_spec.c)
 * draw what it keeps.
 *
 * Use from the UI loop, never the audio interrupt:
 *     xs_analyze(ring, w)         the XS_N samples of ring (a power-of-two ring of XS_N, w its write index: the oldest
 *                                 sample) windowed (Hann), a real FFT, every bin's level, every column's; then the
 *                                 SPECTRUM's smoothed levels and peaks, and the SPECTROGRAM row being gathered
 *     xs_begin(ring, w), xs_end() the same in two halves, for two UI frames: xs_begin takes the samples (the window)
 *                                 and does the first half; xs_end the rest, 1 if there was a begun one to finish.
 *                                 Between them the bins (xs_bin_db) are not valid; the columns and views are the last
 *     xs_row_push()               the gathered row into the SPECTROGRAM's history (its newest row)
 *     xs_reset()                  everything back to silence (a view entered again after a while)
 *     xs_bin_db(k), xs_col_db(x)  this analysis: bin k (0 .. XS_N / 2), column x, in dBFS Q4 (1/16 dB)
 *     xs_disp_db(x), xs_peak_db(x), xs_disp_serial()   the SPECTRUM: fast attack, slow release, peaks held a while
 *     xs_top_db()                 the views' top: auto-ranged in 6 dB steps (as the scope auto-scales), the range
 *                                 XS_RANGE under it; up at once, down 6 dB after ~2 s with everything 9 dB under it
 *     xs_hist_level(r, x), xs_row_serial()             the SPECTROGRAM: row r (0 = newest) level 0 .. 15
 *     xs_hist_row(r), XS_HIST_LEVEL(row, x)            .. a row's levels (two a byte) to read along it
 * 0 dBFS is a full-scale sine centred on a bin. Static storage, no malloc. */
#ifndef XEN_SPEC_H
#define XEN_SPEC_H
#include <stdint.h>

#define XS_N 2048u                      /* the real FFT's length: 46 ms at 44.1 kHz, bins 21.5 Hz apart */
#define XS_NB (XS_N / 2u + 1u)          /* bins 0 .. N / 2 */
#define XS_W 224                        /* columns, the dissonance graph's (x 8 .. 231) */
#define XS_ROWS 47                      /* the SPECTROGRAM's history: rows of 4-bit levels */
#define XS_DB_FLOOR (-120 * 16)         /* the level of silence, dBFS Q4 */
#define XS_RANGE (60 * 16)              /* the views' range under their top (xs_top_db) */
#define XS_TOP_MIN (-24 * 16)           /* .. the lowest top: the bottom never under -84 dBFS (the mix's own hiss) */
#define XS_LEVELS 16                    /* SPECTROGRAM levels: 0 under the range, 15 at the top, 4 dB apart */

static void xs_analyze(const int16_t *ring, uint32_t w);
static void xs_begin(const int16_t *ring, uint32_t w);
static int xs_end(void);
static void xs_row_push(void);
static void xs_reset(void);
static int xs_bin_db(uint32_t k);
static int xs_col_db(int x);
static int xs_disp_db(int x);
static int xs_peak_db(int x);
static uint32_t xs_disp_serial(void);   /* +1 whenever a smoothed level or a peak moves */
static int xs_hist_level(int r, int x);
static const uint8_t *xs_hist_row(int r);   /* row r (0 = newest; 0 <= r < XS_ROWS): XS_HIST_LEVEL(row, x) its column x */
#define XS_HIST_LEVEL(row, x) ((x) & 1 ? (row)[(x) / 2] >> 4 : (row)[(x) / 2] & 15)
static uint32_t xs_row_serial(void);    /* +1 at every row pushed while there is something to show */
static int xs_top_db(void);
static int xs_level_of(int rel);        /* dB Q4 under the top (<= 0) -> 0 .. 15 */
#endif
