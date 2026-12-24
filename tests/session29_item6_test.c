/* Session 29 item 6: MVB grammar/viewer + Climate layout.
 *
 * Synthetic: climate pattern offsets (helper 1040:0x4e16
 * formula), DIB decode (8bpp BI_RLE8 / 4bpp BI_RGB, malformed
 * rejected).  Disc mode (argv[1] = disc dir): SIMLIFE.MVB
 * opens as a document with the exact chapter/record/keyword/
 * hotspot/picture counts, all keyword refs and jump hotspots
 * resolve to containing chapters, all 302 .bmp DIBs and the
 * three 8bpp |bm MRBs decode, search finds hits, the viewer
 * browses/back/searches through MainLoop keys and draws a
 * picture, BREMSBIZ checksum unchanged.  No disc string
 * contents are asserted literally; only counts/structure.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "test_compat.h"
#include "help_viewer.h"
#include "main_loop.h"
#include "sound.h"
#include "ui_panels.h"
#include "world.h"

static int g_checks = 0, g_failures = 0;
#define CHECK(cond, ...) do { ++g_checks; if (!(cond)) { \
    ++g_failures; printf("FAIL %s:%d: ", __FILE__, __LINE__); \
    printf(__VA_ARGS__); printf("\n"); } } while (0)

/* ---- Climate pattern formula ---- */
static void test_climate_pattern(void) {
    /* var 0 is flat on the axis at every peak/x. */
    for (int peak = 0; peak < 256; peak += 64)
        for (int x = 0; x < 200; x += 17)
            CHECK(climate_pattern_offset(0, peak, x, 200) == 0,
                  "var0 flat peak %d x %d", peak, x);
    /* Full variation peaks at +-23 (46px area, mid +-23). */
    CHECK(climate_pattern_offset(255, 0x00, 0, 200) == 23,
          "summer peak +23 got %d",
          climate_pattern_offset(255, 0x00, 0, 200));
    const int winter = climate_pattern_offset(255, 0x80, 0, 200);
    CHECK(winter <= -22 && winter >= -23,
          "winter peak ~-23 got %d", winter);
    CHECK(climate_pattern_offset(255, 0x40, 0, 200) == 0,
          "fall zero crossing");
    /* Half a cycle later the sign flips. */
    CHECK(climate_pattern_offset(255, 0x00, 100, 200) < -20,
          "half cycle flips sign got %d",
          climate_pattern_offset(255, 0x00, 100, 200));
    /* Amplitude scales with var. */
    const int half = climate_pattern_offset(128, 0x00, 0, 200);
    CHECK(half >= 10 && half <= 13, "var128 amplitude %d", half);
    /* Guards. */
    CHECK(climate_pattern_offset(255, 0x00, 0, 0) == 0,
          "width guard");
    CHECK(climate_pattern_offset(255, 0x00, -1, 200) == 0,
          "x guard");
    CHECK(climate_pattern_offset(999, 0x00, 0, 200) == 23,
          "var clamped");
}

