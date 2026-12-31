/* ISO9660 disc-image reader: see iso9660.h.
 *
 * Session 19 bughunt 4 hardened the mount path against
 * crafted images (notes/session19_bughunt4.md): directory
 * walks are budgeted in total bytes/records/entry-path bytes
 * (a 13 MB sparse image with aliased directory extents
 * previously took >10 s and nested 16 MiB directories held
 * ~273 MB), duplicate directory records are not re-walked,
 * entry de-duplication/lookup is hashed (was O(n^2)), cue
 * INDEX times are range-checked without signed overflow,
 * and non-regular files (FIFOs/devices) are refused instead
 * of blocking in fopen. */
#include "c_util.h"

#define ISO_SECTOR_DATA 2048u
#define ISO_MAX_ENTRIES 100000u
#define ISO_MAX_DEPTH 16
#define ISO_MAX_DIR_BYTES (16u * 1024u * 1024u)
#define ISO_MAX_FILE_BYTES ((size_t)64 * 1024 * 1024)
/* Whole-mount budgets.  The shipped disc has 183 entries in
 * ~36 KiB of directory data; these caps are orders of
 * magnitude above that while keeping a crafted image's
 * mount time/memory bounded regardless of extent aliasing. */
#define ISO_MAX_DIR_TOTAL_BYTES ((uint64_t)64 * 1024 * 1024)
#define ISO_MAX_RECORDS ((size_t)262144)
#define ISO_MAX_PATH_BYTES ((size_t)16 * 1024 * 1024)

typedef struct {
    SlString path; /* "/SIMLIFE/GAMES/BREMSBIZ.LIF", root "/" */
    bool is_dir;
    bool unsupported; /* multi-extent / interleaved */
    uint32_t extent;  /* LBA of first sector */
    uint32_t size;
    SlBytes fat_data; /* floppy files: content held in memory */
    bool has_fat_data;
} IsoEntry;

typedef struct {
    FILE *file;
    uint32_t sector_size;
    uint32_t data_offset; /* user data within a raw sector */
    uint32_t track_start; /* INDEX 01 sector within the .bin */
    uint64_t file_size;
    IsoEntry *entries;
    size_t entry_count, entry_cap;
    size_t *hash_slots; /* entry index + 1, 0 = empty */
    size_t hash_cap;    /* power of two, 0 = none yet */
    uint64_t dir_bytes_used;
    size_t records_used;
    size_t path_bytes_used;
} IsoImage;

static IsoImage g_iso;

static bool iso_fail(SlString *error, const char *msg) {
    if (error) sl_string_assign(error, msg);
    return false;
}
static bool iso_fail2(SlString *error, const char *a, const char *b) {
    if (error) {
        sl_string_assign(error, a);
        sl_string_append(error, b);
    }
    return false;
}
/* "what: path: <strerror>" -- permission denied, vanished
 * file and truncated image must not read identically. */
static bool iso_fail_errno(SlString *error, const char *what,
                           const char *path, int err) {
    if (error) {
        sl_string_assign(error, what);
        sl_string_append(error, path);
        if (err != 0) {
            sl_string_append(error, ": ");
            sl_string_append(error, strerror(err));
        }
    }
    return false;
}


/* ---- SZDD (Microsoft compress.exe LZSS, mode 'A') -------------
 * Header 14 bytes: "SZDD" 88 F0 27 33, mode 'A', 00,
 * uncompressed size LE32 at +10. Stream: flag bytes LSB-first;
 * bit=1 literal, bit=0 match (offset 12 bits, length low
 * nibble + 3). Ring 4096 init 0x20, write pos 0xFF0. Verified
 * byte-identical on 134/135 payloads of the 1997-08-19
 * installer disc vs the supplied 1997-10-14 disc. */
bool sl_szdd_has_magic(const uint8_t *data, size_t size) {
    static const uint8_t magic[8] = {'S','Z','D','D',
                                     0x88,0xF0,0x27,0x33};
    return data && size >= 8 && memcmp(data, magic, 8) == 0;
}
bool sl_szdd_is_compressed(const uint8_t *data, size_t size) {
    /* Header: magic, mode 'A', a zero byte, LE32 size.  A
     * nonzero byte 9 is not a compress.exe header. */
    return sl_szdd_has_magic(data, size) && size >= 14 &&
           data[8] == 'A' && data[9] == 0;
}
bool sl_szdd_decompress(const uint8_t *data, size_t size,
                        SlBytes *out) {
    sl_bytes_clear(out);
    if (!sl_szdd_is_compressed(data, size)) return false;
    uint32_t usize = (uint32_t)data[10] | ((uint32_t)data[11] << 8) |
                     ((uint32_t)data[12] << 16) |
                     ((uint32_t)data[13] << 24);
    if (usize > ISO_MAX_FILE_BYTES) return false;
    /* Reject impossible claims before allocating: the densest
     * legal stream is a flag byte plus eight 18-byte matches
     * (17 bytes in, 144 out), so output beyond ~9x the input
     * cannot be produced.  A 14-byte header claiming 64 MiB
     * previously allocated (and zeroed) 64 MiB before failing. */
    if ((uint64_t)usize > (uint64_t)(size - 14) * 9u + 144u)
        return false;
    uint8_t ring[4096];
    memset(ring, 0x20, sizeof ring);
    size_t rpos = 0xFF0, i = 14;
    sl_bytes_resize(out, usize);
    size_t produced = 0;
    while (produced < usize) {
        if (i >= size) { sl_bytes_clear(out); return false; }
        uint8_t flags = data[i++];
        for (int bit = 0; bit < 8 && produced < usize; bit++) {
            if (flags & (1u << bit)) {
                if (i >= size) { sl_bytes_clear(out); return false; }
                uint8_t b = data[i++];
                out->data[produced++] = b;
                ring[rpos] = b;
                rpos = (rpos + 1) & 0xFFF;
            } else {
                if (i + 2 > size) { sl_bytes_clear(out); return false; }
                size_t off = (size_t)(data[i] | ((data[i + 1] & 0xF0) << 4));
                size_t len = (data[i + 1] & 0x0F) + 3;
                i += 2;
                if (len > usize - produced) {
                    sl_bytes_clear(out);
                    return false;
                }
                for (size_t j = 0; j < len; j++) {
                    uint8_t b = ring[(off + j) & 0xFFF];
                    out->data[produced++] = b;
                    ring[rpos] = b;
                    rpos = (rpos + 1) & 0xFFF;
                }
            }
        }
    }
    return true;
}

bool sl_iso_is_virtual(const char *path) {
    return path != NULL &&
           strncmp(path, SL_ISO_PREFIX, strlen(SL_ISO_PREFIX)) == 0;
}

static bool has_ext_ci(const char *path, const char *ext) {
    size_t n = strlen(path), e = strlen(ext);
    return n > e && sl_ascii_ieq(path + n - e, ext);
}

bool sl_iso_path_is_image(const char *path) {
    return path != NULL && (has_ext_ci(path, ".iso") ||
                            has_ext_ci(path, ".bin") ||
                            has_ext_ci(path, ".cue"));
}

