/* SPDX-License-Identifier: GPL-3.0-only */
/* The Xenosynth dissonance curve (firmware/src/xen_diss.c) on the host, against the double-precision reference
 * (tools/xen/dissonance_reference.py --test-header, made into build/ by tools/xen/test.sh) for its 20 settings
 * of R, S, p (docs/xenosynth/SPEC.md, "Testing and validation"):
 *   curve   every column within 1 % of the peak (the curve normalised to its peak, as on the screen)
 *   dips    each dip of one within +-1 column of a dip of the other
 *   ticks   the same steps accented, 0 .. N
 *   levels  xen_diss_levels against n ^ -p summing to 1, within 0.1 dB (1 LSB under 64 LSB, where Q15's own
 *           rounding is already near 0.1 dB)
 *   work    a curve made a few columns a frame equals one made at once; the old curve stays published until
 *           the coarse pass is done; the same inputs again do not restart it
 *   cost    pair terms worked out (worst case and per setting) and the time a full curve takes here
 *   build/host-xen/xen_diss_test */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#define XEN_DISS_STATS 1
#include "xen_diss.c"
#include "xen_diss_ref.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("xen_diss_test: FAIL " __VA_ARGS__); printf("\n"); } } while (0)

static void setup(const xdr_case *c, xen_diss_in *in)
{
    memset(in, 0, sizeof *in);
    in->period_cq4 = c->period_cq4;
    in->stretch_cq4 = c->stretch_cq4;
    in->f0_q8 = c->f0_q8;
    xen_diss_levels(c->tilt20, in->level);
}

/* a dip of a within +-1 column of one of b */
static int near_dip(const unsigned char *a, const unsigned char *b, int *where)
{
    int x;
    for (x = 0; x < XEN_DISS_W; x++)
        if (a[x] && !b[x] && !(x > 0 && b[x - 1]) && !(x + 1 < XEN_DISS_W && b[x + 1])) {
            *where = x;
            return 0;
        }
    return 1;
}

/* why the reference does or does not call column x a dip: the 2 % rule is a threshold, so a column whose
 * reference margin is smaller than the fixed-point error (~0.1-0.3 % of the peak) can go either way */
static const char *margin(const double *d, uint32_t period_cq4, int x)
{
    static char s[96];
    int hw = (int)(12 * 16 * 223 / period_cq4), lo = x - hw < 0 ? 0 : x - hw, hi = x + hw > 223 ? 223 : x + hw, k;
    double mn = d[x], edge = d[lo] > d[hi] ? d[lo] : d[hi];
    for (k = lo; k <= hi; k++)
        if (d[k] < mn)
            mn = d[k];
    snprintf(s, sizeof s, "reference: %.5f above the window's lowest, %.5f below its higher edge, rule 0.02",
             d[x] - mn, edge - d[x]);
    return s;
}

static double now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec * 1e-9;
}

static void test_levels(void)
{
    int t, n;
    double worst = 0;
    for (t = 0; t <= 80; t++) {
        uint16_t lv[XEN_DISS_NP];
        double want[XEN_DISS_NP], sum = 0;
        xen_diss_levels(t, lv);
        for (n = 0; n < XEN_DISS_NP; n++)
            sum += want[n] = pow(n + 1, -t / 20.0);
        for (n = 0; n < XEN_DISS_NP; n++) {
            double w = want[n] / sum * 32768, db;
            if (w < 64.0) {
                CHECK(fabs(lv[n] - w) <= 1.0, "levels: tilt %d partial %d: %u, want %.2f", t, n + 1, lv[n], w);
                continue;
            }
            db = fabs(20 * log10(lv[n] / w));
            if (db > worst)
                worst = db;
            CHECK(db <= 0.1, "levels: tilt %d partial %d: %u, want %.2f (%.3f dB)", t, n + 1, lv[n], w, db);
        }
    }
    printf("levels: tilt 0 .. 4 in 0.05 steps, worst %.4f dB\n", worst);
}

