/* SPDX-License-Identifier: GPL-3.0-only */
/* FM-1 Xenosynth's HOME OVERTONES (docs/XEN.md, "HOME views"): the view after DISSONANCE (ui_xen.c), the 16 partials
 * of the selected XEN track's sound as a line spectrum. It is drawn from the sound's values (eng_xen.c), not from the
 * audio, so it shows the timbre with no key held and follows KNOB 1..3, TILT and LOCK at once.
 *   x axis      the partial's frequency ratio to the fundamental on a log scale, fitted from 1 (x 12) to the 16th
 *               partial's 16 ^ log2(S) (x 225), so the bars use the width for every S (S 1.10 spans 1.46 times,
 *               4.00 256 times) and sit at the same places; the faint lines and their names under the plot follow
 *               the span: 1 2 4 8 .. (16th partial 8 times or more over the fundamental), 1 1.5 2 3 4 6 (2 times
 *               or more), 1 1.2 1.4 .. (1.6 times or more), 1 1.1 1.2 .. below that
 *   y axis      the level in dB under the fundamental's (the loudest: tilt only lowers the others, and the overtone
 *               decay never touches it), 0 at the top, -60 dB at the baseline, faint dotted lines every 12 dB
 *   the bars    3 px wide; Felucca's palettes: THEME, the fundamental ACCENT, as the other views; XENO: from the
 *               fundamental up, purple, pink, blue, turquoise (UI_XENO_RAMP)
 *   live        keys held on the track: the levels of the lowest held note's voice as it sounds, the higher
 *               partials falling with DECAY (eng_xen.c xen_voice_atten), read every XO_EVERY UI frames (~15 Hz); the
 *               starting level stays above each bar as a faint column
 *   the labels  two lines at a bar: its frequency ratio to the fundamental (ui_xen_notes.c's three figures: 1,
 *               2.35, 10.2) and its amplitude ratio a_n / a_1 (hundredths, no leading 0: 1, .5, .33, .06; under
 *               .005: 0), now while live. On rows XO_RP px apart from the panel's top, a staircase as the held notes'
 *               labels (ui_xen_notes.c): a label takes the first of XO_ROWS rows where it fits, lower partials first,
 *               right of its bar, or left of it at the right edge or when the right is blocked; never over another
 *               label, never within a pixel of another bar or another label's leader; a faint leader from its row to
 *               its bar's top. A partial with no room there has no label, nor one under the -60 dB floor
 * The bars' places, the axis and the labels' places are worked out when the values they come from change (xo_build;
 * the labels from the starting levels, so a decaying sound does not move them), the live levels at most every
 * XO_EVERY frames; the panel is redrawn only when what it shows moved. Integer only, as the rest of the UI. */

#define XO_X0 8                                          /* the plot: x 8 .. 231, as the other views */
#define XO_W 224
#define XO_XL 12                                         /* the fundamental's bar */
#define XO_XR 225                                        /* the 16th partial's (room to name a line under it) */
#define XO_LP 10                                         /* a label's line: the figures' 9 rows of ink and a free one */
#define XO_LH 21                                         /* a label: two lines and a free row */
#define XO_RP 24                                         /* its rows: 3 rows more between two stacked labels */
#define XO_ROWS 3                                        /* the rows a label may take: the first, then 2 lower */
#define XO_EVERY 4u                                      /* UI frames between two reads of the live levels */
#define XO_FLOOR 653118u                                 /* -60 dB as a log2 attenuation, Q16 (60 / 20 log10 2) */
#define XO_NG 10                                         /* gridlines at most */

/* HOME shows the OVERTONES (a XEN track: xen_view_cur) */
static int xo_on(void) { return ui.home && !home_tracks() && xen_view_cur() == XV_OVT; }

/* the layout of the panel or of MENU > LARGE's strip (h: the canvas height): the 0 dB and -60 dB rows, the axis'
 * names' line (0: none, nor labels) */
typedef struct { int32_t top, bot, text; } xo_lay_t;
static void xo_layout(xo_lay_t *L, int32_t h)
{
    if (h >= H_GRAPH) {
        L->top = 6;
        L->bot = 99;                                     /* (the SPECTRUM's baseline) */
        L->text = 105;                                   /* (the other views' names under the plot) */
    } else {
        L->top = 3;
        L->bot = h - 4;
        L->text = 0;
    }
}

