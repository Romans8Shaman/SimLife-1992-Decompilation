/* Shared C utility types for the SimLife port (C17).
 *
 * Conversion conventions (notes/conversion_to_c.md):
 *  - std::vector<T>  -> struct { T *data; size_t size, cap; }
 *  - std::string     -> SlString (owned, NUL-terminated; data may be
 *                       NULL only when size==0, use sl_string_cstr())
 *  - std::array<T,N> -> T field[N]
 *  - std::optional<T>-> struct { bool has; T value; } per use site
 *  - std::span<T>    -> struct { T *data; size_t size; } per use site
 *  - std::function   -> struct { fn pointer; void *ctx; } per signature
 * Ownership: every container has explicit init/free; freeing a
 * zero-initialised container is safe. Allocation failure aborts via
 * sl_oom() (original game had no recovery path either; documented).
 */
#ifndef SIMLIFE_C_UTIL_H
#define SIMLIFE_C_UTIL_H

/* RC1 blocker fix: strict -std=c17 hid POSIX declarations (lstat)
 * when this header was included first; GCC 14+ makes implicit
 * declarations errors.  CMake also defines these for non-Windows
 * targets, covering TUs that include system headers before us. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#if !defined(_WIN32) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE 1
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <process.h>
#include <sys/stat.h>
#include <wchar.h>
#else
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

/* Macro-generated container APIs are complete by construction;
 * some instantiations legitimately leave members unused, which
 * clang (unlike gcc) warns about for static inline functions. */
#if defined(__GNUC__) || defined(__clang__)
#define SL_MAYBE_UNUSED __attribute__((unused))
#else
#define SL_MAYBE_UNUSED
#endif

static inline void sl_oom(void) {
    fprintf(stderr, "simlife_port: out of memory\n");
    abort();
}
/* Session 47 (static analysis item 1): checked size arithmetic.
 * Container growth used unchecked doubling/multiplication, so a
 * size near SIZE_MAX could wrap to a small allocation and then
 * overflow it.  Overflow aborts via sl_oom(), the same policy as
 * allocation failure (the original had no recovery path either). */
static inline size_t sl_size_add(size_t a, size_t b) {
    if (b > SIZE_MAX - a) sl_oom();
    return a + b;
}
static inline size_t sl_size_mul(size_t a, size_t b) {
    if (a != 0 && b > SIZE_MAX / a) sl_oom();
    return a * b;
}
static inline void *sl_malloc(size_t n) {
    void *p = malloc(n ? n : 1);
    if (!p) sl_oom();
    return p;
}
static inline void *sl_calloc(size_t n, size_t sz) {
    void *p = calloc(n ? n : 1, sz ? sz : 1);
    if (!p) sl_oom();
    return p;
}
static inline void *sl_realloc(void *p, size_t n) {
    void *q = realloc(p, n ? n : 1);
    if (!q) sl_oom();
    return q;
}
/* Session 47 (static analysis item 2): atoi() overflow is UB, and
 * its inputs here include crafted WinHelp .cnt values and help
 * macro arguments.  Same parse as atoi (leading space/sign, stop
 * at first non-digit, 0 if none) but clamped to int range. */
static inline int sl_atoi_clamped(const char *s) {
    if (!s) return 0;
    char *end = NULL;
    errno = 0;
    const long v = strtol(s, &end, 10);
    if (end == s) return 0;
    if (v > INT_MAX) return INT_MAX;
    if (v < INT_MIN) return INT_MIN;
    return (int)v;
}
static inline char *sl_strdup(const char *s) {
    size_t n = sl_size_add(strlen(s), 1);
    char *p = (char *)sl_malloc(n);
    memcpy(p, s, n);
    return p;
}

/* Generic vector macros. vec is a struct { T *data; size_t size, cap; } */
#define SL_VEC_INIT(vec) do { (vec).data = NULL; (vec).size = 0; (vec).cap = 0; } while (0)
#define SL_VEC_FREE(vec) do { free((vec).data); SL_VEC_INIT(vec); } while (0)
#define SL_VEC_CLEAR(vec) do { (vec).size = 0; } while (0)
#define SL_VEC_RESERVE(vec, want) do { \
    if ((size_t)(want) > (vec).cap) { \
        size_t sl_want_ = (size_t)(want); \
        size_t sl_nc_ = (vec).cap ? (vec).cap : 8; \
        /* Reject element counts whose byte size would wrap. */ \
        (void)sl_size_mul(sl_want_, sizeof (*(vec).data)); \
        while (sl_nc_ < sl_want_) \
            sl_nc_ = sl_nc_ > SIZE_MAX / 2 ? sl_want_ : sl_nc_ * 2; \
        (vec).data = sl_realloc((vec).data, \
                                sl_size_mul(sl_nc_, sizeof (*(vec).data))); \
        (vec).cap = sl_nc_; \
    } } while (0)
#define SL_VEC_PUSH(vec, item) do { \
    SL_VEC_RESERVE(vec, sl_size_add((vec).size, 1)); \
    (vec).data[(vec).size++] = (item); } while (0)
#define SL_VEC_RESIZE(vec, n) do { \
    SL_VEC_RESERVE(vec, (n)); \
    if ((size_t)(n) > (vec).size) \
        memset((vec).data + (vec).size, 0, \
               sl_size_mul((size_t)(n) - (vec).size, \
                           sizeof (*(vec).data))); \
    (vec).size = (size_t)(n); } while (0)
#define SL_VEC_ERASE(vec, idx) do { \
    size_t sl_i_ = (size_t)(idx); \
    if (sl_i_ + 1 < (vec).size) \
        memmove((vec).data + sl_i_, (vec).data + sl_i_ + 1, \
                sl_size_mul((vec).size - sl_i_ - 1, \
                            sizeof (*(vec).data))); \
    (vec).size--; } while (0)
#define SL_VEC_ASSIGN(dst, src) do { \
    SL_VEC_CLEAR(dst); SL_VEC_RESERVE(dst, (src).size); \
    if ((src).size) memcpy((dst).data, (src).data, \
                           sl_size_mul((src).size, \
                                       sizeof (*(dst).data))); \
    (dst).size = (src).size; } while (0)

