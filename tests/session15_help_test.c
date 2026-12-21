/* Session 15 slice B: WinHelp |TOPIC body grammar tests.
 *
 * Synthetic fixtures are built in-test with invented text; no
 * original help bytes or text are embedded.  Disc checks load
 * SL30.HLP / SL31.HLP at runtime (argv[1] = SIMLIFE dir or a
 * disc root containing SIMLIFE/, else work/disc/SIMLIFE) and
 * assert only counts, lengths and hashes of the extracted text.
 *
 * Standalone until the coordinator registers it in CMake:
 *   cc -std=c17 -Wall -Wextra -Wpedantic -Isrc \
 *      tests/session15_help_test.c src/help_viewer.c \
 *      -o build-s15-b/session15_help_test
 *   ./build-s15-b/session15_help_test work/disc/SIMLIFE
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "help_viewer.h"

static int checks = 0;
static int failures = 0;
#define CHECK(cond)                                                     \
    do {                                                                \
        ++checks;                                                       \
        if (!(cond)) {                                                  \
            ++failures;                                                 \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
        }                                                               \
    } while (0)

static uint64_t fnv1a(const char *data, size_t size) {
    uint64_t h = 1469598103934665603ull;
    for (size_t i = 0; i < size; ++i) {
        h ^= (uint8_t)data[i];
        h *= 1099511628211ull;
    }
    return h;
}

/* --- fixture builders ---------------------------------------- */

static void put16(SlBytes *b, uint16_t v) {
    sl_bytes_push(b, (uint8_t)v);
    sl_bytes_push(b, (uint8_t)(v >> 8));
}
static void put32(SlBytes *b, uint32_t v) {
    put16(b, (uint16_t)v);
    put16(b, (uint16_t)(v >> 16));
}
static void set32(SlBytes *b, size_t off, uint32_t v) {
    b->data[off] = (uint8_t)v;
    b->data[off + 1] = (uint8_t)(v >> 8);
    b->data[off + 2] = (uint8_t)(v >> 16);
    b->data[off + 3] = (uint8_t)(v >> 24);
}
static void put_cushort(SlBytes *b, uint32_t v) {
    if (v < 128) {
        sl_bytes_push(b, (uint8_t)(v * 2));
    } else {
        sl_bytes_push(b, (uint8_t)((v % 128) * 2 + 1));
        sl_bytes_push(b, (uint8_t)(v / 128));
    }
}
static void put_cshort(SlBytes *b, int32_t v) {
    if (v >= -64 && v < 64) {
        sl_bytes_push(b, (uint8_t)((v + 64) * 2));
    } else {
        const uint32_t u = (uint32_t)(v + 16384);
        sl_bytes_push(b, (uint8_t)((u % 128) * 2 + 1));
        sl_bytes_push(b, (uint8_t)(u / 128));
    }
}
static void put_clong_small(SlBytes *b, int32_t v) {
    put16(b, (uint16_t)((v + 16384) * 2));
}
/* Literal-only WinHelp LZ77 stream. */
static void put_lz77_literals(SlBytes *b, const uint8_t *data,
                              size_t size) {
    size_t i = 0;
    while (i < size) {
        sl_bytes_push(b, 0);
        const size_t n = size - i < 8 ? size - i : 8;
        sl_bytes_append(b, data + i, n);
        i += n;
    }
}

typedef struct {
    const char *name;
    const uint8_t *payload;
    size_t size;
} FixtureEntry;

/* Assemble a .HLP from internal-file payloads. */
static void build_hlp(SlBytes *file, const FixtureEntry *entries,
                      size_t count) {
    sl_bytes_clear(file);
    put32(file, WINHELP_MAGIC);
    put32(file, 0); /* directory offset, patched */
    put32(file, 0xffffffffu);
    put32(file, 0); /* file size, patched */
    uint32_t *offsets = (uint32_t *)sl_malloc(count * sizeof *offsets);
    for (size_t i = 0; i < count; ++i) {
        offsets[i] = (uint32_t)file->size;
        put32(file, (uint32_t)entries[i].size + 9);
        put32(file, (uint32_t)entries[i].size);
        sl_bytes_push(file, 0);
        sl_bytes_append(file, entries[i].payload, entries[i].size);
    }
    /* Directory B-tree, one 1024-byte leaf page. */
    SlBytes dir;
    sl_bytes_init(&dir);
    put16(&dir, WINHELP_BTREE_MAGIC);
    sl_bytes_push(&dir, 2);
    sl_bytes_push(&dir, 0);
    sl_bytes_push(&dir, 0);
    sl_bytes_push(&dir, 4); /* page size 1024 */
    static const char structure[16] = "z4";
    sl_bytes_append(&dir, structure, 16);
    put16(&dir, 0);
    put16(&dir, 0);
    put16(&dir, 0);
    put16(&dir, 0xffff);
    put16(&dir, 1); /* total pages */
    put16(&dir, 1); /* levels */
    put32(&dir, (uint32_t)count);
    const size_t page_start = dir.size;
    put16(&dir, 0); /* unused, patched */
    put16(&dir, (uint16_t)count);
    put16(&dir, 0xffff);
    put16(&dir, 0xffff);
    for (size_t i = 0; i < count; ++i) {
        sl_bytes_append(&dir, entries[i].name,
                        strlen(entries[i].name) + 1);
        put32(&dir, offsets[i]);
    }
    const uint16_t unused =
        (uint16_t)(1024 - (dir.size - page_start));
    dir.data[page_start] = (uint8_t)unused;
    dir.data[page_start + 1] = (uint8_t)(unused >> 8);
    sl_bytes_resize(&dir, 38 + 1024);
    const uint32_t dir_off = (uint32_t)file->size;
    put32(file, (uint32_t)dir.size + 9);
    put32(file, (uint32_t)dir.size);
    sl_bytes_push(file, 0);
    sl_bytes_append(file, dir.data, dir.size);
    sl_bytes_free(&dir);
    free(offsets);
    set32(file, 4, dir_off);
    set32(file, 12, (uint32_t)file->size);
}

