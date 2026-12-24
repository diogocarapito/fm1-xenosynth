/* SPDX-License-Identifier: GPL-3.0-only */
/* XEN engine (firmware/src/eng_xen.c) on the host, through the real voice / mix path (hostsim.c), against
 * docs/xenosynth/SPEC.md:
 *   mapping every stored ratio value -61..93 against the spec's formula (5 cents a step 1.741..2.378, 0.05 beyond)
 *   ranges  page 1 and 2 values, defaults, the HOME knobs, the factory presets' values (the spec's table)
 *   pitch   every partial of notes across EDOs (1..72), periods and S (1.100..4.000) and LOCK, from its phase over a
 *           block, against C4 x R ^ (steps / EDO) x n ^ log2(S), within 0.5 cent
 *   levels  xen_partials' starting levels against n ^ -p (within 0.1 dB), summing to 1, and the voices' own levels
 *   decay   each partial's level over time against e ^ (-(n - 1) k t), within 0.1 dB
 *   keys    one key one step, OCT UP / DOWN one period
 *   alt     ALT's alternating gaps: every partial's pitch against C4 x R ^ (steps / EDO) x m ^ log2(S), m = n - alt / 50
 *           for an even n, within 0.5 cent; the gaps short-long right of 0, long-short left, the partials in order
 *   sine    xen_sine (the slope from a table) is sine_i, bit for bit
 *   skew    SKEW's cycles, one partial alone: the up half's share of the cycle, no DC, the halves' peaks d / (1 - d);
 *           the make-up gain (the plain sine's RMS within 1 dB up to +-60 %, +6 dB at most, the peak under 2 x the
 *           sine's, a voice's sum under 2^16); 0 the plain sine (the fast path); the alias rule on high partials
 *   dice    ROLL and NUDGE change the values within their ranges and spring back to 0; ALT and SKEW now and then
 *   text    the value display (2.000, HARM, 3.000, 12 EDO, 16 %)
 *   renders every factory preset: a run over one period, two chords; and three with ALT and SKEW; WAVs in the folder
 *   build/host/xen_test [WAV_DIR] */
#define main hostsim_main
#include "hostsim.c"
#undef main
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("xen_test: FAIL " __VA_ARGS__); printf("\n"); } } while (0)

static int32_t buf[2 * FS * 12];

static uint32_t render(uint32_t frames, int32_t *o)
{
    uint32_t i;
    for (i = 0; i + CTL <= frames; i += CTL)
        mix_block(o ? o + 2 * i : buf, CTL);
    return i;
}

/* the frequency partial k of the sounding voice of part 0 plays, from its phase over one block (exact). Above FS / CTL
 * (~1.4 kHz) the phase turns more than 2^32 in a block: the whole turns are those nearest the expected e */
static double partial_hz(uint32_t k, double e)
{
    track_t *t = &trk[0];
    uint32_t i;
    for (i = 0; i < NVOICE; i++)
        if (t->v[i].active && t->v[i].stage != 4u) {
            xen_v_t *x = &xen_of(t)->v[i];
            uint32_t p0 = x->ph[k];
            render(CTL, 0);
            double d = (double)(uint32_t)(x->ph[k] - p0), turns = floor(e * CTL / FS - d / 4294967296.0 + 0.5);
            return (d + turns * 4294967296.0) / CTL * FS / 4294967296.0;
        }
    return 0;
}

static void dry(track_t *t)
{
    uint32_t i;
    for (i = 0; i < 4u; i++)
        t->p[P_DIST + i] = 0;
}

/* the ratio stored value v stands for, as the spec defines it (tools/gen_xen_tables.py ratio) */
static double spec_ratio(int v)
{
    if (v > 60)
        return 2.40 + 0.05 * (v - 61);
    if (v < -48)
        return 1.70 + 0.05 * (v + 49);
    return pow(2.0, (1200 + 5 * v) / 1200.0);
}

static double expect_hz(int edo, int oct_v, int steps)
{
    return 261.6255653 * pow(spec_ratio(oct_v), (double)steps / edo);
}

/* every stored value: cents within 1/32 cent of the formula, the shown ratio its rounding, rising; the anchors */
static void test_mapping(void)
{
    int v, prev = 0;
    double worst = 0;
    for (v = XEN_RATIO_MIN; v <= XEN_RATIO_MAX; v++) {
        double r = spec_ratio(v), c = xen_ratio_c16(v) / 16.0, e = 1200 * log2(r);
        if (fabs(c - e) > fabs(worst))
            worst = c - e;
        CHECK(fabs(c - e) <= 1.0 / 32 + 1e-9, "mapping: %d is %.4f ct, the spec %.4f", v, c, e);
        CHECK(xen_ratio_milli(v) == (int32_t)lround(r * 1000), "mapping: %d shows %d, the spec %.4f", v,
              (int)xen_ratio_milli(v), r);
        CHECK(v == XEN_RATIO_MIN || xen_ratio_c16(v) > prev, "mapping: %d does not rise", v);
        if (v >= -48 && v <= 60)
            CHECK(xen_ratio_c16(v) == (1200 + 5 * v) * 16, "mapping: %d is not 1200 + 5 x %d cents", v, v);
        prev = xen_ratio_c16(v);
    }
    CHECK(XEN_RATIO_MAX - XEN_RATIO_MIN + 1 == 155, "mapping: %d values, the spec 155", XEN_RATIO_MAX - XEN_RATIO_MIN + 1);
    CHECK(xen_ratio_milli(-61) == 1100 && xen_ratio_milli(-49) == 1700 && xen_ratio_milli(-48) == 1741 &&
          xen_ratio_milli(0) == 2000 && xen_ratio_milli(60) == 2378 && xen_ratio_milli(61) == 2400 &&
          xen_ratio_milli(73) == 3000 && xen_ratio_milli(93) == 4000, "mapping: an anchor (1.100 1.700 1.741 2.000 "
          "2.378 2.400 3.000 4.000) is off");
    CHECK(xen_ratio_c16(-64) == xen_ratio_c16(-61) && xen_ratio_c16(127) == xen_ratio_c16(93),
          "mapping: values outside -61..93 clamp");
    printf("xen_test: mapping: 155 values, cents within %+.4f ct of the spec, the shown ratios exact\n", worst);
}