static uint32_t le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/* Read exactly n bytes at absolute offset, bypassing stdio
 * buffering: with fread, truncating the image file after
 * mounting was masked by the FILE buffer for recently read
 * sectors, so a vanished tail still "read" successfully
 * (session 23 item 7).  pread/_read go to the OS each time,
 * so a truncated or replaced image fails cleanly. */
static bool read_at(uint64_t offset, void *buf, size_t n) {
    uint8_t *p = (uint8_t *)buf;
    if (offset > g_iso.file_size || n > g_iso.file_size - offset)
        return false;
    while (n > 0) {
#ifdef _WIN32
        int fd = _fileno(g_iso.file);
        int got;
        if (_lseeki64(fd, (int64_t)offset, SEEK_SET) < 0)
            return false;
        got = _read(fd, p, (unsigned)(n > 0x7fffffffu
                                          ? 0x7fffffffu
                                          : n));
        if (got <= 0) return false;
        p += got;
        offset += (uint64_t)got;
        n -= (size_t)got;
#else
        ssize_t got = pread(fileno(g_iso.file), p, n,
                            (off_t)offset);
        if (got < 0 && errno == EINTR) continue;
        if (got <= 0) return false;
        p += got;
        offset += (uint64_t)got;
        n -= (size_t)got;
#endif
    }
    return true;
}

/* Read the 2048 user-data bytes of ISO sector lba. */
static bool read_sector(uint32_t lba, uint8_t out[ISO_SECTOR_DATA]) {
    uint64_t offset =
        ((uint64_t)g_iso.track_start + lba) * g_iso.sector_size +
        g_iso.data_offset;
    return read_at(offset, out, ISO_SECTOR_DATA);
}

static bool pvd_ok(void) {
    uint8_t pvd[ISO_SECTOR_DATA];
    return read_sector(16, pvd) && pvd[0] == 1 &&
           memcmp(pvd + 1, "CD001", 5) == 0 && pvd[6] == 1;
}

static void image_dispose(IsoImage *img) {
    for (size_t i = 0; i < img->entry_count; ++i) {
        sl_string_free(&img->entries[i].path);
        sl_bytes_free(&img->entries[i].fat_data);
    }
    free(img->entries);
    free(img->hash_slots);
    if (img->file) fclose(img->file);
    memset(img, 0, sizeof *img);
}

void sl_iso_unmount(void) { image_dispose(&g_iso); }

/* Mount transaction (session 23 item 7): a failed mount of a
 * truncated/corrupt image must not destroy a previously
 * mounted, working image.  mount_begin sets the current
 * mount aside; mount_finish disposes it on success, or
 * disposes the failed attempt and restores it on failure. */
static void mount_begin(IsoImage *saved) {
    *saved = g_iso;
    memset(&g_iso, 0, sizeof g_iso);
}
static bool mount_finish(IsoImage *saved, bool ok) {
    if (ok) {
        image_dispose(saved);
    } else {
        image_dispose(&g_iso);
        g_iso = *saved;
        memset(saved, 0, sizeof *saved);
    }
    return ok;
}

bool sl_iso_mounted(void) {
    return g_iso.file != NULL || g_iso.entry_count > 0;
}

/* Case-insensitive FNV-1a over an entry path. */
static size_t hash_path(const char *path) {
    size_t h = (size_t)1469598103934665603ull;
    for (const unsigned char *p = (const unsigned char *)path; *p;
         ++p) {
        unsigned char c = *p;
        if (c >= 'A' && c <= 'Z') c = (unsigned char)(c + 32);
        h ^= c;
        h *= (size_t)1099511628211ull;
    }
    return h;
}

/* Index of the entry with this path, or entry_count. */
static size_t entry_find(const char *path) {
    size_t mask, i;
    if (g_iso.hash_cap == 0) return g_iso.entry_count;
    mask = g_iso.hash_cap - 1;
    i = hash_path(path) & mask;
    while (g_iso.hash_slots[i] != 0) {
        size_t idx = g_iso.hash_slots[i] - 1;
        if (sl_ascii_ieq(sl_string_cstr(&g_iso.entries[idx].path),
                         path))
            return idx;
        i = (i + 1) & mask;
    }
    return g_iso.entry_count;
}

static void hash_grow(void) {
    size_t nc = g_iso.hash_cap ? g_iso.hash_cap * 2 : 512;
    size_t *slots = (size_t *)sl_calloc(nc, sizeof *slots);
    size_t mask = nc - 1;
    for (size_t e = 0; e < g_iso.entry_count; ++e) {
        size_t i = hash_path(
                       sl_string_cstr(&g_iso.entries[e].path)) &
                   mask;
        while (slots[i] != 0) i = (i + 1) & mask;
        slots[i] = e + 1;
    }
    free(g_iso.hash_slots);
    g_iso.hash_slots = slots;
    g_iso.hash_cap = nc;
}

/* Add an entry: 1 = added, 0 = duplicate (first kept),
 * -1 = entry/path budget exceeded. */
static int entry_add(const char *path, bool is_dir,
                     bool unsupported, uint32_t extent,
                     uint32_t size) {
    IsoEntry *e;
    size_t len = strlen(path);
    if (entry_find(path) != g_iso.entry_count) return 0;
    if (g_iso.entry_count >= ISO_MAX_ENTRIES ||
        len > ISO_MAX_PATH_BYTES - g_iso.path_bytes_used)
        return -1;
    if ((g_iso.entry_count + 1) * 10 > g_iso.hash_cap * 7)
        hash_grow();
    if (g_iso.entry_count == g_iso.entry_cap) {
        size_t nc = g_iso.entry_cap ? g_iso.entry_cap * 2 : 256;
        g_iso.entries =
            (IsoEntry *)sl_realloc(g_iso.entries, nc * sizeof *e);
        g_iso.entry_cap = nc;
    }
    e = &g_iso.entries[g_iso.entry_count];
    sl_string_init(&e->path);
    sl_string_assign(&e->path, path);
    e->is_dir = is_dir;
    e->unsupported = unsupported;
    e->extent = extent;
    e->size = size;
    sl_bytes_init(&e->fat_data);
    e->has_fat_data = false;
    {
        size_t mask = g_iso.hash_cap - 1;
        size_t i = hash_path(path) & mask;
        while (g_iso.hash_slots[i] != 0) i = (i + 1) & mask;
        g_iso.hash_slots[i] = g_iso.entry_count + 1;
    }
    ++g_iso.entry_count;
    g_iso.path_bytes_used += len + 1;
    return 1;
}

/* Read extent [lba, lba+ceil(size/2048)) truncated to size. */
static bool read_extent(uint32_t lba, uint32_t size, SlBytes *out) {
    uint32_t done = 0;
    sl_bytes_clear(out);
    if (size > ISO_MAX_FILE_BYTES) return false;
    while (done < size) {
        uint8_t sector[ISO_SECTOR_DATA];
        uint32_t chunk = size - done;
        if (chunk > ISO_SECTOR_DATA) chunk = ISO_SECTOR_DATA;
        if (!read_sector(lba + done / ISO_SECTOR_DATA, sector)) {
            sl_bytes_clear(out);
            return false;
        }
        sl_bytes_append(out, sector, chunk);
        done += chunk;
    }
    return true;
}

