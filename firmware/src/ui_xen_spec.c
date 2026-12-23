/* SPDX-License-Identifier: GPL-3.0-only */
/* FM-1 Xenosynth's HOME SPECTRUM and SPECTROGRAM (docs/XEN.md, "HOME views"): two of the views HOME steps through
 * on HOME (ui_xen.c xen_view_next), drawn in the graph's panel from the scope's signal (fx.c xs_cap: the same audio as
 * the scope, at the full rate, captured only while one of them shows). xen_spec.c analyses it every other UI frame
 * (the scope's pace); this file draws what it keeps.
 *   the axis      30 Hz .. 16 kHz on a log scale across the 224 columns (x 8 .. 231, the dissonance graph's), faint
 *                 lines at 100 Hz, 1 kHz and 10 kHz, named under the graph (not in MENU > LARGE's strip)
 *   SPECTRUM      60 dB from the bottom to the top, which follows the level in 6 dB steps (xen_spec.c xs_range; no
 *                 numbers, as the scope's auto-scale): the levels as a filled curve (a faint theme fill, the edge as
 *                 the scope's trace), fast up, slow down, the peaks held a second as dots (TEXT). On a XEN track with
 *                 keys held: a bar at the top at each of the held notes' 16 partials, where xen_setup puts them
 *                 (C4 R ^ ((note - 60) / EDO) n ^ log2(S)), so the stretched partials line up with the peaks, and on
 *                 the bars the partials' ratios to the lowest held note (below, "the ratio bars")
 *   SPECTROGRAM   the history as a waterfall, the newest row at the top, a row every 4 UI frames (~60 ms, 47 rows:
 *                 ~3 s): 16 levels 4 dB apart on a ramp of the palette's colours (SURF, DIM, THEME, ACCENT)
 * Each view is redrawn only when what it shows moved (a level, a peak, a row, the marks). Integer only. */

#define XV_X0 8                                          /* column 0 (XS_W columns: x 8 .. 231) */
#define XV_ROW_EVERY 2u                                  /* analyses a SPECTROGRAM row */
#define XV_GAP 8u                                        /* frames without an analysis: the views start again */

static struct {
    uint32_t half, last, n;
    uint8_t started;
} xv;

/* HOME shows the SPECTRUM or the SPECTROGRAM */
static int xv_on(void) { return ui.home && !home_tracks() && xen_view_cur() >= XV_SPEC; }

/* the layout of the panel or of MENU > LARGE's strip (h: the canvas height): the plot's top and bottom rows, the
 * labels' line (0: none) */
typedef struct { int32_t top, bot, text; } xv_lay_t;
static void xv_layout(xv_lay_t *L, int32_t h)
{
    if (h >= H_GRAPH) {
        L->top = 6;
        L->bot = 99;                                     /* (47 SPECTROGRAM rows of 2 px: 6 .. 99) */
        L->text = 105;                                   /* (as the dissonance graph's count line) */
    } else {
        L->top = 3;
        L->bot = h - 4;
        L->text = 0;
    }
}

/* The ratio bars (SPECTRUM on a XEN track, keys held): up to XV_NOTES held notes in the order they started, each a
 * row lower than the one before (a staircase: row 0 the first note's, at the panel's top). Every note has a bar at each
 * of its 16 partials, from its row down; a bar's label, the partial's frequency over the LOWEST held note's fundamental
 * (so partials of different notes that coincide show the same number: the instrument's point), sits at the bar's top,
 * right of it, or left when the right has no room, or a row lower (up to XV_STAIRS rows: the bar runs down to it).
 * Placed once whenever the notes or the timbre change (xv_place), the lower partials first; a label that fits nowhere
 * leaves its bar a short tick. Labels never overlap each other, a bar or a tick, and stay in the plot's top 40 %. */