/* the parameters' ranges and defaults, the HOME knobs, the factory presets (the spec's table) */
static void test_ranges(void)
{
    static const struct { const char *name; int16_t e[5]; } P[] = {
        {"HARMONIC 12", {12, 0, 0, 20, 20}}, {"STRETCH 12", {12, 0, 8, 20, 20}}, {"10 OF 2.10", {10, 17, 17, 25, 20}},
        {"BOHLEN PIERCE", {13, 73, 73, 15, 16}}, {"19 BELL", {19, 0, 56, 50, 12}}, {"SLENDRO 5", {5, 0, 61, 57, 11}},
        {"GLASS 7", {7, -9, -9, 10, 7}}, {"ORGAN 31", {31, 0, 0, 0, 28}},
    };
    static const int16_t LO[5] = {1, -61, -61, 0, 0}, HI[5] = {72, 93, 93, 127, 80}, DEF[5] = {12, 0, 0, 20, 20};
    uint32_t i, k;
    for (k = 0; k < 8u; k++) {
        const param_desc_t *d = &ENG_XEN.edit[k];
        CHECK(d->min >= -64 && d->max <= 127 && d->def >= d->min && d->def <= d->max, "ranges: %s %d..%d (%d) leaves "
              "-64..127", d->label, d->min, d->max, d->def);
        if (k < 5u)
            CHECK(d->min == LO[k] && d->max == HI[k] && d->def == DEF[k], "ranges: %s %d..%d default %d, the spec "
                  "%d..%d default %d", d->label, d->min, d->max, d->def, LO[k], HI[k], DEF[k]);
    }
    CHECK(ENG_XEN.edit[5].min == -XEN_ASYM_MAX && ENG_XEN.edit[5].max == XEN_ASYM_MAX && ENG_XEN.edit[5].def == 0 &&
          !strcmp(ENG_XEN.edit[5].label, "ALT"), "ranges: E5 is not ALT -45..45, 0");
    CHECK(ENG_XEN.edit[7].min == -XEN_ASYM_MAX && ENG_XEN.edit[7].max == XEN_ASYM_MAX && ENG_XEN.edit[7].def == 0 &&
          !strcmp(ENG_XEN.edit[7].label, "SKEW"), "ranges: E7 is not SKEW -45..45, 0");
    CHECK(ENG_XEN.knob[0] == P_E1 && ENG_XEN.knob[1] == P_E0 && ENG_XEN.knob[2] == P_E2 && ENG_XEN.knob[3] == P_E3,
          "ranges: HOME knobs 1..4 are not R, EDO, S, k");
    CHECK(ENG_XEN.npresets == NELEM(P), "ranges: %u presets, the spec 8", (unsigned)ENG_XEN.npresets);
    for (i = 0; i < NELEM(P) && i < ENG_XEN.npresets; i++) {
        const preset_t *pr = &ENG_XEN.presets[i];
        CHECK(!strcmp(pr->name, P[i].name), "presets: %u is %s, the spec %s", i + 1u, pr->name, P[i].name);
        for (k = 0; k < 5u; k++)
            CHECK(pr->e[k] == P[i].e[k], "presets: %s E%u is %d, the spec %d", pr->name, k, pr->e[k], P[i].e[k]);
        for (k = 0; k < 8u; k++)
            CHECK(pr->e[k] >= ENG_XEN.edit[k].min && pr->e[k] <= ENG_XEN.edit[k].max, "presets: %s E%u %d out of range",
                  pr->name, k, pr->e[k]);
        CHECK(pr->e[5] == 0 && pr->e[7] == 0, "presets: %s has ALT %d, SKEW %d (the factory sounds are plain)", pr->name,
              pr->e[5], pr->e[7]);
    }
    printf("xen_test: ranges: page 1 and 2, the HOME knobs and the 8 presets as the spec\n");
}

/* notes across EDOs and periods, all 16 partials across S values (and LOCK), within 0.5 cent */
static void test_pitch(void)
{
    static const struct { int edo, oct, ovtn, lock, step; } C[] = {
        {12, 0, 0, 0, 0}, {12, 0, 0, 0, 7}, {12, 0, 8, 0, -12}, {19, 0, 56, 0, 11}, {31, 0, -20, 0, 18},
        {10, 17, 17, 0, 6}, {13, 73, 73, 0, 13}, {13, 73, 0, 1, -4}, {5, 0, 61, 0, 3}, {7, -9, -9, 0, 9},
        {53, 0, 0, 0, 31}, {72, 0, 93, 0, 42}, {72, -48, 60, 0, -30}, {22, 20, -61, 0, 22}, {17, -61, 93, 0, 5},
        {1, 93, 0, 1, 1}, {1, -61, -61, 0, -3}, {12, 60, -49, 0, 2}, {41, -49, 49, 1, -17}, {1, 73, 73, 0, -1},
    };
    uint32_t i, k, np = 0;
    double worst = 0;
    for (i = 0; i < NELEM(C); i++) {
        track_t *t = &trk[0];
        host_tracks_init();
        host_preset(t, ENGI_XEN, 0);
        dry(t);
        t->p[P_E0] = (int16_t)C[i].edo;
        t->p[P_E1] = (int16_t)C[i].oct;
        t->p[P_E2] = (int16_t)C[i].ovtn;
        t->p[P_E6] = (int16_t)C[i].lock;
        render(CTL, 0);
        input_on(t, (uint32_t)(60 + C[i].step), 100);
        render(4 * CTL, 0);
        for (k = 0; k < 16u; k++) {
            double ov = spec_ratio(C[i].lock ? C[i].oct : C[i].ovtn);
            double e = expect_hz(C[i].edo, C[i].oct, C[i].step) * pow(k + 1.0, log2(ov));
            double f, ct;
            if (e > 12000)
                break;                               /* above the top of the pitch table: left out */
            f = partial_hz(k, e);
            ct = 1200 * log2(f / e);
            np++;
            if (fabs(ct) > fabs(worst))
                worst = ct;
            CHECK(fabs(ct) < 0.5, "pitch: %d EDO, R %.3f, S %.3f%s, step %d, partial %u: %.3f Hz, expected %.3f "
                  "(%+.2f ct)", C[i].edo, spec_ratio(C[i].oct), ov, C[i].lock ? " LOCK" : "",
                  C[i].step, k + 1, f, e, ct);
        }
        input_off(t, (uint32_t)(60 + C[i].step));
        render(FS, 0);
    }
    printf("xen_test: pitch: %u notes, %u partials across EDOs 1..72, R and S 1.100..4.000, worst %+.3f ct\n",
           (unsigned)NELEM(C), np, worst);
}

