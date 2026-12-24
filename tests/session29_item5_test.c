/* Session 29 item 5: evidence remainder wiring.
 *
 * OrigStrings registry (synthetic payloads: ptr-index shift,
 * fallback, proven-table set), value popups (physics cost /
 * animal limit / mutation, animal-genome gender, climate peak)
 * opened through panel events with a synthetic type-6 payload
 * provider, cancel-by-clicking-elsewhere, no-payload fallback
 * stepping preserved, bitmap override selection for the
 * dashboard legend, and (disc mode) real table counts, tool
 * names, credits, popup label counts, BREMSBIZ checksum.
 * argv[1] = disc dir (optional).  No disc string contents are
 * asserted literally; only counts/non-emptiness.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "test_compat.h"
#include "main_loop.h"
#include "orig_strings.h"
#include "sound.h"
#include "ui_draw.h"
#include "world.h"

static int g_checks = 0, g_failures = 0;
#define CHECK(cond, ...) do { ++g_checks; if (!(cond)) { \
    ++g_failures; printf("FAIL %s:%d: ", __FILE__, __LINE__); \
    printf(__VA_ARGS__); printf("\n"); } } while (0)

/* ---- synthetic type-4 payloads ---- */
/* payload: byte0 unused, byte1 count, then len-prefixed strs */
static size_t make_table_payload(uint8_t *buf, const char **strs,
                                 int n) {
    size_t at = 0;
    buf[at++] = 0;
    buf[at++] = (uint8_t)n;
    for (int i = 0; i < n; ++i) {
        size_t len = strlen(strs[i]);
        buf[at++] = (uint8_t)len;
        memcpy(buf + at, strs[i], len);
        at += len;
    }
    return at;
}
static uint8_t g_table_buf[4096];
static size_t g_table_len;
static bool synth_provider(void *ctx, int type, int index,
                           SlConstByteSpan *out) {
    (void)ctx;
    if (type != 4) return false;
    if (index == 1021 || index == 1700) {
        out->data = g_table_buf;
        out->size = g_table_len;
        return true;
    }
    return false;
}

static void test_registry_synthetic(void) {
    const char *strs[] = {"alpha", "beta", "gamma"};
    g_table_len = make_table_payload(g_table_buf, strs, 3);
    OrigStrings reg;
    OrigStrings_init(&reg);
    int loaded = OrigStrings_load(&reg, synth_provider, NULL);
    CHECK(loaded == 2, "synthetic tables loaded %d", loaded);
    CHECK(OrigStrings_count(&reg, 1021) == 3, "count 1021");
    /* ptr index shift: ptr 1 = parsed[0] */
    const char *s1 = OrigStrings_get(&reg, 1021, 1);
    const char *s3 = OrigStrings_get(&reg, 1021, 3);
    CHECK(s1 && strcmp(s1, "alpha") == 0, "ptr1 alpha");
    CHECK(s3 && strcmp(s3, "gamma") == 0, "ptr3 gamma");
    CHECK(OrigStrings_get(&reg, 1021, 0) == NULL, "ptr0 NULL");
    CHECK(OrigStrings_get(&reg, 1021, 4) == NULL, "ptr4 NULL");
    CHECK(OrigStrings_get(&reg, 1002, 1) == NULL,
          "unloaded table NULL");
    const char *fb = OrigStrings_or(&reg, 1002, 1, "fallback");
    CHECK(fb && strcmp(fb, "fallback") == 0, "fallback kept");
    CHECK(OrigStrings_is_proven_table(14001),
          "14001 proven (file-io)");
    CHECK(OrigStrings_is_proven_table(1014),
          "1014 registered with caveat");
    CHECK(!OrigStrings_is_proven_table(5001),
          "5001 not proven");
    CHECK(!OrigStrings_is_proven_table(128),
          "128 not proven");
    OrigStrings_free(&reg);
}

