/* SPDX-License-Identifier: GPL-3.0-only */
/* FM-1 Xenosynth's HOME graph (docs/xenosynth/SPEC.md, "Dissonance graph"): in place of the oscilloscope while the
 * selected track plays XEN, the dissonance curve of its timbre across one period (xen_diss.c computes it), a tick for
 * every step of its tuning under it, and a line counting the steps that land in the curve's dips.
 *   the curve   224 columns, x 8 .. 231 (one period, equal steps evenly spaced), 0 at the bottom; drawn as the scope's
 *               trace (a 2 px run from each column's row to the next), in the theme colour
 *   the dips    a small dot on each (TEXT): the intervals that sound smooth with this timbre
 *   the ticks   N + 1 along the bottom edge, the period's longest; a step within 6 cents of a dip longer and in the
 *               theme colour, the others MID. Ticks closer than 3 px: the others short (2 px)
 *   the keys    two or more keys held on the track: a cursor (ACCENT) at each interval above the lowest one; FM-1
 *               Xenosynth: one for each of the first XN_NOTES held, the lowest's at 0, and at its top the note's
 *               ratio to the lowest ("1", "1.26", "1.5"; ui_xen_notes.c), each newer note's a row lower (a staircase:
 *               its cursor starts at its row); a note more than a period above the lowest has none
 *   the count   "5 OF 12 STEPS IN DIPS" under the ticks (not in MENU > LARGE's strip, which has room for the curve)
 * The reference note is the track's root (key 1: C4 + ROOT steps of the tuning, as xen_keys plays it), so the curve
 * changes with the sound and the root, never with what is played. The UI loop feeds the computation every frame it
 * draws HOME (xen_graph_sig: at most XEN_DISS_FRAME_COLS columns, ~3 ms on the FM-1) and the panel is redrawn only
 * when a new curve, other ticks or other keys are there to show. Integer only, as the rest of the UI. */

#define XG_X0 8                                          /* column 0 of the curve (XEN_DISS_W columns: x 8 .. 231) */
#define XG_KEYS 8                                        /* held notes the cursors follow */

static int xen_graph_on(void)
{
#if FELUCCA_XENOSYNTH
    if (xen_view_cur() != XV_DISS)                       /* (HOME pressed on HOME: another view, ui_xen.c) */
        return 0;
#endif
    return ui.home && !home_tracks() && TSEL->eng_req % NENGINES == ENGI_XEN;
}

/* the layout of the panel or of MENU > LARGE's strip (h: the canvas height): the curve's top and bottom rows, the
 * baseline, the ticks' lengths, the count's line (0: none) */
typedef struct { int32_t top, bot, base, tick, tick_end, text; } xg_lay_t;
static void xg_layout(xg_lay_t *L, int32_t h)
{
    if (h >= H_GRAPH) {                                  /* the panel, 122 px */
        L->top = 6;
        L->bot = 88;
        L->text = 105;                                   /* (S capitals rows 108 .. 116) */
    } else {                                             /* the strip, 62 px */
        L->top = 4;
        L->bot = h - 18;
        L->text = 0;
    }
    L->base = L->bot + 2;
    L->tick = 6;                                         /* an accented step's; the others 4, dense 2 */
    L->tick_end = 9;
}

/* the notes held on the selected track's keys, lowest first (at most XG_KEYS) */
static uint32_t xg_held(uint8_t *nt)
{
    uint32_t k, i, n = 0, j;
    for (k = 0; k < 27u; k++)
        if (kb_chn[k] && kb_trk[k] == song.sel)
            for (i = 0; i < kb_chn[k] && n < XG_KEYS; i++) {
                uint8_t v = kb_chord[k][i];
                for (j = n; j > 0 && nt[j - 1] > v; j--)
                    nt[j] = nt[j - 1];
                nt[j] = v;
                n++;
            }
    return n;
}

#if FELUCCA_XENOSYNTH
#include "ui_xen_notes.c"                                /* the held notes' ratio labels (also SPECTRUM, SPECTROGRAM) */

/* the cursors and their labels (the panel; two notes or more within a period of the lowest held): out[] (XN_NOTES)
 * each with its bar's x, its row (the note's place in the order they started), its ratio and side; returns how many */
static uint32_t xg_labels(xn_label_t *out, int32_t per, int32_t edo)
{
    int16_t bar[XN_NOTES];
    uint8_t row[XN_NOTES];
    uint32_t i, j, n = 0;
    for (i = 0; i < xn.n; i++) {
        int32_t d = xn.note[i] - xn.note[xn.low];
        if (d > edo)
            continue;                                    /* (beyond the period: off the graph) */
        bar[n] = (int16_t)(XG_X0 + d * (XEN_DISS_W - 1) / edo);
        row[n] = (uint8_t)i;
        out[n].bar = bar[n];
        out[n].row = (uint8_t)i;
        xn_ratio_text(out[n].t, xn_ratio_e4(xn_rel_c16(i, per, edo)));
        n++;
    }
    if (n < 2u)
        return 0;
    for (i = 0; i < n; i++) {                            /* the other cursors across its row: those that start above */
        int16_t ob[XN_NOTES];
        uint32_t k = 0;
        for (j = 0; j < n; j++)
            if (j != i && row[j] <= row[i])
                ob[k++] = bar[j];
        xn_side(&out[i], XG_X0, XG_X0 + XEN_DISS_W, ob, k);
    }
    return n;
}
#endif

