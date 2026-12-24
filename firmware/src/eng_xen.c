/* SPDX-License-Identifier: GPL-3.0-only */
/* XEN: pure-sine additive synthesis for xenharmonic tunings. Fixed point, like the other engines.
 *
 * The keys play steps of a tuning, not semitones: note k sounds at
 *     f = C4 * R ^ ((k - 60) / EDO)
 * and each voice is a sum of 16 sine partials. Partial n of a note at f sounds at
 *     f_n = f * n ^ log2(S)
 * so S, the overtone ratio, is the ratio of partial 2 to partial 1: 2.000 is the harmonic series, other values stretch
 * or squeeze every partial the same way. Partial n's level is
 *     a_n(t) = n ^ -p * e ^ (-k (n - 1) t)
 * normalised so the 16 starting levels sum to 1: the spectral tilt p (page 2) sets the balance a note starts with,
 * the overtone decay k (knob 4) makes the higher partials die faster while it sounds; the fundamental never decays.
 * Page 1 (docs/xenosynth/SPEC.md): R (P_E1), EDO (P_E0), S (P_E2), k (P_E3). The ratios are stored -61..93: 5 cents
 * a step from 1.741 to 2.378, 0.05 beyond (1.100 .. 4.000, 3.000 at 73), as cents from a table (xen_tables.h).
 * LOCK makes S follow R, so the timbre is stretched exactly like the tuning (the partials of a chord line up again:
 * Sethares' matched timbres). Page 2 adds two asymmetries, both bipolar, 0 the plain sound exactly:
 *   ALT (P_E5)   the gaps between successive partials alternate: every second partial moves by a = value / 50 of a
 *                step of the series, so partial n is at index m_n = n - a [n even] and sounds at f * m_n ^ log2(S).
 *                Right of 0 the gaps go short-long (partial 2 nearer partial 1), left long-short; two gaps together
 *                stay two steps, so S's stretch is kept, and up to 90 % no gap closes (xen_index_log2)
 *   SKEW (P_E7)  each sine's cycle becomes two half-sines of different lengths: the short half takes
 *                (1 - value / 50) / 2 of the cycle, the long one the rest, its peak d / (1 - d) of the short one's so
 *                the cycle has no DC. Make-up gain gives the partial back the RMS that costs (sqrt((1 - d) / d), the
 *                plain sine's RMS up to +-60 %, at most +6 dB beyond). Right of 0 the up half is the short, tall one,
 *                left the down half. The alias rule (xen_skew_at) lowers it on high partials, and their make-up
 * DICE (HOME page 3) is an action, not a stored value: one detent right (ROLL) is a new random sound, one left
 * (NUDGE) changes the current one a little (xen_dice_req). The sound it made is in the values, so SAVE keeps it.
 *
 * Pitch: each partial's offset from C4 is worked out in 1/16 cent when the note starts or a value changes,
 * as a 1/16 semitone (pitch_inc's table) and a remainder (the host's fine factor, ~0.4 cent). Bend, glide, TUNE
 * and the pitch LFO arrive as m->pitch16 - v->pitch16 and move every partial together. Partials above the
 * table's top (pitch16 2047, ~12.9 kHz) are left out; the last semitone fades them.
 * The keys (xen_keys): one key one step from C4 + ROOT; OCT UP / DOWN move by one period (EDO steps).
 * The state of the partials is the part's engine memory (engines.c eng_mem): phases, pitches and levels.
 * eng_xen.h: the ratios and the starting partials for the dissonance graph, the same numbers the voices use. */
#include "eng_xen.h"
#include "xen_tables.h"

#define XEN_VCOST 280                                 /* fx.c ENG_VCOST: 16 partials, scaled from callgrind against the others (to measure on the FM-1) */
static const char XEN_UNIT_RATIO[] = "";              /* params.c: an F_INT with this unit shows as a ratio (R) */
static const char XEN_UNIT_OVTN[] = "";               /* .. as a ratio, HARM at 2.000 (S) */
static const char XEN_UNIT_TILT[] = "";               /* .. as p = 0.05 x the value, 1.00 for 1/n */
static const char XEN_UNIT_ASYM[] = "%";              /* .. as 2 x the value, signed: +40 % (ALT, SKEW) */
static const char *const N_XEN_DICE[] = {"NUDGE", "-", "ROLL", 0};   /* left: MUTATE, right: a new random sound */