typedef struct {
    SlString path;
    uint32_t extent;
    uint32_t size;
} SubDir;

static bool walk_dir(const char *dir_path, uint32_t extent,
                     uint32_t size, int depth, SlString *error) {
    SlBytes data;
    SubDir *subs = NULL;
    size_t sub_count = 0, sub_cap = 0;
    size_t pos = 0;
    bool ok = true;
    if (depth > ISO_MAX_DEPTH)
        return iso_fail(error, "ISO9660 directories nested too deep");
    if (size > ISO_MAX_DIR_BYTES)
        return iso_fail(error, "ISO9660 directory too large");
    if (size > ISO_MAX_DIR_TOTAL_BYTES - g_iso.dir_bytes_used)
        return iso_fail(error,
                        "ISO9660 directory data budget exceeded "
                        "(aliased/cyclic directory extents?)");
    g_iso.dir_bytes_used += size;
    sl_bytes_init(&data);
    if (!read_extent(extent, size, &data)) {
        sl_bytes_free(&data);
        return iso_fail(error, "ISO9660 directory extent unreadable");
    }
    while (pos < data.size && ok) {
        uint8_t rec_len = data.data[pos];
        const uint8_t *rec;
        uint32_t fextent, fsize;
        uint8_t flags, name_len;
        char name[256];
        size_t nlen;
        SlString child;
        bool bad_name = false;
        if (rec_len == 0) { /* pad to sector boundary */
            pos = (pos / ISO_SECTOR_DATA + 1) * ISO_SECTOR_DATA;
            continue;
        }
        if (++g_iso.records_used > ISO_MAX_RECORDS) {
            ok = iso_fail(error,
                          "too many directory records in ISO image");
            break;
        }
        /* Records never cross a sector boundary (ISO9660
         * 9.3); a record claiming to is malformed, not a
         * record continuing into the next sector. */
        if (rec_len < 34 || pos + rec_len > data.size ||
            (pos % ISO_SECTOR_DATA) + rec_len > ISO_SECTOR_DATA) {
            ok = iso_fail(error, "malformed ISO9660 directory record");
            break;
        }
        rec = data.data + pos;
        name_len = rec[32];
        if (33u + name_len > rec_len) {
            ok = iso_fail(error, "malformed ISO9660 file name");
            break;
        }
        pos += rec_len;
        if (name_len == 1 && (rec[33] == 0 || rec[33] == 1))
            continue; /* "." / ".." */
        fextent = le32(rec + 2);
        fsize = le32(rec + 10);
        flags = rec[25];
        nlen = name_len;
        if (nlen >= sizeof name) nlen = sizeof name - 1;
        memcpy(name, rec + 33, nlen);
        name[nlen] = '\0';
        /* Control bytes (incl. an embedded NUL, which would
         * silently truncate the name into a collision with a
         * different file) make the record unusable; skip it
         * rather than mounting a misnamed entry. */
        for (size_t k = 0; k < nlen; ++k) {
            unsigned char c = (unsigned char)name[k];
            if (c < 0x20 || c == 0x7f) bad_name = true;
        }
        if (bad_name) continue;
        /* Strip a ";version" suffix (digits only), then a
         * trailing dot: "FILE.;1" is the no-extension form
         * and must be findable as "FILE". */
        {
            char *semi = strchr(name, ';');
            if (semi && semi[1] != '\0') {
                bool digits = true;
                for (const char *q = semi + 1; *q; ++q)
                    if (*q < '0' || *q > '9') digits = false;
                if (digits) *semi = '\0';
            } else if (semi) {
                *semi = '\0';
            }
            nlen = strlen(name);
            if (nlen > 1 && name[nlen - 1] == '.')
                name[nlen - 1] = '\0';
        }
        if (name[0] == '\0' || strcmp(name, ".") == 0 ||
            strcmp(name, "..") == 0 || strchr(name, '/') ||
            strchr(name, '\\'))
            continue;
        sl_string_init(&child);
        sl_string_assign(&child, dir_path);
        if (strcmp(dir_path, "/") != 0) sl_string_push(&child, '/');
        sl_string_append(&child, name);
        {
            bool unsupported = (flags & 0x80) != 0 ||
                               rec[26] != 0 || rec[27] != 0;
            int added = entry_add(sl_string_cstr(&child),
                                  (flags & 0x02) != 0, unsupported,
                                  fextent, fsize);
            if (added < 0) {
                ok = iso_fail(error, "too many files in ISO image");
            } else if (added > 0 && (flags & 0x02) != 0 &&
                       !unsupported) {
                /* Queue, don't recurse yet: the parent
                 * directory buffer is freed first, so nested
                 * directories cannot stack their buffers.
                 * Duplicates (added == 0) are never re-walked:
                 * re-walking aliased extents was exponential.
                 * Multi-extent/interleaved directories are
                 * listed but not walked (their children would
                 * be read from the wrong sectors). */
                if (sub_count == sub_cap) {
                    size_t nc = sub_cap ? sub_cap * 2 : 16;
                    subs = (SubDir *)sl_realloc(subs,
                                                nc * sizeof *subs);
                    sub_cap = nc;
                }
                sl_string_init(&subs[sub_count].path);
                sl_string_assign(&subs[sub_count].path,
                                 sl_string_cstr(&child));
                subs[sub_count].extent = fextent;
                subs[sub_count].size = fsize;
                ++sub_count;
            }
        }
        sl_string_free(&child);
    }
    sl_bytes_free(&data);
    for (size_t i = 0; i < sub_count; ++i) {
        if (ok)
            ok = walk_dir(sl_string_cstr(&subs[i].path),
                          subs[i].extent, subs[i].size, depth + 1,
                          error);
        sl_string_free(&subs[i].path);
    }
    free(subs);
    return ok;
}

static bool build_index(SlString *error) {
    uint8_t pvd[ISO_SECTOR_DATA];
    const uint8_t *root;
    uint32_t root_extent, root_size;
    /* Only the descriptor type/identifier and the root record
     * are used.  PVD volume size, path-table locations and
     * logical block size are deliberately not trusted (or
     * needed): every extent read is bounds-checked against
     * the actual file size instead. */
    if (!read_sector(16, pvd) || pvd[0] != 1 ||
        memcmp(pvd + 1, "CD001", 5) != 0)
        return iso_fail(error,
                        "no ISO9660 primary volume descriptor "
                        "(not a data disc image?)");
    root = pvd + 156;
    if (root[0] < 34 || root[32] != 1 || root[33] != 0 ||
        (root[25] & 0x02) == 0)
        return iso_fail(error, "malformed ISO9660 root record");
    root_extent = le32(root + 2);
    root_size = le32(root + 10);
    if (root_size == 0)
        return iso_fail(error, "malformed ISO9660 root record");
    if (entry_add("/", true, false, root_extent, root_size) < 0)
        return iso_fail(error, "too many files in ISO image");
    return walk_dir("/", root_extent, root_size, 0, error);
}

