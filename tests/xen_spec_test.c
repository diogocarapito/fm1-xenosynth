/* SPDX-License-Identifier: GPL-3.0-only */
/* The Xenosynth HOME SPECTRUM and SPECTROGRAM's analysis (firmware/src/xen_spec.c, 2048 points) on the host, against
 * a double-precision DFT of the same windowed samples:
 *   sines     0, -20, -40 and -60 dBFS at 8 frequencies 60 Hz .. 15 kHz: the loudest bin within +-1 of the tone's,
 *             every bin the reference has above -70 dBFS within 1 dB of it; a full-scale sine on a bin reads 0 dBFS
 *   two tones 1 kHz and 4 bins above, both resolved (two peaks, a dip of 6 dB or more between them)
 *   the bass  100 Hz and 160 Hz (2.8 bins apart): two peaks with a dip of 6 dB or more, in the bins and in the columns
 *             of the log axis; a 1024-point DFT of the same (the analysis before 2048) has none, under 3 dB
 *   loud      full-scale noise, DC and a square wave: no overflow (the same bins within 1 dB); DC taken off (20000 under
 *             a 1 kHz tone: bin 0 50 dB down; what stays is the tone's own part cycle in the mean)
 *   silence   every bin and column at the floor (xs_begin skips the FFT; the FFT of zeros gives the same)
 *   columns   a sine lands in its column of the log axis (30 Hz .. 16 kHz), +-1, or within 1/4 bin (the low end, where a
 *             bin spans up to 25 columns)
 *   halves    xs_begin then xs_end (the UI's two frames) the same as xs_analyze; xs_end with nothing begun does nothing
 *   views     the SPECTRUM's release and peak hold, the auto-range, the SPECTROGRAM's rows and its quiet stop
 *   cost      the time and (macOS) the instructions an analysis and each half take here; the static RAM
 *   build/host-xen/xen_spec_test */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef __APPLE__
#include <libproc.h>
#include <sys/resource.h>
#include <unistd.h>
#endif
#define __attribute__(x)                    /* (the .pool section: no Mach-O section names) */
#define FS 44100
#include "xen_spec.c"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("xen_spec_test: FAIL " __VA_ARGS__); printf("\n"); } } while (0)

static int16_t sig[XS_N];
static double ref_db[XS_NB];

/* the reference: the n-point DFT (n = XS_N, or 1024 for the analysis before) of the first n samples less their mean
 * (as xen_spec.c: rounded, in integers), times a Hann window of n, in dBFS (a full-scale sine on a bin = 0), into db
 * (n / 2 + 1 bins) */
static void reference_n(uint32_t len, double *db)
{
    static double cs[XS_N], sn[XS_N];
    double full = 32767.0 * len / 4.0;
    uint32_t k, n, bits = 0;
    int32_t dc = 0;
    while ((1u << bits) < len)
        bits++;
    for (n = 0; n < len; n++) {
        cs[n] = cos(2 * M_PI * n / len);
        sn[n] = sin(2 * M_PI * n / len);
        dc += sig[n];
    }
    dc = (dc + (int32_t)len / 2) >> bits;
    for (k = 0; k <= len / 2u; k++) {
        double re = 0, im = 0, p;
        for (n = 0; n < len; n++) {
            double w = 0.5 - 0.5 * cs[n];
            int32_t s = sig[n] - dc;
            s = s > 32767 ? 32767 : s < -32768 ? -32768 : s;
            re += s * w * cs[(k * n) % len];
            im -= s * w * sn[(k * n) % len];
        }
        p = (re * re + im * im) / (full * full);
        db[k] = p > 0 ? 10 * log10(p) : -200;
    }
}
static void reference(void) { reference_n(XS_N, ref_db); }

/* the dip between two peaks near b1 < b2 in v (dB; bins or columns), each the loudest within +-r of it: the lower
 * peak less the lowest value strictly between the two (0: no value between them) */
static double dip_between(const double *v, int b1, int b2, int r)
{
    double lo = 1e9;
    int k, m1 = b1 - r, m2 = b2 - r;
    for (k = b1 - r; k <= b1 + r; k++) if (v[k] > v[m1]) m1 = k;
    for (k = b2 - r; k <= b2 + r; k++) if (v[k] > v[m2]) m2 = k;
    for (k = m1 + 1; k < m2; k++) if (v[k] < lo) lo = v[k];
    return m2 - m1 < 2 ? 0 : (v[m1] < v[m2] ? v[m1] : v[m2]) - lo;
}