/* Byte buffer (was std::vector<uint8_t> / Bytes). */
typedef struct {
    uint8_t *data;
    size_t size, cap;
} SlBytes;
static inline void sl_bytes_init(SlBytes *b) { SL_VEC_INIT(*b); }
static inline void sl_bytes_free(SlBytes *b) { SL_VEC_FREE(*b); }
static inline void sl_bytes_clear(SlBytes *b) { SL_VEC_CLEAR(*b); }
static inline void sl_bytes_push(SlBytes *b, uint8_t v) { SL_VEC_PUSH(*b, v); }
static inline void sl_bytes_append(SlBytes *b, const void *p, size_t n) {
    SL_VEC_RESERVE(*b, sl_size_add(b->size, n));
    if (n) memcpy(b->data + b->size, p, n);
    b->size += n;
}
static inline void sl_bytes_assign(SlBytes *dst, const SlBytes *src) {
    SL_VEC_ASSIGN(*dst, *src);
}
static inline void sl_bytes_resize(SlBytes *b, size_t n) { SL_VEC_RESIZE(*b, n); }

/* Owned string (was std::string). data is NUL-terminated when non-NULL. */
typedef struct {
    char *data;
    size_t size, cap;
} SlString;
static inline void sl_string_init(SlString *s) { s->data = NULL; s->size = 0; s->cap = 0; }
static inline void sl_string_free(SlString *s) { free(s->data); sl_string_init(s); }
static inline const char *sl_string_cstr(const SlString *s) {
    return s->data ? s->data : "";
}
static inline bool sl_string_empty(const SlString *s) { return s->size == 0; }
static inline void sl_string_reserve(SlString *s, size_t want) {
    const size_t need = sl_size_add(want, 1); /* + NUL */
    if (need > s->cap) {
        size_t nc = s->cap ? s->cap : 16;
        while (nc < need)
            nc = nc > SIZE_MAX / 2 ? need : nc * 2;
        s->data = (char *)sl_realloc(s->data, nc);
        s->cap = nc;
    }
}
static inline void sl_string_assign_n(SlString *s, const char *p, size_t n) {
    sl_string_reserve(s, n);
    if (n) memcpy(s->data, p, n);
    s->data[n] = '\0';
    s->size = n;
}
static inline void sl_string_assign(SlString *s, const char *p) {
    sl_string_assign_n(s, p, strlen(p));
}
static inline void sl_string_append_n(SlString *s, const char *p, size_t n) {
    sl_string_reserve(s, sl_size_add(s->size, n));
    if (n) memcpy(s->data + s->size, p, n);
    s->size += n;
    s->data[s->size] = '\0';
}
static inline void sl_string_append(SlString *s, const char *p) {
    sl_string_append_n(s, p, strlen(p));
}
static inline void sl_string_push(SlString *s, char c) {
    sl_string_append_n(s, &c, 1);
}
static inline void sl_string_clear(SlString *s) {
    s->size = 0;
    if (s->data) s->data[0] = '\0';
}
static inline bool sl_string_eq(const SlString *a, const char *b) {
    return strcmp(sl_string_cstr(a), b) == 0;
}


#include "iso9660.h"

/* ---- UTF-8 path file I/O (RC1 blocker fix) ----
 * All paths in the port are UTF-8.  On Windows the ANSI CRT
 * functions (fopen/remove/rename/_stat/_findfirst) interpret them
 * in the system code page, so a save under e.g. "my save é.LIF"
 * failed or created a mojibake name.  These wrappers convert to
 * UTF-16 and use the wide CRT entry points on Windows; on POSIX
 * they are the plain calls.  Conversion is hand-rolled (no
 * windows.h in this header) and rejects invalid UTF-8. */
#ifdef _WIN32
static inline wchar_t *sl_utf8_to_wide(const char *s) {
    size_t cap = strlen(s) + 1, n = 0;
    wchar_t *out = (wchar_t *)sl_malloc(sl_size_mul(cap, sizeof *out));
    const unsigned char *p = (const unsigned char *)s;
    while (*p) {
        uint32_t cp;
        if (*p < 0x80) {
            cp = *p++;
        } else if ((*p & 0xe0) == 0xc0 && (p[1] & 0xc0) == 0x80) {
            cp = ((uint32_t)(*p & 0x1f) << 6) | (p[1] & 0x3f);
            if (cp < 0x80) goto invalid;
            p += 2;
        } else if ((*p & 0xf0) == 0xe0 && (p[1] & 0xc0) == 0x80 &&
                   (p[2] & 0xc0) == 0x80) {
            cp = ((uint32_t)(*p & 0x0f) << 12) |
                 ((uint32_t)(p[1] & 0x3f) << 6) | (p[2] & 0x3f);
            if (cp < 0x800 || (cp >= 0xd800 && cp <= 0xdfff))
                goto invalid;
            p += 3;
        } else if ((*p & 0xf8) == 0xf0 && (p[1] & 0xc0) == 0x80 &&
                   (p[2] & 0xc0) == 0x80 && (p[3] & 0xc0) == 0x80) {
            cp = ((uint32_t)(*p & 0x07) << 18) |
                 ((uint32_t)(p[1] & 0x3f) << 12) |
                 ((uint32_t)(p[2] & 0x3f) << 6) | (p[3] & 0x3f);
            if (cp < 0x10000 || cp > 0x10ffff) goto invalid;
            p += 4;
        } else {
            goto invalid;
        }
        if (cp < 0x10000) {
            out[n++] = (wchar_t)cp;
        } else {
            cp -= 0x10000;
            out[n++] = (wchar_t)(0xd800 + (cp >> 10));
            out[n++] = (wchar_t)(0xdc00 + (cp & 0x3ff));
        }
    }
    out[n] = 0;
    return out;
invalid:
    free(out);
    return NULL;
}
/* Wide (UTF-16) name -> UTF-8 SlString; false on lone surrogates. */
static inline bool sl_wide_to_utf8(const wchar_t *w, SlString *out) {
    sl_string_clear(out);
    for (; *w; ++w) {
        uint32_t cp = (uint32_t)*w;
        char buf[4];
        int len;
        if (cp >= 0xd800 && cp <= 0xdbff) {
            uint32_t lo = (uint32_t)w[1];
            if (lo < 0xdc00 || lo > 0xdfff) return false;
            cp = 0x10000 + ((cp - 0xd800) << 10) + (lo - 0xdc00);
            ++w;
        } else if (cp >= 0xdc00 && cp <= 0xdfff) {
            return false;
        }
        if (cp < 0x80) {
            buf[0] = (char)cp; len = 1;
        } else if (cp < 0x800) {
            buf[0] = (char)(0xc0 | (cp >> 6));
            buf[1] = (char)(0x80 | (cp & 0x3f)); len = 2;
        } else if (cp < 0x10000) {
            buf[0] = (char)(0xe0 | (cp >> 12));
            buf[1] = (char)(0x80 | ((cp >> 6) & 0x3f));
            buf[2] = (char)(0x80 | (cp & 0x3f)); len = 3;
        } else {
            buf[0] = (char)(0xf0 | (cp >> 18));
            buf[1] = (char)(0x80 | ((cp >> 12) & 0x3f));
            buf[2] = (char)(0x80 | ((cp >> 6) & 0x3f));
            buf[3] = (char)(0x80 | (cp & 0x3f)); len = 4;
        }
        sl_string_append_n(out, buf, (size_t)len);
    }
    return true;
}
#endif /* _WIN32 */

