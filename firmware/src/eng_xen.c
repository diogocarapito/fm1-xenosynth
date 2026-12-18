/* SPDX-License-Identifier: GPL-3.0-only */
/* XEN: pure-sine additive synthesis for xenharmonic tunings. Fixed point, like the other engines.
 *
 * The keys play steps of a tuning, not semitones: note k sounds at
 *     f = C4 * OCT ^ ((k - 60) / EDO)
 * and each voice is a sum of PARTS sine partials. Partial n of a note at f sounds at
 *     f_n = f * n ^ log2(OVTN)
 * so OVTN is the ratio of partial 2 to partial 1: 2.000 is the harmonic series, other values stretch or squeeze
 * every partial the same way. LOCK makes OVTN follow OCT, so the timbre is stretched exactly like the tuning (the
 * partials of a chord line up again: Sethares' matched timbres). Partial n's level is n ^ -(DECAY x 3 / 127)
 * (the spectrum's tilt, normalised so the sum of the partials is the same for every setting); DAMP makes the
 * higher partials die faster over time (partial n at (n - 1) x DAMP x 12 / 127 per second).
 * DICE (EDIT 2, KNOB 4): one detent right (ROLL) is a new random sound, one detent left (NUDGE) changes the current
 * one a little.
 * It springs back to its middle; the sound it made is in the other seven values, so SAVE keeps it.
 *
 * Pitch: each partial's offset from C4 is worked out in 1/16 cent when the note starts or a value changes,
 * as a 1/16 semitone (pitch_inc's table) and a remainder (the host's fine factor, ~0.4 cent). Bend, glide, TUNE
 * and the pitch LFO arrive as m->pitch16 - v->pitch16 and move every partial together. Partials above the
 * table's top (pitch16 2047, ~12.9 kHz) are left out; the last semitone fades them.
 * The keys (xen_keys): one key one step from C4 + ROOT; OCT UP / DOWN move by one period (EDO steps).
 * The state of the partials is the part's engine memory (engines.c eng_mem): phases, pitches and levels. */
#include "xen_tables.h"

#define XEN_NP 16                                     /* partials a voice, at most */
#define XEN_VCOST 280                                 /* fx.c ENG_VCOST: 16 partials, scaled from callgrind against the others (to measure on the FM-1) */
static const char XEN_UNIT_RATIO[] = "";              /* params.c: an F_INT with this unit shows as a ratio */
static const char *const N_XEN_DICE[] = {"NUDGE", "-", "ROLL", 0};   /* left: MUTATE, right: a new random sound */

typedef struct {
    uint32_t ph[XEN_NP];                              /* phase */
    uint32_t dexp[XEN_NP];                            /* DAMP so far: log2 attenuation, Q24 */
    uint32_t dstep[XEN_NP];                           /* .. added a block */
    int32_t tx[XEN_NP];                               /* DECAY: log2 attenuation, Q16 */
    int16_t p16[XEN_NP];                              /* pitch in 1/16 semitone (960 = C4) */
    int16_t g[XEN_NP];                                /* the level the last block ended at, Q15 */
    uint8_t fine[XEN_NP];                             /* the rest of the pitch, 1/4096 of the increment */
    int32_t norm;                                     /* 1 / the sum of the levels, Q15 */
    uint8_t n;                                        /* partials below the top */
} xen_v_t;

typedef struct {
    xen_v_t v[NVOICE];
    int16_t snap[7];                                  /* EDO .. LOCK as the voices were last set up for */
    uint32_t rng, tick;
} xen_part_t;
ENG_MEM_FITS("XEN", sizeof(xen_part_t));
static xen_part_t *xen_of(const track_t *t) { return (xen_part_t *)ENG_MEM(t - trk); }

/* the ratio knob (OCT, OVTN) x 1000: 2 / 1000 steps near the octave, 3.000 at 80, ~4.08 at the top */
static int32_t xen_ratio_milli(int32_t v)
{
    v = clamp(v, -64, 127);
    return v >= 40 ? 2080 + (v - 40) * 23 : v >= -40 ? 2000 + v * 2 : 1920 + (v + 40) * 18;
}
static int32_t xen_cq4(int32_t v) { return XEN_RATIO_CQ4[clamp(v, -64, 127) + 64]; }   /* its cents, 1/16 */

/* 2 ^ -x, x in Q16, Q15 */
static inline int32_t xen_exp2neg(uint32_t x)
{
    uint32_t i = x >> 16, f = (x >> 8) & 255u;
    int32_t a, b;
    if (i >= 15u)
        return 0;
    a = XEN_EXP2NEG[f];
    b = XEN_EXP2NEG[f + 1u];
    return (a + (((b - a) * (int32_t)(x & 255u)) >> 8)) >> i;
}