#define XV_NOTES 3                                       /* held notes shown (a 4th: too few labels, too many ticks) */
#define XV_LROWS 4                                       /* label rows, XV_LP px each from the panel's top: y 0 .. 43 */
#define XV_LP 11                                         /* a row: the figures' 10 rows of ink and a free one */
#define XV_STAIRS 3                                      /* rows a label may take: its note's, then two steps down */
#define XV_TICK 5                                        /* an unlabelled bar */
#define XV_NONE 0xFFu                                    /* (row: no label) */
typedef struct {
    int16_t bar, pen;                                    /* the bar's x (< 0: off the axis), the label's pen x */
    int16_t x0, x1;                                      /* .. its box: the ink and a free pixel round it */
    uint8_t row;                                         /* the label's row (XV_NONE: none) */
    char t[5];                                           /* "1", "2.35", "10.2", "24" */
} xv_mark_t;
static struct {
    uint32_t key;                                        /* what the marks were placed for (xv_notes_sig) */
    uint8_t n, note[XV_NOTES];                           /* the notes shown, in the order they started */
    uint8_t low;                                         /* .. the lowest's index */
    xv_mark_t m[XV_NOTES][XEN_NP];
} xvl __attribute__((section(".pool")));

/* the notes held on the selected track (ui_xen_graph.c xg_held) kept in the order they started: those still held keep
 * their places, the ones new since the last frame come after them (lowest first: a chord's notes start together) */
static void xv_held_update(void)
{
    uint8_t nt[XG_KEYS], keep[XV_NOTES];
    uint32_t n = xg_held(nt), i, j, k = 0;
    for (i = 0; i < xvl.n; i++)
        for (j = 0; j < n; j++)
            if (nt[j] == xvl.note[i]) {
                keep[k++] = xvl.note[i];
                break;
            }
    for (j = 0; j < n && k < XV_NOTES; j++) {
        for (i = 0; i < k && keep[i] != nt[j]; i++)
            ;
        if (i == k)
            keep[k++] = nt[j];
    }
    xvl.n = (uint8_t)k;
    xvl.low = 0;
    for (i = 0; i < k; i++) {
        xvl.note[i] = keep[i];
        if (keep[i] < keep[xvl.low])
            xvl.low = (uint8_t)i;
    }
}

/* 10000 x 2 ^ (c16 / 19200) (c16 >= 0: 1/16 cent), rounded down (so that the text rounds once, from the exact value):
 * a ratio from its cents, through the dissonance curve's exp2 table (xen_diss.c XD_EXP2, Q23) */
static uint32_t xv_ratio_e4(int32_t c16)
{
    uint32_t oct = (uint32_t)(c16 < 0 ? 0 : c16) * 512u / 150u, i = oct >> 16;   /* octaves, Q16 */
    if (i > 13u)
        return 99990000u;
    return (uint32_t)(((uint64_t)xd_exp2_frac(oct & 0xFFFFu) * 10000u) >> (23u - i));
}

/* a ratio x 10000 as the bars show it: three significant figures, trailing zeros dropped ("1", "2.35", "1.5", "10.2",
 * "24", "131"); at most 4 characters */
static void xv_ratio_text(char *b, uint32_t e4)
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

/* a label whose ink is b[0] .. b[2] (text_ink) right of its bar (side 0) or left (1): its pen, its box (the ink and a
 * free pixel round it, so a free pixel between the bar and the ink) */
static void xv_side(int32_t bar, const int32_t *b, int side, int32_t *x0, int32_t *x1, int32_t *pen)
{
    *pen = side ? bar - 1 - b[2] : bar + 2 - b[0];
    *x0 = *pen + b[0] - 1;
    *x1 = *pen + b[2] + 1;
}
static void xv_box(const xv_mark_t *m, int side, int32_t *x0, int32_t *x1, int32_t *pen)
{
    int32_t b[4];
    text_ink(&AF_S, m->t, b);
    xv_side(m->bar, b, side, x0, x1, pen);
}

/* may mark (i, k)'s label take row r, box x0 .. x1 (exclusive)? Inside the plot's width; no other label, bar or tick
 * within XV_LGAP px of the box (so a label sits clearly nearer its own bar, a free pixel away, than any other: 3 free
 * pixels at least). strict: nor over the bar of a partial still to be placed (order: xv_place's) that could step down
 * to r (a label there would block it). (Whether the bar itself can run down to r: xv_place.) Marks not placed yet
 * have no label (row XV_NONE) */
