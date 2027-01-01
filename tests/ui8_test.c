/* Session-8 slice D tests: UI drawing layer (src/ui_draw.h).
 * Synthetic checks always run; with argv[1] = user-supplied
 * SIMLIFE dir (or disc root containing SIMLIFE/) the disc
 * WINGALF/fonts are drawn and counted (aggregates + checksums
 * only -- no asset text is asserted or printed).
 *
 * Reinstated session 9 (notes/session9_quarantine.md): converted
 * from the quarantined C++ original.  The disc-path segfault was
 * Framebuffer::fill_rect passing a reversed (negative-size)
 * range to std::fill for rects entirely past the framebuffer
 * edge; that clip guard was fixed in the C conversion
 * (src/render.c) and this test is its regression cover.  One
 * test bug fixed, no coverage removed: the synthetic LZSS match
 * byte was 0x22, encoding ring pos 0x2ee (spaces), not the
 * intended 0xfee; 0xf2 encodes pos 0xfee, len 5. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ui_draw.h"
#include "dialog_render.h"
#include "help_viewer.h"
#include "lifetutor.h"

static int checks = 0, failures = 0;
#define CHECK(cond) do { ++checks; if (!(cond)) { ++failures; \
    printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); } } while (0)

static size_t count_not(const Framebuffer *fb, uint8_t color) {
    size_t n = 0;
    for (size_t i = 0; i < fb->pixels.size; ++i)
        if (fb->pixels.data[i] != color) ++n;
    return n;
}
static bool bytes_eq(const SlBytes *b, const uint8_t *want, size_t n) {
    return b->size == n && (n == 0 || memcmp(b->data, want, n) == 0);
}

/* --- LZSS / picture decode synthetic ------------------------------ */
static void test_lzss_and_pictures(void) {
    /* Literal "AB", then match pos=0xfee len=5 -> "ABABA" ring
     * copy.  Match encoding: low byte 0xee, high nibble 0xf
     * (pos high), low nibble 2 (len 2+3). */
    static const uint8_t stream[] = {0x03, 'A', 'B', 0xee, 0xf2};
    SlBytes out; sl_bytes_init(&out);
    CHECK(lzss_unpack(sl_const_byte_span(stream, sizeof stream), 7,
                      &out));
    CHECK(bytes_eq(&out, (const uint8_t *)"ABABABA", 7));
    sl_bytes_free(&out);
    static const uint8_t truncated[] = {0xff, 'x'};
    sl_bytes_init(&out);
    CHECK(!lzss_unpack(sl_const_byte_span(truncated, sizeof truncated),
                       8, &out));
    sl_bytes_free(&out);

    /* header(depth, w, h): 12-byte picture header. */
    {
        /* Raw DIB 4x2 bottom-up: bottom row 0x12,0x34 top
         * 0x56,0x78. */
        uint8_t p[20] = {0};
        p[2] = 0x84; p[8] = 4; p[10] = 2;
        static const uint8_t rows[] = {0x12, 0x34, 0, 0,
                                       0x56, 0x78, 0, 0};
        memcpy(p + 12, rows, sizeof rows);
        Picture pic; Picture_init(&pic);
        CHECK(decode_picture(sl_const_byte_span(p, sizeof p), 0x08,
                             &pic));
        CHECK(pic.width == 4 && pic.height == 2);
        static const uint8_t want[] = {5, 6, 7, 8, 1, 2, 3, 4};
        CHECK(bytes_eq(&pic.pixels, want, sizeof want));
        Picture_free(&pic);
    }
    {
        /* Planar 8x1: planes p0=0x01 p1=0x02 p2=0x04 p3=0x08
         * -> pixel7 = 0, pixel4..7 values 8,4,2,1 at x=4..7. */
        uint8_t p[16] = {0};
        p[2] = 0x04; p[8] = 8; p[10] = 1;
        static const uint8_t planes[] = {0x01, 0x02, 0x04, 0x08};
        memcpy(p + 12, planes, sizeof planes);
        Picture pic; Picture_init(&pic);
        CHECK(decode_picture(sl_const_byte_span(p, sizeof p), 0x08,
                             &pic));
        static const uint8_t want[] = {0, 0, 0, 0, 8, 4, 2, 1};
        CHECK(bytes_eq(&pic.pixels, want, sizeof want));
        Picture_free(&pic);
    }
    {
        /* Packed record: u16 size + LZSS literals of a raw
         * picture. */
        uint8_t raw[16] = {0};
        raw[2] = 0x84; raw[8] = 2; raw[10] = 1;
        raw[12] = 0x9a;
        SlBytes packed; sl_bytes_init(&packed);
        sl_bytes_push(&packed, (uint8_t)sizeof raw);
        sl_bytes_push(&packed, 0);
        for (size_t i = 0; i < sizeof raw; i += 8) {
            sl_bytes_push(&packed, 0xff);
            for (size_t j = i; j < sizeof raw && j < i + 8; ++j)
                sl_bytes_push(&packed, raw[j]);
        }
        Picture pic; Picture_init(&pic);
        CHECK(decode_picture(
            sl_const_byte_span(packed.data, packed.size), 0x05, &pic));
        static const uint8_t want[] = {9, 10};
        CHECK(bytes_eq(&pic.pixels, want, sizeof want));
        Picture_free(&pic);
        sl_bytes_free(&packed);
    }
    {
        static const uint8_t tiny[] = {1, 2, 3};
        Picture pic; Picture_init(&pic);
        CHECK(!decode_picture(sl_const_byte_span(tiny, sizeof tiny),
                              0x08, &pic));
        Picture_free(&pic);
    }
}

/* --- Synthetic window draw + hit registration + click ------------- */
static void make_obj(ObjectDef *o, int index, int type, int l, int t,
                     int r, int b, uint8_t flags,
                     const uint8_t *tail, size_t tail_size) {
    ObjectDef_init(o);
    o->index = index;
    o->type = (uint8_t)type;
    o->flags24 = flags;
    sl_bytes_append(&o->tail, tail, tail_size);
    o->client_rect[0] = (int16_t)l;
    o->client_rect[1] = (int16_t)t;
    o->client_rect[2] = (int16_t)r;
    o->client_rect[3] = (int16_t)b;
    o->rect_resolved = true;
}

