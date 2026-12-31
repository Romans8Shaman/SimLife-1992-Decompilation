/* Player settings: see player_settings.h.  Session 32. */
#include "player_settings.h"

#ifdef _WIN32
/* CreateDirectoryW / MultiByteToWideChar without windows.h
 * (same direct-declaration pattern as main.c: windows.h
 * collides with the Win16 shim API names). */
__declspec(dllimport) int __stdcall CreateDirectoryW(
    const wchar_t *path, void *security);
__declspec(dllimport) int __stdcall MultiByteToWideChar(
    unsigned code_page, unsigned long flags, const char *src,
    int src_len, wchar_t *dst, int dst_len);
#endif

void PlayerSettings_init(PlayerSettings *self) {
    memset(self, 0, sizeof *self);
    self->volume_percent = 100;
    self->music_timbre = 0;
    self->game_speed = 2; /* Medium, the input default */
}

bool player_settings_window_size_usable(int width, int height) {
    return width >= 320 && width <= 7680 && height >= 240 &&
           height <= 4320;
}

int player_settings_volume_gain_q8(int volume_percent) {
    if (volume_percent < 0) volume_percent = 0;
    if (volume_percent > 100) volume_percent = 100;
    return (volume_percent * 256 + 50) / 100;
}

void player_settings_initial_window_size(const PlayerSettings *self,
                                         int scale_override,
                                         int surface_w, int surface_h,
                                         int *out_w, int *out_h) {
    if (surface_w <= 0) surface_w = 640;
    if (surface_h <= 0) surface_h = 498;
    if (scale_override >= 1 && scale_override <= 4) {
        *out_w = surface_w * scale_override;
        *out_h = surface_h * scale_override;
    } else if (self && self->window_scale >= 1 &&
               self->window_scale <= 4) {
        *out_w = surface_w * self->window_scale;
        *out_h = surface_h * self->window_scale;
    } else if (self && player_settings_window_size_usable(
                           self->window_width, self->window_height)) {
        *out_w = self->window_width;
        *out_h = self->window_height;
    } else {
        *out_w = surface_w * 2;
        *out_h = surface_h * 2;
    }
}

/* --- INI parsing (line-bounded, mirroring sound_main.c) ------ */

static const char *skip_inline_space(const char *p,
                                     const char *line_end) {
    while (p < line_end && (*p == ' ' || *p == '\t' || *p == '\r'))
        ++p;
    return p;
}
static bool starts_with_ci(const char *p, const char *line_end,
                           const char *word) {
    while (*word) {
        if (p >= line_end ||
            sl_ascii_tolower((unsigned char)*p) !=
                sl_ascii_tolower((unsigned char)*word))
            return false;
        ++p;
        ++word;
    }
    return true;
}
/* Value after "key =" on one line; false when no integer token. */
static bool parse_key_int(const char *line, const char *line_end,
                          const char *key, long *out) {
    size_t klen = strlen(key);
    const char *eq, *start;
    char *end = NULL;
    long v;
    if (!starts_with_ci(line, line_end, key)) return false;
    eq = skip_inline_space(line + klen, line_end);
    if (eq >= line_end || *eq != '=') return false;
    start = skip_inline_space(eq + 1, line_end);
    if (start >= line_end ||
        !((*start >= '0' && *start <= '9') || *start == '+' ||
          *start == '-'))
        return false;
    v = strtol(start, &end, 10);
    if (end == start) return false;
    *out = v;
    return true;
}
/* Value token after "key =" as a bounded word (for timbre /
 * fullscreen spellings).  Copies up to cap-1 chars, lowercased. */
static bool parse_key_word(const char *line, const char *line_end,
                           const char *key, char *buf, size_t cap) {
    size_t klen = strlen(key), n = 0;
    const char *eq, *p;
    if (!starts_with_ci(line, line_end, key)) return false;
    eq = skip_inline_space(line + klen, line_end);
    if (eq >= line_end || *eq != '=') return false;
    p = skip_inline_space(eq + 1, line_end);
    while (p < line_end && *p != ' ' && *p != '\t' && *p != '\r' &&
           *p != ';') {
        if (n + 1 < cap)
            buf[n++] = (char)sl_ascii_tolower((unsigned char)*p);
        ++p;
    }
    if (n == 0) return false;
    buf[n] = '\0';
    return true;
}

