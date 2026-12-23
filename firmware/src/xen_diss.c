/* SPDX-License-Identifier: GPL-3.0-only */
/* The Xenosynth dissonance curve (API and use: xen_diss.h; the model: docs/xenosynth/SPEC.md and its
 * double-precision reference tools/xen/dissonance_reference.py, which tests/xen_diss_test.c holds this to).
 *
 * Column x (0 .. 223) is the interval r = R ^ (x / 223) between a lower note at f0 and an upper note at r f0, both
 * with partial n at f n ^ log2(S) and level a_n. Its value is the sum over the 16 x 16 cross pairs of Sethares'
 *     d = min(a1, a2) (e^(A1 s df) - e^(A2 s df)),   s = D* / (S1 f1 + S2),   f1 the lower partial of the pair
 * (C1 = -C2 = 5 only scales the curve, which is normalised to its peak, so it is left out). Pairs inside one note
 * are the same for every r and are left out too. Levels are those at note start.
 *
 * Integers only, as the engines, so the device needs no FPU and the emulator matches it bit for bit:
 *   pitches   octaves in Q16 (the 1/16-cent inputs are coarser), to Hz Q8 through XD_EXP2 (Q23, interpolated)
 *   s         Q20 from one 32-bit division a partial; df's limit X_MAX / s is linear in f, so needs none
 *   x = s df  Q14 (the Q28 product of s and df fits 32 bits because df is first checked against the limit)
 *   e^-u      u = -A x in Q12, XD_EXPNEG (Q15, 1/16 steps over 0 .. 16) interpolated; 16 or more is 0
 *   a pair    Q15 x Q15 >> 8, summed in 32 bits (256 pairs of full-level Q15 partials stay below 2^31)
 * The upper note's 16 frequencies, s and limits are worked out once a column, the lower note's once a start.
 * Both notes' partials rise with n, so for each lower partial the upper ones in reach are a run of j: the loop
 * starts at the first that can reach (it only moves up as the lower partial rises) and stops after the last.
 * Every 64-bit product goes through xd_mulshr, out of line: on the FM-1 an inlined 32x32->64-bit multiply among
 * 16-bit loads (the level and e^-u tables here) now and then leaves a register a bit off (bsp/docs/CPU.md). No
 * 64-bit division is used at all. */
#include "xen_diss.h"
#include "xen_diss_tables.h"

#define XD_CQ4_OCT 19200u                   /* 1/16 cents an octave */
#define XD_EXP_TOP (256u << 8)              /* e^-u: u at 16 (Q12) and above counts as 0 */
#define XD_DIP_CQ4 (12u * 16u)              /* a dip: the lowest within +-12 cents .. */
#define XD_DIP_DEPTH 50u                    /* .. and 1 / 50 (2 %) of the peak below the higher window edge */
#define XD_TICK_CQ4 (6u * 16u)              /* a step is accented within 6 cents of a dip */

#ifdef XEN_DISS_STATS                       /* host tests: count the pair terms worked out */
static uint32_t xd_terms;
#define XD_COUNT() (xd_terms++)
#else
#define XD_COUNT() ((void)0)
#endif

static struct {
    xen_diss_in in;                         /* the inputs being worked on */
    uint8_t started;
    uint16_t cur;                           /* columns done, in xd_column's order */
    uint32_t step_oct;                      /* one column in octaves, Q32 */
    uint32_t lo_f[XEN_DISS_NP], lo_s[XEN_DISS_NP], lo_lim[XEN_DISS_NP];   /* the lower note: Hz Q8, s Q20, df Q8 */
    uint32_t pitch[XEN_DISS_NP];            /* partial n + 1 above the note, octaves Q16 */
    uint32_t raw[XEN_DISS_W];               /* the columns, Q22 */
    uint32_t peak;                          /* of the last full curve */
    uint32_t serial;
    uint8_t rows[XEN_DISS_W];               /* the published curve */
    uint8_t dip_bits[(XEN_DISS_W + 7) / 8]; /* .. its dips (last full curve) */
    uint8_t dips[XEN_DISS_W / 2], ndips;
    uint32_t dip_period;                    /* the period the dips were found for (the ticks need it) */
    uint8_t ticks[(XEN_DISS_NMAX + 8) / 8]; /* accented steps 0 .. N */
    uint8_t edo, accents;
} xd = {.edo = 12};