/* Append a TOPICLINK to a joined stream; returns its offset.
 * prev/next are patched by the caller via set32 at +8/+12. */
static size_t put_link(SlBytes *stream, uint8_t type,
                       const SlBytes *data1, const uint8_t *stored2,
                       size_t stored2_size, uint32_t data_len2) {
    const size_t off = stream->size;
    put32(stream, (uint32_t)(21 + data1->size + stored2_size));
    put32(stream, data_len2);
    put32(stream, 0); /* prev */
    put32(stream, 0); /* next */
    put32(stream, (uint32_t)(21 + data1->size));
    sl_bytes_push(stream, type);
    sl_bytes_append(stream, data1->data, data1->size);
    sl_bytes_append(stream, stored2, stored2_size);
    return off;
}

/* Paragraph-info with no optional fields. */
static void put_para_plain(SlBytes *b) {
    sl_bytes_push(b, 0);
    sl_bytes_push(b, 0x80);
    put16(b, 0x499e);
    put16(b, 0);
}

/* --- unit checks --------------------------------------------- */

static void test_units(void) {
    /* LZ77 distance is the 12-bit field + 1: "abc" then a match
     * with field 2 (distance 3), length 6. */
    static const uint8_t match_stream[] = {0x08, 'a', 'b', 'c',
                                           2, 0x30};
    SlBytes out;
    sl_bytes_init(&out);
    CHECK(winhelp_lz77_decompress(
        sl_const_byte_span(match_stream, sizeof match_stream), 9,
        &out));
    CHECK(out.size == 9 && memcmp(out.data, "abcabcabc", 9) == 0);
    sl_bytes_free(&out);
    /* Field 0 = distance 1 (run). */
    static const uint8_t run_stream[] = {0x02, 'x', 0, 0x20};
    sl_bytes_init(&out);
    CHECK(winhelp_lz77_decompress(
        sl_const_byte_span(run_stream, sizeof run_stream), 6, &out));
    CHECK(out.size == 6 && memcmp(out.data, "xxxxxx", 6) == 0);
    sl_bytes_free(&out);
    /* Distance past the start is rejected. */
    static const uint8_t bad_stream[] = {0x01, 5, 0x00};
    sl_bytes_init(&out);
    CHECK(!winhelp_lz77_decompress(
        sl_const_byte_span(bad_stream, sizeof bad_stream), 0, &out));
    sl_bytes_free(&out);

    uint32_t hash = 0;
    CHECK(winhelp_context_name_hash("", &hash) && hash == 1);
    CHECK(winhelp_context_name_hash("A", &hash) && hash == 17);
    CHECK(winhelp_context_name_hash("a", &hash) && hash == 17);
    CHECK(winhelp_context_name_hash("A1", &hash) &&
          hash == 17 * 43 + 1);
    CHECK(winhelp_context_name_hash("Zz_0.", &hash) &&
          hash == (((42u * 43 + 42) * 43 + 13) * 43 + 10) * 43 + 12);
    CHECK(!winhelp_context_name_hash("bad name", &hash));
    CHECK(!winhelp_context_name_hash("bad-name", &hash));

    const WinHelpTopicOffset dec =
        winhelp_topic_offset_decode(32768 + 83);
    CHECK(dec.block == 1 && dec.char_count == 83);
}

/* --- synthetic HC31 document --------------------------------- */

