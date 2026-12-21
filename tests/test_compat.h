/* Test-only portability shim (session 14, first real-MSVC build).
 *
 * Several tests walk a directory with POSIX dirent.h, which MSVC
 * does not provide; two also included <unistd.h> for rmdir.  On
 * _WIN32 this header supplies the exact subset the tests use --
 * DIR/opendir/readdir/closedir with dirent.d_name, plus rmdir --
 * over the MSVC CRT _findfirst/_findnext/_findclose/_rmdir, the
 * same equivalents src/shim/win16_shim.c uses for its own
 * list_directory.  Everywhere else it is a pass-through to the
 * real POSIX headers, so Linux behaviour is unchanged.
 *
 * readdir semantics match POSIX for test purposes: entries are
 * returned one per call (including "." and "..", which callers
 * skip themselves), NULL at end of directory. */
#ifndef SIMLIFE_TEST_COMPAT_H
#define SIMLIFE_TEST_COMPAT_H

#ifdef _WIN32

#include <direct.h>
#include <io.h>
#include <sys/stat.h>

/* MSVC sys/stat.h has _S_IFMT/_S_IFDIR/_S_IFREG but not the POSIX
 * S_ISDIR/S_ISREG test macros the tests use (src/ guards its own
 * uses into non-Windows branches; the tests did not). */
#ifndef S_ISDIR
#define S_ISDIR(m) (((m) & _S_IFMT) == _S_IFDIR)
#endif
#ifndef S_ISREG
#define S_ISREG(m) (((m) & _S_IFMT) == _S_IFREG)
#endif
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define rmdir _rmdir

struct dirent {
    char d_name[260];
};

typedef struct DIR {
    intptr_t handle;
    struct _finddata_t info;
    struct dirent entry;
    int first; /* _findfirst already loaded info */
} DIR;

static DIR *opendir(const char *path) {
    char pattern[1024];
    size_t len = strlen(path);
    DIR *d;
    if (len + 3 > sizeof pattern) return NULL;
    memcpy(pattern, path, len);
    if (len > 0 && pattern[len - 1] != '/' && pattern[len - 1] != '\\')
        pattern[len++] = '/';
    pattern[len++] = '*';
    pattern[len] = '\0';
    d = (DIR *)malloc(sizeof *d);
    if (!d) return NULL;
    d->handle = _findfirst(pattern, &d->info);
    if (d->handle == -1) {
        free(d);
        return NULL;
    }
    d->first = 1;
    return d;
}

static struct dirent *readdir(DIR *d) {
    if (!d->first && _findnext(d->handle, &d->info) != 0) return NULL;
    d->first = 0;
    strncpy(d->entry.d_name, d->info.name, sizeof d->entry.d_name - 1);
    d->entry.d_name[sizeof d->entry.d_name - 1] = '\0';
    return &d->entry;
}

static int closedir(DIR *d) {
    int rc = _findclose(d->handle);
    free(d);
    return rc;
}

#else /* !_WIN32 */

#include <dirent.h>
#include <unistd.h>

#endif /* _WIN32 */

#endif /* SIMLIFE_TEST_COMPAT_H */