/* Try one sector layout; on PVD match keep it. */
static bool try_layout(uint32_t sector_size, uint32_t data_offset,
                       uint32_t track_start) {
    g_iso.sector_size = sector_size;
    g_iso.data_offset = data_offset;
    g_iso.track_start = track_start;
    return pvd_ok();
}

static bool sniff_layout(SlString *error) {
    static const struct {
        uint32_t sector_size, data_offset;
    } layouts[] = {{2048, 0}, {2352, 24}, {2352, 16}, {2336, 8}};
    /* No file-size-multiple requirement: a raw image with a
     * truncated final sector or trailing garbage still has a
     * readable PVD under its true layout, and the CD001 check
     * at sector 16 makes a false layout match implausible. */
    for (size_t i = 0; i < sizeof layouts / sizeof layouts[0]; ++i) {
        if (try_layout(layouts[i].sector_size,
                       layouts[i].data_offset, 0))
            return true;
    }
    return iso_fail(error,
                    "no ISO9660 filesystem found in image "
                    "(tried 2048, MODE2/2352, MODE1/2352, "
                    "MODE2/2336)");
}

/* Parse an unsigned decimal field at *pp (digits only, value
 * capped); advances *pp past the digits.  False when there
 * are no digits or the value exceeds cap.  Used for cue
 * INDEX times, where sscanf("%d") on a huge field was both
 * undefined behaviour and, via mm*60, a signed overflow. */
static bool parse_uint_capped(const char **pp, uint32_t cap,
                              uint32_t *out) {
    const char *p = *pp;
    uint32_t v = 0;
    if (*p < '0' || *p > '9') return false;
    while (*p >= '0' && *p <= '9') {
        v = v * 10u + (uint32_t)(*p - '0');
        if (v > cap) return false;
        ++p;
    }
    *pp = p;
    *out = v;
    return true;
}

static const char *skip_ws(const char *p) {
    while (*p == ' ' || *p == '\t') ++p;
    return p;
}

/* Parse "INDEX nn mm:ss:ff" (p is just past the INDEX word).
 * Returns the index number via index_no and, for a well-formed
 * time, the sector via sectors.  False on a malformed line. */
static bool parse_index_line(const char *p, uint32_t *index_no,
                             uint32_t *sectors) {
    uint32_t mm, ss, ff;
    p = skip_ws(p);
    if (!parse_uint_capped(&p, 99, index_no)) return false;
    p = skip_ws(p);
    /* 9999 minutes is ~45M sectors (~106 GB of raw image),
     * far beyond any disc this reader serves; larger is a
     * lying cue sheet, rejected before any multiplication. */
    if (!parse_uint_capped(&p, 9999, &mm)) return false;
    if (*p++ != ':') return false;
    if (!parse_uint_capped(&p, 59, &ss)) return false;
    if (*p++ != ':') return false;
    if (!parse_uint_capped(&p, 74, &ff)) return false;
    *sectors = ((mm * 60u) + ss) * 75u + ff;
    return true;
}

/* Parse a .cue sheet: the first data track's FILE, MODE and
 * INDEX 01.  Audio/unsupported tracks before it (mixed-mode
 * discs) and additional FILE sections are skipped; a data
 * track's INDEX is only taken from its own track section.
 * Fills bin_path (resolved beside the .cue) and the layout
 * fields. */
static bool parse_cue(const char *cue_path, SlString *bin_path,
                      SlString *error) {
    SlBytes text;
    SlString cur_file;    /* FILE section we are inside */
    SlString file_name;   /* FILE of the chosen data track */
    SlString unsupported; /* first unsupported mode seen */
    bool have_file = false;
    bool pending = false; /* data track awaiting INDEX 01 */
    bool pending_first_in_file = false;
    int tracks_in_file = 0;
    uint32_t sector_size = 0, data_offset = 0, track_start = 0;
    uint32_t pend_sector_size = 0, pend_data_offset = 0;
    char *cursor;
    bool ok = false;
    sl_bytes_init(&text);
    sl_string_init(&cur_file);
    sl_string_init(&file_name);
    sl_string_init(&unsupported);
    if (!sl_path_is_regular_file(cue_path) ||
        !sl_read_file(cue_path, &text)) {
        iso_fail_errno(error, "cannot read cue sheet: ",
                       cue_path, errno);
        goto done;
    }
    sl_bytes_push(&text, 0);
    cursor = (char *)text.data;
    /* Skip a UTF-8 BOM (Windows cue sheets commonly have one;
     * it previously made the FILE line unrecognisable). */
    if (text.size >= 4 && (uint8_t)cursor[0] == 0xef &&
        (uint8_t)cursor[1] == 0xbb && (uint8_t)cursor[2] == 0xbf)
        cursor += 3;
    while (*cursor && !ok) {
        char *line = cursor;
        char word[64];
        const char *p;
        while (*cursor && *cursor != '\r' && *cursor != '\n')
            ++cursor;
        if (*cursor) *cursor++ = '\0';
        p = skip_ws(line);
        if (sscanf(p, "%63s", word) != 1) continue;
        if (sl_ascii_ieq(word, "FILE")) {
            const char *q1, *q2;
            if (pending) {
                /* Data track ended with no INDEX 01. */
                if (!pending_first_in_file) {
                    iso_fail(error,
                             "data track in cue sheet has no "
                             "INDEX 01");
                    goto done;
                }
                sector_size = pend_sector_size;
                data_offset = pend_data_offset;
                track_start = 0;
                ok = true;
                break;
            }
            q1 = strchr(p, '"');
            q2 = q1 ? strchr(q1 + 1, '"') : NULL;
            if (q1 && q2) {
                sl_string_assign_n(&cur_file, q1 + 1,
                                   (size_t)(q2 - q1 - 1));
            } else {
                /* Unquoted name: one whitespace-free token. */
                const char *name = skip_ws(p + strlen(word));
                size_t n = 0;
                while (name[n] && name[n] != ' ' && name[n] != '\t')
                    ++n;
                if (n > 4096) n = 4096;
                sl_string_assign_n(&cur_file, name, n);
            }
            have_file = !sl_string_empty(&cur_file);
            tracks_in_file = 0;
        } else if (sl_ascii_ieq(word, "TRACK") && have_file) {
            char mode[64];
            if (pending) {
                if (!pending_first_in_file) {
                    iso_fail(error,
                             "data track in cue sheet has no "
                             "INDEX 01");
                    goto done;
                }
                sector_size = pend_sector_size;
                data_offset = pend_data_offset;
                track_start = 0;
                ok = true;
                break;
            }
            if (sscanf(p, "%*s %*s %63s", mode) != 1) continue;
            ++tracks_in_file;
            if (sl_ascii_ieq(mode, "MODE1/2048") ||
                sl_ascii_ieq(mode, "MODE2/2048")) {
                pend_sector_size = 2048; pend_data_offset = 0;
            } else if (sl_ascii_ieq(mode, "MODE1/2352")) {
                pend_sector_size = 2352; pend_data_offset = 16;
            } else if (sl_ascii_ieq(mode, "MODE2/2352")) {
                pend_sector_size = 2352; pend_data_offset = 24;
            } else if (sl_ascii_ieq(mode, "MODE2/2336")) {
                pend_sector_size = 2336; pend_data_offset = 8;
            } else {
                /* AUDIO or an unsupported data mode: skip
                 * this track (its INDEX lines are ignored
                 * because pending stays false) and keep
                 * looking for a data track. */
                if (sl_string_empty(&unsupported))
                    sl_string_assign(&unsupported, mode);
                continue;
            }
            pending = true;
            pending_first_in_file = tracks_in_file == 1;
            sl_string_assign(&file_name,
                             sl_string_cstr(&cur_file));
        } else if (sl_ascii_ieq(word, "INDEX") && pending) {
            uint32_t index_no = 0, sectors = 0;
            if (!parse_index_line(p + strlen(word), &index_no,
                                  &sectors)) {
                iso_fail(error, "bad INDEX time in cue sheet");
                goto done;
            }
            if (index_no == 1) {
                sector_size = pend_sector_size;
                data_offset = pend_data_offset;
                track_start = sectors;
                ok = true;
                break; /* first data track fully described */
            }
            /* INDEX 00 (pregap) etc.: keep waiting for 01. */
        }
    }
    if (!ok && pending && pending_first_in_file) {
        sector_size = pend_sector_size;
        data_offset = pend_data_offset;
        track_start = 0;
        ok = true;
    }
    if (!ok) {
        if (pending)
            iso_fail(error,
                     "data track in cue sheet has no INDEX 01");
        else if (!sl_string_empty(&unsupported))
            iso_fail2(error, "unsupported cue track mode: ",
                      sl_string_cstr(&unsupported));
        else
            iso_fail2(error, "no data track found in cue sheet: ",
                      cue_path);
        goto done;
    }
    /* Resolve the .bin beside the .cue (FILE may carry a path;
     * try as written, then its basename beside the cue). */
    {
        SlString parent;
        sl_string_init(&parent);
        sl_parent_dir(cue_path, &parent);
        sl_join_ci(sl_string_cstr(&parent),
                   sl_string_cstr(&file_name), bin_path);
        if (!sl_path_is_regular_file(sl_string_cstr(bin_path))) {
            const char *base = sl_string_cstr(&file_name);
            const char *slash = strrchr(base, '/');
            const char *bs = strrchr(base, '\\');
            if (bs && (!slash || bs > slash)) slash = bs;
            if (slash)
                sl_join_ci(sl_string_cstr(&parent), slash + 1,
                           bin_path);
        }
        sl_string_free(&parent);
    }
    g_iso.sector_size = sector_size;
    g_iso.data_offset = data_offset;
    g_iso.track_start = track_start;
    ok = true;
done:
    sl_bytes_free(&text);
    sl_string_free(&cur_file);
    sl_string_free(&file_name);
    sl_string_free(&unsupported);
    return ok;
}

