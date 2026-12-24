/* Session 21 sweep 4: file-format completeness.
 * Every disc file type parsed/rendered/round-tripped where the
 * port consumes it; WINGALF records classified used/unused
 * against binary loader evidence; malformed variants (truncation
 * at structural boundaries, lying counts/offsets, cycles) must
 * fail cleanly.  See notes/session21_sweep4.md.
 * ctest mode is sampled; SIMLIFE_SWEEP4_LONG=1 densifies. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "test_compat.h"
#include <sys/stat.h>

#include "data_files.h"
#include "dump.h"
#include "font.h"
#include "game_state_io.h"
#include "help_viewer.h"
#include "menu_model.h"
#include "midi.h"
#include "render.h"
#include "shim/win16_shim.h"
#include "sound.h"
#include "sound_main.h"
#include "tile_set.h"
#include "ui_draw.h"
#include "ui_windows.h"
#include "world.h"

static int checks = 0, failures = 0;
static long malformed_cases = 0;
static bool long_mode = false;
#define CHECK(cond, ...)                                                \
    do {                                                                \
        ++checks;                                                       \
        if (!(cond)) {                                                  \
            ++failures;                                                 \
            printf("FAIL %s:%d: ", __FILE__, __LINE__);                 \
            printf(__VA_ARGS__);                                        \
            printf("\n");                                               \
        }                                                               \
    } while (0)

/* ---- small helpers ------------------------------------------------ */
static bool read_path(const char *path, SlBytes *out) {
    sl_bytes_init(out);
    return sl_read_file(path, out);
}
static void join_path(char *buf, size_t cap, const char *dir,
                      const char *name) {
    size_t dl = strlen(dir), nl = strlen(name);
    if (dl + 1 + nl + 1 > cap) {
        buf[0] = '\0';
        return;
    }
    memcpy(buf, dir, dl);
    buf[dl] = '/';
    memcpy(buf + dl + 1, name, nl + 1);
}
static SlBytes bytes_dup(const SlBytes *b) {
    SlBytes out;
    sl_bytes_init(&out);
    sl_bytes_assign(&out, b);
    return out;
}
static bool bytes_eq(const SlBytes *a, const SlBytes *b) {
    return a->size == b->size &&
           (a->size == 0 || memcmp(a->data, b->data, a->size) == 0);
}
static void put_be16(SlBytes *b, size_t at, uint16_t v) {
    b->data[at] = (uint8_t)(v >> 8);
    b->data[at + 1] = (uint8_t)v;
}
static void put_be32(SlBytes *b, size_t at, uint32_t v) {
    b->data[at] = (uint8_t)(v >> 24);
    b->data[at + 1] = (uint8_t)(v >> 16);
    b->data[at + 2] = (uint8_t)(v >> 8);
    b->data[at + 3] = (uint8_t)v;
}
static void put_le32(SlBytes *b, size_t at, uint32_t v) {
    b->data[at] = (uint8_t)v;
    b->data[at + 1] = (uint8_t)(v >> 8);
    b->data[at + 2] = (uint8_t)(v >> 16);
    b->data[at + 3] = (uint8_t)(v >> 24);
}
static uint16_t get_le16(const uint8_t *p) {
    return (uint16_t)(p[0] | (p[1] << 8));
}
static uint32_t get_le32(const uint8_t *p) {
    return (uint32_t)get_le16(p) | ((uint32_t)get_le16(p + 2) << 16);
}
static uint64_t fnv(const uint8_t *p, size_t n) {
    uint64_t h = 14695981039346656037ull;
    for (size_t i = 0; i < n; ++i) {
        h ^= p[i];
        h *= 1099511628211ull;
    }
    return h;
}

/* Directory listing (names only, sorted by caller if needed). */
typedef struct { char **data; size_t size, cap; } NameVec;
/* Recursive: ORGOTS/ANIMALS and PLANTS nest species files in
 * category subdirectories.  Entries are paths relative to dir. */
static void list_dir_rec(const char *dir, const char *prefix,
                         NameVec *out) {
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        if (e->d_name[0] == '.') continue;
        char path[1024], rel[1024];
        struct stat st;
        join_path(path, sizeof path, dir, e->d_name);
        if (prefix[0])
            snprintf(rel, sizeof rel, "%s/%s", prefix, e->d_name);
        else
            snprintf(rel, sizeof rel, "%s", e->d_name);
        if (stat(path, &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) {
            list_dir_rec(path, rel, out);
            continue;
        }
        if (!S_ISREG(st.st_mode)) continue;
        char *copy = (char *)malloc(strlen(rel) + 1);
        strcpy(copy, rel);
        SL_VEC_PUSH(*out, copy);
    }
    closedir(d);
}
static void list_dir(const char *dir, NameVec *out) {
    list_dir_rec(dir, "", out);
}
static int cmp_name(const void *a, const void *b) {
    return strcmp(*(char *const *)a, *(char *const *)b);
}
static void free_names(NameVec *v) {
    for (size_t i = 0; i < v->size; ++i) free(v->data[i]);
    SL_VEC_FREE(*v);
}
static bool has_ext(const char *name, const char *ext) {
    size_t n = strlen(name), m = strlen(ext);
    if (n < m) return false;
    for (size_t i = 0; i < m; ++i) {
        char a = name[n - m + i], b = ext[i];
        if (a >= 'a' && a <= 'z') a = (char)(a - 'a' + 'A');
        if (b >= 'a' && b <= 'z') b = (char)(b - 'a' + 'A');
        if (a != b) return false;
    }
    return true;
}