/* the gridlines' ratios, 1/16 cent over 1 (19200 log2 r, rounded), and their names; the sets by span below */
static const struct { int32_t c16; char t[4]; } XO_GRID[] = {
    {0, "1"}, {2640, "1.1"}, {5050, "1.2"}, {7267, "1.3"}, {9320, "1.4"}, {11231, "1.5"}, {13019, "1.6"},
    {16282, "1.8"}, {19200, "2"}, {30431, "3"}, {38400, "4"}, {49631, "6"}, {57600, "8"}, {76800, "16"},
    {96000, "32"}, {115200, "64"}, {134400, "128"}, {153600, "256"}};
#define XO_G_POW2 0x3F501u                               /* 1 2 4 8 .. 256 */
#define XO_G_HALF 0x00F21u                               /* 1 1.5 2 3 4 6 */
#define XO_G_FIFTH 0x000D5u                              /* 1 1.2 1.4 1.6 1.8 */
#define XO_G_TENTH 0x0007Fu                              /* 1 1.1 .. 1.6 */

typedef struct {
    int16_t x0, x1;                                      /* its box: x0 .. x1 - 1 (the ink and a free pixel round it) */
    uint8_t k, row, left;                                /* its partial, its row, the side of its bar */
    char t1[6];                                          /* the frequency ratio (the amplitude's: xo.amp, drawn) */
} xo_label_t;

static struct {
    uint32_t key, held, read, lsig;                      /* the values built for, the held note, the last read */
    int32_t c16[XEN_NP];                                 /* the partials over the fundamental, 1/16 cent */
    uint32_t att0[XEN_NP], att[XEN_NP];                  /* their levels under its at the start, now: log2, Q16 */
    int16_t x[XEN_NP], y0[XEN_NP], y[XEN_NP], ext[XEN_NP];   /* the bars: x, start top, top now, top with the leader */
    uint8_t amp[XEN_NP];                                 /* a_n / a_1 now, hundredths */
    xo_label_t lab[XEN_NP];
    int16_t gx[XO_NG];
    uint8_t gi[XO_NG], ng, nlab, live;
} xo;

static int32_t xo_y(const xo_lay_t *L, uint32_t att)    /* a level under the fundamental's -> its bar's top row */
{
    uint32_t a = att < XO_FLOOR ? att : XO_FLOOR;
    return L->top + (int32_t)((a * (uint32_t)(L->bot - L->top) + XO_FLOOR / 2u) / XO_FLOOR);
}

/* a_n / a_1 in hundredths (2 ^ -att, through XEN's gain table) */
static uint8_t xo_amp(uint32_t att)
{
    int32_t e4 = att >= (15u << 16) ? 0 : xen_gain(att, 10000);
    return (uint8_t)((e4 + 50) / 100 > 100 ? 100 : (e4 + 50) / 100);
}
/* .. as the labels show it: "1", ".5", ".33", ".06", "0" (at most 3 characters) */
static void xo_amp_text(char *b, uint32_t v)
{
    if (v >= 100u || !v) {
        b[0] = v ? '1' : '0';
        b[1] = 0;
        return;
    }
    b[0] = '.';
    if (v % 10u == 0u) {
        b[1] = (char)('0' + v / 10u);
        b[2] = 0;
    } else {
        b[1] = (char)('0' + v / 10u);
        b[2] = (char)('0' + v % 10u);
        b[3] = 0;
    }
}

/* the colour of partial k's bar: XENO's ramp across the 16, else THEME (the fundamental ACCENT) */
static uint16_t xo_colour(uint32_t k)
{
    uint32_t pos, seg;
    if (!xn_xeno())
        return k ? T_THEME : T_ACCENT;
    pos = k * 300u / (XEN_NP - 1u);
    seg = pos >= 200u ? 2u : pos / 100u;
    return ux_mix(UI_XENO_RAMP[seg], UI_XENO_RAMP[seg + 1u], (int32_t)(pos - seg * 100u));
}

/* do the rows y0 .. y1 - 1 and the columns x0 .. x1 - 1 meet another one's? */
static int xo_meet(int32_t ax0, int32_t ax1, int32_t ay0, int32_t ay1, int32_t bx0, int32_t bx1, int32_t by0, int32_t by1)
{
    return ax0 < bx1 && bx0 < ax1 && ay0 < by1 && by0 < ay1;
}

/* label l of partial k on row r, side l->left: in the plot, clear of the labels placed and of every other bar
 * (a pixel more round the box), its leader clear of the labels placed (the same: it is part of its bar for them) */