static bool open_image_file(const char *path, SlString *error) {
    /* Regular files only: fopen on a FIFO blocks until a
     * writer appears, and a device has no meaningful size. */
    if (!sl_path_is_regular_file(path))
        return iso_fail_errno(error, "cannot open disc image: ",
                              path, errno);
    g_iso.file = sl_fopen(path, "rb");
    if (!g_iso.file)
        return iso_fail_errno(error, "cannot open disc image: ",
                              path, errno);
#ifdef _WIN32
    if (_fseeki64(g_iso.file, 0, SEEK_END) != 0) goto bad;
    {
        int64_t n = _ftelli64(g_iso.file);
        if (n < 0) goto bad;
        g_iso.file_size = (uint64_t)n;
    }
#else
    if (fseeko(g_iso.file, 0, SEEK_END) != 0) goto bad;
    {
        off_t n = ftello(g_iso.file);
        if (n < 0) goto bad;
        g_iso.file_size = (uint64_t)n;
    }
#endif
    return true;
bad:
    return iso_fail_errno(error, "cannot size disc image: ",
                          path, errno);
}

bool sl_iso_mount(const char *image_path, SlString *error) {
    SlString bin_path;
    IsoImage saved;
    bool ok = false;
    if (image_path == NULL)
        return iso_fail(error, "no disc image path given");
    mount_begin(&saved);
    sl_string_init(&bin_path);
    if (has_ext_ci(image_path, ".cue")) {
        if (!parse_cue(image_path, &bin_path, error)) goto done;
        if (!open_image_file(sl_string_cstr(&bin_path), error))
            goto done;
        if (!pvd_ok()) {
            /* Lying cue sheet: the CD-ROM Classics (USA,
             * Australia) pressing's .cue says MODE2/2352 but
             * its .bin is MODE1/2352 layout (session 23
             * item 9, verified against the real pressing).
             * The .bin path already sniffed past a lying
             * sibling cue; do the same here, first at the
             * cue's INDEX 01 offset, then at sector 0.  The
             * CD001 check at sector 16 keeps a false layout
             * match implausible. */
            static const struct {
                uint32_t sector_size, data_offset;
            } layouts[] = {{2048, 0}, {2352, 24}, {2352, 16},
                           {2336, 8}};
            uint32_t cue_start = g_iso.track_start;
            bool recovered = false;
            for (int pass = 0; pass < 2 && !recovered; ++pass) {
                uint32_t start = pass == 0 ? cue_start : 0;
                if (pass == 1 && cue_start == 0) break;
                for (size_t i = 0;
                     i < sizeof layouts / sizeof layouts[0];
                     ++i) {
                    if (try_layout(layouts[i].sector_size,
                                   layouts[i].data_offset,
                                   start)) {
                        recovered = true;
                        break;
                    }
                }
            }
            if (!recovered) {
                iso_fail(error,
                         "cue track layout does not match the "
                         ".bin (no ISO9660 descriptor at sector "
                         "16, sniffed layouts included)");
                goto done;
            }
        }
    } else if (has_ext_ci(image_path, ".bin")) {
        /* Prefer a sibling .cue for the exact track layout.
         * The sibling is resolved case-insensitively, so
         * "disc.BIN" finds "disc.Cue" on a case-sensitive
         * filesystem (previously only .cue/.CUE were tried,
         * and a pregap-offset image then failed to sniff). */
        SlString cue_path, parent, cue_name;
        const char *base = image_path;
        const char *slash = strrchr(base, '/');
        const char *bs = strrchr(base, '\\');
        bool via_cue = false;
        if (bs && (!slash || bs > slash)) slash = bs;
        if (slash) base = slash + 1;
        sl_string_init(&cue_path);
        sl_string_init(&parent);
        sl_string_init(&cue_name);
        sl_parent_dir(image_path, &parent);
        if (sl_string_empty(&parent))
            sl_string_assign(&parent, "/");
        sl_string_assign_n(&cue_name, base,
                           strlen(base) >= 4 ? strlen(base) - 4
                                             : 0);
        sl_string_append(&cue_name, ".cue");
        sl_join_ci(sl_string_cstr(&parent),
                   sl_string_cstr(&cue_name), &cue_path);
        if (sl_path_is_regular_file(sl_string_cstr(&cue_path)) &&
            parse_cue(sl_string_cstr(&cue_path), &bin_path,
                      error) &&
            open_image_file(sl_string_cstr(&bin_path), error) &&
            pvd_ok()) {
            via_cue = true;
        } else {
            /* Sniff the .bin itself. */
            sl_iso_unmount();
            if (error) sl_string_clear(error);
            if (!open_image_file(image_path, error)) {
                sl_string_free(&cue_path);
                sl_string_free(&parent);
                sl_string_free(&cue_name);
                goto done;
            }
            if (!sniff_layout(error)) {
                sl_string_free(&cue_path);
                sl_string_free(&parent);
                sl_string_free(&cue_name);
                goto done;
            }
            via_cue = true; /* layout established either way */
        }
        sl_string_free(&cue_path);
        sl_string_free(&parent);
        sl_string_free(&cue_name);
        if (!via_cue) goto done;
    } else { /* .iso (or anything else: sniff) */
        if (!open_image_file(image_path, error)) goto done;
        if (!sniff_layout(error)) goto done;
    }
    ok = build_index(error);
done:
    sl_string_free(&bin_path);
    return mount_finish(&saved, ok);
}

