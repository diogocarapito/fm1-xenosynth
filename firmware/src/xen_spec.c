/* SPDX-License-Identifier: GPL-3.0-only */
/* The Xenosynth HOME SPECTRUM and SPECTROGRAM's analysis (API and use: xen_spec.h; tests/xen_spec_test.c holds it to
 * a double-precision FFT).
 *
 * A real FFT of XS_N = 2048 samples (46 ms, bins 21.5 Hz apart: the bass's partials apart, where 1024 merged them) as
 * a 1024-point complex one (even samples real, odd imaginary) and the split that makes the 1025 bins of the real
 * signal from it. Integers only, as the engines, so the device needs no FPU and the emulator matches it bit for bit:
 *   window    the mean taken off (no DC leaking into the lowest columns), then Hann, (1 - cos) / 2 from the
 *             quarter-wave XS_SIN; sample x window >> 7 puts the input in Q23
 *   FFT       radix 2, decimation in time, bit-reversed input; every butterfly halves its outputs, so values never
 *             pass 2^24 (no overflow whatever the input) and the 10 halvings cost nothing audible: the input already
 *             sits 8 bits above its own resolution. The butterflies with W = 1 (a fifth of them) take no product
 *   products  Q15 twiddles times Q23 data in two 32-bit multiplies (xs_mul): no 64-bit multiply anywhere, which the
 *             FM-1's core gets wrong now and then among 16-bit loads (bsp/docs/CPU.md)
 *   levels    the power re^2 + im^2 from the two parts shifted under 2^15 (so the sum fits 32 bits), its log2 from
 *             the leading bit and XS_LOG2 (8 bits more), to dBFS Q4. No square root, no division. The split works
 *             bins k and N / 2 - k together from the same two FFT points, so each bin's level goes where its point
 *             was (bin k < N / 2 in z[2 k], bin N / 2 in z[1]): no array of its own (2 KiB less)
 *   columns   each screen column reads the parabola through the three bins centred on the louder of the two bins
 *             either side of its frequency (where bins are wider than columns, the low end: a tone between two bins
 *             peaks where it is, not on the louder bin; every column between two bins reads the same parabola, which
 *             goes through both, so the curve has no step at a bin's edge) and takes the loudest whole bin inside it
 *             (where they are narrower)
 * The whole analysis is 5 120 butterflies (4 097 with products) and about 3 500 small loops: ~340 000 instructions
 * on the host (tests/xen_spec_test.c counts them), so an estimated 1.1-2.8 ms at 360 MHz. The UI analyses every
 * other frame, so it spreads one over the two: xs_begin (the window and the first XS_BEGIN_STAGES stages, ~57 %) in
 * one frame, xs_end (the last stage, the split, the columns, the views, ~43 %) in the next, the one that also
 * redraws the panel when the levels moved. */
#include "xen_spec.h"
#include "xen_spec_tables.h"

#if defined(FS) && FS != XS_TABLES_FS
#error "xen_spec_tables.h is made for 44.1 kHz: run tools/gen_xen_spec_tables.py for this rate"
#endif

#define XS_HALF (XS_N / 2u)                 /* the complex FFT's points */
#define XS_BITS 10u                         /* .. log2: its stages */
#define XS_BEGIN_STAGES 9u                  /* the stages xs_begin does: the lighter half for xs_end, which redraws */
#if (1u << XS_BITS) != XS_HALF || XS_TABLES_N != XS_N
#error "xen_spec_tables.h is made for another FFT length: run tools/gen_xen_spec_tables.py"
#endif
#define XS_RELEASE 12                       /* the SPECTRUM falls 0.75 dB an analysis (~25 dB/s at 2 UI frames each) */
#define XS_HOLD 33                          /* a peak stays ~1 s .. */
#define XS_PEAK_FALL 16                     /* .. then falls 1 dB an analysis */
#define XS_VERTEX 24                        /* a peak between bins: at most 1.5 dB over the loudest (Hann: 1.42) */
#define XS_TOP_STEP (6 * 16)                /* the top moves in 6 dB steps .. */
#define XS_TOP_WAIT 60                      /* .. down after 60 analyses (~2 s) with all 9 dB or more under it */