static inline FILE *sl_fopen(const char *path, const char *mode) {
    if (sl_iso_is_virtual(path)) return NULL; /* image is read-only */
#ifdef _WIN32
    wchar_t *wpath = sl_utf8_to_wide(path);
    wchar_t *wmode = sl_utf8_to_wide(mode);
    FILE *f = (wpath && wmode) ? _wfopen(wpath, wmode) : NULL;
    free(wpath);
    free(wmode);
    return f;
#else
    return fopen(path, mode);
#endif
}
static inline int sl_remove(const char *path) {
    if (sl_iso_is_virtual(path)) return -1; /* image is read-only */
#ifdef _WIN32
    wchar_t *wpath = sl_utf8_to_wide(path);
    int rc = wpath ? _wremove(wpath) : -1;
    free(wpath);
    return rc;
#else
    return remove(path);
#endif
}
static inline int sl_rename(const char *from, const char *to) {
    if (sl_iso_is_virtual(from) || sl_iso_is_virtual(to)) return -1;
#ifdef _WIN32
    wchar_t *wfrom = sl_utf8_to_wide(from);
    wchar_t *wto = sl_utf8_to_wide(to);
    int rc = (wfrom && wto) ? _wrename(wfrom, wto) : -1;
    free(wfrom);
    free(wto);
    return rc;
#else
    return rename(from, to);
#endif
}
static inline bool sl_path_exists(const char *path) {
    if (sl_iso_is_virtual(path)) return sl_iso_stat(path, NULL, NULL);
#ifdef _WIN32
    wchar_t *wpath = sl_utf8_to_wide(path);
    struct _stat st;
    bool ok = wpath && _wstat(wpath, &st) == 0;
    free(wpath);
    return ok;
#else
    struct stat st;
    return stat(path, &st) == 0;
#endif
}
static inline bool sl_path_is_dir(const char *path) {
    if (sl_iso_is_virtual(path)) {
        bool is_dir = false;
        return sl_iso_stat(path, &is_dir, NULL) && is_dir;
    }
#ifdef _WIN32
    wchar_t *wpath = sl_utf8_to_wide(path);
    struct _stat st;
    bool ok = wpath && _wstat(wpath, &st) == 0 &&
              (st.st_mode & _S_IFDIR) != 0;
    free(wpath);
    return ok;
#else
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
#endif
}
static inline bool sl_path_is_regular_file(const char *path) {
    if (sl_iso_is_virtual(path)) {
        bool is_dir = true;
        return sl_iso_stat(path, &is_dir, NULL) && !is_dir;
    }
#ifdef _WIN32
    wchar_t *wpath = sl_utf8_to_wide(path);
    struct _stat st;
    bool ok = wpath && _wstat(wpath, &st) == 0 &&
              (st.st_mode & _S_IFMT) == _S_IFREG;
    free(wpath);
    return ok;
#else
    struct stat st;
    return stat(path, &st) == 0 && S_ISREG(st.st_mode);
#endif
}

/* Parent directory of path into initialised out ("." when the path
 * has no separator; "" for "/name" or "\name").  RC1 blocker fix:
 * split on the last '/' OR '\' -- a Windows --data path such as
 * "...\SIMLIFE\GAMES\BREMSBIZ.LIF" previously yielded "." so
 * WINGALF was never found and panels/menu/tiles never loaded. */
static inline void sl_parent_dir(const char *path, SlString *out) {
    const char *slash = strrchr(path, '/');
    const char *backslash = strrchr(path, '\\');
    if (backslash && (!slash || backslash > slash)) slash = backslash;
    if (slash == NULL) {
        sl_string_assign(out, ".");
    } else {
        sl_string_assign_n(out, path, (size_t)(slash - path));
    }
}

/* File helpers (was std::ifstream/ofstream/filesystem reads).
 * Session 17 hunt 5 (data integrity): reads are capped (largest
 * shipped file is WINGALF.DAT at ~1.1 MB; 64 MiB is generous) so a
 * special file such as /dev/zero cannot grow the buffer without
 * bound, and directory reads fail via ferror. */