typedef struct {
    int clicked_id;
    int gauge_id;
} ClickCtx;
static void click_ui_event(void *ctx, const UiEvent *ev) {
    ((ClickCtx *)ctx)->clicked_id = ev->object_id;
}
static void click_gauge_event(void *ctx, int id, int x, int y) {
    (void)x; (void)y;
    ((ClickCtx *)ctx)->gauge_id = id;
}
static void click_at(GameInputHandler *handler, int x, int y) {
    Win16Msg msg; Win16Msg_init(&msg);
    msg.message = kWmLButtonDown;
    Win16InputAction action; Win16InputAction_init(&action);
    action.kind = Win16InputActionKind_MouseButton;
    action.message = msg.message;
    action.x = x;
    action.y = y;
    action.button = 1;
    action.down = true;
    GameInputHandler_handle(handler, &msg, &action);
}

static void test_synthetic_window_click(void) {
    WindowDef w; WindowDef_init(&w);
    w.index = 4;  /* edit ribbon kind (tool routing not used here) */
    w.rect[0] = 0; w.rect[1] = 0; w.rect[2] = 199; w.rect[3] = 99;
    const uint8_t vis = kFlagVisible;
    const uint8_t sel = (uint8_t)(kFlagVisible | kFlagSelectable);
    {
        static const uint8_t tail[] = {9, 9, 2};
        ObjectDef o;
        make_obj(&o, 0, 0, 0, 0, 199, 99, vis, tail, sizeof tail);
        SL_VEC_PUSH(w.objects, o);
    }
    {
        /* Button id 0x401, auto-toggle, font 1, inline text. */
        static const uint8_t tail[] = {9, 9, 1, 0, 'O', 'K', 0};
        ObjectDef o;
        make_obj(&o, 1, 5, 10, 10, 69, 29,
                 (uint8_t)(sel | kFlagAutoToggle), tail, sizeof tail);
        SL_VEC_PUSH(w.objects, o);
    }
    {
        /* Gauge id 0x402, value 512/1024. */
        static const uint8_t tail[] = {13, 13, 0, 0, 0, 0, 0, 2, 0, 0};
        ObjectDef o;
        make_obj(&o, 2, 0x17, 10, 50, 109, 59, sel, tail, sizeof tail);
        SL_VEC_PUSH(w.objects, o);
    }
    {
        /* Format text id 0x403 with override; missing bitmap
         * 0x404. */
        static const uint8_t fmt_tail[] = {9, 9, 1, 0, 0, 0, 0, 0,
                                           '%', 's', 0};
        ObjectDef o;
        make_obj(&o, 3, 0x10, 120, 10, 189, 29, vis, fmt_tail,
                 sizeof fmt_tail);
        SL_VEC_PUSH(w.objects, o);
        static const uint8_t bmp_tail[] = {9, 9, 0x34, 0x12};
        make_obj(&o, 4, 6, 120, 50, 139, 69, sel, bmp_tail,
                 sizeof bmp_tail);
        SL_VEC_PUSH(w.objects, o);
    }
    {
        /* Invisible object must be skipped. */
        static const uint8_t tail[] = {9, 9, 0};
        ObjectDef o;
        make_obj(&o, 5, 2, 0, 0, 10, 10, 0, tail, sizeof tail);
        SL_VEC_PUSH(w.objects, o);
    }

    DrawContext ctx; DrawContext_init(&ctx);
    /* Synthetic win_colors: entry 9 black-on-grey, 13
     * red-on-grey. */
    SL_VEC_RESIZE(ctx.colors.entries, 25);
    for (size_t i = 0; i < ctx.colors.entries.size; ++i)
        ColorEntry_init(&ctx.colors.entries.data[i]);
    ctx.colors.entries.data[9].fg = 0;
    ctx.colors.entries.data[9].bg = 8;
    ctx.colors.entries.data[13].fg = 9;
    ctx.colors.entries.data[13].bg = 8;
    DrawOptions_set_text_override(&ctx.options, 0x403, "Year 40");

    Framebuffer fb; Framebuffer_init(&fb, 200, 100, 8);
    DrawStats stats; DrawStats_init(&stats);
    HitRectVec hits; HitRectVec_init(&hits);
    draw_window(&fb, &ctx, &w, 0, 0, &stats, &hits);
    CHECK(stats.windows_drawn == 1);
    CHECK(stats.objects_seen == 6);
    CHECK(stats.objects_visible == 5);
    CHECK(stats.objects_skipped_invisible == 1);
    CHECK(stats.buttons_drawn == 1);
    CHECK(stats.gauges_drawn == 1);
    CHECK(stats.bitmaps_missing == 1);
    CHECK(stats.hit_rects == 5);
    CHECK(count_not(&fb, 8) > 500);
    /* Gauge fill: left half of track is fg colour 9. */
    uint8_t px = 0;
    CHECK(Framebuffer_get_pixel(&fb, 20, 54, &px) && px == 9);

    /* Determinism + PPM dump. */
    Framebuffer fb2; Framebuffer_init(&fb2, 200, 100, 8);
    draw_window(&fb2, &ctx, &w, 0, 0, NULL, NULL);
    CHECK(Framebuffer_checksum(&fb) == Framebuffer_checksum(&fb2));
    Palette palette; default_palette(&palette);
    SlBytes ppm; sl_bytes_init(&ppm);
    Framebuffer_ppm_bytes(&fb, &palette, &ppm);
    CHECK(ppm.size > 15 && ppm.data[0] == 'P' && ppm.data[1] == '6');
    const char *ppm_path = "/tmp/simlife_ui8_synth.ppm";
    CHECK(Framebuffer_write_ppm(&fb, ppm_path, &palette));
    SlBytes on_disk; sl_bytes_init(&on_disk);
    CHECK(sl_read_file(ppm_path, &on_disk) &&
          on_disk.size == ppm.size);
    sl_bytes_free(&on_disk);
    printf("synthetic window checksum %016llx ppm %s\n",
           (unsigned long long)Framebuffer_checksum(&fb), ppm_path);
    sl_bytes_free(&ppm);
    Framebuffer_free(&fb2);

    /* Register drawn hits and click the button centre. */
    SimState sim; SimState_init(&sim);
    ClickCtx click = {-1, -1};
    InputHooks hooks; InputHooks_init(&hooks);
    hooks.ui_event.fn = click_ui_event; hooks.ui_event.ctx = &click;
    hooks.gauge_event.fn = click_gauge_event;
    hooks.gauge_event.ctx = &click;
    GameInputHandler handler;
    GameInputHandler_init(&handler, &sim, &hooks);
    CHECK(register_drawn_objects(&handler, &hits, false) == 5);
    GameInputHandler_set_edit_mode(&handler, true); /* session 49 */
    click_at(&handler, 40, 20);  /* button centre */
    CHECK(click.clicked_id == 0x401);
    bool button_selected = false;
    for (size_t i = 0; i < handler.objects.size; ++i)
        if (handler.objects.data[i].id == 0x401)
            button_selected = handler.objects.data[i].selected;
    CHECK(button_selected);  /* auto-toggle flipped on */
    click_at(&handler, 60, 54);           /* gauge centre */
    CHECK(click.gauge_id == 0x402);
    click.clicked_id = -1;
    click_at(&handler, 195, 95);  /* frame only: not selectable */
    CHECK(click.clicked_id == -1);

    GameInputHandler_free(&handler);
    HitRectVec_free(&hits);
    DrawStats_free(&stats);
    Framebuffer_free(&fb);
    DrawContext_free(&ctx);
    WindowDef_free(&w);
}

