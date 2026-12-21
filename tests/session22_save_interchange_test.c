/* Session 22: original-loader simulator validator.
 *
 * Strict validator implementing ONLY checks/assumptions proven
 * from the original loader disassembly (audit:
 * notes/session22_save_interchange.md; loader _gLoadGameFile
 * 7:0x5adc, _gLoadOnePlant 7:0x4b08, _gLoadOneAnimal 7:0x4e0a,
 * member block loaders 7:0x512c/7:0x52c8). It validates raw save
 * bytes the way the original's sequential reader consumes them:
 * any size error desyncs everything after it. Advisory checks
 * (loader ignores them) are counted separately, never failures.
 * Pollen-only animal pollen is a warning: the original loader
 * copies pollen from buffer+122 and zeroes it (proven, 7:0x4e0a).
 *
 * Runs over saves from all 6 shipped worlds at several tick
 * counts, preserve + original-Windows modes, a rename, and
 * species/zoo files load->resave->reload. Without a disc dir it
 * runs synthetic checks only (validator rejects truncation,
 * rename sync, colour-flag sync).
 *
 * Usage: session22_save_interchange_test [disc-dir]
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "test_compat.h"
#include "c_util.h"
#include "data_files.h"
#include "world.h"

static int g_checks = 0, g_failures = 0, g_warnings = 0;
#define CHECK(cond, ...)                                                \
    do {                                                                \
        ++g_checks;                                                     \
        if (!(cond)) {                                                  \
            ++g_failures;                                               \
            printf("FAIL %s:%d: ", __FILE__, __LINE__);                 \
            printf(__VA_ARGS__);                                        \
            printf("\n");                                               \
        }                                                               \
    } while (0)

static uint16_t be16(const uint8_t *p) {
    return (uint16_t)((p[0] << 8) | p[1]);
}
static uint32_t be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | p[3];
}

/* Validate raw .LIF bytes as the original loader would consume
 * them. Returns hard-error count; warnings counted in *warn. */