static void test_synthetic_hc31(void) {
    uint32_t hash_first = 0, hash_second = 0;
    CHECK(winhelp_context_name_hash("FirstTopic", &hash_first));
    CHECK(winhelp_context_name_hash("SecondTopic", &hash_second));

    /* Topic A text record. */
    static const char a_strings[] =
        "Hello \0\0link text\0 and \0\0tabbed\0word\0 hy-\0"
        "phen\0next para\0Last\0";
    const size_t a_dl2 = sizeof a_strings - 1;
    SlBytes a_rest;
    sl_bytes_init(&a_rest);
    /* Paragraph info with optional fields: space above, left
     * indent, border, tab stops, centred. */
    sl_bytes_push(&a_rest, 0);
    sl_bytes_push(&a_rest, 0x80);
    put16(&a_rest, 0x1234);
    put16(&a_rest, 0x0002 | 0x0010 | 0x0100 | 0x0200 | 0x0800);
    put_cshort(&a_rest, 120);
    put_cshort(&a_rest, 240);
    sl_bytes_push(&a_rest, 0x1f);
    put16(&a_rest, 10);
    put_cshort(&a_rest, 2);
    put_cushort(&a_rest, 720);
    put_cushort(&a_rest, 0x4000 | 1440);
    put_cushort(&a_rest, 1);
    sl_bytes_push(&a_rest, 0x80); /* font 2 */
    put16(&a_rest, 2);
    sl_bytes_push(&a_rest, 0xe3); /* jump */
    put32(&a_rest, hash_second);
    sl_bytes_push(&a_rest, 0x89);
    sl_bytes_push(&a_rest, 0x86); /* picture, type 0x22 */
    sl_bytes_push(&a_rest, 0x22);
    put_clong_small(&a_rest, 4);
    put_cushort(&a_rest, 2); /* hotspot count */
    put16(&a_rest, 0);       /* not embedded */
    put16(&a_rest, 0);       /* picture 0 */
    sl_bytes_push(&a_rest, 0x83);
    sl_bytes_push(&a_rest, 0x8b);
    sl_bytes_push(&a_rest, 0x80); /* font 0 */
    put16(&a_rest, 0);
    sl_bytes_push(&a_rest, 0x8c);
    sl_bytes_push(&a_rest, 0x81);
    sl_bytes_push(&a_rest, 0x82);
    sl_bytes_push(&a_rest, 0xff);
    const uint32_t a_topic_length = (uint32_t)a_dl2 + 2;
    SlBytes a_data1;
    sl_bytes_init(&a_data1);
    put_clong_small(&a_data1, (int32_t)a_rest.size);
    put_cushort(&a_data1, a_topic_length);
    sl_bytes_append(&a_data1, a_rest.data, a_rest.size);
    sl_bytes_free(&a_rest);

    /* Topic B text record, phrase-coded LinkData2.  Phrases:
     * 0 "alpha", 1 "beta", 2 "gamma".  Expanded strings:
     * "alpha ", "beta", " ", "ext", "", "pop", "." */
    static const char b_expanded[] =
        "alpha \0beta\0 \0ext\0\0pop\0.\0";
    const size_t b_dl2 = sizeof b_expanded - 1;
    static const uint8_t b_stored[] = {
        1, 1, 0,       /* phrase 0 + space, NUL */
        1, 2, 0,       /* phrase 1, NUL */
        ' ', 0, 'e', 'x', 't', 0, 0,
        'p', 'o', 'p', 0, '.', 0};
    SlBytes b_rest;
    sl_bytes_init(&b_rest);
    put_para_plain(&b_rest);
    sl_bytes_push(&b_rest, 0xc8); /* macro hotspot */
    put16(&b_rest, 7);           /* macro length 7-3 */
    sl_bytes_append(&b_rest, "DoIt", 4);
    sl_bytes_push(&b_rest, 0x89);
    sl_bytes_push(&b_rest, 0xea); /* external popup, type 4 */
    {
        SlBytes ext;
        sl_bytes_init(&ext);
        sl_bytes_push(&ext, 4);
        put32(&ext, 12345);
        sl_bytes_append(&ext, "other.hlp", 10);
        put16(&b_rest, (uint16_t)ext.size);
        sl_bytes_append(&b_rest, ext.data, ext.size);
        sl_bytes_free(&ext);
    }
    sl_bytes_push(&b_rest, 0x89);
    sl_bytes_push(&b_rest, 0xe2); /* popup to FirstTopic */
    put32(&b_rest, hash_first);
    sl_bytes_push(&b_rest, 0x89);
    sl_bytes_push(&b_rest, 0xff);
    SlBytes b_data1;
    sl_bytes_init(&b_data1);
    put_clong_small(&b_data1, (int32_t)b_rest.size);
    put_cushort(&b_data1, (uint32_t)b_dl2);
    sl_bytes_append(&b_data1, b_rest.data, b_rest.size);
    sl_bytes_free(&b_rest);

    /* Topic C: table record. */
    static const char c_strings[] = "a1\0b1\0a2\0b2\0";
    const size_t c_dl2 = sizeof c_strings - 1;
    SlBytes c_rest;
    sl_bytes_init(&c_rest);
    sl_bytes_push(&c_rest, 2); /* columns */
    sl_bytes_push(&c_rest, 1); /* table type: normal */
    put16(&c_rest, 100);       /* gap */
    put16(&c_rest, 1000);      /* width */
    put16(&c_rest, 100);
    put16(&c_rest, 1000);
    for (int cell = 0; cell < 4; ++cell) {
        put16(&c_rest, (uint16_t)(cell % 2));
        put16(&c_rest, 0);
        sl_bytes_push(&c_rest, 0);
        put_para_plain(&c_rest);
        sl_bytes_push(&c_rest, 0xff);
    }
    put16(&c_rest, 0xffff); /* end of table */
    put16(&c_rest, 0);
    sl_bytes_push(&c_rest, 0);
    SlBytes c_data1;
    sl_bytes_init(&c_data1);
    put_clong_small(&c_data1, (int32_t)c_rest.size);
    put_cushort(&c_data1, (uint32_t)c_dl2);
    sl_bytes_append(&c_data1, c_rest.data, c_rest.size);
    sl_bytes_free(&c_rest);

    const uint32_t b_offset = a_topic_length;
    const uint32_t c_offset = a_topic_length + (uint32_t)b_dl2;

    /* Joined topic stream: header+text for A, B, C. */
    SlBytes stream;
    sl_bytes_init(&stream);
    size_t link_off[6];
    const char *titles[3] = {"First Topic", "Second Topic",
                             "Table Topic"};
    SlBytes *text_data1[3] = {&a_data1, &b_data1, &c_data1};
    const uint8_t *text_stored[3] = {
        (const uint8_t *)a_strings, b_stored,
        (const uint8_t *)c_strings};
    const size_t text_stored_size[3] = {a_dl2, sizeof b_stored,
                                        c_dl2};
    const uint32_t text_dl2[3] = {(uint32_t)a_dl2,
                                  (uint32_t)b_dl2,
                                  (uint32_t)c_dl2};
    const uint8_t text_type[3] = {0x20, 0x20, 0x23};
    for (int t = 0; t < 3; ++t) {
        SlBytes hdr;
        sl_bytes_init(&hdr);
        put32(&hdr, 0); /* topic size, raw */
        put32(&hdr, t == 0 ? 0xffffffffu
                           : (t == 1 ? 0 : b_offset));
        put32(&hdr, t == 2 ? 0xffffffffu
                           : (t == 0 ? b_offset : c_offset));
        put32(&hdr, (uint32_t)t);          /* topic number */
        put32(&hdr, 0xffffffffu);          /* non-scroll */
        put32(&hdr, 0);                    /* scroll */
        put32(&hdr, 0);                    /* next topic */
        link_off[t * 2] = put_link(
            &stream, 2, &hdr, (const uint8_t *)titles[t],
            strlen(titles[t]), (uint32_t)strlen(titles[t]));
        sl_bytes_free(&hdr);
        link_off[t * 2 + 1] = put_link(
            &stream, text_type[t], text_data1[t], text_stored[t],
            text_stored_size[t], text_dl2[t]);
    }
    for (int i = 0; i < 6; ++i) {
        set32(&stream, link_off[i] + 8,
              i == 0 ? 0xffffffffu
                     : (uint32_t)(12 + link_off[i - 1]));
        set32(&stream, link_off[i] + 12,
              i == 5 ? 0xffffffffu
                     : (uint32_t)(12 + link_off[i + 1]));
    }
    sl_bytes_free(&a_data1);
    sl_bytes_free(&b_data1);
    sl_bytes_free(&c_data1);

    /* |TOPIC: one LZ77 block. */
    SlBytes topic;
    sl_bytes_init(&topic);
    put32(&topic, 0xffffffffu);
    put32(&topic, 12);
    put32(&topic, 12);
    put_lz77_literals(&topic, stream.data, stream.size);
    sl_bytes_free(&stream);

    /* |SYSTEM: Minor 21, flags 4, title + contents records. */
    SlBytes system;
    sl_bytes_init(&system);
    put16(&system, WINHELP_SYSTEM_MAGIC);
    put16(&system, 21);
    put16(&system, 1);
    put32(&system, 0);
    put16(&system, 4);
    put16(&system, 1);
    put16(&system, 9);
    sl_bytes_append(&system, "Synthetic", 9);
    put16(&system, 3);
    put16(&system, 4);
    put32(&system, 0);

    /* |Phrases, LZ77 form: alpha / beta / gamma. */
    SlBytes phrases;
    sl_bytes_init(&phrases);
    put16(&phrases, 3);
    put16(&phrases, 256);
    put16(&phrases, 14); /* decompressed size */
    put16(&phrases, 0);
    put16(&phrases, 8);
    put16(&phrases, 13);
    put16(&phrases, 17);
    put16(&phrases, 22);
    put_lz77_literals(&phrases,
                      (const uint8_t *)"alphabetagamma", 14);

    /* |CTXOMAP */
    SlBytes ctxomap;
    sl_bytes_init(&ctxomap);
    put16(&ctxomap, 3);
    put32(&ctxomap, 100);
    put32(&ctxomap, 0);
    put32(&ctxomap, 101);
    put32(&ctxomap, b_offset);
    put32(&ctxomap, 102);
    put32(&ctxomap, c_offset);

    /* |CONTEXT B-tree, one leaf page. */
    SlBytes context;
    sl_bytes_init(&context);
    put16(&context, WINHELP_BTREE_MAGIC);
    sl_bytes_push(&context, 2);
    sl_bytes_push(&context, 0);
    sl_bytes_push(&context, 0);
    sl_bytes_push(&context, 4); /* page size 1024 */
    static const char l4[16] = "L4";
    sl_bytes_append(&context, l4, 16);
    put16(&context, 0);
    put16(&context, 0);
    put16(&context, 0);
    put16(&context, 0xffff);
    put16(&context, 1);
    put16(&context, 1);
    put32(&context, 2);
    const size_t ctx_page = context.size;
    put16(&context, 0); /* unused, patched */
    put16(&context, 2);
    put16(&context, 0xffff);
    put16(&context, 0xffff);
    put32(&context, hash_first);
    put32(&context, 0);
    put32(&context, hash_second);
    put32(&context, b_offset);
    context.data[ctx_page] =
        (uint8_t)(1024 - (context.size - ctx_page));
    context.data[ctx_page + 1] =
        (uint8_t)((1024 - (context.size - ctx_page)) >> 8);
    sl_bytes_resize(&context, 38 + 1024);

    /* |KWBTREE / |KWDATA: Alpha -> A,B ; Beta -> B. */
    SlBytes kwbtree;
    sl_bytes_init(&kwbtree);
    put16(&kwbtree, WINHELP_BTREE_MAGIC);
    sl_bytes_push(&kwbtree, 2);
    sl_bytes_push(&kwbtree, 0);
    sl_bytes_push(&kwbtree, 0);
    sl_bytes_push(&kwbtree, 8); /* page size 2048 */
    static const char i24[16] = "i24";
    sl_bytes_append(&kwbtree, i24, 16);
    put16(&kwbtree, 0);
    put16(&kwbtree, 0);
    put16(&kwbtree, 0);
    put16(&kwbtree, 0xffff);
    put16(&kwbtree, 1);
    put16(&kwbtree, 1);
    put32(&kwbtree, 2);
    const size_t kw_page = kwbtree.size;
    put16(&kwbtree, 0);
    put16(&kwbtree, 2);
    put16(&kwbtree, 0xffff);
    put16(&kwbtree, 0xffff);
    sl_bytes_append(&kwbtree, "Alpha", 6);
    put16(&kwbtree, 2);
    put32(&kwbtree, 0);
    sl_bytes_append(&kwbtree, "Beta", 5);
    put16(&kwbtree, 1);
    put32(&kwbtree, 8);
    kwbtree.data[kw_page] =
        (uint8_t)(2048 - (kwbtree.size - kw_page));
    kwbtree.data[kw_page + 1] =
        (uint8_t)((2048 - (kwbtree.size - kw_page)) >> 8);
    sl_bytes_resize(&kwbtree, 38 + 2048);
    SlBytes kwdata;
    sl_bytes_init(&kwdata);
    put32(&kwdata, 0);
    put32(&kwdata, b_offset);
    put32(&kwdata, b_offset);

    static const uint8_t bm0[] = {1, 2, 3, 4};
    const FixtureEntry entries[] = {
        {"|SYSTEM", system.data, system.size},
        {"|TOPIC", topic.data, topic.size},
        {"|Phrases", phrases.data, phrases.size},
        {"|CTXOMAP", ctxomap.data, ctxomap.size},
        {"|CONTEXT", context.data, context.size},
        {"|KWBTREE", kwbtree.data, kwbtree.size},
        {"|KWDATA", kwdata.data, kwdata.size},
        {"|bm0", bm0, sizeof bm0},
    };
    SlBytes file;
    sl_bytes_init(&file);
    build_hlp(&file, entries, sizeof entries / sizeof entries[0]);

    WinHelpDocument doc;
    WinHelpDocument_init(&doc);
    SlString error;
    sl_string_init(&error);
    CHECK(winhelp_document_open(
        sl_const_byte_span(file.data, file.size), &doc, &error));
    if (failures == 0 || doc.topics.size == 3) {
        CHECK(!doc.hc30 && doc.minor == 21 && doc.lz77);
        CHECK(doc.block_count == 1);
        CHECK(doc.link_count == 6);
        CHECK(doc.text_record_count == 2);
        CHECK(doc.table_record_count == 1);
        CHECK(doc.topics.size == 3);
        CHECK(doc.hotspot_count == 4);
        CHECK(doc.picture_count == 1);
        CHECK(doc.topic_length_mismatches == 0);
        CHECK(doc.rest_size_mismatches == 0);
        CHECK(doc.keywords.size == 2);

        const WinHelpTopic *a =
            winhelp_document_topic_by_context_id(&doc, 100);
        const WinHelpTopic *b =
            winhelp_document_topic_by_context_id(&doc, 101);
        const WinHelpTopic *c =
            winhelp_document_topic_by_context_id(&doc, 102);
        CHECK(a != NULL && b != NULL && c != NULL);
        CHECK(winhelp_document_contents(&doc) == a);
        CHECK(winhelp_document_topic_by_context_name(
                  &doc, "secondtopic") == b);
        CHECK(winhelp_document_topic_by_context_id(&doc, 999) ==
              NULL);
        if (a && b && c) {
            CHECK(sl_string_eq(&a->title, "First Topic"));
            CHECK(sl_string_eq(
                &a->plain_text,
                "Hello link text and \ttabbed word hy-phen\n"
                "next para\n\nLast"));
            CHECK(a->hotspots.size == 1);
            CHECK(a->hotspots.data[0].kind ==
                  WINHELP_HOTSPOT_JUMP);
            CHECK(a->hotspots.data[0].target == hash_second);
            CHECK(a->hotspots.data[0].text_start == 6);
            CHECK(a->hotspots.data[0].text_end == 15);
            CHECK(winhelp_document_follow_hotspot(&doc, a, 0) ==
                  b);
            CHECK(a->pictures.size == 1);
            CHECK(a->pictures.data[0].picture_number == 0);
            CHECK(a->pictures.data[0].hotspot_count == 2);
            CHECK(a->pictures.data[0].internal_exists);
            CHECK(sl_string_eq(&a->pictures.data[0].internal_name,
                               "|bm0"));
            CHECK(winhelp_document_browse_next(&doc, a) == b);
            CHECK(winhelp_document_browse_prev(&doc, a) == NULL);
            CHECK(winhelp_document_browse_prev(&doc, b) == a);

            CHECK(sl_string_eq(&b->plain_text,
                               "alpha beta extpop."));
            CHECK(b->hotspots.size == 3);
            CHECK(b->hotspots.data[0].kind ==
                  WINHELP_HOTSPOT_MACRO);
            CHECK(sl_string_eq(&b->hotspots.data[0].macro,
                               "DoIt"));
            CHECK(b->hotspots.data[1].external);
            CHECK(sl_string_eq(&b->hotspots.data[1].file_name,
                               "other.hlp"));
            CHECK(winhelp_document_follow_hotspot(&doc, b, 1) ==
                  NULL);
            CHECK(b->hotspots.data[2].kind ==
                  WINHELP_HOTSPOT_POPUP);
            CHECK(winhelp_document_follow_hotspot(&doc, b, 2) ==
                  a);

            CHECK(sl_string_eq(&c->plain_text, "a1\tb1\na2\tb2"));
        }
        const WinHelpTopic *kw[4];
        CHECK(winhelp_document_keyword_topics(&doc, "alpha", kw,
                                              4) == 2);
        CHECK(kw[0] == a && kw[1] == b);
        CHECK(winhelp_document_keyword_topics(&doc, "BETA", kw,
                                              4) == 1);
        CHECK(kw[0] == b);
        CHECK(winhelp_document_keyword_topics(&doc, "nope", kw,
                                              4) == 0);

        /* View: wrap, scroll, close. */
        WinHelpView view;
        WinHelpView_init(&view);
        CHECK(winhelp_view_open_context_id(&view, &doc, 100, 20));
        CHECK(winhelp_view_line_count(&view) >= 4);
        bool fits = true;
        for (size_t i = 0; i < winhelp_view_line_count(&view);
             ++i) {
            if (strlen(winhelp_view_line(&view, i)) > 20)
                fits = false;
        }
        CHECK(fits);
        CHECK(winhelp_view_line_plain_offset(&view, 0) == 0);
        bool monotone = true;
        for (size_t i = 1; i < winhelp_view_line_count(&view);
             ++i) {
            if (winhelp_view_line_plain_offset(&view, i) <
                winhelp_view_line_plain_offset(&view, i - 1))
                monotone = false;
        }
        CHECK(monotone);
        winhelp_view_scroll(&view, 100, 2);
        CHECK(view.scroll_line ==
              winhelp_view_line_count(&view) - 2);
        winhelp_view_scroll(&view, -100, 2);
        CHECK(view.scroll_line == 0);
        winhelp_view_close(&view);
        CHECK(view.topic == NULL);
        WinHelpView_free(&view);
    }
    sl_string_free(&error);
    WinHelpDocument_free(&doc);
    sl_bytes_free(&file);
    sl_bytes_free(&system);
    sl_bytes_free(&topic);
    sl_bytes_free(&phrases);
    sl_bytes_free(&ctxomap);
    sl_bytes_free(&context);
    sl_bytes_free(&kwbtree);
    sl_bytes_free(&kwdata);
}