static int xo_fits(const xo_lay_t *L, const xo_label_t *l, uint32_t k)
{
    int32_t ly = l->row * XO_RP, i;
    if (l->x0 < XO_X0 || l->x1 > XO_X0 + XO_W || ly + XO_LH > L->bot)
        return 0;
    for (i = 0; i < xo.nlab; i++) {
        const xo_label_t *o = &xo.lab[i];
        int32_t oy = o->row * XO_RP;
        if (xo_meet(l->x0, l->x1, ly, ly + XO_LH, o->x0, o->x1, oy, oy + XO_LH) ||
            (xo.y0[k] > ly && xo_meet(xo.x[k] - 1, xo.x[k] + 2, ly, xo.y0[k], o->x0 - 1, o->x1 + 1, oy, oy + XO_LH)))
            return 0;
    }
    for (i = 0; i < XEN_NP; i++)
        if ((uint32_t)i != k && xo_meet(l->x0 - 1, l->x1 + 1, ly, ly + XO_LH, xo.x[i] - 1, xo.x[i] + 2, xo.ext[i], L->bot))
            return 0;
    return 1;
}

/* the bars, the axis and the labels for the track's values (xo_sig, when they change) */
static void xo_build(const xo_lay_t *L)
{
    const int16_t *p = TSEL->p;
    int32_t span, w2, b[4];
    uint32_t k, i, set;
    (void)xen_track_partials(p, 0, xo.c16);
    xen_track_atten(p, xo.att0);
    span = xo.c16[XEN_NP - 1] > 0 ? xo.c16[XEN_NP - 1] : 1;
    for (k = 0; k < XEN_NP; k++) {
        xo.x[k] = (int16_t)(XO_XL + ((XO_XR - XO_XL) * 2 * xo.c16[k] + span) / (2 * span));
        xo.ext[k] = xo.y0[k] = (int16_t)xo_y(L, xo.att0[k]);
    }
    set = span >= 3 * 19200 ? XO_G_POW2 : span >= 19200 ? XO_G_HALF : span >= 13019 ? XO_G_FIFTH : XO_G_TENTH;
    xo.ng = 0;
    for (i = 0; i < sizeof XO_GRID / sizeof XO_GRID[0] && xo.ng < XO_NG; i++)
        if (set >> i & 1u && XO_GRID[i].c16 <= span) {
            xo.gx[xo.ng] = (int16_t)(XO_XL + ((XO_XR - XO_XL) * 2 * XO_GRID[i].c16 + span) / (2 * span));
            xo.gi[xo.ng++] = (uint8_t)i;
        }
    xo.nlab = 0;
    if (!L->text)
        return;                                          /* (MENU > LARGE's strip: no labels) */
    text_ink(&AF_S, ".00", b);                           /* the amplitude's widest (it changes while live) */
    w2 = b[2] - b[0];
    for (k = 0; k < XEN_NP; k++) {
        xo_label_t *l = &xo.lab[xo.nlab];
        int32_t w, r;
        if (xo.att0[k] >= XO_FLOOR)
            continue;                                    /* (no bar to label) */
        xn_ratio_text(l->t1, xn_ratio_e4(xo.c16[k]));
        text_ink(&AF_S, l->t1, b);
        w = b[2] - b[0];
        if (k && w < w2)
            w = w2;                                      /* (the fundamental's amplitude is always 1: no wider) */
        l->k = (uint8_t)k;
        for (r = 0; r < XO_ROWS; r++) {
            int32_t side;
            l->row = (uint8_t)r;
            for (side = 0; side < 2; side++) {
                l->left = (uint8_t)side;
                l->x0 = (int16_t)(side ? xo.x[k] - 1 - (w + 2) : xo.x[k] + 2);
                l->x1 = (int16_t)(l->x0 + w + 2);
                if (xo_fits(L, l, k))
                    break;
            }
            if (side < 2)
                break;
        }
        if (r < XO_ROWS) {
            if (r * XO_RP < xo.ext[k])
                xo.ext[k] = (int16_t)(r * XO_RP);        /* (its leader: part of its bar for the labels after it) */
            xo.nlab++;
        }
    }
}

/* once a frame on HOME: the bars, the axis and the labels when the values changed, the live levels every XO_EVERY
 * frames while keys are held, and what the view shows, as a signature for graph_signature */
