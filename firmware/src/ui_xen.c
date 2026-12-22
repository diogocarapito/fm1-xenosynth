/* SPDX-License-Identifier: GPL-3.0-only */
/* FM-1 Xenosynth's controls (docs/xenosynth/SPEC.md, "Tech spec: UI and control changes"), built with
 * FELUCCA_XENOSYNTH: ui.c includes this after its state, so the few hooks in ui.c, ui_input.c and ui_draw.c stay one
 * line each and Felucca's own files stay close to upstream.
 *   HOME pages   SELECT steps XEN's pages (eng_xen.c XEN_HOME_PAGES, four parameter ids a page) on HOME, round;
 *                HOME itself opens page 1, the one with the tuning and the timbre
 *   PRESETS      the track's engine only: XEN on tracks 1..3, DRUM on track 4, its factory presets first, then the
 *                user presets made with it (slot order). The FAV and category lists filter that list further */

static uint8_t xen_home_pg;                              /* HOME's XEN page: 0 = page 1 (declared in ui.c too) */

/* HOME shows XEN's pages: the selected track plays XEN and the knobs are its own (not MENU > HOME LEVELS) */
static int xen_home_on(void) { return ui.home && !home_levels() && TSEL->eng_req % NENGINES == ENGI_XEN; }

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