/* Normalise a virtual path to "/A/B/C" form in out.
 * False on ".." components. */
static bool normalize(const char *vpath, SlString *out) {
    const char *p = vpath + strlen(SL_ISO_PREFIX);
    sl_string_clear(out);
    while (*p) {
        const char *start;
        size_t len;
        while (*p == '/' || *p == '\\') ++p;
        if (!*p) break;
        start = p;
        while (*p && *p != '/' && *p != '\\') ++p;
        len = (size_t)(p - start);
        if (len == 2 && start[0] == '.' && start[1] == '.')
            return false;
        if (len == 1 && start[0] == '.') continue;
        sl_string_push(out, '/');
        sl_string_append_n(out, start, len);
    }
    if (sl_string_empty(out)) sl_string_assign(out, "/");
    return true;
}

static const IsoEntry *lookup(const char *vpath) {
    SlString norm;
    const IsoEntry *found = NULL;
    size_t idx;
    if (!sl_iso_mounted() || !sl_iso_is_virtual(vpath)) return NULL;
    sl_string_init(&norm);
    if (normalize(vpath, &norm)) {
        idx = entry_find(sl_string_cstr(&norm));
        if (idx != g_iso.entry_count) found = &g_iso.entries[idx];
        if (!found) {
            /* SZDD installer naming: first basename letter
             * replaced with '_' (_INGALF.DAT for WINGALF.DAT). */
            char *base = strrchr(norm.data, '/');
            if (base && base[1] && base[1] != '_') {
                char saved = base[1];
                base[1] = '_';
                idx = entry_find(sl_string_cstr(&norm));
                if (idx != g_iso.entry_count)
                    found = &g_iso.entries[idx];
                base[1] = saved;
            }
        }
    }
    sl_string_free(&norm);
    return found;
}

bool sl_iso_stat(const char *vpath, bool *is_dir, uint32_t *size) {
    const IsoEntry *e = lookup(vpath);
    if (!e) return false;
    if (is_dir) *is_dir = e->is_dir;
    if (size) {
        *size = e->size;
        if (!e->is_dir && e->size >= 14 && e->size <= ISO_MAX_FILE_BYTES) {
            SlBytes head;
            sl_bytes_init(&head);
            if (e->has_fat_data)
                sl_bytes_append(&head, e->fat_data.data, 14);
            if ((e->has_fat_data ||
                 read_extent(e->extent, 14, &head)) &&
                sl_szdd_is_compressed(head.data, head.size)) {
                *size = (uint32_t)head.data[10] |
                        ((uint32_t)head.data[11] << 8) |
                        ((uint32_t)head.data[12] << 16) |
                        ((uint32_t)head.data[13] << 24);
            }
            sl_bytes_free(&head);
        }
    }
    return true;
}

bool sl_iso_read(const char *vpath, SlBytes *out) {
    const IsoEntry *e = lookup(vpath);
    sl_bytes_clear(out);
    if (!e || e->is_dir || e->unsupported) return false;
    if (e->has_fat_data) {
        sl_bytes_append(out, e->fat_data.data, e->fat_data.size);
    } else if (!read_extent(e->extent, e->size, out)) {
        return false;
    }
    if (sl_szdd_has_magic(out->data, out->size) &&
        !sl_szdd_is_compressed(out->data, out->size)) {
        sl_bytes_clear(out);
        return false; /* truncated/malformed SZDD header */
    }
    if (sl_szdd_is_compressed(out->data, out->size)) {
        SlBytes plain;
        sl_bytes_init(&plain);
        bool ok = sl_szdd_decompress(out->data, out->size, &plain);
        sl_bytes_free(out);
        *out = plain;
        return ok;
    }
    return true;
}

bool sl_iso_list(const char *vdir,
                 void (*cb)(const char *name, bool is_dir,
                            void *ctx),
                 void *ctx) {
    SlString norm;
    bool exists = false;
    if (!sl_iso_mounted() || !sl_iso_is_virtual(vdir)) return false;
    sl_string_init(&norm);
    if (!normalize(vdir, &norm)) {
        sl_string_free(&norm);
        return false;
    }
    for (size_t i = 0; i < g_iso.entry_count; ++i) {
        const char *path = sl_string_cstr(&g_iso.entries[i].path);
        const char *slash = strrchr(path, '/');
        /* Entry paths contain '/' by construction; skip a
         * malformed one instead of subtracting NULL (item 15). */
        if (!slash) continue;
        size_t parent_len =
            slash == path ? 1 : (size_t)(slash - path);
        if (sl_ascii_ieq(path, sl_string_cstr(&norm)) &&
            g_iso.entries[i].is_dir)
            exists = true;
        if (strcmp(path, "/") == 0) continue;
        if (parent_len == norm.size &&
            sl_ascii_ieq(path, sl_string_cstr(&norm)) == false) {
            /* compare parent component case-insensitively */
            bool same = true;
            for (size_t k = 0; k < parent_len; ++k) {
                char a = path[k], b = norm.data[k];
                if (a >= 'A' && a <= 'Z') a = (char)(a + 32);
                if (b >= 'A' && b <= 'Z') b = (char)(b + 32);
                if (a != b) { same = false; break; }
            }
            if (same && cb)
                cb(slash + 1, g_iso.entries[i].is_dir, ctx);
        } else if (parent_len == norm.size &&
                   strcmp(sl_string_cstr(&norm), "/") == 0 &&
                   slash == path && cb) {
            cb(slash + 1, g_iso.entries[i].is_dir, ctx);
        }
    }
    sl_string_free(&norm);
    return exists;
}