int player_settings_parse(PlayerSettings *self, const char *text) {
    int applied = 0;
    bool in_section = false;
    const char *p;
    if (!self || !text) return 0;
    p = text;
    while (*p) {
        const char *nl = strchr(p, '\n');
        const char *line_end = nl ? nl : p + strlen(p);
        const char *line = skip_inline_space(p, line_end);
        if (line < line_end && *line == '[') {
            const char *q;
            in_section = false;
            if (starts_with_ci(line + 1, line_end, "SimLifePort]")) {
                q = skip_inline_space(line + 13, line_end); /* past "[SimLifePort]" */
                in_section = q >= line_end || *q == ';';
            }
        } else if (in_section && line < line_end && *line != ';') {
            long v;
            char word[16];
            if (parse_key_int(line, line_end, "window_width", &v)) {
                if (v >= 320 && v <= 7680) {
                    self->window_width = (int)v;
                    ++applied;
                }
            } else if (parse_key_int(line, line_end,
                                     "window_height", &v)) {
                if (v >= 240 && v <= 4320) {
                    self->window_height = (int)v;
                    ++applied;
                }
            } else if (parse_key_int(line, line_end,
                                     "window_scale", &v)) {
                if (v >= 0 && v <= 4) {
                    self->window_scale = (int)v;
                    ++applied;
                }
            } else if (parse_key_int(line, line_end, "volume", &v)) {
                if (v < 0) v = 0;
                if (v > 100) v = 100;
                self->volume_percent = (int)v;
                ++applied;
            } else if (parse_key_int(line, line_end, "game_speed",
                                     &v)) {
                if (v >= 1 && v <= 4) {
                    self->game_speed = (int)v;
                    ++applied;
                }
            } else if (parse_key_word(line, line_end, "fullscreen",
                                      word, sizeof word)) {
                if (strcmp(word, "1") == 0 ||
                    strcmp(word, "true") == 0 ||
                    strcmp(word, "yes") == 0) {
                    self->fullscreen = true;
                    ++applied;
                } else if (strcmp(word, "0") == 0 ||
                           strcmp(word, "false") == 0 ||
                           strcmp(word, "no") == 0) {
                    self->fullscreen = false;
                    ++applied;
                }
            } else if (parse_key_word(line, line_end, "map_style",
                                      word, sizeof word)) {
                if (strcmp(word, "readable") == 0 ||
                    strcmp(word, "0") == 0) {
                    self->map_style = 0;
                    ++applied;
                } else if (strcmp(word, "classic") == 0 ||
                           strcmp(word, "1") == 0) {
                    self->map_style = 1;
                    ++applied;
                }
            } else if (parse_key_word(line, line_end,
                                      "music_timbre", word,
                                      sizeof word)) {
                if (strcmp(word, "gm") == 0 || strcmp(word, "0") == 0) {
                    self->music_timbre = 0;
                    ++applied;
                } else if (strcmp(word, "fm") == 0 ||
                           strcmp(word, "1") == 0) {
                    self->music_timbre = 1;
                    ++applied;
                } else if (strcmp(word, "all") == 0 ||
                           strcmp(word, "2") == 0) {
                    self->music_timbre = 2;
                    ++applied;
                }
            }
        }
        if (!nl) break;
        p = nl + 1;
    }
    return applied;
}

SlString player_settings_text(const PlayerSettings *self) {
    SlString out;
    char buf[320];
    static const char *const timbre_names[3] = {"gm", "fm", "all"};
    int timbre = self ? self->music_timbre : 0;
    sl_string_init(&out);
    if (timbre < 0 || timbre > 2) timbre = 0;
    snprintf(buf, sizeof buf,
             "[SimLifePort]\n"
             "window_width=%d\n"
             "window_height=%d\n"
             "window_scale=%d\n"
             "fullscreen=%d\n"
             "volume=%d\n"
             "music_timbre=%s\n"
             "map_style=%s\n"
             "game_speed=%d\n",
             self ? self->window_width : 0,
             self ? self->window_height : 0,
             self && self->window_scale >= 0 &&
                     self->window_scale <= 4
                 ? self->window_scale
                 : 0,
             self && self->fullscreen ? 1 : 0,
             self ? self->volume_percent : 100,
             timbre_names[timbre],
             self && self->map_style == 1 ? "classic"
                                          : "readable",
             self && self->game_speed >= 1 && self->game_speed <= 4
                 ? self->game_speed
                 : 2);
    sl_string_assign(&out, buf);
    return out;
}

bool player_settings_load(PlayerSettings *self, const char *path) {
    SlBytes bytes;
    bool ok;
    if (!self || !path || !*path) return false;
    sl_bytes_init(&bytes);
    ok = sl_read_file(path, &bytes) && bytes.size <= (1u << 20);
    if (ok && bytes.size > 0) {
        /* Parse needs a NUL-terminated copy. */
        char *text = (char *)sl_malloc(bytes.size + 1);
        memcpy(text, bytes.data, bytes.size);
        text[bytes.size] = '\0';
        player_settings_parse(self, text);
        free(text);
    }
    sl_bytes_free(&bytes);
    return ok;
}

/* Create every parent directory of path (best effort: an
 * already-existing directory is success; other failures are
 * reported by the atomic write that follows). */
static void make_parent_dirs(const char *path) {
    SlString copy;
    char *s;
    size_t i, n;
    sl_string_init(&copy);
    sl_string_assign(&copy, path);
    s = copy.data;
    if (!s) {
        sl_string_free(&copy);
        return;
    }
    n = strlen(s);
    for (i = 1; i < n; ++i) {
        if (s[i] == '/' || s[i] == '\\') {
            char saved = s[i];
            s[i] = '\0';
            if (s[0] && strcmp(s, ".") != 0) {
#ifdef _WIN32
                wchar_t wide[4096];
                int wn = MultiByteToWideChar(65001 /* CP_UTF8 */, 0,
                                             s, -1, wide, 4096);
                if (wn > 0) CreateDirectoryW(wide, NULL);
#else
                mkdir(s, 0777);
#endif
            }
            s[i] = saved;
        }
    }
    sl_string_free(&copy);
}

bool player_settings_save(const PlayerSettings *self, const char *path,
                          SlString *error) {
    SlString text;
    bool ok;
    if (!self || !path || !*path) {
        if (error) sl_string_assign(error, "no settings path");
        return false;
    }
    make_parent_dirs(path);
    text = player_settings_text(self);
    ok = sl_write_file_atomic_err(path, sl_string_cstr(&text),
                                  strlen(sl_string_cstr(&text)),
                                  error);
    sl_string_free(&text);
    return ok;
}