#define XV_LGAP 2
static int xv_fits(uint32_t i, uint32_t k, uint32_t r, int32_t x0, int32_t x1, uint32_t order, int strict)
{
    uint32_t j, q;
    if (x0 < XV_X0 || x1 > XV_X0 + XS_W)
        return 0;
    x0 -= XV_LGAP;
    x1 += XV_LGAP;
    for (j = 0; j < xvl.n; j++)
        for (q = 0; q < XEN_NP; q++) {
            const xv_mark_t *o = &xvl.m[j][q];
            if (o->bar >= x0 && o->bar < x1 && (j != i || q != k)) {   /* (off the axis: bar < 0) */
                if (r >= j && r <= (o->row != XV_NONE ? o->row : j))
                    return 0;                            /* its bar (or tick) in the box */
                if (strict && q * XV_NOTES + j > order && r > j && r < j + XV_STAIRS)
                    return 0;
            }
            if (o->row == r && o->x0 < x1 && x0 < o->x1)
                return 0;                                /* its label in the way */
        }
    return 1;
}

/* the marks for the notes xv_held_update keeps and the track's timbre: bars, ratios, the labels' places */
static void xv_place(void)
{
    const track_t *t = TSEL;
    int32_t c16[XEN_NP], per = xen_track_partials(t->p, 0, c16), edo = clamp(t->p[P_E0], 1, XEN_EDO_MAX);
    uint32_t i, k, o, pass, r, j, q, deep;
    for (i = 0; i < xvl.n; i++) {
        int32_t base = (xvl.note[i] - 60) * per / edo;   /* 1/16 cent from C4 */
        int32_t rel = (xvl.note[i] - xvl.note[xvl.low]) * per / edo;   /* .. from the lowest held note */
        for (k = 0; k < XEN_NP; k++) {
            xv_mark_t *m = &xvl.m[i][k];
            int32_t oct = (int32_t)XS_C4_OCT_Q16 + (base + c16[k]) * 512 / 150;   /* octaves above 30 Hz, Q16 */
            int32_t x = oct < 0 ? -1 : oct * (XS_W - 1) / (int32_t)XS_SPAN_OCT_Q16;
            m->bar = (int16_t)(x >= 0 && x < XS_W ? XV_X0 + x : -1);
            m->row = XV_NONE;
            xv_ratio_text(m->t, xv_ratio_e4(rel + c16[k]));
        }
    }
    for (o = 0; o < XEN_NP * XV_NOTES; o++) {            /* the lower partials first, each note's in turn */
        xv_mark_t *m;
        int32_t b[4];
        i = o % XV_NOTES;
        k = o / XV_NOTES;
        if (i >= xvl.n || (m = &xvl.m[i][k])->bar < 0)
            continue;
        deep = i + XV_STAIRS - 1u < XV_LROWS - 1u ? i + XV_STAIRS - 1u : XV_LROWS - 1u;
        for (j = 0; j < xvl.n; j++)                      /* the bar runs down through no label: the lowest row it can */
            for (q = 0; q < XEN_NP; q++) {
                const xv_mark_t *n = &xvl.m[j][q];
                if (n->row != XV_NONE && n->row > i && n->row <= deep && m->bar >= n->x0 - XV_LGAP &&
                    m->bar < n->x1 + XV_LGAP)
                    deep = n->row - 1u;
            }
        text_ink(&AF_S, m->t, b);
        for (pass = 0; pass < 2u && m->row == XV_NONE; pass++)   /* (first: blocking no bar still to place) */
            for (r = i; r <= deep && m->row == XV_NONE; r++) {
                int side;
                for (side = 0; side < 2; side++) {
                    int32_t x0, x1, pen;
                    xv_side(m->bar, b, side, &x0, &x1, &pen);
                    if (xv_fits(i, k, r, x0, x1, o, !pass)) {
                        m->row = (uint8_t)r;
                        m->pen = (int16_t)pen;
                        m->x0 = (int16_t)x0;
                        m->x1 = (int16_t)x1;
                        break;
                    }
                }
            }
    }
}

