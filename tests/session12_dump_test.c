/* Session 12 slice C tests: data-log dump format (dump.c).
 * Synthetic tables mirror the recovered format shapes with
 * synthetic text (the original tag/format text is user data,
 * loaded from WINGALF type-4 ids 2501/2502 at runtime and not
 * reproduced here).  argv[1] = user-supplied SIMLIFE disc dir
 * enables structural checks against the real tables: counts,
 * conversion counts, escape decoding, and a rendered species
 * line checked by field shape only. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dump.h"
#include "daily.h"  /* session 13 wiring */

static int g_checks = 0, g_failures = 0;
#define CHECK(cond, ...)                                       \
    do {                                                       \
        ++g_checks;                                            \
        if (!(cond)) {                                         \
            ++g_failures;                                      \
            printf("FAIL %s:%d ", __FILE__, __LINE__);         \
            printf(__VA_ARGS__);                               \
            printf("\n");                                      \
        }                                                      \
    } while (0)
#define CHECK_STR(got, want)                                   \
    do {                                                       \
        ++g_checks;                                            \
        if (strcmp((got), (want)) != 0) {                      \
            ++g_failures;                                      \
            printf("FAIL %s:%d got [%s] want [%s]\n",          \
                   __FILE__, __LINE__, (got), (want));         \
        }                                                      \
    } while (0)

/* Build a type-4 payload: byte0, count, length-prefixed strs. */
static size_t build_payload(uint8_t *buf, const char *const *strs,
                            size_t count) {
    size_t pos = 0;
    buf[pos++] = 0;
    buf[pos++] = (uint8_t)count;
    for (size_t i = 0; i < count; ++i) {
        size_t len = strlen(strs[i]);
        buf[pos++] = (uint8_t)len;
        memcpy(buf + pos, strs[i], len);
        pos += len;
    }
    return pos;
}

/* Synthetic tables with the recovered shapes.  Format text is
 * written with the same backslash escapes the resource uses,
 * so parsing must decode them. */
static const char *const kTags[16] = {
    "NOTE", "HIST", "DIED", "LIVE", "BORN", "SEED", "MATE",
    "ASEX", "KILL", "POPU", "DATA", "YEAR", "DELE", "CREA",
    "LEGN", "GENE"};
static const char *const kFormats[29] = {
    "crtr", "type",                       /* 0,1 codes */
    "started", "closed", "paused",        /* 2,3,4 */
    "resumed", "in progress",             /* 5,6 */
    "time reset", "new world",            /* 7,8 */
    "%#s", "'%#s' %#s",                   /* 9,10 history */
    "%02d/%02d/%02d\\t%02d:%02d:%02d",    /* 11 date/time */
    "%04lu.%03lu.%03lu",                  /* 12 timestamp */
    "%u.%02u.%02u.000",                   /* 13 species id */
    "%u.%02u.%02u.%03lu",                 /* 14 orgot id */
    "%s\\t%s\\t%s\\t\\\"%s\\\"\\n",        /* 15 note */
    "%s\\t%s\\t%s\\t%u\\t\\\"%s\\\"\\n",    /* 16 history */
    "%s\\t%s\\t%s\\t%lu\\n",               /* 17 populate */
    "%s\\t%s\\t%s\\t%lu\\n",               /* 18 orgot */
    "%s\\t%s\\t%s\\t%s\\n",                /* 19 sex */
    "%lu\\t%lu\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%lu",
    "%lu\\t%lu\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%lu",
    "\\\"'%#s' deleted.\\\"",             /* 22 */
    "\\\"'%#s' created.\\\"",             /* 23 */
    "%s\\t%s\\t%s\\t%s\\n",                /* 24 species */
    "%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u", /* 25 */
    "\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u", /* 26 (was two concatenated literals) */
    "%s\\t%s\\t%s\\t%s\\t%s\\n",           /* 27 gene */
    "%s\\t%s\\t\\\"%#s\\\"\\n"};           /* 28 legend */

static void make_proto(uint8_t *proto, const char *name,
                       uint8_t index, uint16_t generation,
                       uint32_t pop, uint32_t seeds) {
    memset(proto, 0, 1012);
    memcpy(proto + 0xc, name, strlen(name) + 1);
    proto[1000] = index;
    proto[0x3e4] = (uint8_t)generation;
    proto[0x3e5] = (uint8_t)(generation >> 8);
    memcpy(proto + 4, &pop, 4);
    memcpy(proto + 8, &seeds, 4);
}
static void make_member(uint8_t *member, bool has_inner,
                        uint32_t id, uint8_t gene_base) {
    memset(member, 0, 64);
    uint32_t inner = has_inner ? 0x12340000u : 0;
    memcpy(member, &inner, 4);
    memcpy(member + 4, &id, 4);
    for (int i = 0; i < 10; ++i)
        member[0x1c + i] = (uint8_t)(gene_base + i);
}
static char *read_all(FILE *f) {
    fflush(f);
    long size = ftell(f);
    if (size < 0) size = 0;
    rewind(f);
    char *buf = (char *)malloc((size_t)size + 1);
    size_t got = fread(buf, 1, (size_t)size, f);
    buf[got] = '\0';
    return buf;
}