/* ---- Synthetic DIBs ---- */
static void put16(uint8_t *b, size_t off, uint16_t v) {
    b[off] = (uint8_t)v;
    b[off + 1] = (uint8_t)(v >> 8);
}
static void put32(uint8_t *b, size_t off, uint32_t v) {
    put16(b, off, (uint16_t)v);
    put16(b, off + 2, (uint16_t)(v >> 16));
}
static size_t make_dib(uint8_t *b, int w, int h, int bits,
                       uint32_t compression, const uint8_t *data,
                       size_t data_len) {
    memset(b, 0, 2048);
    const int colors = 1 << bits;
    const size_t data_off = 54 + (size_t)colors * 4;
    b[0] = 'B'; b[1] = 'M';
    put32(b, 2, (uint32_t)(data_off + data_len));
    put32(b, 10, (uint32_t)data_off);
    put32(b, 14, 40);
    put32(b, 18, (uint32_t)w);
    put32(b, 22, (uint32_t)h);
    put16(b, 26, 1);
    put16(b, 28, (uint16_t)bits);
    put32(b, 30, compression);
    put32(b, 46, (uint32_t)colors);
    for (int i = 0; i < colors; ++i) {
        b[54 + i * 4 + 0] = (uint8_t)i;       /* B */
        b[54 + i * 4 + 1] = (uint8_t)(255 - i); /* G */
        b[54 + i * 4 + 2] = (uint8_t)(i * 2);   /* R */
    }
    memcpy(b + data_off, data, data_len);
    return data_off + data_len;
}
static void test_dib_synthetic(void) {
    uint8_t buf[2048];
    WinHelpBitmap bmp;
    WinHelpBitmap_init(&bmp);
    /* 8bpp BI_RLE8, 4x2: bottom row run of 7s, top absolute. */
    static const uint8_t rle[] = {4, 7, 0, 0, 0, 4, 1, 2, 3, 4,
                                  0, 1, 0, 0};
    size_t n = make_dib(buf, 4, 2, 8, 1, rle, sizeof rle);
    CHECK(winhelp_bitmap_decode(sl_const_byte_span(buf, n), &bmp),
          "RLE8 DIB decodes");
    CHECK(bmp.width == 4 && bmp.height == 2 && bmp.bit_count == 8 &&
              bmp.palette_count == 256,
          "RLE8 dims %dx%d bits %d pal %zu", bmp.width, bmp.height,
          bmp.bit_count, bmp.palette_count);
    CHECK(bmp.pixels.size == 8 && bmp.pixels.data[0] == 1 &&
              bmp.pixels.data[3] == 4 && bmp.pixels.data[4] == 7,
          "RLE8 pixels top-down");
    CHECK(bmp.palette[7][0] == 14 && bmp.palette[7][2] == 7,
          "palette BGRA order");
    /* Truncated RLE rejected. */
    CHECK(!winhelp_bitmap_decode(
              sl_const_byte_span(buf, n - 6), &bmp),
          "truncated RLE rejected");
    /* 4bpp BI_RGB 3x1, stride 4. */
    static const uint8_t rgb4[] = {0x12, 0x30, 0, 0};
    n = make_dib(buf, 3, 1, 4, 0, rgb4, sizeof rgb4);
    CHECK(winhelp_bitmap_decode(sl_const_byte_span(buf, n), &bmp),
          "4bpp DIB decodes");
    CHECK(bmp.palette_count == 16 && bmp.pixels.data[0] == 1 &&
              bmp.pixels.data[1] == 2 && bmp.pixels.data[2] == 3,
          "4bpp pixels");
    /* Bad magic / compression rejected. */
    buf[0] = 'X';
    CHECK(!winhelp_bitmap_decode(sl_const_byte_span(buf, n), &bmp),
          "bad magic rejected");
    n = make_dib(buf, 3, 1, 4, 1, rgb4, sizeof rgb4);
    CHECK(!winhelp_bitmap_decode(sl_const_byte_span(buf, n), &bmp),
          "4bpp RLE rejected");
    WinHelpBitmap_free(&bmp);
}

/* ---- Disc mode ---- */
static bool read_disc(const char *disc, const char *rel,
                      SlBytes *out) {
    char path[1024];
    snprintf(path, sizeof path, "%s/SIMLIFE/%s", disc, rel);
    if (sl_read_file(path, out)) return true;
    snprintf(path, sizeof path, "%s/%s", disc, rel);
    return sl_read_file(path, out);
}

