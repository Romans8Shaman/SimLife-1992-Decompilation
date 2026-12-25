/* Session 30 item 3: MVB completion.
 *
 * Synthetic: macro parse (nested backquote args, sequences,
 * malformed rejected), malformed/truncated documents fail
 * cleanly, deterministic mutation fuzz of the document and
 * bitmap parsers (argv[2] = iteration count, default small
 * for ctest; the ASan campaign runs it large).
 * Disc mode (argv[1] = disc dir): |CATALOG/|TTLBTREE/
 * |nKWMAP/|MVINDEX directory/words.txt/init tabs/config
 * macros/object kinds exact counts, MediaView chrome
 * surfaces rendered (TOC, chapter with BLOCK/LINE, index,
 * goto, search prompt, splash) and driven through real
 * MainLoop keys/clicks (tabs, buttons, TOC lines, index
 * keywords, goto items, hotspots, bookmark, print status),
 * no-data viewer clean, BREMSBIZ checksum unchanged.
 * SIMLIFE_MVB_RENDER_DIR dumps PPMs of the surfaces.
 * No disc string contents asserted beyond structure/counts
 * and the public chapter/tab labels the chrome displays.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "test_compat.h"
#include "help_viewer.h"
#include "main_loop.h"
#include "render.h"
#include "sound.h"
#include "world.h"

static int g_checks = 0, g_failures = 0;
#define CHECK(cond, ...) do { ++g_checks; if (!(cond)) { \
    ++g_failures; printf("FAIL %s:%d: ", __FILE__, __LINE__); \
    printf(__VA_ARGS__); printf("\n"); } } while (0)

static bool read_disc(const char *disc, const char *rel,
                      SlBytes *out) {
    char path[1024];
    snprintf(path, sizeof path, "%s/SIMLIFE/%s", disc, rel);
    if (sl_read_file(path, out)) return true;
    snprintf(path, sizeof path, "%s/%s", disc, rel);
    return sl_read_file(path, out);
}

/* ---- Synthetic macro parsing ---- */
static void test_macro_parse(void) {
    WinHelpMacroList list;
    WinHelpMacroList_init(&list);
    CHECK(winhelp_macro_parse_sequence(
              "SetFooter(\"Contents\");SetTab(0)", &list),
          "entry macro sequence parses");
    CHECK(list.size == 2 &&
              strcmp(sl_string_cstr(&list.data[0].verb),
                     "SetFooter") == 0 &&
              strcmp(sl_string_cstr(&list.data[0].args.data[0]),
                     "Contents") == 0 &&
              strcmp(sl_string_cstr(&list.data[1].verb),
                     "SetTab") == 0,
          "entry macro parts");
    WinHelpMacroList_free(&list);

    /* Nested backquote argument (disc InsertItem form). */
    WinHelpMacroCall call;
    WinHelpMacroCall_init(&call);
    CHECK(winhelp_macro_parse(
              "InsertItem(`mnu_goto', `pos_0',  `Introduction', "
              "`JumpID(`Simlife.mvb>main', `INTRO')', 0)",
              &call),
          "nested macro parses");
    CHECK(call.args.size == 5 &&
              strcmp(sl_string_cstr(&call.args.data[3]),
                     "JumpID(`Simlife.mvb>main', `INTRO')") == 0,
          "nested arg kept raw: %s",
          call.args.size > 3
              ? sl_string_cstr(&call.args.data[3]) : "?");
    WinHelpMacroCall_free(&call);

    CHECK(winhelp_macro_parse("Std20Menus()", &call) &&
              call.args.size == 0,
          "empty args");
    WinHelpMacroCall_free(&call);
    CHECK(!winhelp_macro_parse("", &call), "empty rejected");
    CHECK(!winhelp_macro_parse("JumpID(`x'", &call),
          "unbalanced paren rejected");
    CHECK(!winhelp_macro_parse("JumpID(`x)", &call),
          "unbalanced quote rejected");
    CHECK(!winhelp_macro_parse("9Bad()", &call),
          "bad verb rejected");
    CHECK(!winhelp_macro_parse("SetTab(1) junk", &call),
          "trailing junk rejected");
    WinHelpMacroCall_free(&call);
    WinHelpMacroList_init(&list);
    CHECK(!winhelp_macro_parse_sequence("SetTab(1);Bad(`x",
                                        &list),
          "bad sequence rejected");
    WinHelpMacroList_free(&list);

    /* Empty document lookups are clean. */
    WinHelpDocument doc;
    WinHelpDocument_init(&doc);
    CHECK(winhelp_mvindex_block_for_term(&doc, "able") == -1,
          "no directory block");
    CHECK(winhelp_document_catalog_topic(&doc, 0) == NULL,
          "no catalog topic");
    CHECK(winhelp_document_title_topic(&doc, 0) == NULL,
          "no title topic");
    CHECK(strcmp(winhelp_document_keyword_list_name(&doc, 0),
                 "") == 0,
          "no keyword list name");
    WinHelpDocument_free(&doc);
}