/* ---- synthetic malformed parsers (no disc needed) ----------------- */
static void test_synthetic_malformed(void) {
    SlString err;
    sl_string_init(&err);

    /* MacBinary species: empty / short / lying fork length. */
    {
        SpeciesFile f;
        SpeciesFile_init(&f);
        SlBytes b;
        sl_bytes_init(&b);
        ++malformed_cases;
        CHECK(!parse_species_file(&b, &f, &err), "empty species");
        sl_bytes_resize(&b, 200);
        memset(b.data, 0, b.size);
        memcpy(b.data + 69, "SMLS", 4);
        put_be32(&b, 83, 0xffffffffu);
        ++malformed_cases;
        CHECK(!parse_species_file(&b, &f, &err), "lying fork len");
        SpeciesFile_free(&f);
        sl_bytes_free(&b);
    }
    /* recompute_lif_tail / save guards: NULL options is defaults,
     * NULL file/bio is a clean error (was a segfault). */
    {
        LifFile lif;
        LifFile_init(&lif);
        sl_bytes_resize(&lif.bio_raw, 1702);
        memset(lif.bio_raw.data, 0, 1702);
        lif.rows = 2;
        lif.cols = 3;
        ++malformed_cases;
        CHECK(recompute_lif_tail(&lif, NULL, &err),
              "recompute NULL options: %s", sl_string_cstr(&err));
        LifFile huge;
        LifFile_init(&huge);
        sl_bytes_resize(&huge.bio_raw, 1702);
        memset(huge.bio_raw.data, 0, 1702);
        huge.rows = 65535;
        huge.cols = 65535;
        sl_bytes_resize(&huge.layers[0], 16);
        ++malformed_cases;
        CHECK(!recompute_lif_tail(&huge, NULL, &err),
              "recompute huge grid rejected");
        LifFile_free(&huge);
        LifFile_free(&lif);
        SlBytes out;
        sl_bytes_init(&out);
        ++malformed_cases;
        CHECK(!save_lif_file(NULL, NULL, NULL, &out, &err),
              "save NULL guards");
        sl_bytes_free(&out);
    }
    /* Framebuffer clipping at int extremes (was signed overflow). */
    {
        Framebuffer fb;
        Framebuffer_init(&fb, 64, 64, 0);
        ++malformed_cases;
        Framebuffer_fill_rect(&fb, 2147483640, 2147483640, 100, 100, 1);
        Framebuffer_fill_rect(&fb, -2147483640, -2147483640, 100, 100, 1);
        Framebuffer_fill_rect(&fb, 10, 10, 2147483647, 2147483647, 2);
        uint8_t px = 0;
        CHECK(Framebuffer_get_pixel(&fb, 63, 63, &px) && px == 2,
              "fill_rect extreme clip");
        Framebuffer_free(&fb);
    }
    /* Picture: unknown depth, huge dims with tiny payload. */
    {
        uint8_t hdr[12] = {0};
        Picture pic;
        Picture_init(&pic);
        hdr[2] = 0x02; /* unknown depth */
        hdr[8] = 16;
        hdr[10] = 16;
        ++malformed_cases;
        CHECK(!decode_picture(sl_const_byte_span(hdr, sizeof hdr), 8,
                              &pic),
              "picture unknown depth rejected");
        hdr[2] = 0x84;
        hdr[8] = 0xff; hdr[9] = 0x0f; /* 4095 */
        hdr[10] = 0xff; hdr[11] = 0x0f;
        ++malformed_cases;
        CHECK(!decode_picture(sl_const_byte_span(hdr, sizeof hdr), 8,
                              &pic),
              "picture huge dims tiny payload rejected");
        Picture_free(&pic);
        /* blit at int extremes */
        Picture small;
        Picture_init(&small);
        small.width = 4;
        small.height = 4;
        sl_bytes_resize(&small.pixels, 16);
        memset(small.pixels.data, 1, 16);
        Framebuffer fb;
        Framebuffer_init(&fb, 8, 8, 0);
        ++malformed_cases;
        CHECK(blit_picture(&fb, &small, 2147483640, -2147483640,
                           sl_optional_recti_none(),
                           sl_optional_u8_none()) == 0,
              "blit extreme dst");
        Framebuffer_free(&fb);
        Picture_free(&small);
    }
    /* LZSS: truncated / self-referential match at start. */
    {
        SlBytes out;
        sl_bytes_init(&out);
        const uint8_t bad1[] = {0x00, 0x00}; /* match, missing byte */
        ++malformed_cases;
        CHECK(!lzss_unpack(sl_const_byte_span(bad1, sizeof bad1), 10,
                           &out),
              "lzss truncated match");
        const uint8_t bad2[] = {0xff, 'A'};
        ++malformed_cases;
        CHECK(!lzss_unpack(sl_const_byte_span(bad2, sizeof bad2), 100,
                           &out),
              "lzss truncated literals");
        sl_bytes_free(&out);
    }
    /* NFNT: negative wid_max, extreme loc table (clamped draw). */
    {
        NfntFont f;
        NfntFont_init(&f);
        uint8_t raw[26 + 8 + 24];
        memset(raw, 0, sizeof raw);
        /* type 0x9001, first 0 last 0, wid_max -1, rect 8x2,
         * row_words 1 */
        raw[0] = 0x90; raw[1] = 0x01;
        raw[6] = 0xff; raw[7] = 0xff; /* wid_max = -1 */
        raw[12] = 0; raw[13] = 8;
        raw[14] = 0; raw[15] = 2;
        raw[24] = 0; raw[25] = 1;
        ++malformed_cases;
        CHECK(!parse_nfnt(sl_const_byte_span(raw, sizeof raw), &f),
              "nfnt negative wid_max rejected");
        NfntFont_free(&f);
        /* hand-built extreme glyph: loc -32768..32767 */
        NfntFont_init(&f);
        f.first_char = 0; f.last_char = 0; f.rect_height = 128;
        f.row_words = 512; f.wid_max = 8; f.kern_max = 0;
        sl_bytes_resize(&f.bitmap, 512 * 2 * 128);
        memset(f.bitmap.data, 0xff, f.bitmap.size);
        int16_t locs[3] = {-32768, 32767, 32767};
        uint16_t ows[3] = {0x00ff, 0x00ff, 0x00ff};
        for (int i = 0; i < 3; ++i) {
            SL_VEC_PUSH(f.loc, locs[i]);
            SL_VEC_PUSH(f.ow, ows[i]);
        }
        Framebuffer fb;
        Framebuffer_init(&fb, 64, 64, 0);
        ++malformed_cases;
        int adv = draw_nfnt_text(&fb, &f, 0, 0, sl_string_view("A"),
                                 1, sl_optional_u8_some(0));
        CHECK(adv == 255, "nfnt extreme glyph advance %d", adv);
        Framebuffer_free(&fb);
        NfntFont_free(&f);
    }
    /* FON: truncated resource table yields no partial faces. */
    {
        FonFaceVec v;
        FonFaceVec_init(&v);
        uint8_t raw[0x80];
        memset(raw, 0, sizeof raw);
        raw[0] = 'M'; raw[1] = 'Z';
        raw[0x3c] = 0x40; /* NE at 0x40 */
        raw[0x40] = 'N'; raw[0x41] = 'E';
        raw[0x40 + 36] = 0x10; /* resource table at +0x10 */
        raw[0x40 + 50] = 4;    /* align shift */
        /* table: shift word, then type 0x8008 count 5, no entries */
        size_t t = 0x40 + 0x10;
        raw[t] = 4;
        raw[t + 2] = 0x08; raw[t + 3] = 0x80;
        raw[t + 4] = 5;
        ++malformed_cases;
        parse_fon(sl_const_byte_span(raw, sizeof raw), &v);
        CHECK(v.size == 0, "fon truncated table: %zu faces", v.size);
        FonFaceVec_free(&v);
    }
    /* MIDI: zero tracks, overlong VLQ, running status first,
     * lying chunk length, meta length past chunk. */
    {
        const uint8_t zero_trk[] = {'M','T','h','d',0,0,0,6,0,1,0,0,0,240};
        Smf s = parse_smf(sound_byte_span(zero_trk, sizeof zero_trk));
        ++malformed_cases;
        CHECK(!s.ok, "midi zero tracks rejected");
        Smf_free(&s);
        const uint8_t bad_vlq[] = {'M','T','h','d',0,0,0,6,0,1,0,1,0,240,
            'M','T','r','k',0,0,0,6,0xff,0xff,0xff,0xff,0x7f,0x90};
        s = parse_smf(sound_byte_span(bad_vlq, sizeof bad_vlq));
        ++malformed_cases;
        CHECK(!s.ok, "midi overlong VLQ rejected");
        Smf_free(&s);
        const uint8_t run_first[] = {'M','T','h','d',0,0,0,6,0,1,0,1,0,240,
            'M','T','r','k',0,0,0,4,0,0x3c,0x40,0};
        s = parse_smf(sound_byte_span(run_first, sizeof run_first));
        ++malformed_cases;
        CHECK(!s.ok, "midi running status first rejected");
        Smf_free(&s);
        const uint8_t lying[] = {'M','T','h','d',0,0,0,6,0,1,0,1,0,240,
            'M','T','r','k',0xff,0xff,0xff,0xff,0,0xff,0x2f,0};
        s = parse_smf(sound_byte_span(lying, sizeof lying));
        ++malformed_cases;
        CHECK(!s.ok, "midi lying chunk length rejected");
        Smf_free(&s);
    }
    /* Phrase expansion bomb: 2-byte codes -> 60 KB phrase must
     * hit the absolute cap, not allocate 120 MB. */
    {
        WinHelpPhrases ph;
        WinHelpPhrases_init(&ph);
        SlString big;
        sl_string_init(&big);
        for (int i = 0; i < 60000; ++i) sl_string_push(&big, 'A');
        SL_VEC_PUSH(ph.phrases, big);
        SlBytes stored;
        sl_bytes_init(&stored);
        for (int i = 0; i < 2000; ++i) {
            sl_bytes_push(&stored, 1);
            sl_bytes_push(&stored, 0);
        }
        SlBytes out;
        sl_bytes_init(&out);
        ++malformed_cases;
        CHECK(!winhelp_phrase_expand(
                  &ph, sl_const_byte_span(stored.data, stored.size),
                  2000u * 60000u, &out),
              "phrase bomb capped");
        CHECK(out.size == 0, "phrase bomb no partial output");
        sl_bytes_free(&out);
        sl_bytes_free(&stored);
        WinHelpPhrases_free(&ph);
    }
    /* WinHelp container: lying directory offset / size field. */
    {
        WinHelpFile hf;
        WinHelpFile_init(&hf);
        uint8_t raw[64];
        memset(raw, 0, sizeof raw);
        raw[0] = 0x3f; raw[1] = 0x5f; raw[2] = 0x03;
        put_le32(&(SlBytes){raw, sizeof raw, sizeof raw}, 4, 0xfffffff0u);
        raw[12] = 64;
        ++malformed_cases;
        CHECK(!winhelp_parse(sl_const_byte_span(raw, sizeof raw), &hf,
                             &err),
              "help lying dir offset");
        WinHelpFile_free(&hf);
    }
    /* Menu / popup / dump-table malformed payloads. */
    {
        PopupMenu m;
        PopupMenu_init(&m);
        const uint8_t trunc[] = {0, 4, 6, 'C', 'e'};
        ++malformed_cases;
        parse_popup(sl_const_byte_span(trunc, sizeof trunc), &m);
        CHECK(!m.ok || m.items.size <= 1, "popup truncated clean");
        PopupMenu_free(&m);
        MenuBar bar;
        MenuBar_init(&bar);
        uint8_t lying[16];
        memset(lying, 0xff, sizeof lying);
        ++malformed_cases;
        parse_menu_bar(sl_const_byte_span(lying, sizeof lying), &bar);
        CHECK(!bar.ok, "menu bar lying offsets rejected");
        MenuBar_free(&bar);
        DumpStringTable t;
        DumpStringTable_init(&t);
        const uint8_t dt[] = {0, 5, 3, 'a', 'b'};
        ++malformed_cases;
        CHECK(!dump_string_table_parse(sl_const_byte_span(dt, sizeof dt),
                                       &t),
              "dump table truncated rejected");
        DumpStringTable_free(&t);
    }
    /* NE resources: lying offsets/counts. */
    {
        uint8_t raw[256];
        memset(raw, 0, sizeof raw);
        raw[0] = 'M'; raw[1] = 'Z';
        raw[0x3c] = 0x40;
        raw[0x40] = 'N'; raw[0x41] = 'E';
        Win16NeParseResult r =
            shim_parse_ne_resources(shim_byte_span(raw, sizeof raw));
        ++malformed_cases;
        CHECK(!r.ok || r.resources.size == 0, "NE empty table clean");
        Win16NeParseResult_free(&r);
        Win16DialogParseResult d = shim_parse_dialog_template(
            shim_byte_span(raw, 10));
        ++malformed_cases;
        CHECK(!d.ok, "dialog truncated rejected");
        Win16DialogParseResult_free(&d);
    }
    /* CFG/profile malformed + round-trip. */
    {
        SoundMainConfig cfg;
        SoundMainConfig_init(&cfg);
        ++malformed_cases;
        CHECK(!sound_main_config_parse_cfg(&cfg, "Sound Mode: x\n"),
              "cfg non-numeric rejected");
        CHECK(cfg.sound_mode == 1 && !cfg.sound_mode_present,
              "cfg malformed leaves default");
        CHECK(sound_main_config_parse_cfg(&cfg, "Display Mode: ?\r\n"
                                               "Sound Mode: 0\r\n"),
              "cfg disc shape parses");
        CHECK(cfg.sound_mode == 0 && cfg.sound_mode_present,
              "cfg sound mode 0");
        SoundMainConfig prof;
        SoundMainConfig_init(&prof);
        int applied = sound_main_config_parse_profile(
            &prof, "[SimLife]\nmusic=1\nanimalsound=x\nothersound=0\n"
                   "[Other]\nmusic=0\n");
        CHECK(applied == 2 && prof.music_on && !prof.other_sound_on &&
                  !prof.animal_sound_on,
              "profile parse applied=%d", applied);
        SlString text = sound_main_config_profile_text(&prof);
        SoundMainConfig prof2;
        SoundMainConfig_init(&prof2);
        CHECK(sound_main_config_parse_profile(
                  &prof2, sl_string_cstr(&text)) == 3 &&
                  prof2.music_on == prof.music_on &&
                  prof2.other_sound_on == prof.other_sound_on,
              "profile round-trip");
        sl_string_free(&text);
        /* huge value clamps, no wrap to negative */
        SoundMainConfig big;
        SoundMainConfig_init(&big);
        ++malformed_cases;
        CHECK(sound_main_config_parse_cfg(
                  &big, "Sound Mode: 99999999999999999999\n") &&
                  big.sound_mode > 0,
              "cfg huge value clamped %d", big.sound_mode);
    }
    sl_string_free(&err);
}