/* (a x b) >> sh, saturated to 32 bits; the product is used at once, before any load (see the top) */
static __attribute__((noinline)) uint32_t xd_mulshr(uint32_t a, uint32_t b, uint32_t sh)
{
    uint64_t p = ((uint64_t)a * b) >> sh;
    return p > 0xFFFFFFFFu ? 0xFFFFFFFFu : (uint32_t)p;
}

/* 2 ^ (frac / 2^16) for frac in 0 .. 2^16, Q23 */
static uint32_t xd_exp2_frac(uint32_t frac)
{
    uint32_t k = frac >> 8, f = frac & 255u;
    if (k >= 256u)
        return XD_EXP2[256];
    return XD_EXP2[k] + (((XD_EXP2[k + 1] - XD_EXP2[k]) * f) >> 8);
}

/* f0 (Hz Q8) x 2 ^ (oct / 2^16), Hz Q8; saturates far above any partial the spec's ranges make */
static uint32_t xd_freq(uint32_t f0, uint32_t oct)
{
    uint32_t i = oct >> 16, m = xd_exp2_frac(oct & 0xFFFFu), f;
    if (i <= 23u)
        return xd_mulshr(f0, m, 23u - i);   /* the octaves in the shift: no bits lost to a later << */
    f = xd_mulshr(f0, m, 0);
    return i > 31u || f > (0xFFFFFFFFu >> (i - 23u)) ? 0xFFFFFFFFu : f << (i - 23u);
}

/* s (Q20) and the largest df (Q8) whose pair is not below the early exit, for a lower partial at f (Hz Q8) */
static void xd_scale(uint32_t f, uint32_t *s, uint32_t *lim)
{
    uint32_t den = xd_mulshr(f, XD_DEN_S1, 24) + XD_DEN_S2;   /* S1 f + S2, Q8 */
    *s = (XD_S_NUM + (den >> 1)) / den;      /* rounded: s is only ~180 at the top, where floor would bias it */
    *lim = den > 0xFFFFFFFFu / XD_LIM_K ? 0xFFFFFFFFu : den * XD_LIM_K;
}

/* e ^ -u, u in Q12, Q15 */
static inline uint32_t xd_expneg(uint32_t u)
{
    uint32_t k = u >> 8;
    if (u >= XD_EXP_TOP)
        return 0;
    return XD_EXPNEG[k] - (((uint32_t)(XD_EXPNEG[k] - XD_EXPNEG[k + 1]) * (u & 255u)) >> 8);
}

/* the pair term without its level: e^(A1 x) - e^(A2 x), x = s df in Q28 (below X_MAX), Q15 */
static inline uint32_t xd_kernel(uint32_t sdf)
{
    uint32_t x = sdf >> 14;                 /* Q14, up to 6.0 = 98304 */
    return xd_expneg((x * XD_K1) >> 14) - xd_expneg((x * XD_K2) >> 14);
}

/* the c-th column worked out: first 0, 4 .. 220 and the last (the coarse curve), then the rest left to right */
static int xd_column(int c)
{
    if (c < XEN_DISS_COARSE - 1)
        return 4 * c;
    if (c == XEN_DISS_COARSE - 1)
        return XEN_DISS_W - 1;
    c -= XEN_DISS_COARSE;
    return 4 * (c / 3) + 1 + c % 3;
}