typedef struct {
    uint32_t ph[XEN_NP];                              /* phase */
    uint32_t dexp[XEN_NP];                            /* overtone decay so far: log2 attenuation, Q24 */
    uint32_t dstep[XEN_NP];                           /* .. added a block */
    uint32_t tx[XEN_NP];                              /* spectral tilt: log2 attenuation, Q16 */
    int16_t p16[XEN_NP];                              /* pitch in 1/16 semitone (960 = C4) */
    int16_t g[XEN_NP];                                /* the level the last block ended at, Q15 */
    uint8_t fine[XEN_NP];                             /* the rest of the pitch, 1/4096 of the increment */
    int8_t sk[XEN_NP];                                /* SKEW on this partial (the alias rule's), 0: a plain sine */
    int32_t norm;                                     /* 1 / the sum of the 16 starting levels, Q15 */
    uint8_t n;                                        /* partials below the top */
} xen_v_t;

typedef struct {
    xen_v_t v[NVOICE];
    int16_t snap[8];                                  /* EDO .. SKEW as the voices were last set up for */
    uint32_t rng, tick;
} xen_part_t;
ENG_MEM_FITS("XEN", sizeof(xen_part_t));
static xen_part_t *xen_of(const track_t *t) { return (xen_part_t *)ENG_MEM(t - trk); }

static int32_t xen_ratio_c16(int32_t v) { return XEN_RATIO_C16[clamp(v, XEN_RATIO_MIN, XEN_RATIO_MAX) - XEN_RATIO_MIN]; }
static int32_t xen_ratio_milli(int32_t v) { return XEN_RATIO_MILLI[clamp(v, XEN_RATIO_MIN, XEN_RATIO_MAX) - XEN_RATIO_MIN]; }

/* DICE asked for on track t (HOME page 3, ui_xen.c): 1 ROLL, -1 NUDGE. The UI writes it, the track's next block rolls
 * and puts 0 back, as DICE's stored value did before ALT and SKEW took P_E5 and P_E7 */
static int16_t xen_dice_req[NTRK];

/* log2(x) for x >= 1, Q16: XEN_LOG2M_Q16 interpolated, within 1 of the rounded value (0.04 cent on a partial) */
static uint32_t xen_log2_q16(uint32_t x)
{
    uint32_t e = 0, f, i;
    while (x >> (e + 1u))
        e++;
    f = e > 24u ? x >> (e - 24u) : x << (24u - e);                /* 1.f, Q24 */
    i = (f >> 16) & 255u;
    return (e << 16) + XEN_LOG2M_Q16[i] + (((XEN_LOG2M_Q16[i + 1u] - XEN_LOG2M_Q16[i]) * (f & 0xFFFFu) + 0x8000u) >> 16);
}

/* Partial n (1..16) as an index of the series, log2 of it in Q16: n itself, or as ALT (alt, the stored value) moves
 * it. ALT's alternating gaps are the one asymmetry so far: another kind would be another case here, and the voices,
 * the graphs (xen_partials) and the tests all follow it. alt > 0 moves the even partials down (m = n - alt / 50), so
 * the gaps go short-long from partial 1; within -45..45 every gap keeps at least a tenth of a step */
static uint32_t xen_index_log2(uint32_t n, int32_t alt)
{
    alt = clamp(alt, -XEN_ASYM_MAX, XEN_ASYM_MAX);
    if (!alt || (n & 1u))
        return XEN_LOG2N_Q16[n];
    return xen_log2_q16((uint32_t)(50 * (int32_t)n - alt)) - XEN_LOG2_50_Q16;
}

/* an index's log2 l (Q16) times cents(S) ot (1/16 cent): the partial's pitch above partial 1, 1/16 cent, rounded */
static int32_t xen_c16(uint32_t l, uint32_t ot) { return (int32_t)((l >> 16) * ot + (((l & 0xFFFFu) * ot + 0x8000u) >> 16)); }

/* norm x 2 ^ -x: x a log2 attenuation in Q16, norm and the result Q15, rounded. The shift comes after the multiply so
 * that quiet partials keep their precision (a level 60 dB down is still within 0.1 dB). */
static inline int32_t xen_gain(uint32_t x, int32_t norm)
{
    uint32_t i = x >> 16, f = (x >> 8) & 255u, sh = 15u + i;
    int32_t a, b, m;
    if (i >= 15u)
        return 0;
    a = XEN_EXP2NEG[f];
    b = XEN_EXP2NEG[f + 1u];
    m = a + (((b - a) * (int32_t)(x & 255u)) >> 8);
    return (int32_t)(((uint32_t)m * (uint32_t)norm + (1u << (sh - 1u))) >> sh);
}