/* ---- Malformed inputs fail cleanly ---- */
static void test_malformed(const SlBytes *mvb) {
    WinHelpDocument doc;
    WinHelpDocument_init(&doc);
    SlString err;
    sl_string_init(&err);
    static const uint8_t junk[] = {0, 1, 2, 3, 4, 5, 6, 7,
                                   8, 9, 10, 11, 12, 13, 14, 15};
    CHECK(!winhelp_document_open(
              sl_const_byte_span(junk, sizeof junk), &doc, &err),
          "junk rejected");
    CHECK(!winhelp_document_open(sl_const_byte_span(NULL, 0),
                                 &doc, &err),
          "empty rejected");
    if (mvb && mvb->size > 0) {
        /* Truncations at structural boundaries. */
        static const size_t cuts[] = {16, 100, 4096, 65536};
        for (size_t i = 0; i < sizeof cuts / sizeof cuts[0]; ++i) {
            if (cuts[i] >= mvb->size) continue;
            CHECK(!winhelp_document_open(
                      sl_const_byte_span(mvb->data, cuts[i]),
                      &doc, &err),
                  "truncation %zu rejected", cuts[i]);
        }
        /* Corrupt the size field / magic. */
        SlBytes copy;
        sl_bytes_init(&copy);
        sl_bytes_append(&copy, mvb->data, mvb->size);
        copy.data[0] ^= 0xff;
        CHECK(!winhelp_document_open(
                  sl_const_byte_span(copy.data, copy.size), &doc,
                  &err),
              "bad magic rejected");
        copy.data[0] ^= 0xff;
        copy.data[12] ^= 0xff;
        CHECK(!winhelp_document_open(
                  sl_const_byte_span(copy.data, copy.size), &doc,
                  &err),
              "bad size rejected");
        sl_bytes_free(&copy);
    }
    sl_string_free(&err);
    WinHelpDocument_free(&doc);
}