static void test_mvb_disc(const char *disc) {
    SlBytes bytes;
    sl_bytes_init(&bytes);
    CHECK(read_disc(disc, "SIMLIFE.MVB", &bytes), "read MVB");
    if (bytes.size == 0) { sl_bytes_free(&bytes); return; }
    WinHelpDocument doc;
    WinHelpDocument_init(&doc);
    SlString err;
    sl_string_init(&err);
    const bool ok = winhelp_document_open(
        sl_const_byte_span(bytes.data, bytes.size), &doc, &err);
    CHECK(ok, "MVB document opens (%s)",
          err.data ? err.data : "");
    sl_string_free(&err);
    if (!ok) {
        WinHelpDocument_free(&doc);
        sl_bytes_free(&bytes);
        return;
    }
    CHECK(doc.is_mvb && doc.minor == 27, "MVB identity");
    CHECK(doc.topics.size == 11, "topics %zu", doc.topics.size);
    CHECK(doc.link_count == 2424, "links %zu", doc.link_count);
    CHECK(doc.text_record_count == 18, "text records %zu",
          doc.text_record_count);
    CHECK(doc.table_record_count == 2395, "table records %zu",
          doc.table_record_count);
    CHECK(doc.hotspot_count == 38, "hotspots %zu",
          doc.hotspot_count);
    CHECK(doc.picture_count == 564, "pictures %zu",
          doc.picture_count);
    CHECK(doc.keyword_set_count == 5, "keyword sets %zu",
          doc.keyword_set_count);
    CHECK(doc.keywords.size == 647, "keywords %zu",
          doc.keywords.size);
    static const int kSetCounts[5] = {378, 6, 10, 75, 178};
    int set_counts[5] = {0, 0, 0, 0, 0};
    size_t refs = 0, refs_resolved = 0;
    for (size_t i = 0; i < doc.keywords.size; ++i) {
        const WinHelpKeyword *kw = &doc.keywords.data[i];
        if (kw->set >= 0 && kw->set < 5) set_counts[kw->set]++;
        for (size_t r = 0; r < kw->topic_refs.size; ++r) {
            ++refs;
            if (winhelp_document_topic_by_ref(
                    &doc, kw->topic_refs.data[r]))
                ++refs_resolved;
        }
    }
    for (int s = 0; s < 5; ++s)
        CHECK(set_counts[s] == kSetCounts[s], "set %d count %d",
              s, set_counts[s]);
    CHECK(refs == 802 && refs_resolved == 802,
          "keyword refs %zu resolved %zu", refs, refs_resolved);
    /* Contents is topic 0; browse chain 0..7 both ways. */
    CHECK(winhelp_document_contents(&doc) == &doc.topics.data[0],
          "contents is first topic");
    for (size_t t = 0; t < 7; ++t) {
        CHECK(winhelp_document_browse_next(&doc,
                                           &doc.topics.data[t]) ==
                  &doc.topics.data[t + 1],
              "browse next %zu", t);
        CHECK(winhelp_document_browse_prev(
                  &doc, &doc.topics.data[t + 1]) ==
                  &doc.topics.data[t],
              "browse prev %zu", t + 1);
    }
    /* Hotspots + embedded objects. */
    size_t hs_resolved = 0, type5 = 0, obj_text = 0, bmp_refs = 0,
           bmp_exist = 0, type22 = 0;
    for (size_t t = 0; t < doc.topics.size; ++t) {
        const WinHelpTopic *topic = &doc.topics.data[t];
        CHECK(topic->record_refs.size == topic->record_count,
              "record refs topic %zu", t);
        for (size_t i = 0; i < topic->hotspots.size; ++i)
            if (winhelp_document_follow_hotspot(&doc, topic, i))
                ++hs_resolved;
        for (size_t i = 0; i < topic->pictures.size; ++i) {
            const WinHelpPicture *pic = &topic->pictures.data[i];
            if (pic->type == 5) {
                ++type5;
                if (pic->object_text.size > 0) ++obj_text;
                if (pic->internal_name.size > 0) {
                    ++bmp_refs;
                    if (pic->internal_exists) ++bmp_exist;
                }
            } else if (pic->type == 0x22) {
                ++type22;
            }
        }
    }
    CHECK(hs_resolved == 38, "hotspots resolved %zu", hs_resolved);
    CHECK(type5 == 448 && obj_text == 448,
          "embedded objects %zu text %zu", type5, obj_text);
    CHECK(bmp_refs == 313 && bmp_exist == 313,
          "bmp refs %zu exist %zu", bmp_refs, bmp_exist);
    CHECK(type22 == 116, "type22 pictures %zu", type22);
    /* Every .bmp DIB decodes; |bm0..2 are 8bpp MRB. */
    size_t bmps = 0, bmps_ok = 0;
    for (size_t i = 0; i < doc.file.entries.size; ++i) {
        const char *name = doc.file.entries.data[i].name.data;
        const size_t len = name ? strlen(name) : 0;
        if (len <= 4 || strcmp(name + len - 4, ".bmp") != 0)
            continue;
        ++bmps;
        WinHelpBitmap bmp;
        WinHelpBitmap_init(&bmp);
        if (winhelp_bitmap_decode(
                winhelp_entry_data(&doc.file,
                                   &doc.file.entries.data[i]),
                &bmp) &&
            bmp.width > 0 && bmp.height > 0)
            ++bmps_ok;
        WinHelpBitmap_free(&bmp);
    }
    CHECK(bmps == 302 && bmps_ok == 302, "bmp %zu decoded %zu",
          bmps, bmps_ok);
    static const int kBmDims[3][2] = {{200, 202}, {34, 24}, {6, 8}};
    for (int i = 0; i < 3; ++i) {
        char name[8];
        snprintf(name, sizeof name, "|bm%d", i);
        const WinHelpEntry *entry = winhelp_find(&doc.file, name);
        WinHelpBitmap bmp;
        WinHelpBitmap_init(&bmp);
        CHECK(entry && winhelp_bitmap_decode(
                           winhelp_entry_data(&doc.file, entry),
                           &bmp),
              "%s decodes", name);
        CHECK(bmp.width == kBmDims[i][0] &&
                  bmp.height == kBmDims[i][1] &&
                  bmp.bit_count == 8 && bmp.palette_count == 256,
              "%s dims %dx%d bits %d pal %zu", name, bmp.width,
              bmp.height, bmp.bit_count, bmp.palette_count);
        WinHelpBitmap_free(&bmp);
    }
    /* Search: case-insensitive, hits in range, no-match empty. */
    WinHelpSearchHit hits[8];
    const size_t found =
        winhelp_document_search(&doc, "climate", hits, 8);
    CHECK(found > 8, "search hits %zu", found);
    CHECK(winhelp_document_search(&doc, "CLIMATE", NULL, 0) ==
              found,
          "search case-insensitive");
    CHECK(winhelp_document_search(&doc, "zzzqq", NULL, 0) == 0,
          "search no match");
    CHECK(winhelp_document_search(&doc, "", NULL, 0) == 0,
          "search empty query");
    for (size_t i = 0; i < 8 && i < found; ++i)
        CHECK(hits[i].topic_index < doc.topics.size &&
                  hits[i].plain_offset <=
                      doc.topics.data[hits[i].topic_index]
                          .plain_text.size,
              "hit %zu in range", i);
    /* View open by chapter-interior reference scrolls. */
    WinHelpView view;
    WinHelpView_init(&view);
    const WinHelpTopic *chapter = &doc.topics.data[5];
    const uint32_t mid_ref =
        chapter->record_refs.data[chapter->record_refs.size / 2];
    CHECK(winhelp_view_open_ref(&view, &doc, mid_ref, 64),
          "open by interior ref");
    CHECK(view.topic == chapter && view.scroll_line > 0,
          "interior ref scrolls (line %zu)", view.scroll_line);
    WinHelpView_free(&view);
    WinHelpDocument_free(&doc);

    /* Viewer through MainLoop: contents, browse, back, search,
     * draw with picture. */
    World world;
    World_init(&world);
    SlString werr;
    sl_string_init(&werr);
    LoadOptions opt;
    LoadOptions_init(&opt);
    opt.seed.has = true;
    opt.seed.value = 12345;
    CHECK(make_empty_world(64, 128, &world, &werr, &opt),
          "empty world");
    sl_string_free(&werr);
    LoadOptions_free(&opt);
    MemorySink sink;
    MemorySink_init(&sink, 22050, 1);
    MainLoopHooks hooks;
    MainLoopHooks_init(&hooks);
    MainLoop loop;
    MainLoop_init(&loop, &world.state, MemorySink_as_sink(&sink),
                  &hooks);
    CHECK(MainLoop_load_help(
              &loop, sl_const_byte_span(bytes.data, bytes.size)),
          "MainLoop loads MVB");
    CHECK(MainLoop_open_help_contents(&loop), "contents opens");
    CHECK(loop.help_view.topic == &loop.help_doc.topics.data[0],
          "contents topic");
    CHECK(MainLoop_on_help_key(&loop, 0x27), "Right key"); /* -> */
    CHECK(loop.help_view.topic == &loop.help_doc.topics.data[1],
          "browse next chapter");
    CHECK(MainLoop_on_help_key(&loop, 0x08), "Backspace");
    CHECK(loop.help_view.topic == &loop.help_doc.topics.data[0],
          "back to contents");
    /* Search prompt: / C L I M A T E Enter, then N. */
    MainLoop_on_help_key(&loop, 0xbf);
    CHECK(loop.help_nav.searching, "search prompt open");
    const char *word = "CLIMATE";
    for (const char *p = word; *p; ++p)
        MainLoop_on_help_key(&loop, *p);
    MainLoop_on_help_key(&loop, 0x0d); /* Enter */
    CHECK(!loop.help_nav.searching && loop.help_nav.has_hit,
          "search found hit");
    const size_t first_topic = loop.help_nav.hit_topic;
    const size_t first_offset = loop.help_nav.hit_offset;
    MainLoop_on_help_key(&loop, 'N');
    CHECK(loop.help_nav.hit_topic > first_topic ||
              loop.help_nav.hit_offset > first_offset,
          "next hit advances");
    Framebuffer fb;
    Framebuffer_init(&fb, 640, 498, 0);
    CHECK(MainLoop_draw_help(&loop, &fb), "viewer draws");
    size_t nonwhite = 0;
    for (size_t i = 0; i < fb.pixels.size; ++i)
        if (fb.pixels.data[i] != 15) ++nonwhite;
    CHECK(nonwhite > 5000, "viewer page nonblank %zu", nonwhite);
    Framebuffer_free(&fb);
    MainLoop_close_help(&loop);
    CHECK(!MainLoop_help_open(&loop), "viewer closes");
    MainLoop_free(&loop);
    MemorySink_free(&sink);
    World_free(&world);
    sl_bytes_free(&bytes);
}

static void test_checksum_disc(const char *disc) {
    char path[1024];
    snprintf(path, sizeof path, "%s/SIMLIFE/GAMES/BREMSBIZ.LIF",
             disc);
    World w;
    World_init(&w);
    SlString err;
    sl_string_init(&err);
    bool ok = load_world(path, &w, &err, NULL);
    if (!ok) {
        snprintf(path, sizeof path, "%s/GAMES/BREMSBIZ.LIF", disc);
        ok = load_world(path, &w, &err, NULL);
    }
    sl_string_free(&err);
    CHECK(ok, "load BREMSBIZ");
    if (ok) {
        World_run_ticks(&w, 64);
        CHECK(World_checksum(&w) == 0x81bc66b03e2a054dULL,
              "BREMSBIZ checksum 0x%016llx",
              (unsigned long long)World_checksum(&w));
    }
    World_free(&w);
}

int main(int argc, char **argv) {
    test_climate_pattern();
    test_dib_synthetic();
    if (argc > 1 && argv[1][0]) {
        test_mvb_disc(argv[1]);
        test_checksum_disc(argv[1]);
    }
    printf("session29_item6: %d checks, %d failures\n", g_checks,
           g_failures);
    return g_failures ? 1 : 0;
}