/* ---- FAT12/16 floppy images (session 22) --------------------
 * Session 23 item 7 fault injection hardened this reader:
 * BPB region arithmetic is 64-bit and validated against the
 * claimed volume size (nfats*fat_size previously overflowed
 * 32 bits and wrapped the root directory back inside the
 * image, mounting garbage; a volume size smaller than the
 * data region underflowed the cluster count and read past
 * the claimed volume).  Subdirectory chains are read whole
 * (previously capped at 64 clusters and silently partial),
 * a truncated subdirectory, excessive nesting, or the entry
 * budget fails the mount instead of silently dropping
 * files, names with control bytes or path separators are
 * skipped as in the ISO reader, and a folder of floppy
 * images is all-or-nothing: one truncated/bad disk fails
 * the mount naming that disk, instead of silently mounting
 * the rest (the error string was set but success returned,
 * so callers never showed it).  A single file whose chain
 * is truncated/looping still mounts as unsupported and
 * fails cleanly on read, as with ISO file extents. */
bool sl_fat_path_is_image(const char *path) {
    return path != NULL &&
           (has_ext_ci(path, ".img") || has_ext_ci(path, ".ima"));
}
static uint16_t fat_le16(const uint8_t *p) {
    return (uint16_t)(p[0] | (p[1] << 8));
}
typedef struct {
    const uint8_t *img;
    size_t img_size;
    uint32_t bps, spc;
    uint64_t fat_off, root_off, root_bytes, data_off;
    uint32_t clusters;
    bool fat12;
} FatVol;
static uint32_t fat_eoc(const FatVol *v) {
    return v->fat12 ? 0xFF8u : 0xFFF8u;
}
static uint32_t fat_reserved(const FatVol *v) {
    /* Reserved/bad cluster markers below the EOC range. */
    return v->fat12 ? 0xFF0u : 0xFFF0u;
}
static bool fat_cluster_ok(const FatVol *v, uint32_t cl) {
    return cl >= 2 && cl < v->clusters + 2 &&
           cl < fat_reserved(v);
}
static uint32_t fat_next(const FatVol *v, uint32_t cl) {
    size_t off;
    if (v->fat12) {
        off = (size_t)v->fat_off + cl + cl / 2;
        if (off + 2 > v->img_size) return 0xFFF;
        uint16_t w = fat_le16(v->img + off);
        return (cl & 1) ? (w >> 4) : (w & 0xFFF);
    }
    off = (size_t)v->fat_off + (size_t)cl * 2;
    if (off + 2 > v->img_size) return 0xFFFF;
    return fat_le16(v->img + off);
}
/* Read exactly size bytes following the chain from cl.
 * False (out cleared) on a truncated, looping, reserved or
 * out-of-volume chain: never partial content. */
static bool fat_read_chain(const FatVol *v, uint32_t cl,
                           uint32_t size, SlBytes *out) {
    size_t want = size;
    uint32_t guard = 0;
    sl_bytes_clear(out);
    if (size > ISO_MAX_FILE_BYTES) return false;
    while (want > 0) {
        uint64_t off;
        size_t chunk;
        if (!fat_cluster_ok(v, cl) || ++guard > v->clusters + 2) {
            sl_bytes_clear(out);
            return false;
        }
        off = v->data_off +
              (uint64_t)(cl - 2) * v->spc * v->bps;
        chunk = (size_t)v->spc * v->bps;
        if (chunk > want) chunk = want;
        if (off + chunk > v->img_size) {
            sl_bytes_clear(out);
            return false;
        }
        sl_bytes_append(out, v->img + off, chunk);
        want -= chunk;
        if (want > 0) cl = fat_next(v, cl);
    }
    return true;
}
/* Read a whole subdirectory chain (directories have no size
 * field; the chain ends at an EOC marker).  False on a
 * truncated/looping chain or a directory over the ISO
 * reader's per-directory budget. */