static void init_species(SpeciesSlot *species, int n, int color_base) {
    for (int i = 0; i < n; ++i) {
        SpeciesSlot_init(&species[i]);
        char name[16];
        snprintf(name, sizeof name, "Sp%d", i);
        sl_string_assign(&species[i].name, name);
        species[i].color = (uint8_t)(color_base + i % (color_base ? 14
                                                                  : 16));
        species[i].present = color_base ? true : (i % 3 != 0);
    }
}
static void free_species(SpeciesSlot *species, int n) {
    for (int i = 0; i < n; ++i) SpeciesSlot_free(&species[i]);
}

static void test_species_strip(void) {
    SpeciesSlot species[32];
    init_species(species, 32, 0);
    DrawContext ctx; DrawContext_init(&ctx);
    Framebuffer fb; Framebuffer_init(&fb, 220, 40, 8);
    DrawStats stats; DrawStats_init(&stats);
    HitRectVec hits; HitRectVec_init(&hits);
    draw_dashboard_species_strip(&fb, &ctx, RectI_make(2, 2, 205, 18),
                                 species, 32, /*scroll=*/5,
                                 /*selected=*/7, &stats, &hits, 0);
    CHECK(hits.size == 12);
    CHECK(hits.data[2].selected);  /* slot 2 = species 7 */
    CHECK(count_not(&fb, 8) > 1000);
    /* Scroll list variant. */
    Framebuffer fb2; Framebuffer_init(&fb2, 180, 120, 8);
    HitRectVec hits2; HitRectVec_init(&hits2);
    draw_species_scroll_list(&fb2, &ctx, RectI_make(2, 2, 177, 117),
                             species, 32, 10, 12, 18, &stats, &hits2,
                             0);
    CHECK(hits2.size == 6);
    CHECK(count_not(&fb2, 8) > 1000);
    HitRectVec_free(&hits2);
    Framebuffer_free(&fb2);
    HitRectVec_free(&hits);
    DrawStats_free(&stats);
    Framebuffer_free(&fb);
    DrawContext_free(&ctx);
    free_species(species, 32);
}

/* --- Disc validation ---------------------------------------------- */
static bool find_simlife_dir(const char *argv1, char *out, size_t cap) {
    char probe[1024];
    const char *candidates[4];
    char sub[1024];
    size_t n = 0;
    if (argv1) {
        candidates[n++] = argv1;
        snprintf(sub, sizeof sub, "%s/SIMLIFE", argv1);
        candidates[n++] = sub;
    }
    candidates[n++] = "work/disc/SIMLIFE";
    candidates[n++] = "../work/disc/SIMLIFE";
    for (size_t i = 0; i < n; ++i) {
        if (sl_path_join(probe, sizeof probe, candidates[i],
                         "WINGALF.DAT") &&
            sl_file_exists(probe)) {
            snprintf(out, cap, "%s", candidates[i]);
            return true;
        }
    }
    return false;
}