#define SL_READ_FILE_MAX ((size_t)64 * 1024 * 1024)
static inline bool sl_read_file(const char *path, SlBytes *out) {
    FILE *f;
    if (sl_iso_is_virtual(path)) return sl_iso_read(path, out);
    f = sl_fopen(path, "rb");
    if (!f) return false;
    sl_bytes_clear(out);
    uint8_t buf[8192];
    size_t n;
    bool ok = true;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) {
        if (out->size + n > SL_READ_FILE_MAX) { ok = false; break; }
        sl_bytes_append(out, buf, n);
    }
    if (ferror(f) != 0) ok = false;
    fclose(f);
    if (!ok) { sl_bytes_clear(out); return false; }
    /* SZDD installer payloads decompress transparently, so an
     * extracted installer directory works like the disc image.
     * A file carrying the full SZDD magic but a truncated or
     * malformed header is a damaged installer payload, not a
     * plain file: fail instead of handing raw header bytes to
     * the parsers (session 23 item 7). */
    if (sl_szdd_has_magic(out->data, out->size) &&
        !sl_szdd_is_compressed(out->data, out->size)) {
        sl_bytes_clear(out);
        return false;
    }
    if (sl_szdd_is_compressed(out->data, out->size)) {
        SlBytes plain;
        sl_bytes_init(&plain);
        ok = sl_szdd_decompress(out->data, out->size, &plain);
        sl_bytes_free(out);
        *out = plain;
    }
    return ok;
}
/* ASCII-only case folding (DOS filenames, INI keys and menu
 * mnemonics are ASCII).  The ctype.h functions must not be used
 * for these: the SDL window backend calls setlocale(LC_ALL, ""),
 * and under e.g. tr_TR.UTF-8 glibc toupper('i') == 'i' and
 * tolower('I') == 'I', so ".lif" stopped matching ".LIF" and
 * "SIMLIFE" stopped matching "SimLife" (session 23 item 8,
 * locale matrix).  Bytes >= 0x80 pass through unchanged. */
static inline unsigned char sl_ascii_tolower(unsigned char c) {
    return (c >= 'A' && c <= 'Z') ? (unsigned char)(c + 32) : c;
}
static inline unsigned char sl_ascii_toupper(unsigned char c) {
    return (c >= 'a' && c <= 'z') ? (unsigned char)(c - 32) : c;
}
static inline bool sl_ascii_isalpha(unsigned char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}
static inline bool sl_ascii_isdigit(unsigned char c) {
    return c >= '0' && c <= '9';
}
/* ASCII case-insensitive equality (DOS filenames are ASCII). */
static inline bool sl_ascii_ieq(const char *a, const char *b) {
    for (;; ++a, ++b) {
        unsigned char ca = sl_ascii_tolower((unsigned char)*a);
        unsigned char cb = sl_ascii_tolower((unsigned char)*b);
        if (ca != cb) return false;
        if (ca == 0) return true;
    }
}
/* Join dir + name into out, resolving name case-insensitively
 * against dir's entries when the exact spelling is absent
 * (hunt 5: a lowercased extraction of the disc -- simlife/games/
 * bremsbiz.lif, wingalf.dat -- must load on Linux exactly as the
 * uppercase original does; DOS/Win16 lookup was case-insensitive).
 * Exact match wins; otherwise the lexicographically first
 * case-insensitive match, for determinism.  Returns true when an
 * entry was found; out always holds the joined path (the plain
 * join when nothing matched, so fopen reports the failure). */
/* sl_join_ci against a mounted disc image (virtual dir). */
typedef struct {
    const char *name;
    SlString best;
    bool found;
    bool exact;
} SlIsoJoinCtx;
static inline void sl_iso_join_cb(const char *entry, bool is_dir,
                                  void *ctx_) {
    SlIsoJoinCtx *ctx = (SlIsoJoinCtx *)ctx_;
    (void)is_dir;
    if (ctx->exact) return;
    if (strcmp(entry, ctx->name) == 0) {
        sl_string_assign(&ctx->best, entry);
        ctx->found = true;
        ctx->exact = true;
    } else if (sl_ascii_ieq(entry, ctx->name) &&
               (!ctx->found ||
                strcmp(entry, sl_string_cstr(&ctx->best)) < 0)) {
        sl_string_assign(&ctx->best, entry);
        ctx->found = true;
    } else if (!ctx->found && entry[0] == '_' && ctx->name[0] &&
               sl_ascii_ieq(entry + 1, ctx->name + 1)) {
        /* SZDD installer naming (_INGALF.DAT). */
        sl_string_assign(&ctx->best, entry);
        ctx->found = true;
    }
}
static inline bool sl_join_ci_iso(const char *dir, const char *name,
                                  SlString *out) {
    SlIsoJoinCtx ctx;
    ctx.name = name;
    ctx.found = false;
    ctx.exact = false;
    sl_string_init(&ctx.best);
    sl_iso_list(dir, sl_iso_join_cb, &ctx);
    sl_string_assign(out, dir);
    if (out->size > 0 && out->data[out->size - 1] != '/')
        sl_string_push(out, '/');
    sl_string_append(out,
                     ctx.found ? sl_string_cstr(&ctx.best) : name);
    sl_string_free(&ctx.best);
    return ctx.found;
}
/* SZDD installer naming match: _INGALF.DAT for WINGALF.DAT. */
static inline bool sl_szdd_name_match(const char *entry,
                                      const char *name) {
    return entry[0] == '_' && name[0] != 0 &&
           sl_ascii_ieq(entry + 1, name + 1);
}
static inline bool sl_join_ci(const char *dir, const char *name,
                              SlString *out) {
    SlString best;
    if (sl_iso_is_virtual(dir)) return sl_join_ci_iso(dir, name, out);
    bool found = false;
    sl_string_init(&best);
    sl_string_assign(out, dir);
    if (out->size > 0 && out->data[out->size - 1] != '/' &&
        out->data[out->size - 1] != '\\')
        sl_string_push(out, '/');
    sl_string_append(out, name);
#ifdef _WIN32
    {
        SlString pattern;
        struct _wfinddata_t fd;
        intptr_t h;
        wchar_t *wpattern;
        sl_string_init(&pattern);
        sl_string_assign(&pattern, dir);
        sl_string_append(&pattern, "/*");
        wpattern = sl_utf8_to_wide(sl_string_cstr(&pattern));
        sl_string_free(&pattern);
        h = wpattern ? _wfindfirst(wpattern, &fd) : -1;
        free(wpattern);
        if (h != -1) {
            do {
                SlString entry;
                sl_string_init(&entry);
                if (!sl_wide_to_utf8(fd.name, &entry)) {
                    sl_string_free(&entry);
                    continue;
                }
                if (strcmp(sl_string_cstr(&entry), name) == 0) {
                    sl_string_assign(&best, sl_string_cstr(&entry));
                    found = true;
                    sl_string_free(&entry);
                    break;
                }
                if (sl_ascii_ieq(sl_string_cstr(&entry), name) &&
                    (!found ||
                     strcmp(sl_string_cstr(&entry),
                            sl_string_cstr(&best)) < 0)) {
                    sl_string_assign(&best, sl_string_cstr(&entry));
                    found = true;
                } else if (!found &&
                           sl_szdd_name_match(
                               sl_string_cstr(&entry), name)) {
                    sl_string_assign(&best, sl_string_cstr(&entry));
                    found = true;
                }
                sl_string_free(&entry);
            } while (_wfindnext(h, &fd) == 0);
            _findclose(h);
        }
    }
#else
    {
        DIR *d = opendir(dir);
        if (d) {
            struct dirent *e;
            while ((e = readdir(d)) != NULL) {
                if (strcmp(e->d_name, name) == 0) {
                    sl_string_assign(&best, e->d_name);
                    found = true;
                    break;
                }
                if (sl_ascii_ieq(e->d_name, name) &&
                    (!found ||
                     strcmp(e->d_name, sl_string_cstr(&best)) < 0)) {
                    sl_string_assign(&best, e->d_name);
                    found = true;
                } else if (!found &&
                           sl_szdd_name_match(e->d_name, name)) {
                    sl_string_assign(&best, e->d_name);
                    found = true;
                }
            }
            closedir(d);
        }
    }
#endif
    if (found) {
        sl_string_assign(out, dir);
        if (out->size > 0 && out->data[out->size - 1] != '/' &&
            out->data[out->size - 1] != '\\')
            sl_string_push(out, '/');
        sl_string_append(out, sl_string_cstr(&best));
    }
    sl_string_free(&best);
    return found;
}