/* ---- MacBinary species/zoo/LIF (all 110 disc files) -------------- */
static void species_round_trip(const SlBytes *bytes, const char *name,
                               int expect_count, bool expect_animal) {
    SpeciesFile f;
    SpeciesFile_init(&f);
    SlString err;
    sl_string_init(&err);
    bool ok = parse_species_file(bytes, &f, &err);
    CHECK(ok, "%s parse: %s", name, sl_string_cstr(&err));
    if (ok) {
        CHECK((int)f.count == expect_count, "%s count %d", name,
              (int)f.count);
        CHECK(f.is_animal == expect_animal, "%s is_animal", name);
        CHECK(f.chunk_version <= 1, "%s chunk version", name);
        CHECK(f.records.size == (size_t)expect_count, "%s records",
              name);
        SlBytes out;
        sl_bytes_init(&out);
        SpeciesFile_serialize(&f, &out);
        CHECK(bytes_eq(&out, bytes), "%s byte-identical round-trip",
              name);
        sl_bytes_free(&out);
        /* Icon render determinism + mono derivation for every
         * record: load into a tile bank twice, checksums equal;
         * mono regenerated from colour matches the converter. */
        for (size_t i = 0; i < f.records.size; ++i) {
            TileSet a, b;
            TileSet_init(&a);
            TileSet_init(&b);
            CHECK(tile_set_load_species_record(
                      &a, &f.records.data[i], 0, f.header.color_flag),
                  "%s record %zu icons load", name, i);
            CHECK(tile_set_load_species_record(
                      &b, &f.records.data[i], 0, f.header.color_flag),
                  "%s record %zu icons reload", name, i);
            CHECK(tile_set_checksum(&a) == tile_set_checksum(&b),
                  "%s record %zu icon determinism", name, i);
            TileSet_free(&a);
            TileSet_free(&b);
            const SlBytes *color = &f.records.data[i].color_icons;
            const SlBytes *mono = &f.records.data[i].mono_icons;
            size_t icons = color->size / 128;
            for (size_t k = 0; k < icons; ++k) {
                uint8_t regen[32];
                tile_icon_color_to_mono(color->data + k * 128, regen);
                /* File mono icons are NOT read by the original
                 * loader; they are regenerated.  Count agreement
                 * is reported in the note, not asserted here. */
                (void)regen;
                (void)mono;
            }
        }
    }
    SpeciesFile_free(&f);
    sl_string_free(&err);
}