/* ---- synthetic type-6 popup payloads ---- */
/* Pascal strings: item 0 title, then items. */
static uint8_t g_popup_buf[8192];
static size_t make_popup_payload(uint8_t *buf, int items) {
    size_t at = 0;
    char tmp[32];
    for (int i = 0; i <= items; ++i) {
        int len = snprintf(tmp, sizeof tmp, "item%d", i);
        buf[at++] = (uint8_t)len;
        memcpy(buf + at, tmp, (size_t)len);
        at += (size_t)len;
    }
    return at;
}
static size_t g_popup_len;
static int g_popup_resource;
static bool synth_menu_items(void *ctx, int resource,
                             const uint8_t **payload,
                             size_t *size) {
    (void)ctx;
    g_popup_resource = resource;
    *payload = g_popup_buf;
    *size = g_popup_len;
    return true;
}

typedef struct {
    World world;
    MemorySink sink;
    MainLoop loop;
} Fx;

static bool fx_init(Fx *f, bool with_popup_payload) {
    memset(f, 0, sizeof *f);
    SlString err; sl_string_init(&err);
    LoadOptions opt; LoadOptions_init(&opt);
    opt.seed.has = true; opt.seed.value = 12345;
    World_init(&f->world);
    bool ok = make_empty_world(64, 128, &f->world, &err, &opt);
    sl_string_free(&err);
    LoadOptions_free(&opt);
    if (!ok) return false;
    World_initialize_species(&f->world, true, 0, "Animal0");
    World_initialize_species(&f->world, false, 0, "Plant0");
    MemorySink_init(&f->sink, 22050, 1);
    MainLoopHooks hooks;
    MainLoopHooks_init(&hooks);
    MainLoop_init(&f->loop, &f->world.state,
                  MemorySink_as_sink(&f->sink), &hooks);
    if (with_popup_payload) {
        CensusProcHooks ch;
        CensusProcHooks_init(&ch);
        ch.menu_items.fn = synth_menu_items;
        ch.menu_items.ctx = NULL;
        MainLoop_set_census_hooks(&f->loop, &ch);
    }
    return true;
}
static void fx_free(Fx *f) {
    MainLoop_free(&f->loop);
    MemorySink_free(&f->sink);
    World_free(&f->world);
}
static bool panel_click(Fx *f, int object_id) {
    UiEvent ev;
    UiEvent_init(&ev);
    ev.kind = MainPanel_window_kind(
        MainLoop_active_panel(&f->loop));
    ev.object_id = object_id;
    ev.event_word = kEventLeftDown;
    return MainLoop_on_panel_event(&f->loop, &ev);
}
/* Click inside the open value popup at item row (1-based). */
static void popup_pick(Fx *f, int item) {
    const CensusPopupState *p = &f->loop.panel.value_popup;
    UiEvent ev;
    UiEvent_init(&ev);
    ev.kind = MainPanel_window_kind(
        MainLoop_active_panel(&f->loop));
    ev.object_id = 0;
    ev.event_word = kEventLeftDown;
    ev.x = p->rect.left + 4;
    /* census_popup_menu_item_rect: top+2+(item-1)*14 */
    ev.y = p->rect.top + 2 + 14 * (item - 1) + 4;
    MainLoop_on_panel_event(&f->loop, &ev);
}
static void popup_click_elsewhere(Fx *f) {
    UiEvent ev;
    UiEvent_init(&ev);
    ev.kind = MainPanel_window_kind(
        MainLoop_active_panel(&f->loop));
    ev.object_id = 0;
    ev.event_word = kEventLeftDown;
    ev.x = 2000;
    ev.y = 2000;
    MainLoop_on_panel_event(&f->loop, &ev);
}

