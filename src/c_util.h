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
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <io.h>
#include <process.h>
#include <sys/stat.h>
#include <wchar.h>
#else
#include <dirent.h>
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
static inline char *sl_strdup(const char *s) {
    size_t n = strlen(s) + 1;
    char *p = (char *)sl_malloc(n);
    memcpy(p, s, n);
    return p;
}

/* Generic vector macros. vec is a struct { T *data; size_t size, cap; } */
#define SL_VEC_INIT(vec) do { (vec).data = NULL; (vec).size = 0; (vec).cap = 0; } while (0)
#define SL_VEC_FREE(vec) do { free((vec).data); SL_VEC_INIT(vec); } while (0)
#define SL_VEC_CLEAR(vec) do { (vec).size = 0; } while (0)
#define SL_VEC_RESERVE(vec, want) do { \
    if ((want) > (vec).cap) { \
        size_t sl_nc_ = (vec).cap ? (vec).cap : 8; \
        while (sl_nc_ < (size_t)(want)) sl_nc_ *= 2; \
        (vec).data = sl_realloc((vec).data, sl_nc_ * sizeof *(vec).data); \
        (vec).cap = sl_nc_; \
    } } while (0)
#define SL_VEC_PUSH(vec, item) do { \
    SL_VEC_RESERVE(vec, (vec).size + 1); \
    (vec).data[(vec).size++] = (item); } while (0)
#define SL_VEC_RESIZE(vec, n) do { \
    SL_VEC_RESERVE(vec, (n)); \
    if ((size_t)(n) > (vec).size) \
        memset((vec).data + (vec).size, 0, \
               ((size_t)(n) - (vec).size) * sizeof *(vec).data); \
    (vec).size = (size_t)(n); } while (0)
#define SL_VEC_ERASE(vec, idx) do { \
    size_t sl_i_ = (size_t)(idx); \
    if (sl_i_ + 1 < (vec).size) \
        memmove((vec).data + sl_i_, (vec).data + sl_i_ + 1, \
                ((vec).size - sl_i_ - 1) * sizeof *(vec).data); \
    (vec).size--; } while (0)
#define SL_VEC_ASSIGN(dst, src) do { \
    SL_VEC_CLEAR(dst); SL_VEC_RESERVE(dst, (src).size); \
    if ((src).size) memcpy((dst).data, (src).data, \
                           (src).size * sizeof *(dst).data); \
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
    SL_VEC_RESERVE(*b, b->size + n);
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
    if (want + 1 > s->cap) {
        size_t nc = s->cap ? s->cap : 16;
        while (nc < want + 1) nc *= 2;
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
    sl_string_reserve(s, s->size + n);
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
    wchar_t *out = (wchar_t *)sl_malloc(cap * sizeof *out);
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
     * extracted installer directory works like the disc image. */
    if (sl_szdd_is_compressed(out->data, out->size)) {
        SlBytes plain;
        sl_bytes_init(&plain);
        ok = sl_szdd_decompress(out->data, out->size, &plain);
        sl_bytes_free(out);
        *out = plain;
    }
    return ok;
}
/* ASCII case-insensitive equality (DOS filenames are ASCII). */
static inline bool sl_ascii_ieq(const char *a, const char *b) {
    for (;; ++a, ++b) {
        unsigned char ca = (unsigned char)*a, cb = (unsigned char)*b;
        if (ca >= 'A' && ca <= 'Z') ca = (unsigned char)(ca + 32);
        if (cb >= 'A' && cb <= 'Z') cb = (unsigned char)(cb + 32);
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
        v->cap = v->cap ? v->cap * 2 : 16;
        v->names = (SlString *)sl_realloc(
            v->names, v->cap * sizeof *v->names);
        v->is_dirs =
            (bool *)sl_realloc(v->is_dirs, v->cap * sizeof *v->is_dirs);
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
            qcap = qcap ? qcap * 2 : 32;                                \
            queue = (SlString *)sl_realloc(queue,                       \
                                           qcap * sizeof *queue);       \
            depths = (int *)sl_realloc(depths, qcap * sizeof *depths);  \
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

/* Write via a temp file in the same directory + rename, so a
 * short write / disk-full / killed process cannot truncate or
 * corrupt an existing file at path (hunt 5: the save path used
 * fopen("wb") directly; RLIMIT_FSIZE left an 8 KiB stub where a
 * good save had been).  fclose is checked (buffered failures
 * surface there).  On failure the temp file is removed and any
 * existing file at path is untouched.  Notes: rename replaces a
 * symlink at path itself rather than following it; on Windows
 * rename cannot overwrite, so the destination is removed first
 * (a brief non-atomic window there, still no partial content). */
static inline bool sl_write_file_atomic(const char *path,
                                        const void *p, size_t n) {
    SlString tmp;
    if (sl_iso_is_virtual(path)) return false; /* read-only */
#ifndef _WIN32
    /* Refuse to rename over an existing non-regular file
     * (device, fifo, directory, symlink): rename would replace
     * the node itself.  A symlink save target must be named by
     * its real path. */
    {
        struct stat st;
        if (lstat(path, &st) == 0 && !S_ISREG(st.st_mode))
            return false;
    }
#endif
    FILE *f;
    bool ok;
    char suffix[40];
    sl_string_init(&tmp);
    sl_string_assign(&tmp, path);
#ifdef _WIN32
    snprintf(suffix, sizeof suffix, ".sl-tmp-%ld", (long)_getpid());
#else
    snprintf(suffix, sizeof suffix, ".sl-tmp-%ld", (long)getpid());
#endif
    sl_string_append(&tmp, suffix);
    f = sl_fopen(sl_string_cstr(&tmp), "wb");
    if (!f) { sl_string_free(&tmp); return false; }
    ok = n == 0 || fwrite(p, 1, n, f) == n;
    if (fclose(f) != 0) ok = false;
    if (ok) {
#ifdef _WIN32
        sl_remove(path);
#endif
        ok = sl_rename(sl_string_cstr(&tmp), path) == 0;
    }
    if (!ok) sl_remove(sl_string_cstr(&tmp));
    sl_string_free(&tmp);
    return ok;
}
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