/* the starting levels (xen_partials) against 32767 x n^-p / sum: within 0.1 dB, or 1 LSB below 64 (-54 dBFS); their
 * sum; the partial offsets; and a voice of the engine starts with exactly these levels */
static void test_levels(void)
{
    static const int16_t TV[] = {0, 7, 11, 12, 16, 20, 28, 40, 60, 80};
    uint32_t i, k;
    double worst = 0;
    for (i = 0; i < NELEM(TV); i++) {
        uint16_t lvl[XEN_NP];
        int32_t c16[XEN_NP], sum = 0;
        double p = 0.05 * TV[i], tot = 0;
        xen_partials((int32_t)i * 17 - 61, TV[i], 0, lvl, c16);          /* (S: across the range) */
        for (k = 1; k <= 16u; k++)
            tot += pow(k, -p);
        for (k = 0; k < 16u; k++) {
            double e = 32767 * pow(k + 1.0, -p) / tot, ec = log2(k + 1.0) * xen_ratio_c16((int32_t)i * 17 - 61);
            sum += lvl[k];
            if (e >= 64) {
                double db = 20 * log10(lvl[k] / e);
                if (fabs(db) > fabs(worst))
                    worst = db;
                CHECK(fabs(db) < 0.1, "levels: p %.2f partial %u: %u, expected %.1f (%+.3f dB)", p, k + 1, lvl[k], e, db);
            } else {
                CHECK(fabs(lvl[k] - e) <= 1.0, "levels: p %.2f partial %u: %u, expected %.2f", p, k + 1, lvl[k], e);
            }
            CHECK(fabs(c16[k] - ec) <= 1.0, "levels: partial %u at %d / 16 ct, expected %.2f", k + 1, (int)c16[k], ec);
        }
        CHECK(abs(sum - 32767) <= 16, "levels: p %.2f: the 16 sum to %d, not 32767", p, (int)sum);
    }
    {                                                                /* the engine's voices start at these levels */
        track_t *t = &trk[0];
        uint16_t lvl[XEN_NP];
        uint32_t v;
        host_tracks_init();
        host_preset(t, ENGI_XEN, 4);                                 /* 19 BELL: p 0.60, S 2.351 */
        t->p[P_E3] = 0;
        render(CTL, 0);
        input_on(t, 48, 100);                                        /* low, so every partial sounds */
        render(CTL, 0);
        xen_track_partials(t->p, lvl, 0);
        for (v = 0; v < NVOICE; v++)
            if (t->v[v].active) {
                xen_v_t *x = &xen_of(t)->v[v];
                CHECK(x->n == XEN_NP, "levels: %u partials sound, not 16", x->n);
                for (k = 0; k < x->n; k++)
                    CHECK(x->g[k] == (int16_t)lvl[k], "levels: the voice's partial %u at %d, xen_partials %u", k + 1,
                          x->g[k], lvl[k]);
                break;
            }
        input_off(t, 48);
        render(FS, 0);
    }
    printf("xen_test: levels: p 0..4, within %+.3f dB of n^-p, sum 1, the voices' own\n", worst);
}

/* the overtone decay: partial n's level after t seconds is e^(-(n - 1) k t) of its start, k = 12 / 127 x value */
static void test_decay(void)
{
    static const int16_t KV[] = {20, 64, 127};
    uint32_t i, k, v, nb = 100;                                      /* 100 blocks: 72.6 ms */
    double worst = 0;
    for (i = 0; i < NELEM(KV); i++) {
        track_t *t = &trk[0];
        int16_t g0[XEN_NP];
        host_tracks_init();
        host_preset(t, ENGI_XEN, 0);
        t->p[P_E3] = KV[i];
        t->p[P_E4] = 0;                                              /* every partial starts at 1/16 */
        render(CTL, 0);
        input_on(t, 48, 100);
        render(CTL, 0);
        for (v = 0; v < NVOICE; v++)
            if (t->v[v].active)
                break;
        memcpy(g0, xen_of(t)->v[v].g, sizeof g0);
        render(nb * CTL, 0);
        for (k = 0; k < XEN_NP; k++) {
            double kk = 12.0 / 127 * KV[i], e = g0[k] * exp(-(double)k * kk * nb * CTL / FS);
            int16_t g = xen_of(t)->v[v].g[k];
            if (e >= 64) {
                double db = 20 * log10(g / e);
                if (fabs(db) > fabs(worst))
                    worst = db;
                CHECK(fabs(db) < 0.1, "decay: k %.2f / s, partial %u: %d after %u blocks, expected %.1f (%+.3f dB)",
                      kk, k + 1, g, nb, e, db);
            } else {
                CHECK(fabs(g - e) <= 1.0, "decay: k %.2f / s, partial %u: %d, expected %.2f", kk, k + 1, g, e);
            }
        }
        CHECK(xen_of(t)->v[v].g[0] == g0[0], "decay: the fundamental decays");
        input_off(t, 48);
        render(FS, 0);
    }
    printf("xen_test: decay: k 1.9, 6.0, 12 / s, every partial within %+.3f dB of e^-(n-1)kt\n", worst);
}