/* --- synthetic HC30 document --------------------------------- */

static void test_synthetic_hc30(void) {
    /* Two topics; topic numbers 16 and 17. */
    static const char a_strings[] = "Go \0there\0 now\0";
    SlBytes a_rest;
    sl_bytes_init(&a_rest);
    put_para_plain(&a_rest);
    sl_bytes_push(&a_rest, 0xe1); /* HC30 jump to topic 17 */
    put32(&a_rest, 17);
    sl_bytes_push(&a_rest, 0x89);
    sl_bytes_push(&a_rest, 0xff);
    SlBytes a_data1;
    sl_bytes_init(&a_data1);
    put_clong_small(&a_data1, (int32_t)a_rest.size);
    sl_bytes_append(&a_data1, a_rest.data, a_rest.size);
    sl_bytes_free(&a_rest);

    static const char b_strings[] = "Arrived\0\0";
    SlBytes b_rest;
    sl_bytes_init(&b_rest);
    put_para_plain(&b_rest);
    sl_bytes_push(&b_rest, 0x87); /* picture left, type 3 */
    sl_bytes_push(&b_rest, 3);
    put_clong_small(&b_rest, 4);
    put16(&b_rest, 0);
    put16(&b_rest, 0);
    sl_bytes_push(&b_rest, 0xff);
    SlBytes b_data1;
    sl_bytes_init(&b_data1);
    put_clong_small(&b_data1, (int32_t)b_rest.size);
    sl_bytes_append(&b_data1, b_rest.data, b_rest.size);
    sl_bytes_free(&b_rest);

    SlBytes stream;
    sl_bytes_init(&stream);
    size_t link_off[4];
    const char *titles[2] = {"Start", "End"};
    for (int t = 0; t < 2; ++t) {
        SlBytes hdr;
        sl_bytes_init(&hdr);
        put32(&hdr, 0);
        put32(&hdr, t == 0 ? 0xffffffffu : 16);
        put32(&hdr, t == 0 ? 17 : 0xffffffffu);
        link_off[t * 2] = put_link(
            &stream, 2, &hdr, (const uint8_t *)titles[t],
            strlen(titles[t]), (uint32_t)strlen(titles[t]));
        sl_bytes_free(&hdr);
        link_off[t * 2 + 1] =
            t == 0 ? put_link(&stream, 1, &a_data1,
                              (const uint8_t *)a_strings,
                              sizeof a_strings - 1,
                              sizeof a_strings - 1)
                   : put_link(&stream, 1, &b_data1,
                              (const uint8_t *)b_strings,
                              sizeof b_strings - 1,
                              sizeof b_strings - 1);
    }
    /* HC30 prev/next are byte deltas in TOPICPOS space; with a
     * single block they equal the joined-stream distances. */
    for (int i = 0; i < 4; ++i) {
        const size_t end =
            i == 3 ? stream.size : link_off[i + 1];
        set32(&stream, link_off[i] + 8,
              i == 0 ? 0
                     : (uint32_t)(link_off[i] - link_off[i - 1]));
        set32(&stream, link_off[i] + 12,
              i == 3 ? 0 : (uint32_t)(end - link_off[i]));
    }
    const uint32_t pos_a = 12;
    const uint32_t pos_b = (uint32_t)(12 + link_off[2]);
    sl_bytes_free(&a_data1);
    sl_bytes_free(&b_data1);

    SlBytes topic;
    sl_bytes_init(&topic);
    put32(&topic, 0xffffffffu);
    put32(&topic, 12);
    put32(&topic, 0xffffffffu);
    sl_bytes_append(&topic, stream.data, stream.size);
    sl_bytes_free(&stream);

    SlBytes system;
    sl_bytes_init(&system);
    put16(&system, WINHELP_SYSTEM_MAGIC);
    put16(&system, 15);
    put16(&system, 1);
    put32(&system, 0);
    put16(&system, 0); /* padding before HC30 title */
    sl_bytes_append(&system, "Synthetic30", 12);

    /* Plain phrases (unused by the records, still parsed). */
    SlBytes phrases;
    sl_bytes_init(&phrases);
    put16(&phrases, 1);
    put16(&phrases, 256);
    put16(&phrases, 4);
    put16(&phrases, 7);
    sl_bytes_append(&phrases, "abc", 3);

    SlBytes ctxomap;
    sl_bytes_init(&ctxomap);
    put16(&ctxomap, 1);
    put32(&ctxomap, 7);
    put32(&ctxomap, pos_a);

    SlBytes tomap;
    sl_bytes_init(&tomap);
    for (int i = 0; i < 18; ++i)
        put32(&tomap, i == 0 || i == 16 ? pos_a
                                        : (i == 17 ? pos_b : 0));

    static const uint8_t bm0[] = {9, 9};
    const FixtureEntry entries[] = {
        {"|SYSTEM", system.data, system.size},
        {"|TOPIC", topic.data, topic.size},
        {"|Phrases", phrases.data, phrases.size},
        {"|CTXOMAP", ctxomap.data, ctxomap.size},
        {"|TOMAP", tomap.data, tomap.size},
        {"bm0", bm0, sizeof bm0},
    };
    SlBytes file;
    sl_bytes_init(&file);
    build_hlp(&file, entries, sizeof entries / sizeof entries[0]);

    WinHelpDocument doc;
    WinHelpDocument_init(&doc);
    SlString error;
    sl_string_init(&error);
    CHECK(winhelp_document_open(
        sl_const_byte_span(file.data, file.size), &doc, &error));
    CHECK(doc.hc30 && doc.minor == 15 && !doc.lz77);
    CHECK(doc.topics.size == 2);
    CHECK(doc.link_count == 4);
    CHECK(doc.text_record_count == 2);
    const WinHelpTopic *a =
        winhelp_document_topic_by_context_id(&doc, 7);
    const WinHelpTopic *contents = winhelp_document_contents(&doc);
    CHECK(a != NULL && contents == a);
    if (a) {
        CHECK(sl_string_eq(&a->title, "Start"));
        CHECK(sl_string_eq(&a->plain_text, "Go there now"));
        const WinHelpTopic *b =
            winhelp_document_follow_hotspot(&doc, a, 0);
        CHECK(b != NULL);
        CHECK(winhelp_document_browse_next(&doc, a) == b);
        if (b) {
            CHECK(sl_string_eq(&b->title, "End"));
            CHECK(sl_string_eq(&b->plain_text, "Arrived"));
            CHECK(b->pictures.size == 1);
            CHECK(sl_string_eq(&b->pictures.data[0].internal_name,
                               "bm0"));
            CHECK(b->pictures.data[0].internal_exists);
            CHECK(winhelp_document_browse_prev(&doc, b) == a);
        }
    }
    /* Corrupt input is rejected, out untouched. */
    static const uint8_t junk[] = {1, 2, 3, 4, 5, 6, 7, 8,
                                   9, 10, 11, 12, 13, 14, 15, 16};
    WinHelpDocument bad;
    WinHelpDocument_init(&bad);
    CHECK(!winhelp_document_open(
        sl_const_byte_span(junk, sizeof junk), &bad, NULL));
    CHECK(bad.topics.size == 0);
    WinHelpDocument_free(&bad);

    sl_string_free(&error);
    WinHelpDocument_free(&doc);
    sl_bytes_free(&file);
    sl_bytes_free(&system);
    sl_bytes_free(&topic);
    sl_bytes_free(&phrases);
    sl_bytes_free(&ctxomap);
    sl_bytes_free(&tomap);
}

