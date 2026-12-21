/* Session 23 item 7: fault injection.
 * Disk-full (RLIMIT_FSIZE), read-only save folder, vanishing /
 * permission changes mid-save, /dev/full, and truncated
 * ISO/BIN-CUE, FAT and SZDD images at sector/file/structural
 * boundaries must fail cleanly: no corruption of existing
 * files, no partial content, and an error naming the reason.
 * Synthetic only; no disc data.  The tmpfs disk-full and
 * unprivileged-user campaigns that need mount/user namespaces
 * are recorded in notes/session23_item7_faults.md; the cases
 * here are the portable regressions for the bugs they found:
 *  - predictable temp name followed a pre-planted symlink
 *    (victim overwritten, save became a symlink);
 *  - replaced file lost its permission bits;
 *  - PPM / one-shot WAV truncated the existing file before
 *    discovering the disk was full;
 *  - WavFileSink close reported success after a failed
 *    write, patching a header claiming unwritten frames;
 *  - truncated SZDD header (<14 bytes) read back as raw data;
 *  - FAT BPB arithmetic wrapped/underflowed and mounted
 *    garbage; a bad disk in a multi-disk folder was silently
 *    ignored; subdirectory chains were silently partial;
 *  - a failed mount destroyed the previously mounted image;
 *  - data-log mid-run write failure was forgiven at close.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "test_compat.h"
#ifndef _WIN32
#include <signal.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#endif
#include "c_util.h"
#include "dump.h"
#include "render.h"
#include "sound.h"

static int g_checks = 0, g_failures = 0;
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

static bool write_raw(const char *path, const void *data, size_t n) {
    FILE *f = fopen(path, "wb");
    bool ok;
    if (!f) return false;
    ok = n == 0 || fwrite(data, 1, n, f) == n;
    if (fclose(f) != 0) ok = false;
    return ok;
}
static bool file_equals(const char *path, const char *want) {
    SlBytes b;
    bool ok;
    sl_bytes_init(&b);
    ok = sl_read_file(path, &b) && b.size == strlen(want) &&
         memcmp(b.data, want, b.size) == 0;
    sl_bytes_free(&b);
    return ok;
}
#ifndef _WIN32
static int count_tmp_leftovers(const char *dir) {
    DIR *d = opendir(dir);
    struct dirent *e;
    int n = 0;
    if (!d) return -1;
    while ((e = readdir(d)) != NULL)
        if (strstr(e->d_name, ".sl-tmp-")) ++n;
    closedir(d);
    return n;
}
static void set_fsize_limit(rlim_t bytes, struct rlimit *old) {
    struct rlimit rl;
    getrlimit(RLIMIT_FSIZE, old);
    rl = *old;
    rl.rlim_cur = bytes;
    setrlimit(RLIMIT_FSIZE, &rl);
}
#endif

/* ---- atomic save path -------------------------------------- */
static void check_atomic(const char *dir) {
    char path[512], victim[512], linkpath[512];
    SlString error;
    sl_string_init(&error);
    snprintf(path, sizeof path, "%s/save.LIF", dir);
    snprintf(victim, sizeof victim, "%s/victim.txt", dir);
    snprintf(linkpath, sizeof linkpath, "%s/link.LIF", dir);

    CHECK(sl_write_file_atomic_err(path, "OLD-SAVE", 8, &error),
          "atomic create: %s", sl_string_cstr(&error));
    CHECK(file_equals(path, "OLD-SAVE"), "atomic content");
#ifndef _WIN32
    /* Permission bits survive replacement. */
    chmod(path, 0600);
    CHECK(sl_write_file_atomic(path, "NEW-SAVE", 8), "atomic rw");
    {
        struct stat st;
        CHECK(stat(path, &st) == 0 && (st.st_mode & 0777) == 0600,
              "mode preserved, got %o",
              stat(path, &st) == 0 ? (unsigned)(st.st_mode & 0777)
                                   : 0);
    }
    /* Pre-planted symlink at the old predictable temp name:
     * victim must not be touched, save must stay a regular
     * file with the new content. */
    CHECK(write_raw(victim, "VICTIM", 6), "victim setup");
    {
        char tmp[600];
        snprintf(tmp, sizeof tmp, "%s.sl-tmp-%ld", path,
                 (long)getpid());
        remove(tmp);
        CHECK(symlink(victim, tmp) == 0, "plant tmp symlink");
        CHECK(sl_write_file_atomic_err(path, "REPLACED", 8,
                                       &error),
              "atomic over planted symlink: %s",
              sl_string_cstr(&error));
        CHECK(file_equals(victim, "VICTIM"), "victim untouched");
        CHECK(file_equals(path, "REPLACED"), "save replaced");
        {
            struct stat st;
            CHECK(lstat(path, &st) == 0 && S_ISREG(st.st_mode),
                  "save is regular, not a symlink");
        }
        remove(tmp);
    }
    /* Destination symlink / directory / device refused. */
    CHECK(symlink(victim, linkpath) == 0, "plant dest symlink");
    CHECK(!sl_write_file_atomic_err(linkpath, "X", 1, &error) &&
              strstr(sl_string_cstr(&error), "non-regular"),
          "dest symlink refused: %s", sl_string_cstr(&error));
    CHECK(file_equals(victim, "VICTIM"), "victim still intact");
    CHECK(!sl_write_file_atomic_err(dir, "X", 1, &error),
          "dest directory refused");
    CHECK(!sl_write_file_atomic_err("/dev/full", "X", 1, &error),
          "/dev/full refused");
    CHECK(!sl_write_file("/dev/full", "hello", 5),
          "direct /dev/full write fails");
    /* Missing parent: clear error, nothing created. */
    {
        char missing[600];
        snprintf(missing, sizeof missing, "%s/nope/save.LIF", dir);
        CHECK(!sl_write_file_atomic_err(missing, "X", 1, &error) &&
                  !sl_string_empty(&error),
              "missing parent error: %s", sl_string_cstr(&error));
    }
    /* Disk-full (RLIMIT_FSIZE): old save intact, error names
     * the reason, no temp left behind. */
    signal(SIGXFSZ, SIG_IGN);
    {
        static char big[65536];
        struct rlimit old;
        memset(big, 'A', sizeof big);
        set_fsize_limit(8, &old);
        bool ok = sl_write_file_atomic_err(path, big, sizeof big,
                                           &error);
        setrlimit(RLIMIT_FSIZE, &old);
        CHECK(!ok, "atomic disk-full fails");
        CHECK(strstr(sl_string_cstr(&error), "save.LIF") &&
                  strstr(sl_string_cstr(&error), ":"),
              "disk-full error clear: %s",
              sl_string_cstr(&error));
        CHECK(file_equals(path, "REPLACED"),
              "old save intact after disk-full");
        CHECK(count_tmp_leftovers(dir) == 0,
              "no temp leftover after disk-full");
    }
#endif
    sl_string_free(&error);
}