static void check_synthetic(void) {
    uint8_t tags_buf[512], formats_buf[2048];
    size_t tags_len = build_payload(tags_buf, kTags, 16);
    size_t formats_len = build_payload(formats_buf, kFormats, 29);
    DumpTables tables;
    DumpTables_init(&tables);
    CHECK(dump_tables_parse(
              sl_const_byte_span(tags_buf, tags_len),
              sl_const_byte_span(formats_buf, formats_len), &tables),
          "synthetic tables parse");
    CHECK(tables.tags.strings.size == 16, "16 tags");
    CHECK(tables.formats.strings.size == 29, "29 formats");
    /* Escape decoding: literal \t in resource -> TAB byte. */
    const char *outer = dump_string_table_get(&tables.formats, 24);
    CHECK(outer && strchr(outer, '\t') != NULL &&
              strchr(outer, '\\') == NULL,
          "escapes decoded");
    CHECK_STR(dump_tables_creator_code(&tables), "crtr");
    CHECK_STR(dump_tables_type_code(&tables), "type");

    /* Truncated payload rejected, table left empty. */
    DumpStringTable bad;
    DumpStringTable_init(&bad);
    CHECK(!dump_string_table_parse(
              sl_const_byte_span(formats_buf, formats_len - 3),
              &bad),
          "truncated payload rejected");
    CHECK(bad.strings.size == 0, "bad table empty");
    DumpStringTable_free(&bad);

    /* Formatter: padding, %#s, %%, mismatch rejection. */
    SlString s;
    sl_string_init(&s);
    DumpArg args[3] = {dump_arg_ulong(7), dump_arg_ulong(42),
                       dump_arg_ulong(1234)};
    CHECK(dump_format(&s, "%04lu.%03lu.%03lu", args, 3),
          "timestamp format");
    CHECK_STR(sl_string_cstr(&s), "0007.042.1234");
    sl_string_clear(&s);
    DumpArg one[1] = {dump_arg_string("abc")};
    CHECK(dump_format(&s, "[%#s]%%", one, 1), "hash-s format");
    CHECK_STR(sl_string_cstr(&s), "[abc]%");
    sl_string_clear(&s);
    CHECK(!dump_format(&s, "%f", one, 1), "float rejected");
    CHECK(!dump_format(&s, "%s %s", one, 1), "arg count checked");
    CHECK(dump_format_conversion_count("%s\\t%lu") == -1 ||
              dump_format_conversion_count("%s\t%lu") == 2,
          "conversion count");
    sl_string_free(&s);

    /* Full record rendering through a tmpfile. */
    FILE *tmp = tmpfile();
    CHECK(tmp != NULL, "tmpfile");
    if (!tmp) { DumpTables_free(&tables); return; }
    DumpLog log;
    DumpLog_init(&log);
    log.out = tmp;
    log.on = true;
    log.tables = &tables;
    log.year = 3;
    log.day = 17;
    log.time_of_day = 5;

    uint8_t proto[1012];
    make_proto(proto, "Testspecies", 4, 9, 123456, 78);
    DumpSpeciesFields fields;
    memset(&fields, 0, sizeof fields);
    fields.population = 123456;
    fields.seeds = 78;
    fields.snapshot = 100;
    fields.biomass = 200;
    fields.selected_biomass = 30;
    for (int i = 0; i < 7; ++i) fields.census[i] = (uint8_t)(10 + i);
    fields.weight = 999999;

    CHECK(dump_species_data(&log, proto, DUMP_KIND_ANIMAL, 0,
                            &fields) == 1,
          "DATA written");
    CHECK(dump_species_data(&log, proto, DUMP_KIND_PLANT, 1,
                            &fields) == 1,
          "YEAR written");
    CHECK(dump_species_data(&log, proto, DUMP_KIND_ANIMAL, 2,
                            NULL) == 1,
          "DELE written");
    CHECK(dump_species_data(&log, proto, DUMP_KIND_PLANT, 3,
                            NULL) == 1,
          "CREA written");
    CHECK(dump_species_data(&log, proto, 0, 4, &fields) == 0,
          "bad mode gated");
    CHECK(dump_populate(&log, proto, DUMP_KIND_ANIMAL, false) == 1,
          "POPU written");
    CHECK(dump_populate(&log, proto, DUMP_KIND_ANIMAL, true) == 1,
          "KILL written");
    CHECK(dump_history_event(&log, 0x84, proto, 0x17,
                             "did a thing") == 1,
          "HIST species written");
    CHECK(dump_history_event(&log, 0xff, NULL, 0x2c,
                             "world event") == 1,
          "HIST world written");
    CHECK(dump_log_note(&log, 1, "Wed Dec 13 22:00:00 2026\n") == 1,
          "NOTE written");
    CHECK(dump_species_legend_one(&log, proto, DUMP_KIND_ANIMAL) == 1,
          "LEGN one written");

    uint8_t member[64], partner[64], inner[64];
    make_member(member, true, 4711, 1);
    make_member(partner, false, 4712, 50);
    memset(inner, 0, sizeof inner);
    for (int i = 0; i < 24; ++i) inner[0x1e + i] = (uint8_t)(100 + i);
    /* BORN + following GENE line. */
    CHECK(dump_orgot(&log, proto, member, inner, partner, NULL,
                     2) == 1,
          "BORN+GENE written");
    /* DIED: no gene line follows mode 0. */
    CHECK(dump_orgot(&log, proto, member, inner, partner, NULL,
                     0) == 1,
          "DIED written");
    CHECK(dump_orgot_sex(&log, proto, member, partner, false) == 1,
          "MATE written");
    CHECK(dump_orgot_sex(&log, proto, member, partner, true) == 1,
          "ASEX written");
    /* Plant member (inner null): 10-gene string only. */
    CHECK(dump_orgot_gene(&log, proto, partner, NULL, member) == 1,
          "GENE plant written");

    char *text = read_all(tmp);
    const char *want =
        "DATA\t0003.017.005\t0.04.09.000\t"
        "123456\t78\t100\t200\t30\t10\t11\t12\t13\t14\t15\t16\t999999\n"
        "YEAR\t0003.017.005\t1.04.09.000\t"
        "123456\t78\t100\t200\t30\t10\t11\t12\t13\t14\t15\t16\t999999\n"
        "DELE\t0003.017.005\t0.04.09.000\t\"'Testspecies' deleted.\"\n"
        "CREA\t0003.017.005\t1.04.09.000\t\"'Testspecies' created.\"\n"
        "POPU\t0003.017.005\t0.04.09.000\t123456\n"
        "KILL\t0003.017.005\t0.04.09.000\t123456\n"
        "HIST\t0003.017.005\t0.04.09.000\t23\t"
        "\"'Testspecies' did a thing\"\n"
        "HIST\t0003.017.005\t2.00.00.000\t44\t\"world event\"\n"
        "NOTE\t0003.017.005\tWed Dec 13 22:00:00 2026\t\"started\"\n"
        "LEGN\t0.04.09.000\t\"Testspecies\"\n"
        "BORN\t0003.017.005\t0.04.09.4711\t123456\n"
        "GENE\t0003.017.005\t0.04.09.4711\t1.04.09.4712\t"
        "1\t2\t3\t4\t5\t6\t7\t8\t9\t10"
        "\t100\t101\t102\t103\t104\t105\t106\t107\t108\t109\t110\t111"
        "\t112\t113\t114\t115\t116\t117\t118\t119\t120\t121\t122\t123\n"
        "DIED\t0003.017.005\t0.04.09.4711\t123456\n"
        "MATE\t0003.017.005\t0.04.09.4711\t1.04.09.4712\n"
        "ASEX\t0003.017.005\t0.04.09.4711\t1.04.09.4712\n"
        "GENE\t0003.017.005\t1.04.09.4712\t0.04.09.4711\t"
        "50\t51\t52\t53\t54\t55\t56\t57\t58\t59\n";
    CHECK_STR(text, want);
    free(text);

    /* Option gates: clear DATA + GENE, keep the rest. */
    rewind(tmp);
    log.options = DUMP_OPT_ALL & ~(uint32_t)DUMP_OPT_DATA &
                  ~(uint32_t)DUMP_OPT_GENE;
    CHECK(dump_species_data(&log, proto, 0, 0, &fields) == 0,
          "DATA gate off");
    CHECK(dump_species_data(&log, proto, 0, 1, &fields) == 1,
          "YEAR gate on");
    CHECK(dump_orgot(&log, proto, member, inner, partner, NULL,
                     2) == 1,
          "BORN without GENE");
    text = read_all(tmp);
    CHECK(strstr(text, "GENE\t") == NULL, "no GENE line when gated");
    free(text);

    /* Log off: everything gated. */
    log.on = false;
    log.options = DUMP_OPT_ALL;
    CHECK(dump_species_data(&log, proto, 0, 0, &fields) == 0,
          "log off gates");
    CHECK(dump_log_note(&log, 0, "x") == 0, "log off note gates");

    /* Legend early-stop quirks. */
    log.on = true;
    const uint8_t *zoo[32] = {0};
    const uint8_t *leaf[32] = {0};
    uint8_t proto2[1012], proto3[1012];
    make_proto(proto2, "Second", 5, 1, 1, 1);
    make_proto(proto3, "Plantone", 0, 2, 1, 1);
    zoo[0] = proto;
    zoo[1] = proto2; /* zoo[2] NULL ends animal pass */
    leaf[0] = proto3; /* leaf[1] NULL ends dump */
    rewind(tmp);
    CHECK(dump_species_legend(&log, zoo, leaf) == 3,
          "legend writes 3");
    text = read_all(tmp);
    CHECK_STR(text,
              "LEGN\t0.04.09.000\t\"Testspecies\"\n"
              "LEGN\t0.05.01.000\t\"Second\"\n"
              "LEGN\t1.00.02.000\t\"Plantone\"\n");
    free(text);
    log.options &= ~(uint32_t)DUMP_OPT_LEGN;
    CHECK(dump_species_legend(&log, zoo, leaf) == 0,
          "legend gate off");
    fclose(tmp);

    /* Field extraction from raw proto + census buffers. */
    uint8_t p[1012];
    make_proto(p, "Extract", 2, 3, 111, 222);
    p[0x188 + 4] = 0x34; p[0x188 + 5] = 0x12;   /* yearly snap */
    p[0x2b4 + 4] = 0x78; p[0x2b4 + 5] = 0x56;   /* daily snap */
    p[0x1ec + 4] = 7;                            /* yearly biomass */
    p[0x250 + 4] = 8;                            /* yearly selected */
    uint8_t byte_bufs[7][4];
    const uint8_t *byte_ptrs[7];
    for (int i = 0; i < 7; ++i) {
        memset(byte_bufs[i], 0, 4);
        byte_bufs[i][2] = (uint8_t)(20 + i);
        byte_ptrs[i] = byte_bufs[i];
    }
    uint8_t weight_buf[16] = {0};
    uint32_t weight = 424242;
    memcpy(weight_buf + 8, &weight, 4);
    DumpSpeciesFields got;
    dump_species_fields_from_proto(p, false, 2, byte_ptrs,
                                   weight_buf, &got);
    CHECK(got.population == 111 && got.seeds == 222,
          "extract pop/seeds");
    CHECK(got.snapshot == 0x1234 && got.biomass == 7 &&
              got.selected_biomass == 8,
          "extract yearly words");
    CHECK(got.census[0] == 20 && got.census[6] == 26 &&
              got.weight == 424242,
          "extract census/weight");
    dump_species_fields_from_proto(p, true, 2, NULL, NULL, &got);
    CHECK(got.snapshot == 0x5678 && got.census[0] == 0 &&
              got.weight == 0,
          "extract daily + null buffers");

    DumpTables_free(&tables);
}