/* overtone decay 1 on partial 2: 12 / 127 nepers a second, as log2 in Q24 a block */
#define XEN_DECAY_K ((uint32_t)(12.0 / 127.0 / 0.69314718 * CTL / FS * 16777216.0 + 0.5))

/* the timbre of overtone ratio ot (cents, 1/16), spectral tilt value tv and ALT value alt: each partial's pitch above
 * the first (c16, 1/16 cent) and its tilt as a log2 attenuation (tx, Q16: p log2 n, by the partial's number n, so ALT
 * moves pitches only); returns 1 / the sum of the 16 levels, Q15 */
static int32_t xen_spectrum(uint32_t ot, int32_t tv, int32_t alt, int32_t *c16, uint32_t *tx)
{
    uint32_t k, sum = 0, p20 = (uint32_t)clamp(tv, 0, XEN_TILT_MAX);   /* p = p20 / 20 */
    for (k = 0; k < XEN_NP; k++) {
        c16[k] = xen_c16(xen_index_log2(k + 1u, alt), ot);
        tx[k] = p20 * XEN_LOG2N_Q16[k + 1] / 20u;
        sum += (uint32_t)xen_gain(tx[k], 32768);
    }
    return (int32_t)((32767u << 15) / sum);                         /* (partial 1 alone is 32767: never 0) */
}

static void xen_partials(int32_t s_v, int32_t tilt_v, int32_t alt_v, uint16_t *lvl, int32_t *c16)
{
    int32_t c[XEN_NP], norm;
    uint32_t tx[XEN_NP], k;
    norm = xen_spectrum((uint32_t)xen_ratio_c16(s_v), tilt_v, alt_v, c, tx);
    for (k = 0; k < XEN_NP; k++) {
        if (lvl)
            lvl[k] = (uint16_t)xen_gain(tx[k], norm);             /* xen_render's level at the start of a note */
        if (c16)
            c16[k] = c[k];
    }
}

static int32_t xen_track_partials(const int16_t *p, uint16_t *lvl, int32_t *c16)
{
    xen_partials(p[P_E6] ? p[P_E1] : p[P_E2], p[P_E4], p[P_E5], lvl, c16);
    return xen_ratio_c16(p[P_E1]);
}

static int32_t xen_track_stretch(const int16_t *p) { return xen_ratio_c16(p[P_E6] ? p[P_E1] : p[P_E2]); }

static void xen_track_shift(const int16_t *p, int32_t *sh)
{
    uint32_t ot = (uint32_t)xen_track_stretch(p), k;
    for (k = 0; k < XEN_NP; k++)
        sh[k] = xen_c16(xen_index_log2(k + 1u, p[P_E5]), ot) - xen_c16(XEN_LOG2N_Q16[k + 1], ot);
}

static void xen_track_atten(const int16_t *p, uint32_t *att)
{
    uint32_t k, p20 = (uint32_t)clamp(p[P_E4], 0, XEN_TILT_MAX);
    for (k = 0; k < XEN_NP; k++)
        att[k] = p20 * XEN_LOG2N_Q16[k + 1] / 20u;                  /* (xen_spectrum's tx) */
}

static int xen_voice_atten(const track_t *t, uint32_t note, uint32_t *att)
{
    const xen_v_t *x;
    uint32_t k, j, pick = NVOICE;
    for (j = 0; j < NVOICE; j++) {                                  /* the note's voice; else the lowest held */
        const voice_t *v = &t->v[j];
        if (!v->active || !v->gate)
            continue;
        if (v->note == note) {
            pick = j;
            break;
        }
        if (pick == NVOICE || v->note < t->v[pick].note)
            pick = j;
    }
    if (pick == NVOICE)
        return 0;
    x = &xen_of(t)->v[pick];
    for (k = 0; k < XEN_NP; k++) {
        uint32_t a = x->tx[k] + (x->dexp[k] >> 8);                  /* (xen_render's attenuation) */
        att[k] = k >= x->n || a > XEN_ATT_OFF ? XEN_ATT_OFF : a;
    }
    return 1;
}

/* SKEW value sv on a partial at pitch p16 (1/16 semitone), the alias rule. A skewed sine has harmonics, falling as
 * 1 / h^2 (its slope breaks where the halves meet), and more of them the shorter its short half. That half lasts at
 * least XEN_SKEW_MIN samples here: a half-sine of FS / 12 (3.7 kHz) at most, so the harmonics that fold over 22 kHz
 * stay 30 dB or more under the partial. Skew fades as a partial rises, from (1 - 12 f / FS) x 50 down: 1 kHz keeps
 * 36 of 45, 2 kHz 23, 3.7 kHz and up a plain sine. Work at a note's start (xen_setup), none per sample */