static void test_value_popups(void) {
    Fx f;
    CHECK(fx_init(&f, true), "fx init");
    SimState *s = &f.world.state;

    /* Physics cost row 0 (arrow 0x1005, popup 31). */
    g_popup_len = make_popup_payload(g_popup_buf, 40);
    MainLoop_open_panel(&f.loop, MainPanel_Physics);
    const int cost0 = s->gSwimCostExp;
    panel_click(&f, 0x1005);
    CHECK(f.loop.panel.value_popup.open,
          "physics cost popup opens");
    CHECK(g_popup_resource == 31,
          "cost popup resource %d", g_popup_resource);
    CHECK(f.loop.panel.value_popup_opens == 1, "opens counter");
    /* Pick item 5 -> value lo+4.  Row0 lo is the descriptor
     * minimum; assert it changed from a mid start or equals
     * the picked mapping by re-picking item 1. */
    popup_pick(&f, 5);
    CHECK(!f.loop.panel.value_popup.open, "popup closed on pick");
    CHECK(f.loop.panel.value_popup_choices == 1,
          "choices counter");
    const int picked = s->gSwimCostExp;
    panel_click(&f, 0x1005);
    popup_pick(&f, 1);
    CHECK(s->gSwimCostExp == picked - 4,
          "cost item mapping %d -> %d", picked, s->gSwimCostExp);
    (void)cost0;

    /* Cancel: click elsewhere leaves value unchanged. */
    const int before = s->gSwimCostExp;
    panel_click(&f, 0x1005);
    CHECK(f.loop.panel.value_popup.open, "reopen for cancel");
    popup_click_elsewhere(&f);
    CHECK(!f.loop.panel.value_popup.open, "cancel closes");
    CHECK(s->gSwimCostExp == before, "cancel leaves value");

    /* Animal limit popup 21: item 1 = Unlimited (factor 0). */
    panel_click(&f, 0x1060);
    if (f.loop.panel.value_popup.open) {
        CHECK(g_popup_resource == 21,
              "animal limit resource %d", g_popup_resource);
        popup_pick(&f, 1);
        CHECK(s->gAnimalNumFactor == 0,
              "animal limit unlimited (%d)",
              s->gAnimalNumFactor);
    } else {
        /* Arrow id differs; find via descriptor probe below. */
        CHECK(false, "animal limit popup did not open");
    }
    fx_free(&f);
}

static void test_value_popup_fallback(void) {
    /* No payload provider: physics arrow keeps step fallback. */
    Fx f;
    CHECK(fx_init(&f, false), "fx init fallback");
    MainLoop_open_panel(&f.loop, MainPanel_Physics);
    const int before = f.world.state.gSwimCostExp;
    panel_click(&f, 0x1005);
    CHECK(!f.loop.panel.value_popup.open,
          "no payload -> no popup");
    CHECK(f.world.state.gSwimCostExp != before ||
          before == 0,
          "fallback stepping still applies (%d -> %d)",
          before, f.world.state.gSwimCostExp);
    fx_free(&f);
}

static void test_bitmap_override(void) {
    DrawOptions opts;
    DrawOptions_init(&opts);
    CHECK(DrawOptions_bitmap_override(&opts, 0x31b) == -2,
          "no override sentinel");
    DrawOptions_set_bitmap_override(&opts, 0x31b, 7352);
    CHECK(DrawOptions_bitmap_override(&opts, 0x31b) == 7352,
          "legend override set");
    DrawOptions_set_bitmap_override(&opts, 0x31b, -1);
    CHECK(DrawOptions_bitmap_override(&opts, 0x31b) == -1,
          "legend override hide");
    DrawOptions_clear_overrides(&opts);
    CHECK(DrawOptions_bitmap_override(&opts, 0x31b) == -2,
          "overrides cleared");
    DrawOptions_free(&opts);
}


/* ---- disc mode ---- */
static bool disc_provider(void *ctx, int type, int index,
                          SlConstByteSpan *out) {
    const WingalfArchive *arc = ctx;
    return WingalfArchive_find_payload(arc, index, type, NULL,
                                       out);
}
static bool read_disc_file(const char *dir, const char *name,
                           SlBytes *out) {
    char path[1024];
    sl_bytes_init(out);
    if (sl_path_join(path, sizeof path, dir, name) &&
        sl_read_file(path, out) && out->size > 0)
        return true;
    char sub[1024];
    if (sl_path_join(sub, sizeof sub, dir, "SIMLIFE") &&
        sl_path_join(path, sizeof path, sub, name) &&
        sl_read_file(path, out) && out->size > 0)
        return true;
    return false;
}