/* ---- disc checks (structural only) ------------------------------ */
static uint8_t *read_file(const char *path, size_t *size) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n < 0) { fclose(f); return NULL; }
    uint8_t *buf = (uint8_t *)malloc((size_t)n + 1);
    if (fread(buf, 1, (size_t)n, f) != (size_t)n) {
        free(buf);
        fclose(f);
        return NULL;
    }
    fclose(f);
    buf[n] = '\0'; /* session 13: callers strlen the result */
    *size = (size_t)n;
    return buf;
}
static bool find_wingalf(const uint8_t *dat, size_t dat_size,
                         const uint8_t *ndx, size_t ndx_size,
                         int index, int type,
                         SlConstByteSpan *out) {
    if (ndx_size < 20) return false;
    uint32_t count = (uint32_t)ndx[0] | ((uint32_t)ndx[1] << 8) |
                     ((uint32_t)ndx[2] << 16) |
                     ((uint32_t)ndx[3] << 24);
    for (uint32_t i = 0; i < count; ++i) {
        size_t off = 20 + (size_t)i * 8;
        if (off + 8 > ndx_size) return false;
        uint32_t rec_off = (uint32_t)ndx[off] |
                           ((uint32_t)ndx[off + 1] << 8) |
                           ((uint32_t)ndx[off + 2] << 16) |
                           ((uint32_t)ndx[off + 3] << 24);
        int rec_index = ndx[off + 4] | (ndx[off + 5] << 8);
        int rec_type = ndx[off + 6];
        if (rec_index != index || rec_type != type) continue;
        size_t base = 14 + rec_off;
        if (base + 10 > dat_size) return false;
        size_t size = dat[base + 6] | (dat[base + 7] << 8);
        if (base + 10 + size > dat_size) return false;
        *out = sl_const_byte_span(dat + base + 10, size);
        return true;
    }
    return false;
}

