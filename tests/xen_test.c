/* SPDX-License-Identifier: GPL-3.0-only */
/* XEN engine (firmware/src/eng_xen.c) on the host, through the real voice / mix path (hostsim.c):
 *   pitch   every partial of notes across EDOs, periods, OVTN and LOCK, from its phase over a block, against
 *           C4 x OCT ^ (steps / EDO) x n ^ log2(OVTN), within 0.5 cent
 *   keys    one key one step, OCT UP / DOWN one period
 *   dice    RANDOM and MUTATE change the values within their ranges and spring back to 0
 *   ratio   the OCT / OVTN display (2.000, 3.000)
 *   renders every factory preset: a run over one period, two chords; WAVs in the folder given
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

static double expect_hz(int edo, int oct_v, int steps)
{
    return 261.6255653 * pow(xen_ratio_milli(oct_v) / 1000.0, (double)steps / edo);
}

/* notes across EDOs and periods, partials 1..PARTS across OVTN values (and LOCK), within 0.5 cent */
static void test_pitch(void)
{
    static const struct { int edo, oct, ovtn, lock, step; } C[] = {
        {12, 0, 0, 0, 0}, {12, 0, 0, 0, 7}, {12, 0, 10, 0, -12}, {19, 0, 52, 0, 11}, {31, 0, -20, 0, 18},
        {10, 41, 0, 1, 6}, {13, 80, 0, 1, 13}, {13, 80, 0, 1, -4}, {5, 0, 55, 0, 3}, {7, -10, 0, 1, 9},
        {53, 0, 0, 0, 31}, {72, 0, 127, 0, 42}, {22, 20, -64, 0, 22}, {17, -50, 90, 0, 5}, {1, 127, 0, 1, 1},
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
        t->p[P_E5] = 16;
        render(CTL, 0);
        input_on(t, (uint32_t)(60 + C[i].step), 100);
        render(4 * CTL, 0);
        for (k = 0; k < 16u; k++) {
            double ov = C[i].lock ? xen_ratio_milli(C[i].oct) : xen_ratio_milli(C[i].ovtn);
            double e = expect_hz(C[i].edo, C[i].oct, C[i].step) * pow(k + 1.0, log2(ov / 1000.0));
            double f, ct;
            if (e > 12000)
                break;                               /* above the top of the pitch table: left out */
            f = partial_hz(k, e);
            ct = 1200 * log2(f / e);
            np++;
            if (fabs(ct) > fabs(worst))
                worst = ct;
            CHECK(fabs(ct) < 0.5, "pitch: %d EDO, OCT %.3f, OVTN %.3f%s, step %d, partial %u: %.3f Hz, expected %.3f "
                  "(%+.2f ct)", C[i].edo, xen_ratio_milli(C[i].oct) / 1000.0, ov / 1000.0, C[i].lock ? " LOCK" : "",
                  C[i].step, k + 1, f, e, ct);
        }
        input_off(t, (uint32_t)(60 + C[i].step));
        render(FS, 0);
    }
    printf("xen_test: pitch: %u notes, %u partials across EDOs, periods and OVTN, worst %+.3f ct\n",
           (unsigned)NELEM(C), np, worst);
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
    int16_t before[7];
    uint32_t r, k, changed = 0;
    host_tracks_init();
    host_preset(t, ENGI_XEN, 0);
    for (r = 0; r < 200; r++) {
        memcpy(before, &t->p[P_E0], sizeof before);
        t->p[P_E7] = (r % 3u) ? 1 : -1;
        render(CTL, 0);
        CHECK(t->p[P_E7] == 0, "dice: DICE springs back to 0");
        for (k = 0; k < 7u; k++) {
            const param_desc_t *d = &ENG_XEN.edit[k];
            CHECK(t->p[P_E0 + k] >= d->min && t->p[P_E0 + k] <= d->max, "dice: %s %d out of %d..%d", d->label,
                  t->p[P_E0 + k], d->min, d->max);
        }
        changed += memcmp(before, &t->p[P_E0], sizeof before) != 0;
    }
    CHECK(changed > 190, "dice: only %u of 200 detents changed the sound", changed);
    printf("xen_test: dice: 200 detents, %u changed the sound, all in range\n", changed);
}

static void test_ratio_text(void)
{
    char v[16];
    const char *u = 0;
    param_format(&ENG_XEN.edit[1], 0, v, &u);
    CHECK(!strcmp(v, "2.000"), "ratio: OCT 0 shows %s", v);
    param_format(&ENG_XEN.edit[1], 80, v, &u);
    CHECK(!strcmp(v, "3.000"), "ratio: OCT 80 shows %s", v);
    param_format(&ENG_XEN.edit[2], -64, v, &u);
    printf("xen_test: ratio text ok (OVTN -64 shows %s)\n", v);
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

static void render_presets(const char *dir)
{
    uint32_t pi;
    mkdir(dir, 0755);
    for (pi = 0; pi < ENG_XEN.npresets; pi++) {
        track_t *t = &trk[0];
        uint32_t pos = 0, s, edo, stride, M3, P5, m3, c, i;
        char path[256], name[32];
        int32_t peak = 0;
        host_tracks_init();
        host_preset(t, ENGI_XEN, pi);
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
            double per = xen_ratio_milli(t->p[P_E1]) / 1000.0, ov = t->p[P_E6] ? per : xen_ratio_milli(t->p[P_E2]) / 1000.0;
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
        CHECK(peak > 1000 && peak < 32000, "render %s: peak %d", ENG_XEN.presets[pi].name, peak);
        snprintf(name, sizeof name, "%s", ENG_XEN.presets[pi].name);
        for (i = 0; name[i]; i++)
            if (name[i] == ' ' || name[i] == '.')
                name[i] = '_';
        snprintf(path, sizeof path, "%s/xen_%u_%s.wav", dir, pi + 1u, name);
        wav(path, buf, pos);
        printf("xen_test: render %-14s chords 0-%u-%u / 0-%u-%u, peak %5d -> %s\n", ENG_XEN.presets[pi].name, M3, P5,
               m3, P5, peak, path);
    }
}

int main(int argc, char **argv)
{
    test_pitch();
    test_keys();
    test_dice();
    test_ratio_text();
    render_presets(argc > 1 ? argv[1] : "build/xen_demo");
    printf("xen_test: %s (%d failures)\n", fails ? "FAILED" : "ok", fails);
    return fails != 0;
}