static void test_disc(const char *argv1) {
    char dir[1024];
    if (!find_simlife_dir(argv1, dir, sizeof dir)) {
        printf("disc data not found, skipping disc checks\n");
        return;
    }
    char path[1024];
    SlBytes dat, ndx;
    sl_bytes_init(&dat); sl_bytes_init(&ndx);
    if (sl_path_join(path, sizeof path, dir, "WINGALF.DAT"))
        sl_read_file(path, &dat);
    if (sl_path_join(path, sizeof path, dir, "WINGALF.NDX"))
        sl_read_file(path, &ndx);
    CHECK(dat.size > 0 && ndx.size > 0);

    WingalfArchive archive; WingalfArchive_init(&archive);
    SlString error; sl_string_init(&error);
    /* parse_wingalf_archive steals dat. */
    CHECK(parse_wingalf_archive(
        &dat, sl_const_byte_span(ndx.data, ndx.size), &archive,
        &error));
    CHECK(archive.records.size == 1336);

    WingalfWindows windows; WingalfWindows_init(&windows);
    CHECK(parse_wingalf_windows(
        sl_const_byte_span(archive.dat.data, archive.dat.size),
        sl_const_byte_span(ndx.data, ndx.size), &windows, &error));
    CHECK(windows.windows.size == 56);
    CHECK(WingalfWindows_object_count(&windows) == 1254);
    recalc_windows(&windows, false);
    sl_string_free(&error);
    sl_bytes_free(&ndx);
    sl_bytes_free(&dat);  /* stolen/empty; safe */

    DrawContext ctx; DrawContext_init(&ctx);
    ctx.archive = &archive;
    parse_win_colors(&archive, true, &ctx.colors);
    CHECK(ctx.colors.entries.size == 25);
    load_ui_fonts(dir, &ctx.fonts);
    CHECK(UiFonts_loaded_count(&ctx.fonts) == 9);  /* FONT1-7 + Gaia */
    printf("disc: colors %zu fonts %d\n", ctx.colors.entries.size,
           UiFonts_loaded_count(&ctx.fonts));

    /* Every type-2 picture decodes. */
    int pics = 0, pics_ok = 0, packed = 0;
    for (size_t i = 0; i < archive.records.size; ++i) {
        const ArchiveRecord *r = &archive.records.data[i];
        if (r->type != 2) continue;
        ++pics;
        if (r->flags == 0x05) ++packed;
        Picture pic; Picture_init(&pic);
        if (decode_picture(WingalfArchive_payload(&archive, r),
                           r->flags, &pic))
            ++pics_ok;
        Picture_free(&pic);
    }
    printf("disc pictures %d/%d decoded, %d packed\n", pics_ok, pics,
           packed);
    CHECK(pics == 310 && pics_ok == pics && packed == 28);

    /* Draw all 56 windows individually at authoring origin.
     * This is the loop that segfaulted pre-conversion: windows
     * placed partly/wholly past the 640x480 edge produced
     * reversed fill_rect ranges. */
    DrawStats total; DrawStats_init(&total);
    for (size_t i = 0; i < windows.windows.size; ++i) {
        const WindowDef *w = &windows.windows.data[i];
        Framebuffer fb; Framebuffer_init(&fb, 640, 480, 8);
        HitRectVec hits; HitRectVec_init(&hits);
        draw_window(&fb, &ctx, w, w->rect[0], w->rect[1], &total,
                    &hits);
        HitRectVec_free(&hits);
        Framebuffer_free(&fb);
    }
    printf(
        "disc all-windows: seen %d visible %d drawn %d invisible %d "
        "text %d bitmaps %d missing %d buttons %d gauges %d frames %d "
        "fills %d custom %d placeholders %d hits %d\n",
        total.objects_seen, total.objects_visible, total.objects_drawn,
        total.objects_skipped_invisible, total.text_drawn,
        total.bitmaps_drawn, total.bitmaps_missing, total.buttons_drawn,
        total.gauges_drawn, total.frames_drawn, total.fills_drawn,
        total.custom_areas, total.placeholders, total.hit_rects);
    CHECK(total.windows_drawn == 56);
    CHECK(total.objects_seen == 1254);
    CHECK(total.objects_visible == 1225);
    CHECK(total.hit_rects == 1225);
    CHECK(total.text_drawn > 300);
    CHECK(total.bitmaps_drawn > 200);
    CHECK(total.buttons_drawn > 100);
    /* 64 gauge objects in the archive, but one (window 30) is
     * invisible and correctly skipped: 63 drawn.  The
     * quarantined original expected 64; it segfaulted in the
     * draw loop above before ever reaching this check. */
    CHECK(total.gauges_drawn == 63);
    DrawStats_free(&total);

    /* Main screen composites + species strip + PPM + checksum. */
    SpeciesSlot species[32];
    init_species(species, 32, 1);
    Palette palette; default_palette(&palette);
    for (int mode_i = 0; mode_i < 2; ++mode_i) {
        MainScreenOptions opts; MainScreenOptions_init(&opts);
        opts.mode = mode_i == 0 ? MainMode_Map : MainMode_Edit;
        SL_VEC_RESIZE(opts.species, 32);
        for (int i = 0; i < 32; ++i) {
            SpeciesSlot_init(&opts.species.data[i]);
            sl_string_assign(&opts.species.data[i].name,
                             sl_string_cstr(&species[i].name));
            opts.species.data[i].color = species[i].color;
            opts.species.data[i].present = species[i].present;
        }
        opts.species_scroll = 4;
        opts.species_selected = 6;
        Framebuffer fb; Framebuffer_init(&fb, 640, 480, 8);
        DrawStats stats; DrawStats_init(&stats);
        HitRectVec hits; HitRectVec_init(&hits);
        draw_main_screen(&fb, &ctx, &windows, &opts, &stats, &hits);
        Framebuffer fb2; Framebuffer_init(&fb2, 640, 480, 8);
        draw_main_screen(&fb2, &ctx, &windows, &opts, NULL, NULL);
        CHECK(Framebuffer_checksum(&fb) == Framebuffer_checksum(&fb2));
        Framebuffer_free(&fb2);
        CHECK(count_not(&fb, 8) > 20000);
        const char *name = opts.mode == MainMode_Map ? "map" : "edit";
        char ppm_path[1024];
        snprintf(ppm_path, sizeof ppm_path, "/tmp/simlife_ui8_%s.ppm",
                 name);
        CHECK(Framebuffer_write_ppm(&fb, ppm_path, &palette));
        printf(
            "disc main-%s checksum %016llx nonbg %zu hits %zu drawn %d "
            "text %d bitmaps %d ppm %s\n",
            name, (unsigned long long)Framebuffer_checksum(&fb),
            count_not(&fb, 8), hits.size, stats.objects_drawn,
            stats.text_drawn, stats.bitmaps_drawn, ppm_path);

        /* Synthetic click on a drawn selectable control: pick the
         * topmost selectable hit whose centre resolves to
         * itself. */
        SimState sim; SimState_init(&sim);
        ClickCtx click = {-1, -1};
        InputHooks hooks; InputHooks_init(&hooks);
        hooks.ui_event.fn = click_ui_event; hooks.ui_event.ctx = &click;
        hooks.gauge_event.fn = click_gauge_event;
        hooks.gauge_event.ctx = &click;
        GameInputHandler handler;
        GameInputHandler_init(&handler, &sim, &hooks);
        register_drawn_objects(&handler, &hits, false);
        bool clicked = false;
        for (size_t hi = hits.size; hi-- > 0 && !clicked;) {
            const HitRect *hit = &hits.data[hi];
            if (!HitRect_selectable(hit) || RectI_empty(hit->rect))
                continue;
            const int cx = (hit->rect.left + hit->rect.right) / 2;
            const int cy = (hit->rect.top + hit->rect.bottom) / 2;
            if (cx < 0 || cy < 0 || cx >= 640 || cy >= 480) continue;
            UiObject *found =
                GameInputHandler_find_object(&handler, cx, cy, NULL);
            if (!found || found->id != hit->id) continue;
            click_at(&handler, cx, cy);
            CHECK(click.clicked_id == hit->id ||
                  click.gauge_id == hit->id);
            printf("disc main-%s click on drawn object 0x%x at %d,%d\n",
                   name, hit->id, cx, cy);
            clicked = true;
        }
        CHECK(clicked);
        GameInputHandler_free(&handler);
        HitRectVec_free(&hits);
        DrawStats_free(&stats);
        Framebuffer_free(&fb);
        MainScreenOptions_free(&opts);
    }
    free_species(species, 32);
    DrawContext_free(&ctx);
    WingalfWindows_free(&windows);
    WingalfArchive_free(&archive);
}