/* ALT: the even partials at index n - alt / 50; every partial within 0.5 cent; the gaps alternate, in the order the
 * knob's side says (right: short-long from partial 1), and add up to two steps a pair, so S's stretch is kept */
static void test_alt(void)
{
    static const struct { int edo, oct, ovtn, lock, step, alt; } C[] = {
        {12, 0, 0, 0, 0, 20}, {12, 0, 0, 0, -12, -20}, {12, 0, 0, 0, 5, 45}, {12, 0, 0, 0, 0, -45}, {19, 0, 56, 0, 11, 7},
        {13, 73, 73, 0, 4, -33}, {13, 73, 0, 1, -4, 12}, {7, -9, -9, 0, 9, 1}, {72, 0, 93, 0, 20, -1}, {5, -61, -61, 0, 2, 30},
    };
    uint32_t i, k, np = 0;
    double worst = 0;
    for (i = 0; i < NELEM(C); i++) {
        track_t *t = &trk[0];
        int32_t c16[XEN_NP];
        double ov = spec_ratio(C[i].lock ? C[i].oct : C[i].ovtn), a = C[i].alt / 50.0;
        host_tracks_init();
        host_preset(t, ENGI_XEN, 0);
        dry(t);
        t->p[P_E0] = (int16_t)C[i].edo;
        t->p[P_E1] = (int16_t)C[i].oct;
        t->p[P_E2] = (int16_t)C[i].ovtn;
        t->p[P_E6] = (int16_t)C[i].lock;
        t->p[P_E5] = (int16_t)C[i].alt;
        (void)xen_track_partials(t->p, 0, c16);
        for (k = 1; k < XEN_NP; k++) {
            double m = k + 1.0 - (k % 2u ? a : 0);          /* partial k + 1's index: even ones move */
            CHECK(c16[k] > c16[k - 1], "alt %d: partial %u is not above partial %u", C[i].alt, k + 1, k);
            double e = log2(m) * xen_ratio_c16(C[i].lock ? C[i].oct : C[i].ovtn);   /* (S as the table has it) */
            CHECK(fabs(c16[k] - e) <= 1.0, "alt %d: xen_partials' partial %u at %d / 16 ct, expected %.2f", C[i].alt,
                  k + 1, (int)c16[k], e);
        }
        if (C[i].alt) {                          /* the first gap (in steps of the series) short right of 0, long left */
            double g1 = 2 - a - 1, g2 = 3 - (2 - a);
            CHECK(C[i].alt > 0 ? g1 < g2 : g1 > g2, "alt %d: the gaps are not %s", C[i].alt, C[i].alt > 0 ?
                  "short-long" : "long-short");
        }
        render(CTL, 0);
        input_on(t, (uint32_t)(60 + C[i].step), 100);
        render(4 * CTL, 0);
        for (k = 0; k < 16u; k++) {
            double m = k + 1.0 - ((k + 1u) % 2u ? 0 : a);
            double e = expect_hz(C[i].edo, C[i].oct, C[i].step) * pow(m, log2(ov)), f, ct;
            if (e > 12000)
                break;
            f = partial_hz(k, e);
            ct = 1200 * log2(f / e);
            np++;
            if (fabs(ct) > fabs(worst))
                worst = ct;
            CHECK(fabs(ct) < 0.5, "alt: %d EDO, R %.3f, S %.3f%s, ALT %d, step %d, partial %u: %.3f Hz, expected %.3f "
                  "(%+.2f ct)", C[i].edo, spec_ratio(C[i].oct), ov, C[i].lock ? " LOCK" : "", C[i].alt, C[i].step,
                  k + 1, f, e, ct);
        }
        input_off(t, (uint32_t)(60 + C[i].step));
        render(FS, 0);
    }
    {   /* ALT 0 is the plain series exactly, and xen_track_shift is ALT's move */
        int16_t p[P_COUNT] = {0};
        int32_t a[XEN_NP], b[XEN_NP], sh[XEN_NP];
        p[P_E2] = 56;
        p[P_E4] = 12;
        (void)xen_track_partials(p, 0, a);
        xen_partials(56, 12, 0, 0, b);
        CHECK(!memcmp(a, b, sizeof a), "alt 0: the partials moved");
        for (k = 0; k < XEN_NP; k++)
            CHECK(b[k] == xen_c16(XEN_LOG2N_Q16[k + 1], (uint32_t)xen_ratio_c16(56)), "alt 0: partial %u", k + 1);
        p[P_E5] = 25;
        (void)xen_track_partials(p, 0, a);
        xen_track_shift(p, sh);
        for (k = 0; k < XEN_NP; k++)
            CHECK(a[k] == b[k] + sh[k] && (k % 2u ? sh[k] < 0 : sh[k] == 0), "alt: xen_track_shift's partial %u", k + 1);
    }
    printf("xen_test: alt: %u notes, %u partials with ALT -90..+90 %%, worst %+.3f ct; gaps short-long right of 0\n",
           (unsigned)NELEM(C), np, worst);
}

/* one partial of a voice alone (the others silent), n samples of xen_render's output for SKEW value sk; *inc its phase
 * step (the phase starts at 0) */