static void test_macbinary(const char *simlife) {
    char dir[1024];
    const struct { const char *sub; const char *ext; int count;
                   int records; bool animal; } groups[] = {
        {"ORGOTS/ANIMALS", "", 67, 1, true},
        {"ORGOTS/PLANTS", "", 33, 1, false},
        {"ORGOTS/ZOOS", ".ZAN", 3, 32, true},
        {"ORGOTS/ZOOS", ".ZPL", 1, 32, false},
    };
    int total = 0;
    SlBytes sample_anl, sample_pnt;
    sl_bytes_init(&sample_anl);
    sl_bytes_init(&sample_pnt);
    for (size_t g = 0; g < sizeof groups / sizeof groups[0]; ++g) {
        join_path(dir, sizeof dir, simlife, groups[g].sub);
        NameVec names = {0};
        list_dir(dir, &names);
        if (names.size > 1)
            qsort(names.data, names.size, sizeof(char *), cmp_name);
        int matched = 0;
        for (size_t i = 0; i < names.size; ++i) {
            if (groups[g].ext[0] && !has_ext(names.data[i], groups[g].ext))
                continue;
            char path[1024];
            join_path(path, sizeof path, dir, names.data[i]);
            SlBytes bytes;
            if (!read_path(path, &bytes)) {
                CHECK(false, "read %s", path);
                continue;
            }
            species_round_trip(&bytes, names.data[i], groups[g].records,
                               groups[g].animal);
            if (g == 0 && sample_anl.size == 0)
                sample_anl = bytes_dup(&bytes);
            if (g == 1 && sample_pnt.size == 0)
                sample_pnt = bytes_dup(&bytes);
            sl_bytes_free(&bytes);
            ++matched;
        }
        CHECK(matched == groups[g].count, "%s%s files %d != %d",
              groups[g].sub, groups[g].ext, matched, groups[g].count);
        total += matched;
        free_names(&names);
    }
    /* LIF worlds: parse, serialize byte-identical, load, tick,
     * save, reparse the save. */
    join_path(dir, sizeof dir, simlife, "GAMES");
    NameVec names = {0};
    list_dir(dir, &names);
    if (names.size > 1)
        qsort(names.data, names.size, sizeof(char *), cmp_name);
    int lif_count = 0;
    SlBytes sample_lif;
    sl_bytes_init(&sample_lif);
    for (size_t i = 0; i < names.size; ++i) {
        if (!has_ext(names.data[i], ".LIF")) continue;
        char path[1024];
        join_path(path, sizeof path, dir, names.data[i]);
        SlBytes bytes;
        if (!read_path(path, &bytes)) {
            CHECK(false, "read %s", path);
            continue;
        }
        SlString err;
        sl_string_init(&err);
        LifFile lif;
        LifFile_init(&lif);
        bool ok = parse_lif_file(&bytes, &lif, &err);
        CHECK(ok, "%s lif parse: %s", names.data[i],
              sl_string_cstr(&err));
        if (ok) {
            SlBytes out;
            sl_bytes_init(&out);
            LifFile_serialize(&lif, &out);
            CHECK(bytes_eq(&out, &bytes), "%s lif round-trip",
                  names.data[i]);
            sl_bytes_free(&out);
            CHECK(lif.chunk_version <= 1, "%s lif version",
                  names.data[i]);
            size_t members = lif.plant_member_records.size +
                             lif.animal_member_records.size;
            CHECK((int64_t)members ==
                      (int64_t)lif.plant_members + lif.animal_members,
                  "%s member tally", names.data[i]);
        }
        LifFile_free(&lif);
        World w;
        World_init(&w);
        LoadOptions opts;
        LoadOptions_init(&opts);
        ok = load_world_from_lif_bytes(&bytes, &w, &err, &opts);
        CHECK(ok, "%s world load: %s", names.data[i],
              sl_string_cstr(&err));
        if (ok) {
            uint64_t c0 = World_checksum(&w);
            World_run_ticks(&w, 8);
            uint64_t c1 = World_checksum(&w);
            CHECK(c0 != 0 && c1 != 0, "%s tick checksum", names.data[i]);
            SlBytes saved;
            sl_bytes_init(&saved);
            CHECK(World_save_lif(&w, &saved, NULL, &err),
                  "%s world save: %s", names.data[i],
                  sl_string_cstr(&err));
            LifFile re;
            LifFile_init(&re);
            CHECK(parse_lif_file(&saved, &re, &err),
                  "%s saved lif reparses", names.data[i]);
            LifFile_free(&re);
            World w2;
            World_init(&w2);
            CHECK(load_world_from_lif_bytes(&saved, &w2, &err, &opts),
                  "%s saved world reloads", names.data[i]);
            World_free(&w2);
            sl_bytes_free(&saved);
        }
        LoadOptions_free(&opts);
        World_free(&w);
        sl_string_free(&err);
        if (sample_lif.size == 0) sample_lif = bytes_dup(&bytes);
        sl_bytes_free(&bytes);
        ++lif_count;
    }
    CHECK(lif_count == 6, "LIF files %d != 6", lif_count);
    total += lif_count;
    CHECK(total == 110, "MacBinary total %d != 110", total);
    free_names(&names);

    /* Malformed variants from real files. */
    SlString err;
    sl_string_init(&err);
    /* Truncations: every length in long mode, sampled otherwise.
     * A truncation may parse only if it still contains the whole
     * data fork (padding loss); then serialize must reproduce the
     * truncated bytes exactly. */
    const SlBytes *samples[2] = {&sample_anl, &sample_pnt};
    for (int s = 0; s < 2; ++s) {
        const SlBytes *full = samples[s];
        size_t step = long_mode ? 1 : 7;
        for (size_t n = 0; n < full->size; n += step) {
            SlBytes t = {full->data, n, n};
            SpeciesFile f;
            SpeciesFile_init(&f);
            ++malformed_cases;
            if (parse_species_file(&t, &f, &err)) {
                SlBytes out;
                sl_bytes_init(&out);
                SpeciesFile_serialize(&f, &out);
                CHECK(bytes_eq(&out, &t),
                      "truncated species %zu round-trip", n);
                sl_bytes_free(&out);
            }
            SpeciesFile_free(&f);
        }
    }
    /* Lying header/chunk fields on the animal sample. */
    struct { size_t at; uint32_t v; int width; const char *what; }
    lies[] = {
        {83, 0xffffffffu, 4, "fork len huge"},
        {83, 10, 4, "fork len tiny"},
        {128 + 16, 2, 2, "chunk version 2 (loader rejects)"},
        {128 + 16, 0xffff, 2, "chunk version huge"},
        {128 + 20, 0, 2, "count zero"},
        {128 + 20, 33, 2, "count 33 over species slots"},
        {128 + 20, 0xffff, 2, "count huge"},
        {128 + 4, 0, 4, "inner len zero"},
        {128 + 4, 0xffffffffu, 4, "inner len huge"},
    };
    for (size_t i = 0; i < sizeof lies / sizeof lies[0]; ++i) {
        SlBytes m = bytes_dup(&sample_anl);
        if (lies[i].width == 4) put_be32(&m, lies[i].at, lies[i].v);
        else put_be16(&m, lies[i].at, (uint16_t)lies[i].v);
        SpeciesFile f;
        SpeciesFile_init(&f);
        ++malformed_cases;
        CHECK(!parse_species_file(&m, &f, &err), "species lie: %s",
              lies[i].what);
        SpeciesFile_free(&f);
        sl_bytes_free(&m);
    }
    /* Wrong creator/type tags. */
    {
        SlBytes m = bytes_dup(&sample_anl);
        memcpy(m.data + 65, "XXXX", 4);
        SpeciesFile f;
        SpeciesFile_init(&f);
        ++malformed_cases;
        CHECK(!parse_species_file(&m, &f, &err), "species bad type tag");
        SpeciesFile_free(&f);
        sl_bytes_free(&m);
    }
    /* LIF lies: version, dims, layer_bytes, member counts. */
    struct { size_t at; uint32_t v; int width; const char *what; }
    lif_lies[] = {
        {128 + 16, 2, 2, "lif chunk version 2"},
        {128 + 20 + 0x58a, 0, 2, "rows zero"},
        {128 + 20 + 0x58c, 0, 2, "cols zero"},
        {128 + 20 + 0x58a, 65535, 2, "rows huge"},
        {128 + 20 + 0x586, 0, 4, "layer_bytes zero"},
        {128 + 20 + 0x586, 0xffffffffu, 4, "layer_bytes huge"},
        {128 + 20 + 0x58e, 33, 2, "plant species 33"},
        {128 + 20 + 0x59a, 0x7fffffffu, 4, "plant member bytes huge"},
        {83, 0xffffffffu, 4, "lif fork len huge"},
    };
    for (size_t i = 0; i < sizeof lif_lies / sizeof lif_lies[0]; ++i) {
        SlBytes m = bytes_dup(&sample_lif);
        if (lif_lies[i].width == 4)
            put_be32(&m, lif_lies[i].at, lif_lies[i].v);
        else
            put_be16(&m, lif_lies[i].at, (uint16_t)lif_lies[i].v);
        LifFile f;
        LifFile_init(&f);
        ++malformed_cases;
        bool ok = parse_lif_file(&m, &f, &err);
        if (ok) {
            /* Parse may accept what the world loader must reject
             * (dims/species bounds live there); either way the
             * world load must fail cleanly. */
            World w;
            World_init(&w);
            LoadOptions opts;
            LoadOptions_init(&opts);
            CHECK(!load_world_from_lif_bytes(&m, &w, &err, &opts),
                  "lif lie world load: %s", lif_lies[i].what);
            LoadOptions_free(&opts);
            World_free(&w);
        }
        LifFile_free(&f);
        sl_bytes_free(&m);
    }
    /* LIF truncations at structural boundaries. */
    {
        size_t bounds[] = {0, 1, 64, 127, 128, 129, 147, 148, 149,
                           1850, 1851, 4096, 8192};
        for (size_t i = 0; i < sizeof bounds / sizeof bounds[0]; ++i) {
            size_t n = bounds[i];
            if (n >= sample_lif.size) continue;
            SlBytes t = {sample_lif.data, n, n};
            LifFile f;
            LifFile_init(&f);
            ++malformed_cases;
            CHECK(!parse_lif_file(&t, &f, &err), "lif trunc %zu", n);
            LifFile_free(&f);
        }
        if (long_mode) {
            for (size_t n = 0; n < sample_lif.size; n += 97) {
                SlBytes t = {sample_lif.data, n, n};
                LifFile f;
                LifFile_init(&f);
                ++malformed_cases;
                if (parse_lif_file(&t, &f, &err)) {
                    SlBytes out;
                    sl_bytes_init(&out);
                    LifFile_serialize(&f, &out);
                    CHECK(bytes_eq(&out, &t), "lif trunc %zu rt", n);
                    sl_bytes_free(&out);
                }
                LifFile_free(&f);
            }
        }
    }
    sl_string_free(&err);
    sl_bytes_free(&sample_anl);
    sl_bytes_free(&sample_pnt);
    sl_bytes_free(&sample_lif);
}

/* ---- WINGALF: classification + decode every record ---------------- */
/* Used = a loader call site in the binary (notes/session21_sweep4.md
 * lists the evidence per type).  Unused = no _db_LoadObject /
 * _DBRecall call site with that type in named functions or the
 * call graph; contents classified structurally in the note. */
static bool wingalf_type_used(int type) {
    switch (type) {
    case 0: case 2: case 3: case 4: case 5: case 6: case 9:
    case 10: case 15: case 18: case 20: case 30: case 31:
    case 32: case 33: case 50: case 51: case 160: case 161:
        return true;
    default:
        return false;
    }
}