#define XEN_SKEW_MIN 6u
static int32_t xen_skew_at(int32_t sv, uint32_t p16)
{
    int32_t a = clamp(sv < 0 ? -sv : sv, 0, XEN_ASYM_MAX);
    int32_t lim = 50 - (int32_t)(((pitch_inc(p16) >> 16) * (100u * XEN_SKEW_MIN)) >> 16);   /* 50 (1 - 2 N f / FS) */
    if (a > lim)
        a = lim > 0 ? lim : 0;
    return sv < 0 ? -a : a;
}

/* partials, pitches and levels of voice v from the part's values; restart = the overtone decay from the start */
static void xen_setup(const track_t *t, const voice_t *v, xen_v_t *x, int restart)
{
    const int16_t *p = t->p;
    int32_t edo = clamp(p[P_E0], 1, XEN_EDO_MAX), per = xen_ratio_c16(p[P_E1]), c16[XEN_NP], base;
    uint32_t ot = (uint32_t)(p[P_E6] ? per : xen_ratio_c16(p[P_E2]));
    uint32_t dk = (uint32_t)clamp(p[P_E3], 0, 127) * XEN_DECAY_K, k;

    x->norm = xen_spectrum(ot, p[P_E4], p[P_E5], c16, x->tx);      /* over all 16, so a high note is not louder */
    base = ((int32_t)v->note - 60) * per / edo;                     /* the note: cents from C4, 1/16 */
    for (k = 0; k < XEN_NP; k++) {
        int32_t c = base + c16[k];
        int32_t q = c >= 0 ? c / 100 : -((-c + 99) / 100);           /* 1/16 semitone = 100 x 1/16 cent */
        int32_t p16 = 960 + q;
        if (p16 > 2047)
            break;                                                  /* the partials only rise */
        x->p16[k] = (int16_t)clamp(p16, 0, 2047);
        x->fine[k] = (uint8_t)(((c - q * 100) * 2367 + 8000) / 16000);   /* cents_inc's factor for the rest, rounded */
        x->sk[k] = (int8_t)(p[P_E7] ? xen_skew_at(p[P_E7], (uint32_t)x->p16[k]) : 0);
        x->dstep[k] = dk * k;                                       /* (n - 1) x k */
        if (restart)
            x->dexp[k] = 0;
    }
    x->n = (uint8_t)k;                                              /* the rest fade out (xen_render) */
}

static void xen_note_on(track_t *t, voice_t *v)
{
    xen_setup(t, v, &xen_of(t)->v[v - t->v], 1);
}

/* sine_i (Felucca-Engines' dsp.c: SINE linearly interpolated), the same value for every phase, with the slope from a
 * table (XEN_SINE_D) instead of a second read and a subtraction: 6 instructions instead of 9 on the host. XEN's
 * partials are most of its cost (16 a voice), so this is where it counts; xen_test checks the two agree */
static inline int32_t xen_sine(uint32_t ph)
{
    uint32_t i = ph >> 22;
    return SINE[i] + ((XEN_SINE_D[i] * (int32_t)((ph >> 7) & 0x7FFFu)) >> 15);
}

/* SKEW on one partial for a block of n samples: acc += its cycles, from phase ph (step inc) and level g to tgt; returns
 * the phase after. The cycle's halves are half-sines over their own lengths: half h's own phase w (the up half 0 .. 2^31,
 * the down half 2^31 .. 2^32) is (ph >> 16) k_h + b_h, a 16-bit phase times the half's reciprocal (32-bit products
 * only, as FORMANT's glottal pulse), and its level is the partial's times a_h. Inside a half w steps by wi_h as ph by
 * inc, so a sample costs the plain sine's and a test of w's top bit; where w leaves its half, w, its step and the
 * half's level start again from ph itself, so the steps' rounding never adds up. a_h carries the make-up gain
 * (XEN_SKEW_AS / AL: the RMS the skew took, up to +6 dB), so it costs nothing a sample; a_h < 2^16 keeps g a_h and
 * sine x level in 32 bits. A half under 2 samples (a partial bent far up past the alias rule): the plain sine, no
 * make-up */
