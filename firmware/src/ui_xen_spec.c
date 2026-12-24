/* SPDX-License-Identifier: GPL-3.0-only */
/* FM-1 Xenosynth's HOME SPECTRUM and SPECTROGRAM (docs/XEN.md, "HOME views"): two of the views HOME steps through
 * on HOME (ui_xen.c xen_view_next), drawn in the graph's panel from the scope's signal (fx.c xs_cap: the same audio as
 * the scope, at the full rate, captured only while one of them shows). xen_spec.c analyses it every other UI frame
 * (the scope's pace), each analysis spread over that frame and the next (xs_begin, xs_end: half the work each);
 * this file draws what it keeps.
 *   the axis      30 Hz .. 16 kHz on a log scale across the 224 columns (x 8 .. 231, the dissonance graph's), faint
 *                 lines at 100 Hz, 1 kHz and 10 kHz, named under the graph (not in MENU > LARGE's strip)
 *   SPECTRUM      60 dB from the bottom to the top, which follows the level in 6 dB steps (xen_spec.c xs_range; no
 *                 numbers, as the scope's auto-scale): the levels as a filled curve (a faint theme fill, the edge as
 *                 the scope's trace), fast up, slow down, the peaks held a second as dots (TEXT). On a XEN track with
 *                 keys held: a mark (ACCENT) at each of the held notes' 16 partials, where xen_setup puts them
 *                 (C4 R ^ ((note - 60) / EDO) n ^ log2(S)), so the stretched partials line up with the peaks: each
 *                 note's marks on its row of the staircase (ui_xen_notes.c), its fundamental's a bar with its ratio
 *   SPECTROGRAM   the history as a waterfall, the newest row at the top, a row every 4 UI frames (~60 ms, 47 rows:
 *                 ~3 s; the loudest of its two analyses, whose 46 ms windows start ~30 ms apart): 16 levels 4 dB
 *                 apart on a ramp of the palette's colours (SURF, DIM, THEME, ACCENT; XENO: SURF,
 *                 blue, pink, turquoise, purple between blue and pink). On a XEN
 *                 track with keys held: a bar at each held note's fundamental, with its ratio, as on the SPECTRUM
 * Each view is redrawn only when what it shows moved (a level, a peak, a row, the marks). Integer only. */

#define XV_X0 8                                          /* column 0 (XS_W columns: x 8 .. 231) */
#define XV_ROW_EVERY 2u                                  /* analyses a SPECTROGRAM row */
#define XV_GAP 8u                                        /* frames without an analysis: the views start again */
_Static_assert(XS_CAP_N == XS_N, "fx.c's capture ring is the FFT's length");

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

#define XV_TICK 5                                        /* a partial's mark: the top of its note's row */

/* the held notes' fundamentals on the frequency axis (XEN, the panel): out[] (XN_NOTES) each with its bar's x, its
 * row (the note's place in the order they started), its ratio and side; c16 (when not 0): the notes' partials, 1/16
 * cent above C4, [XN_NOTES][XEN_NP]; ticks: the SPECTRUM's partial marks, which a label keeps clear of. Returns how
 * many (a fundamental off the axis: none for it) */
static int32_t xv_x(int32_t c16)                         /* 1/16 cent above C4 -> the column's x (-1: off the axis) */
{
    int32_t oct = (int32_t)XS_C4_OCT_Q16 + c16 * 512 / 150;   /* octaves above 30 Hz, Q16 */
    int32_t x = oct < 0 ? -1 : oct * (XS_W - 1) / (int32_t)XS_SPAN_OCT_Q16;
    return x >= 0 && x < XS_W ? XV_X0 + x : -1;
}
static uint32_t xv_fund_labels(xn_label_t *out, int ticks)
{
    const track_t *t = TSEL;
    int32_t c16[XEN_NP], per = xen_track_partials(t->p, 0, c16), edo = clamp(t->p[P_E0], 1, XEN_EDO_MAX);
    uint32_t i, k, n = 0;
    for (i = 0; i < xn.n; i++) {
        int32_t base = (xn.note[i] - 60) * per / edo, x = xv_x(base);
        int16_t ob[XEN_NP];
        uint32_t no = 0;
        if (x < 0)
            continue;
        for (k = 1; ticks && k < XEN_NP; k++) {          /* (its own row: its partials' marks) */
            int32_t xk = xv_x(base + c16[k]);
            if (xk >= 0)
                ob[no++] = (int16_t)xk;
        }
        out[n].bar = (int16_t)x;
        out[n].row = (uint8_t)i;
        xn_ratio_text(out[n].t, xn_ratio_e4(xn_rel_c16(i, per, edo)));
        xn_side(&out[n], XV_X0, XV_X0 + XS_W, ob, no);
        n++;
    }
    return n;
}