static void test_wingalf(const char *simlife, SlBytes *type20_songs,
                         int *type20_count) {
    char path[1024];
    SlBytes dat, ndx;
    join_path(path, sizeof path, simlife, "WINGALF.DAT");
    CHECK(read_path(path, &dat), "read WINGALF.DAT");
    join_path(path, sizeof path, simlife, "WINGALF.NDX");
    CHECK(read_path(path, &ndx), "read WINGALF.NDX");
    if (dat.size == 0 || ndx.size == 0) return;
    SlBytes dat_copy = bytes_dup(&dat);
    WingalfArchive arc;
    WingalfArchive_init(&arc);
    SlString err;
    sl_string_init(&err);
    SlBytes dat_in = bytes_dup(&dat);
    bool ok = parse_wingalf_archive(
        &dat_in, sl_const_byte_span(ndx.data, ndx.size), &arc, &err);
    CHECK(ok, "wingalf parse: %s", sl_string_cstr(&err));
    if (!ok) return;
    CHECK(arc.records.size == 1336, "wingalf records %zu",
          arc.records.size);
    /* Archive invariants: NDX sorted by (type,index), unique,
     * record spans tile the DAT payload with no gap/overlap. */
    int used = 0, unused = 0;
    int per_type[256] = {0};
    for (size_t i = 0; i < arc.records.size; ++i) {
        const ArchiveRecord *r = &arc.records.data[i];
        if (r->type >= 0 && r->type < 256) per_type[r->type]++;
        if (wingalf_type_used(r->type)) ++used; else ++unused;
        if (i > 0) {
            const ArchiveRecord *p = &arc.records.data[i - 1];
            CHECK(p->type < r->type ||
                      (p->type == r->type && p->index < r->index),
                  "ndx sorted/unique at %zu", i);
        }
    }
    CHECK(used == 1234 && unused == 102, "used %d unused %d", used,
          unused);
    const struct { int type, count; } expect[] = {
        {0,59},{1,59},{2,310},{3,29},{4,41},{5,13},{6,49},{7,2},
        {8,25},{9,7},{10,323},{15,4},{18,8},{20,8},{30,8},{31,8},
        {32,74},{33,100},{50,8},{51,11},{158,8},{159,8},{160,74},
        {161,100}};
    for (size_t i = 0; i < sizeof expect / sizeof expect[0]; ++i)
        CHECK(per_type[expect[i].type] == expect[i].count,
              "type %d count %d != %d", expect[i].type,
              per_type[expect[i].type], expect[i].count);
    {
        /* tiling: sort spans by offset */
        size_t n = arc.records.size;
        size_t *order = (size_t *)malloc(n * sizeof(size_t));
        for (size_t i = 0; i < n; ++i) order[i] = i;
        for (size_t i = 1; i < n; ++i) { /* insertion sort: offsets
                                            are near-sorted */
            size_t v = order[i], j = i;
            while (j > 0 && arc.records.data[order[j - 1]].offset >
                                arc.records.data[v].offset) {
                order[j] = order[j - 1];
                --j;
            }
            order[j] = v;
        }
        size_t cursor = 24; /* first payload offset */
        bool tiles = true;
        for (size_t i = 0; i < n; ++i) {
            const ArchiveRecord *r = &arc.records.data[order[i]];
            if (r->offset != cursor) tiles = false;
            cursor = r->offset + r->size + 10;
        }
        CHECK(tiles && cursor - 10 == dat.size,
              "record spans tile DAT (end %zu size %zu)", cursor,
              dat.size);
        free(order);
    }
    /* Windows: 56 defs + header/colour/zero records skipped. */
    {
        WingalfWindows wins;
        WingalfWindows_init(&wins);
        CHECK(parse_wingalf_windows(
                  sl_const_byte_span(dat_copy.data, dat_copy.size),
                  sl_const_byte_span(ndx.data, ndx.size), &wins, &err),
              "windows parse: %s", sl_string_cstr(&err));
        CHECK(wins.windows.size == 56, "windows %zu", wins.windows.size);
        CHECK(wins.skipped_type0 == 3, "skipped type0 %d",
              wins.skipped_type0);
        recalc_windows(&wins, false);
        size_t objects = 0, resolved = 0;
        for (size_t i = 0; i < wins.windows.size; ++i) {
            objects += wins.windows.data[i].objects.size;
            for (size_t j = 0; j < wins.windows.data[i].objects.size;
                 ++j)
                if (wins.windows.data[i].objects.data[j].rect_resolved)
                    ++resolved;
        }
        CHECK(objects == 1254 && resolved == 1254,
              "objects %zu resolved %zu", objects, resolved);
        WingalfWindows_free(&wins);
    }
    /* Per-record decode dispatch. */
    Framebuffer fb;
    Framebuffer_init(&fb, 256, 256, 0);
    int decoded[256] = {0};
    *type20_count = 0;
    for (size_t i = 0; i < arc.records.size; ++i) {
        const ArchiveRecord *r = &arc.records.data[i];
        SlConstByteSpan p = WingalfArchive_payload(&arc, r);
        bool good = false;
        switch (r->type) {
        case 0: {
            WindowDef w;
            WindowDef_init(&w);
            good = parse_window_def(r->index, p, &w);
            if (r->index >= 128) {
                /* 128 header, 129 colour table, 131 zero record:
                 * classified non-windows (skipped_type0 == 3). */
                CHECK(!good, "type0/%d not a window", r->index);
                good = true;
            }
            WindowDef_free(&w);
            break;
        }
        case 2: {
            Picture pic;
            Picture_init(&pic);
            good = decode_picture(p, r->flags, &pic);
            if (good) {
                Framebuffer_clear(&fb, 0);
                int drawn = blit_picture(&fb, &pic, 0, 0,
                                         sl_optional_recti_none(),
                                         sl_optional_u8_none());
                uint64_t h1 = Framebuffer_checksum(&fb);
                Framebuffer_clear(&fb, 0);
                blit_picture(&fb, &pic, 0, 0, sl_optional_recti_none(),
                             sl_optional_u8_none());
                CHECK(drawn >= 0 && h1 == Framebuffer_checksum(&fb),
                      "picture %d render determinism", r->index);
            }
            Picture_free(&pic);
            break;
        }
        case 3:
            good = p.size > 0; /* _db_LoadString payload */
            break;
        case 4: {
            DumpStringTable t;
            DumpStringTable_init(&t);
            good = dump_string_table_parse(p, &t);
            if (r->index == 2501)
                CHECK(t.strings.size == 16, "tags table %zu",
                      t.strings.size);
            if (r->index == 2502)
                CHECK(t.strings.size == 29, "formats table %zu",
                      t.strings.size);
            DumpStringTable_free(&t);
            break;
        }
        case 5: {
            SoundDecodeResult d = decode_dpcm_type5(
                sound_byte_span(p.data, p.size), 11025);
            good = d.ok;
            SoundDecodeResult_free(&d);
            break;
        }
        case 6: {
            if (r->index <= 2) {
                MenuBar bar;
                MenuBar_init(&bar);
                parse_menu_bar(p, &bar);
                good = bar.ok && bar.menus.size >= 6;
                MenuBar_free(&bar);
            } else {
                PopupMenu m;
                PopupMenu_init(&m);
                parse_popup(p, &m);
                good = m.ok;
                PopupMenu_free(&m);
            }
            break;
        }
        case 9:
            good = (r->index >= 100 && r->index <= 103 &&
                    p.size == 32768) ||
                   (r->index == 8 && p.size == 480) ||
                   (r->index == 20 && p.size == 2048) ||
                   (r->index == 10001 && p.size == 112);
            break;
        case 10: case 158: case 159: case 160: case 161:
            good = p.size > 0 && p.data[p.size - 1] == 0;
            break;
        case 15:
            good = p.size == 50;
            break;
        case 18:
            good = p.size == 509;
            break;
        case 20: case 50: {
            Smf s = parse_smf(sound_byte_span(p.data, p.size));
            good = s.ok;
            if (good && r->type == 20 && *type20_count < 8) {
                sl_bytes_init(&type20_songs[*type20_count]);
                sl_bytes_append(&type20_songs[*type20_count], p.data,
                                p.size);
                (*type20_count)++;
            }
            Smf_free(&s);
            break;
        }
        case 30: good = p.size == 84; break;
        case 31: good = p.size > 0; break;
        case 32: good = p.size == 36; break;
        case 33: good = p.size == 12; break;
        case 51: {
            SoundDecodeResult d = decode_snd_type51(
                sound_byte_span(p.data, p.size));
            good = d.ok;
            SoundDecodeResult_free(&d);
            break;
        }
        case 1: /* unused: 32-byte per-object records */
            good = p.size % 32 == 0;
            break;
        case 7: /* unused */
            good = p.size == 36 || p.size == 100;
            break;
        case 8: /* unused: size word at +4 equals record size */
            good = p.size >= 6 && get_le16(p.data + 4) == p.size;
            break;
        default:
            good = false;
            break;
        }
        CHECK(good, "wingalf type %d index %d decode", r->type,
              r->index);
        if (good && r->type >= 0 && r->type < 256) decoded[r->type]++;
    }
    for (size_t i = 0; i < sizeof expect / sizeof expect[0]; ++i)
        CHECK(decoded[expect[i].type] == expect[i].count,
              "type %d decoded %d != %d", expect[i].type,
              decoded[expect[i].type], expect[i].count);
    Framebuffer_free(&fb);
    /* Tile banks + gDefs + colours load through port paths. */
    {
        TileSet tiles;
        TileSet_init(&tiles);
        CHECK(tile_set_load_wingalf(&tiles, &arc, &err),
              "tile banks 100-103 load");
        CHECK(tile_set_checksum(&tiles) != 0, "tile bank checksum");
        TileSet_free(&tiles);
    }

    /* Malformed archive variants. */
    struct { const char *what; int which; size_t at; uint32_t v; }
    lies[] = {
        {"dat magic", 0, 0, 0xdeadbeefu},
        {"dat count huge", 0, 4, 0x00ffffffu},
        {"dat count zero", 0, 4, 0},
        {"ndx count huge", 1, 0, 0xffffffffu},
        {"ndx count zero", 1, 0, 0},
        {"ndx first offset huge", 1, 20, 0xfffffff0u},
        {"ndx first offset mid-record", 1, 20, 5},
    };
    for (size_t i = 0; i < sizeof lies / sizeof lies[0]; ++i) {
        SlBytes d = bytes_dup(&dat_copy);
        SlBytes n = bytes_dup(&ndx);
        if (lies[i].which == 0) put_le32(&d, lies[i].at, lies[i].v);
        else put_le32(&n, lies[i].at, lies[i].v);
        WingalfArchive a2;
        WingalfArchive_init(&a2);
        SlBytes d_in = bytes_dup(&d);
        ++malformed_cases;
        bool ok2 = parse_wingalf_archive(
            &d_in, sl_const_byte_span(n.data, n.size), &a2, &err);
        if (lies[i].v != 0)
            CHECK(!ok2, "wingalf lie: %s", lies[i].what);
        else
            CHECK(!ok2 || a2.records.size == 0,
                  "wingalf lie: %s", lies[i].what);
        WingalfArchive_free(&a2);
        sl_bytes_free(&d);
        sl_bytes_free(&n);
    }
    /* Truncated DAT / NDX at boundaries. */
    size_t dat_bounds[] = {0, 4, 13, 14, 15, 24, 100, 4096};
    for (size_t i = 0; i < sizeof dat_bounds / sizeof dat_bounds[0];
         ++i) {
        SlBytes d_in;
        sl_bytes_init(&d_in);
        sl_bytes_append(&d_in, dat_copy.data, dat_bounds[i]);
        WingalfArchive a2;
        WingalfArchive_init(&a2);
        ++malformed_cases;
        CHECK(!parse_wingalf_archive(
                  &d_in, sl_const_byte_span(ndx.data, ndx.size), &a2,
                  &err),
              "wingalf dat trunc %zu", dat_bounds[i]);
        WingalfArchive_free(&a2);
    }
    size_t ndx_bounds[] = {0, 4, 19, 20, 27, 28, 100};
    for (size_t i = 0; i < sizeof ndx_bounds / sizeof ndx_bounds[0];
         ++i) {
        SlBytes d_in = bytes_dup(&dat_copy);
        WingalfArchive a2;
        WingalfArchive_init(&a2);
        ++malformed_cases;
        CHECK(!parse_wingalf_archive(
                  &d_in,
                  sl_const_byte_span(ndx.data, ndx_bounds[i]), &a2,
                  &err),
              "wingalf ndx trunc %zu", ndx_bounds[i]);
        WingalfArchive_free(&a2);
    }
    /* Record-level mutations: every record truncated to half and
     * to header-only must not crash its decoder (sampled). */
    for (size_t i = 0; i < arc.records.size; i += long_mode ? 1 : 13) {
        const ArchiveRecord *r = &arc.records.data[i];
        SlConstByteSpan p = WingalfArchive_payload(&arc, r);
        size_t cuts[2] = {p.size / 2, p.size > 12 ? 12 : p.size};
        for (int c = 0; c < 2; ++c) {
            SlConstByteSpan t = sl_const_byte_span(p.data, cuts[c]);
            ++malformed_cases;
            switch (r->type) {
            case 0: {
                WindowDef w;
                WindowDef_init(&w);
                parse_window_def(r->index, t, &w);
                WindowDef_free(&w);
                break;
            }
            case 2: {
                Picture pic;
                Picture_init(&pic);
                decode_picture(t, r->flags, &pic);
                Picture_free(&pic);
                break;
            }
            case 4: {
                DumpStringTable tb;
                DumpStringTable_init(&tb);
                dump_string_table_parse(t, &tb);
                DumpStringTable_free(&tb);
                break;
            }
            case 5: {
                SoundDecodeResult d = decode_dpcm_type5(
                    sound_byte_span(t.data, t.size), 11025);
                SoundDecodeResult_free(&d);
                break;
            }
            case 6: {
                PopupMenu m;
                PopupMenu_init(&m);
                parse_popup(t, &m);
                PopupMenu_free(&m);
                MenuBar bar;
                MenuBar_init(&bar);
                parse_menu_bar(t, &bar);
                MenuBar_free(&bar);
                break;
            }
            case 20: case 50: {
                Smf s = parse_smf(sound_byte_span(t.data, t.size));
                Smf_free(&s);
                break;
            }
            case 51: {
                SoundDecodeResult d = decode_snd_type51(
                    sound_byte_span(t.data, t.size));
                SoundDecodeResult_free(&d);
                break;
            }
            default:
                break;
            }
        }
    }
    WingalfArchive_free(&arc);
    sl_bytes_free(&dat);
    sl_bytes_free(&dat_copy);
    sl_bytes_free(&ndx);
    sl_string_free(&err);
}