#ifndef _WIN32
/* Read-only save folder: as root, chmod alone does not block
 * writes, so the child drops to nobody when we are root. */
static void check_readonly_dir(const char *dir) {
    char sub[512], path[600];
    pid_t pid;
    int status = 0;
    snprintf(sub, sizeof sub, "%s/readonly", dir);
    snprintf(path, sizeof path, "%s/save.LIF", sub);
    mkdir(sub, 0777);
    chmod(sub, 0777);
    CHECK(write_raw(path, "KEEP-ME", 7), "readonly setup");
    chmod(path, 0666);
    chmod(sub, 0555);
    pid = fork();
    if (pid == 0) {
        if (geteuid() == 0) {
            if (setgid(65534) != 0 || setuid(65534) != 0)
                _exit(2);
        }
        _exit(sl_write_file_atomic(path, "NEW", 3) ? 0 : 1);
    }
    CHECK(pid > 0 && waitpid(pid, &status, 0) == pid, "waitpid");
    CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 1,
          "read-only folder save fails, status=%d", status);
    chmod(sub, 0755);
    CHECK(file_equals(path, "KEEP-ME"),
          "save intact in read-only folder");
    CHECK(count_tmp_leftovers(sub) == 0,
          "no temp leftover in read-only folder");
    remove(path);
    rmdir(sub);
}

/* Mid-save faults, deterministically: the child creates the
 * temp file, writes, then waits on a pipe while the parent
 * mutates the filesystem, then commits. */