/* ---- Game-root auto-detection (session 22, any Windows pressing)
 * A game root is a directory holding WINGALF.DAT (or the SZDD
 * _INGALF.DAT), SIMLIFEW.EXE/_IMLIFEW.EXE, and/or .LIF worlds
 * (directly or in GAMES/).  sl_find_game_root searches downward
 * (BFS, depth <= 4, <= 1024 dirs) from a real or virtual (disc
 * image / floppy) directory, so nested/flat/installer layouts
 * all resolve with zero manual extraction.  Best score wins;
 * ties break shallowest, then lexicographic, for determinism. */
typedef void (*SlDirEntryCb)(const char *name, bool is_dir,
                             void *ctx);
static inline bool sl_list_dir(const char *dir, SlDirEntryCb cb,
                               void *ctx) {
    if (sl_iso_is_virtual(dir)) return sl_iso_list(dir, cb, ctx);
#ifdef _WIN32
    {
        SlString pattern;
        struct _wfinddata_t fd;
        intptr_t h;
        wchar_t *wpattern;
        bool any = false;
        sl_string_init(&pattern);
        sl_string_assign(&pattern, dir);
        sl_string_append(&pattern, "/*");
        wpattern = sl_utf8_to_wide(sl_string_cstr(&pattern));
        sl_string_free(&pattern);
        h = wpattern ? _wfindfirst(wpattern, &fd) : -1;
        free(wpattern);
        if (h == -1) return false;
        do {
            SlString entry;
            sl_string_init(&entry);
            if (sl_wide_to_utf8(fd.name, &entry) &&
                strcmp(sl_string_cstr(&entry), ".") != 0 &&
                strcmp(sl_string_cstr(&entry), "..") != 0) {
                cb(sl_string_cstr(&entry),
                   (fd.attrib & _A_SUBDIR) != 0, ctx);
                any = true;
            }
            sl_string_free(&entry);
        } while (_wfindnext(h, &fd) == 0);
        _findclose(h);
        return any;
    }
#else
    {
        DIR *d = opendir(dir);
        struct dirent *e;
        if (!d) return false;
        while ((e = readdir(d)) != NULL) {
            if (strcmp(e->d_name, ".") == 0 ||
                strcmp(e->d_name, "..") == 0)
                continue;
            SlString full;
            sl_string_init(&full);
            sl_string_assign(&full, dir);
            if (full.size && full.data[full.size - 1] != '/')
                sl_string_push(&full, '/');
            sl_string_append(&full, e->d_name);
            cb(e->d_name, sl_path_is_dir(sl_string_cstr(&full)),
               ctx);
            sl_string_free(&full);
        }
        closedir(d);
        return true;
    }
#endif
}
static inline bool sl_name_has_ext_ci(const char *name,
                                      const char *ext) {
    size_t n = strlen(name), e = strlen(ext);
    return n > e && sl_ascii_ieq(name + n - e, ext);
}
typedef struct {
    int score;
    bool has_games_dir;
} SlRootScoreCtx;
static inline void sl_root_score_cb(const char *name, bool is_dir,
                                    void *ctx_) {
    SlRootScoreCtx *ctx = (SlRootScoreCtx *)ctx_;
    if (is_dir) {
        if (sl_ascii_ieq(name, "GAMES")) ctx->has_games_dir = true;
        return;
    }
    if (sl_ascii_ieq(name, "WINGALF.DAT") ||
        sl_ascii_ieq(name, "_INGALF.DAT"))
        ctx->score += 4;
    else if (sl_ascii_ieq(name, "WINGALF.NDX") ||
             sl_ascii_ieq(name, "_INGALF.NDX"))
        ctx->score += 2;
    else if (sl_ascii_ieq(name, "SIMLIFEW.EXE") ||
             sl_ascii_ieq(name, "_IMLIFEW.EXE"))
        ctx->score += 2;
    else if (sl_name_has_ext_ci(name, ".LIF"))
        ctx->score += 1;
}
static inline int sl_game_root_score(const char *dir) {
    SlRootScoreCtx ctx;
    ctx.score = 0;
    ctx.has_games_dir = false;
    if (!sl_list_dir(dir, sl_root_score_cb, &ctx)) return -1;
    if (ctx.has_games_dir) {
        SlString games;
        SlRootScoreCtx sub;
        sl_string_init(&games);
        sl_join_ci(dir, "GAMES", &games);
        sub.score = 0;
        sub.has_games_dir = false;
        if (sl_list_dir(sl_string_cstr(&games), sl_root_score_cb,
                        &sub) &&
            sub.score > 0)
            ctx.score += 2;
        sl_string_free(&games);
    }
    return ctx.score;
}
typedef struct {
    SlString *names;
    bool *is_dirs;
    size_t size, cap;
} SlEntryVec;
static inline void sl_entry_vec_cb(const char *name, bool is_dir,
                                   void *ctx_) {
    SlEntryVec *v = (SlEntryVec *)ctx_;
    if (v->size == v->cap) {
        v->cap = v->cap ? sl_size_mul(v->cap, 2) : 16;
        v->names = (SlString *)sl_realloc(
            v->names, sl_size_mul(v->cap, sizeof *v->names));
        v->is_dirs = (bool *)sl_realloc(
            v->is_dirs, sl_size_mul(v->cap, sizeof *v->is_dirs));
    }
    sl_string_init(&v->names[v->size]);
    sl_string_assign(&v->names[v->size], name);
    v->is_dirs[v->size] = is_dir;
    v->size++;
}
static inline void sl_entry_vec_free(SlEntryVec *v) {
    for (size_t i = 0; i < v->size; i++) sl_string_free(&v->names[i]);
    free(v->names);
    free(v->is_dirs);
    v->names = NULL;
    v->is_dirs = NULL;
    v->size = v->cap = 0;
}
/* Join dir + entry name (entry as listed). */
static inline void sl_join_entry(const char *dir, const char *name,
                                 SlString *out) {
    sl_string_assign(out, dir);
    if (out->size && out->data[out->size - 1] != '/' &&
        out->data[out->size - 1] != '\\')
        sl_string_push(out, '/');
    sl_string_append(out, name);
}
static inline bool sl_find_game_root(const char *start,
                                     SlString *out) {
    /* BFS queue of (path, depth). */
    SlString *queue = NULL;
    int *depths = NULL;
    size_t qsize = 0, qcap = 0, qhead = 0;
    int best_score = 0, best_depth = 99;
    bool found = false;
    sl_string_clear(out);
    if (!sl_path_is_dir(start)) return false;
#define SL_ROOT_PUSH(p, d)                                              \
    do {                                                                \
        if (qsize == qcap) {                                            \
            qcap = qcap ? sl_size_mul(qcap, 2) : 32;                    \
            queue = (SlString *)sl_realloc(                             \
                queue, sl_size_mul(qcap, sizeof *queue));               \
            depths = (int *)sl_realloc(                                 \
                depths, sl_size_mul(qcap, sizeof *depths));             \
        }                                                               \
        sl_string_init(&queue[qsize]);                                  \
        sl_string_assign(&queue[qsize], (p));                           \
        depths[qsize] = (d);                                            \
        qsize++;                                                        \
    } while (0)
    SL_ROOT_PUSH(start, 0);
    while (qhead < qsize && qhead < 1024) {
        const char *dir = sl_string_cstr(&queue[qhead]);
        int depth = depths[qhead];
        int score = sl_game_root_score(dir);
        if (score > 0 &&
            (score > best_score ||
             (score == best_score && depth < best_depth) ||
             (score == best_score && depth == best_depth &&
              strcmp(dir, sl_string_cstr(out)) < 0))) {
            best_score = score;
            best_depth = depth;
            sl_string_assign(out, dir);
            found = true;
        }
        if (depth < 4) {
            SlEntryVec entries;
            memset(&entries, 0, sizeof entries);
            if (sl_list_dir(dir, sl_entry_vec_cb, &entries)) {
                /* Deterministic order: simple insertion sort. */
                for (size_t i = 1; i < entries.size; i++) {
                    size_t j = i;
                    while (j > 0 &&
                           strcmp(sl_string_cstr(
                                      &entries.names[j - 1]),
                                  sl_string_cstr(
                                      &entries.names[j])) > 0) {
                        SlString tmp = entries.names[j - 1];
                        bool td = entries.is_dirs[j - 1];
                        entries.names[j - 1] = entries.names[j];
                        entries.is_dirs[j - 1] = entries.is_dirs[j];
                        entries.names[j] = tmp;
                        entries.is_dirs[j] = td;
                        j--;
                    }
                }
                for (size_t i = 0; i < entries.size; i++) {
                    if (!entries.is_dirs[i]) continue;
                    SlString child;
                    sl_string_init(&child);
                    sl_join_entry(dir,
                                  sl_string_cstr(&entries.names[i]),
                                  &child);
                    SL_ROOT_PUSH(sl_string_cstr(&child), depth + 1);
                    sl_string_free(&child);
                }
            }
            sl_entry_vec_free(&entries);
        }
        qhead++;
    }
#undef SL_ROOT_PUSH
    for (size_t i = 0; i < qsize; i++) sl_string_free(&queue[i]);
    free(queue);
    free(depths);
    return found;
}