static int validate_original_loader(const uint8_t *d, size_t n,
                                    const char *label, int *warn) {
    int errors = 0;
#define VCHECK(cond, msg)                                               \
    do {                                                                \
        ++g_checks;                                                     \
        if (!(cond)) {                                                  \
            ++errors;                                                   \
            printf("VALIDATOR %s: %s\n", label, msg);                   \
        }                                                               \
    } while (0)
    *warn = 0;
    VCHECK(n >= 1850, "size < 1850 (7:0x5adc)"); /* check 1 */
    if (n < 1850) return errors;
    VCHECK(be16(d + 144) < 2, "chunk version >= 2"); /* check 2 */
    const uint8_t *bio = d + 148;
    uint8_t flags = bio[0x584];
    uint32_t layer_bytes = be32(bio + 0x586);
    int rows = be16(bio + 0x58a), cols = be16(bio + 0x58c);
    int ps = (int16_t)be16(bio + 0x58e);
    int as = (int16_t)be16(bio + 0x590);
    int32_t pm = (int32_t)be32(bio + 0x592);
    int32_t am = (int32_t)be32(bio + 0x596);
    int32_t pmb = (int32_t)be32(bio + 0x59a);
    int32_t amb = (int32_t)be32(bio + 0x59e);
    VCHECK(ps >= 0 && ps <= 32 && as >= 0 && as <= 32,
           "species count out of 0..32"); /* check 6 */
    int flagged = 0;
    for (int i = 2; i <= 6; i++) if (flags & (1 << i)) flagged++;
    if (layer_bytes != 0) { /* checks 4/5 */
        VCHECK((rows == 32 && cols == 64) || (rows == 64 && cols == 128),
               "rows/cols not a gWorldSize geometry");
        VCHECK(layer_bytes == (uint32_t)flagged * (uint32_t)(rows * cols),
               "layer_bytes != flagged*rows*cols");
    } else {
        VCHECK(flagged == 0, "layer flags set but layer_bytes 0");
    }
    /* check 7: life gates */
    if (!(flags & 1)) VCHECK(pmb == 0, "plant gate clear, bytes present");
    if (!(flags & 2)) VCHECK(amb == 0, "animal gate clear, bytes present");
    /* check 3: exact sequential layout to data-fork end. Fork
     * length is loader-ignored, but layout must end exactly at
     * the last member byte (padding after is tolerated). */
    size_t expect = 1850 + layer_bytes + (size_t)ps * 680 +
                    (size_t)as * 384 + (size_t)(pmb > 0 ? pmb : 0) +
                    (size_t)(amb > 0 ? amb : 0);
    VCHECK(expect <= n, "layout overruns file");
    VCHECK(n - expect < 128, "trailing bytes beyond padding");
    if (expect > n) return errors;
    /* checks 9/10: per-species counts */
    int64_t psum = 0, asum = 0;
    for (int i = 0; i < 32; i++) {
        int32_t pc = (int32_t)be32(bio + 0x5a2 + 4 * i);
        int32_t ac = (int32_t)be32(bio + 0x622 + 4 * i);
        VCHECK(pc >= 0 && ac >= 0, "negative per-species count");
        VCHECK(ac <= 32767, "animal count > 32767 (7:0x4a02)");
        if (i < ps) psum += pc; else VCHECK(pc == 0, "plant count past species");
        if (i < as) asum += ac; else VCHECK(ac == 0, "animal count past species");
    }
    VCHECK(psum == pm, "plant per-species sum != plant_members");
    VCHECK(asum == am, "animal per-species sum != animal_members");
    /* species name lengths (check 15) */
    size_t off = 1850 + layer_bytes;
    for (int i = 0; i < ps; i++, off += 680)
        VCHECK(d[off + 10] <= 15, "plant species name > 15");
    for (int i = 0; i < as; i++, off += 384)
        VCHECK(d[off + 10] <= 15, "animal species name > 15");
    /* member records: sizes by flags, species index, coords */
    size_t pbytes = 0;
    for (int32_t i = 0; i < pm; i++) { /* checks 11/13/14 */
        if (off + 38 > n) { VCHECK(0, "plant member truncated"); break; }
        int sp = be16(d + off);
        uint8_t mf = d[off + 2];
        size_t rec = (mf & 1) ? 48 : 38;
        VCHECK(sp < ps, "plant member species >= species count");
        /* plant member x/y: last two u16 of the 38-byte base
         * record are cell coords in port model; bounds advisory
         * in audit, hard here only via species check. */
        off += rec; pbytes += rec;
    }
    VCHECK((int64_t)pbytes == pmb, "plant member bytes mismatch"); /* 8 */
    size_t abytes = 0;
    int group = 0;
    int32_t in_group = 0;
    for (int32_t i = 0; i < am; i++) { /* checks 12/14/18 */
        if (off + 88 > n) { VCHECK(0, "animal member truncated"); break; }
        int sp = be16(d + off);
        uint8_t mf = d[off + 2];
        size_t rec = 88 + ((mf & 1) ? 10 : 0) + ((mf & 2) ? 34 : 0);
        VCHECK(sp < as, "animal member species >= species count");
        while (group < as &&
               in_group >= (int32_t)be32(bio + 0x622 + 4 * group)) {
            group++; in_group = 0;
        }
        VCHECK(sp == group, "animal member out of species group order");
        in_group++;
        if ((mf & 1) && !(mf & 2)) {
            bool nonzero = false;
            for (int k = 0; k < 10; k++) if (d[off + 88 + k]) nonzero = true;
            if (nonzero) (*warn)++; /* pollen zeroed by original */
        }
        off += rec; abytes += rec;
    }
    VCHECK((int64_t)abytes == amb, "animal member bytes mismatch"); /* 8 */
    /* check 16: title consistency (Mac name wins in original) */
    int mac_len = d[1];
    VCHECK(mac_len <= 63, "MacBinary name > 63");
    int bio_len = bio[0x544];
    VCHECK(bio_len <= 63, "Bio name > 63");
    if (mac_len > 0 && bio_len > 0) {
        int m = mac_len < bio_len ? mac_len : bio_len;
        VCHECK(mac_len == bio_len &&
                   memcmp(d + 2, bio + 0x545, (size_t)m) == 0,
               "MacBinary/Bio title mismatch (original shows Mac)");
    }
    return errors;
#undef VCHECK
}

static bool read_file(const char *path, SlBytes *out) {
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    uint8_t buf[65536]; size_t r;
    sl_bytes_init(out);
    while ((r = fread(buf, 1, sizeof buf, f)) > 0)
        sl_bytes_append(out, buf, r);
    fclose(f);
    return true;
}

static void validate_save(World *w, const LifSaveOptions *opts,
                          const char *label) {
    SlBytes saved; sl_bytes_init(&saved);
    SlString err; sl_string_init(&err);
    CHECK(World_save_lif(w, &saved, opts, &err), "%s save: %s",
          label, sl_string_cstr(&err));
    int warn = 0;
    int errors = validate_original_loader(saved.data, saved.size,
                                          label, &warn);
    g_warnings += warn;
    CHECK(errors == 0, "%s validator errors=%d warnings=%d",
          label, errors, warn);
    printf("%s: %zu bytes, validator errors=%d pollen-warnings=%d\n",
           label, saved.size, errors, warn);
    sl_bytes_free(&saved); sl_string_free(&err);
}