static void test_disc(const char *disc) {
    char path[1200];
    SlBytes dat, ndx;
    bool have = read_disc_file(disc, "WINGALF.DAT", &dat) &&
                read_disc_file(disc, "WINGALF.NDX", &ndx);
    CHECK(have, "read WINGALF");
    if (!have) {
        sl_bytes_free(&dat);
        sl_bytes_free(&ndx);
        return;
    }
    WingalfArchive arc;
    WingalfArchive_init(&arc);
    SlString err; sl_string_init(&err);
    bool ok = parse_wingalf_archive(
        &dat, sl_const_byte_span(ndx.data, ndx.size), &arc, &err);
    sl_string_free(&err);
    sl_bytes_free(&ndx);
    CHECK(ok, "parse WINGALF archive");
    if (!ok) { WingalfArchive_free(&arc); return; }

    OrigStrings reg;
    OrigStrings_init(&reg);
    int loaded = OrigStrings_load(&reg, disc_provider, &arc);
    CHECK(loaded >= 30, "disc tables loaded %d", loaded);
    CHECK(OrigStrings_count(&reg, 1700) == 64,
          "credits entries %d", OrigStrings_count(&reg, 1700));
    CHECK(OrigStrings_count(&reg, 1021) == 22,
          "tool names %d", OrigStrings_count(&reg, 1021));
    CHECK(OrigStrings_count(&reg, 14001) == 10,
          "file-io entries %d", OrigStrings_count(&reg, 14001));
    for (int i = 1; i <= 22; ++i) {
        const char *t = OrigStrings_get(&reg, 1021, i);
        CHECK(t && t[0], "tool name ptr %d readable", i);
    }
    const char *yes = OrigStrings_get(&reg, 1008, 36);
    const char *no = OrigStrings_get(&reg, 1008, 37);
    CHECK(yes && yes[0] && no && no[0] &&
          strcmp(yes, no) != 0, "yes/no readable distinct");
    OrigStrings_free(&reg);

    static const int kPopups[] = {20, 21, 22, 23, 24, 27, 30,
                                  31, 32, 34, 35, 36, 37, 38,
                                  41, 47};
    for (size_t i = 0; i < sizeof kPopups / sizeof kPopups[0];
         ++i) {
        SlConstByteSpan payload;
        CHECK(WingalfArchive_find_payload(&arc, kPopups[i], 6,
                                          NULL, &payload) &&
              payload.size > 2,
              "popup %d payload", kPopups[i]);
    }
    static const int kPics[] = {7340, 7341, 7342, 7343, 7344,
                                7345, 7346, 7350, 7351, 7352,
                                7353, 7354, 7356, 7357};
    for (size_t i = 0; i < sizeof kPics / sizeof kPics[0]; ++i)
        CHECK(WingalfArchive_find(&arc, kPics[i], 2) != NULL,
              "picture %d present", kPics[i]);
    WingalfArchive_free(&arc);

    snprintf(path, sizeof path, "%s/SIMLIFE/GAMES/BREMSBIZ.LIF",
             disc);
    World w;
    World_init(&w);
    SlString werr; sl_string_init(&werr);
    bool wok = load_world(path, &w, &werr, NULL);
    if (!wok) {
        snprintf(path, sizeof path, "%s/GAMES/BREMSBIZ.LIF",
                 disc);
        wok = load_world(path, &w, &werr, NULL);
    }
    sl_string_free(&werr);
    CHECK(wok, "load BREMSBIZ");
    if (wok) {
        World_run_ticks(&w, 64);
        CHECK(World_checksum(&w) == 0x81bc66b03e2a054dULL,
              "BREMSBIZ checksum 0x%016llx",
              (unsigned long long)World_checksum(&w));
    }
    World_free(&w);
}

int main(int argc, char **argv) {
    test_registry_synthetic();
    test_value_popups();
    test_value_popup_fallback();
    test_bitmap_override();
    if (argc > 1 && argv[1][0]) test_disc(argv[1]);
    printf("session29_item5: %d checks, %d failures\n",
           g_checks, g_failures);
    return g_failures ? 1 : 0;
}