static bool fat_read_dir_chain(const FatVol *v, uint32_t cl,
                               SlBytes *out) {
    uint32_t guard = 0;
    sl_bytes_clear(out);
    for (;;) {
        uint64_t off;
        size_t chunk = (size_t)v->spc * v->bps;
        if (!fat_cluster_ok(v, cl) || ++guard > v->clusters + 2 ||
            out->size + chunk > ISO_MAX_DIR_BYTES) {
            sl_bytes_clear(out);
            return false;
        }
        off = v->data_off +
              (uint64_t)(cl - 2) * v->spc * v->bps;
        if (off + chunk > v->img_size) {
            sl_bytes_clear(out);
            return false;
        }
        sl_bytes_append(out, v->img + off, chunk);
        cl = fat_next(v, cl);
        if (cl >= fat_eoc(v)) return true;
    }
}
static bool fat_walk(const FatVol *v, const uint8_t *dir,
                     size_t dir_bytes, const char *prefix,
                     int depth, const char *img_path,
                     SlString *error) {
    if (depth > ISO_MAX_DEPTH)
        return iso_fail2(error,
                         "floppy directories nested too deep: ",
                         img_path);
    for (size_t i = 0; i + 32 <= dir_bytes; i += 32) {
        const uint8_t *e = dir + i;
        char name[16];
        size_t n = 0;
        SlString child;
        uint8_t attr;
        uint32_t cl, size;
        bool bad_name = false;
        if (e[0] == 0x00) break;
        if (e[0] == 0xE5) continue;
        attr = e[11];
        if (attr == 0x0F || (attr & 0x08)) continue; /* LFN/label */
        for (int k = 0; k < 8 && e[k] != ' '; k++)
            name[n++] = (char)e[k];
        if (e[8] != ' ') {
            name[n++] = '.';
            for (int k = 8; k < 11 && e[k] != ' '; k++)
                name[n++] = (char)e[k];
        }
        name[n] = 0;
        if (n == 0 || strcmp(name, ".") == 0 ||
            strcmp(name, "..") == 0)
            continue;
        /* Control bytes (incl. an embedded NUL truncating the
         * name into a collision) and path separators (a
         * phantom subdirectory) make the entry unusable;
         * skip it rather than mounting a misnamed entry,
         * as in the ISO reader. */
        for (size_t k = 0; k < n; ++k) {
            unsigned char c = (unsigned char)name[k];
            if (c < 0x20 || c == 0x7f || c == '/' || c == '\\')
                bad_name = true;
        }
        if (bad_name) continue;
        sl_string_init(&child);
        sl_string_assign(&child, prefix);
        if (child.size > 1) sl_string_push(&child, '/');
        sl_string_append(&child, name);
        cl = fat_le16(e + 26);
        size = le32(e + 28);
        if (attr & 0x10) {
            int added = entry_add(sl_string_cstr(&child), true,
                                  false, 0, 0);
            if (added < 0) {
                sl_string_free(&child);
                return iso_fail2(error,
                                 "too many files in floppy "
                                 "image: ",
                                 img_path);
            }
            if (added > 0) {
                /* Duplicates keep the first and are not
                 * re-walked (merged multi-disk sets). */
                SlBytes sub;
                bool ok;
                sl_bytes_init(&sub);
                ok = fat_read_dir_chain(v, cl, &sub) &&
                     fat_walk(v, sub.data, sub.size,
                              sl_string_cstr(&child), depth + 1,
                              img_path, error);
                sl_bytes_free(&sub);
                if (!ok) {
                    if (error && sl_string_empty(error))
                        iso_fail2(error,
                                  "floppy subdirectory "
                                  "unreadable (truncated "
                                  "image?): ",
                                  img_path);
                    sl_string_free(&child);
                    return false;
                }
            }
        } else {
            int added = entry_add(sl_string_cstr(&child), false,
                                  false, 0, size);
            if (added < 0) {
                sl_string_free(&child);
                return iso_fail2(error,
                                 "too many files in floppy "
                                 "image: ",
                                 img_path);
            }
            if (added == 1) {
                size_t idx =
                    entry_find(sl_string_cstr(&child));
                SlBytes content;
                sl_bytes_init(&content);
                if (fat_read_chain(v, cl, size, &content)) {
                    g_iso.entries[idx].fat_data = content;
                    g_iso.entries[idx].has_fat_data = true;
                } else {
                    /* Truncated/looping chain: listed but
                     * unreadable, clean failure on read. */
                    sl_bytes_free(&content);
                    g_iso.entries[idx].unsupported = true;
                }
            }
        }
        sl_string_free(&child);
    }
    return true;
}
static bool fat_mount_one(const char *path, SlString *error) {
    SlBytes img;
    FatVol v;
    uint32_t total, fat_size;
    sl_bytes_init(&img);
    if (!sl_read_file(path, &img)) {
        int e = errno;
        sl_bytes_free(&img);
        return iso_fail_errno(error, "cannot read floppy image: ",
                              path, e);
    }
    if (img.size < 512) {
        sl_bytes_free(&img);
        return iso_fail2(error,
                         "cannot read floppy image (truncated): ",
                         path);
    }
    memset(&v, 0, sizeof v);
    v.img = img.data;
    v.img_size = img.size;
    v.bps = fat_le16(img.data + 11);
    v.spc = img.data[13];
    {
        uint32_t reserved = fat_le16(img.data + 14);
        uint32_t nfats = img.data[16];
        uint32_t root_entries = fat_le16(img.data + 17);
        uint64_t total_bytes, root_sectors;
        total = fat_le16(img.data + 19);
        if (total == 0) total = le32(img.data + 32);
        fat_size = fat_le16(img.data + 22);
        total_bytes = (uint64_t)total * v.bps;
        /* One missing final sector is tolerated (some images
         * drop trailing padding); files in it then fail
         * cleanly on read.  Everything structural must lie
         * inside both the claimed volume and the image. */
        if ((v.bps != 512 && v.bps != 1024 && v.bps != 2048) ||
            v.spc == 0 || (v.spc & (v.spc - 1)) != 0 ||
            (uint64_t)v.spc * v.bps > 65536 ||
            reserved == 0 || nfats == 0 || root_entries == 0 ||
            fat_size == 0 || total == 0 ||
            total_bytes > img.size + v.bps) {
            sl_bytes_free(&img);
            return iso_fail2(error, "not a FAT12/16 floppy image: ",
                             path);
        }
        v.fat_off = (uint64_t)reserved * v.bps;
        v.root_off = v.fat_off +
                     (uint64_t)nfats * fat_size * v.bps;
        root_sectors =
            ((uint64_t)root_entries * 32 + v.bps - 1) / v.bps;
        v.root_bytes = (uint64_t)root_entries * 32;
        v.data_off = v.root_off + root_sectors * v.bps;
        if (v.root_off > img.size ||
            v.data_off > img.size ||
            v.data_off >= total_bytes) {
            sl_bytes_free(&img);
            return iso_fail2(error,
                             "floppy image truncated or BPB "
                             "inconsistent: ",
                             path);
        }
        v.clusters = (uint32_t)((total_bytes - v.data_off) /
                                ((uint64_t)v.spc * v.bps));
        if (v.clusters == 0) {
            sl_bytes_free(&img);
            return iso_fail2(error,
                             "floppy image truncated or BPB "
                             "inconsistent: ",
                             path);
        }
        v.fat12 = v.clusters < 4085;
    }
    if (entry_add("/", true, false, 0, 0) < 0) {
        sl_bytes_free(&img);
        return iso_fail2(error, "too many files in floppy image: ",
                         path);
    }
    {
        bool ok = fat_walk(&v, img.data + v.root_off,
                           (size_t)v.root_bytes, "/", 0, path,
                           error);
        sl_bytes_free(&img);
        return ok;
    }
}
typedef struct {
    SlString *names;
    size_t size, cap;
} FatNameVec;
static void fat_collect_cb(const char *name, bool is_dir,
                           void *ctx_) {
    FatNameVec *v = (FatNameVec *)ctx_;
    if (is_dir || !sl_fat_path_is_image(name)) return;
    if (v->size == v->cap) {
        v->cap = v->cap ? v->cap * 2 : 8;
        v->names = (SlString *)sl_realloc(v->names,
                                          v->cap * sizeof *v->names);
    }
    sl_string_init(&v->names[v->size]);
    sl_string_assign(&v->names[v->size], name);
    v->size++;
}
bool sl_fat_mount(const char *path, SlString *error) {
    IsoImage saved;
    bool ok = false;
    if (path == NULL)
        return iso_fail(error, "no floppy image path given");
    if (error) sl_string_clear(error);
    mount_begin(&saved);
    if (sl_path_is_dir(path)) {
        FatNameVec v;
        memset(&v, 0, sizeof v);
        sl_list_dir(path, fat_collect_cb, &v);
        for (size_t i = 1; i < v.size; i++) {
            size_t j = i;
            while (j > 0 &&
                   strcmp(sl_string_cstr(&v.names[j - 1]),
                          sl_string_cstr(&v.names[j])) > 0) {
                SlString tmp = v.names[j - 1];
                v.names[j - 1] = v.names[j];
                v.names[j] = tmp;
                j--;
            }
        }
        /* All-or-nothing: a truncated or corrupt disk in the
         * set fails the mount naming that disk, rather than
         * silently mounting a partial game. */
        ok = v.size > 0;
        for (size_t i = 0; ok && i < v.size; i++) {
            SlString full;
            sl_string_init(&full);
            sl_join_entry(path, sl_string_cstr(&v.names[i]), &full);
            ok = fat_mount_one(sl_string_cstr(&full), error);
            sl_string_free(&full);
        }
        for (size_t i = 0; i < v.size; i++)
            sl_string_free(&v.names[i]);
        free(v.names);
        if (!ok && error && sl_string_empty(error))
            iso_fail(error, "no .img/.ima floppy images in folder");
    } else {
        ok = fat_mount_one(path, error);
    }
    return mount_finish(&saved, ok);
}