/* --- Session 13 slice 7: help viewer + tutor/dialog bodies ------ */
/* Synthetic WinHelp fixture built in-test; no original bytes. */
static void hv_put16(SlBytes *b, uint16_t v) {
    sl_bytes_push(b, (uint8_t)v);
    sl_bytes_push(b, (uint8_t)(v >> 8));
}
static void hv_put32(SlBytes *b, uint32_t v) {
    hv_put16(b, (uint16_t)v);
    hv_put16(b, (uint16_t)(v >> 16));
}
static void hv_set32(SlBytes *b, size_t off, uint32_t v) {
    b->data[off] = (uint8_t)v;
    b->data[off + 1] = (uint8_t)(v >> 8);
    b->data[off + 2] = (uint8_t)(v >> 16);
    b->data[off + 3] = (uint8_t)(v >> 24);
}
/* Append one internal file; returns its offset. */
static uint32_t hv_internal(SlBytes *file, const uint8_t *payload,
                            size_t size) {
    const uint32_t off = (uint32_t)file->size;
    hv_put32(file, (uint32_t)size + 9);
    hv_put32(file, (uint32_t)size);
    sl_bytes_push(file, 0);
    sl_bytes_append(file, payload, size);
    return off;
}
/* Build a complete .HLP with the given |Phrases and |TOPIC
 * payloads plus fixed synthetic |SYSTEM and |CTXOMAP. */
static void hv_build_ex(SlBytes *file, const uint8_t *phrases,
                        size_t phrases_size, const uint8_t *topic,
                        size_t topic_size, uint8_t minor,
                        uint8_t flags) {
    sl_bytes_clear(file);
    hv_put32(file, WINHELP_MAGIC);
    hv_put32(file, 0); /* directory offset, patched */
    hv_put32(file, 0xffffffffu);
    hv_put32(file, 0); /* file size, patched */
    const uint8_t system_payload[] = {0x6c, 0x03, minor, 0,
                                      1, 0, 0, 0, 0, 0, flags, 0};
    const uint32_t system_off =
        hv_internal(file, system_payload, sizeof system_payload);
    const uint32_t phrases_off = hv_internal(file, phrases, phrases_size);
    SlBytes ctxomap; sl_bytes_init(&ctxomap);
    hv_put16(&ctxomap, 2);
    hv_put32(&ctxomap, 256); hv_put32(&ctxomap, 12);
    hv_put32(&ctxomap, 0xfd01); hv_put32(&ctxomap, 0x4005);
    const uint32_t ctxomap_off =
        hv_internal(file, ctxomap.data, ctxomap.size);
    sl_bytes_free(&ctxomap);
    const uint32_t topic_off = hv_internal(file, topic, topic_size);
    /* Directory B-tree: one 1024-byte leaf page, 4 entries. */
    SlBytes dir; sl_bytes_init(&dir);
    hv_put16(&dir, WINHELP_BTREE_MAGIC);
    sl_bytes_push(&dir, 2);
    sl_bytes_push(&dir, 0);
    sl_bytes_push(&dir, 0);
    sl_bytes_push(&dir, 4); /* page size 4*256 */
    static const char structure[16] = "z4";
    sl_bytes_append(&dir, structure, 16);
    hv_put16(&dir, 0);      /* +22 */
    hv_put16(&dir, 0);      /* splits */
    hv_put16(&dir, 0);      /* root page */
    hv_put16(&dir, 0xffff); /* +28 */
    hv_put16(&dir, 1);      /* total pages */
    hv_put16(&dir, 1);      /* levels */
    hv_put32(&dir, 4);      /* total entries */
    const size_t page_start = dir.size; /* 38 */
    hv_put16(&dir, 0);                  /* unused, patched */
    hv_put16(&dir, 4);
    hv_put16(&dir, 0xffff);
    hv_put16(&dir, 0xffff);
    const struct { const char *name; uint32_t off; } ents[4] = {
        {"|SYSTEM", system_off}, {"|Phrases", phrases_off},
        {"|CTXOMAP", ctxomap_off}, {"|TOPIC", topic_off}};
    for (int i = 0; i < 4; ++i) {
        sl_bytes_append(&dir, ents[i].name, strlen(ents[i].name) + 1);
        hv_put32(&dir, ents[i].off);
    }
    const size_t consumed = dir.size - page_start;
    const uint16_t unused = (uint16_t)(1024 - consumed);
    dir.data[page_start] = (uint8_t)unused;
    dir.data[page_start + 1] = (uint8_t)(unused >> 8);
    sl_bytes_resize(&dir, 38 + 1024);
    const uint32_t dir_off = hv_internal(file, dir.data, dir.size);
    sl_bytes_free(&dir);
    hv_set32(file, 4, dir_off);
    hv_set32(file, 12, (uint32_t)file->size);
}

static void hv_build(SlBytes *file, const uint8_t *phrases,
                     size_t phrases_size, const uint8_t *topic,
                     size_t topic_size) {
    hv_build_ex(file, phrases, phrases_size, topic, topic_size, 15, 0);
}

