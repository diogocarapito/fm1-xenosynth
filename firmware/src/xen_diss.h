/* SPDX-License-Identifier: GPL-3.0-only */
/* The Xenosynth dissonance curve (xen_diss.c): Sethares' sensory dissonance of two notes of the same 16-partial
 * timbre, one value per screen column across one period, in integers (docs/xenosynth/SPEC.md, "Tech spec:
 * dissonance computation"). It only computes: the HOME graph (ui_graph.c) draws what it publishes.
 *
 * Use from the UI loop, never the audio interrupt:
 *     xen_diss_start(&in);           after R, S, the levels or f0 change (unchanged inputs: does nothing)
 *     xen_diss_work(budget);         once a frame: up to budget columns, coarse pass first
 *     xen_diss_serial()              changes whenever a new curve is published: redraw then
 *     xen_diss_row(x), xen_diss_dip(x), xen_diss_tick(k), xen_diss_accents()
 * The published curve is double-buffered: the old one stays readable until the new coarse curve (every 4th
 * column, the others interpolated) is ready, and the coarse one until all 224 columns are done. Dips and the
 * accented steps belong to full curves only, so they keep the last full curve's until the new one is done.
 * xen_diss_edo(N) re-marks the ticks at once, as N does not change the curve. Static storage, no malloc. */
#ifndef XEN_DISS_H
#define XEN_DISS_H
#include <stdint.h>

#define XEN_DISS_W 224                  /* columns: x = 0 .. W - 1 spans 0 .. cents(R) */
#define XEN_DISS_HT 132                 /* graph height: rows are 0 (consonant baseline) .. H - 1 (the peak) */
#define XEN_DISS_NP 16                  /* partials a note */
#define XEN_DISS_NMAX 127               /* the largest EDO the ticks are marked for */
#define XEN_DISS_COARSE 57              /* columns of the coarse pass: 0, 4, .. 220 and 223 */
/* A budget for xen_diss_work a UI frame: a column is at most 256 pair terms (~50 instructions each) and 16 upper
 * partials, so 64 columns are about 1M cycles, under 3 ms at 360 MHz: the coarse curve in one frame, the full one
 * in four. An estimate from host builds, to be measured on the FM-1 (milestone 4). */
#define XEN_DISS_FRAME_COLS 64

typedef struct {
    uint32_t period_cq4;                /* cents(R), 1/16 cent (the engine's unit): 2:1 = 19200 */
    uint32_t stretch_cq4;               /* cents(S), 1/16 cent: partial n at f x n ^ log2(S); harmonic = 19200 */
    int32_t shift_cq4[XEN_DISS_NP];     /* partial n + 1 moved from there, 1/16 cent (XEN's ALT: eng_xen.h
                                         * xen_track_shift; all 0: the plain series) */
    uint32_t f0_q8;                     /* the reference (track root), Hz Q8: C4 = 66976 (XEN_DISS_F0_C4) */
    uint16_t level[XEN_DISS_NP];        /* partial n + 1's level at note start, Q15 (any scale: the curve is
                                         * normalised; xen_diss_levels makes n ^ -p summing to 1) */
} xen_diss_in;

#define XEN_DISS_F0_C4 66976u           /* 261.6256 Hz, Q8 */

/* Inputs */
static void xen_diss_levels(int32_t tilt20, uint16_t out[XEN_DISS_NP]);   /* n ^ -(tilt20 / 20), sum 1 in Q15 */
static int xen_diss_start(const xen_diss_in *in);   /* 1: restarted, 0: the same inputs as now (kept going) */

/* Work */
static int xen_diss_work(int budget);   /* up to budget columns (<= 0: all); returns the columns still to do */
static void xen_diss_compute(const xen_diss_in *in);  /* start and finish at once (tests, first draw) */
static int xen_diss_coarse_ready(void); /* the current inputs' coarse curve is published */
static int xen_diss_done(void);         /* .. and their full curve */
static uint32_t xen_diss_serial(void);  /* +1 at every publish (coarse, full, new ticks): for graph_signature */

/* The published curve */
static const uint8_t *xen_diss_rows(void);   /* XEN_DISS_W rows, 0 .. XEN_DISS_HT - 1 */
static int xen_diss_row(int x);
static int xen_diss_dip(int x);         /* 1: column x is a dip (of the last full curve) */
static int xen_diss_edo(int n);         /* mark the ticks for N steps (1 .. XEN_DISS_NMAX); returns xen_diss_accents */
static int xen_diss_tick(int k);        /* 1: step k (0 .. N) is accented, i.e. a dip within 6 cents of it */
static int xen_diss_accents(void);      /* accented steps among 1 .. N ("5 of 12 steps in dips") */

/* The full curve's raw values (valid while xen_diss_done()): sum over the 256 cross pairs of
 * min(a1, a2) x (e^(A1 s df) - e^(A2 s df)) in Q22 (with Q15 levels): Sethares' d is 5 x this / 2^22. */
static const uint32_t *xen_diss_raw(void);
static uint32_t xen_diss_peak(void);    /* the largest raw value (0: a silent curve) */
#endif
