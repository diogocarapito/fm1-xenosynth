/* SPDX-License-Identifier: GPL-3.0-only */
/* FM-1 Xenosynth's ratio labels (docs/XEN.md, "HOME views"): HOME's DISSONANCE graph (ui_xen_graph.c), SPECTRUM and
 * SPECTROGRAM (ui_xen_spec.c) mark each note held on the selected XEN track with a bar at its fundamental and, at the
 * bar's top, the note's frequency ratio to the LOWEST held note's fundamental ("1", "1.26", "1.5"), so the three views
 * agree and an interval reads as a number.
 *   the notes     up to XN_NOTES held, in the order they started (xn_update): a chord's notes start together, lowest
 *                 first; a released note's place goes and the others close up
 *   the stairs    note i's label on row i (XN_LP px each from the panel's top): each newer note a step lower, one
 *                 label a row, so labels never meet
 *   the side      right of its bar, its ink a free pixel from it; left when the right runs past the plot or is in the
 *                 way of another bar or tick (XN_GAP px) and the left is not; the label clears the plot under it
 * Included by ui_xen_graph.c (after xg_held). Integer only, as the rest of the UI. */

/* the palette in use is the built-in XENO (gfx.c UI_XENO_INDEX; not CUSTOM): the XEN views take their colours from
 * its ramp, purple pink blue turquoise (UI_XENO_RAMP), where Felucca's palettes have THEME and ACCENT */
static int xn_xeno(void) { return palette_cur() == UI_XENO_INDEX; }

#define XN_NOTES 4                                       /* held notes labelled (rows 0 .. 3: the panel's y 0 .. 43) */
#define XN_LP 11                                         /* a row: the figures' 10 rows of ink and a free one */
#define XN_GAP 2                                         /* px kept clear between a label's box and other bars */

static struct {
    uint8_t n, note[XN_NOTES];                           /* the notes, in the order they started */
    uint8_t low;                                         /* .. the lowest's index */
} xn;

/* the notes held on the selected track (xg_held) kept in the order they started: those still held keep their places,
 * the ones new since the last call come after them, lowest first */
static void xn_update(void)
{
    uint8_t nt[XG_KEYS], keep[XN_NOTES];
    uint32_t n = xg_held(nt), i, j, k = 0;
    for (i = 0; i < xn.n; i++)
        for (j = 0; j < n; j++)
            if (nt[j] == xn.note[i]) {
                keep[k++] = xn.note[i];
                break;
            }
    for (j = 0; j < n && k < XN_NOTES; j++) {
        for (i = 0; i < k && keep[i] != nt[j]; i++)
            ;
        if (i == k)
            keep[k++] = nt[j];
    }
    xn.n = (uint8_t)k;
    xn.low = 0;
    for (i = 0; i < k; i++) {
        xn.note[i] = keep[i];
        if (keep[i] < keep[xn.low])
            xn.low = (uint8_t)i;
    }
}

/* the notes, updated, as a signature (with the tuning: what the ratios read) */
static uint32_t xn_sig(const int16_t *p)
{
    uint32_t h = 0x584E4F54u, i;
    xn_update();
    for (i = 0; i < xn.n; i++)
        h = (h ^ (xn.note[i] + 1u)) * 16777619u;
    return (h ^ ((uint32_t)p[P_E0] | (uint32_t)(p[P_E1] & 0xFF) << 8)) * 16777619u;
}

/* note i above the lowest held note, in 1/16 cent (per: the period, edo: its steps, as xen_setup tunes the keys) */
static int32_t xn_rel_c16(uint32_t i, int32_t per, int32_t edo)
{
    return (xn.note[i] - xn.note[xn.low]) * per / edo;
}

/* 10000 x 2 ^ (c16 / 19200) (c16 >= 0: 1/16 cent), rounded down (so that the text rounds once, from the exact value):
 * a ratio from its cents, through the dissonance curve's exp2 table (xen_diss.c XD_EXP2, Q23, within 1e-6), the
 * octaves in Q16 and what Q16 leaves (rem / 150 of a unit) as a factor 1 + rem ln 2 / 9830400 */