static uint32_t xd_column_value(int x)
{
    uint32_t up_f[XEN_DISS_NP], up_s[XEN_DISS_NP], up_lim[XEN_DISS_NP];
    uint32_t xoct = xd_mulshr(xd.step_oct, (uint32_t)x, 16), acc = 0;
    const uint16_t *a = xd.in.level;
    int i, j, j0 = 0;
    for (j = 0; j < XEN_DISS_NP; j++) {
        up_f[j] = xd_freq(xd.in.f0_q8, xd.pitch[j] + xoct);
        xd_scale(up_f[j], &up_s[j], &up_lim[j]);
    }
    for (i = 0; i < XEN_DISS_NP; i++) {
        uint32_t fi = xd.lo_f[i], ai = a[i];
        if (!ai)
            continue;
        /* upper partials so far below fi that even their own (wider) reach misses it: the same or more for the
         * next fi, so they are skipped for good */
        while (j0 < XEN_DISS_NP && up_f[j0] < fi && fi - up_f[j0] > up_lim[j0])
            j0++;
        for (j = j0; j < XEN_DISS_NP; j++) {
            uint32_t g = up_f[j], aj = a[j], sdf;
            if (g >= fi) {
                if (g - fi > xd.lo_lim[i])
                    break;                  /* the rest are higher still */
                sdf = xd.lo_s[i] * (g - fi);
            } else {
                if (fi - g > up_lim[j])
                    continue;
                sdf = up_s[j] * (fi - g);
            }
            XD_COUNT();
            acc += ((ai < aj ? ai : aj) * xd_kernel(sdf)) >> 8;
        }
    }
    return acc;
}

static void xd_bit_set(uint8_t *b, int i) { b[i >> 3] |= (uint8_t)(1u << (i & 7)); }
static int xd_bit(const uint8_t *b, int i) { return (b[i >> 3] >> (i & 7)) & 1; }

/* raw to a row, 0 .. HT - 1, against the peak pk */
static uint8_t xd_row(uint32_t v, uint32_t pk, int sh)
{
    uint32_t p = pk >> sh;
    return (uint8_t)((((v >> sh) * (XEN_DISS_HT - 1u)) + (p >> 1)) / p);
}

static int xd_shift(uint32_t pk)
{
    int sh = 0;
    while ((pk >> sh) >= (1u << 24))        /* (v >> sh) x 131 then fits 32 bits */
        sh++;
    return sh;
}

/* publish the coarse columns, the ones between them interpolated */
static void xd_publish_coarse(void)
{
    uint32_t pk = 0;
    int c, x, sh;
    for (c = 0; c < XEN_DISS_COARSE; c++)
        if (xd.raw[xd_column(c)] > pk)
            pk = xd.raw[xd_column(c)];
    sh = xd_shift(pk);
    for (x = 0; x < XEN_DISS_W; x++) {
        int a0 = x & ~3, b0;
        if (a0 > XEN_DISS_W - 4)
            a0 = XEN_DISS_W - 4;            /* 220: its next coarse column is the last, 223 */
        b0 = a0 + 4 < XEN_DISS_W ? a0 + 4 : XEN_DISS_W - 1;
        if (!pk) {
            xd.rows[x] = 0;
        } else if (x == a0 || x == b0) {
            xd.rows[x] = xd_row(xd.raw[x], pk, sh);
        } else {
            int ra = xd_row(xd.raw[a0], pk, sh), rb = xd_row(xd.raw[b0], pk, sh);
            xd.rows[x] = (uint8_t)(ra + ((rb - ra) * (x - a0) + (b0 - a0) / 2) / (b0 - a0));
        }
    }
    xd.serial++;
}

/* the steps within 6 cents of a dip, for N = xd.edo: |x / 223 - k / N| x cents(R) <= 6 cents, in integers */
static void xd_mark_ticks(void)
{
    uint32_t n = xd.edo, lim = XD_TICK_CQ4 * (XEN_DISS_W - 1u) * n, k;
    int d;
    for (k = 0; k < sizeof xd.ticks; k++)
        xd.ticks[k] = 0;
    xd.accents = 0;
    for (k = 0; k <= n; k++) {
        int hit = k == 0 || k == n;         /* unison and the period, as the reference marks them */
        for (d = 0; d < xd.ndips && !hit; d++) {
            int32_t e = (int32_t)xd.dips[d] * (int32_t)n - (int32_t)k * (XEN_DISS_W - 1);
            hit = (uint32_t)(e < 0 ? -e : e) * xd.dip_period <= lim;
        }
        if (hit) {
            xd_bit_set(xd.ticks, (int)k);
            if (k)
                xd.accents++;
        }
    }
}