static void test_help_viewer_synthetic(void) {
    /* LZ77 match stream: "abc" + match(distance 3, length 6). */
    static const uint8_t match_stream[] = {0x08, 'a', 'b', 'c',
                                           2, 0x30}; /* field+1 = dist 3 */
    SlBytes out; sl_bytes_init(&out);
    CHECK(winhelp_lz77_decompress(
        sl_const_byte_span(match_stream, sizeof match_stream), 9,
        &out));
    CHECK(bytes_eq(&out, (const uint8_t *)"abcabcabc", 9));
    sl_bytes_free(&out);
    static const uint8_t bad_stream[] = {0x01, 5, 0x00};
    sl_bytes_init(&out);
    CHECK(!winhelp_lz77_decompress(
        sl_const_byte_span(bad_stream, sizeof bad_stream), 0, &out));
    sl_bytes_free(&out);

    /* Plain phrases fixture: "alpha", "beta", "g". */
    SlBytes phrases; sl_bytes_init(&phrases);
    hv_put16(&phrases, 3);
    hv_put16(&phrases, 256);
    hv_put16(&phrases, 8);
    hv_put16(&phrases, 13);
    hv_put16(&phrases, 17);
    hv_put16(&phrases, 18);
    sl_bytes_append(&phrases, "alphabetag", 10);
    /* Plain topic: block header + record header words. */
    SlBytes topic; sl_bytes_init(&topic);
    hv_put32(&topic, 0xffffffffu);
    hv_put32(&topic, 12);
    hv_put32(&topic, 0);
    hv_put32(&topic, 35);
    hv_put32(&topic, 7);
    hv_put32(&topic, 0);
    hv_put32(&topic, 35);
    hv_put32(&topic, 33);
    SlBytes file; sl_bytes_init(&file);
    hv_build(&file, phrases.data, phrases.size, topic.data, topic.size);
    sl_bytes_free(&phrases);
    sl_bytes_free(&topic);

    WinHelpFile help; WinHelpFile_init(&help);
    SlString error; sl_string_init(&error);
    CHECK(winhelp_parse(sl_const_byte_span(file.data, file.size),
                        &help, &error));
    CHECK(help.entries.size == 4);
    CHECK(winhelp_find(&help, "|TOPIC") != NULL);
    CHECK(winhelp_find(&help, "|CONTEXT") == NULL);
    WinHelpSystemInfo sys;
    CHECK(winhelp_system_info(&help, &sys));
    CHECK(sys.word0 == 876 && sys.word1 == 15);
    WinHelpContextMap map; WinHelpContextMap_init(&map);
    CHECK(winhelp_ctxomap_parse(&help, &map));
    CHECK(map.entries.size == 2);
    CHECK(winhelp_ctxomap_lookup(&map, 256) == 12);
    CHECK(winhelp_ctxomap_lookup(&map, 999) == -1);
    const WinHelpTopicOffset dec =
        winhelp_topic_offset_decode(32768 + 5);
    CHECK(dec.block == 1 && dec.char_count == 5);
    WinHelpContextMap_free(&map);
    WinHelpPhrases ph; WinHelpPhrases_init(&ph);
    CHECK(winhelp_phrases_parse(&help, &ph));
    CHECK(!ph.lz77 && ph.phrases.size == 3);
    CHECK(sl_string_eq(&ph.phrases.data[0], "alpha"));
    CHECK(sl_string_eq(&ph.phrases.data[1], "beta"));
    CHECK(sl_string_eq(&ph.phrases.data[2], "g"));
    WinHelpPhrases_free(&ph);
    SlBytes block; sl_bytes_init(&block);
    CHECK(winhelp_topic_first_block(&help, false, &block));
    WinHelpTopicRecordHeader rec;
    CHECK(winhelp_topic_record_header(
        sl_const_byte_span(block.data, block.size), 0, &rec));
    CHECK(rec.word[0] == 35 && rec.word[4] == 33);
    sl_bytes_free(&block);
    WinHelpFile_free(&help);
    sl_string_free(&error);
    sl_bytes_free(&file);

    /* LZ77 phrases fixture: "abcabcabc", "xy" (area 11 bytes,
     * literal-only stream) and an LZ77 topic block of 'A's. */
    SlBytes lz_phrases; sl_bytes_init(&lz_phrases);
    hv_put16(&lz_phrases, 2);
    hv_put16(&lz_phrases, 256);
    hv_put16(&lz_phrases, 11); /* decompressed size */
    hv_put16(&lz_phrases, 0);
    hv_put16(&lz_phrases, 6);  /* first offset = table_end - 8 */
    hv_put16(&lz_phrases, 15);
    hv_put16(&lz_phrases, 17);
    sl_bytes_push(&lz_phrases, 0x00);
    sl_bytes_append(&lz_phrases, "abcabcab", 8);
    sl_bytes_push(&lz_phrases, 0x00);
    sl_bytes_append(&lz_phrases, "cxy", 3);
    SlBytes lz_topic; sl_bytes_init(&lz_topic);
    hv_put32(&lz_topic, 0xffffffffu);
    hv_put32(&lz_topic, 12);
    hv_put32(&lz_topic, 0);
    /* 1 literal 'A' + matches (distance 1, length 18). */
    int ops = 0;
    size_t ctrl_pos = 0;
    sl_bytes_push(&lz_topic, 0);
    ctrl_pos = lz_topic.size - 1;
    sl_bytes_push(&lz_topic, 'A');
    ++ops;
    for (int i = 0; i < 230; ++i) {
        if (ops == 8) {
            sl_bytes_push(&lz_topic, 0);
            ctrl_pos = lz_topic.size - 1;
            ops = 0;
        }
        lz_topic.data[ctrl_pos] |= (uint8_t)(1u << ops);
        sl_bytes_push(&lz_topic, 0); /* field+1 = distance 1 */
        sl_bytes_push(&lz_topic, 0xf0); /* length 18, distance 1 */
        ++ops;
    }
    SlBytes file2; sl_bytes_init(&file2);
    hv_build_ex(&file2, lz_phrases.data, lz_phrases.size,
                lz_topic.data, lz_topic.size, 21, 4);
    sl_bytes_free(&lz_phrases);
    sl_bytes_free(&lz_topic);
    WinHelpFile_init(&help);
    CHECK(winhelp_parse(sl_const_byte_span(file2.data, file2.size),
                        &help, NULL));
    WinHelpPhrases_init(&ph);
    CHECK(winhelp_phrases_parse(&help, &ph));
    CHECK(ph.lz77 && ph.phrases.size == 2);
    CHECK(sl_string_eq(&ph.phrases.data[0], "abcabcabc"));
    CHECK(sl_string_eq(&ph.phrases.data[1], "xy"));
    WinHelpPhrases_free(&ph);
    sl_bytes_init(&block);
    CHECK(winhelp_topic_first_block(&help, true, &block));
    /* Actual first-block data: 1 literal + 230 matches x 18. */
    CHECK(block.size == 4141);
    bool all_a = true;
    for (size_t i = 0; i < block.size; ++i)
        if (block.data[i] != 'A') all_a = false;
    CHECK(all_a);
    sl_bytes_free(&block);
    WinHelpFile_free(&help);
    sl_bytes_free(&file2);

    /* Corrupt magic is rejected, out untouched. */
    static const uint8_t junk[] = {1, 2, 3, 4, 5, 6, 7, 8,
                                   9, 10, 11, 12, 13, 14, 15, 16};
    WinHelpFile_init(&help);
    CHECK(!winhelp_parse(sl_const_byte_span(junk, sizeof junk), &help,
                         NULL));
    CHECK(help.entries.size == 0);
    WinHelpFile_free(&help);
}

