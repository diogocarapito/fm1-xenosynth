/* SPDX-License-Identifier: GPL-3.0-only */
/* XEN's numbers for the rest of the firmware: the stored page-1 values as ratios and cents, and a timbre's 16
 * partials exactly as the engine starts a note with them, so that the dissonance graph (Milestones 2 and 3) draws the
 * sound the engine plays. eng_xen.c defines these. Like every Felucca source it is compiled into one translation unit
 * (felucca.c, the host tests' hostsim.c, the emulator's felucca_web.c), so they are static, as the engines' own are.
 * All integer, no logarithms: tables from tools/gen_xen_tables.py (xen_tables.h). */
#ifndef ENG_XEN_H
#define ENG_XEN_H
#include <stdint.h>

#define XEN_NP 16                 /* partials a voice: fixed */
#define XEN_EDO_MAX 72            /* P_E0: 1..72 divisions of the period */
#define XEN_RATIO_MIN (-61)       /* P_E1 (octave ratio R), P_E2 (overtone ratio S): -61 = 1.100 .. */
#define XEN_RATIO_MAX 93          /* .. 0 = 2.000, 73 = 3.000, 93 = 4.000 */
#define XEN_TILT_MAX 80           /* P_E4: spectral tilt p = 0.05 x value, 0.00..4.00 */
#define XEN_ASYM_MAX 45           /* P_E5 ALT, P_E7 SKEW: -45..45, 2 % a step (the short gap / half 10 % at the ends) */

/* Stored ratio value v (clamped to XEN_RATIO_MIN..MAX) as cents in 1/16 cent: 2.000 is 19200 (1200 cents). */
static int32_t xen_ratio_c16(int32_t v);

/* Stored ratio value v as the ratio x 1000, rounded, as the screen shows it: 2.000 is 2000. */
static int32_t xen_ratio_milli(int32_t v);

/* The 16 partials of one note at its start, for overtone ratio value s_v (P_E2), spectral tilt value tilt_v (P_E4) and
 * ALT value alt_v (P_E5):
 *   lvl[n - 1]  partial n's level, Q15: 32767 x n^-p / (1^-p + .. + 16^-p), so the 16 sum to 32767 (within rounding);
 *               the overtone decay (P_E3) lowers them from here while the note sounds, the fundamental never.
 *   c16[n - 1]  partial n's pitch above partial 1 in 1/16 cent: log2(m_n) x cents(S), rounded (c16[0] = 0), m_n = n,
 *               or n - alt_v / 50 for an even n (ALT's alternating gaps).
 * Either pointer may be 0. Cost: 16 table reads (ALT: 8 log2s more) and a division. SKEW (P_E7) is not in them: it
 * changes the shape of each partial's cycle, not its pitch, and its harmonics are no partials. */
static void xen_partials(int32_t s_v, int32_t tilt_v, int32_t alt_v, uint16_t *lvl, int32_t *c16);

/* The same for a track's values p (track_t.p): LOCK (P_E6) on makes S = R. Returns cents(R), 1/16 cent. */
static int32_t xen_track_partials(const int16_t *p, uint16_t *lvl, int32_t *c16);

/* cents(S) of a track's values p, 1/16 cent (LOCK on: R's), and each partial's move from n^log2(S) that ALT makes,
 * 1/16 cent (sh[n - 1]: 0 for the odd partials, all 0 at ALT 0): the dissonance curve's inputs */
static int32_t xen_track_stretch(const int16_t *p);
static void xen_track_shift(const int16_t *p, int32_t *sh);

/* FM-1 Xenosynth's OVERTONES view (ui_xen_ovt.c): each partial's level under the fundamental's as a log2 attenuation,
 * Q16 (6.02 dB a unit), att[0] always 0.
 *   xen_track_atten  at the start of a note, from the track's values p: the spectral tilt, p log2 n.
 *   xen_voice_atten  now, in the voice of track t that plays note (held; else its lowest held note's voice): the tilt
 *                    and the overtone decay so far; a partial the voice leaves out (above the pitch table) XEN_ATT_OFF.
 *                    Returns 0 (att untouched) when no voice of t is held. */
#define XEN_ATT_OFF (15u << 16)
static void xen_track_atten(const int16_t *p, uint32_t *att);
static int xen_voice_atten(const track_t *t, uint32_t note, uint32_t *att);

#endif