/* publish the full curve: rows, dips, ticks */
static void xd_publish_full(void)
{
    uint32_t pk = 0, need;
    int x, sh, hw;
    for (x = 0; x < XEN_DISS_W; x++)
        if (xd.raw[x] > pk)
            pk = xd.raw[x];
    xd.peak = pk;
    sh = xd_shift(pk);
    for (x = 0; x < XEN_DISS_W; x++)
        xd.rows[x] = pk ? xd_row(xd.raw[x], pk, sh) : 0;
    /* dips: columns within +-12 cents are those |a - x| x cents(R) / 223 <= 12, i.e. |a - x| <= hw */
    for (x = 0; x < (int)sizeof xd.dip_bits; x++)
        xd.dip_bits[x] = 0;
    xd.ndips = 0;
    xd.dip_period = xd.in.period_cq4;
    hw = (int)(XD_DIP_CQ4 * (XEN_DISS_W - 1u) / xd.in.period_cq4);
    need = pk / XD_DIP_DEPTH + (pk % XD_DIP_DEPTH != 0);   /* edge - v >= peak / 50, exactly */
    for (x = 1; pk && x < XEN_DISS_W - 1; x++) {
        int lo = x - hw < 0 ? 0 : x - hw, hi = x + hw > XEN_DISS_W - 1 ? XEN_DISS_W - 1 : x + hw, k;
        uint32_t v = xd.raw[x], edge = xd.raw[lo] > xd.raw[hi] ? xd.raw[lo] : xd.raw[hi];
        for (k = lo; k <= hi && xd.raw[k] >= v; k++)
            ;
        if (k <= hi || edge - v < need)
            continue;
        xd_bit_set(xd.dip_bits, x);
        if (xd.ndips < sizeof xd.dips)
            xd.dips[xd.ndips++] = (uint8_t)x;
    }
    xd_mark_ticks();
    xd.serial++;
}

/* n ^ -(tilt20 / 20) for n = 1 .. 16, normalised so they sum to 1 (Q15): the engine's starting levels for a
 * spectral tilt p in 0.05 steps, so the curve can be drawn before (or without) the engine's own helper */
static void xen_diss_levels(int32_t tilt20, uint16_t out[XEN_DISS_NP])
{
    uint32_t l[XEN_DISS_NP], sum = 0;
    int n;
    if (tilt20 < 0)
        tilt20 = 0;
    for (n = 0; n < XEN_DISS_NP; n++) {
        uint32_t y = (uint32_t)tilt20 * XD_LOG2N[n + 1] / 20u;   /* p log2 n, octaves Q16 */
        uint32_t i = y >> 16;
        /* 2^-y = 2^-i x 2^(1 - frac) / 2, Q23 */
        l[n] = i >= 23u ? 0 : (xd_exp2_frac(65536u - (y & 0xFFFFu)) >> 1) >> i;
        sum += l[n];
    }
    sum >>= 8;                              /* 2^15 .. 2^19 (partial 1 alone is 2^23): l x 2^15 / sum in 32 bits */
    for (n = 0; n < XEN_DISS_NP; n++)
        out[n] = (uint16_t)((l[n] * 128u + (sum >> 1)) / sum);
}