/* once a frame on the SPECTRUM of a XEN track: the held notes, the marks placed again when they or the timbre changed;
 * what they show, for the signature */
static uint32_t xv_notes_sig(void)
{
    const int16_t *p = TSEL->p;
    uint32_t h = 0x52415449u, i;
    xv_held_update();
    for (i = 0; i < xvl.n; i++)
        h = (h ^ (xvl.note[i] + 1u)) * 16777619u;
    h = (h ^ ((uint32_t)p[P_E0] | (uint32_t)(p[P_E1] & 0xFF) << 8 | (uint32_t)(p[P_E2] & 0xFF) << 16 |
              (uint32_t)p[P_E6] << 24)) * 16777619u;
    if (h != xvl.key) {
        xvl.key = h;
        xv_place();
    }
    return h;
}

/* once a frame on HOME: this frame's analysis (every other frame), a SPECTROGRAM row (every XV_ROW_EVERY analyses),
 * and what the view shows, as a signature for graph_signature */
static uint32_t xv_sig(void)
{
    uint32_t half = ui.frame / 2u, v = xen_view_cur(), h;
    if (!xv.started || ui.frame - xv.last > XV_GAP) {    /* (the view entered again: no old history, no old samples) */
        memset(xs_cap, 0, sizeof xs_cap);
        xs_reset();
        xv.started = 1;
        xv.n = 0;
        xv.half = half - 1u;
    }
    xv.last = ui.frame;
    if (half != xv.half) {
        xv.half = half;
        xs_analyze(xs_cap, xs_cap_w);
        if (++xv.n % XV_ROW_EVERY == 0u)
            xs_row_push();
    }
    h = 0x58535043u ^ v * 2654435761u;
    h = (h ^ (v == XV_SPEC ? xs_disp_serial() : xs_row_serial())) * 16777619u;
    if (v == XV_SPEC && TSEL->eng_req % NENGINES == ENGI_XEN)   /* the ratio bars: the notes, the timbre */
        h = (h ^ xv_notes_sig()) * 16777619u;
    return h ^ (strip_kind() != SK_NONE ? 0x5A17u : 0u);
}

/* the frequency axis: faint lines through the plot; under it (the panel) their names */
static void xv_grid(const xv_lay_t *L)
{
    static const uint8_t G[3] = {XS_GRID_100, XS_GRID_1K, XS_GRID_10K};
    int i;
    for (i = 0; i < 3; i++)
        cv_rect(XV_X0 + G[i], L->top, 1, L->bot - L->top, T_RAISE);
    cv_rect(XV_X0, L->bot, XS_W, 1, T_RAISE);           /* the baseline */
}
static void xv_labels(const xv_lay_t *L)
{
    static const uint8_t G[3] = {XS_GRID_100, XS_GRID_1K, XS_GRID_10K};
    static const char *const N[3] = {"100", "1K", "10K"};
    int i;
    if (!L->text)
        return;
    for (i = 0; i < 3; i++) {
        int32_t cx = XV_X0 + G[i];
        cv_rect(cx, L->bot + 1, 1, 3, T_MID);            /* a tick to the name */
        GFX_HOOK_ALIGN(cx - 15, 0, cx + 16, 0, AL_H, "xen spectrum axis name under its line");
        cv_text_in(cx - 15, L->text, 31, &AF_S, N[i], T_MID, T_SURF);
    }
}

static int32_t xv_y(const xv_lay_t *L, int32_t db)       /* dBFS Q4 -> a row of the plot */
{
    int32_t y = L->bot - (db - xs_top_db() + XS_RANGE) * (L->bot - L->top) / XS_RANGE;
    return y < L->top ? L->top : y > L->bot ? L->bot : y;
}