static void skew_wave(int sk, uint32_t note, int32_t *out, uint32_t n, uint32_t *inc)
{
    track_t *t = &trk[0];
    voice_t *v = &t->v[0];
    xen_v_t *x = &xen_of(t)->v[0];
    vmod_t m;
    uint32_t i, k;
    host_tracks_init();
    host_preset(t, ENGI_XEN, 7);                     /* ORGAN 31: no decay */
    t->p[P_E3] = 0;
    t->p[P_E7] = (int16_t)sk;
    memset(v, 0, sizeof *v);
    v->note = (uint8_t)note;
    v->active = v->gate = 1;
    v->pitch16 = v->pitch_cur = 960;
    memset(x, 0, sizeof *x);
    xen_setup(t, v, x, 1);
    x->n = 1;                                        /* partial 1 only */
    x->g[0] = 16384;
    x->tx[0] = 0;
    x->norm = 16384;
    for (k = 1; k < XEN_NP; k++)
        x->g[k] = 0;
    memset(&m, 0, sizeof m);
    m.pitch16 = v->pitch16;
    m.amp0 = m.amp1 = 32767;
    *inc = pitch_inc((uint32_t)x->p16[0]);
    *inc += (uint32_t)((int32_t)(*inc >> 12) * x->fine[0]);
    for (i = 0; i + CTL <= n; i += CTL) {
        memset(out + i, 0, CTL * sizeof *out);
        xen_render(t, v, out + i, CTL, &m);
    }
    memset(v, 0, sizeof *v);                         /* (the voice free again for the tests after) */
}

/* SKEW: the up half takes (1 - s / 50) / 2 of the cycle; no DC; the other half peaks at d / (1 - d) of the taller one;
 * the make-up gain: the RMS of the plain sine (within 1 dB) up to +-60 %, then +6 dB at most, the peak never 2 x the
 * sine's; 0 is the plain sine (no skew on any partial: the fast path); the alias rule */
static void test_skew(void)
{
    static const int SK[] = {0, 5, 20, 29, 30, 45, -12, -30, -45};
    static int32_t w[1 << 15];
    uint32_t i, j, n = 1u << 15, inc;
    int32_t peak0 = 0;
    double worst = 0, rms0 = 0, mkmax = pow(10, 6 / 20.0), rworst = 0;
    for (i = 0; i < NELEM(SK); i++) {
        double d = 0.5 * (1 - SK[i] / 50.0), sum = 0, dc, duty, pos, up = 0, ss = 0, rms, mk, want;
        int32_t hi = 0, lo = 0;
        uint32_t a = 0, b = 0;
        double err = 0, ref = 0;
        skew_wave(SK[i], 60, w, n, &inc);
        for (j = 1; j < n; j++)                      /* whole cycles: first to last upward zero crossing */
            if (w[j - 1] < 0 && w[j] >= 0) {
                if (!a)
                    a = j;
                b = j;
            }
        for (j = a; j < b; j++) {
            sum += w[j];
            ss += (double)w[j] * w[j];
            up += w[j] > 0 ? 1 : w[j] < 0 ? 0 : 0.5;   /* (a sample at 0 half each side) */
            hi = w[j] > hi ? w[j] : hi;
            lo = w[j] < lo ? w[j] : lo;
        }
        dc = sum / (b - a) / (hi > -lo ? hi : -lo);
        for (j = 0; j < n; j++) {                    /* against the ideal shape at the same phase */
            double ph = (double)(uint32_t)(j * inc) / 4294967296.0, pk = hi > -lo ? hi : -lo, y;
            y = ph < d ? sin(M_PI * ph / d) : -(d / (1 - d)) * sin(M_PI * (ph - d) / (1 - d));
            if (SK[i] < 0)                           /* (the up half the long one: its level d' / (1 - d')) */
                y = ph < d ? ((1 - d) / d) * sin(M_PI * ph / d) : -sin(M_PI * (ph - d) / (1 - d));
            y *= pk;
            err += (w[j] - y) * (w[j] - y);
            ref += y * y;
        }
        err = 10 * log10(err / ref + 1e-30);
        worst = err > worst || !i ? err : worst;
        CHECK(err < -55, "skew %d: %.1f dB from the ideal shape (16-bit phases in a half)", SK[i], err);
        duty = up / (b - a);
        pos = (double)hi / -lo;
        rms = sqrt(ss / (b - a));
        if (!SK[i]) {
            peak0 = hi;
            rms0 = rms;
        }
        mk = d < 0.5 ? sqrt((1 - d) / d) : sqrt(d / (1 - d));   /* the RMS the skew takes: the cycle's power is
                                                                    * ds / (1 - ds) of the sine's, ds the short half */
        want = mk > mkmax ? 20 * log10(mkmax / mk) : 0;   /* the make-up at its cap: the rest is lost */
        CHECK(fabs(duty - d) < 0.004, "skew %d: the up half %.4f of the cycle, expected %.4f", SK[i], duty, d);
        CHECK(fabs(dc) < 0.002, "skew %d: DC %.4f of the peak", SK[i], dc);
        CHECK(fabs((hi > -lo ? hi : -lo) - peak0 * (mk < mkmax ? mk : mkmax)) <= peak0 * (mk < mkmax ? mk : mkmax) / 200,
              "skew %d: the taller half peaks at %d, the sine at %d, the make-up x %.3f", SK[i], hi > -lo ? hi : -lo, peak0,
              mk < mkmax ? mk : mkmax);
        CHECK((hi > -lo ? hi : -lo) < 2 * peak0, "skew %d: the peak %d, 2 x the sine's or more", SK[i], hi > -lo ? hi : -lo);
        CHECK(fabs(pos - (1 - d) / d) < 0.01 * ((1 - d) / d > 1 ? (1 - d) / d : 1), "skew %d: up / down peaks %.3f, "
              "expected %.3f", SK[i], pos, (1 - d) / d);
        CHECK(fabs(20 * log10(rms / rms0) - want) < 1, "skew %d: RMS %+.2f dB from the plain sine's, expected %+.2f",
              SK[i], 20 * log10(rms / rms0), want);
        if (!want && fabs(20 * log10(rms / rms0)) > rworst)
            rworst = fabs(20 * log10(rms / rms0));
        printf("xen_test: skew %+3d: up half %.4f of the cycle (%.4f), DC %+.5f, peaks %d / %d, RMS %+.2f dB, %.1f dB from "
               "the ideal\n", SK[i], duty, d, dc, hi, lo, 20 * log10(rms / rms0), err);
    }
    printf("xen_test: skew make-up: RMS within %.2f dB of the plain sine up to +-60 %%, +6 dB at most beyond\n", rworst);
    {   /* the make-up's headroom: a voice's 16 levels (any TILT) times the largest make-up stay under 2^16, so its sum
         * fits voice_amp's product (mulq15 of up to 65537) and g x a_h, sine x level fit 32 bits (xen_skew_block) */
        uint32_t tv, k, worst_sum = 0;
        for (tv = 0; tv <= XEN_TILT_MAX; tv++) {
            uint16_t lv[XEN_NP];
            uint32_t sum = 0;
            xen_partials(0, (int32_t)tv, 0, lv, 0);
            for (k = 0; k < XEN_NP; k++)
                sum += lv[k];
            worst_sum = sum > worst_sum ? sum : worst_sum;
        }
        for (k = 0; k <= XEN_ASYM_MAX; k++)
            CHECK(XEN_SKEW_AS[k] < 65536u && XEN_SKEW_AL[k] <= XEN_SKEW_AS[k], "skew make-up %u: a_h %u / %u", k,
                  XEN_SKEW_AS[k], XEN_SKEW_AL[k]);
        CHECK((uint64_t)worst_sum * XEN_SKEW_AS[XEN_ASYM_MAX] / 32768u < 65536u, "skew make-up: a voice's levels sum to %u, "
              "x %.3f over 2^16", worst_sum, XEN_SKEW_AS[XEN_ASYM_MAX] / 32768.0);
        printf("xen_test: skew make-up headroom: a voice's levels at most %u, x %.3f = %.0f (under 65536)\n", worst_sum,
               XEN_SKEW_AS[XEN_ASYM_MAX] / 32768.0, worst_sum * XEN_SKEW_AS[XEN_ASYM_MAX] / 32768.0);
    }
    {   /* SKEW 0 takes the plain sine's path on every partial; the alias rule: full skew low, less higher, none up high */
        track_t *t = &trk[0];
        xen_v_t *x;
        uint32_t k, v;
        int prev = 99;
        host_tracks_init();
        host_preset(t, ENGI_XEN, 7);
        render(CTL, 0);
        input_on(t, 36, 100);
        render(CTL, 0);
        for (v = 0; v < NVOICE && !t->v[v].active; v++)
            ;
        x = &xen_of(t)->v[v];
        for (k = 0; k < x->n; k++)
            CHECK(x->sk[k] == 0, "skew 0: partial %u skewed", k + 1);
        t->p[P_E7] = 45;
        render(CTL, 0);
        for (k = 0; k < x->n; k++) {
            double f = 261.6255653 * pow(2.0, (36 - 60) / 31.0) * (k + 1);   /* ORGAN 31: 31 EDO, harmonic */
            double lim = 50 * (1 - 12 * f / FS);
            lim = lim < 0 ? 0 : lim > 45 ? 45 : lim;
            CHECK(x->sk[k] <= prev && fabs(x->sk[k] - lim) <= 1.5, "skew alias rule: partial %u at %.0f Hz skewed %d, "
                  "expected %.1f", k + 1, f, x->sk[k], lim);
            prev = x->sk[k];
        }
        t->p[P_E7] = -30;
        render(CTL, 0);
        CHECK(x->sk[0] == -30, "skew: left of 0 (%d)", x->sk[0]);
        input_off(t, 36);
        render(FS, 0);
    }
}

