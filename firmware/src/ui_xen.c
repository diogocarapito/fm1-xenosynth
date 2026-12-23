/* SPDX-License-Identifier: GPL-3.0-only */
/* FM-1 Xenosynth's controls (docs/xenosynth/SPEC.md, "Tech spec: UI and control changes"), built with
 * FELUCCA_XENOSYNTH: ui.c includes this after its state, so the few hooks in ui.c, ui_input.c and ui_draw.c stay one
 * line each and Felucca's own files stay close to upstream.
 *   HOME pages   SELECT steps XEN's pages (eng_xen.c XEN_HOME_PAGES, four parameter ids a page) on HOME, then on
 *                as Felucca's SELECT PAGE round goes: MIXER, CLOCK, HOME again (left: the other way); HOME itself
 *                opens page 1, the one with the tuning and the timbre
 *   HOME views   HOME pressed on HOME steps the graph under the cards: DISSONANCE, OVERTONES (ui_xen_ovt.c; both
 *                XEN tracks only), SCOPE (Felucca's), SPECTRUM, SPECTROGRAM (ui_xen_spec.c), its name shown a moment.
 *                A UI state, not saved: it stays while other pages open and tracks change (on a track that is not
 *                XEN, DISSONANCE and OVERTONES show the SCOPE).
 *                HOME pressed elsewhere goes HOME as before, it never steps the view; MENU > HOME TRACKS keeps
 *                Felucca's HOME round (HOME, MIXER, CLOCK)
 *   PRESETS      the track's engine only: XEN on tracks 1..3, DRUM on track 4, its factory presets first, then the
 *                user presets made with it (slot order). The FAV and category lists filter that list further */

static uint8_t xen_home_pg;                              /* HOME's XEN page: 0 = page 1 (declared in ui.c too) */

/* HOME shows XEN's pages: the selected track plays XEN and the knobs are its own (not MENU > HOME LEVELS) */
static int xen_home_on(void) { return ui.home && !home_levels() && TSEL->eng_req % NENGINES == ENGI_XEN; }

/* SELECT on HOME (ui.c page_turn): the next or the last XEN page; 0 past either end (Felucca's round goes on) */
static int xen_home_turn(int32_t dir)
{
    int32_t p = (int32_t)xen_home_pg + (dir > 0 ? 1 : -1);
    if (p < 0 || p >= (int32_t)XEN_HOME_NPAGES)
        return 0;
    xen_home_pg = (uint8_t)p;
    return 1;
}

/* KNOB k on HOME about to turn vp of track t (ui_input.c): S with LOCK on lets LOCK go (eng_xen.c xen_lock_release:
 * S from the S heard, so the detent is one step from it) and says so. AUTOMATION and the motion base see LOCK off, as
 * they see S; held LFO (MOMENTARY, mom) puts LOCK back with S when LFO is let go (no room for it: the turn as before) */
static void xen_knob_lock(track_t *t, const int16_t *vp, int momentary)
{
    if (vp != &t->p[P_E2] || !xen_s_locked(t))
        return;
    if (momentary) {
        if (mom.n >= MOM_N)
            return;
        mom.vp[mom.n] = &t->p[P_E6];
        mom.v[mom.n] = t->p[P_E6];
        mom.n++;
    }
    (void)xen_lock_release(t, P_E2);
    if (!momentary)
        (void)motion_capture(t, P_E6, 0);
    ui_message("LOCK OFF");
}

/* HOME's OVTN card while LOCK makes S follow R (ui_draw.c): it shows R's value, the S heard, with a lock */
static int xen_card_locked(const int16_t *vp) { return xen_home_on() && vp == &TSEL->p[P_E2] && xen_s_locked(TSEL); }

/* HOME's views (xen_view, declared in ui.c: XV_DISS at power-on) */
enum { XV_DISS, XV_OVT, XV_SCOPE, XV_SPEC, XV_SGRAM, XV_COUNT };
static const char *const XV_NAME[XV_COUNT] = {"DISSONANCE", "OVERTONES", "SCOPE", "SPECTRUM", "SPECTROGRAM"};

/* the view drawn: DISSONANCE and OVERTONES are XEN's (another engine: the SCOPE) */
static uint32_t xen_view_cur(void)
{
    uint32_t v = xen_view % XV_COUNT;
    return v < XV_SCOPE && TSEL->eng_req % NENGINES != ENGI_XEN ? XV_SCOPE : v;
}

/* HOME tapped (ui.c home_tap): on HOME the next view, its name shown; from another page HOME. 0: Felucca's round
 * (MENU > HOME TRACKS: no view to step) */
static int xen_home_tap(void)
{
    uint32_t v;
    if (home_tracks())
        return 0;
    if (!ui.home) {
        go_home();
        return 1;
    }
    v = xen_view_cur() + 1u;
    if (v >= XV_COUNT)
        v = TSEL->eng_req % NENGINES == ENGI_XEN ? XV_DISS : XV_SCOPE;
    xen_view = (uint8_t)v;
    ui_message(XV_NAME[v]);
    ui.force = 1;
    return 1;
}

/* the engine PRESETS lists for the selected track */
static uint32_t xen_list_engine(void) { return song.sel < NTRK - 1u ? ENGI_XEN : ENGI_DRUM; }

/* the used user presets of engine e in the slots before `upto` */
static uint32_t xen_user_n(uint32_t e, uint32_t upto)
{
    uint32_t k, n = 0;
    for (k = 0; k < upto && k < UP_SLOTS; k++)
        n += up_used(k) && up_engine(k) == e;
    return n;
}

/* preset_all_pos for the Xenosynth: the selected track's sound in its engine's list (total: not in it) */
static uint32_t xen_all_pos(uint32_t *total)
{
    uint32_t e = xen_list_engine(), np = preset_shown(e), u = user_of(TSEL);
    const engine_t *en = ENGINES[e];
    *total = np + xen_user_n(e, UP_SLOTS);
    if (TSEL->eng_req % NENGINES != e)
        return *total;
    if (u < UP_SLOTS)
        return up_used(u) && up_engine(u) == e ? np + xen_user_n(e, u) : *total;
    return np ? preset_rank(en, preset_orig(en, TSEL->preset % en->npresets)) : *total;
}

/* preset_all_at for the Xenosynth: entry n of that list -> its engine, *k its preset (NENGINES: user preset *k) */
static uint32_t xen_all_at(uint32_t n, uint32_t *k)
{
    uint32_t e = xen_list_engine(), np = preset_shown(e), i;
    if (n >= np) {
        n -= np;
        for (i = 0; i < UP_SLOTS; i++)
            if (up_used(i) && up_engine(i) == e && !n--) {
                *k = i;
                return NENGINES;
            }
        *k = UP_SLOTS;
        return NENGINES;
    }
    for (i = 0; preset_orig(ENGINES[e], i) != i || n--; i++)    /* the n-th shown preset */
        ;
    *k = i;
    return e;
}