enum MidFault {
    MID_DELETE_TMP,
    MID_SWAP_TMP,
    MID_DEST_TO_DIR,
    MID_DELETE_DEST,
    MID_CHMOD_DIR_RO
};
static void check_mid_save_one(const char *dir, enum MidFault fault,
                               const char *label) {
    char sub[512], path[600], victim[600];
    int to_child[2], to_parent[2];
    pid_t pid;
    int status = 0;
    char byte = 0;
    snprintf(sub, sizeof sub, "%s/mid-%s", dir, label);
    snprintf(path, sizeof path, "%s/save.LIF", sub);
    snprintf(victim, sizeof victim, "%s/victim", sub);
    mkdir(sub, 0777);
    chmod(sub, 0777);
    write_raw(path, "OLD-SAVE", 8);
    chmod(path, 0666);
    write_raw(victim, "VICTIM", 6);
    if (pipe(to_child) != 0 || pipe(to_parent) != 0) {
        CHECK(false, "pipe for %s", label);
        return;
    }
    pid = fork();
    if (pid == 0) {
        SlTempSibling tmp;
        SlString error;
        FILE *f;
        bool ok;
        close(to_child[1]);
        close(to_parent[0]);
        if (geteuid() == 0 &&
            (setgid(65534) != 0 || setuid(65534) != 0))
            _exit(2);
        sl_temp_sibling_init(&tmp);
        sl_string_init(&error);
        f = sl_temp_sibling_open(path, &tmp, &error);
        if (!f) _exit(3);
        if (fwrite("NEW-SAVE", 1, 8, f) != 8) _exit(4);
        if (write(to_parent[1], "R", 1) != 1) _exit(5);
        if (read(to_child[0], &byte, 1) != 1) _exit(6);
        ok = sl_temp_stream_sync(f) == 0;
        if (fclose(f) != 0) ok = false;
        if (ok) ok = sl_temp_sibling_commit(&tmp, path, &error);
        if (!ok) sl_temp_sibling_discard(&tmp);
        _exit(ok ? 0 : 1);
    }
    close(to_child[0]);
    close(to_parent[1]);
    CHECK(pid > 0 && read(to_parent[0], &byte, 1) == 1,
          "child ready %s", label);
    /* Find the temp file the child created. */
    {
        DIR *d = opendir(sub);
        struct dirent *e;
        char tmp[1024] = "";
        while (d && (e = readdir(d)) != NULL) {
            if (strstr(e->d_name, ".sl-tmp-"))
                snprintf(tmp, sizeof tmp, "%s/%s", sub, e->d_name);
        }
        if (d) closedir(d);
        CHECK(tmp[0] != 0, "temp exists mid-save %s", label);
        switch (fault) {
        case MID_DELETE_TMP:
            remove(tmp);
            break;
        case MID_SWAP_TMP:
            remove(tmp);
            write_raw(tmp, "STRANGER", 8);
            break;
        case MID_DEST_TO_DIR:
            remove(path);
            mkdir(path, 0755);
            break;
        case MID_DELETE_DEST:
            remove(path);
            break;
        case MID_CHMOD_DIR_RO:
            chmod(sub, 0555);
            break;
        }
    }
    if (write(to_child[1], "G", 1) != 1) CHECK(false, "go %s", label);
    close(to_child[1]);
    close(to_parent[0]);
    CHECK(waitpid(pid, &status, 0) == pid, "wait %s", label);
    chmod(sub, 0755);
    {
        int rc = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
        struct stat st;
        switch (fault) {
        case MID_DELETE_TMP:
        case MID_SWAP_TMP:
        case MID_CHMOD_DIR_RO:
            CHECK(rc == 1, "%s commit fails rc=%d", label, rc);
            CHECK(file_equals(path, "OLD-SAVE"),
                  "%s old save intact", label);
            break;
        case MID_DEST_TO_DIR:
            CHECK(rc == 1, "%s commit fails rc=%d", label, rc);
            CHECK(stat(path, &st) == 0 && S_ISDIR(st.st_mode),
                  "%s destination dir intact", label);
            CHECK(count_tmp_leftovers(sub) == 0,
                  "%s temp discarded", label);
            rmdir(path);
            break;
        case MID_DELETE_DEST:
            CHECK(rc == 0, "%s commit recreates rc=%d", label, rc);
            CHECK(file_equals(path, "NEW-SAVE"),
                  "%s new save present", label);
            break;
        }
        if (fault == MID_SWAP_TMP) {
            /* The stranger's file must be left alone. */
            DIR *d = opendir(sub);
            struct dirent *e;
            bool found = false;
            while (d && (e = readdir(d)) != NULL) {
                if (strstr(e->d_name, ".sl-tmp-")) {
                    char tmp[1024];
                    snprintf(tmp, sizeof tmp, "%s/%s", sub,
                             e->d_name);
                    found = file_equals(tmp, "STRANGER");
                    remove(tmp);
                }
            }
            if (d) closedir(d);
            CHECK(found, "swapped temp left alone");
        }
        if (fault == MID_CHMOD_DIR_RO) {
            /* Rename and temp removal both need write access;
             * the leftover temp is expected litter, the save
             * itself is intact.  Clean it up now. */
            DIR *d = opendir(sub);
            struct dirent *e;
            while (d && (e = readdir(d)) != NULL) {
                if (strstr(e->d_name, ".sl-tmp-")) {
                    char tmp[1024];
                    snprintf(tmp, sizeof tmp, "%s/%s", sub,
                             e->d_name);
                    remove(tmp);
                }
            }
            if (d) closedir(d);
        }
    }
    CHECK(file_equals(victim, "VICTIM"), "%s victim intact", label);
    remove(path);
    remove(victim);
    rmdir(sub);
}
#endif /* !_WIN32 */