static struct {
    int32_t z[2u * XS_HALF];                /* the complex FFT in place: re, im; then the bins, dBFS Q4 (xs_split) */
    int16_t col[XS_W];                      /* the columns */
    int16_t disp[XS_W], peak[XS_W];         /* the SPECTRUM: smoothed, peaks */
    uint8_t hold[XS_W];                     /* .. analyses a peak still stays */
    uint8_t acc[XS_W];                      /* the SPECTROGRAM's row being gathered: the loudest level since the last */
    uint8_t hist[XS_ROWS][XS_W / 2];        /* .. its rows, two 4-bit levels a byte, a ring: head the newest */
    uint8_t head;
    uint8_t pend;                           /* xs_begin done, xs_end not yet (2: on a ring of silence) */
    uint16_t quiet;                         /* empty rows pushed in a row */
    int16_t top;                            /* the views' top, dBFS Q4 */
    uint8_t top_wait;
    uint32_t disp_serial, row_serial;
} xs __attribute__((section(".pool")));

/* cos(2 pi k / XS_N), Q15 (32768 = 1), from the quarter wave */
static int32_t xs_cos(uint32_t k)
{
    k &= XS_N - 1u;
    if (k <= XS_N / 4u) return XS_SIN[XS_N / 4u - k];
    if (k <= XS_N / 2u) return -(int32_t)XS_SIN[k - XS_N / 4u];
    if (k <= 3u * XS_N / 4u) return -(int32_t)XS_SIN[3u * XS_N / 4u - k];
    return XS_SIN[k - 3u * XS_N / 4u];
}
static int32_t xs_sin(uint32_t k) { return xs_cos(k + 3u * XS_N / 4u); }

/* (a x w) >> 15 for |a| < 2^25 and |w| <= 32768: a split at bit 15 (hi signed, lo 0 .. 32767), two 32-bit products */
static inline int32_t xs_mul(int32_t a, int32_t w)
{
    return (a >> 15) * w + (((a & 0x7FFF) * w) >> 15);
}

static uint32_t xs_rev(uint32_t n)          /* the XS_BITS-bit reversal of n */
{
    uint32_t r = 0, b;
    for (b = 0; b < XS_BITS; b++, n >>= 1)
        r = (r << 1) | (n & 1u);
    return r;
}

/* the level of a bin, dBFS Q4 */
static int16_t xs_db_of(int32_t re, int32_t im)
{
    uint32_t ar = (uint32_t)(re < 0 ? -re : re), ai = (uint32_t)(im < 0 ? -im : im), m = ar > ai ? ar : ai, sh = 0, p, e, f;
    int32_t l;
    if (m >= 32768u) {                      /* (both under 2^15: the sum of squares fits 32 bits) */
        sh = 17u - (uint32_t)__builtin_clz(m);
        ar >>= sh;
        ai >>= sh;
    }
    p = ar * ar + ai * ai;
    if (!p)
        return XS_DB_FLOOR;
    e = 31u - (uint32_t)__builtin_clz(p);
    f = e >= 8u ? (p >> (e - 8u)) & 255u : (p << (8u - e)) & 255u;
    l = (int32_t)((e + 2u * sh) << 12) + XS_LOG2[f] - (int32_t)XS_REF_LOG2_Q12;
    l = (l * XS_DB_K) >> 18;
    return (int16_t)(l < XS_DB_FLOOR ? XS_DB_FLOOR : l);
}

static int xs_level_of(int rel)
{
    int l = (rel + XS_RANGE) * (XS_LEVELS - 1) / XS_RANGE;
    return rel <= -XS_RANGE ? 0 : l < 1 ? 1 : l > XS_LEVELS - 1 ? XS_LEVELS - 1 : l;
}