/* once a frame on HOME: the computation fed (its inputs from the track as the engine plays them, then this frame's
 * columns) and what the panel shows, as a signature for graph_signature */
static uint32_t xen_graph_sig(void)
{
    const track_t *t = TSEL;
    xen_diss_in in;
    int32_t c16[XEN_NP], per = xen_track_partials(t->p, in.level, c16);
    uint32_t root = (uint32_t)clamp(t->p[P_ROOT], 0, 127), edo = (uint32_t)clamp(t->p[P_E0], 1, XEN_EDO_MAX);
    uint32_t h, n, i;
    uint8_t nt[XG_KEYS];
    in.period_cq4 = (uint32_t)per;
    in.stretch_cq4 = (uint32_t)xen_track_stretch(t->p);  /* S, or R with LOCK (as xen_setup) */
    xen_track_shift(t->p, in.shift_cq4);                 /* ALT's moves: the curve has the partials the voices play */
    /* the root: ROOT steps above C4, in octaves Q16 (1/16 cent x 2^16 / 19200) */
    in.f0_q8 = xd_freq(XEN_DISS_F0_C4, root * (uint32_t)per / edo * 1024u / 300u);
    xen_diss_start(&in);                                 /* (the same inputs: nothing) */
    xen_diss_work(XEN_DISS_FRAME_COLS);
    xen_diss_edo((int)edo);
    h = 0x58454Eu ^ xen_diss_serial() * 2654435761u;
    h = (h ^ edo) * 16777619u;
#if FELUCCA_XENOSYNTH
    (void)nt; (void)n; (void)i;
    h = (h ^ xn_sig(t->p)) * 16777619u;                  /* the notes in the order they started */
#else
    n = xg_held(nt);
    for (i = 0; n >= 2u && i < n; i++)
        h = (h ^ (nt[i] + 1u)) * 16777619u;
#endif
    return h ^ (strip_kind() != SK_NONE ? 0x5A17u : 0u);
}

/* the graph on the panel's canvas (cv_oy 0) */
static void graph_xen(void)
{
    const track_t *t = TSEL;
    const uint8_t *row = xen_diss_rows();
    xg_lay_t L;
    int32_t edo = clamp(t->p[P_E0], 1, XEN_EDO_MAX), span = XEN_DISS_W - 1, k, x, y, py = 0, ht;
    int dense = 3 * edo > span;                          /* ticks closer than 3 px */
    uint8_t nt[XG_KEYS];
    uint32_t n, i;
#if FELUCCA_XENOSYNTH
    xn_label_t lab[XN_NOTES];
    uint32_t nl = 0;
#endif
    xg_layout(&L, (int32_t)cv_h);
    ht = L.bot - L.top;
#if FELUCCA_XENOSYNTH
    if (L.text) {                                        /* the panel: the cursors from their labels' rows */
        int32_t c16[XEN_NP];
        nl = xg_labels(lab, xen_track_partials(t->p, 0, c16), edo);
        for (i = 0; i < nl; i++)
            cv_rect(lab[i].bar, lab[i].row * XN_LP, 1, L.base - lab[i].row * XN_LP, T_ACCENT);
        n = 0;
    } else
#endif
    n = xg_held(nt);
    for (i = 1; n >= 2u && i < n; i++) {                 /* the intervals played: within the period */
        int32_t d = nt[i] - nt[0];
        if (d > 0 && d <= edo)
            cv_rect(XG_X0 + d * span / edo, L.top, 1, L.base - L.top, T_ACCENT);
    }
    cv_rect(XG_X0, L.base, XEN_DISS_W, 1, T_RAISE);     /* the baseline: consonance */
    for (x = 0; x < XEN_DISS_W; x++) {                   /* the curve, as the scope's trace */
        y = L.bot - (row[x] * ht + (XEN_DISS_HT - 1) / 2) / (XEN_DISS_HT - 1);
        if (x)
            cv_line_t(XG_X0 - 1 + x, py, XG_X0 + x, y, T_THEME, 2);
        py = y;
    }
    for (x = 1; x < XEN_DISS_W - 1; x++)                 /* the dips: a dot on the curve */
        if (xen_diss_dip(x)) {
            y = L.bot - (row[x] * ht + (XEN_DISS_HT - 1) / 2) / (XEN_DISS_HT - 1);
            cv_rect(XG_X0 + x - 1, y - 1, 3, 4, T_TEXT);
        }
    for (k = 0; k <= edo; k++) {                         /* the steps */
        int acc = xen_diss_tick(k);
        int32_t len = k == edo ? L.tick_end : acc ? L.tick : dense ? L.tick / 3 : L.tick - 2;
        cv_rect(XG_X0 + k * span / edo, L.base + 1, 1, len, acc ? T_THEME : T_MID);
    }
    if (L.text) {                                        /* "5 OF 12 STEPS IN DIPS" */
        char b[32];
        fmt_int(b, xen_diss_accents());
        str_cpy(b + str_len(b), " OF ", 8);
        fmt_int(b + str_len(b), edo);
        str_cpy(b + str_len(b), " STEPS IN DIPS", 16);
        GFX_HOOK_ALIGN(0, 0, 240, 0, AL_H, "xen graph count centred");
        cv_text_in(0, L.text, 240, &AF_S, b, T_MID, T_SURF);
    }
#if FELUCCA_XENOSYNTH
    for (i = 0; i < nl; i++)                             /* the ratios, over the curve */
        xn_draw(&lab[i], T_ACCENT);
#endif
}