typedef struct {
    int popups;
    int command_after;
} TutorTestCtx;
static void tutor_test_popup(void *ctx, const TutorState *state) {
    (void)state;
    ++((TutorTestCtx *)ctx)->popups;
}
static bool tutor_test_command(void *ctx) {
    TutorTestCtx *c = (TutorTestCtx *)ctx;
    return c->popups >= c->command_after;
}

static void test_tutor_dialog_bodies(void) {
    TutorState state;
    TutorState_init(&state);
    state.curr_msg = 0x4b5;
    state.show_msg_nums = true;
    state.help_id_a = 0x5e2;
    state.help_id_b = -1;
    const TutorPopUpHelpPlan plan =
        tutor_pop_up_help_plan(&state, 10, 210);
    CHECK(plan.window_id == 0x2500 && plan.text_object_id == 0x2501);
    CHECK(plan.record_id == 0x4b5 && plan.record_type == 10);
    CHECK(plan.msgnum_visible && plan.msgnum_value == 0x4b5);
    CHECK(plan.text_width == 200 && plan.height_arg[2] == 200);
    CHECK(plan.height_arg[3] == 4 && plan.height_arg[4] == 4);
    CHECK(tutor_pop_up_help_event_continues(0xfa0d));
    CHECK(!tutor_pop_up_help_event_continues(0x2500));
    CHECK(!tutor_pop_up_help_event_continues(0xfa1b));

    const TutorDrawWindowPlan draw = tutor_draw_window_plan(&state, 2);
    CHECK(draw.draw && draw.font_id == 4 && draw.restore_font_id == 0);
    CHECK(draw.draw_bitmap && draw.bitmap_id == 0x5e2);
    CHECK(!draw.draw_tile);
    CHECK(!tutor_draw_window_plan(&state, 1).draw);

    /* _DoTestTutorial: stops after the command-key message and
     * restores curr_msg. */
    TutorTestCtx ctx = {0, 3};
    TutorHooks hooks;
    TutorHooks_init(&hooks);
    hooks.pop_up_help_win.fn = tutor_test_popup;
    hooks.pop_up_help_win.ctx = &ctx;
    Tutor tutor;
    Tutor_init(&tutor, &hooks);
    tutor.state.curr_msg = 0x500;
    TutorBoolHook command = {tutor_test_command, &ctx};
    CHECK(Tutor_test_tutorial(&tutor, 1000, &command) == 3);
    CHECK(ctx.popups == 3);
    CHECK(tutor.state.curr_msg == 0x500);
    Tutor_free(&tutor);

    /* _ProcMenuHelp branches (16-bit arithmetic). */
    TutorMenuHelpPlan mh = tutor_menu_help_plan(0x123, false, 0);
    CHECK(mh.branch == TutorMenuHelp_Plain && mh.context_id == 0x123);
    CHECK(mh.winhelp_command == 1);
    mh = tutor_menu_help_plan(0x123, true, 0);
    CHECK(mh.branch == TutorMenuHelp_TutorOffset);
    CHECK(mh.context_id == 0x133);
    mh = tutor_menu_help_plan(0x123, true, 0x0400);
    CHECK(mh.branch == TutorMenuHelp_Remapped);
    CHECK(mh.context_id == (uint16_t)(0x30 | 0x20 | 0x0400 | 0xf800));

    /* _HelpKeyDown state machine, quirks included. */
    TutorHelpKeyResult kr = tutor_help_key_down(0, 0x70, false);
    CHECK(kr.handled && kr.action == TutorHelpKey_WinHelpContents);
    CHECK(kr.winhelp_command == 3 && kr.mode == 0);
    kr = tutor_help_key_down(0, 0x70, true);
    CHECK(kr.handled && kr.mode == 1);
    CHECK(kr.action == TutorHelpKey_SetHelpCursor);
    kr = tutor_help_key_down(1, 0x70, true);
    CHECK(kr.mode == 0 && kr.action == TutorHelpKey_SetClassCursor);
    kr = tutor_help_key_down(1, 0x1b, false);
    CHECK(kr.handled && kr.mode == 0);
    kr = tutor_help_key_down(0, 0x1b, false);
    CHECK(!kr.handled && kr.action == TutorHelpKey_NotHandled);
    kr = tutor_help_key_down(0, 0x2e, false);
    CHECK(!kr.handled && kr.mode == 1);
    CHECK(kr.action == TutorHelpKey_SetHelpCursor);
    kr = tutor_help_key_down(5, 0x2e, false);
    CHECK(kr.mode == 0); /* DAT=(DAT==0): any nonzero -> 0 */
    kr = tutor_help_key_down(0, 0x41, false);
    CHECK(!kr.handled && kr.mode == 0);

    CHECK(tutor_help_file_choice(3, 0) == TutorHelpFile_30);
    CHECK(tutor_help_file_choice(3, 10) == TutorHelpFile_31);
    CHECK(tutor_help_file_choice(4, 0) == TutorHelpFile_31);
    CHECK(tutor_help_path_needs_separator("C:\\SIMLIFE"));
    CHECK(!tutor_help_path_needs_separator("C:\\SIMLIFE\\"));
    CHECK(tutor_help_path_needs_separator(""));

    /* _ShowGeneralDialog / _ShowGeneralStopDialog decisions. */
    GeneralDialogPlan gd = general_dialog_plan(0x3ec, false);
    CHECK(!gd.early_return && gd.style == 0x10 && gd.stop_first);
    gd = general_dialog_plan(0x3f0, false);
    CHECK(gd.style == 0x14);
    gd = general_dialog_plan(0x3eb, false);
    CHECK(gd.style == 0x40);
    gd = general_dialog_plan(0x40b, true);
    CHECK(gd.early_return && !gd.stop_first);
    gd = general_dialog_plan(0x3ec, true);
    CHECK(!gd.early_return && gd.style == 0x10);
    gd = general_dialog_plan(0x123, false);
    CHECK(gd.style == 0);
    GeneralDialogResult gr = general_dialog_result(7);
    CHECK(gr.return_value == 0 && gr.restart);
    gr = general_dialog_result(1);
    CHECK(gr.return_value == 1 && gr.restart);
    gr = general_dialog_result(6);
    CHECK(gr.return_value == 1 && gr.restart);
    gr = general_dialog_result(2);
    CHECK(gr.return_value == 2 && !gr.restart);
    gr = general_dialog_result(0);
    CHECK(gr.return_value == 0 && !gr.restart);
    CHECK(kGeneralStopDialogStyle == 0x30);

    const HelpWindowDrawPlan hw = help_window_draw_plan(2);
    CHECK(hw.draw && hw.window_id == 0x1b00);
    CHECK(hw.text_object_id == 0x1b01 && hw.rect_dx == 2);
    CHECK(!help_window_draw_plan(0).draw);

    /* ui_windows tutor/help object lookup. */
    WindowDef w;
    WindowDef_init(&w);
    w.index = 0x25;
    for (int i = 0; i < 6; ++i) {
        ObjectDef o;
        ObjectDef_init(&o);
        o.index = i;
        SL_VEC_PUSH(w.objects, o);
    }
    const ObjectDef *found = window_def_find_object(&w, kObjTutorText);
    CHECK(found != NULL && found->index == 1);
    CHECK(window_def_find_object(&w, kObjHelpText) == NULL);
    CHECK(window_def_find_object(&w, 0x2509) == NULL);
    CHECK(window_def_find_object(NULL, kObjTutorText) == NULL);
    WindowDef_free(&w);
}