static uint64_t instr_now(void)                   /* the instructions this process ran (macOS; 0 elsewhere) */
{
#ifdef __APPLE__
    struct rusage_info_v4 ri;
    if (!proc_pid_rusage(getpid(), RUSAGE_INFO_V4, (rusage_info_t *)&ri))
        return ri.ri_instructions;
#endif
    return 0;
}

static void tone(double f, double amp, int add)
{
    uint32_t n;
    for (n = 0; n < XS_N; n++) {
        double v = (add ? sig[n] : 0) + amp * sin(2 * M_PI * f * n / FS + 0.3);
        sig[n] = (int16_t)lrint(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
    }
}

/* the largest difference over the bins the reference has above floor_db (-1: none there) */
static double compare(double floor_db)
{
    double worst = -1;
    uint32_t k;
    reference();
    xs_analyze(sig, 0);
    for (k = 0; k < XS_NB; k++)
        if (ref_db[k] > floor_db) {
            double d = fabs(xs_bin_db(k) / 16.0 - ref_db[k]);
            if (d > worst)
                worst = d;
        }
    return worst;
}

static uint32_t loudest_bin(void)
{
    uint32_t k, m = 0;
    for (k = 1; k < XS_NB; k++)
        if (xs_bin_db(k) > xs_bin_db(m))
            m = k;
    return m;
}

static int loudest_col(void)
{
    int x, m = 0;
    for (x = 1; x < XS_W; x++)
        if (xs_col_db(x) > xs_col_db(m))
            m = x;
    return m;
}

int main(void)
{
    static const double F[] = {60, 100, 440, 1000, 2756.25, 5000, 12345, 15000}, DB[] = {0, -20, -40, -60};
    uint32_t i, j, k, rng = 12345;
    double worst = 0, d;
    xs_reset();

    /* sines */
    for (i = 0; i < sizeof F / sizeof F[0]; i++)
        for (j = 0; j < sizeof DB / sizeof DB[0]; j++) {
            double amp = 32767 * pow(10, DB[j] / 20), want = F[i] * XS_N / FS;
            uint32_t m;
            tone(F[i], amp, 0);
            d = compare(-70);
            m = loudest_bin();
            CHECK(fabs((double)m - want) <= 1.0, "sine %.0f Hz %.0f dB: loudest bin %u, the tone's %.2f", F[i], DB[j], m, want);
            CHECK(d >= 0 && d <= 1.0, "sine %.0f Hz %.0f dB: %.2f dB off the reference", F[i], DB[j], d);
            CHECK(fabs(xs_bin_db(m) / 16.0 - ref_db[m]) <= 1.0, "sine %.0f Hz %.0f dB: its peak %.2f dB, the reference %.2f",
                  F[i], DB[j], xs_bin_db(m) / 16.0, ref_db[m]);
            if (d > worst)
                worst = d;
        }
    printf("xen_spec_test: %u sines (%u points): the bins above -70 dBFS within %.3f dB of the double-precision DFT\n",
           (unsigned)(sizeof F / sizeof F[0] * sizeof DB / sizeof DB[0]), XS_N, worst);
    tone(64.0 * FS / XS_N, 32767, 0);             /* on bin 64 */
    xs_analyze(sig, 0);
    CHECK(abs(xs_bin_db(64)) <= 2, "full-scale sine on bin 64: %.2f dBFS, not 0", xs_bin_db(64) / 16.0);
    printf("xen_spec_test: full-scale sine on a bin: %.2f dBFS\n", xs_bin_db(64) / 16.0);

    /* two tones 4 bins apart */
    {
        double f1 = 1000, f2 = 1000 + 4.0 * FS / XS_N;
        uint32_t b1 = (uint32_t)lrint(f1 * XS_N / FS), b2 = (uint32_t)lrint(f2 * XS_N / FS), lo = 0;
        int dip = 9999, p1 = -9999, p2 = -9999;
        tone(f1, 32767 * 0.3, 0);
        tone(f2, 32767 * 0.3, 1);
        d = compare(-70);
        for (k = b1 - 1u; k <= b1 + 1u; k++) if (xs_bin_db(k) > p1) p1 = xs_bin_db(k);
        for (k = b2 - 1u; k <= b2 + 1u; k++) if (xs_bin_db(k) > p2) p2 = xs_bin_db(k);
        for (k = b1 + 1u; k < b2; k++) if (xs_bin_db(k) < dip) { dip = xs_bin_db(k); lo = k; }
        CHECK((p1 < p2 ? p1 : p2) - dip >= 6 * 16, "two tones: peaks %.1f %.1f, the dip between %.1f dB (bin %u)",
              p1 / 16.0, p2 / 16.0, dip / 16.0, lo);
        CHECK(d <= 1.0, "two tones: %.2f dB off the reference", d);
        printf("xen_spec_test: 1000 Hz + %.0f Hz: peaks %.1f %.1f dBFS, %.1f dB between\n", f2, p1 / 16.0, p2 / 16.0, dip / 16.0);
    }

    /* the bass: 100 Hz and 160 Hz, 2.8 bins apart here, 1.4 at 1024 points */
    {
        static double v[XS_NB], old[XS_NB / 2u + 1u], col[XS_W];
        double f1 = 100, f2 = 160, dbin, dold, dcol;
        int c1 = (int)lrint((XS_W - 1) * log2(f1 / 30.0) / log2(16000.0 / 30.0));
        int c2 = (int)lrint((XS_W - 1) * log2(f2 / 30.0) / log2(16000.0 / 30.0));
        tone(f1, 32767 * 0.3, 0);
        tone(f2, 32767 * 0.3, 1);
        d = compare(-70);
        for (k = 0; k < XS_NB; k++) v[k] = xs_bin_db(k) / 16.0;
        for (i = 0; i < (uint32_t)XS_W; i++) col[i] = xs_col_db((int)i) / 16.0;
        dbin = dip_between(v, (int)lrint(f1 * XS_N / FS), (int)lrint(f2 * XS_N / FS), 1);
        dcol = dip_between(col, c1, c2, 3);
        reference_n(1024u, old);
        dold = dip_between(old, (int)lrint(f1 * 1024 / FS), (int)lrint(f2 * 1024 / FS), 1);
        CHECK(d <= 1.0, "the bass: %.2f dB off the reference", d);
        CHECK(dbin >= 6, "the bass: 100 Hz and 160 Hz not resolved in the bins (a dip of %.1f dB)", dbin);
        CHECK(dcol >= 6, "the bass: 100 Hz and 160 Hz not resolved in the columns %d .. %d (a dip of %.1f dB)", c1, c2, dcol);
        CHECK(dold < 3, "the bass: a 1024-point DFT resolves them too (a dip of %.1f dB): the test proves nothing", dold);
        printf("xen_spec_test: 100 Hz + 160 Hz: a dip of %.1f dB in the bins, %.1f dB in columns %d .. %d (1024 points: %.1f dB)\n",
               dbin, dcol, c1, c2, dold);
    }

    /* loud: no overflow */
    for (i = 0; i < XS_N; i++) {
        rng = rng * 1664525u + 1013904223u;
        sig[i] = (int16_t)(rng >> 16);
    }
    d = compare(-70);
    CHECK(d <= 1.0, "full-scale noise: %.2f dB off the reference", d);
    for (i = 0; i < XS_N; i++)
        sig[i] = 32767;
    d = compare(-70);
    for (k = 0, j = 0; k < XS_NB; k++)
        j += xs_bin_db(k) != XS_DB_FLOOR;
    CHECK(j == 0, "full-scale DC: taken off, %u bins above the floor", j);
    for (i = 0; i < XS_N; i++)
        sig[i] = (int16_t)(20000 + lrint(3000 * sin(2 * M_PI * 1000.0 * i / FS)));
    d = compare(-70);
    CHECK(d <= 1.0 && xs_bin_db(0) < -50 * 16, "DC + a 1 kHz tone: %.2f dB off, bin 0 %.1f dBFS", d, xs_bin_db(0) / 16.0);
    for (i = 0; i < XS_N; i++)
        sig[i] = (int16_t)((i / 16u) & 1u ? -32768 : 32767);
    d = compare(-70);
    CHECK(d <= 1.0, "full-scale square wave: %.2f dB off the reference", d);

    /* silence */
    memset(sig, 0, sizeof sig);
    xs_analyze(sig, 0);
    for (k = 0, i = 0; k < XS_NB; k++)
        i += xs_bin_db(k) != XS_DB_FLOOR;
    for (j = 0; j < (uint32_t)XS_W; j++)
        i += xs_col_db((int)j) != XS_DB_FLOOR;
    CHECK(i == 0, "silence: %u bins or columns above the floor", i);
    xs_load(sig, 0);                                /* (the FFT xs_begin skips on a ring of zeros: the same floor) */
    xs_stages(1u, XS_BITS);
    xs_split();
    for (k = 0, i = 0; k < XS_NB; k++)
        i += xs_bin_db(k) != XS_DB_FLOOR;
    CHECK(i == 0, "silence: the FFT of zeros has %u bins above the floor (xs_begin's shortcut would differ)", i);

    /* columns: the log axis */
    {
        static const double CF[] = {60, 200, 1000, 3000, 8000, 14000};
        for (i = 0; i < sizeof CF / sizeof CF[0]; i++) {
            double want = (XS_W - 1) * log2(CF[i] / 30.0) / log2(16000.0 / 30.0);
            int got;
            double fx, off;
            tone(CF[i], 32767 * 0.5, 0);
            xs_analyze(sig, 0);
            got = loudest_col();
            fx = 30.0 * pow(16000.0 / 30.0, got / (XS_W - 1.0));
            off = fabs(fx - CF[i]) * XS_N / FS;            /* (in bins: the low end has ~25 columns a bin) */
            CHECK(fabs(got - want) <= 1 || off <= 0.25, "column of %.0f Hz: %d (%.0f Hz, %.2f bins off), the axis puts it at %.1f",
                  CF[i], got, fx, off, want);
            printf("xen_spec_test: %5.0f Hz in column %3d (%.1f), %.2f bins off\n", CF[i], got, want, off);
        }
        CHECK(abs(XS_GRID_1K - (int)lrint((XS_W - 1) * log2(1000 / 30.0) / log2(16000 / 30.0))) <= 0, "the 1 kHz grid line");
    }

    /* a ring read from its write index: the same as the samples in order */
    {
        static int16_t ring[XS_N];
        int16_t col0[XS_W];
        tone(733, 20000, 0);
        xs_analyze(sig, 0);
        for (i = 0; i < (uint32_t)XS_W; i++) col0[i] = (int16_t)xs_col_db((int)i);
        for (i = 0; i < XS_N; i++) ring[(i + 300u) % XS_N] = sig[i];
        xs_analyze(ring, 300);
        for (i = 0, j = 0; i < (uint32_t)XS_W; i++) j += col0[i] != xs_col_db((int)i);
        CHECK(j == 0, "the ring read from index 300: %u columns differ", j);
    }

    /* the two halves (the UI's two frames) as one analysis; xs_end with nothing begun does nothing */
    {
        int16_t col0[XS_W];
        uint32_t s0;
        tone(311, 12000, 0);
        tone(4321, 3000, 1);
        xs_reset();
        xs_analyze(sig, 0);
        for (i = 0; i < (uint32_t)XS_W; i++) col0[i] = (int16_t)xs_col_db((int)i);
        xs_reset();
        CHECK(xs_end() == 0 && xs_col_db(40) == XS_DB_FLOOR, "halves: xs_end with nothing begun");
        xs_begin(sig, 0);
        s0 = xs_disp_serial();
        CHECK(xs_col_db(40) == XS_DB_FLOOR && xs_disp_serial() == s0, "halves: xs_begin shows nothing yet");
        CHECK(xs_end() == 1 && xs_end() == 0, "halves: xs_end finishes once");
        for (i = 0, j = 0; i < (uint32_t)XS_W; i++) j += col0[i] != xs_col_db((int)i);
        CHECK(j == 0 && xs_disp_serial() != s0, "halves: %u columns differ from xs_analyze", j);
    }

    /* the SPECTRUM: attack at once, release XS_RELEASE an analysis, peaks held XS_HOLD analyses */
    {
        int x, before, peak;
        xs_reset();
        tone(1000, 32767 * 0.5, 0);
        xs_analyze(sig, 0);
        x = loudest_col();
        before = xs_disp_db(x);
        CHECK(before == xs_col_db(x) && xs_peak_db(x) == before, "SPECTRUM: the attack at once");
        memset(sig, 0, sizeof sig);
        xs_analyze(sig, 0);
        CHECK(xs_disp_db(x) == before - XS_RELEASE && xs_peak_db(x) == before, "SPECTRUM: release %d, peak held",
              before - xs_disp_db(x));
        for (i = 1; i < XS_HOLD; i++) xs_analyze(sig, 0);
        peak = xs_peak_db(x);
        xs_analyze(sig, 0);
        CHECK(peak == before && xs_peak_db(x) == before - XS_PEAK_FALL, "SPECTRUM: the peak falls after %d analyses", XS_HOLD);
        for (i = 0; i < 400u; i++) xs_analyze(sig, 0);
        CHECK(xs_disp_db(x) == XS_DB_FLOOR && xs_peak_db(x) == XS_DB_FLOOR, "SPECTRUM: back to the floor");
        k = xs_disp_serial();
        xs_analyze(sig, 0);
        CHECK(xs_disp_serial() == k, "SPECTRUM: silence settled, no redraw");
    }

    /* the range: the top 3 dB over the loudest, up to 6 dB steps; up at once, down a step after XS_TOP_WAIT analyses */
    {
        int t0;
        xs_reset();
        CHECK(xs_top_db() == XS_TOP_MIN, "range: silence, the lowest top");
        tone(1000, 32767 * 0.5, 0);                   /* -6 dBFS: the top 0 */
        xs_analyze(sig, 0);
        CHECK(xs_top_db() == 0, "range: a -6 dBFS tone, the top %d dB", xs_top_db() / 16);
        tone(1000, 32767 * 0.001, 0);                 /* -60 dBFS */
        for (i = 0; i < 100u; i++) xs_analyze(sig, 0);   /* (the release down to it first: ~70 analyses) */
        t0 = xs_top_db();
        for (i = 0; i < 400u; i++) xs_analyze(sig, 0);   /* (down to 12 dB over the lowest top, a step a ~2 s) */
        CHECK(t0 > -24 * 16 && xs_top_db() == XS_TOP_MIN, "range: a -60 dBFS tone, the top comes down in steps to %d dB (was %d)",
              xs_top_db() / 16, t0 / 16);
        tone(1000, 32767 * 0.5, 0);
        xs_analyze(sig, 0);
        CHECK(xs_top_db() == 0, "range: louder again, the top up at once");
    }

    /* the SPECTROGRAM: rows newest first; empty rows stop moving it once all are empty */
    {
        uint32_t s;
        int x;
        xs_reset();
        tone(1000, 32767 * 0.5, 0);
        xs_analyze(sig, 0);
        x = loudest_col();
        xs_row_push();
        memset(sig, 0, sizeof sig);
        xs_analyze(sig, 0);
        xs_row_push();
        CHECK(xs_hist_level(0, x) == 0 && xs_hist_level(1, x) >= 13 && xs_hist_level(2, x) == 0, "SPECTROGRAM: the tone's row second newest (%d %d %d)",
              xs_hist_level(0, x), xs_hist_level(1, x), xs_hist_level(2, x));
        s = xs_row_serial();
        for (i = 0; i < (uint32_t)XS_ROWS; i++) xs_row_push();
        CHECK(xs_row_serial() == s + XS_ROWS - 1u, "SPECTROGRAM: it scrolls until the tone's row is gone (%u)", xs_row_serial() - s);
        s = xs_row_serial();
        xs_row_push();
        CHECK(xs_row_serial() == s, "SPECTROGRAM: all rows empty, it stops");
        CHECK(xs_level_of(-XS_RANGE) == 0 && xs_level_of(-XS_RANGE + 1) == 1 && xs_level_of(0) == 15 &&
              xs_level_of(-3 * 16) == 14, "SPECTROGRAM: levels 60 dB under the top 0, above it 1, the top 15");
    }

    /* cost */
    {
        clock_t t0;
        double us;
        uint64_t n0, n1, n2;
        uint32_t reps = 4000;
        tone(440, 10000, 0);
        t0 = clock();
        for (i = 0; i < reps; i++) xs_analyze(sig, i);
        us = (double)(clock() - t0) / CLOCKS_PER_SEC * 1e6 / reps;
        n0 = instr_now();
        for (i = 0; i < reps; i++) xs_begin(sig, i);
        n1 = instr_now();
        for (i = 0; i < reps; i++) { xs.pend = 1; xs_end(); }
        n2 = instr_now();
        printf("xen_spec_test: an analysis (window, FFT %u, levels, %d columns, smoothing) %.1f us here", XS_N, XS_W, us);
        if (n2 > n0)
            printf(", %.0f instructions: xs_begin %.0f, xs_end %.0f", (double)(n2 - n0) / reps, (double)(n1 - n0) / reps,
                   (double)(n2 - n1) / reps);
        printf("\nxen_spec_test: static RAM %u B (the analysis and the views' history) + the capture ring %u B\n",
               (unsigned)sizeof xs, (unsigned)(XS_N * sizeof(int16_t)));
    }
    printf(fails ? "xen_spec_test: %d FAILED\n" : "xen_spec_test: all ok\n", fails);
    return fails ? 1 : 0;
}