/* ---- FONT1-7 + FONTRES: every glyph decodes ----------------------- */
static void test_fonts(const char *simlife) {
    const int glyph_expect[7] = {256, 256, 217, 256, 218, 218, 256};
    for (int i = 1; i <= 7; ++i) {
        char name[16], path[1024];
        snprintf(name, sizeof name, "FONT%d", i);
        join_path(path, sizeof path, simlife, name);
        SlBytes bytes;
        CHECK(read_path(path, &bytes), "read %s", name);
        if (bytes.size == 0) continue;
        NfntFont f;
        NfntFont_init(&f);
        CHECK(parse_nfnt(sl_const_byte_span(bytes.data, bytes.size),
                         &f),
              "%s parse", name);
        CHECK(NfntFont_glyph_count(&f) == glyph_expect[i - 1],
              "%s glyphs %d", name, NfntFont_glyph_count(&f));
        CHECK(f.loc.size == (size_t)glyph_expect[i - 1] + 2 &&
                  f.ow.size == (size_t)glyph_expect[i - 1] + 2,
              "%s loc/ow tables", name);
        /* Render all 256 byte values, twice: nonzero + identical. */
        char all[256];
        for (int c = 0; c < 256; ++c) all[c] = (char)c;
        uint64_t hashes[2];
        for (int rep = 0; rep < 2; ++rep) {
            Framebuffer fb;
            Framebuffer_init(&fb, 4096, 64, 0);
            int adv = draw_nfnt_text(
                &fb, &f, 0, 0, sl_string_view_n(all, 256), 1,
                sl_optional_u8_none());
            CHECK(adv > 0, "%s all-glyph advance %d", name, adv);
            size_t nonzero = 0;
            for (size_t k = 0; k < fb.pixels.size; ++k)
                if (fb.pixels.data[k]) ++nonzero;
            CHECK(nonzero > 0, "%s all-glyph pixels", name);
            hashes[rep] = Framebuffer_checksum(&fb);
            Framebuffer_free(&fb);
        }
        CHECK(hashes[0] == hashes[1], "%s render determinism", name);
        /* Widths nonnegative for every byte value. */
        for (int c = 0; c < 256; ++c)
            CHECK(nfnt_char_width(&f, (uint8_t)c) >= 0,
                  "%s char %d width", name, c);
        NfntFont_free(&f);
        /* Malformed: truncations + lying header fields. */
        size_t step = long_mode ? 1 : 11;
        for (size_t n = 0; n < bytes.size; n += step) {
            NfntFont t;
            NfntFont_init(&t);
            ++malformed_cases;
            parse_nfnt(sl_const_byte_span(bytes.data, n), &t);
            NfntFont_free(&t);
        }
        struct { size_t at; uint16_t v; const char *what; } lies[] = {
            {24, 0xffff, "row_words huge"},
            {14, 0xffff, "rect_height -1"},
            {2, 0xffff, "first_char -1"},
            {4, 0xffff, "last_char -1"},
            {6, 0x8000, "wid_max negative"},
        };
        for (size_t k = 0; k < sizeof lies / sizeof lies[0]; ++k) {
            SlBytes m = bytes_dup(&bytes);
            put_be16(&m, lies[k].at, lies[k].v);
            NfntFont t;
            NfntFont_init(&t);
            ++malformed_cases;
            CHECK(!parse_nfnt(sl_const_byte_span(m.data, m.size), &t),
                  "%s lie: %s", name, lies[k].what);
            NfntFont_free(&t);
            sl_bytes_free(&m);
        }
        sl_bytes_free(&bytes);
    }
    /* FONTRES.FON */
    char path[1024];
    join_path(path, sizeof path, simlife, "FONTRES.FON");
    SlBytes bytes;
    CHECK(read_path(path, &bytes), "read FONTRES.FON");
    if (bytes.size) {
        FonFaceVec v;
        FonFaceVec_init(&v);
        parse_fon(sl_const_byte_span(bytes.data, bytes.size), &v);
        CHECK(v.size == 2, "fon faces %zu", v.size);
        for (size_t i = 0; i < v.size; ++i) {
            const FonFace *face = &v.data[i];
            CHECK(face->widths.size == 225, "fon face %zu widths %zu",
                  i, face->widths.size);
            char all[256];
            for (int c = 0; c < 256; ++c) all[c] = (char)c;
            uint64_t hashes[2];
            for (int rep = 0; rep < 2; ++rep) {
                Framebuffer fb;
                Framebuffer_init(&fb, 4096, 64, 0);
                int adv = draw_fon_text(
                    &fb, face, 0, 0, sl_string_view_n(all, 256), 1,
                    sl_optional_u8_none());
                CHECK(adv > 0, "fon face %zu advance", i);
                hashes[rep] = Framebuffer_checksum(&fb);
                Framebuffer_free(&fb);
            }
            CHECK(hashes[0] == hashes[1], "fon face %zu determinism",
                  i);
        }
        FonFaceVec_free(&v);
        size_t step = long_mode ? 1 : 13;
        for (size_t n = 0; n < bytes.size; n += step) {
            FonFaceVec t;
            FonFaceVec_init(&t);
            ++malformed_cases;
            parse_fon(sl_const_byte_span(bytes.data, n), &t);
            FonFaceVec_free(&t);
        }
        sl_bytes_free(&bytes);
    }
}