/* ---- PPM / WAV artefacts ----------------------------------- */
static void check_ppm_wav(const char *dir) {
    char path[512];
    SlString error;
    sl_string_init(&error);
    /* PPM: disk-full must not truncate the existing file. */
    {
        Framebuffer fb;
        Palette palette;
        Framebuffer_init(&fb, 64, 64, 3);
        Palette_init(&palette);
        default_palette(&palette);
        snprintf(path, sizeof path, "%s/out.ppm", dir);
        CHECK(write_raw(path, "ORIGINAL-PPM", 12), "ppm setup");
#ifndef _WIN32
        signal(SIGXFSZ, SIG_IGN);
        {
            struct rlimit old;
            set_fsize_limit(8, &old);
            bool ok = Framebuffer_write_ppm_err(&fb, path, &palette,
                                                &error);
            setrlimit(RLIMIT_FSIZE, &old);
            CHECK(!ok, "ppm disk-full fails");
            CHECK(!sl_string_empty(&error), "ppm error: %s",
                  sl_string_cstr(&error));
        }
        CHECK(file_equals(path, "ORIGINAL-PPM"),
              "existing ppm intact after disk-full");
        CHECK(count_tmp_leftovers(dir) == 0, "ppm temp cleaned");
        CHECK(!Framebuffer_write_ppm_err(&fb, "/dev/full", &palette,
                                         &error),
              "ppm /dev/full fails");
#endif
        CHECK(Framebuffer_write_ppm(&fb, path, &palette),
              "ppm success after faults");
        Framebuffer_free(&fb);
    }
    /* One-shot WAV: same. */
    {
        PcmBuffer pcm;
        PcmBuffer_init(&pcm);
        pcm.sample_rate = 22050;
        pcm.channels = 1;
        for (int i = 0; i < 20000; i++)
            SL_VEC_PUSH(pcm.samples, (int16_t)i);
        snprintf(path, sizeof path, "%s/one.wav", dir);
        CHECK(write_raw(path, "ORIGINAL-WAV", 12), "wav setup");
#ifndef _WIN32
        {
            struct rlimit old;
            set_fsize_limit(8, &old);
            bool ok = write_wav_pcm16(path, &pcm);
            setrlimit(RLIMIT_FSIZE, &old);
            CHECK(!ok, "one-shot wav disk-full fails");
        }
        CHECK(file_equals(path, "ORIGINAL-WAV"),
              "existing wav intact after disk-full");
#endif
        CHECK(write_wav_pcm16(path, &pcm), "wav success");
        PcmBuffer_free(&pcm);
    }
    /* Streaming WAV sink: a failed write latches; close fails
     * and the previous file survives. */
    {
        WavFileSink sink;
        int16_t frames[8192];
        PcmFrameSpan span;
        for (int i = 0; i < 8192; i++) frames[i] = (int16_t)i;
        span.data = frames;
        span.size = 8192;
        snprintf(path, sizeof path, "%s/stream.wav", dir);
        CHECK(write_raw(path, "ORIGINAL-WAV", 12), "sink setup");
        WavFileSink_init(&sink, path, 22050, 1);
        CHECK(WavFileSink_ok(&sink), "sink init ok: %s",
              WavFileSink_error(&sink));
        CHECK(file_equals(path, "ORIGINAL-WAV"),
              "sink does not truncate at init");
#ifndef _WIN32
        {
            struct rlimit old;
            set_fsize_limit(8, &old);
            bool w = WavFileSink_write(&sink, span);
            setrlimit(RLIMIT_FSIZE, &old);
            CHECK(!w, "sink write disk-full fails");
        }
        CHECK(!WavFileSink_write(&sink, span),
              "sink write after failure stays failed");
        CHECK(!WavFileSink_close(&sink),
              "sink close fails after write failure");
        CHECK(WavFileSink_error(&sink)[0] != 0,
              "sink error clear: %s", WavFileSink_error(&sink));
        CHECK(file_equals(path, "ORIGINAL-WAV"),
              "existing wav intact after sink failure");
        CHECK(count_tmp_leftovers(dir) == 0, "sink temp cleaned");
#else
        CHECK(WavFileSink_write(&sink, span), "sink write");
        CHECK(WavFileSink_close(&sink), "sink close");
#endif
        WavFileSink_free(&sink);
        /* Success path: header sizes match frames. */
        WavFileSink_init(&sink, path, 22050, 1);
        CHECK(WavFileSink_write(&sink, span), "sink write ok");
        CHECK(WavFileSink_close(&sink), "sink close ok: %s",
              WavFileSink_error(&sink));
        CHECK(WavFileSink_frames_written(&sink) == 8192,
              "sink frames");
        {
            SlBytes b;
            sl_bytes_init(&b);
            CHECK(sl_read_file(path, &b) &&
                      b.size == 44 + 8192 * 2,
                  "sink file size %zu", b.size);
            sl_bytes_free(&b);
        }
        WavFileSink_free(&sink);
#ifndef _WIN32
        WavFileSink_init(&sink, "/dev/full", 22050, 1);
        CHECK(!WavFileSink_ok(&sink), "sink /dev/full not ok");
        CHECK(!WavFileSink_write(&sink, span),
              "sink /dev/full write fails");
        CHECK(!WavFileSink_close(&sink),
              "sink /dev/full close fails");
        WavFileSink_free(&sink);
#endif
    }
    sl_string_free(&error);
}

/* ---- SZDD --------------------------------------------------- */
static size_t szdd_literal_stream(const char *msg, uint8_t *out) {
    size_t n = strlen(msg), cn = 0;
    memcpy(out, "SZDD\x88\xf0\x27\x33"
                "A\0",
           10);
    cn = 10;
    out[cn++] = (uint8_t)n;
    out[cn++] = 0;
    out[cn++] = 0;
    out[cn++] = 0;
    for (size_t i = 0; i < n; i += 8) {
        size_t chunk = n - i < 8 ? n - i : 8;
        out[cn++] = (uint8_t)((1u << chunk) - 1);
        memcpy(out + cn, msg + i, chunk);
        cn += chunk;
    }
    return cn;
}
static void check_szdd(const char *dir) {
    uint8_t comp[128];
    size_t cn = szdd_literal_stream("hello world hello", comp);
    SlBytes plain;
    sl_bytes_init(&plain);
    CHECK(sl_szdd_decompress(comp, cn, &plain) &&
              plain.size == 17 &&
              memcmp(plain.data, "hello world hello", 17) == 0,
          "szdd round-trip");
    /* Every truncation fails cleanly with out cleared. */
    for (size_t cut = 0; cut < cn; cut++) {
        CHECK(!sl_szdd_decompress(comp, cut, &plain) &&
                  plain.size == 0,
              "szdd truncation at %zu fails", cut);
    }
    /* Nonzero header byte 9 is not a compress.exe header. */
    comp[9] = 0xFF;
    CHECK(!sl_szdd_is_compressed(comp, cn), "szdd byte9 strict");
    CHECK(!sl_szdd_decompress(comp, cn, &plain), "szdd byte9 fail");
    comp[9] = 0;
    /* Impossible size claim rejected (before allocating). */
    {
        uint8_t bad[14];
        memcpy(bad, comp, 14);
        bad[10] = bad[11] = bad[12] = 0xFF;
        bad[13] = 0x03; /* ~64 MiB claim, no stream */
        CHECK(!sl_szdd_decompress(bad, 14, &plain) &&
                  plain.size == 0,
              "szdd impossible claim fails");
    }
    /* Trailing padding tolerated (documented). */
    comp[cn] = 0;
    comp[cn + 1] = 0;
    CHECK(sl_szdd_decompress(comp, cn + 2, &plain) &&
              plain.size == 17,
          "szdd trailing padding tolerated");
    /* Truncated header on disk: read fails, never raw bytes. */
    {
        char path[512];
        snprintf(path, sizeof path, "%s/_INGALF.DAT", dir);
        for (size_t cut = 8; cut < 14; cut++) {
            SlBytes out;
            sl_bytes_init(&out);
            CHECK(write_raw(path, comp, cut), "szdd file setup");
            CHECK(!sl_read_file(path, &out) && out.size == 0,
                  "truncated szdd header %zu read fails", cut);
            sl_bytes_free(&out);
        }
        CHECK(write_raw(path, comp, cn), "szdd full setup");
        {
            SlBytes out;
            sl_bytes_init(&out);
            CHECK(sl_read_file(path, &out) && out.size == 17,
                  "szdd transparent read");
            sl_bytes_free(&out);
        }
        remove(path);
    }
    sl_bytes_free(&plain);
}