/* the scheduling: budgets of a few columns a frame, the old curve kept until the coarse pass */
static void test_work(void)
{
    xen_diss_in a, b;
    uint8_t old[XEN_DISS_W], full[XEN_DISS_W];
    uint32_t raw[XEN_DISS_W], s;
    int frames = 0, coarse_at = -1, left;
    setup(&XDR_CASES[0], &a);
    setup(&XDR_CASES[3], &b);
    xen_diss_compute(&a);
    memcpy(old, xen_diss_rows(), sizeof old);
    CHECK(xen_diss_start(&a) == 0, "work: the same inputs restarted the curve");
    CHECK(xen_diss_done(), "work: the same inputs lost the finished curve");
    xen_diss_compute(&b);                   /* the reference result for b */
    memcpy(full, xen_diss_rows(), sizeof full);
    memcpy(raw, xen_diss_raw(), sizeof raw);
    xen_diss_compute(&a);
    s = xen_diss_serial();
    CHECK(xen_diss_start(&b) == 1, "work: new inputs did not restart");
    do {
        CHECK(memcmp(xen_diss_rows(), old, sizeof old) == 0 || xen_diss_coarse_ready(),
              "work: the old curve changed before the coarse pass (frame %d)", frames);
        left = xen_diss_work(7);
        frames++;
        if (coarse_at < 0 && xen_diss_coarse_ready())
            coarse_at = frames;
    } while (left);
    CHECK(coarse_at == (XEN_DISS_COARSE + 6) / 7, "work: coarse curve after %d frames of 7 columns", coarse_at);
    CHECK(xen_diss_serial() == s + 2, "work: %u publishes, want 2", xen_diss_serial() - s);
    CHECK(memcmp(xen_diss_rows(), full, sizeof full) == 0, "work: rows made a frame at a time differ");
    CHECK(memcmp(xen_diss_raw(), raw, sizeof raw) == 0, "work: raw values made a frame at a time differ");
    printf("work: coarse curve in %d frames of 7 columns, full in %d\n", coarse_at, frames);
}

int main(void)
{
    int c, x, k, passed = 0;
    double worst_err = 0, worst_us = 0;
    uint32_t worst_terms = 0;
    test_levels();
    for (c = 0; c < XDR_N; c++) {
        const xdr_case *t = &XDR_CASES[c];
        xen_diss_in in;
        unsigned char dip[XEN_DISS_W];
        double err = 0, t0, us;
        int ex = 0, where = 0, f0 = fails, reps = 200, r, ticks_ok = 1, nacc = 0;
        uint32_t pk, terms;
        setup(t, &in);
        xd_terms = 0;
        xen_diss_compute(&in);
        xen_diss_edo(t->edo);
        pk = xen_diss_peak();
        CHECK(pk > 0, "%s: silent curve", t->name);
        terms = xd_terms;
        for (x = 0; x < XEN_DISS_W; x++) {
            double v = (double)xen_diss_raw()[x] / pk, e = fabs(v - XDR_CURVE[c][x]);
            if (e > err) {
                err = e;
                ex = x;
            }
            dip[x] = (unsigned char)xen_diss_dip(x);
            CHECK(abs(xen_diss_row(x) - (int)lround(XDR_CURVE[c][x] * (XEN_DISS_HT - 1))) <= 2,
                  "%s: column %d row %d, want %.1f", t->name, x, xen_diss_row(x), XDR_CURVE[c][x] * (XEN_DISS_HT - 1));
        }
        CHECK(err <= 0.01, "%s: column %d off by %.4f of the peak", t->name, ex, err);
        CHECK(near_dip(XDR_DIP[c], dip, &where), "%s: reference dip at column %d missing (%s)", t->name, where,
              margin(XDR_CURVE[c], t->period_cq4, where));
        CHECK(near_dip(dip, XDR_DIP[c], &where), "%s: extra dip at column %d (%s)", t->name, where,
              margin(XDR_CURVE[c], t->period_cq4, where));
        for (k = 0; k <= t->edo; k++) {
            ticks_ok &= xen_diss_tick(k) == XDR_TICK[c][k];
            nacc += k > 0 && XDR_TICK[c][k];
        }
        CHECK(ticks_ok, "%s: accented steps differ", t->name);
        CHECK(xen_diss_accents() == nacc, "%s: %d accented, want %d", t->name, xen_diss_accents(), nacc);
        if (terms > worst_terms)
            worst_terms = terms;
        t0 = now();
        for (r = 0; r < reps; r++) {
            in.f0_q8 ^= (uint32_t)(r & 1);  /* a new input each time, so start() restarts */
            xen_diss_compute(&in);
        }
        us = (now() - t0) / reps * 1e6;
        if (us > worst_us)
            worst_us = us;
        if (err > worst_err)
            worst_err = err;
        passed += fails == f0;
        printf("%-32s max err %.5f of peak, %2d dips, %2d of %2d steps in dips, %5u pair terms, %6.1f us  %s\n",
               t->name, err, xd.ndips, nacc, t->edo, terms, us, fails == f0 ? "ok" : "FAIL");
    }
    test_work();
    printf("%d of %d settings pass; worst column error %.5f of the peak; worst %u pair terms of %d "
           "(16 x 16 x %d); worst %.1f us a full curve on this host\n",
           passed, XDR_N, worst_err, worst_terms, 256 * XEN_DISS_W, XEN_DISS_W, worst_us);
    if (fails)
        printf("xen_diss_test: %d FAILED\n", fails);
    else
        printf("xen_diss_test: all ok\n");
    return fails != 0;
}