/* ---- Atomic file replacement (hunt 5; session 23 item 7) ----
 * Write via a temp file in the same directory + rename, so a
 * short write / disk-full / killed process cannot truncate or
 * corrupt an existing file at path (the save path once used
 * fopen("wb") directly; RLIMIT_FSIZE left an 8 KiB stub where
 * a good save had been).
 *
 * Item 7 fault injection found the temp name itself was the
 * weak point: it was the predictable "<path>.sl-tmp-<pid>"
 * opened with fopen("wb"), so a pre-planted symlink at that
 * name was followed (its target truncated and overwritten,
 * and the save then became a symlink to the victim), a
 * pre-existing temp file was truncated, and the replaced
 * file's permissions were lost (0600 save came back 0660).
 * The temp file is now created O_EXCL under a unique name
 * (pre-planted names are skipped, never followed or
 * truncated), the destination's permission bits are carried
 * over before any data is written, the data is flushed and
 * fsynced before the rename (delayed-allocation ENOSPC
 * surfaces while the old file is still intact), and the
 * temp path is verified to still be the file we created
 * before committing or discarding it (a temp swapped or
 * removed mid-write fails cleanly instead of renaming a
 * stranger's file over the save).  Errors carry the OS
 * reason (disk full vs permission vs vanished directory),
 * not just the path.
 *
 * Refusals, by design: a destination that exists and is not
 * a regular file (device such as /dev/full, fifo, directory,
 * symlink) is never renamed over -- name the real path.
 * On Windows rename cannot overwrite, so the destination is
 * removed first (a brief non-atomic window there, still no
 * partial content) and permission bits/ACLs are not carried
 * over.  The parent directory is fsynced after the rename
 * on POSIX, best-effort (some filesystems refuse). */