/* ---- Deterministic mutation fuzz ---- */
static uint64_t g_rng = 0x30b1e5eed1234567ULL;
static uint32_t rng_next(void) {
    g_rng ^= g_rng << 13;
    g_rng ^= g_rng >> 7;
    g_rng ^= g_rng << 17;
    return (uint32_t)(g_rng >> 32);
}
static void test_fuzz(const SlBytes *seed, int iterations) {
    if (!seed || seed->size == 0 || iterations <= 0) return;
    SlBytes work;
    sl_bytes_init(&work);
    sl_bytes_append(&work, seed->data, seed->size);
    size_t opened = 0;
    for (int it = 0; it < iterations; ++it) {
        memcpy(work.data, seed->data, seed->size);
        const int mutations = 1 + (int)(rng_next() % 8);
        for (int m = 0; m < mutations; ++m) {
            const size_t at = rng_next() % work.size;
            work.data[at] = (uint8_t)rng_next();
        }
        WinHelpDocument doc;
        WinHelpDocument_init(&doc);
        if (winhelp_document_open(
                sl_const_byte_span(work.data, work.size), &doc,
                NULL)) {
            ++opened;
            /* Exercise lookups/search on whatever parsed. */
            (void)winhelp_document_search(&doc, "the", NULL, 0);
            (void)winhelp_mvindex_block_for_term(&doc, "the");
            for (size_t i = 0; i < doc.catalog_offsets.size; ++i)
                (void)winhelp_document_catalog_topic(&doc, i);
            for (size_t i = 0; i < doc.titles.size; ++i)
                (void)winhelp_document_title_topic(&doc, i);
            for (size_t t = 0; t < doc.topics.size; ++t)
                for (size_t h = 0;
                     h < doc.topics.data[t].hotspots.size; ++h)
                    (void)winhelp_document_follow_hotspot(
                        &doc, &doc.topics.data[t], h);
            /* Bitmap decode on mutated picture entries. */
            for (size_t e = 0; e < doc.file.entries.size; ++e) {
                const char *name =
                    doc.file.entries.data[e].name.data;
                if (!name || name[0] != '|') continue;
                WinHelpBitmap bmp;
                WinHelpBitmap_init(&bmp);
                (void)winhelp_bitmap_decode(
                    winhelp_entry_data(&doc.file,
                                       &doc.file.entries.data[e]),
                    &bmp);
                WinHelpBitmap_free(&bmp);
            }
        }
        WinHelpDocument_free(&doc);
    }
    printf("fuzz: %d iterations, %zu opened\n", iterations,
           opened);
    sl_bytes_free(&work);
}

/* ---- Render helper ---- */
static size_t render_surface(MainLoop *loop, const char *name) {
    Framebuffer fb;
    Framebuffer_init(&fb, 640, 498, 0);
    const bool ok = MainLoop_draw_help(loop, &fb);
    CHECK(ok, "render %s", name);
    size_t nonwhite = 0;
    bool colors[256] = {false};
    size_t distinct = 0;
    for (size_t i = 0; i < fb.pixels.size; ++i) {
        if (fb.pixels.data[i] != 15) ++nonwhite;
        if (!colors[fb.pixels.data[i]]) {
            colors[fb.pixels.data[i]] = true;
            ++distinct;
        }
    }
    CHECK(nonwhite > 3000, "render %s nonblank %zu", name,
          nonwhite);
    CHECK(distinct >= 5, "render %s colors %zu", name, distinct);
    const char *dir = getenv("SIMLIFE_MVB_RENDER_DIR");
    if (dir && dir[0]) {
        char path[1024];
        snprintf(path, sizeof path, "%s/%s.ppm", dir, name);
        Palette palette;
        default_palette(&palette);
        SlBytes ppm;
        sl_bytes_init(&ppm);
        Framebuffer_ppm_bytes(&fb, &palette, &ppm);
        FILE *fp = fopen(path, "wb");
        if (fp) {
            fwrite(ppm.data, 1, ppm.size, fp);
            fclose(fp);
        }
        sl_bytes_free(&ppm);
    }
    Framebuffer_free(&fb);
    return nonwhite;
}