static int xen_diss_start(const xen_diss_in *in)
{
    xen_diss_in c = *in;
    const uint8_t *p = (const uint8_t *)&c, *q = (const uint8_t *)&xd.in;
    uint32_t k, st;
    int i;
    /* the ranges the integer forms are made for: periods to 4 octaves, stretch 0 .. 4 octaves, f0 to 16 kHz */
    c.period_cq4 = c.period_cq4 < 1u ? 1u : c.period_cq4 > 4u * XD_CQ4_OCT ? 4u * XD_CQ4_OCT : c.period_cq4;
    c.stretch_cq4 = c.stretch_cq4 > 4u * XD_CQ4_OCT ? 4u * XD_CQ4_OCT : c.stretch_cq4;
    c.f0_q8 = c.f0_q8 < 256u ? 256u : c.f0_q8 > (16000u << 8) ? (16000u << 8) : c.f0_q8;
    if (xd.started) {
        for (k = 0; k < sizeof c && p[k] == q[k]; k++)
            ;
        if (k == sizeof c)
            return 0;
    }
    xd.in = c;
    xd.started = 1;
    xd.cur = 0;
    xd.step_oct = xd_mulshr(c.period_cq4, XD_COL_CQ4, 16);   /* one column: cents(R) / 223 in octaves, Q32 */
    st = xd_mulshr(c.stretch_cq4, XD_OCT24_CQ4, 8);           /* log2(S), Q24 */
    for (i = 0; i < XEN_DISS_NP; i++) {
        int32_t sh = c.shift_cq4[i];
        uint32_t m = xd_mulshr((uint32_t)(sh < 0 ? -sh : sh), XD_OCT24_CQ4, 16);   /* (ALT's move: octaves Q16) */
        xd.pitch[i] = xd_mulshr(XD_LOG2N[i + 1], st, 24);
        xd.pitch[i] = sh >= 0 ? xd.pitch[i] + m : xd.pitch[i] > m ? xd.pitch[i] - m : 0u;
        xd.lo_f[i] = xd_freq(c.f0_q8, xd.pitch[i]);
        xd_scale(xd.lo_f[i], &xd.lo_s[i], &xd.lo_lim[i]);
    }
    return 1;
}

static int xen_diss_work(int budget)
{
    int start = xd.cur;
    if (!xd.started)
        return 0;
    while (xd.cur < XEN_DISS_W && (budget <= 0 || xd.cur - start < budget)) {
        int x = xd_column(xd.cur);
        xd.raw[x] = xd_column_value(x);
        xd.cur++;
        if (xd.cur == XEN_DISS_COARSE)
            xd_publish_coarse();
        else if (xd.cur == XEN_DISS_W)
            xd_publish_full();
    }
    return XEN_DISS_W - xd.cur;
}

static void xen_diss_compute(const xen_diss_in *in)
{
    xen_diss_start(in);
    xen_diss_work(0);
}

static int xen_diss_coarse_ready(void) { return xd.started && xd.cur >= XEN_DISS_COARSE; }
static int xen_diss_done(void) { return xd.started && xd.cur >= XEN_DISS_W; }
static uint32_t xen_diss_serial(void) { return xd.serial; }
static const uint8_t *xen_diss_rows(void) { return xd.rows; }
static int xen_diss_row(int x) { return x >= 0 && x < XEN_DISS_W ? xd.rows[x] : 0; }
static int xen_diss_dip(int x) { return x >= 0 && x < XEN_DISS_W ? xd_bit(xd.dip_bits, x) : 0; }
static int xen_diss_tick(int k) { return k >= 0 && k <= xd.edo ? xd_bit(xd.ticks, k) : 0; }
static int xen_diss_accents(void) { return xd.accents; }
static const uint32_t *xen_diss_raw(void) { return xd.raw; }
static uint32_t xen_diss_peak(void) { return xd.peak; }

static int xen_diss_edo(int n)
{
    n = n < 1 ? 1 : n > XEN_DISS_NMAX ? XEN_DISS_NMAX : n;
    if (n != xd.edo) {
        xd.edo = (uint8_t)n;
        if (xd.dip_period)
            xd_mark_ticks();                /* no full curve yet: nothing to mark */
        xd.serial++;
    }
    return xd.accents;
}