/* once a frame on HOME: an analysis begun (every other frame) or finished (the frame after), a SPECTROGRAM row (every
 * XV_ROW_EVERY analyses), and what the view shows, as a signature for graph_signature */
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
    if (half != xv.half) {                               /* (the samples taken now: the capture goes on meanwhile) */
        xv.half = half;
        xs_begin(xs_cap, xs_cap_w);
    } else if (xs_end() && ++xv.n % XV_ROW_EVERY == 0u) {
        xs_row_push();
    }
    h = 0x58535043u ^ v * 2654435761u;
    h = (h ^ (v == XV_SPEC ? xs_disp_serial() : xs_row_serial())) * 16777619u;
    if (TSEL->eng_req % NENGINES == ENGI_XEN) {          /* the notes' bars and ratios; the SPECTRUM's partials */
        const int16_t *p = TSEL->p;
        h = (h ^ xn_sig(p)) * 16777619u;
        if (v == XV_SPEC)
            h = (h ^ ((uint32_t)(p[P_E2] & 0xFF) | (uint32_t)p[P_E6] << 8 | (uint32_t)(p[P_E5] & 0xFF) << 16)) * 16777619u;
    }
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

/* XEN: the held notes' bars (ACCENT) on the panel: on the SPECTRUM each note's partials as marks on its row, its
 * fundamental a bar down that row; on the SPECTROGRAM the fundamentals' bars; at each bar its ratio (ui_xen_notes.c) */
static void xv_marks(const xv_lay_t *L, int spectrum)
{
    const track_t *t = TSEL;
    xn_label_t lab[XN_NOTES];
    uint32_t n, i, k;
    if (!xn.n || t->eng_req % NENGINES != ENGI_XEN || !L->text)
        return;
    if (spectrum) {
        int32_t c16[XEN_NP], per = xen_track_partials(t->p, 0, c16), edo = clamp(t->p[P_E0], 1, XEN_EDO_MAX);
        for (i = 0; i < xn.n; i++)
            for (k = 1; k < XEN_NP; k++) {
                int32_t x = xv_x((xn.note[i] - 60) * per / edo + c16[k]);
                if (x >= 0)
                    cv_rect(x, (int32_t)i * XN_LP, 1, XV_TICK, T_ACCENT);
            }
    }
    n = xv_fund_labels(lab, spectrum);
    for (i = 0; i < n; i++)
        cv_rect(lab[i].bar, lab[i].row * XN_LP, 1, XN_LP, T_ACCENT);
    for (i = 0; i < n; i++)
        xn_draw(&lab[i], T_ACCENT);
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
    xv_marks(L, 1);
}

static void graph_xv_spectrogram(const xv_lay_t *L)
{
    const uint16_t P[4] = {T_SURF, T_DIM, T_THEME, T_ACCENT}, X[4] = {T_SURF, UI_XENO_RAMP[2], UI_XENO_RAMP[1], T_THEME};
    const uint16_t *C = xn_xeno() ? X : P;               /* (XENO: blue, through purple to pink, then turquoise) */
    uint16_t ramp[XS_LEVELS];
    int32_t r, x, rows = (L->bot - L->top) / 2;
    for (r = 0; r < XS_LEVELS; r++)
        ramp[r] = ux_mix(C[XS_RAMP[r][0]], C[XS_RAMP[r][1]], XS_RAMP[r][2]);
    if (rows > XS_ROWS)
        rows = XS_ROWS;
    for (r = 0; r < rows; r++) {                         /* a row: its runs of one level */
        const uint8_t *h = xs_hist_row(r);
        int32_t y = L->top + 2 * r;
        for (x = 0; x < XS_W;) {
            int l = XS_HIST_LEVEL(h, x), e = x + 1;
            while (e < XS_W && XS_HIST_LEVEL(h, e) == l)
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
    else {
        graph_xv_spectrogram(&L);
        xv_marks(&L, 0);
    }
    xv_labels(&L);
}