static void test_mvb_disc(const char *disc, int fuzz_iters) {
    SlBytes bytes;
    sl_bytes_init(&bytes);
    CHECK(read_disc(disc, "SIMLIFE.MVB", &bytes), "read MVB");
    if (bytes.size == 0) { sl_bytes_free(&bytes); return; }
    test_malformed(&bytes);
    test_fuzz(&bytes, fuzz_iters);
    SlBytes hlp;
    sl_bytes_init(&hlp);
    if (read_disc(disc, "SL31.HLP", &hlp))
        test_fuzz(&hlp, fuzz_iters / 2);
    sl_bytes_free(&hlp);

    WinHelpDocument doc;
    WinHelpDocument_init(&doc);
    SlString err;
    sl_string_init(&err);
    CHECK(winhelp_document_open(
              sl_const_byte_span(bytes.data, bytes.size), &doc,
              &err),
          "MVB opens (%s)", err.data ? err.data : "");
    sl_string_free(&err);
    /* Item-3 grammar counts. */
    CHECK(doc.config_macros.size == 40, "config macros %zu",
          doc.config_macros.size);
    CHECK(doc.has_catalog && doc.catalog_offsets.size == 10,
          "catalog %zu", doc.catalog_offsets.size);
    CHECK(doc.catalog_header[0] == 0x1111 &&
              doc.catalog_header[3] == 11,
          "catalog header");
    CHECK(doc.titles.size == 11, "titles %zu", doc.titles.size);
    for (size_t i = 0; i < doc.catalog_offsets.size; ++i) {
        CHECK(doc.catalog_offsets.data[i] ==
                  doc.titles.data[i + 1].offset,
              "catalog %zu == title offset", i);
        CHECK(winhelp_document_catalog_topic(&doc, i) != NULL,
              "catalog %zu resolves", i);
    }
    for (size_t i = 0; i < doc.titles.size; ++i)
        CHECK(winhelp_document_title_topic(&doc, i) != NULL,
              "title %zu resolves", i);
    CHECK(doc.keyword_maps.size == 9, "kwmaps %zu",
          doc.keyword_maps.size);
    CHECK(doc.has_mvindex && doc.mvindex_pages == 99,
          "mvindex pages %zu", doc.mvindex_pages);
    CHECK(doc.mvindex_directory.size == 47, "mvindex dir %zu",
          doc.mvindex_directory.size);
    CHECK(doc.mvindex_directory.data[0].block_id == 0 &&
              doc.mvindex_directory.data[46].block_id == 48,
          "mvindex dir ids");
    CHECK(winhelp_mvindex_block_for_term(&doc, "able") == 0,
          "block able");
    CHECK(winhelp_mvindex_block_for_term(&doc, "the") == 39,
          "block the");
    CHECK(winhelp_mvindex_block_for_term(&doc, "0") == -1,
          "block numeric");
    CHECK(doc.fts_word_count == 3333, "fts words %zu",
          doc.fts_word_count);
    CHECK(doc.tabs.size == 6, "tabs %zu", doc.tabs.size);
    CHECK(doc.toc_start_level == 2 && doc.index_show == 0,
          "init toc/index");
    CHECK(doc.print_topics.size == 7, "print topics %zu",
          doc.print_topics.size);
    CHECK(doc.window_names.size == 3, "windows %zu",
          doc.window_names.size);
    for (int s = 0; s < 5; ++s)
        CHECK(winhelp_document_keyword_list_name(&doc, s)[0] != 0,
              "keyword list %d named", s);
    int kinds[6] = {0, 0, 0, 0, 0, 0};
    for (size_t t = 0; t < doc.topics.size; ++t)
        for (size_t i = 0; i < doc.topics.data[t].pictures.size;
             ++i)
            kinds[doc.topics.data[t].pictures.data[i]
                      .object_kind]++;
    CHECK(kinds[WINHELP_OBJECT_BITMAP] == 313 &&
              kinds[WINHELP_OBJECT_LINE] == 128 &&
              kinds[WINHELP_OBJECT_BLOCK] == 6 &&
              kinds[WINHELP_OBJECT_TOC] == 1 &&
              kinds[WINHELP_OBJECT_OTHER] == 0 &&
              kinds[WINHELP_OBJECT_NONE] == 116,
          "object kinds %d %d %d %d %d %d", kinds[0], kinds[1],
          kinds[2], kinds[3], kinds[4], kinds[5]);
    WinHelpDocument_free(&doc);

    /* Viewer: chrome, surfaces, controls through real input. */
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
    /* No data: viewer closed, draw/key/click clean. */
    Framebuffer fb0;
    Framebuffer_init(&fb0, 640, 498, 0);
    CHECK(!MainLoop_draw_help(&loop, &fb0), "no-data draw false");
    CHECK(!MainLoop_on_help_key(&loop, 'I'), "no-data key false");
    CHECK(!MainLoop_on_help_click(&loop, 100, 100, NULL),
          "no-data click false");
    Framebuffer_free(&fb0);

    CHECK(MainLoop_load_help(
              &loop, sl_const_byte_span(bytes.data, bytes.size)),
          "load MVB");
    /* Config macros: goto menu built, routines registered,
     * splash shown first (IfThen/SaveMark). */
    CHECK(loop.help_nav.goto_count == 6, "goto items %d",
          loop.help_nav.goto_count);
    CHECK(loop.help_nav.menu_count >= 3, "menus %d",
          loop.help_nav.menu_count);
    CHECK(loop.help_nav.routines_registered == 14,
          "routines %d", loop.help_nav.routines_registered);
    CHECK(loop.help_nav.macro_rejected == 0,
          "config macros all recognised, rejected %d",
          loop.help_nav.macro_rejected);
    CHECK(MainLoop_help_open(&loop) &&
              loop.help_view.topic ==
                  &loop.help_doc.topics.data[9],
          "splash topic first");
    render_surface(&loop, "mvb_splash");

    CHECK(MainLoop_open_help_contents(&loop), "contents");
    CHECK(loop.help_view.topic == &loop.help_doc.topics.data[0],
          "contents topic");
    CHECK(strcmp(loop.help_nav.footer, "Contents") == 0 &&
              loop.help_nav.active_tab == 0,
          "entry macro footer/tab: %s/%d", loop.help_nav.footer,
          loop.help_nav.active_tab);
    render_surface(&loop, "mvb_toc");

    /* TOC click: first entry (Credits) at text_top 70. */
    CHECK(MainLoop_on_help_click(&loop, 80, 72, NULL),
          "toc click");
    CHECK(loop.help_view.topic == &loop.help_doc.topics.data[1],
          "toc click -> credits");
    CHECK(strcmp(loop.help_nav.footer, "Credits") == 0,
          "credits footer");
    render_surface(&loop, "mvb_credits");
    /* Back button (rightmost chrome button). */
    MainLoop_on_help_click(&loop, 580, 56, NULL);
    CHECK(loop.help_view.topic == &loop.help_doc.topics.data[0],
          "back button -> contents");

    /* Tab click: third tab (Tutorial) -- tabs start x50,
     * widths from embedded font; click far into tab row and
     * verify via macro exec instead for exactness, then a
     * real click on the first tab. */
    CHECK(MainLoop_help_exec_macro(
              &loop, sl_string_cstr(
                         &loop.help_doc.tabs.data[2].macro)),
          "tab macro exec");
    CHECK(loop.help_view.topic == &loop.help_doc.topics.data[4],
          "tab -> tutorial");
    CHECK(loop.help_nav.active_tab == 2, "tutorial tab active");
    CHECK(strcmp(loop.help_nav.footer, "Tutorial") == 0,
          "tutorial footer");
    render_surface(&loop, "mvb_tutorial");
    MainLoop_on_help_click(&loop, 60, 56, NULL); /* Intro tab */
    CHECK(loop.help_view.topic == &loop.help_doc.topics.data[2],
          "intro tab click -> introduction");
    render_surface(&loop, "mvb_introduction");

    /* Goto menu: G, render, digit select, reopen + click. */
    MainLoop_on_help_key(&loop, 'G');
    CHECK(loop.help_nav.surface == 2, "goto surface");
    render_surface(&loop, "mvb_goto");
    MainLoop_on_help_key(&loop, '4'); /* Glossary item */
    CHECK(loop.help_view.topic == &loop.help_doc.topics.data[6],
          "goto digit -> glossary");
    MainLoop_on_help_key(&loop, 'G');
    MainLoop_on_help_click(&loop, 400, 68, NULL); /* first item */
    CHECK(loop.help_view.topic == &loop.help_doc.topics.data[2],
          "goto click -> introduction");

    /* Index surface: I, set switch, scroll, Enter jump,
     * reopen and click a keyword. */
    MainLoop_on_help_key(&loop, 'I');
    CHECK(loop.help_nav.surface == 1, "index surface");
    render_surface(&loop, "mvb_index");
    MainLoop_on_help_key(&loop, '4');
    CHECK(loop.help_nav.index_set == 4, "index set 4");
    MainLoop_on_help_key(&loop, 0x28); /* Down */
    CHECK(loop.help_nav.index_sel == 1, "index sel down");
    MainLoop_on_help_key(&loop, 0x0d); /* Enter */
    CHECK(loop.help_nav.surface == 0 &&
              MainLoop_help_open(&loop),
          "index enter jumps");
    MainLoop_on_help_key(&loop, 'I');
    MainLoop_on_help_key(&loop, '0');
    render_surface(&loop, "mvb_index0");
    /* First keyword row: text_top 70 + header line. */
    MainLoop_on_help_click(&loop, 80, 92, NULL);
    CHECK(loop.help_nav.surface == 0, "index click jumps");

    /* Search button + prompt + next hit. */
    MainLoop_on_help_click(&loop, 500, 56, NULL); /* Search btn */
    CHECK(loop.help_nav.searching, "search button opens prompt");
    render_surface(&loop, "mvb_search");
    const char *word = "CLIMATE";
    for (const char *p = word; *p; ++p)
        MainLoop_on_help_key(&loop, *p);
    MainLoop_on_help_key(&loop, 0x0d);
    CHECK(loop.help_nav.has_hit, "search hit");
    MainLoop_on_help_key(&loop, 'N');
    CHECK(loop.help_nav.has_hit, "next hit");

    /* Bookmark define/jump, print status, unknown macro. */
    MainLoop_on_help_key(&loop, 'B');
    CHECK(loop.help_nav.has_bookmark, "bookmark defined");
    const size_t bookmark_topic = loop.help_nav.bookmark_topic;
    MainLoop_open_help_contents(&loop);
    MainLoop_on_help_key(&loop, 'J');
    CHECK(loop.help_view.topic ==
              &loop.help_doc.topics.data[bookmark_topic],
          "bookmark jump");
    MainLoop_on_help_key(&loop, 'P');
    CHECK(strstr(loop.help_nav.status, "Print") != NULL,
          "print status: %s", loop.help_nav.status);
    const int rejected_before = loop.help_nav.macro_rejected;
    CHECK(!MainLoop_help_exec_macro(&loop, "EvilVerb(`x')"),
          "unknown macro rejected");
    CHECK(loop.help_nav.macro_rejected == rejected_before + 1,
          "rejection counted");
    CHECK(!MainLoop_help_exec_macro(&loop, "JumpID(`NOPE')"),
          "unresolvable jump rejected cleanly");

    /* Contents button, browse, close. */
    MainLoop_on_help_click(&loop, 360, 56, NULL); /* Contents */
    CHECK(loop.help_view.topic == &loop.help_doc.topics.data[0],
          "contents button");
    MainLoop_on_help_key(&loop, 0x27); /* Right browse */
    CHECK(loop.help_view.topic == &loop.help_doc.topics.data[1],
          "browse next");
    MainLoop_on_help_key(&loop, 0x1b); /* Esc */
    CHECK(!MainLoop_help_open(&loop), "esc closes");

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
    test_macro_parse();
    test_malformed(NULL);
    const int fuzz_iters = argc > 2 ? atoi(argv[2]) : 300;
    if (argc > 1 && argv[1][0]) {
        test_mvb_disc(argv[1], fuzz_iters);
        test_checksum_disc(argv[1]);
    }
    printf("session30_item3: %d checks, %d failures\n", g_checks,
           g_failures);
    return g_failures ? 1 : 0;
}