/* Disc WinHelp aggregates (counts only, no help text asserted). */
static void test_disc_help(const char *dir) {
    static const struct {
        const char *name;
        size_t entries;
        size_t phrases;
        bool lz77;
        bool context_btree;
        uint16_t system_word1;
        size_t first_block;
    } want[2] = {
        {"SL30.HLP", 106, 1715, false, false, 15, 2036},
        {"SL31.HLP", 104, 1607, true, true, 21, 4935},
    };
    for (int i = 0; i < 2; ++i) {
        char path[1024];
        SlBytes bytes;
        sl_bytes_init(&bytes);
        if (!sl_path_join(path, sizeof path, dir, want[i].name) ||
            !sl_read_file(path, &bytes)) {
            printf("disc help %s not found, skipping\n", want[i].name);
            sl_bytes_free(&bytes);
            continue;
        }
        WinHelpFile help;
        WinHelpFile_init(&help);
        CHECK(winhelp_parse(sl_const_byte_span(bytes.data, bytes.size),
                            &help, NULL));
        CHECK(help.entries.size == want[i].entries);
        WinHelpSystemInfo sys;
        CHECK(winhelp_system_info(&help, &sys));
        CHECK(sys.word0 == 876 && sys.word1 == want[i].system_word1);
        WinHelpContextMap map;
        WinHelpContextMap_init(&map);
        CHECK(winhelp_ctxomap_parse(&help, &map));
        CHECK(map.entries.size == 545);
        WinHelpContextMap_free(&map);
        WinHelpContextBTree bt;
        WinHelpContextBTree_init(&bt);
        CHECK(winhelp_context_btree_parse(&help, &bt) ==
              want[i].context_btree);
        if (want[i].context_btree) CHECK(bt.entries.size == 545);
        WinHelpContextBTree_free(&bt);
        WinHelpPhrases ph;
        WinHelpPhrases_init(&ph);
        CHECK(winhelp_phrases_parse(&help, &ph));
        CHECK(ph.phrases.size == want[i].phrases);
        CHECK(ph.lz77 == want[i].lz77);
        WinHelpPhrases_free(&ph);
        SlBytes block;
        sl_bytes_init(&block);
        CHECK(winhelp_topic_first_block(&help, want[i].lz77, &block));
        CHECK(block.size == want[i].first_block);
        sl_bytes_free(&block);
        printf("disc help %s: entries %zu phrases %zu lz77 %d\n",
               want[i].name, help.entries.size, want[i].phrases,
               (int)want[i].lz77);
        WinHelpFile_free(&help);
        sl_bytes_free(&bytes);
    }
}

int main(int argc, char **argv) {
    test_lzss_and_pictures();
    test_synthetic_window_click();
    test_species_strip();
    test_help_viewer_synthetic();
    test_tutor_dialog_bodies();
    test_disc(argc > 1 ? argv[1] : NULL);
    {
        char dir[1024];
        if (find_simlife_dir(argc > 1 ? argv[1] : NULL, dir,
                             sizeof dir))
            test_disc_help(dir);
    }
    printf("ui8_test: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