/* ---- FAT ---------------------------------------------------- */
#define FAT_BPS 512
#define FAT_TOTAL 1440
static void fat_build(uint8_t *img) {
    uint8_t *fat, *root, *data;
    memset(img, 0, (size_t)FAT_TOTAL * FAT_BPS);
    memcpy(img + 3, "MSWIN4.1", 8);
    img[11] = FAT_BPS & 0xFF;
    img[12] = FAT_BPS >> 8;
    img[13] = 2; /* sectors per cluster */
    img[14] = 1; /* reserved */
    img[16] = 2; /* nfats */
    img[17] = 112;
    img[19] = FAT_TOTAL & 0xFF;
    img[20] = FAT_TOTAL >> 8;
    img[21] = 0xF9;
    img[22] = 3; /* fat sectors */
    fat = img + 512;
    {
        static const uint16_t vals[5] = {0xFF9, 0xFFF, 0xFFF,
                                         0xFFF, 0xFFF};
        for (int cl = 0; cl < 5; cl++) {
            size_t off = (size_t)cl + cl / 2;
            uint16_t w = (uint16_t)(fat[off] | (fat[off + 1] << 8));
            if (cl & 1)
                w = (uint16_t)((w & 0x000F) | (vals[cl] << 4));
            else
                w = (uint16_t)((w & 0xF000) | (vals[cl] & 0xFFF));
            fat[off] = (uint8_t)w;
            fat[off + 1] = (uint8_t)(w >> 8);
        }
        memcpy(img + 512 + 1536, fat, 1536);
    }
    root = img + 3584;
    data = img + 7168;
    memcpy(root, "GAMES      ", 11);
    root[11] = 0x10;
    root[26] = 2;
    memcpy(root + 32, "WINGALF DAT", 11);
    root[32 + 11] = 0x20;
    root[32 + 26] = 4;
    root[32 + 28] = 8;
    memcpy(data, "BREMSBIZLIF", 11);
    data[11] = 0x20;
    data[26] = 3;
    data[28] = 5;
    memcpy(data + 2 * FAT_BPS, "LIFDA", 5);        /* cluster 3 */
    memcpy(data + 4 * FAT_BPS, "WINGALF!", 8);     /* cluster 4 */
}
static bool fat_read_is(const char *vpath, const char *want) {
    SlBytes b;
    bool ok;
    sl_bytes_init(&b);
    ok = sl_read_file(vpath, &b) && b.size == strlen(want) &&
         memcmp(b.data, want, b.size) == 0;
    sl_bytes_free(&b);
    return ok;
}
static void check_fat(const char *dir) {
    static uint8_t img[FAT_TOTAL * FAT_BPS];
    char path[512];
    SlString error;
    sl_string_init(&error);
    fat_build(img);
    snprintf(path, sizeof path, "%s/disk1.img", dir);
    CHECK(write_raw(path, img, sizeof img), "fat setup");
    CHECK(sl_fat_mount(path, &error), "fat mount: %s",
          sl_string_cstr(&error));
    CHECK(fat_read_is("sliso:/GAMES/BREMSBIZ.LIF", "LIFDA"),
          "fat read lif");
    CHECK(fat_read_is("sliso:/WINGALF.DAT", "WINGALF!"),
          "fat read wingalf");

    /* Truncations at structural boundaries fail with an error
     * and leave the working mount in place; only the final
     * (padding) sector may be missing. */
    {
        static const size_t cuts[] = {0,    100,  511,  512,  1024,
                                      2048, 3584, 4096, 7168, 8192,
                                      9216, 10240, sizeof img - 1024};
        char bad[512];
        snprintf(bad, sizeof bad, "%s/trunc.img", dir);
        for (size_t i = 0; i < sizeof cuts / sizeof cuts[0]; i++) {
            CHECK(write_raw(bad, img, cuts[i]), "fat trunc setup");
            CHECK(!sl_fat_mount(bad, &error) &&
                      !sl_string_empty(&error),
                  "fat truncation %zu fails: %s", cuts[i],
                  sl_string_cstr(&error));
            CHECK(fat_read_is("sliso:/WINGALF.DAT", "WINGALF!"),
                  "previous mount survives fat truncation %zu",
                  cuts[i]);
        }
        CHECK(write_raw(bad, img, sizeof img - 512),
              "fat last-sector setup");
        CHECK(sl_fat_mount(bad, &error),
              "fat missing final padding sector mounts: %s",
              sl_string_cstr(&error));
        CHECK(fat_read_is("sliso:/GAMES/BREMSBIZ.LIF", "LIFDA"),
              "fat last-sector read");
        remove(bad);
    }
    /* BPB lies: 32-bit wrap, volume smaller than data region,
     * zero clusters. */
    {
        static uint8_t m[FAT_TOTAL * FAT_BPS];
        char bad[512];
        snprintf(bad, sizeof bad, "%s/bpb.img", dir);
        memcpy(m, img, sizeof m);
        m[16] = 237;                 /* nfats */
        m[22] = 35395 & 0xFF;        /* fat_size: product wraps */
        m[23] = 35395 >> 8;          /* root_off in 32 bits    */
        CHECK(write_raw(bad, m, sizeof m), "bpb wrap setup");
        CHECK(!sl_fat_mount(bad, &error), "fat BPB wrap rejected");
        memcpy(m, img, sizeof m);
        m[19] = 10;                  /* total sectors < data */
        m[20] = 0;
        CHECK(write_raw(bad, m, sizeof m), "bpb total setup");
        CHECK(!sl_fat_mount(bad, &error),
              "fat volume smaller than data region rejected");
        memcpy(m, img, sizeof m);
        m[19] = 14;                  /* data_off == total: 0 cl */
        m[20] = 0;
        CHECK(write_raw(bad, m, sizeof m), "bpb zero setup");
        CHECK(!sl_fat_mount(bad, &error),
              "fat zero-cluster volume rejected");
        remove(bad);
    }
    /* Multi-disk folder: one bad disk fails the whole mount,
     * naming it; the previous mount survives. */
    {
        char sub[512], p1[600], p2[600];
        snprintf(sub, sizeof sub, "%s/disks", dir);
        snprintf(p1, sizeof p1, "%s/disk1.img", sub);
        snprintf(p2, sizeof p2, "%s/disk2.img", sub);
#ifndef _WIN32
        mkdir(sub, 0755);
#else
        mkdir(sub);
#endif
        CHECK(write_raw(p1, img, sizeof img), "disk1 setup");
        CHECK(write_raw(p2, "junk", 4), "disk2 setup");
        CHECK(sl_fat_mount(path, &error), "remount good disk");
        CHECK(!sl_fat_mount(sub, &error) &&
                  strstr(sl_string_cstr(&error), "disk2.img"),
              "bad disk fails folder mount: %s",
              sl_string_cstr(&error));
        CHECK(fat_read_is("sliso:/WINGALF.DAT", "WINGALF!"),
              "previous mount survives bad folder");
        CHECK(write_raw(p2, img, sizeof img), "disk2 fix");
        CHECK(sl_fat_mount(sub, &error),
              "good folder mounts: %s", sl_string_cstr(&error));
        CHECK(fat_read_is("sliso:/GAMES/BREMSBIZ.LIF", "LIFDA"),
              "folder read");
        remove(p1);
        remove(p2);
        rmdir(sub);
    }
    /* Name with separator/NUL skipped, rest readable; looping
     * file chain unsupported; truncated subdir fails mount. */
    {
        static uint8_t m[FAT_TOTAL * FAT_BPS];
        char bad[512];
        snprintf(bad, sizeof bad, "%s/names.img", dir);
        memcpy(m, img, sizeof m);
        memcpy(m + 3584 + 32, "WIN/ALF DAT", 11);
        CHECK(write_raw(bad, m, sizeof m), "fat name setup");
        CHECK(sl_fat_mount(bad, &error), "fat slash-name mounts");
        CHECK(fat_read_is("sliso:/GAMES/BREMSBIZ.LIF", "LIFDA"),
              "fat slash-name other file readable");
        CHECK(!sl_path_exists("sliso:/WIN/ALF.DAT"),
              "no phantom subdirectory from slash name");
        memcpy(m, img, sizeof m);
        m[7168 + 28] = 0xFF; /* lif size huge, chain ends */
        m[7168 + 29] = 0xFF;
        CHECK(write_raw(bad, m, sizeof m), "fat chain setup");
        CHECK(sl_fat_mount(bad, &error), "fat bad chain mounts");
        {
            SlBytes b;
            sl_bytes_init(&b);
            CHECK(!sl_read_file("sliso:/GAMES/BREMSBIZ.LIF", &b) &&
                      b.size == 0,
                  "truncated chain read fails clean, no partial");
            sl_bytes_free(&b);
        }
        memcpy(m, img, sizeof m);
        m[3584 + 26] = 0; /* GAMES cluster 0: subdir unreadable */
        CHECK(write_raw(bad, m, sizeof m), "fat subdir setup");
        CHECK(!sl_fat_mount(bad, &error) &&
                  !sl_string_empty(&error),
              "unreadable subdir fails mount: %s",
              sl_string_cstr(&error));
        remove(bad);
    }
    sl_iso_unmount();
    remove(path);
    sl_string_free(&error);
}