static uint32_t xo_sig(void)
{
    const track_t *t = TSEL;
    const int16_t *p = t->p;
    xo_lay_t L;
    uint8_t nt[XG_KEYS];
    uint32_t n = xg_held(nt), key, held = n ? nt[0] + 1u : 0u, k, h;
    int fresh;
    xo_layout(&L, (int32_t)graph_h());
    key = 0x584F56u;
    key = (key ^ (uint32_t)(p[P_E6] ? p[P_E1] : p[P_E2]) * 2654435761u) * 16777619u;
    key = (key ^ ((uint32_t)p[P_E4] | (uint32_t)L.bot << 8 | (uint32_t)L.text << 16)) * 16777619u;
    key = (key ^ (uint32_t)(p[P_E5] & 0xFF)) * 16777619u;          /* (ALT moves the even partials) */
    key = (key ^ (uint32_t)(t - trk)) * 16777619u;
    fresh = key != xo.key;
    if (fresh) {
        xo.key = key;
        xo_build(&L);
    }
    if (fresh || held != xo.held || (held && ui.frame - xo.read >= XO_EVERY)) {
        xo.held = held;
        xo.read = ui.frame;
        xo.live = (uint8_t)(n && xen_voice_atten(t, nt[0], xo.att));
        h = 0x4C495645u;
        for (k = 0; k < XEN_NP; k++) {
            uint32_t a = xo.live ? xo.att[k] : xo.att0[k];
            xo.y[k] = (int16_t)xo_y(&L, a);
            xo.amp[k] = xo_amp(a);
            h = (h ^ ((uint32_t)xo.y[k] | (uint32_t)xo.amp[k] << 8)) * 16777619u;
        }
        xo.lsig = h ^ xo.live;
    }
    return (key ^ xo.lsig * 2654435761u) ^ (strip_kind() != SK_NONE ? 0x5A17u : 0u);
}

/* the view on the panel's canvas (cv_oy 0) */
static void graph_xo(void)
{
    xo_lay_t L;
    int32_t x, k, i;
    xo_layout(&L, (int32_t)cv_h);
    for (i = 0; i < xo.ng; i++)                          /* the ratio lines */
        cv_rect(xo.gx[i], L.top, 1, L.bot - L.top, T_RAISE);
    for (k = 1; k < 5; k++) {                            /* every 12 dB: dotted */
        int32_t y = L.top + k * (L.bot - L.top) / 5;
        for (x = XO_X0 + (k & 1); x < XO_X0 + XO_W; x += 2)
            cv_rect(x, y, 1, 1, T_RAISE);
    }
    cv_rect(XO_X0, L.bot, XO_W, 1, T_RAISE);            /* the baseline: -60 dB */
    for (k = 0; k < XEN_NP; k++) {                       /* the bars, under them the start's faint column (live) */
        uint16_t c = xo_colour((uint32_t)k);
        if (xo.y[k] > xo.y0[k])
            cv_rect(xo.x[k] - 1, xo.y0[k], 3, xo.y[k] - xo.y0[k], ux_mix(T_SURF, c, 30));
        if (xo.y[k] < L.bot)
            cv_rect(xo.x[k] - 1, xo.y[k], 3, L.bot - xo.y[k], c);
    }
    for (i = 0; i < xo.nlab; i++) {                      /* the labels: the leader, the box cleared, two lines */
        const xo_label_t *l = &xo.lab[i];
        int32_t ly = l->row * XO_RP, bx = xo.x[l->k], b[4];
        char t2[6];
        if (xo.y0[l->k] > ly)
            cv_rect(bx, ly, 1, xo.y0[l->k] - ly, ux_mix(T_SURF, xo_colour(l->k), 55));
        cv_rect(l->x0, ly, l->x1 - l->x0, XO_LH, cv_bg);
        xo_amp_text(t2, xo.amp[l->k]);
        text_ink(&AF_S, l->t1, b);
        cv_text_on(l->left ? l->x1 - 1 - b[2] : l->x0 + 1 - b[0], ly + 1 - AF_S_CAP_Y, &AF_S, l->t1, T_TEXT, cv_bg);
        text_ink(&AF_S, t2, b);
        cv_text_on(l->left ? l->x1 - 1 - b[2] : l->x0 + 1 - b[0], ly + 1 + XO_LP - AF_S_CAP_Y, &AF_S, t2, T_MID, cv_bg);
    }
    if (!L.text)
        return;
    for (i = 0; i < xo.ng; i++) {                        /* the lines' names under the plot */
        int32_t cx = xo.gx[i], hw = cx - 4 < 236 - cx ? cx - 4 : 236 - cx;   /* (centred on it, inside the panel) */
        if (hw > 15)
            hw = 15;
        cv_rect(cx, L.bot + 1, 1, 3, T_MID);
        GFX_HOOK_ALIGN(cx - hw, 0, cx + hw + 1, 0, AL_H, "xen overtones axis name under its line");
        cv_text_in(cx - hw, L.text, 2 * hw + 1, &AF_S, XO_GRID[xo.gi[i]].t, T_MID, T_SURF);
    }
}