static void check_disc(const char *disc_dir) {
    char path[1024];
    size_t dat_size = 0, ndx_size = 0;
    /* Disc dir may be the disc root or the SIMLIFE dir itself. */
    snprintf(path, sizeof path, "%s/WINGALF.DAT", disc_dir);
    uint8_t *dat = read_file(path, &dat_size);
    if (!dat) {
        snprintf(path, sizeof path, "%s/SIMLIFE/WINGALF.DAT",
                 disc_dir);
        dat = read_file(path, &dat_size);
    }
    snprintf(path, sizeof path, "%s/WINGALF.NDX", disc_dir);
    uint8_t *ndx = read_file(path, &ndx_size);
    if (!ndx) {
        snprintf(path, sizeof path, "%s/SIMLIFE/WINGALF.NDX",
                 disc_dir);
        ndx = read_file(path, &ndx_size);
    }
    CHECK(dat != NULL && ndx != NULL, "disc WINGALF readable");
    if (!dat || !ndx) { free(dat); free(ndx); return; }
    SlConstByteSpan tags_payload, formats_payload;
    CHECK(find_wingalf(dat, dat_size, ndx, ndx_size,
                       DUMP_TAGS_WINGALF_ID, DUMP_WINGALF_TYPE,
                       &tags_payload),
          "tags record present");
    CHECK(find_wingalf(dat, dat_size, ndx, ndx_size,
                       DUMP_FORMATS_WINGALF_ID, DUMP_WINGALF_TYPE,
                       &formats_payload),
          "formats record present");
    DumpTables tables;
    DumpTables_init(&tables);
    CHECK(dump_tables_parse(tags_payload, formats_payload, &tables),
          "real tables parse");
    CHECK(tables.tags.strings.size == 16, "real tag count 16");
    CHECK(tables.formats.strings.size == 29, "real format count 29");
    for (size_t i = 0; i < tables.tags.strings.size; ++i) {
        const char *tag = dump_string_table_get(&tables.tags, i);
        CHECK(tag && strlen(tag) == 4, "tag %zu is 4 chars", i);
    }
    const char *creator = dump_tables_creator_code(&tables);
    const char *type = dump_tables_type_code(&tables);
    CHECK(creator && strlen(creator) == 4, "creator code 4 chars");
    CHECK(type && strlen(type) == 4, "type code 4 chars");
    /* Conversion counts per recovered spec (notes table). */
    static const int kConversions[29] = {
        0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 2, 6, 3, 3, 4,
        4, 5, 4, 4, 4, 13, 13, 1, 1, 4, 10, 24, 5, 3};
    for (size_t i = 0; i < 29; ++i) {
        const char *fmt = dump_string_table_get(&tables.formats, i);
        CHECK(fmt &&
                  dump_format_conversion_count(fmt) ==
                      kConversions[i],
              "format %zu conversion count", i);
        CHECK(fmt && strstr(fmt, "\\t") == NULL &&
                  strstr(fmt, "\\n") == NULL,
              "format %zu escapes decoded", i);
    }
    /* Render one DATA line from the real formats; check shape:
     * 16 tab-separated fields, LF-terminated, id field dotted. */
    FILE *tmp = tmpfile();
    CHECK(tmp != NULL, "disc tmpfile");
    if (tmp) {
        DumpLog log;
        DumpLog_init(&log);
        log.out = tmp;
        log.on = true;
        log.tables = &tables;
        log.year = 1;
        log.day = 2;
        log.time_of_day = 3;
        uint8_t proto[1012];
        make_proto(proto, "Discspecies", 1, 1, 10, 20);
        DumpSpeciesFields fields;
        memset(&fields, 0, sizeof fields);
        fields.population = 10;
        fields.seeds = 20;
        CHECK(dump_species_data(&log, proto, DUMP_KIND_ANIMAL, 0,
                                &fields) == 1,
              "real DATA line written");
        char *text = read_all(tmp);
        size_t tabs = 0;
        for (const char *p = text; *p; ++p)
            if (*p == '\t') ++tabs;
        CHECK(tabs == 15, "DATA line has 15 tabs (got %zu)", tabs);
        CHECK(text[0] && text[strlen(text) - 1] == '\n',
              "DATA line LF-terminated");
        CHECK(strstr(text, "0001.002.003") != NULL,
              "real timestamp shape");
        CHECK(strstr(text, "0.01.01.000") != NULL,
              "real species id shape");
        free(text);
        fclose(tmp);
    }
    DumpTables_free(&tables);
    free(dat);
    free(ndx);
}