static uint32_t xen_skew_block(int32_t *acc, uint32_t n, uint32_t ph, uint32_t inc, int32_t sk, int32_t g, int32_t tgt)
{
    uint32_t s = (uint32_t)(sk < 0 ? -sk : sk), d1, k[2], b[2], wi[2], h, i;
    int32_t a[2], g0[2], dg[2];
    if (inc > (uint32_t)XEN_SKEW_D16[s] << 15) {
        int32_t d = (tgt - g) >> CTL_LOG2;
        for (i = 0; i < n; i++, ph += inc, g += d)
            acc[i] += (xen_sine(ph) * g) >> 15;
        return ph;
    }
    if (sk > 0) {                                                   /* the up half the short, tall one */
        d1 = XEN_SKEW_D16[s];
        k[0] = XEN_SKEW_KS[s];
        k[1] = XEN_SKEW_KL[s];
        a[0] = XEN_SKEW_AS[s];
        a[1] = XEN_SKEW_AL[s];
    } else {                                                        /* the down half */
        d1 = 65536u - XEN_SKEW_D16[s];
        k[0] = XEN_SKEW_KL[s];
        k[1] = XEN_SKEW_KS[s];
        a[0] = XEN_SKEW_AL[s];
        a[1] = XEN_SKEW_AS[s];
    }
    b[0] = 0;
    b[1] = 0x80000000u - d1 * k[1];                                 /* (mod 2^32: 2^31 + (ph16 - d1) k) */
    for (h = 0; h < 2u; h++) {
        wi[h] = (inc >> 16) * k[h] + ((((inc & 0xFFFFu) >> 4) * k[h]) >> 12);   /* inc k / 2^16, 32-bit products */
        g0[h] = (g * a[h]) >> 15;
        dg[h] = (((tgt * a[h]) >> 15) - g0[h]) >> CTL_LOG2;
    }
    for (i = 0; i < n;) {
        uint32_t p16 = (ph + i * inc) >> 16, w, step, top;
        int32_t gg, dgg;
        h = p16 >= d1;
        w = p16 * k[h] + b[h];
        step = wi[h];
        top = h << 31;
        gg = g0[h] + (int32_t)i * dg[h];
        dgg = dg[h];
        do {
            acc[i++] += (xen_sine(w) * gg) >> 15;
            w += step;
            gg += dgg;
        } while (i < n && !((w ^ top) >> 31));
    }
    return ph + n * inc;
}

/* the plain sines of a block, two partials a pass over it: acc is read and written once for both, which saves a load,
 * a store and the loop's count on each partial's sample (the sum is the same, an integer one in another order) */
static void xen_sines2(int32_t *acc, uint32_t n, uint32_t *ph, const uint32_t *inc, const int32_t *g, const int32_t *dg)
{
    uint32_t i, pa = ph[0], pb = ph[1], ia = inc[0], ib = inc[1];
    int32_t ga = g[0], gb = g[1], da = dg[0], db = dg[1];
    for (i = 0; i < n; i++) {
        acc[i] += ((xen_sine(pa) * ga) >> 15) + ((xen_sine(pb) * gb) >> 15);
        pa += ia;
        pb += ib;
        ga += da;
        gb += db;
    }
    ph[0] = pa;
    ph[1] = pb;
}

static void xen_render(track_t *t, voice_t *v, int32_t *out, uint32_t n, const vmod_t *m)
{
    xen_v_t *x = &xen_of(t)->v[v - t->v];
    int32_t acc[CTL], dp = m->pitch16 - v->pitch16, fine = m->fine, pg[XEN_NP], pdg[XEN_NP];
    uint32_t i, k, np = 0, pinc[XEN_NP], pph[XEN_NP];
    uint8_t pk[XEN_NP];                                             /* the plain sines that sound this block */
    for (i = 0; i < n; i++)
        acc[i] = 0;
    for (k = 0; k < XEN_NP; k++) {
        int32_t p = x->p16[k] + dp, tgt, g;
        uint32_t inc;
        if (x->dexp[k] < (15u << 24))
            x->dexp[k] += x->dstep[k];
        tgt = k >= x->n || p >= 2047 || p < 0 ? 0 : xen_gain(x->tx[k] + (x->dexp[k] >> 8), x->norm);
        if (p > 2047 - 16 && p < 2047)                              /* the last semitone fades out */
            tgt = tgt * (2047 - p) >> 4;
        g = x->g[k];
        if (!tgt && !g)
            continue;
        p = clamp(p, 0, 2047);
        inc = pitch_inc((uint32_t)p);
        inc += (uint32_t)((int32_t)(inc >> 12) * (x->fine[k] + fine));
        if (!x->sk[k]) {                                            /* (below, two at a time) */
            pk[np] = (uint8_t)k;
            pph[np] = x->ph[k];
            pinc[np] = inc;
            pg[np] = g;
            pdg[np++] = (tgt - g) >> CTL_LOG2;
        } else {
            x->ph[k] = xen_skew_block(acc, n, x->ph[k], inc, x->sk[k], g, tgt);
        }
        x->g[k] = (int16_t)tgt;
    }
    for (k = 0; k + 1u < np; k += 2u)
        xen_sines2(acc, n, &pph[k], &pinc[k], &pg[k], &pdg[k]);
    if (k < np) {                                                   /* (an odd one) */
        uint32_t ph = pph[k], inc = pinc[k];
        int32_t g = pg[k], dg = pdg[k];
        for (i = 0; i < n; i++) {
            acc[i] += (xen_sine(ph) * g) >> 15;
            ph += inc;
            g += dg;
        }
        pph[k] = ph;
    }
    for (k = 0; k < np; k++)
        x->ph[pk[k]] = pph[k];
    for (i = 0; i < n; i++)
        out[i] += voice_amp(acc[i], m, i);
}