static inline void sl_io_error(SlString *error, const char *what,
                               const char *path, int err) {
    if (!error) return;
    sl_string_assign(error, what);
    sl_string_append(error, " '");
    sl_string_append(error, path ? path : "");
    sl_string_append(error, "'");
    if (err != 0) {
        sl_string_append(error, ": ");
        sl_string_append(error, strerror(err));
    }
}

/* A temp sibling created by sl_temp_sibling_open.  dev/ino
 * identify the created file on POSIX (0 on Windows, where
 * the check is skipped); path is owned by the caller. */
typedef struct {
    SlString path;
    uint64_t dev;
    uint64_t ino;
} SlTempSibling;
static inline void sl_temp_sibling_init(SlTempSibling *t) {
    sl_string_init(&t->path);
    t->dev = 0;
    t->ino = 0;
}
static inline void sl_temp_sibling_free(SlTempSibling *t) {
    sl_string_free(&t->path);
    t->dev = 0;
    t->ino = 0;
}

/* Create a unique temp file beside path (same directory, so
 * the commit rename stays on one filesystem) and open it
 * for binary writing.  NULL on failure with *error set
 * (error may be NULL).  The caller closes the FILE, then
 * either sl_temp_sibling_commit or _discard. */
static inline FILE *sl_temp_sibling_open(const char *path,
                                         SlTempSibling *tmp,
                                         SlString *error) {
    static unsigned counter = 0;
    bool dest_exists = false;
#ifndef _WIN32
    mode_t dest_mode = 0;
    struct stat st;
    if (sl_iso_is_virtual(path)) {
        sl_io_error(error, "cannot write to disc image path",
                    path, 0);
        return NULL;
    }
    if (lstat(path, &st) == 0) {
        if (!S_ISREG(st.st_mode)) {
            sl_io_error(error,
                        "refusing to replace non-regular file",
                        path, 0);
            return NULL;
        }
        dest_exists = true;
        dest_mode = st.st_mode & 07777;
    } else if (errno != ENOENT && errno != ENOTDIR) {
        sl_io_error(error, "cannot inspect destination", path,
                    errno);
        return NULL;
    }
#else
    if (sl_iso_is_virtual(path)) {
        sl_io_error(error, "cannot write to disc image path",
                    path, 0);
        return NULL;
    }
    {
        wchar_t *wpath = sl_utf8_to_wide(path);
        struct _stat st;
        if (wpath && _wstat(wpath, &st) == 0) {
            if ((st.st_mode & _S_IFMT) != _S_IFREG) {
                free(wpath);
                sl_io_error(error,
                            "refusing to replace non-regular "
                            "file",
                            path, 0);
                return NULL;
            }
            dest_exists = true;
        }
        free(wpath);
    }
#endif
    if (counter == 0) {
        /* Seed so temp names are not trivially predictable;
         * O_EXCL is the actual protection. */
        counter = (unsigned)time(NULL) * 2654435761u ^
#ifdef _WIN32
                  (unsigned)_getpid() * 40503u;
#else
                  (unsigned)getpid() * 40503u;
#endif
        if (counter == 0) counter = 1;
    }
    for (int attempt = 0; attempt < 128; ++attempt) {
        char suffix[64];
        int fd;
        snprintf(suffix, sizeof suffix, ".sl-tmp-%ld-%u",
#ifdef _WIN32
                 (long)_getpid(),
#else
                 (long)getpid(),
#endif
                 counter++);
        sl_string_assign(&tmp->path, path);
        sl_string_append(&tmp->path, suffix);
#ifdef _WIN32
        {
            wchar_t *wtmp =
                sl_utf8_to_wide(sl_string_cstr(&tmp->path));
            fd = wtmp ? _wopen(wtmp,
                               _O_CREAT | _O_EXCL | _O_WRONLY |
                                   _O_BINARY,
                               _S_IREAD | _S_IWRITE)
                      : -1;
            free(wtmp);
        }
#else
        fd = open(sl_string_cstr(&tmp->path),
                  O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0666);
#endif
        if (fd < 0) {
            if (errno == EEXIST) continue; /* pre-planted name */
            sl_io_error(error,
                        "cannot create temporary file beside",
                        path, errno);
            return NULL;
        }
#ifndef _WIN32
        {
            struct stat tst;
            if (fstat(fd, &tst) != 0) {
                int e = errno;
                close(fd);
                sl_remove(sl_string_cstr(&tmp->path));
                sl_io_error(error,
                            "cannot inspect temporary file for",
                            path, e);
                return NULL;
            }
            tmp->dev = (uint64_t)tst.st_dev;
            tmp->ino = (uint64_t)tst.st_ino;
            /* Carry the old file's permissions over before
             * writing any data into the temp file. */
            if (dest_exists && fchmod(fd, dest_mode) != 0) {
                int e = errno;
                close(fd);
                sl_remove(sl_string_cstr(&tmp->path));
                sl_io_error(error,
                            "cannot set permissions on "
                            "temporary file for",
                            path, e);
                return NULL;
            }
        }
#else
        (void)dest_exists;
        tmp->dev = 0;
        tmp->ino = 0;
#endif
        {
            FILE *f =
#ifdef _WIN32
                _fdopen(fd, "wb");
#else
                fdopen(fd, "wb");
#endif
            if (!f) {
                int e = errno;
#ifdef _WIN32
                _close(fd);
#else
                close(fd);
#endif
                sl_remove(sl_string_cstr(&tmp->path));
                sl_io_error(error,
                            "cannot open temporary file for",
                            path, e);
                return NULL;
            }
            return f;
        }
    }
    sl_io_error(error,
                "cannot create temporary file beside (too many "
                "name collisions)",
                path, EEXIST);
    return NULL;
}

/* True when the temp path still names the file we created
 * (POSIX); always true on Windows (no inode check there). */
static inline bool sl_temp_sibling_intact(
    const SlTempSibling *tmp) {
#ifdef _WIN32
    (void)tmp;
    return true;
#else
    struct stat st;
    return lstat(sl_string_cstr(&tmp->path), &st) == 0 &&
           S_ISREG(st.st_mode) &&
           (uint64_t)st.st_dev == tmp->dev &&
           (uint64_t)st.st_ino == tmp->ino;
#endif
}