/* DAMP 1 on partial 2: 12 / 127 nepers a second, as log2 in Q24 a block */
#define XEN_DAMP_K ((uint32_t)(12.0 / 127.0 / 0.69314718 * CTL / FS * 16777216.0 + 0.5))

/* partials, pitches and levels of voice v from the part's values; restart = DAMP from the start */
static void xen_setup(const track_t *t, const voice_t *v, xen_v_t *x, int restart)
{
    const int16_t *p = t->p;
    int32_t edo = clamp(p[P_E0], 1, 99);
    int32_t per = xen_cq4(p[P_E1]);
    uint32_t ot = (uint32_t)(p[P_E6] ? per : xen_cq4(p[P_E2]));
    int32_t d8 = clamp(p[P_E3], 0, 127) * 768 / 127;                 /* DECAY: exponent 0..3, Q8 */
    uint32_t damp = (uint32_t)clamp(p[P_E4], 0, 127) * XEN_DAMP_K;
    int32_t np = clamp(p[P_E5], 1, XEN_NP), base, k;
    uint32_t sum = 0;

    base = ((int32_t)v->note - 60) * per / edo;                     /* the note: cents from C4, 1/16 */
    for (k = 0; k < np; k++) {
        uint32_t l = XEN_LOG2N_Q16[k + 1];
        int32_t c = base + (int32_t)((l >> 16) * ot + (((l & 0xFFFFu) * ot) >> 16));
        int32_t q = c >= 0 ? c / 100 : -((-c + 99) / 100);           /* 1/16 semitone = 100 x 1/16 cent */
        int32_t p16 = 960 + q;
        if (p16 > 2047)
            break;                                                  /* the partials only rise */
        x->p16[k] = (int16_t)clamp(p16, 0, 2047);
        x->fine[k] = (uint8_t)((c - q * 100) * 2367 / 16000);        /* cents_inc's factor for the rest */
        x->tx[k] = (int32_t)(((uint32_t)d8 * l) >> 8);
        x->dstep[k] = damp * (uint32_t)k;
        if (restart)
            x->dexp[k] = 0;
        sum += (uint32_t)xen_exp2neg((uint32_t)x->tx[k]);
    }
    x->n = (uint8_t)k;                                              /* the rest fade out (xen_render) */
    x->norm = sum ? (int32_t)((32767u << 15) / sum) : 0;
}

static void xen_note_on(track_t *t, voice_t *v)
{
    xen_setup(t, v, &xen_of(t)->v[v - t->v], 1);
}