/* DICE */
static uint32_t xen_rnd(xen_part_t *xp, uint32_t n)
{
    uint32_t s = xp->rng ? xp->rng : 0x9E3779B9u ^ (xp->tick * 2654435761u);
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    xp->rng = s;
    return n ? s % n : 0u;
}
static void xen_bump(int16_t *p, int32_t d, int32_t lo, int32_t hi) { *p = (int16_t)clamp(*p + d, lo, hi); }

/* the ranges are those of XEN's first layout, as ratios and exponents: R 2.000 or 1.83..2.22, S 1.95..2.29 or (one in
 * four) 2.31..3.46, k 0..46 %, p 0.35..2.20; ALT now and then, SKEW now and then and gently (it makes a sound quieter
 * and brighter); a NUDGE moves a ratio by 5 or 10 cents and ALT and SKEW a step where they are on. DICE never touches
 * LOCK: it is the user's (it used to turn it on in four rolls of ten, and KNOB 3 then seemed dead); a ROLL makes S = R
 * instead */
static void xen_dice(track_t *t, xen_part_t *xp, int fresh)
{
    int16_t *p = t->p;
    if (!xp->rng)
        xp->rng = 0x9E3779B9u ^ (xp->tick * 2654435761u);           /* the time of the first detent: the seed */
    if (fresh) {
        p[P_E0] = (int16_t)(5 + xen_rnd(xp, 27));                    /* 5..31 EDO */
        int32_t matched, s;
        p[P_E1] = (int16_t)(xen_rnd(xp, 10) < 3 ? 0 : -30 + (int32_t)xen_rnd(xp, 67));   /* 2.000, or 1.83..2.22 */
        matched = xen_rnd(xp, 10) < 4;                               /* four in ten: S = R, a matched timbre */
        s = xen_rnd(xp, 4) ? -9 + (int32_t)xen_rnd(xp, 56) : 50 + (int32_t)xen_rnd(xp, 33);
        p[P_E2] = (int16_t)(matched ? p[P_E1] : s);                  /* (S itself, not LOCK: KNOB 3 still moves it) */
        p[P_E3] = (int16_t)xen_rnd(xp, 60);
        p[P_E4] = (int16_t)(7 + xen_rnd(xp, 38));
        s = xen_rnd(xp, 2) ? 1 : -1;                                 /* ALT one roll in four, 8..40 % */
        p[P_E5] = (int16_t)(xen_rnd(xp, 4) ? 0 : s * (4 + (int32_t)xen_rnd(xp, 17)));
        s = xen_rnd(xp, 2) ? 1 : -1;                                 /* SKEW one in five, modestly: 6..24 % */
        p[P_E7] = (int16_t)(xen_rnd(xp, 5) ? 0 : s * (3 + (int32_t)xen_rnd(xp, 10)));
    } else {
        int32_t matched = p[P_E2] == p[P_E1];
        if (!xen_rnd(xp, 4))
            xen_bump(&p[P_E0], xen_rnd(xp, 2) ? 1 : -1, 1, XEN_EDO_MAX);
        xen_bump(&p[P_E1], (int32_t)xen_rnd(xp, 3) - 1, XEN_RATIO_MIN, XEN_RATIO_MAX);
        if (matched)
            p[P_E2] = p[P_E1];                                      /* a matched timbre stays matched */
        else if (!p[P_E6])
            xen_bump(&p[P_E2], (int32_t)xen_rnd(xp, 5) - 2, XEN_RATIO_MIN, XEN_RATIO_MAX);
        xen_bump(&p[P_E3], (int32_t)xen_rnd(xp, 11) - 5, 0, 127);
        xen_bump(&p[P_E4], (int32_t)xen_rnd(xp, 7) - 3, 0, XEN_TILT_MAX);
        if (p[P_E5])                                                /* ALT and SKEW a step, where they are on */
            xen_bump(&p[P_E5], (int32_t)xen_rnd(xp, 3) - 1, -XEN_ASYM_MAX, XEN_ASYM_MAX);
        if (p[P_E7])
            xen_bump(&p[P_E7], (int32_t)xen_rnd(xp, 3) - 1, -XEN_ASYM_MAX, XEN_ASYM_MAX);
    }
}