/* ---- ISO / BIN-CUE ------------------------------------------ */
#define ISO_SECTOR 2048
#define ISO_NSECTORS 24
static void iso_put32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}
static size_t iso_dir_record(uint8_t *dst, uint32_t extent,
                             uint32_t size, bool is_dir,
                             const char *name) {
    size_t name_len = strlen(name);
    size_t rec_len = 33 + name_len + ((name_len % 2) == 0 ? 1 : 0);
    memset(dst, 0, rec_len);
    dst[0] = (uint8_t)rec_len;
    iso_put32(dst + 2, extent);
    iso_put32(dst + 10, size);
    dst[25] = is_dir ? 0x02 : 0x00;
    dst[32] = (uint8_t)name_len;
    memcpy(dst + 33, name, name_len);
    return rec_len;
}
static void iso_build(uint8_t img[ISO_NSECTORS][ISO_SECTOR]) {
    size_t pos;
    memset(img, 0, (size_t)ISO_NSECTORS * ISO_SECTOR);
    img[16][0] = 1;
    memcpy(img[16] + 1, "CD001", 5);
    img[16][6] = 1;
    iso_dir_record(img[16] + 156, 18, ISO_SECTOR, true, "\0");
    img[16][156 + 32] = 1;
    img[16][156 + 33] = 0;
    pos = 0;
    pos += iso_dir_record(img[18] + pos, 19, ISO_SECTOR, true,
                          "SIMLIFE");
    pos += iso_dir_record(img[18] + pos, 23, 11, false,
                          "README.TXT;1");
    pos = 0;
    pos += iso_dir_record(img[19] + pos, 20, ISO_SECTOR, true,
                          "GAMES");
    pos += iso_dir_record(img[19] + pos, 22, 8, false,
                          "WINGALF.DAT;1");
    iso_dir_record(img[20], 21, 13, false, "BREMSBIZ.LIF;1");
    memcpy(img[21], "LIF-CONTENTS!", 13);
    memcpy(img[22], "WINGALF!", 8);
    memcpy(img[23], "hello disc\n", 11);
}
static void check_iso(const char *dir) {
    static uint8_t img[ISO_NSECTORS][ISO_SECTOR];
    char path[512], bad[512];
    SlString error;
    sl_string_init(&error);
    iso_build(img);
    snprintf(path, sizeof path, "%s/disc.iso", dir);
    snprintf(bad, sizeof bad, "%s/trunc.iso", dir);
    CHECK(write_raw(path, img, sizeof img), "iso setup");
    CHECK(sl_iso_mount(path, &error), "iso mount: %s",
          sl_string_cstr(&error));
    CHECK(fat_read_is("sliso:/SIMLIFE/GAMES/BREMSBIZ.LIF",
                      "LIF-CONTENTS!"),
          "iso read lif");

    /* Sector-boundary truncations.  Before the directory
     * sectors complete: mount fails, previous mount intact.
     * With directories complete but the file sector missing:
     * mount succeeds, the file read fails cleanly (no
     * partial content), other files still read. */
    {
        static const struct {
            size_t cut;
            bool mounts;
            bool lif_reads;
        } cases[] = {
            {0, false, false},
            {16 * ISO_SECTOR, false, false},
            {17 * ISO_SECTOR, false, false},
            {18 * ISO_SECTOR, false, false},
            {19 * ISO_SECTOR, false, false},
            {20 * ISO_SECTOR, false, false},
            {21 * ISO_SECTOR, true, false},
            {21 * ISO_SECTOR + 13, true, false}, /* file bytes
                present, sector incomplete: still clean fail */
            {22 * ISO_SECTOR, true, true},
            {sizeof img - 1, true, true},
        };
        for (size_t i = 0; i < sizeof cases / sizeof cases[0];
             i++) {
            CHECK(write_raw(bad, img, cases[i].cut),
                  "iso trunc setup %zu", cases[i].cut);
            bool ok = sl_iso_mount(bad, &error);
            CHECK(ok == cases[i].mounts,
                  "iso truncation %zu mounts=%d want %d (%s)",
                  cases[i].cut, ok, cases[i].mounts,
                  sl_string_cstr(&error));
            if (!ok) {
                CHECK(!sl_string_empty(&error),
                      "iso truncation %zu error set", cases[i].cut);
                CHECK(fat_read_is(
                          "sliso:/SIMLIFE/GAMES/BREMSBIZ.LIF",
                          "LIF-CONTENTS!"),
                      "previous mount survives iso truncation %zu",
                      cases[i].cut);
            } else {
                SlBytes b;
                sl_bytes_init(&b);
                bool rok = sl_read_file(
                    "sliso:/SIMLIFE/GAMES/BREMSBIZ.LIF", &b);
                CHECK(rok == cases[i].lif_reads,
                      "iso truncation %zu lif reads=%d want %d",
                      cases[i].cut, rok, cases[i].lif_reads);
                if (!rok)
                    CHECK(b.size == 0,
                          "iso truncation %zu no partial content",
                          cases[i].cut);
                sl_bytes_free(&b);
                /* Restore the good mount for the next case. */
                CHECK(sl_iso_mount(path, &error), "iso remount");
            }
        }
        remove(bad);
    }
    /* Image truncated after mounting: reads fail cleanly. */
    CHECK(write_raw(path, img, 18 * ISO_SECTOR),
          "truncate mounted image");
    {
        SlBytes b;
        sl_bytes_init(&b);
        CHECK(!sl_read_file("sliso:/SIMLIFE/GAMES/BREMSBIZ.LIF",
                            &b) &&
                  b.size == 0,
              "read from image truncated after mount fails");
        sl_bytes_free(&b);
    }
    sl_iso_unmount();
    /* Cue faults: missing bin, truncated cue, no INDEX. */
    {
        char cue[512];
        snprintf(cue, sizeof cue, "%s/disc.cue", dir);
        CHECK(write_raw(path, img, sizeof img), "iso restore");
        CHECK(write_raw(cue,
                        "FILE \"missing.bin\" BINARY\n"
                        "  TRACK 01 MODE1/2048\n"
                        "    INDEX 01 00:00:00\n",
                        strlen("FILE \"missing.bin\" BINARY\n"
                               "  TRACK 01 MODE1/2048\n"
                               "    INDEX 01 00:00:00\n")),
              "cue setup");
        CHECK(!sl_iso_mount(cue, &error) &&
                  !sl_string_empty(&error),
              "cue missing bin fails: %s", sl_string_cstr(&error));
        CHECK(write_raw(cue, "FILE \"disc.iso\" BIN", 19),
              "cue trunc setup");
        CHECK(!sl_iso_mount(cue, &error),
              "truncated cue fails: %s", sl_string_cstr(&error));
        CHECK(write_raw(cue,
                        "FILE \"disc.iso\" BINARY\n"
                        "  TRACK 01 MODE1/2048\n",
                        strlen("FILE \"disc.iso\" BINARY\n"
                               "  TRACK 01 MODE1/2048\n")),
              "cue noindex setup");
        /* First data track in its file may omit INDEX (offset
         * 0); with a plain .iso as the bin that mounts.  The
         * point is a clean result either way, no crash. */
        if (sl_iso_mount(cue, &error)) sl_iso_unmount();
        remove(cue);
    }
    remove(path);
    sl_string_free(&error);
}

