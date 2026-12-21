/* ISO9660 disc-image reader (RC1 follow-up, 2026-12-21).
 *
 * Lets --data point straight at the user's own disc image
 * (.iso, or .bin/.cue) and reads all game data from the image
 * with no extraction step.  Included from c_util.h after the
 * SlBytes/SlString definitions; do not include standalone.
 *
 * Virtual paths: once an image is mounted, data files are
 * addressed as "sliso:/SIMLIFE/GAMES/BREMSBIZ.LIF" etc.  The
 * sl_* file helpers in c_util.h route such paths here; writes
 * to virtual paths always fail (saves/Data Log stay on the
 * real filesystem).
 *
 * Supported images: plain ISO9660 (.iso, 2048-byte sectors)
 * and raw-sector .bin with a sibling .cue (MODE1/2048,
 * MODE2/2048, MODE1/2352, MODE2/2352, MODE2/2336; first data
 * track, INDEX 01 offset honoured, audio tracks before it
 * skipped, UTF-8 BOM tolerated).  A .bin without a .cue is
 * sniffed by checking for the primary volume descriptor
 * under each layout (a truncated/garbage tail is fine).
 * Joliet/Rock Ridge are not needed for 8.3 game data and are
 * ignored; lookup is case-insensitive, ";version" suffixes
 * and a trailing dot ("FILE.;1") are stripped.
 * Everything is bounds-checked and mount work is budgeted
 * (total directory bytes/records/entry-path bytes, depth,
 * entry count): malformed or crafted images fail cleanly
 * within bounded time/memory, never crash or hang.
 */
#ifndef SIMLIFE_ISO9660_H
#define SIMLIFE_ISO9660_H

#define SL_ISO_PREFIX "sliso:"
#define SL_ISO_ROOT "sliso:/"

/* True when path is a virtual image path ("sliso:..."). */
bool sl_iso_is_virtual(const char *path);
/* True when path's extension is .iso/.bin/.cue (any case). */
bool sl_iso_path_is_image(const char *path);
/* Mount image_path as the (single) virtual filesystem.
 * On failure returns false and sets error (initialised by
 * caller) to a human-readable reason, and any previously
 * mounted image stays mounted (a failed mount of a
 * truncated/corrupt image must not destroy a working one). */
bool sl_iso_mount(const char *image_path, SlString *error);
void sl_iso_unmount(void);
bool sl_iso_mounted(void);
/* FAT12/16 floppy images (.img/.ima, session 22): the 1993
 * Windows 3.1 release shipped on 3x720K floppies.  Mount one
 * image, or a directory of images merged into one virtual
 * filesystem (later disks add their files; duplicates keep
 * the first).  Same sliso:/ namespace, SZDD still applies. */
bool sl_fat_path_is_image(const char *path);
bool sl_fat_mount(const char *path, SlString *error);
/* Stat a virtual path.  False when not mounted / not found. */
bool sl_iso_stat(const char *vpath, bool *is_dir, uint32_t *size);
/* Read a whole virtual file into out (cleared first).
 * Files over 64 MiB are refused, matching sl_read_file. */
bool sl_iso_read(const char *vpath, SlBytes *out);
/* List immediate children of a virtual directory: cb(name,
 * is_dir, ctx) per entry, name without path.  False when the
 * directory does not exist. */
/* Microsoft SZDD installer compression (session 22): the
 * 1997-08-19 installer disc stores payloads SZDD-compressed
 * with the first filename letter replaced by '_'. Transparent
 * decompression on read; lookup falls back to the '_' name.
 * sl_szdd_decompress: strict, bounded (64 MiB out cap),
 * false on malformed input with *out cleared. */
bool sl_szdd_is_compressed(const uint8_t *data, size_t size);
/* True when the full 8-byte SZDD magic is present, even if
 * the header is then truncated/malformed: such a file is a
 * damaged installer payload and must fail to read, not be
 * handed to parsers as raw bytes. */
bool sl_szdd_has_magic(const uint8_t *data, size_t size);
bool sl_szdd_decompress(const uint8_t *data, size_t size,
                        SlBytes *out);
bool sl_iso_list(const char *vdir,
                 void (*cb)(const char *name, bool is_dir,
                            void *ctx),
                 void *ctx);

#endif /* SIMLIFE_ISO9660_H */