static void xs_reset(void)
{
    uint32_t x;
    for (x = 0; x < (uint32_t)XS_W; x++) {
        xs.col[x] = xs.disp[x] = xs.peak[x] = XS_DB_FLOOR;
        xs.hold[x] = xs.acc[x] = 0;
    }
    for (x = 0; x < XS_HALF; x++)
        xs.z[2u * x] = XS_DB_FLOOR;
    xs.z[1] = XS_DB_FLOOR;                  /* (bin N / 2) */
    xs.pend = 0;
    for (x = 0; x < (uint32_t)XS_ROWS * (XS_W / 2u); x++)
        (&xs.hist[0][0])[x] = 0;
    xs.quiet = XS_ROWS;
    xs.top = XS_TOP_MIN;
    xs.top_wait = 0;
    xs.disp_serial++;
    xs.row_serial++;
}

/* the window and the bit reversal as the samples come in: z holds the even samples as re, the odd as im */
static void xs_load(const int16_t *ring, uint32_t w)
{
    uint32_t n;
    int32_t dc = 0;
    for (n = 0; n < XS_N; n++)
        dc += ring[n];
    dc = (dc + (int32_t)XS_N / 2) >> (XS_BITS + 1u);           /* (the mean: DC leaks into the lowest columns) */
    for (n = 0; n < XS_HALF; n++) {
        uint32_t r = xs_rev(n), i = 2u * n;
        int32_t h0 = (32768 - xs_cos(i)) >> 1, h1 = (32768 - xs_cos(i + 1u)) >> 1;   /* Hann, Q15 */
        int32_t s0 = ring[(w + i) & (XS_N - 1u)] - dc, s1 = ring[(w + i + 1u) & (XS_N - 1u)] - dc;
        s0 = s0 > 32767 ? 32767 : s0 < -32768 ? -32768 : s0;
        s1 = s1 > 32767 ? 32767 : s1 < -32768 ? -32768 : s1;
        xs.z[2u * r] = (s0 * h0) >> 7;
        xs.z[2u * r + 1u] = (s1 * h1) >> 7;
    }
}

/* the FFT's stages first .. last (1 .. XS_BITS): stage s joins blocks of 2^(s-1) points into blocks of 2^s */
static void xs_stages(uint32_t first, uint32_t last)
{
    uint32_t s, j, i;
    int32_t *z = xs.z;
    for (s = first; s <= last; s++) {
        uint32_t len = 1u << s, half = len / 2u, step = XS_N / len;     /* W_len ^ j = e ^ (-2 pi i j step / XS_N) */
        for (i = 0; i < XS_HALF; i += len) {               /* j = 0, W = 1: no product (xs_mul(b, 32768) is b) */
            int32_t *a = &z[2u * i], *b = &z[2u * (i + half)];
            int32_t ar = a[0], ai = a[1], br = b[0], bi = b[1];
            a[0] = (ar + br) >> 1;
            a[1] = (ai + bi) >> 1;
            b[0] = (ar - br) >> 1;
            b[1] = (ai - bi) >> 1;
        }
        for (j = 1; j < half; j++) {
            int32_t wr = xs_cos(j * step), wi = -xs_sin(j * step);
            for (i = j; i < XS_HALF; i += len) {
                int32_t *a = &z[2u * i], *b = &z[2u * (i + half)];
                int32_t tr = xs_mul(b[0], wr) - xs_mul(b[1], wi), ti = xs_mul(b[0], wi) + xs_mul(b[1], wr);
                int32_t ar = a[0], ai = a[1];
                a[0] = (ar + tr) >> 1;
                a[1] = (ai + ti) >> 1;
                b[0] = (ar - tr) >> 1;
                b[1] = (ai - ti) >> 1;
            }
        }
    }
}

/* bin k's level from the complex FFT's points p = k and q = N / 2 - k (a, b and c, d): X[k] = E + W^k O, E and O the
 * even and odd samples' spectra */
static int16_t xs_bin(uint32_t k, int32_t a, int32_t b, int32_t c, int32_t d)
{
    int32_t er = (a + c) >> 1, ei = (b - d) >> 1, or_ = (b + d) >> 1, oi = (c - a) >> 1;
    int32_t cs = xs_cos(k), sn = xs_sin(k);
    int32_t xr = er + xs_mul(or_, cs) + xs_mul(oi, sn), xi = ei + xs_mul(oi, cs) - xs_mul(or_, sn);
    return xs_db_of(xr, xi);
}