/* once a block: DICE, and the sounding voices follow a change of the values (a knob turned while they play) */
static void xen_block(track_t *t)
{
    xen_part_t *xp = xen_of(t);
    uint32_t k, same = 1;
    xp->tick++;
    if (xen_dice_req[t - trk]) {
        xen_dice(t, xp, xen_dice_req[t - trk] > 0);
        xen_dice_req[t - trk] = 0;
    }
    for (k = 0; k < 8u; k++)
        if (xp->snap[k] != t->p[P_E0 + k]) {
            xp->snap[k] = t->p[P_E0 + k];
            same = 0;
        }
    if (same)
        return;
    for (k = 0; k < NVOICE; k++)
        if (t->v[k].active)
            xen_setup(t, &t->v[k], &xp->v[k], 0);
}

/* key k: one step of the tuning each, from C4 + ROOT; OCT UP / DOWN move by a period */
static int32_t xen_keys(const track_t *t, uint32_t k)
{
    int32_t edo = clamp(t->p[P_E0], 1, XEN_EDO_MAX);
    return clamp(60 + t->p[P_ROOT] + edo * song.octave + (int32_t)k, 0, 127);
}

/* docs/xenosynth/SPEC.md, "Factory presets": R and S stored explicitly (LOCK off, so knob 3 always does something);
 * the envelopes and FX sends are those of XEN's first presets */
static const preset_t XEN_PRESETS[] = {
    /* name, {EDO, R, S, DECAY k, TILT p, ALT, LOCK, SKEW}, {A D S R}, fenv, mono */
    {"HARMONIC 12", {12, 0, 0, 20, 20, 0, 0, 0}, {2, 80, 70, 50}, 0, 0, FX(0, 0, 20, 30)},          /* 2.000, 2.000 */
    {"STRETCH 12", {12, 0, 8, 20, 20, 0, 0, 0}, {2, 85, 50, 60}, 0, 0, FX(0, 0, 20, 40)},           /* S 2.047 (+40 ct) */
    {"10 OF 2.10", {10, 17, 17, 25, 20, 0, 0, 0}, {2, 85, 50, 60}, 0, 0, FX(0, 20, 20, 40)},        /* 2.101, 2.101 */
    {"BOHLEN PIERCE", {13, 73, 73, 15, 16, 0, 0, 0}, {10, 90, 80, 70}, 0, 0, FX(0, 30, 0, 50)},     /* 3.000, 3.000 */
    {"19 BELL", {19, 0, 56, 50, 12, 0, 0, 0}, {0, 95, 0, 90}, 0, 0, FX(0, 0, 30, 70)},              /* S 2.351 (the spec rounds it 2.352) */
    {"SLENDRO 5", {5, 0, 61, 57, 11, 0, 0, 0}, {0, 90, 0, 85}, 0, 0, FX(0, 0, 40, 60)},             /* S 2.400 */
    {"GLASS 7", {7, -9, -9, 10, 7, 0, 0, 0}, {60, 100, 100, 80}, 0, 0, FX(0, 50, 20, 70)},          /* 1.949, 1.949 */
    {"ORGAN 31", {31, 0, 0, 0, 28, 0, 0, 0}, {0, 127, 127, 30}, 0, 0, FX(0, 40, 0, 30)},            /* p 1.40 */
};