/* XEN: the ratio bars as xv_place placed them; the lowest note's in ACCENT, the others' in TEXT (GREY's texts blend on
 * the red channel alone, where its blue ACCENT is dark: there every label in TEXT, the bars keep the colours). A label
 * clears the plot under it, so it reads over the curve: a pixel round its ink, 3 on the side away from its bar (a peak
 * dot next to a figure reads as a minus) */
static void xv_marks(const xv_lay_t *L)
{
    uint32_t i, k;
    if (!xvl.n || TSEL->eng_req % NENGINES != ENGI_XEN || !L->text)
        return;
    for (i = 0; i < xvl.n; i++) {
        uint16_t c = i == xvl.low ? T_ACCENT : T_TEXT;
        for (k = 0; k < XEN_NP; k++) {
            const xv_mark_t *m = &xvl.m[i][k];
            int32_t y = (int32_t)i * XV_LP;
            if (m->bar < 0)
                continue;
            if (m->row == XV_NONE) {
                cv_rect(m->bar, y, 1, XV_TICK, c);
            } else {
                int32_t ly = m->row * XV_LP, left;
                cv_rect(m->bar, y, 1, ly + XV_LP - y, c);
                left = m->pen < m->bar;                  /* the box cleared, XV_LGAP px more away from the bar */
                cv_rect(m->x0 - left * XV_LGAP, ly, m->x1 - m->x0 + XV_LGAP, XV_LP, cv_bg);   /* (free: xv_fits) */
                cv_text_on(m->pen, ly + 1 - AF_S_CAP_Y, &AF_S, m->t, ux.mono ? T_TEXT : c, cv_bg);
            }
        }
    }
}

static void graph_xv_spectrum(const xv_lay_t *L)
{
    uint16_t fill = ux_mix(T_SURF, T_THEME, 30);
    int32_t x, y, py = L->bot;
    for (x = 0; x < XS_W; x++) {                         /* the fill under the curve */
        y = xv_y(L, xs_disp_db(x));
        if (y < L->bot)
            cv_rect(XV_X0 + x, y + 1, 1, L->bot - y - 1, fill);
    }
    for (x = 0; x < XS_W; x++) {                         /* the peaks: a dot where they stay above the curve */
        int32_t yp = xv_y(L, xs_peak_db(x));
        if (yp + 2 < xv_y(L, xs_disp_db(x)))
            cv_rect(XV_X0 + x, yp, 1, 1, T_TEXT);
    }
    for (x = 0; x < XS_W; x++) {                         /* the curve, as the scope's trace (it ends on the baseline) */
        y = xv_y(L, xs_disp_db(x)) - 1;
        if (x)
            cv_line_t(XV_X0 - 1 + x, py, XV_X0 + x, y, T_THEME, 2);
        py = y;
    }
    xv_marks(L);
}

static void graph_xv_spectrogram(const xv_lay_t *L)
{
    const uint16_t C[4] = {T_SURF, T_DIM, T_THEME, T_ACCENT};
    uint16_t ramp[XS_LEVELS];
    int32_t r, x, rows = (L->bot - L->top) / 2;
    for (r = 0; r < XS_LEVELS; r++)
        ramp[r] = ux_mix(C[XS_RAMP[r][0]], C[XS_RAMP[r][1]], XS_RAMP[r][2]);
    if (rows > XS_ROWS)
        rows = XS_ROWS;
    for (r = 0; r < rows; r++) {                         /* a row: its runs of one level */
        int32_t y = L->top + 2 * r;
        for (x = 0; x < XS_W;) {
            int l = xs_hist_level(r, x), e = x + 1;
            while (e < XS_W && xs_hist_level(r, e) == l)
                e++;
            if (l)
                cv_rect(XV_X0 + x, y, e - x, 2, ramp[l]);
            x = e;
        }
    }
}

/* the view on the panel's canvas (cv_oy 0) */
static void graph_xv(void)
{
    xv_lay_t L;
    xv_layout(&L, (int32_t)cv_h);
    xv_grid(&L);
    if (xen_view_cur() == XV_SPEC)
        graph_xv_spectrum(&L);
    else
        graph_xv_spectrogram(&L);
    xv_labels(&L);
}