/* ---- session 13: daily wiring + lifecycle --------------------- */
typedef struct {
    uint8_t bytes[7][50];
    uint8_t weight[200];
} CensusFixture;
static uint8_t *census_fixture_resolve(void *ctx, uint8_t *proto,
                                       size_t offset) {
    CensusFixture *f = (CensusFixture *)ctx;
    (void)proto;
    static const size_t kYearly[7] = {0x154, 0x158, 0x15c, 0x160,
                                      0x150, 0x148, 0x14c};
    for (int i = 0; i < 7; ++i)
        if (offset == kYearly[i] || offset == kYearly[i] + 0x1c)
            return f->bytes[i];
    if (offset == 0x180 || offset == 0x184) return f->weight;
    return NULL;
}
static uint8_t g_populate_member[64];
static uint8_t *populate_add_one(void *ctx, bool is_animal,
                                 int16_t species, int32_t cell,
                                 int32_t x, int32_t y) {
    (void)ctx; (void)is_animal; (void)species; (void)cell;
    (void)x; (void)y;
    return g_populate_member;
}
static void check_session13_synthetic(void) {
    uint8_t tags_buf[512], formats_buf[2048];
    size_t tags_len = build_payload(tags_buf, kTags, 16);
    size_t formats_len = build_payload(formats_buf, kFormats, 29);
    DumpDataLog dl;
    DumpDataLog_init(&dl);
    CHECK(dump_data_log_load_tables(
              &dl, sl_const_byte_span(tags_buf, tags_len),
              sl_const_byte_span(formats_buf, formats_len)),
          "s13 tables load");
    static const char *const kHist[8] = {
        "hist0", "hist1", "hist2", "hist3",
        "hist4", "hist5", "hist6", "hist7"};
    uint8_t hist_buf[256];
    size_t hist_len = build_payload(hist_buf, kHist, 8);
    CHECK(dump_data_log_load_history_texts(
              &dl, sl_const_byte_span(hist_buf, hist_len)),
          "s13 history load");
    CHECK_STR(dump_data_log_history_text(&dl, 3), "hist2");
    CHECK(dump_data_log_history_text(&dl, 0) == NULL,
          "s13 history event 0 null");

    /* Filename sanitise (_AddFileExt portable form). */
    SlString name;
    sl_string_init(&name);
    CHECK(dump_data_log_sanitise_filename("my log!.txt", ".LOG",
                                          &name),
          "s13 sanitise ok");
    CHECK_STR(sl_string_cstr(&name), "my_log_.LOG");
    CHECK(dump_data_log_sanitise_filename("longfilename", "log",
                                          &name),
          "s13 sanitise truncates");
    CHECK_STR(sl_string_cstr(&name), "longfile.log");
    CHECK(!dump_data_log_sanitise_filename("", ".LOG", &name),
          "s13 sanitise empty rejected");
    /* Session 15: recovered type-5 extension .DTL (DGROUP
     * table entry 5) is the NULL-extension default; dotted
     * long bases are NOT truncated (only the no-dot branch
     * stores name[8] = 0); a leading dot yields just the
     * extension, as _AddFileExt does. */
    CHECK_STR(DUMP_DATA_LOG_EXTENSION, ".DTL");
    CHECK(dump_data_log_sanitise_filename("my log", NULL, &name),
          "s15 sanitise default extension");
    CHECK_STR(sl_string_cstr(&name), "my_log.DTL");
    CHECK(dump_data_log_sanitise_filename("longfilename.txt", NULL,
                                          &name),
          "s15 sanitise dotted long base");
    CHECK_STR(sl_string_cstr(&name), "longfilename.DTL");
    CHECK(dump_data_log_sanitise_filename("longfilename", NULL,
                                          &name),
          "s15 sanitise no-dot truncates");
    CHECK_STR(sl_string_cstr(&name), "longfile.DTL");
    CHECK(dump_data_log_sanitise_filename(".hidden", NULL, &name),
          "s15 sanitise leading dot");
    CHECK_STR(sl_string_cstr(&name), ".DTL");
    CHECK(dump_data_log_sanitise_filename("a/b\\c:d", "", &name),
          "s15 sanitise separators, empty extension");
    CHECK_STR(sl_string_cstr(&name), "a_b\\c:d");
    sl_string_free(&name);
    /* Dialog route with NULL extension creates a .DTL file. */
    remove("s15log.DTL");
    {
        const uint8_t *no_zoo[32] = {0};
        const uint8_t *no_leaf[32] = {0};
        dump_data_log_set_timestamp(&dl, 7, 9, 11);
        CHECK(dump_data_log_open(&dl, "s15log", NULL, DUMP_OPT_ALL,
                                 0, no_zoo, no_leaf,
                                 "Wed Dec 13 22:00:00 2026\n") == 1,
              "s15 dialog open default extension");
        CHECK_STR(sl_string_cstr(&dl.filename), "s15log.DTL");
        CHECK(dump_data_log_close(&dl,
                                  "Wed Dec 13 22:01:00 2026\n") == 1,
              "s15 dialog close");
        remove("s15log.DTL");
    }

    /* Daily integration: DATA/YEAR with correct 24-bit gates. */
    SimState state;
    SimState_init(&state);
    state.gYear = 7;
    state.gDay = 9;
    state.gTimeOfDay = 11;
    SimRng rng;
    SimRng_init(&rng);
    DailyWorldIO io;
    DailyWorldIO_init(&io);
    CHECK(io.data_log_options == (uint32_t)DUMP_OPT_ALL,
          "s13 default options ALL");
    io.state = &state;
    io.rng = &rng;
    uint8_t proto[1012];
    make_proto(proto, "Dailysp", 2, 3, 500, 40);
    proto[0x2b4] = 44;  /* daily snapshot idx 0 */
    proto[0x188] = 55;  /* yearly snapshot idx 0 */
    io.zoo[0] = proto; /* legend pass starts at slot 0 */
    io.zoo[2] = proto;
    CensusFixture census;
    memset(&census, 0, sizeof census);
    for (int i = 0; i < 7; ++i) census.bytes[i][0] = (uint8_t)(30 + i);
    uint32_t weight = 777;
    memcpy(census.weight, &weight, 4);
    io.census_buffer.fn = census_fixture_resolve;
    io.census_buffer.ctx = &census;
    FILE *tmp = tmpfile();
    CHECK(tmp != NULL, "s13 tmpfile");
    if (!tmp) { DumpDataLog_free(&dl); return; }
    io.data_log_on = true;
    io.data_log_file = tmp;
    io.dump_tables = &dl.tables;
    io.dump_history_texts = &dl.history_texts;
    io.history_enabled = true;
    CHECK(daily_data_log_species_data(&io, proto, true, true,
                                      0) == 1,
          "s13 DATA written");
    CHECK(daily_data_log_species_data(&io, proto, true, false,
                                      0) == 1,
          "s13 YEAR written");
    io.data_log_options = DUMP_OPT_YEAR; /* 0x1000 only */
    CHECK(daily_data_log_species_data(&io, proto, true, true,
                                      0) == 0,
          "s13 DATA gate 0x800 blocks");
    CHECK(daily_data_log_species_data(&io, proto, true, false,
                                      0) == 1,
          "s13 YEAR gate 0x1000 passes");
    io.data_log_options = DUMP_OPT_DATA;
    CHECK(daily_data_log_species_data(&io, proto, true, false,
                                      0) == 0,
          "s13 YEAR gate blocks");
    io.data_log_options = DUMP_OPT_ALL;
    /* History (event 3 -> hist2), create/delete/legend,
     * populate-kill helper. */
    CHECK(daily_data_log_history(&io, 2, 0, 3) == 1,
          "s13 HIST written");
    CHECK(daily_data_log_species_created(&io, proto, true) == 1,
          "s13 CREA written");
    CHECK(daily_data_log_species_deleted(&io, proto, true) == 1,
          "s13 DELE written");
    CHECK(daily_data_log_populate(&io, proto, true, true) == 1,
          "s13 KILL written");
    char *text = read_all(tmp);
    CHECK(strstr(text, "DATA\t0007.009.011\t0.02.03.000\t"
                       "500\t40\t44\t") != NULL,
          "s13 DATA line shape");
    CHECK(strstr(text, "YEAR\t0007.009.011\t0.02.03.000\t"
                       "500\t40\t55\t") != NULL,
          "s13 YEAR line shape");
    CHECK(strstr(text, "HIST\t0007.009.011\t0.02.03.000\t3\t"
                       "\"'Dailysp' hist2\"\n") != NULL,
          "s13 HIST line shape");
    CHECK(strstr(text, "CREA\t") != NULL &&
              strstr(text, "LEGN\t0.02.03.000\t\"Dailysp\"\n") != NULL,
          "s13 CREA+LEGN lines");
    CHECK(strstr(text, "DELE\t") != NULL &&
              strstr(text, "KILL\t0007.009.011\t0.02.03.000\t500\n") != NULL,
          "s13 DELE+KILL lines");
    free(text);

    /* No-tables fallback: reconstructed, correct gates. */
    io.dump_tables = NULL;
    rewind(tmp);
    io.data_log_options = DUMP_OPT_YEAR;
    CHECK(daily_data_log_species_data(&io, proto, true, true,
                                      0) == 0,
          "s13 fallback DATA gate");
    CHECK(daily_data_log_species_data(&io, proto, true, false,
                                      0) == 1,
          "s13 fallback YEAR writes");
    text = read_all(tmp);
    CHECK(strstr(text, "reconstructed format") != NULL,
          "s13 fallback labelled");
    free(text);
    io.dump_tables = &dl.tables;
    io.data_log_options = DUMP_OPT_ALL;

    /* populate(): LIVE per orgot + POPU tail. */
    static uint8_t cell_lo[64], pres[64], plant_cell[64],
        animal_cell[64];
    memset(cell_lo, 0, sizeof cell_lo);
    memset(pres, 0, sizeof pres);
    memset(plant_cell, 0, sizeof plant_cell);
    memset(animal_cell, 0, sizeof animal_cell);
    io.cell_lo = cell_lo;
    io.pres = pres;
    io.plant_cell = plant_cell;
    io.animal_cell = animal_cell;
    io.cols = 8;
    io.rows = 8;
    io.num_cells = 64;
    io.add_one.fn = populate_add_one;
    io.add_one.ctx = NULL;
    make_member(g_populate_member, false, 99, 1);
    state.gPopulateGrouping = 10;
    state.gPopulatePlacement = 0x18;
    rewind(tmp);
    CHECK(populate(&io, 2, true, 2) == 2, "s13 populate adds");
    text = read_all(tmp);
    CHECK(strstr(text, "LIVE\t0007.009.011\t1.02.03.099\t500\n") != NULL,
          "s13 LIVE line");
    CHECK(strstr(text, "POPU\t0007.009.011\t0.02.03.000\t500\n") != NULL,
          "s13 POPU line");
    free(text);
    fclose(tmp);

    /* Toggle lifecycle on a real temp file: open (NOTE
     * started+paused+legend), close (NOTE closed), append
     * keeps prior content, recreate truncates. */
    const char *path = "session13_dump_test.log";
    remove(path);
    const uint8_t *zoo[32] = {0};
    const uint8_t *leaf[32] = {0};
    zoo[0] = proto;
    dump_data_log_set_timestamp(&dl, 7, 9, 11);
    CHECK(dump_data_log_open_path(&dl, path, DUMP_OPT_ALL, 0,
                                  zoo, leaf,
                                  "Wed Dec 13 22:00:00 2026\n") == 1,
          "s13 open_path");
    CHECK(dl.menu_on && dl.log.on, "s13 open state");
    CHECK(dump_data_log_close(&dl, "Wed Dec 13 22:01:00 2026\n") == 1,
          "s13 close");
    CHECK(!dl.menu_on && !dl.log.on, "s13 closed state");
    size_t file_size = 0;
    text = (char *)read_file(path, &file_size);
    CHECK(text != NULL, "s13 log file exists");
    CHECK(text && strstr(text, "NOTE\t0007.009.011\t"
                               "Wed Dec 13 22:00:00 2026\t"
                               "\"started\"\n") != NULL,
          "s13 NOTE started");
    CHECK(text && strstr(text, "\"paused\"\n") != NULL,
          "s13 NOTE paused (speed 0)");
    CHECK(text && strstr(text, "LEGN\t") != NULL,
          "s13 legend on open");
    CHECK(text && strstr(text, "\"closed\"\n") != NULL,
          "s13 NOTE closed");
    long first_size = text ? (long)strlen(text) : 0;
    free(text);
    /* Toggle on via the dialog-name route (sanitised name
     * + extension in cwd), then toggle off. */
    remove("s13tog.log");
    CHECK(dump_data_log_toggle(&dl, "s13 tog!", ".log",
                               DUMP_OPT_ALL, 1, zoo, leaf,
                               "Wed Dec 13 22:02:00 2026\n") == 1,
          "s13 toggle on");
    CHECK(dl.menu_on, "s13 toggle on state");
    CHECK(dump_data_log_toggle(&dl, "s13 tog!", ".log",
                               DUMP_OPT_ALL, 1, zoo, leaf,
                               "Wed Dec 13 22:03:00 2026\n") == 0,
          "s13 toggle off");
    remove("s13_tog_.log");
    /* Append: size grows, old content retained. */
    CHECK(dump_data_log_open_path(
              &dl, path, DUMP_OPT_ALL | DUMP_OPT_APPEND, 1,
              zoo, leaf, "Wed Dec 13 22:04:00 2026\n") == 1,
          "s13 append open");
    CHECK(dump_data_log_close(&dl, "Wed Dec 13 22:05:00 2026\n") == 1,
          "s13 append close");
    text = (char *)read_file(path, &file_size);
    CHECK(text && (long)strlen(text) > first_size &&
              strstr(text, "\"in progress\"\n") != NULL,
          "s13 append kept + in-progress note");
    long appended_size = text ? (long)strlen(text) : 0;
    free(text);
    /* Recreate (append bit clear): truncates. */
    CHECK(dump_data_log_open_path(&dl, path,
                                  DUMP_OPT_ALL & ~(uint32_t)DUMP_OPT_APPEND,
                                  0, zoo, leaf,
                                  "Wed Dec 13 22:06:00 2026\n") == 1,
          "s13 recreate open");
    CHECK(dump_data_log_toggle(&dl, path, NULL, DUMP_OPT_ALL, 0,
                               zoo, leaf,
                               "Wed Dec 13 22:07:00 2026\n") == 0,
          "s13 toggle off");
    text = (char *)read_file(path, &file_size);
    CHECK(text && (long)strlen(text) < appended_size &&
              strstr(text, "22:00:00") == NULL,
          "s13 recreate truncated");
    free(text);
    remove(path);
    DumpDataLog_free(&dl);
}