static const engine_t ENG_XEN = {
    .name = "XEN",
    .page_title = {"TUNE", "SPEC"},
    .edit = {
        {"DIV", F_INT, 1, XEN_EDO_MAX, 12, 0, "EDO"},                /* N, divisions of the period: "12 EDO" (a label EDO would hide the unit) */
        {"OCT", F_INT, XEN_RATIO_MIN, XEN_RATIO_MAX, 0, 0, XEN_UNIT_RATIO},   /* R, the period: 2.000 an octave */
        {"OVTN", F_INT, XEN_RATIO_MIN, XEN_RATIO_MAX, 0, 0, XEN_UNIT_OVTN},   /* S, partial 2 / partial 1: HARM 2.000 */
        {"DECAY", F_PCT, 0, 127, 20, 0, 0},                          /* k = 12 / 127 x value per second and partial */
        {"TILT", F_INT, 0, XEN_TILT_MAX, 20, 0, XEN_UNIT_TILT},      /* p = 0.05 x value (page 2): 1.00 = 1 / n */
        {"ALT", F_INT, -XEN_ASYM_MAX, XEN_ASYM_MAX, 0, 0, XEN_UNIT_ASYM},   /* alternating gaps (page 2; was PARTS, then unused: 0) */
        {"LOCK", F_ONOFF, 0, 1, 0, 0, 0},
        {"SKEW", F_INT, -XEN_ASYM_MAX, XEN_ASYM_MAX, 0, 0, XEN_UNIT_ASYM},  /* skewed sines (page 2; was DICE, 0 at rest) */
    },
    .presets = XEN_PRESETS,
    .npresets = NELEM(XEN_PRESETS),
    .knob = {P_E1, P_E0, P_E2, P_E3},                                /* HOME, page 1: R, EDO, S, k (the spec's knobs 1..4) */
    .note_on = xen_note_on,
    .render = xen_render,
    .block = xen_block,
    .keys = xen_keys,
    .mem = sizeof(xen_part_t),
};
typedef char xen_fav_fits[NELEM(XEN_PRESETS) <= 8u ? 1 : -1];   /* favorites.c: one byte of favourites */

#if FELUCCA_XENOSYNTH
/* FM-1 Xenosynth's HOME pages (ui_xen.c): the four cards KNOB 1..4 edit on each, a row a page, SELECT steps them.
 * Page 1 is .knob (the tuning and the timbre); page 2 the shape of the timbre: TILT, LOCK, ALT, SKEW; page 3 DICE.
 * A card is a parameter id, or one of these two, which store nothing (xen_home_card) */
#define XEN_ID_DICE 0xFEu                                            /* DICE, an action: xen_dice_req */
#define XEN_ID_NONE 0xFFu                                            /* an empty card */
static const uint8_t XEN_HOME_PAGES[][4] = {
    {P_E1, P_E0, P_E2, P_E3},                                        /* R, EDO, S, overtone decay */
    {P_E4, P_E6, P_E5, P_E7},                                        /* spectral tilt, LOCK, ALT, SKEW */
    {XEN_ID_DICE, XEN_ID_NONE, XEN_ID_NONE, XEN_ID_NONE},            /* DICE (the rest for what comes next) */
};
#define XEN_HOME_NPAGES ((uint32_t)NELEM(XEN_HOME_PAGES))
static const param_desc_t XEN_DICE_DESC = {"DICE", F_INT, -1, 1, 0, N_XEN_DICE, 0};
static const param_desc_t XEN_NONE_DESC = {"-", F_INT, 0, 0, 0, 0, 0};
static int16_t xen_none_v;                                           /* an empty card's value: 0 */

/* HOME's card id on track t: DICE or an empty card, its description and *vp the value it shows (DICE: the request,
 * back to 0 within a block); 0 for a parameter (track_desc, t->p) */
static const param_desc_t *xen_home_card(track_t *t, uint32_t id, int16_t **vp)
{
    if (id == XEN_ID_DICE) {
        *vp = &xen_dice_req[t - trk];
        return &XEN_DICE_DESC;
    }
    if (id == XEN_ID_NONE) {
        xen_none_v = 0;
        *vp = &xen_none_v;
        return &XEN_NONE_DESC;
    }
    return 0;
}

/* vp is a card's value that is no parameter (xen_home_card): a turn sets it and nothing else (no automation, no MIDI
 * LEARN, no undo) */
static int xen_card_action(const int16_t *vp) { return vp == &xen_none_v || (vp >= xen_dice_req && vp < xen_dice_req + NTRK); }

/* S follows R on track t: XEN with LOCK on */
static int xen_s_locked(const track_t *t) { return t->eng_req % NENGINES == ENGI_XEN && t->p[P_E6]; }

/* parameter id of track t is about to be set by hand (KNOB 3 on HOME, a MIDI CC): S with LOCK on lets LOCK go, so the
 * edit is heard. S first takes the stored value of the S that sounded, R's (the two share one mapping), so a knob's
 * detent moves the sound one step from where it was, with no jump; then LOCK goes off. In that order the audio
 * interrupt sees the same S at every moment between the two writes. 1: LOCK was let go */
static int xen_lock_release(track_t *t, uint32_t id)
{
    if (id != P_E2 || !xen_s_locked(t))
        return 0;
    t->p[P_E2] = t->p[P_E1];
    t->p[P_E6] = 0;
    return 1;
}
#endif