/* xen_sine (the slope from XEN_SINE_D) is sine_i exactly: the table against SINE, then every 2^12th phase and their
 * neighbours (each table point, the interpolation's ends) */
static void test_sine(void)
{
    uint32_t i, bad = 0;
    for (i = 0; i < 1024u; i++)
        bad += XEN_SINE_D[i] != SINE[(i + 1u) & 1023u] - SINE[i];
    CHECK(!bad, "sine: %u of XEN_SINE_D's 1024 slopes differ from SINE's (tools/gen_xen_tables.py)", bad);
    for (i = 0; i < (1u << 20); i++) {
        uint32_t ph = i << 12;
        bad += xen_sine(ph) != sine_i(ph) || xen_sine(ph + 4095u) != sine_i(ph + 4095u) ||
               xen_sine(ph * 2654435761u) != sine_i(ph * 2654435761u);
    }
    CHECK(!bad, "sine: xen_sine differs from sine_i at %u phases", bad);
    printf("xen_test: sine: xen_sine = sine_i at 3 x 2^20 phases, XEN_SINE_D = SINE's slopes\n");
}

static void test_keys(void)
{
    track_t *t = &trk[0];
    int32_t o = song.octave;
    host_tracks_init();
    host_preset(t, ENGI_XEN, 0);
    t->p[P_E0] = 19;
    t->p[P_ROOT] = 0;
    song.octave = 0;
    CHECK(xen_keys(t, 0) == 60 && xen_keys(t, 5) == 65, "keys: one step a key from 60");
    song.octave = 1;
    CHECK(xen_keys(t, 0) == 79, "keys: OCT UP moves one period (19 steps): %d", (int)xen_keys(t, 0));
    song.octave = -1;
    CHECK(xen_keys(t, 3) == 44, "keys: OCT DOWN: %d", (int)xen_keys(t, 3));
    song.octave = o;
    printf("xen_test: keys ok\n");
}