/* --- disc checks (counts / lengths / hashes only) ------------ */

static bool load_disc(const char *dir, const char *name,
                      WinHelpDocument *doc) {
    char path[1024];
    SlBytes bytes;
    sl_bytes_init(&bytes);
    bool ok = false;
    if (dir && sl_path_join(path, sizeof path, dir, name) &&
        sl_read_file(path, &bytes)) {
        SlString error;
        sl_string_init(&error);
        ok = winhelp_document_open(
            sl_const_byte_span(bytes.data, bytes.size), doc, &error);
        if (!ok)
            printf("disc %s open failed: %s\n", name,
                   sl_string_cstr(&error));
        sl_string_free(&error);
    }
    sl_bytes_free(&bytes);
    return ok;
}

static void test_disc(const char *dir) {
    static const struct {
        const char *name;
        bool hc30;
        uint16_t minor;
        size_t blocks;
        size_t joined;
        size_t links;
        size_t text_records;
        size_t phrases;
        size_t font_changes;
        size_t first_block;
    } want[2] = {
        {"SL30.HLP", true, 15, 57, 115920, 1113, 566, 1715, 1111, 2036},
        {"SL31.HLP", false, 21, 25, 124343, 1112, 565, 1607, 1118, 4935},
    };
    WinHelpDocument docs[2];
    bool loaded[2] = {false, false};
    for (int i = 0; i < 2; ++i) {
        WinHelpDocument_init(&docs[i]);
        loaded[i] = load_disc(dir, want[i].name, &docs[i]);
        if (!loaded[i]) {
            printf("disc help %s not found/opened, skipping\n",
                   want[i].name);
            continue;
        }
        WinHelpDocument *doc = &docs[i];
        CHECK(doc->hc30 == want[i].hc30);
        CHECK(doc->minor == want[i].minor);
        CHECK(doc->block_count == want[i].blocks);
        CHECK(doc->joined.size == want[i].joined);
        CHECK(doc->link_count == want[i].links);
        CHECK(doc->text_record_count == want[i].text_records);
        CHECK(doc->table_record_count == 0);
        CHECK(doc->topics.size == 547);
        CHECK(doc->hotspot_count == 798);
        CHECK(doc->picture_count == 100);
        CHECK(doc->font_change_count == want[i].font_changes);
        CHECK(doc->paragraph_end_count == 2898);
        CHECK(doc->topic_length_mismatches == 0);
        CHECK(doc->rest_size_mismatches == 0);
        CHECK(doc->phrases.phrases.size == want[i].phrases);
        CHECK(doc->ctxomap.entries.size == 545);
        CHECK(doc->keywords.size == 166);
        {
            SlBytes first;
            sl_bytes_init(&first);
            CHECK(winhelp_topic_first_block(&doc->file, doc->lz77,
                                            &first));
            CHECK(first.size == want[i].first_block);
            sl_bytes_free(&first);
            SlString title;
            sl_string_init(&title);
            CHECK(winhelp_system_title(&doc->file, &title));
            CHECK(title.size == 7);
            sl_string_free(&title);
        }
        size_t plain_total = 0, title_total = 0, kw_refs = 0;
        size_t kw_resolved = 0, hot_resolved = 0, pic_exists = 0;
        size_t browse_prev = 0, browse_next = 0;
        for (size_t t = 0; t < doc->topics.size; ++t) {
            const WinHelpTopic *topic = &doc->topics.data[t];
            plain_total += topic->plain_text.size;
            title_total += topic->title.size;
            for (size_t h = 0; h < topic->hotspots.size; ++h) {
                if (winhelp_document_follow_hotspot(doc, topic, h))
                    ++hot_resolved;
                CHECK(topic->hotspots.data[h].text_start <=
                      topic->hotspots.data[h].text_end);
                CHECK(topic->hotspots.data[h].text_end <=
                      topic->plain_text.size);
            }
            for (size_t p = 0; p < topic->pictures.size; ++p) {
                if (topic->pictures.data[p].internal_exists)
                    ++pic_exists;
            }
            if (winhelp_document_browse_prev(doc, topic))
                ++browse_prev;
            if (winhelp_document_browse_next(doc, topic))
                ++browse_next;
        }
        for (size_t k = 0; k < doc->keywords.size; ++k) {
            kw_refs += doc->keywords.data[k].topic_refs.size;
            kw_resolved += winhelp_document_keyword_topics(
                doc, sl_string_cstr(&doc->keywords.data[k].keyword),
                NULL, 0);
        }
        CHECK(plain_total == 138928);
        CHECK(title_total == 6497);
        CHECK(kw_refs == 462);
        CHECK(kw_resolved == 462);
        CHECK(hot_resolved == 798);
        CHECK(pic_exists == 100);
        CHECK(browse_prev == 380);
        CHECK(browse_next == 380);
        printf("disc %s: topics %zu links %zu plain %zu\n",
               want[i].name, doc->topics.size, doc->link_count,
               plain_total);
    }
    if (loaded[0] && loaded[1]) {
        /* Same context ids, same titles and body text in both
         * files; spot lengths/hashes (no text asserted). */
        static const struct {
            uint32_t id;
            size_t title_len;
            uint64_t title_hash;
            size_t plain_len;
            uint64_t plain_hash;
        } spot[3] = {
            {256, 7, 0x899e84c552d6a638ull, 75,
             0xda2df7078dc9e4d3ull},
            {258, 5, 0x317199832422f105ull, 105,
             0xe1aa1a331161f969ull},
            {259, 9, 0x39f6b2928e96f638ull, 52,
             0x1405074de9133a8cull},
        };
        for (int s = 0; s < 3; ++s) {
            for (int i = 0; i < 2; ++i) {
                const WinHelpTopic *t =
                    winhelp_document_topic_by_context_id(
                        &docs[i], spot[s].id);
                CHECK(t != NULL);
                if (!t) continue;
                CHECK(t->title.size == spot[s].title_len);
                CHECK(fnv1a(t->title.data, t->title.size) ==
                      spot[s].title_hash);
                CHECK(t->plain_text.size == spot[s].plain_len);
                CHECK(fnv1a(t->plain_text.data,
                            t->plain_text.size) ==
                      spot[s].plain_hash);
            }
        }
        size_t same = 0;
        for (size_t e = 0; e < docs[0].ctxomap.entries.size; ++e) {
            const uint32_t id =
                docs[0].ctxomap.entries.data[e].context_id;
            const WinHelpTopic *t0 =
                winhelp_document_topic_by_context_id(&docs[0], id);
            const WinHelpTopic *t1 =
                winhelp_document_topic_by_context_id(&docs[1], id);
            if (t0 && t1 && sl_string_eq(&t0->title,
                                         sl_string_cstr(&t1->title)) &&
                t0->plain_text.size == t1->plain_text.size &&
                memcmp(t0->plain_text.data, t1->plain_text.data,
                       t0->plain_text.size) == 0)
                ++same;
        }
        CHECK(same == 545);
        /* Contents is the first context topic in both files. */
        for (int i = 0; i < 2; ++i) {
            CHECK(winhelp_document_contents(&docs[i]) ==
                  winhelp_document_topic_by_context_id(&docs[i],
                                                       256));
        }
        /* View over a disc topic wraps and scrolls. */
        WinHelpView view;
        WinHelpView_init(&view);
        CHECK(winhelp_view_open_context_id(&view, &docs[1], 256,
                                           40));
        CHECK(winhelp_view_line_count(&view) > 0);
        bool fits = true;
        for (size_t l = 0; l < winhelp_view_line_count(&view);
             ++l) {
            if (strlen(winhelp_view_line(&view, l)) > 40)
                fits = false;
        }
        CHECK(fits);
        WinHelpView_free(&view);
    }
    WinHelpDocument_free(&docs[0]);
    WinHelpDocument_free(&docs[1]);
}

int main(int argc, char **argv) {
    test_units();
    test_synthetic_hc31();
    test_synthetic_hc30();
    const char *dir = argc > 1 ? argv[1] : "work/disc/SIMLIFE";
    /* Accept a disc root containing SIMLIFE/ as well. */
    char probe[1024];
    if (!sl_path_join(probe, sizeof probe, dir, "SL31.HLP") ||
        !sl_file_exists(probe)) {
        static char sub[1024];
        if (sl_path_join(sub, sizeof sub, dir, "SIMLIFE"))
            dir = sub;
    }
    test_disc(dir);
    printf("session15_help_test: %d checks, %d failures\n", checks,
           failures);
    return failures ? 1 : 0;
}