/* the real signal's bins: k and N / 2 - k read the same two points, so both are worked out at once and their levels
 * written over those points (bin k < N / 2 in z[2 k], bin N / 2 in z[1]) */
static void xs_split(void)
{
    uint32_t k;
    int32_t *z = xs.z;
    for (k = 0; k <= XS_HALF / 2u; k++) {
        uint32_t q = (XS_HALF - k) & (XS_HALF - 1u);
        int32_t a = z[2u * k], b = z[2u * k + 1u], c = z[2u * q], d = z[2u * q + 1u];
        int16_t lo = xs_bin(k, a, b, c, d), hi = xs_bin(XS_HALF - k, c, d, a, b);
        z[2u * k] = lo;
        z[k ? 2u * q : 1u] = hi;                           /* (k = N / 4: q = k, the same bin twice) */
    }
}

#define XS_BIN(k) xs.z[2u * (k)]            /* bin k's level, k < N / 2 (gen_xen_spec_tables.py: every column's are) */
static void xs_columns(void)
{
    int x;
    for (x = 0; x < XS_W; x++) {
        uint32_t b6 = XS_COL_B6[x], k = b6 >> 6;
        int32_t t, c, r, l, hi, lo, v;
        k += XS_BIN(k + 1u) > XS_BIN(k);                   /* (the louder of the bins below and above: t -1 .. 1) */
        t = (int32_t)b6 - (int32_t)(k << 6);
        c = XS_BIN(k), r = XS_BIN(k + 1u), l = XS_BIN(k ? k - 1u : 1u);   /* (bin -1 is bin 1's mirror image) */
        hi = (c > r ? c : r) > l ? (c > r ? c : r) : l;
        lo = (c < r ? c : r) < l ? (c < r ? c : r) : l;
        v = c + ((t * (r - l)) >> 7) + ((t * t * (r - 2 * c + l)) >> 13);
        v = v > hi + XS_VERTEX ? hi + XS_VERTEX : v < lo ? lo : v;
        for (k = XS_COL_LO[x]; k <= XS_COL_HI[x]; k++)
            if (XS_BIN(k) > v)
                v = XS_BIN(k);
        xs.col[x] = (int16_t)v;
    }
}

/* the views' top: 3 dB over the loudest smoothed column, up to the next 6 dB; up at once, down a step at a time */
static int xs_range(void)
{
    int x, m = XS_DB_FLOOR, t;
    for (x = 0; x < XS_W; x++)
        if (xs.disp[x] > m)
            m = xs.disp[x];
    t = m + 3 * 16;
    t = t >= 0 ? 0 : -(-t / XS_TOP_STEP) * XS_TOP_STEP;     /* (up to a step: towards 0) */
    if (t < XS_TOP_MIN)
        t = XS_TOP_MIN;
    if (t > xs.top) {
        xs.top = (int16_t)t;
        xs.top_wait = 0;
        return 1;
    }
    if (t == xs.top || ++xs.top_wait < XS_TOP_WAIT) {
        if (t == xs.top)
            xs.top_wait = 0;
        return 0;
    }
    xs.top = (int16_t)(xs.top - XS_TOP_STEP);
    xs.top_wait = 0;
    return 1;
}

/* the SPECTRUM's smoothing, peaks and range, the SPECTROGRAM's row being gathered */
static void xs_follow(void)
{
    int x, moved = 0;
    for (x = 0; x < XS_W; x++) {
        int v = xs.col[x], d = xs.disp[x];
        d = v > d ? v : d - XS_RELEASE > v ? d - XS_RELEASE : v;
        if (d < XS_DB_FLOOR)
            d = XS_DB_FLOOR;
        moved |= d != xs.disp[x];
        xs.disp[x] = (int16_t)d;
        if (d >= xs.peak[x]) {
            moved |= d != xs.peak[x];
            xs.peak[x] = (int16_t)d;
            xs.hold[x] = XS_HOLD;
        } else if (xs.hold[x]) {
            xs.hold[x]--;
        } else {
            int p = xs.peak[x] - XS_PEAK_FALL;
            p = p > d ? p : d;
            moved |= p != xs.peak[x];
            xs.peak[x] = (int16_t)p;
        }
    }
    moved |= xs_range();
    for (x = 0; x < XS_W; x++) {
        int l = xs_level_of(xs.col[x] - xs.top);
        if (l > xs.acc[x])
            xs.acc[x] = (uint8_t)l;
    }
    xs.disp_serial += (uint32_t)moved;
}