static void test_dice(void)
{
    track_t *t = &trk[0];
    int16_t before[8];
    uint32_t r, k, changed = 0;
    host_tracks_init();
    host_preset(t, ENGI_XEN, 0);
    for (r = 0; r < 200; r++) {
        memcpy(before, &t->p[P_E0], sizeof before);
        xen_dice_req[0] = (int16_t)((r % 3u) ? 1 : -1);
        render(CTL, 0);
        CHECK(xen_dice_req[0] == 0, "dice: DICE springs back to 0");
        for (k = 0; k < 8u; k++) {
            const param_desc_t *d = &ENG_XEN.edit[k];
            CHECK(t->p[P_E0 + k] >= d->min && t->p[P_E0 + k] <= d->max, "dice: %s %d out of %d..%d", d->label,
                  t->p[P_E0 + k], d->min, d->max);
        }
        changed += memcmp(before, &t->p[P_E0], sizeof before) != 0;
    }
    CHECK(changed > 190, "dice: only %u of 200 detents changed the sound", changed);
    {   /* ROLL: ALT about one roll in four, SKEW one in five and within +-24 %; the factory sound plain until then */
        uint32_t alt = 0, skew = 0, rolls = 400;
        for (r = 0; r < rolls; r++) {
            xen_dice_req[0] = 1;
            render(CTL, 0);
            alt += t->p[P_E5] != 0;
            skew += t->p[P_E7] != 0;
            CHECK(abs(t->p[P_E5]) <= 20 && abs(t->p[P_E7]) <= 12, "dice: ROLL made ALT %d, SKEW %d", t->p[P_E5],
                  t->p[P_E7]);
        }
        CHECK(alt * 100u >= rolls * 18u && alt * 100u <= rolls * 32u && skew * 100u >= rolls * 13u &&
              skew * 100u <= rolls * 27u, "dice: ALT in %u, SKEW in %u of %u rolls", alt, skew, rolls);
        printf("xen_test: dice: 200 detents, %u changed the sound, all in range; ALT in %u, SKEW in %u of %u rolls\n",
               changed, alt, skew, rolls);
    }
}

/* DICE leaves LOCK as the user set it (it used to turn it on in four rolls of ten, and KNOB 3 then did nothing heard);
 * a ROLL makes S = R itself in about four of ten instead, and a NUDGE keeps such a matched timbre matched */
static void test_dice_lock(void)
{
    track_t *t = &trk[0];
    uint32_t seed, matched = 0, rolls = 0;
    host_tracks_init();
    host_preset(t, ENGI_XEN, 0);
    for (seed = 1; seed <= 1000u; seed++) {
        int16_t lock = (int16_t)(seed & 1u);
        t->p[P_E6] = lock;
        xen_of(t)->rng = seed * 2654435761u;
        xen_dice_req[0] = 1;                                         /* ROLL */
        render(CTL, 0);
        CHECK(t->p[P_E6] == lock, "dice lock: ROLL (seed %u) changed LOCK %d -> %d", seed, lock, t->p[P_E6]);
        matched += t->p[P_E2] == t->p[P_E1];
        rolls++;
        if (t->p[P_E2] == t->p[P_E1]) {
            xen_dice_req[0] = -1;                                    /* NUDGE: still matched, LOCK as it was */
            render(CTL, 0);
            CHECK(t->p[P_E2] == t->p[P_E1] && t->p[P_E6] == lock, "dice lock: NUDGE (seed %u) unmatched S or "
                  "changed LOCK", seed);
        } else {
            xen_dice_req[0] = -1;
            render(CTL, 0);
            CHECK(t->p[P_E6] == lock, "dice lock: NUDGE (seed %u) changed LOCK", seed);
        }
    }
    CHECK(matched * 100u >= rolls * 35u && matched * 100u <= rolls * 47u, "dice lock: %u of %u rolls S = R, not ~40 %%",
          matched, rolls);
    printf("xen_test: dice lock: %u rolls, LOCK never changed, %u (%u %%) S = R\n", rolls, matched,
           matched * 100u / rolls);
#if FELUCCA_XENOSYNTH
    {   /* KNOB 3 / a CC on S with LOCK on (eng_xen.c xen_lock_release): S from R's value, LOCK off, the same sound */
        int32_t a[XEN_NP], b[XEN_NP];
        t->p[P_E1] = 17;
        t->p[P_E2] = 56;
        t->p[P_E6] = 1;
        (void)xen_track_partials(t->p, 0, a);
        CHECK(!xen_lock_release(t, P_E1) && t->p[P_E6] == 1, "lock release: R must leave LOCK on");
        CHECK(xen_lock_release(t, P_E2) && t->p[P_E6] == 0 && t->p[P_E2] == 17, "lock release: S = R's 17, LOCK off");
        (void)xen_track_partials(t->p, 0, b);
        CHECK(!memcmp(a, b, sizeof a), "lock release: the partials changed");
        CHECK(!xen_lock_release(t, P_E2), "lock release: twice");
        printf("xen_test: lock release: S from R, LOCK off, the partials as they were\n");
    }
#endif
}