static void xen_render(track_t *t, voice_t *v, int32_t *out, uint32_t n, const vmod_t *m)
{
    xen_v_t *x = &xen_of(t)->v[v - t->v];
    int32_t acc[CTL], dp = m->pitch16 - v->pitch16, fine = m->fine;
    uint32_t i, k;
    for (i = 0; i < n; i++)
        acc[i] = 0;
    for (k = 0; k < XEN_NP; k++) {
        int32_t p = x->p16[k] + dp, tgt, g, dg;
        uint32_t inc, ph;
        if (x->dexp[k] < (15u << 24))
            x->dexp[k] += x->dstep[k];
        tgt = k >= x->n || p >= 2047 || p < 0 ? 0 : mulq15(xen_exp2neg((uint32_t)x->tx[k] + (x->dexp[k] >> 8)), x->norm);
        if (p > 2047 - 16 && p < 2047)                              /* the last semitone fades out */
            tgt = tgt * (2047 - p) >> 4;
        g = x->g[k];
        if (!tgt && !g)
            continue;
        p = clamp(p, 0, 2047);
        inc = pitch_inc((uint32_t)p);
        inc += (uint32_t)((int32_t)(inc >> 12) * (x->fine[k] + fine));
        dg = (tgt - g) >> CTL_LOG2;
        ph = x->ph[k];
        for (i = 0; i < n; i++) {
            acc[i] += (sine_i(ph) * g) >> 15;
            ph += inc;
            g += dg;
        }
        x->ph[k] = ph;
        x->g[k] = (int16_t)tgt;
    }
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

static void xen_dice(track_t *t, xen_part_t *xp, int fresh)
{
    int16_t *p = t->p;
    if (!xp->rng)
        xp->rng = 0x9E3779B9u ^ (xp->tick * 2654435761u);           /* the time of the first detent: the seed */
    if (fresh) {
        p[P_E0] = (int16_t)(5 + xen_rnd(xp, 27));                    /* 5..31 EDO */
        p[P_E1] = (int16_t)(xen_rnd(xp, 10) < 3 ? 0 : -45 + (int32_t)xen_rnd(xp, 92));   /* 2.000, or 1.83..2.22 */
        p[P_E6] = (int16_t)(xen_rnd(xp, 10) < 4);
        p[P_E2] = (int16_t)(xen_rnd(xp, 4) ? -25 + (int32_t)xen_rnd(xp, 75) : 50 + (int32_t)xen_rnd(xp, 51));
        p[P_E3] = (int16_t)(15 + xen_rnd(xp, 80));
        p[P_E4] = (int16_t)xen_rnd(xp, 60);
        p[P_E5] = (int16_t)(8 + xen_rnd(xp, 9));
    } else {
        if (!xen_rnd(xp, 4))
            xen_bump(&p[P_E0], xen_rnd(xp, 2) ? 1 : -1, 1, 99);
        xen_bump(&p[P_E1], (int32_t)xen_rnd(xp, 7) - 3, -64, 127);
        if (!p[P_E6])
            xen_bump(&p[P_E2], (int32_t)xen_rnd(xp, 9) - 4, -64, 127);
        xen_bump(&p[P_E3], (int32_t)xen_rnd(xp, 13) - 6, 0, 127);
        xen_bump(&p[P_E4], (int32_t)xen_rnd(xp, 11) - 5, 0, 127);
    }
}

/* once a block: DICE, and the sounding voices follow a change of the values (a knob turned while they play) */
static void xen_block(track_t *t)
{
    xen_part_t *xp = xen_of(t);
    uint32_t k, same = 1;
    xp->tick++;
    if (t->p[P_E7]) {
        xen_dice(t, xp, t->p[P_E7] > 0);
        t->p[P_E7] = 0;
    }
    for (k = 0; k < 7u; k++)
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
    int32_t edo = clamp(t->p[P_E0], 1, 99);
    return clamp(60 + t->p[P_ROOT] + edo * song.octave + (int32_t)k, 0, 127);
}

static const preset_t XEN_PRESETS[] = {
    /* name, {EDO, OCT, OVTN, DECAY, DAMP, PARTS, LOCK, DICE}, {A D S R}, fenv, mono */
    {"HARMONIC 12", {12, 0, 0, 42, 16, 12, 0, 0}, {2, 80, 70, 50}, 0, 0, FX(0, 0, 20, 30)},
    {"STRETCH 12", {12, 0, 10, 40, 24, 14, 0, 0}, {2, 85, 50, 60}, 0, 0, FX(0, 0, 20, 40)},
    {"10 OF 2.10", {10, 41, 0, 42, 20, 12, 1, 0}, {2, 85, 50, 60}, 0, 0, FX(0, 20, 20, 40)},
    {"BOHLEN PIERCE", {13, 80, 0, 34, 12, 12, 1, 0}, {10, 90, 80, 70}, 0, 0, FX(0, 30, 0, 50)},
    {"19 BELL", {19, 0, 52, 22, 40, 16, 0, 0}, {0, 95, 0, 90}, 0, 0, FX(0, 0, 30, 70)},
    {"SLENDRO 5", {5, 0, 55, 28, 45, 14, 0, 0}, {0, 90, 0, 85}, 0, 0, FX(0, 0, 40, 60)},
    {"GLASS 7", {7, -10, 0, 18, 8, 16, 1, 0}, {60, 100, 100, 80}, 0, 0, FX(0, 50, 20, 70)},
    {"ORGAN 31", {31, 0, 0, 60, 0, 10, 0, 0}, {0, 127, 127, 30}, 0, 0, FX(0, 40, 0, 30)},
};

static const engine_t ENG_XEN = {
    .name = "XEN",
    .page_title = {"TUNE", "SPEC"},
    .edit = {
        {"EDO", F_INT, 1, 99, 12, 0, 0},
        {"OCT", F_INT, -64, 127, 0, 0, XEN_UNIT_RATIO},              /* the period: 2.000 an octave */
        {"OVTN", F_INT, -64, 127, 0, 0, XEN_UNIT_RATIO},             /* partial 2 / partial 1 */
        {"DECAY", F_PCT, 0, 127, 42, 0, 0},
        {"DAMP", F_PCT, 0, 127, 16, 0, 0},
        {"PARTS", F_INT, 1, XEN_NP, 12, 0, 0},
        {"LOCK", F_ONOFF, 0, 1, 0, 0, 0},
        {"DICE", F_INT, -1, 1, 0, N_XEN_DICE, 0},
    },
    .presets = XEN_PRESETS,
    .npresets = NELEM(XEN_PRESETS),
    .knob = {P_E0, P_E1, P_E2, P_E3},                                /* HOME: the four that make the tuning and timbre */
    .note_on = xen_note_on,
    .render = xen_render,
    .block = xen_block,
    .keys = xen_keys,
    .mem = sizeof(xen_part_t),
};
typedef char xen_fav_fits[NELEM(XEN_PRESETS) <= 8u ? 1 : -1];   /* favorites.c: one byte of favourites */