/* ---- MIDI all 8 + type20 equality + CFG/profile + NE -------------- */
static void test_midi_cfg_ne(const char *simlife, SlBytes *type20,
                             int type20_count) {
    char dir[1024], path[1024];
    join_path(dir, sizeof dir, simlife, "SOUND");
    NameVec names = {0};
    list_dir(dir, &names);
    if (names.size > 1)
        qsort(names.data, names.size, sizeof(char *), cmp_name);
    int midis = 0, matched_type20 = 0;
    for (size_t i = 0; i < names.size; ++i) {
        if (!has_ext(names.data[i], ".MID")) continue;
        join_path(path, sizeof path, dir, names.data[i]);
        SlBytes bytes;
        CHECK(read_path(path, &bytes), "read %s", names.data[i]);
        if (!bytes.size) continue;
        Smf s = parse_smf(sound_byte_span(bytes.data, bytes.size));
        CHECK(s.ok, "%s midi parse", names.data[i]);
        if (s.ok) {
            MidiSummary sum = summarize(&s);
            CHECK(sum.events > 0 && sum.note_on > 0,
                  "%s midi events %zu", names.data[i], sum.events);
            MidiRenderOptions opts;
            MidiRenderOptions_init(&opts);
            opts.max_seconds = 2.0;
            uint64_t hashes[2];
            for (int rep = 0; rep < 2; ++rep) {
                MidiRenderResult r = render_smf_to_pcm(&s, &opts);
                CHECK(r.ok && r.pcm.samples.size > 0,
                      "%s render", names.data[i]);
                hashes[rep] = fnv((const uint8_t *)r.pcm.samples.data,
                                  r.pcm.samples.size * sizeof(int16_t));
                MidiRenderResult_free(&r);
            }
            CHECK(hashes[0] == hashes[1], "%s render determinism",
                  names.data[i]);
        }
        Smf_free(&s);
        for (int k = 0; k < type20_count; ++k)
            if (bytes_eq(&bytes, &type20[k])) ++matched_type20;
        /* Malformed truncations. */
        size_t step = long_mode ? 1 : 17;
        for (size_t n = 0; n < bytes.size; n += step) {
            Smf t = parse_smf(sound_byte_span(bytes.data, n));
            ++malformed_cases;
            Smf_free(&t);
        }
        sl_bytes_free(&bytes);
        ++midis;
    }
    CHECK(midis == 8, "MID files %d != 8", midis);
    CHECK(matched_type20 == 8,
          "external MID == WINGALF type20 for %d/8", matched_type20);
    free_names(&names);

    /* CFG shipped file. */
    join_path(path, sizeof path, simlife, "SIMLIFEW.CFG");
    SlBytes cfg_bytes;
    CHECK(read_path(path, &cfg_bytes), "read SIMLIFEW.CFG");
    if (cfg_bytes.size) {
        char text[256];
        size_t n = cfg_bytes.size < sizeof text - 1 ? cfg_bytes.size
                                                    : sizeof text - 1;
        memcpy(text, cfg_bytes.data, n);
        text[n] = '\0';
        SoundMainConfig cfg;
        SoundMainConfig_init(&cfg);
        CHECK(sound_main_config_parse_cfg(&cfg, text) &&
                  cfg.sound_mode == 1 && cfg.sound_mode_present,
              "shipped CFG sound_mode=1");
        for (size_t cut = 0; cut < cfg_bytes.size; ++cut) {
            char t[256];
            memcpy(t, cfg_bytes.data, cut);
            t[cut] = '\0';
            SoundMainConfig c2;
            SoundMainConfig_init(&c2);
            ++malformed_cases;
            sound_main_config_parse_cfg(&c2, t);
        }
        sl_bytes_free(&cfg_bytes);
    }
    /* Shim profile round-trip through a temp INI in the build dir. */
    {
        const char *ini = "session21_sweep4_profile.ini";
        remove(ini);
        shim_reset();
        shim_set_profile_path(ini);
        CHECK(Win16_WriteProfileString("SimLife", "music", "1"),
              "profile write music");
        CHECK(Win16_WriteProfileString("SimLife", "othersound", "0"),
              "profile write othersound");
        CHECK(Win16_GetProfileInt("SimLife", "music", 0) == 1,
              "profile read music");
        CHECK(Win16_GetProfileInt("SimLife", "othersound", 1) == 0,
              "profile read othersound");
        CHECK(Win16_GetProfileInt("SimLife", "missing", 7) == 7,
              "profile default");
        /* Huge stored value must clamp, not wrap negative. */
        CHECK(Win16_WriteProfileString("SimLife", "big",
                                       "99999999999999999999"),
              "profile write big");
        ++malformed_cases;
        CHECK(Win16_GetProfileInt("SimLife", "big", 0) > 0,
              "profile huge value clamped");
        shim_reset();
        remove(ini);
    }
    /* NE resources of the game EXE (dialogs/accelerators/cursors). */
    join_path(path, sizeof path, simlife, "SIMLIFEW.EXE");
    SlBytes exe;
    CHECK(read_path(path, &exe), "read SIMLIFEW.EXE");
    if (exe.size) {
        Win16NeParseResult r =
            shim_parse_ne_resources(shim_byte_span(exe.data, exe.size));
        CHECK(r.ok && r.resources.size == 83, "NE resources %zu",
              r.resources.size);
        int dialogs = 0, accel = 0;
        for (size_t i = 0; i < r.resources.size; ++i) {
            const Win16NeResource *res = &r.resources.data[i];
            if (res->type_id == 5) {
                ++dialogs;
                Win16DialogParseResult d = shim_parse_dialog_template(
                    shim_byte_span(exe.data + res->offset, res->size));
                CHECK(d.ok && d.dialog.items.size > 0,
                      "dialog %d items %zu", res->id,
                      d.dialog.items.size);
                Win16DialogParseResult_free(&d);
            }
            if (res->type_id == 9) ++accel;
        }
        CHECK(dialogs == 5 && accel == 1, "dialogs %d accel %d",
              dialogs, accel);
        Win16NeParseResult_free(&r);
        /* Truncations at structural boundaries. */
        size_t bounds[] = {0, 2, 0x3c, 0x40, 0x100, 0x400, 0x1000,
                           0x10000};
        for (size_t i = 0; i < sizeof bounds / sizeof bounds[0]; ++i) {
            if (bounds[i] >= exe.size) continue;
            Win16NeParseResult t = shim_parse_ne_resources(
                shim_byte_span(exe.data, bounds[i]));
            ++malformed_cases;
            Win16NeParseResult_free(&t);
        }
        if (long_mode) {
            for (size_t n = 0; n < exe.size; n += 4099) {
                Win16NeParseResult t = shim_parse_ne_resources(
                    shim_byte_span(exe.data, n));
                ++malformed_cases;
                Win16NeParseResult_free(&t);
            }
        }
        sl_bytes_free(&exe);
    }
}

/* ---- HLP both + MVB container ------------------------------------- */
static void test_help_one(const char *simlife, const char *name,
                          size_t expect_entries, size_t expect_bm,
                          bool expect_hc30) {
    char path[1024];
    join_path(path, sizeof path, simlife, name);
    SlBytes bytes;
    CHECK(read_path(path, &bytes), "read %s", name);
    if (!bytes.size) return;
    SlString err;
    sl_string_init(&err);
    WinHelpFile hf;
    WinHelpFile_init(&hf);
    CHECK(winhelp_parse(sl_const_byte_span(bytes.data, bytes.size),
                        &hf, &err),
          "%s container parse: %s", name, sl_string_cstr(&err));
    CHECK(hf.entries.size == expect_entries, "%s entries %zu", name,
          hf.entries.size);
    size_t bm = 0, bm_ok = 0;
    for (size_t i = 0; i < hf.entries.size; ++i) {
        const WinHelpEntry *e = &hf.entries.data[i];
        const char *n = sl_string_cstr(&e->name);
        const char *base = n[0] == '|' ? n + 1 : n;
        if (base[0] == 'b' && base[1] == 'm') {
            ++bm;
            SlConstByteSpan data = winhelp_entry_data(&hf, e);
            WinHelpBitmap bmp;
            WinHelpBitmap_init(&bmp);
            if (winhelp_bitmap_decode(data, &bmp) && bmp.width > 0 &&
                bmp.pixels.size ==
                    (size_t)bmp.width * (size_t)bmp.height)
                ++bm_ok;
            WinHelpBitmap_free(&bmp);
        }
    }
    CHECK(bm == expect_bm && bm_ok == bm, "%s bm %zu/%zu decode",
          name, bm_ok, bm);
    WinHelpFonts fonts;
    CHECK(winhelp_fonts(&hf, &fonts) && fonts.face_count == 69,
          "%s font faces %zu", name, fonts.face_count);
    WinHelpFile_free(&hf);

    WinHelpDocument doc;
    WinHelpDocument_init(&doc);
    bool ok = winhelp_document_open(
        sl_const_byte_span(bytes.data, bytes.size), &doc, &err);
    CHECK(ok, "%s document open: %s", name, sl_string_cstr(&err));
    if (ok) {
        CHECK(doc.hc30 == expect_hc30, "%s hc30=%d", name, doc.hc30);
        CHECK(doc.topics.size == 547, "%s topics %zu", name,
              doc.topics.size);
        CHECK(doc.keywords.size == 166, "%s keywords %zu", name,
              doc.keywords.size);
        CHECK(doc.hotspot_count == 798, "%s hotspots %zu", name,
              doc.hotspot_count);
        CHECK(doc.picture_count == 100, "%s pictures %zu", name,
              doc.picture_count);
        CHECK(doc.topic_length_mismatches == 0 &&
                  doc.rest_size_mismatches == 0,
              "%s record mismatches", name);
        /* Every topic renders; every hotspot/keyword ref resolves. */
        WinHelpView view;
        WinHelpView_init(&view);
        size_t lines = 0, views = 0;
        for (size_t i = 0; i < doc.topics.size; ++i) {
            if (winhelp_view_open_topic(&view, &doc,
                                        &doc.topics.data[i], 80)) {
                ++views;
                lines += winhelp_view_line_count(&view);
            }
        }
        CHECK(views == 547 && lines > 5000, "%s views %zu lines %zu",
              name, views, lines);
        WinHelpView_free(&view);
        size_t kw_refs = 0, kw_ok = 0;
        for (size_t i = 0; i < doc.keywords.size; ++i) {
            kw_refs += doc.keywords.data[i].topic_refs.size;
            const WinHelpTopic *hits[8];
            size_t found = winhelp_document_keyword_topics(
                &doc, sl_string_cstr(&doc.keywords.data[i].keyword),
                hits, 8);
            if (found > 0) ++kw_ok;
        }
        CHECK(kw_refs == 462 && kw_ok == doc.keywords.size,
              "%s keyword refs %zu resolved %zu", name, kw_refs, kw_ok);
    }
    WinHelpDocument_free(&doc);

    /* Malformed: truncations + lying header/directory fields. */
    size_t step = long_mode ? 997 : 65537;
    for (size_t n = 0; n < bytes.size; n += step) {
        WinHelpFile t;
        WinHelpFile_init(&t);
        ++malformed_cases;
        winhelp_parse(sl_const_byte_span(bytes.data, n), &t, &err);
        WinHelpFile_free(&t);
        WinHelpDocument d;
        WinHelpDocument_init(&d);
        ++malformed_cases;
        winhelp_document_open(sl_const_byte_span(bytes.data, n), &d,
                              &err);
        WinHelpDocument_free(&d);
    }
    struct { size_t at; uint32_t v; const char *what; } lies[] = {
        {0, 0xdeadbeefu, "magic"},
        {4, 0xfffffff0u, "directory offset huge"},
        {4, 16, "directory offset into header"},
        {8, 0xffffffffu, "file size field huge"},
    };
    for (size_t i = 0; i < sizeof lies / sizeof lies[0]; ++i) {
        SlBytes m = bytes_dup(&bytes);
        put_le32(&m, lies[i].at, lies[i].v);
        WinHelpFile t;
        WinHelpFile_init(&t);
        ++malformed_cases;
        bool ok2 = winhelp_parse(sl_const_byte_span(m.data, m.size),
                                 &t, &err);
        if (lies[i].at == 0 || lies[i].v == 0xfffffff0u)
            CHECK(!ok2, "%s lie: %s", name, lies[i].what);
        WinHelpFile_free(&t);
        sl_bytes_free(&m);
    }
    sl_string_free(&err);
    sl_bytes_free(&bytes);
}