/* the analysis in two halves. A ring of silence (every sample 0: the mix at rest, a key let go and its tails over) has
 * every bin at the floor, as the FFT of zeros gives: that is set at once and the FFT skipped (a SPECTRUM or SPECTROGRAM
 * at rest costs its columns, not ~340 000 instructions an analysis) */
static void xs_begin(const int16_t *ring, uint32_t w)
{
    uint32_t n = 0;
    while (n < XS_N && !ring[n])                       /* (with sound: over at the first sample or so) */
        n++;
    xs.pend = n < XS_N ? 1u : 2u;
    if (n == XS_N)
        return;
    xs_load(ring, w);
    xs_stages(1u, XS_BEGIN_STAGES);
}

static int xs_end(void)
{
    uint32_t k;
    if (!xs.pend)
        return 0;
    if (xs.pend == 1u) {
        xs_stages(XS_BEGIN_STAGES + 1u, XS_BITS);
        xs_split();
    } else {
        for (k = 0; k < XS_HALF; k++)
            xs.z[2u * k] = XS_DB_FLOOR;
        xs.z[1] = XS_DB_FLOOR;                          /* (bin N / 2) */
    }
    xs.pend = 0;
    xs_columns();
    xs_follow();
    return 1;
}

static void xs_analyze(const int16_t *ring, uint32_t w)
{
    xs_begin(ring, w);
    xs_end();
}

static void xs_row_push(void)
{
    uint32_t x, any = 0;
    uint8_t *row;
    xs.head = (uint8_t)((xs.head + 1u) % XS_ROWS);
    row = xs.hist[xs.head];
    for (x = 0; x < (uint32_t)XS_W; x += 2u) {
        row[x / 2u] = (uint8_t)(xs.acc[x] | xs.acc[x + 1u] << 4);
        any |= row[x / 2u];
        xs.acc[x] = xs.acc[x + 1u] = 0;
    }
    xs.quiet = any ? 0 : (uint16_t)(xs.quiet + (xs.quiet < 0xFFFFu));
    if (xs.quiet <= XS_ROWS)                /* (all rows empty: nothing moves on the screen) */
        xs.row_serial++;
}

static int xs_bin_db(uint32_t k) { return k < XS_HALF ? XS_BIN(k) : k == XS_HALF ? xs.z[1] : XS_DB_FLOOR; }
static int xs_col_db(int x) { return (unsigned)x < (unsigned)XS_W ? xs.col[x] : XS_DB_FLOOR; }
static int xs_disp_db(int x) { return (unsigned)x < (unsigned)XS_W ? xs.disp[x] : XS_DB_FLOOR; }
static int xs_peak_db(int x) { return (unsigned)x < (unsigned)XS_W ? xs.peak[x] : XS_DB_FLOOR; }
static uint32_t xs_disp_serial(void) { return xs.disp_serial; }
static int xs_top_db(void) { return xs.top; }
static uint32_t xs_row_serial(void) { return xs.row_serial; }
/* (the row once, then its bytes: the SPECTROGRAM's redraw reads 47 x 224 levels, so no ring index a level) */
static const uint8_t *xs_hist_row(int r) { return xs.hist[(xs.head + XS_ROWS - (uint32_t)r) % XS_ROWS]; }
static int xs_hist_level(int r, int x)
{
    uint8_t b;
    if ((unsigned)r >= (unsigned)XS_ROWS || (unsigned)x >= (unsigned)XS_W)
        return 0;
    b = xs.hist[(xs.head + XS_ROWS - (uint32_t)r) % XS_ROWS][x / 2];
    return x & 1 ? b >> 4 : b & 15;
}