/* ---- data log latch ----------------------------------------- */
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
static void check_data_log(const char *dir) {
    static const char *const kTags[16] = {
        "NOTE", "HIST", "DIED", "LIVE", "BORN", "SEED",
        "MATE", "ASEX", "KILL", "POPU", "DATA", "YEAR",
        "DELE", "CREA", "LEGN", "GENE"};
    static const char *const kFormats[29] = {
        "crtr", "type", "started", "closed", "paused",
        "resumed", "in progress", "time reset", "new world",
        "%#s", "'%#s' %#s",
        "%02d/%02d/%02d\\t%02d:%02d:%02d",
        "%04lu.%03lu.%03lu", "%u.%02u.%02u.000",
        "%u.%02u.%02u.%03lu",
        "%s\\t%s\\t%s\\t\\\"%s\\\"\\n",
        "%s\\t%s\\t%s\\t%u\\t\\\"%s\\\"\\n",
        "%s\\t%s\\t%s\\t%lu\\n", "%s\\t%s\\t%s\\t%lu\\n",
        "%s\\t%s\\t%s\\t%s\\n",
        "%lu\\t%lu\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%lu",
        "%lu\\t%lu\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%lu",
        "\\\"'%#s' deleted.\\\"", "\\\"'%#s' created.\\\"",
        "%s\\t%s\\t%s\\t%s\\n",
        "%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u",
        "\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u",
        "%s\\t%s\\t%s\\t%s\\t%s\\n", "%s\\t%s\\t\\\"%#s\\\"\\n"};
    uint8_t tags_buf[512], formats_buf[2048];
    size_t tags_len = build_payload(tags_buf, kTags, 16);
    size_t formats_len = build_payload(formats_buf, kFormats, 29);
    DumpDataLog dl;
    char path[512];
    const uint8_t *zoo[32] = {0}, *leaf[32] = {0};
    snprintf(path, sizeof path, "%s/data.log", dir);
    DumpDataLog_init(&dl);
    CHECK(dump_data_log_load_tables(
              &dl, sl_const_byte_span(tags_buf, tags_len),
              sl_const_byte_span(formats_buf, formats_len)),
          "datalog tables");
    CHECK(dump_data_log_open_path(&dl, path, DUMP_OPT_ALL, 0,
                                  zoo, leaf, "now") == 1,
          "datalog open");
#ifndef _WIN32
    /* Disk-full mid-run: note fails, log shuts down, and the
     * close must report the loss even after space returns. */
    signal(SIGXFSZ, SIG_IGN);
    {
        struct rlimit old;
        set_fsize_limit(8, &old);
        int rc = dump_data_log_note(&dl, DUMP_NOTE_STARTED, "now");
        setrlimit(RLIMIT_FSIZE, &old);
        CHECK(rc < 0, "datalog note disk-full fails rc=%d", rc);
    }
    CHECK(dl.log.write_failed, "datalog failure latched");
    CHECK(dump_data_log_close(&dl, "now") < 0,
          "datalog close reports mid-run loss");
#else
    CHECK(dump_data_log_close(&dl, "now") == 1, "datalog close");
#endif
    DumpDataLog_free(&dl);
    remove(path);
    /* /dev/full open: notes fail at open, clean error path. */
#ifndef _WIN32
    DumpDataLog_init(&dl);
    CHECK(dump_data_log_load_tables(
              &dl, sl_const_byte_span(tags_buf, tags_len),
              sl_const_byte_span(formats_buf, formats_len)),
          "datalog tables 2");
    CHECK(dump_data_log_open_path(&dl, "/dev/full", DUMP_OPT_ALL,
                                  0, zoo, leaf, "now") < 0,
          "datalog /dev/full open fails");
    DumpDataLog_free(&dl);
#endif
}