static void test_mvb(const char *simlife) {
    char path[1024];
    join_path(path, sizeof path, simlife, "SIMLIFE.MVB");
    SlBytes bytes;
    CHECK(read_path(path, &bytes), "read SIMLIFE.MVB");
    if (!bytes.size) return;
    SlString err;
    sl_string_init(&err);
    WinHelpFile hf;
    WinHelpFile_init(&hf);
    /* MVB is a Multimedia Viewer title (installer/manual
     * packaging; the game never opens it).  The container and
     * its entries parse and classify; since session 29 item 6
     * the viewer topic grammar also opens as a document
     * (asserted below; |MVINDEX itself remains undecoded). */
    CHECK(winhelp_parse(sl_const_byte_span(bytes.data, bytes.size),
                        &hf, &err),
          "MVB container parse: %s", sl_string_cstr(&err));
    CHECK(hf.entries.size == 332, "MVB entries %zu", hf.entries.size);
    int bmp = 0, bmp_ok = 0, pal = 0, pal_ok = 0, text = 0, mrb = 0,
        mrb_ok = 0, system_entries = 0;
    for (size_t i = 0; i < hf.entries.size; ++i) {
        const WinHelpEntry *e = &hf.entries.data[i];
        const char *n = sl_string_cstr(&e->name);
        SlConstByteSpan data = winhelp_entry_data(&hf, e);
        CHECK(data.size == e->used, "MVB entry %zu span", i);
        if (has_ext(n, ".bmp")) {
            ++bmp;
            if (data.size >= 54 && data.data[0] == 'B' &&
                data.data[1] == 'M' &&
                get_le32(data.data + 2) == data.size)
                ++bmp_ok;
        } else if (has_ext(n, ".pal")) {
            ++pal;
            if (data.size >= 24 && memcmp(data.data, "RIFF", 4) == 0 &&
                memcmp(data.data + 8, "PAL ", 4) == 0)
                ++pal_ok;
        } else if (strcmp(n, "init") == 0 ||
                   strcmp(n, "words.txt") == 0) {
            ++text;
            bool printable = data.size > 0;
            for (size_t k = 0; k < data.size; ++k)
                if (data.data[k] < 0x09 ||
                    (data.data[k] > 0x0d && data.data[k] < 0x20))
                    printable = false;
            CHECK(printable, "MVB text entry printable");
        } else if (strncmp(n, "|bm", 3) == 0) {
            ++mrb;
            WinHelpBitmap b;
            WinHelpBitmap_init(&b);
            if (winhelp_bitmap_decode(data, &b)) ++mrb_ok;
            WinHelpBitmap_free(&b);
        } else if (n[0] == '|') {
            ++system_entries;
        }
    }
    CHECK(bmp > 250 && bmp_ok == bmp, "MVB bmp %d/%d", bmp_ok, bmp);
    CHECK(pal == 2 && pal_ok == 2, "MVB pal %d/%d", pal_ok, pal);
    CHECK(text == 2, "MVB text entries %d", text);
    /* MVB |bm0-2 are the 8bpp viewer MRB variant; since
     * session 29 item 6 all three decode. */
    CHECK(mrb == 3 && mrb_ok == 3,
          "MVB mrb entries %d (decoded %d)", mrb, mrb_ok);
    CHECK(system_entries > 10, "MVB system entries %d",
          system_entries);
    WinHelpFonts fonts;
    CHECK(winhelp_fonts(&hf, &fonts) && fonts.face_count == 89,
          "MVB font faces %zu", fonts.face_count);
    WinHelpFile_free(&hf);
    WinHelpDocument doc;
    WinHelpDocument_init(&doc);
    CHECK(winhelp_document_open(
              sl_const_byte_span(bytes.data, bytes.size), &doc, &err),
          "MVB viewer grammar opens: %s", sl_string_cstr(&err));
    CHECK(doc.is_mvb && doc.topics.size == 11,
          "MVB chapters %zu", doc.topics.size);
    WinHelpDocument_free(&doc);
    /* Truncations. */
    size_t step = long_mode ? 65537 : 262147;
    for (size_t n = 0; n < bytes.size; n += step) {
        WinHelpFile t;
        WinHelpFile_init(&t);
        ++malformed_cases;
        winhelp_parse(sl_const_byte_span(bytes.data, n), &t, &err);
        WinHelpFile_free(&t);
    }
    sl_string_free(&err);
    sl_bytes_free(&bytes);
}

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IONBF, 0);
    long_mode = getenv("SIMLIFE_SWEEP4_LONG") != NULL;
    test_synthetic_malformed();
    if (argc > 1) {
        char simlife[1024];
        join_path(simlife, sizeof simlife, argv[1], "SIMLIFE");
        test_macbinary(simlife);
        SlBytes type20[8];
        int type20_count = 0;
        test_wingalf(simlife, type20, &type20_count);
        test_fonts(simlife);
        test_midi_cfg_ne(simlife, type20, type20_count);
        for (int i = 0; i < type20_count; ++i)
            sl_bytes_free(&type20[i]);
        /* ISO9660 container: the supplied .bin/.cue beside the
         * extraction, when present, must yield identical bytes. */
        {
            char iso[1024], path[1024];
            snprintf(iso, sizeof iso,
                     "%s/../SimLife (USA) (Rerelease) "
                     "(1997-10-14).bin",
                     argv[1]);
            struct stat st;
            if (stat(iso, &st) == 0) {
                SlString err;
                sl_string_init(&err);
                CHECK(sl_iso_mount(iso, &err), "iso mount: %s",
                      sl_string_cstr(&err));
                const char *files[] = {"SIMLIFE/WINGALF.DAT",
                                       "SIMLIFE/GAMES/BREMSBIZ.LIF",
                                       "SIMLIFE/SL31.HLP"};
                for (size_t i = 0; i < 3; ++i) {
                    char vpath[1024];
                    snprintf(vpath, sizeof vpath, "sliso:/%s",
                             files[i]);
                    SlBytes from_iso, from_disc;
                    sl_bytes_init(&from_iso);
                    CHECK(sl_iso_read(vpath, &from_iso),
                          "iso read %s", files[i]);
                    join_path(path, sizeof path, argv[1], files[i]);
                    CHECK(read_path(path, &from_disc),
                          "disc read %s", files[i]);
                    CHECK(bytes_eq(&from_iso, &from_disc),
                          "iso == extraction %s", files[i]);
                    sl_bytes_free(&from_iso);
                    sl_bytes_free(&from_disc);
                }
                sl_iso_unmount();
                sl_string_free(&err);
            }
        }
        test_help_one(simlife, "SL30.HLP", 106, 96, true);
        test_help_one(simlife, "SL31.HLP", 104, 94, false);
        test_mvb(simlife);
    }
    printf("session21_sweep4: %d checks, %d failures, "
           "%ld malformed cases%s\n",
           checks, failures, malformed_cases,
           long_mode ? " (long)" : "");
    return failures ? 1 : 0;
}