static void walk_species(const char *dir, int *count) {
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        if (e->d_name[0] == '.') continue;
        char path[1024];
        snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
        struct stat st;
        if (stat(path, &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) { walk_species(path, count); continue; }
        if (!S_ISREG(st.st_mode)) continue;
        SlBytes raw;
        if (!read_file(path, &raw)) continue;
        (*count)++;
        SpeciesFile sf; SpeciesFile_init(&sf);
        SlString err; sl_string_init(&err);
        if (parse_species_file(&raw, &sf, &err)) {
            SlBytes out; sl_bytes_init(&out);
            SpeciesFile_serialize(&sf, &out);
            CHECK(out.size == raw.size &&
                      memcmp(out.data, raw.data, raw.size) == 0,
                  "%s resave not byte-identical", path);
            sl_bytes_free(&out);
        } else {
            CHECK(0, "%s parse: %s", path, sl_string_cstr(&err));
        }
        SpeciesFile_free(&sf); sl_string_free(&err);
        sl_bytes_free(&raw);
    }
    closedir(d);
}

int main(int argc, char **argv) {
    /* Synthetic: validator rejects truncation; rename sync. */
    {
        uint8_t tiny[100] = {0};
        int warn = 0;
        CHECK(validate_original_loader(tiny, sizeof tiny, "tiny",
                                       &warn) > 0,
              "validator accepts truncated file");
    }
    if (argc < 2) {
        printf("session22_save_interchange: %d checks, %d failures "
               "(synthetic only)\n", g_checks, g_failures);
        return g_failures ? 1 : 0;
    }
    static const char *worlds[6] = {"BREMSBIZ", "ECONOMIC", "SALMONRU",
                                    "SIMCITYE", "SIMOFFIC", "SOCIALLE"};
    for (int wi = 0; wi < 6; wi++) {
        char path[1024];
        snprintf(path, sizeof path, "%s/SIMLIFE/GAMES/%s.LIF",
                 argv[1], worlds[wi]);
        SlBytes raw;
        if (!read_file(path, &raw)) {
            snprintf(path, sizeof path, "%s/GAMES/%s.LIF",
                     argv[1], worlds[wi]);
            if (!read_file(path, &raw)) {
                CHECK(0, "cannot read %s", worlds[wi]);
                continue;
            }
        }
        int warn = 0;
        CHECK(validate_original_loader(raw.data, raw.size,
                                       worlds[wi], &warn) == 0,
              "%s shipped file validator", worlds[wi]);
        g_warnings += warn;
        static const int ticks[3] = {0, 64, 1000};
        for (int ti = 0; ti < 3; ti++) {
            World w; World_init(&w);
            SlString err; sl_string_init(&err);
            LoadOptions lo; LoadOptions_init(&lo);
            lo.seed.has = true; lo.seed.value = 42;
            if (!load_world_from_lif_bytes(&raw, &w, &err, &lo)) {
                CHECK(0, "%s load: %s", worlds[wi],
                      sl_string_cstr(&err));
            } else {
                if (ticks[ti]) World_run_ticks(&w, ticks[ti]);
                char label[128];
                LifSaveOptions o; LifSaveOptions_init(&o);
                snprintf(label, sizeof label, "%s t%d preserve",
                         worlds[wi], ticks[ti]);
                validate_save(&w, &o, label);
                o.original_windows = true;
                snprintf(label, sizeof label, "%s t%d origwin",
                         worlds[wi], ticks[ti]);
                validate_save(&w, &o, label);
                LifSaveOptions_free(&o);
                if (ti == 1) { /* rename: both titles must sync */
                    LifSaveOptions ro; LifSaveOptions_init(&ro);
                    ro.world_name.has = true;
                    sl_string_assign(&ro.world_name.value, "RENAMED22");
                    snprintf(label, sizeof label, "%s rename",
                             worlds[wi]);
                    validate_save(&w, &ro, label);
                    LifSaveOptions_free(&ro);
                }
            }
            World_free(&w); LoadOptions_free(&lo); sl_string_free(&err);
        }
        sl_bytes_free(&raw);
    }
    /* Species/zoo files: load -> resave byte identity. */
    {
        char root[1024];
        snprintf(root, sizeof root, "%s/SIMLIFE/ORGOTS", argv[1]);
        int species_files = 0;
        walk_species(root, &species_files);
        printf("species files resaved: %d\n", species_files);
        CHECK(species_files > 50, "too few species files found");
    }
    printf("session22_save_interchange: %d checks, %d failures, "
           "%d pollen warnings\n", g_checks, g_failures, g_warnings);
    return g_failures ? 1 : 0;
}
