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
    if (!ok) sl_bytes_clear(out);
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