static void check_session13_disc(const char *disc_dir) {
    char path[1024];
    size_t dat_size = 0, ndx_size = 0;
    snprintf(path, sizeof path, "%s/WINGALF.DAT", disc_dir);
    uint8_t *dat = read_file(path, &dat_size);
    if (!dat) {
        snprintf(path, sizeof path, "%s/SIMLIFE/WINGALF.DAT",
                 disc_dir);
        dat = read_file(path, &dat_size);
    }
    snprintf(path, sizeof path, "%s/WINGALF.NDX", disc_dir);
    uint8_t *ndx = read_file(path, &ndx_size);
    if (!ndx) {
        snprintf(path, sizeof path, "%s/SIMLIFE/WINGALF.NDX",
                 disc_dir);
        ndx = read_file(path, &ndx_size);
    }
    CHECK(dat != NULL && ndx != NULL, "s13 disc WINGALF");
    if (!dat || !ndx) { free(dat); free(ndx); return; }
    SlConstByteSpan tags_payload = {NULL, 0};
    SlConstByteSpan formats_payload = {NULL, 0};
    SlConstByteSpan hist_payload = {NULL, 0};
    CHECK(find_wingalf(dat, dat_size, ndx, ndx_size,
                       DUMP_TAGS_WINGALF_ID, DUMP_WINGALF_TYPE,
                       &tags_payload) &&
              find_wingalf(dat, dat_size, ndx, ndx_size,
                           DUMP_FORMATS_WINGALF_ID,
                           DUMP_WINGALF_TYPE, &formats_payload) &&
              find_wingalf(dat, dat_size, ndx, ndx_size,
                           DUMP_HISTORY_WINGALF_ID,
                           DUMP_WINGALF_TYPE, &hist_payload),
          "s13 disc payloads 2501/2502/1000");
    DumpDataLog dl;
    DumpDataLog_init(&dl);
    CHECK(dump_data_log_load_tables(&dl, tags_payload,
                                    formats_payload),
          "s13 disc tables load");
    CHECK(dump_data_log_load_history_texts(&dl, hist_payload),
          "s13 disc history load");
    CHECK(dl.history_texts.strings.size > 0x44,
          "s13 disc history count %zu",
          dl.history_texts.strings.size);
    /* Daily DATA/YEAR + HIST from real tables: shape only,
     * no original text stored or printed. */
    SimState state;
    SimState_init(&state);
    state.gYear = 1;
    state.gDay = 2;
    state.gTimeOfDay = 3;
    DailyWorldIO io;
    DailyWorldIO_init(&io);
    io.state = &state;
    uint8_t proto[1012];
    make_proto(proto, "Discsp", 1, 1, 10, 20);
    io.zoo[1] = proto;
    FILE *tmp = tmpfile();
    CHECK(tmp != NULL, "s13 disc tmpfile");
    if (tmp) {
        io.data_log_on = true;
        io.data_log_file = tmp;
        io.dump_tables = &dl.tables;
        io.dump_history_texts = &dl.history_texts;
        CHECK(daily_data_log_species_data(&io, proto, true,
                                          true, 0) == 1,
              "s13 disc DATA");
        CHECK(daily_data_log_species_data(&io, proto, true,
                                          false, 0) == 1,
              "s13 disc YEAR");
        CHECK(daily_data_log_history(&io, 0xff, 0xff, 3) == 1,
              "s13 disc HIST");
        char *text = read_all(tmp);
        size_t tabs = 0, lines = 0;
        for (const char *p = text; *p; ++p) {
            if (*p == '\t') ++tabs;
            if (*p == '\n') ++lines;
        }
        CHECK(lines == 3, "s13 disc 3 lines (%zu)", lines);
        CHECK(tabs == 15 + 15 + 4, "s13 disc tab shape (%zu)",
              tabs);
        CHECK(strstr(text, "0001.002.003") != NULL,
              "s13 disc timestamp shape");
        free(text);
        fclose(tmp);
    }
    DumpDataLog_free(&dl);
    free(dat);
    free(ndx);
}


int main(int argc, char **argv) {
    check_synthetic();
    check_session13_synthetic();
    if (argc > 1) {
        check_disc(argv[1]);
        check_session13_disc(argv[1]);
    }
    printf("session12_dump_test: %d checks, %d failures\n",
           g_checks, g_failures);
    return g_failures ? 1 : 0;
}