static uint32_t xn_ratio_e4(int32_t c16)
{
    uint32_t c = (uint32_t)(c16 < 0 ? 0 : c16), oct = c * 512u / 150u, i = oct >> 16, rem = c * 512u % 150u;
    uint64_t e5;
    if (i > 13u)
        return 99990000u;
    e5 = ((uint64_t)xd_exp2_frac(oct & 0xFFFFu) * 100000u) >> (23u - i);
    return (uint32_t)((e5 + e5 * rem / 14182344u) / 10u);
}

/* a ratio x 10000 as the labels show it: three significant figures, trailing zeros dropped ("1", "1.26", "1.5",
 * "10.2", "24", "131"); at most 4 characters */
static void xn_ratio_text(char *b, uint32_t e4)
{
    uint32_t v, d, n;
    if (e4 < 99950u) {
        v = (e4 + 50u) / 100u;                           /* hundredths */
        d = 2;
    } else if (e4 < 999500u) {
        v = (e4 + 500u) / 1000u;                         /* tenths */
        d = 1;
    } else {
        v = (e4 + 5000u) / 10000u;
        d = 0;
    }
    if (v > 9999u)
        v = 9999u;
    while (d && v % 10u == 0u) {
        v /= 10u;
        d--;
    }
    if (d) {
        uint32_t p = d == 2u ? 100u : 10u;
        fmt_int(b, (int32_t)(v / p));
        n = str_len(b);
        b[n++] = '.';
        if (d == 2u && v % 100u < 10u)
            b[n++] = '0';
        fmt_int(b + n, (int32_t)(v % p));
    } else {
        fmt_int(b, (int32_t)v);
    }
}

/* a label: its bar's x, its row, its text; xn_side puts it beside the bar (pen; box x0 .. x1: the ink and a free
 * pixel round it) */
typedef struct {
    int16_t bar, pen, x0, x1;
    uint8_t row;
    char t[6];
} xn_label_t;

/* is any of the nob bars or ticks ob[] within XN_GAP px of x0 .. x1 (exclusive)? */
static int xn_hits(int32_t x0, int32_t x1, const int16_t *ob, uint32_t nob)
{
    uint32_t i;
    for (i = 0; i < nob; i++)
        if (ob[i] >= x0 - XN_GAP && ob[i] < x1 + XN_GAP)
            return 1;
    return 0;
}
/* l's side: right of its bar, unless that runs past xmax (exclusive) or meets one of ob[] (the other bars and ticks
 * across its row) and the left does neither; left when the right runs past xmax */
static void xn_side(xn_label_t *l, int32_t xmin, int32_t xmax, const int16_t *ob, uint32_t nob)
{
    int32_t b[4], side;
    text_ink(&AF_S, l->t, b);
    for (side = 0; side < 3; side++) {                   /* right, left, then right (left at the edge) anyway */
        int s = side == 1 || (side == 2 && l->bar + 2 + (b[2] - b[0]) + 1 > xmax);
        int32_t pen = s ? l->bar - 1 - b[2] : l->bar + 2 - b[0], x0 = pen + b[0] - 1, x1 = pen + b[2] + 1;
        if (side == 2 || (x0 >= xmin && x1 <= xmax && !xn_hits(x0, x1, ob, nob))) {
            l->pen = (int16_t)pen;
            l->x0 = (int16_t)x0;
            l->x1 = (int16_t)x1;
            return;
        }
    }
}

/* l drawn on the panel's canvas: the plot under it cleared (XN_GAP px more on the side away from its bar: a peak dot
 * or a pixel of the curve next to a figure would read as a minus), then the text in c (GREY's texts blend on the red
 * channel alone, where its blue ACCENT is dark: TEXT there) */
static void xn_draw(const xn_label_t *l, uint16_t c)
{
    int32_t ly = l->row * XN_LP, left = l->pen < l->bar;
    cv_rect(l->x0 - left * XN_GAP, ly, l->x1 - l->x0 + XN_GAP, XN_LP, cv_bg);
    cv_text_on(l->pen, ly + 1 - AF_S_CAP_Y, &AF_S, l->t, ux.mono ? T_TEXT : c, cv_bg);
}