/* Remove the temp file, but only if it is still ours: a
 * swapped-in stranger's file is left alone. */
static inline void sl_temp_sibling_discard(
    const SlTempSibling *tmp) {
    if (sl_temp_sibling_intact(tmp))
        sl_remove(sl_string_cstr(&tmp->path));
}

/* Rename the (closed) temp file over path.  False with
 * *error set on failure; the temp file is left in place
 * for the caller to discard, and any existing file at path
 * is untouched (except the Windows remove-first window). */
static inline bool sl_temp_sibling_commit(
    const SlTempSibling *tmp, const char *path,
    SlString *error) {
    if (!sl_temp_sibling_intact(tmp)) {
        sl_io_error(error,
                    "temporary file vanished or was replaced "
                    "while writing",
                    path, 0);
        return false;
    }
#ifndef _WIN32
    {
        struct stat st;
        if (lstat(path, &st) == 0 && !S_ISREG(st.st_mode)) {
            sl_io_error(error,
                        "refusing to replace non-regular file",
                        path, 0);
            return false;
        }
    }
#else
    /* _wrename cannot overwrite an existing file. */
    if (sl_path_exists(path) && sl_remove(path) != 0) {
        sl_io_error(error, "cannot replace", path, errno);
        return false;
    }
#endif
    if (sl_rename(sl_string_cstr(&tmp->path), path) != 0) {
        sl_io_error(error, "cannot replace", path, errno);
        return false;
    }
#ifndef _WIN32
    /* Best-effort directory fsync so the rename itself is
     * durable; failure here does not undo a completed
     * replace, so it is not reported as a write failure. */
    {
        SlString parent;
        sl_string_init(&parent);
        sl_parent_dir(path, &parent);
        if (sl_string_empty(&parent))
            sl_string_assign(&parent, "/");
        int dfd = open(sl_string_cstr(&parent),
                       O_RDONLY | O_CLOEXEC);
        if (dfd >= 0) {
            (void)fsync(dfd);
            close(dfd);
        }
        sl_string_free(&parent);
    }
#endif
    return true;
}

/* Flush + fsync a temp stream before closing it, so a
 * disk-full that delayed allocation would otherwise report
 * after the rename is caught while the old file is intact.
 * Returns 0 or the errno.  Filesystems that cannot fsync
 * (EINVAL/ENOTSUP) are not a write failure. */
static inline int sl_temp_stream_sync(FILE *f) {
    if (fflush(f) != 0) return errno;
#ifdef _WIN32
    if (_commit(_fileno(f)) != 0) return errno;
#else
    if (fsync(fileno(f)) != 0 &&
        errno != EINVAL && errno != ENOTSUP &&
        errno != EOPNOTSUPP)
        return errno;
#endif
    return 0;
}

static inline bool sl_write_file_atomic_err(const char *path,
                                            const void *p,
                                            size_t n,
                                            SlString *error) {
    SlTempSibling tmp;
    FILE *f;
    int err = 0;
    sl_temp_sibling_init(&tmp);
    f = sl_temp_sibling_open(path, &tmp, error);
    if (!f) {
        sl_temp_sibling_free(&tmp);
        return false;
    }
    if (n > 0 && fwrite(p, 1, n, f) != n) err = errno;
    if (err == 0) err = sl_temp_stream_sync(f);
    if (fclose(f) != 0 && err == 0) err = errno;
    if (err != 0) {
        sl_io_error(error, "failed writing", path, err);
        sl_temp_sibling_discard(&tmp);
        sl_temp_sibling_free(&tmp);
        return false;
    }
    if (!sl_temp_sibling_commit(&tmp, path, error)) {
        sl_temp_sibling_discard(&tmp);
        sl_temp_sibling_free(&tmp);
        return false;
    }
    sl_temp_sibling_free(&tmp);
    return true;
}
static inline bool sl_write_file_atomic(const char *path,
                                        const void *p, size_t n) {
    return sl_write_file_atomic_err(path, p, n, NULL);
}
/* Direct (non-atomic) write: truncates path immediately, so
 * a disk-full mid-write destroys the previous content.
 * Only for scratch/test files; user artefacts (save, PPM,
 * WAV, profile) go through the atomic path above. */
static inline bool sl_write_file(const char *path, const void *p, size_t n) {
    FILE *f;
    if (sl_iso_is_virtual(path)) return false; /* read-only */
    f = sl_fopen(path, "wb");
    if (!f) return false;
    bool ok = n == 0 || fwrite(p, 1, n, f) == n;
    if (fclose(f) != 0) ok = false;
    return ok;
}
static inline bool sl_file_exists(const char *path) {
    FILE *f;
    if (sl_iso_is_virtual(path))
        return sl_path_is_regular_file(path);
    f = sl_fopen(path, "rb");
    if (!f) return false;
    fclose(f);
    return true;
}
/* Join dir + name into out (adds '/' if needed). Returns false if
 * the result would exceed cap. */
static inline bool sl_path_join(char *out, size_t cap, const char *dir,
                                const char *name) {
    size_t dl = strlen(dir);
    bool slash = dl > 0 && dir[dl - 1] != '/' && dir[dl - 1] != '\\';
    int n = snprintf(out, cap, "%s%s%s", dir, slash ? "/" : "", name);
    return n >= 0 && (size_t)n < cap;
}

static inline int sl_min_i(int a, int b) { return a < b ? a : b; }
static inline int sl_max_i(int a, int b) { return a > b ? a : b; }
static inline int32_t sl_min_i32(int32_t a, int32_t b) { return a < b ? a : b; }
static inline int32_t sl_max_i32(int32_t a, int32_t b) { return a > b ? a : b; }
static inline size_t sl_min_sz(size_t a, size_t b) { return a < b ? a : b; }
static inline size_t sl_max_sz(size_t a, size_t b) { return a > b ? a : b; }

/* std::popcount replacement (MSVC-compatible). */
static inline int sl_popcount_u32(uint32_t v) {
    int n = 0;
    while (v) { v &= v - 1; n++; }
    return n;
}

#endif /* SIMLIFE_C_UTIL_H */