int main(void) {
    char dir[256];
#ifndef _WIN32
    char tmpl[] = "/tmp/simlife-i7-test-XXXXXX";
    if (!mkdtemp(tmpl)) {
        printf("mkdtemp failed\n");
        return 1;
    }
    snprintf(dir, sizeof dir, "%s", tmpl);
    chmod(dir, 0777);
#else
    snprintf(dir, sizeof dir, ".");
#endif
    check_atomic(dir);
#ifndef _WIN32
    check_readonly_dir(dir);
    check_mid_save_one(dir, MID_DELETE_TMP, "delete-tmp");
    check_mid_save_one(dir, MID_SWAP_TMP, "swap-tmp");
    check_mid_save_one(dir, MID_DEST_TO_DIR, "dest-to-dir");
    check_mid_save_one(dir, MID_DELETE_DEST, "delete-dest");
    check_mid_save_one(dir, MID_CHMOD_DIR_RO, "chmod-dir-ro");
#endif
    check_ppm_wav(dir);
    check_szdd(dir);
    check_fat(dir);
    check_iso(dir);
    check_data_log(dir);
    sl_iso_unmount();
#ifndef _WIN32
    {
        /* Best-effort cleanup of the scratch dir. */
        DIR *d = opendir(dir);
        struct dirent *e;
        while (d && (e = readdir(d)) != NULL) {
            if (e->d_name[0] != '.') {
                char p[600];
                snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
                remove(p);
            }
        }
        if (d) closedir(d);
        rmdir(dir);
    }
#endif
    printf("session23_item7_faults_test: %d checks, %d failures\n",
           g_checks, g_failures);
    return g_failures ? 1 : 0;
}