static void test_text(void)
{
    static const struct { int k, v; const char *val, *unit; } T[] = {
        {1, 0, "2.000", ""}, {1, 73, "3.000", ""}, {1, 93, "4.000", ""}, {1, -61, "1.100", ""}, {1, 1, "2.006", ""},
        {2, 0, "HARM", ""}, {2, 8, "2.047", ""}, {2, -9, "1.949", ""}, {2, 56, "2.351", ""},
        {0, 12, "12", "EDO"}, {0, 72, "72", "EDO"}, {3, 20, "16", "%"}, {3, 0, "0", "%"}, {3, 127, "100", "%"},
        {4, 20, "1.00", ""}, {4, 80, "4.00", ""}, {5, 0, "0", "%"}, {5, 20, "+40", "%"}, {5, -45, "-90", "%"},
        {7, 45, "+90", "%"}, {7, -1, "-2", "%"}, {7, 1, "+2", "%"},
    };
    uint32_t i;
    for (i = 0; i < NELEM(T); i++) {
        char v[16];
        const char *u = 0;
        param_format(&ENG_XEN.edit[T[i].k], T[i].v, v, &u);
        CHECK(!strcmp(v, T[i].val) && !strcmp(u, T[i].unit), "text: %s %d shows \"%s\" \"%s\", not \"%s\" \"%s\"",
              ENG_XEN.edit[T[i].k].label, T[i].v, v, u, T[i].val, T[i].unit);
        CHECK(strlen(v) <= 5, "text: %s is longer than a card's 5", v);
    }
    printf("xen_test: text ok (2.000, HARM, 12 EDO, 16 %%, ALT / SKEW +40 %%)\n");
}

/* -------------------------------------------------------------- WAV --- */
static void wav(const char *path, const int32_t *s, uint32_t frames)
{
    FILE *f = fopen(path, "wb");
    uint32_t i, n = frames * 4u, v;
    if (!f)
        return;
#define W4(x) (v = (x), fputc(v & 255, f), fputc(v >> 8 & 255, f), fputc(v >> 16 & 255, f), fputc(v >> 24, f))
#define W2(x) (v = (x), fputc(v & 255, f), fputc(v >> 8 & 255, f))
    fwrite("RIFF", 1, 4, f); W4(36 + n); fwrite("WAVEfmt ", 1, 8, f);
    W4(16); W2(1); W2(2); W4(FS); W4(FS * 4); W2(4); W2(16); fwrite("data", 1, 4, f); W4(n);
    for (i = 0; i < 2 * frames; i++) {
        int32_t x = clamp(s[i], -32768, 32767);
        W2((uint32_t)(uint16_t)(int16_t)x);
    }
    fclose(f);
}

/* the factory presets, then three with ALT and SKEW on (not in tests/golden.txt: the factory sounds are plain) */
static void render_presets(const char *dir)
{
    static const struct { uint32_t preset; int16_t alt, skew; const char *name; } V[] = {
        {0, 20, 0, "HARMONIC 12 ALT +40"}, {0, 0, 20, "HARMONIC 12 SKEW +40"}, {4, -15, -10, "19 BELL ALT -30 SKEW -20"},
    };
    uint32_t pi;
    mkdir(dir, 0755);
    for (pi = 0; pi < ENG_XEN.npresets + NELEM(V); pi++) {
        track_t *t = &trk[0];
        uint32_t pos = 0, s, edo, stride, M3, P5, m3, c, i, var = pi >= ENG_XEN.npresets;
        const char *title = var ? V[pi - ENG_XEN.npresets].name : ENG_XEN.presets[pi].name;
        char path[256], name[32];
        int32_t peak = 0;
        host_tracks_init();
        host_preset(t, ENGI_XEN, var ? V[pi - ENG_XEN.npresets].preset : pi);
        if (var) {
            t->p[P_E5] = V[pi - ENG_XEN.npresets].alt;
            t->p[P_E7] = V[pi - ENG_XEN.npresets].skew;
        }
        edo = (uint32_t)t->p[P_E0];
        stride = (edo + 15u) / 16u;
        for (s = 0; s <= edo && pos < FS * 4u; s += stride) {
            input_on(t, 60 + s, 100);
            pos += render(FS * 16u / 100u, buf + 2 * pos);
            input_off(t, 60 + s);
            pos += render(FS * 2u / 100u, buf + 2 * pos);
        }
        /* chords from this timbre's partials: 4:5:6 and 10:12:15, as steps of the tuning */
        {
            double per = spec_ratio(t->p[P_E1]), ov = t->p[P_E6] ? per : spec_ratio(t->p[P_E2]);
            double st = log2(ov);
            M3 = (uint32_t)lround(edo * log(pow(1.25, st)) / log(per));
            m3 = (uint32_t)lround(edo * log(pow(1.2, st)) / log(per));
            P5 = (uint32_t)lround(edo * log(pow(1.5, st)) / log(per));
        }
        for (c = 0; c < 2u; c++) {
            uint32_t ch[3] = {60, 60 + (c ? m3 : M3), 60 + P5};
            for (i = 0; i < 3u; i++)
                input_on(t, ch[i], 95);
            pos += render(FS * 14u / 10u, buf + 2 * pos);
            for (i = 0; i < 3u; i++)
                input_off(t, ch[i]);
            pos += render(FS * 6u / 10u, buf + 2 * pos);
        }
        pos += render(FS, buf + 2 * pos);
        for (i = 0; i < 2 * pos; i++)
            peak = abs(buf[i]) > peak ? abs(buf[i]) : peak;
        CHECK(peak > 1000 && peak < 32000, "render %s: peak %d", title, peak);
        snprintf(name, sizeof name, "%s", title);
        for (i = 0; name[i]; i++)
            if (name[i] == ' ' || name[i] == '.' || name[i] == '+')
                name[i] = name[i] == '+' ? 'p' : '_';
        snprintf(path, sizeof path, "%s/xen_%u_%s.wav", dir, pi + 1u, name);
        wav(path, buf, pos);
        printf("xen_test: render %-14s chords 0-%u-%u / 0-%u-%u, peak %5d -> %s\n", title, M3, P5, m3, P5, peak, path);
    }
}

int main(int argc, char **argv)
{
    test_mapping();
    test_ranges();
    test_pitch();
    test_levels();
    test_decay();
    test_alt();
    test_sine();
    test_skew();
    test_keys();
    test_dice();
    test_dice_lock();
    test_text();
    render_presets(argc > 1 ? argv[1] : "build/xen_demo");
    printf("xen_test: %s (%d failures)\n", fails ? "FAILED" : "ok", fails);
    return fails != 0;
}
