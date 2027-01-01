/* Platform backends.  See platform.h for the interface contract and
 * which backends are tested where.  Only this translation unit (and
 * the WinMain shim in main.c) may include OS/SDL headers; the core
 * library stays portable C17.
 *
 */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "platform.h"
#include "render.h"

#include <time.h>

#if defined(__linux__) || defined(__unix__) || defined(__APPLE__)
#include <errno.h>
#include <limits.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#ifdef SIMLIFE_HAVE_SDL
/* We provide our own main(); SDL must not rename it or require
 * SDL2main/SDL3main.  SDL_SetMainReady() is called before SDL_Init. */
#define SDL_MAIN_HANDLED 1
#if SIMLIFE_SDL_MAJOR >= 3
#include <SDL3/SDL.h>
#else
#include <SDL.h>
#endif
#endif /* SIMLIFE_HAVE_SDL */

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif /* _WIN32 */

/* Render API: render.h (Framebuffer_*, Palette, default_palette). */

void PlatformEvent_init(PlatformEvent *self) {
    memset(self, 0, sizeof *self);
    self->type = PlatformEventType_None;
}

bool platform_event_carries_modifiers(PlatformEventType type) {
    switch (type) {
        case PlatformEventType_KeyDown:
        case PlatformEventType_KeyUp:
        case PlatformEventType_Char:
        case PlatformEventType_MouseMove:
        case PlatformEventType_MouseDown:
        case PlatformEventType_MouseUp:
        case PlatformEventType_MouseDoubleClick:
            return true;
        default:
            return false;
    }
}

void PlatformEventQueue_init(PlatformEventQueue *self) {
    SL_VEC_INIT(self->queue_);
    self->head_ = 0;
}
void PlatformEventQueue_free(PlatformEventQueue *self) {
    SL_VEC_FREE(self->queue_);
    self->head_ = 0;
}
void PlatformEventQueue_push(PlatformEventQueue *self,
                             const PlatformEvent *event) {
    if (self->head_ == self->queue_.size && self->head_ > 0) {
        SL_VEC_CLEAR(self->queue_);
        self->head_ = 0;
    } else if (self->head_ >= 1024) {
        /* Hunt 3: a queue that never fully drains (steady event
         * stream, consumer keeping up) otherwise grows the vector
         * forever -- 1M pop/push pairs with 2 pending held 58 MB.
         * Compact the consumed prefix once it is worth moving. */
        size_t live = self->queue_.size - self->head_;
        memmove(self->queue_.data, self->queue_.data + self->head_,
                live * sizeof *self->queue_.data);
        self->queue_.size = live;
        self->head_ = 0;
    }
    /* Coalesce mouse motion onto a pending tail move (Win16/Win32
     * WM_MOUSEMOVE semantics): latest position/modifiers win, and
     * a motion flood cannot starve timer/quit behind stale moves. */
    if (event->type == PlatformEventType_MouseMove &&
        self->queue_.size > self->head_ &&
        self->queue_.data[self->queue_.size - 1].type ==
            PlatformEventType_MouseMove) {
        self->queue_.data[self->queue_.size - 1] = *event;
        return;
    }
    SL_VEC_PUSH(self->queue_, *event);
}
bool PlatformEventQueue_pop(PlatformEventQueue *self, PlatformEvent *out) {
    if (PlatformEventQueue_empty(self)) return false;
    *out = self->queue_.data[self->head_++];
    if (self->head_ == self->queue_.size) {
        SL_VEC_CLEAR(self->queue_);
        self->head_ = 0;
    }
    return true;
}
bool PlatformEventQueue_empty(const PlatformEventQueue *self) {
    return self->head_ >= self->queue_.size;
}
size_t PlatformEventQueue_size(const PlatformEventQueue *self) {
    return self->queue_.size - self->head_;
}
void PlatformEventQueue_clear(PlatformEventQueue *self) {
    SL_VEC_CLEAR(self->queue_);
    self->head_ = 0;
}

void PlatformTimer_init(PlatformTimer *self) {
    self->running_ = false;
    self->interval_ms_ = 0;
    self->deadline_ms_ = 0;
}
void PlatformTimer_start(PlatformTimer *self, uint64_t now_ms,
                         uint64_t interval_ms) {
    self->interval_ms_ = interval_ms;
    /* Saturate: a wrapping deadline fires immediately and then
     * every poll (hunt 3 synthetic-clock probe). */
    self->deadline_ms_ = interval_ms > UINT64_MAX - now_ms
                             ? UINT64_MAX
                             : now_ms + interval_ms;
    self->running_ = interval_ms > 0;
}
void PlatformTimer_stop(PlatformTimer *self) { self->running_ = false; }
bool PlatformTimer_running(const PlatformTimer *self) {
    return self->running_;
}
uint64_t PlatformTimer_interval_ms(const PlatformTimer *self) {
    return self->interval_ms_;
}
uint64_t PlatformTimer_deadline_ms(const PlatformTimer *self) {
    return self->deadline_ms_;
}
bool PlatformTimer_poll(PlatformTimer *self, uint64_t now_ms) {
    if (!self->running_ || now_ms < self->deadline_ms_) return false;
    if (self->interval_ms_ > UINT64_MAX - self->deadline_ms_) {
        self->deadline_ms_ = UINT64_MAX;
        self->running_ = false; /* no representable next deadline */
    } else {
        /* Absolute deadline += interval: no drift accumulation. */
        self->deadline_ms_ += self->interval_ms_;
    }
    return true;
}

void PlatformWindowConfig_init(PlatformWindowConfig *self) {
    sl_string_init(&self->title);
    sl_string_assign(&self->title, "SimLife (native port)");
    self->width = 512;
    self->height = 256;
    self->fullscreen = false;
}
void PlatformWindowConfig_free(PlatformWindowConfig *self) {
    sl_string_free(&self->title);
    self->width = 0;
    self->height = 0;
}
void PlatformWindowConfig_assign(PlatformWindowConfig *dst,
                                 const PlatformWindowConfig *src) {
    if (dst == src) return;
    sl_string_assign(&dst->title, sl_string_cstr(&src->title));
    dst->width = src->width;
    dst->height = src->height;
    dst->fullscreen = src->fullscreen;
}

bool Platform_create_window(Platform *self,
                            const PlatformWindowConfig *config) {
    return self->vtable->create_window(self, config);
}
bool Platform_poll_event(Platform *self, PlatformEvent *event) {
    return self->vtable->poll_event(self, event);
}
bool Platform_present(Platform *self, const Framebuffer *framebuffer) {
    return self->vtable->present(self, framebuffer);
}
void Platform_set_timer(Platform *self, uint64_t interval_ms) {
    self->vtable->set_timer(self, interval_ms);
}
uint64_t Platform_now_ms(Platform *self) {
    return self->vtable->now_ms(self);
}
const char *Platform_backend_name(Platform *self) {
    return self->vtable->backend_name(self);
}
void Platform_destroy(Platform *self) {
    if (self) self->vtable->destroy(self);
}
void Platform_warp_cursor(Platform *self, int x, int y) {
    if (self && self->vtable->warp_cursor)
        self->vtable->warp_cursor(self, x, y);
}
bool Platform_set_cursor_image(Platform *self, int hot_x, int hot_y,
                               const uint8_t and_mask[128],
                               const uint8_t xor_mask[128]) {
    if (!self || !and_mask || !xor_mask ||
        !self->vtable->set_cursor_image)
        return false;
    return self->vtable->set_cursor_image(self, hot_x, hot_y,
                                          and_mask, xor_mask);
}
bool Platform_set_system_cursor(Platform *self, int which) {
    if (!self || !self->vtable->set_system_cursor) return false;
    return self->vtable->set_system_cursor(self, which);
}
bool Platform_set_window_icon(Platform *self,
                              const uint8_t rgba[32 * 32 * 4]) {
    if (!self || !rgba || !self->vtable->set_window_icon)
        return false;
    return self->vtable->set_window_icon(self, rgba);
}
bool Platform_set_fullscreen(Platform *self, bool fullscreen) {
    if (!self || !self->vtable->set_fullscreen) return false;
    return self->vtable->set_fullscreen(self, fullscreen);
}
bool Platform_is_fullscreen(Platform *self) {
    if (!self || !self->vtable->is_fullscreen) return false;
    return self->vtable->is_fullscreen(self);
}
bool Platform_set_window_size(Platform *self, int width,
                              int height) {
    if (!self || !self->vtable->set_window_size) return false;
    if (width < 320 || width > 7680 || height < 240 ||
        height > 4320)
        return false;
    return self->vtable->set_window_size(self, width, height);
}

/* ------------------------------------------------------------------ */
/* Headless backend (always available; the tested path)              */
/* ------------------------------------------------------------------ */

static bool headless_create_window(Platform *self,
                                   const PlatformWindowConfig *config) {
    return HeadlessPlatform_create_window((HeadlessPlatform *)self->impl,
                                          config);
}
static bool headless_poll_event(Platform *self, PlatformEvent *event) {
    return HeadlessPlatform_poll_event((HeadlessPlatform *)self->impl,
                                       event);
}
static bool headless_present(Platform *self,
                             const Framebuffer *framebuffer) {
    return HeadlessPlatform_present((HeadlessPlatform *)self->impl,
                                    framebuffer);
}
static void headless_set_timer(Platform *self, uint64_t interval_ms) {
    HeadlessPlatform_set_timer((HeadlessPlatform *)self->impl, interval_ms);
}
static uint64_t headless_now_ms(Platform *self) {
    return HeadlessPlatform_now_ms((const HeadlessPlatform *)self->impl);
}
static const char *headless_backend_name(Platform *self) {
    return HeadlessPlatform_backend_name(
        (const HeadlessPlatform *)self->impl);
}
static void headless_destroy(Platform *self) {
    HeadlessPlatform *impl = (HeadlessPlatform *)self->impl;
    HeadlessPlatform_free(impl);
    free(impl);
}
static void headless_warp_cursor(Platform *self, int x, int y) {
    HeadlessPlatform *impl = (HeadlessPlatform *)self->impl;
    impl->cursor_x_ = x;
    impl->cursor_y_ = y;
}
static bool headless_set_cursor_image(Platform *self, int hot_x,
                                      int hot_y,
                                      const uint8_t and_mask[128],
                                      const uint8_t xor_mask[128]) {
    HeadlessPlatform *impl = (HeadlessPlatform *)self->impl;
    uint64_t h = 14695981039346656037ull;
    int i;
    for (i = 0; i < 128; ++i) {
        h = (h ^ and_mask[i]) * 1099511628211ull;
        h = (h ^ xor_mask[i]) * 1099511628211ull;
    }
    impl->cursor_hot_x_ = hot_x;
    impl->cursor_hot_y_ = hot_y;
    impl->cursor_system_ = -1;
    impl->cursor_checksum_ = h;
    return true;
}
static bool headless_set_system_cursor(Platform *self, int which) {
    HeadlessPlatform *impl = (HeadlessPlatform *)self->impl;
    impl->cursor_system_ = which;
    impl->cursor_checksum_ = 0;
    return true;
}
static bool headless_set_window_icon(
    Platform *self, const uint8_t rgba[32 * 32 * 4]) {
    HeadlessPlatform *impl = (HeadlessPlatform *)self->impl;
    uint64_t h = 14695981039346656037ull;
    int i;
    for (i = 0; i < 32 * 32 * 4; ++i)
        h = (h ^ rgba[i]) * 1099511628211ull;
    impl->icon_checksum_ = h;
    return true;
}
static bool headless_set_fullscreen(Platform *self, bool fullscreen) {
    HeadlessPlatform *impl = (HeadlessPlatform *)self->impl;
    impl->fullscreen_ = fullscreen;
    impl->config_.fullscreen = fullscreen;
    return true;
}
static bool headless_is_fullscreen(Platform *self) {
    return ((HeadlessPlatform *)self->impl)->fullscreen_;
}
static bool headless_set_window_size(Platform *self, int width,
                                     int height) {
    HeadlessPlatform *impl = (HeadlessPlatform *)self->impl;
    PlatformEvent event;
    if (impl->fullscreen_) return false;
    impl->config_.width = width;
    impl->config_.height = height;
    /* Emulate the OS Resize the real backends generate. */
    PlatformEvent_init(&event);
    event.type = PlatformEventType_Resize;
    event.width = width;
    event.height = height;
    PlatformEventQueue_push(&impl->queue_, &event);
    return true;
}
static const PlatformVTable kHeadlessVTable = {
    headless_create_window, headless_poll_event, headless_present,
    headless_set_timer,     headless_now_ms,     headless_backend_name,
    headless_destroy,       headless_warp_cursor,
    headless_set_cursor_image, headless_set_system_cursor,
    headless_set_window_icon, headless_set_fullscreen,
    headless_is_fullscreen, headless_set_window_size};
void HeadlessPlatform_cursor_state(const HeadlessPlatform *self,
                                   int *system, int *hot_x,
                                   int *hot_y, uint64_t *checksum) {
    if (!self) return;
    if (system) *system = self->cursor_system_;
    if (hot_x) *hot_x = self->cursor_hot_x_;
    if (hot_y) *hot_y = self->cursor_hot_y_;
    if (checksum) *checksum = self->cursor_checksum_;
}
void HeadlessPlatform_cursor_pos(const HeadlessPlatform *self,
                                 int *x, int *y) {
    if (x) *x = self->cursor_x_;
    if (y) *y = self->cursor_y_;
}

void HeadlessPlatform_init(HeadlessPlatform *self) {
    self->platform.vtable = &kHeadlessVTable;
    self->platform.impl = self;
    PlatformWindowConfig_init(&self->config_);
    PlatformEventQueue_init(&self->queue_);
    PlatformTimer_init(&self->timer_);
    self->now_ms_ = 0;
    self->frames_presented_ = 0;
    self->last_checksum_ = 0;
    self->cursor_x_ = 0;
    self->cursor_y_ = 0;
    self->cursor_hot_x_ = 0;
    self->cursor_hot_y_ = 0;
    self->cursor_system_ = 0;
    self->cursor_checksum_ = 0;
    self->icon_checksum_ = 0;
    self->fullscreen_ = false;
}
void HeadlessPlatform_free(HeadlessPlatform *self) {
    PlatformWindowConfig_free(&self->config_);
    PlatformEventQueue_free(&self->queue_);
}
HeadlessPlatform *HeadlessPlatform_from_platform(Platform *platform) {
    if (!platform || platform->vtable != &kHeadlessVTable) return NULL;
    return (HeadlessPlatform *)platform->impl;
}
bool HeadlessPlatform_create_window(HeadlessPlatform *self,
                                    const PlatformWindowConfig *config) {
    PlatformWindowConfig_assign(&self->config_, config);
    self->fullscreen_ = config->fullscreen;
    return true;
}
bool HeadlessPlatform_is_fullscreen(const HeadlessPlatform *self) {
    return self && self->fullscreen_;
}
bool HeadlessPlatform_poll_event(HeadlessPlatform *self,
                                 PlatformEvent *event) {
    return PlatformEventQueue_pop(&self->queue_, event);
}
bool HeadlessPlatform_present(HeadlessPlatform *self,
                              const Framebuffer *framebuffer) {
    if (Framebuffer_empty(framebuffer)) return false;
    ++self->frames_presented_;
    self->last_checksum_ = Framebuffer_checksum(framebuffer);
    return true;
}
void HeadlessPlatform_set_timer(HeadlessPlatform *self,
                                uint64_t interval_ms) {
    PlatformTimer_start(&self->timer_, self->now_ms_, interval_ms);
}
uint64_t HeadlessPlatform_now_ms(const HeadlessPlatform *self) {
    return self->now_ms_;
}
const char *HeadlessPlatform_backend_name(const HeadlessPlatform *self) {
    (void)self;
    return "headless";
}
void HeadlessPlatform_inject_event(HeadlessPlatform *self,
                                   const PlatformEvent *event) {
    PlatformEventQueue_push(&self->queue_, event);
}
void HeadlessPlatform_advance_time(HeadlessPlatform *self,
                                   uint64_t delta_ms) {
    int i;
    self->now_ms_ = delta_ms > UINT64_MAX - self->now_ms_
                        ? UINT64_MAX
                        : self->now_ms_ + delta_ms;
    /* Cap catch-up so a huge advance cannot flood the queue; any
     * remaining due firings are delivered on the next advance. */
    for (i = 0; i < 10000 &&
                PlatformTimer_poll(&self->timer_, self->now_ms_);
         ++i) {
        PlatformEvent event;
        PlatformEvent_init(&event);
        event.type = PlatformEventType_Timer;
        event.timestamp_ms = self->now_ms_;
        PlatformEventQueue_push(&self->queue_, &event);
    }
}
uint64_t HeadlessPlatform_frames_presented(const HeadlessPlatform *self) {
    return self->frames_presented_;
}
uint64_t HeadlessPlatform_last_checksum(const HeadlessPlatform *self) {
    return self->last_checksum_;
}
const PlatformWindowConfig *HeadlessPlatform_config(
    const HeadlessPlatform *self) {
    return &self->config_;
}

/* ------------------------------------------------------------------ */
/* Portable helpers and file paths                                   */
/* ------------------------------------------------------------------ */

uint64_t steady_now_ms(void) {
#ifdef _WIN32
    return (uint64_t)GetTickCount64();
#elif defined(CLOCK_MONOTONIC)
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
        timespec_get(&ts, TIME_UTC); /* never read uninitialised ts */
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
#else
    struct timespec ts;
    timespec_get(&ts, TIME_UTC);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
#endif
}

void sleep_ms(uint64_t ms) {
    if (ms == 0) return;
#ifdef _WIN32
    /* Chunk: (DWORD)ms truncates, and 0xFFFFFFFF is INFINITE. */
    while (ms > 0) {
        DWORD chunk = ms > 0xfffffffeull ? 0xfffffffeu : (DWORD)ms;
        Sleep(chunk);
        ms -= chunk;
    }
#elif defined(CLOCK_MONOTONIC)
    struct timespec ts;
    ts.tv_sec = (time_t)(ms / 1000u);
    ts.tv_nsec = (long)(ms % 1000u) * 1000000L;
    while (nanosleep(&ts, &ts) != 0) {
        /* Interrupted: ts now holds the remainder.  Any other
         * error (EINVAL cannot occur for this ts) must not spin. */
        if (errno != EINTR) break;
    }
#else
    /* No portable C17 sleep; busy-wait on the monotonic-ish clock. */
    uint64_t end = steady_now_ms() + ms;
    while (steady_now_ms() < end) {
    }
#endif
}

#ifdef _WIN32
/* Wide (UTF-16) -> UTF-8 SlString; empty on failure. */
static SlString wide_to_utf8(const wchar_t *wide, int length) {
    SlString out;
    int need;
    sl_string_init(&out);
    if (length <= 0) return out;
    need = WideCharToMultiByte(CP_UTF8, 0, wide, length, NULL, 0, NULL,
                               NULL);
    if (need <= 0) return out;
    sl_string_reserve(&out, (size_t)need);
    WideCharToMultiByte(CP_UTF8, 0, wide, length, out.data, need, NULL,
                        NULL);
    out.size = (size_t)need;
    out.data[out.size] = '\0';
    return out;
}
static SlString parent_dir_of(SlString *path) {
    /* Strip the last component (either separator), as
     * std::filesystem::path::parent_path did for our inputs. */
    size_t i = path->size;
    while (i > 0 && path->data[i - 1] != '\\' && path->data[i - 1] != '/')
        i--;
    if (i > 0) {
        path->size = i - 1;
        path->data[path->size] = '\0';
        if (path->size == 0) sl_string_assign(path, "\\");
    }
    return *path;
}
#endif

SlString executable_dir(void) {
#ifdef _WIN32
    size_t cap = 1024;
    for (;;) {
        wchar_t *buffer = (wchar_t *)sl_malloc(cap * sizeof *buffer);
        DWORD length =
            GetModuleFileNameW(NULL, buffer, (DWORD)cap);
        if (length == 0) {
            free(buffer);
            break;
        }
        if (length < cap) {
            SlString path = wide_to_utf8(buffer, (int)length);
            free(buffer);
            return parent_dir_of(&path);
        }
        free(buffer);
        cap *= 2;
    }
#elif defined(__linux__)
    {
        char buffer[PATH_MAX];
        ssize_t length =
            readlink("/proc/self/exe", buffer, sizeof buffer - 1);
        if (length > 0) {
            SlString path;
            size_t i;
            sl_string_init(&path);
            sl_string_assign_n(&path, buffer, (size_t)length);
            i = path.size;
            while (i > 0 && path.data[i - 1] != '/') i--;
            if (i > 0) {
                path.size = i - 1;
                path.data[path.size] = '\0';
                if (path.size == 0) sl_string_assign(&path, "/");
            }
            return path;
        }
    }
#endif
    {
        SlString cwd;
        sl_string_init(&cwd);
#ifdef _WIN32
        {
            DWORD need = GetCurrentDirectoryW(0, NULL);
            if (need > 0) {
                wchar_t *buffer =
                    (wchar_t *)sl_malloc((size_t)need * sizeof *buffer);
                DWORD got = GetCurrentDirectoryW(need, buffer);
                if (got > 0 && got < need)
                    cwd = wide_to_utf8(buffer, (int)got);
                free(buffer);
            }
        }
#elif defined(__linux__) || defined(__unix__) || defined(__APPLE__)
        {
            char buffer[PATH_MAX];
            if (getcwd(buffer, sizeof buffer))
                sl_string_assign(&cwd, buffer);
        }
#endif
        if (sl_string_empty(&cwd)) sl_string_assign(&cwd, ".");
        return cwd;
    }
}

static SlString join2(const char *a, const char *b) {
    SlString out;
    char buf[4096];
    sl_string_init(&out);
    if (sl_path_join(buf, sizeof buf, a, b)) {
        sl_string_assign(&out, buf);
    } else {
        /* Overlong: fall back to plain concatenation. */
        sl_string_assign(&out, a);
        sl_string_append(&out, "/");
        sl_string_append(&out, b);
    }
    return out;
}

SlString user_data_dir(void) {
#ifdef _WIN32
    const char *appdata = getenv("APPDATA");
    if (appdata && *appdata) return join2(appdata, "SimLifePort");
#else
    const char *xdg = getenv("XDG_DATA_HOME");
    const char *home;
    SlString base, out;
    if (xdg && *xdg) return join2(xdg, "simlife-port");
    home = getenv("HOME");
    if (home && *home) {
        base = join2(home, ".local/share");
        out = join2(sl_string_cstr(&base), "simlife-port");
        sl_string_free(&base);
        return out;
    }
#endif
    return executable_dir();
}

static bool is_regular_file(const char *path) {
    /* UTF-8-safe (RC1: GetFileAttributesA mangled non-ASCII). */
    return sl_path_is_regular_file(path);
}

SlString resolve_data_file(const char *filename) {
    SlString exe_dir = executable_dir();
    SlString user_dir = user_data_dir();
    SlString candidates[3];
    int i;
    candidates[0] = join2(sl_string_cstr(&exe_dir), filename);
    sl_string_init(&candidates[1]);
    sl_string_assign(&candidates[1], filename);
    candidates[2] = join2(sl_string_cstr(&user_dir), filename);
    sl_string_free(&exe_dir);
    sl_string_free(&user_dir);
    for (i = 0; i < 3; ++i) {
        if (is_regular_file(sl_string_cstr(&candidates[i]))) {
            SlString found = candidates[i];
            int j;
            for (j = 0; j < 3; ++j)
                if (j != i) sl_string_free(&candidates[j]);
            return found;
        }
    }
    /* canonical place to tell the user to put it */
    sl_string_free(&candidates[1]);
    sl_string_free(&candidates[2]);
    return candidates[0];
}

/* ------------------------------------------------------------------ */
/* SDL backend (SIMLIFE_HAVE_SDL only; untested on session-4 machine) */
/* ------------------------------------------------------------------ */
#ifdef SIMLIFE_HAVE_SDL

typedef struct {
    Platform platform;
    bool initialised_;
    SDL_Window *window_;
    SDL_Renderer *renderer_;
    SDL_Texture *texture_;
    int texture_w_;
    int texture_h_;
    PlatformEventQueue queue_;
    PlatformTimer timer_;
    int buttons_; /* kButtonHeld* tracked in queue order */
    SDL_Cursor *cursor_; /* s28 owned custom/system cursor */
    /* Session 28 item 6 present cache: reused ARGB conversion
     * buffer + previous presented pixels/window size for the
     * unchanged-frame skip.  Previously present malloc'd
     * 1.27 MB and converted/uploaded the full surface every
     * frame, static or not. */
    uint32_t *argb_;
    size_t argb_cap_;
    uint8_t *prev_pixels_;
    int prev_w_, prev_h_, prev_window_w_, prev_window_h_;
    uint32_t lut_[256];
    bool lut_ready_;
    bool fullscreen_; /* s32: tracked toggle state */
} SdlPlatform;

static int sdl_modifiers(int mod) {
    int out = 0;
    if (mod & KMOD_SHIFT) out |= kModShift;
    if (mod & KMOD_CTRL) out |= kModControl;
    if (mod & KMOD_ALT) out |= kModAlt;
    if (mod & KMOD_CAPS) out |= kModCapsLock;
    if (mod & KMOD_NUM) out |= kModNumLock;
    return out;
}

static int sdl_button_bit(int button) {
    return button == 1 ? kButtonHeldLeft
           : button == 3 ? kButtonHeldRight
           : button == 2 ? kButtonHeldMiddle
                         : 0;
}
static void sdl_capture_mouse(bool capture) {
#if SIMLIFE_SDL_MAJOR >= 3
    SDL_CaptureMouse(capture);
#else
    SDL_CaptureMouse(capture ? SDL_TRUE : SDL_FALSE);
#endif
}
/* Sweep 3: SDL delivers no Char events unless text input is
 * started, so SpeciesLab rename typing was dead on the SDL
 * backend (Win32 WM_CHAR worked).  Text input gives UTF-8;
 * emit one Char per code point.  Control keys produce no
 * text input, so Return/Backspace/Escape/Tab also synthesise
 * the WM_CHAR TranslateMessage would have made (rename
 * commit/cancel/erase and the ASCII Tab accelerator). */
static void sdl_push_char(SdlPlatform *self, uint32_t ch) {
    PlatformEvent event;
    PlatformEvent_init(&event);
    event.type = PlatformEventType_Char;
    event.character = ch;
    event.timestamp_ms = steady_now_ms();
    event.modifiers = sdl_modifiers(SDL_GetModState());
    PlatformEventQueue_push(&self->queue_, &event);
}
static void sdl_push_text(SdlPlatform *self, const char *text) {
    const unsigned char *p = (const unsigned char *)text;
    while (*p) {
        uint32_t ch;
        int extra;
        if (*p < 0x80) { ch = *p; extra = 0; }
        else if ((*p & 0xe0) == 0xc0) { ch = *p & 0x1f; extra = 1; }
        else if ((*p & 0xf0) == 0xe0) { ch = *p & 0x0f; extra = 2; }
        else if ((*p & 0xf8) == 0xf0) { ch = *p & 0x07; extra = 3; }
        else { ++p; continue; } /* invalid lead byte: skip */
        ++p;
        bool ok = true;
        for (int i = 0; i < extra; ++i) {
            if ((p[i] & 0xc0) != 0x80) { ok = false; break; }
            ch = (ch << 6) | (uint32_t)(p[i] & 0x3f);
        }
        if (!ok) continue;
        p += extra;
        if (ch != 0) sdl_push_char(self, ch);
    }
}

static void sdl_pump_events(SdlPlatform *self) {
    SDL_Event sdl_event;
    while (SDL_PollEvent(&sdl_event)) {
        PlatformEvent event;
        PlatformEvent_init(&event);
        event.timestamp_ms = steady_now_ms();
#if SIMLIFE_SDL_MAJOR >= 3
        switch (sdl_event.type) {
            case SDL_EVENT_QUIT:
                event.type = PlatformEventType_Quit;
                break;
            case SDL_EVENT_KEY_DOWN:
            case SDL_EVENT_KEY_UP:
                event.type = sdl_event.type == SDL_EVENT_KEY_DOWN
                                 ? PlatformEventType_KeyDown
                                 : PlatformEventType_KeyUp;
                event.key = (int)sdl_event.key.key;
                event.repeat = sdl_event.key.repeat;
                event.modifiers = sdl_modifiers(sdl_event.key.mod);
                break;
            case SDL_EVENT_MOUSE_MOTION:
                event.type = PlatformEventType_MouseMove;
                event.x = (int)sdl_event.motion.x;
                event.y = (int)sdl_event.motion.y;
                event.modifiers = sdl_modifiers(SDL_GetModState());
                break;
            case SDL_EVENT_MOUSE_BUTTON_DOWN:
            case SDL_EVENT_MOUSE_BUTTON_UP:
                event.type =
                    sdl_event.type == SDL_EVENT_MOUSE_BUTTON_DOWN
                        ? PlatformEventType_MouseDown
                        : PlatformEventType_MouseUp;
                event.button = sdl_event.button.button;
                if (event.type == PlatformEventType_MouseDown &&
                    sdl_event.button.clicks == 2)
                    event.type = PlatformEventType_MouseDoubleClick;
                event.x = (int)sdl_event.button.x;
                event.y = (int)sdl_event.button.y;
                event.modifiers = sdl_modifiers(SDL_GetModState());
                break;
            case SDL_EVENT_WINDOW_RESIZED:
                event.type = PlatformEventType_Resize;
                event.width = sdl_event.window.data1;
                event.height = sdl_event.window.data2;
                break;
            case SDL_EVENT_WINDOW_FOCUS_LOST:
                event.type = PlatformEventType_FocusLost;
                break;
            case SDL_EVENT_WINDOW_MINIMIZED:
                event.type = PlatformEventType_Minimized;
                break;
            case SDL_EVENT_WINDOW_FOCUS_GAINED:
                event.type = PlatformEventType_FocusGained;
                break;
            case SDL_EVENT_WINDOW_RESTORED:
                event.type = PlatformEventType_Restored;
                break;
            case SDL_EVENT_TEXT_INPUT:
                sdl_push_text(self, sdl_event.text.text);
                continue;
            default:
                continue;
        }
#else
        switch (sdl_event.type) {
            case SDL_QUIT:
                event.type = PlatformEventType_Quit;
                break;
            case SDL_KEYDOWN:
            case SDL_KEYUP:
                event.type = sdl_event.type == SDL_KEYDOWN
                                 ? PlatformEventType_KeyDown
                                 : PlatformEventType_KeyUp;
                event.key = (int)sdl_event.key.keysym.sym;
                event.repeat = sdl_event.key.repeat != 0;
                event.modifiers =
                    sdl_modifiers(sdl_event.key.keysym.mod);
                break;
            case SDL_MOUSEMOTION:
                event.type = PlatformEventType_MouseMove;
                event.x = sdl_event.motion.x;
                event.y = sdl_event.motion.y;
                event.modifiers = sdl_modifiers(SDL_GetModState());
                break;
            case SDL_MOUSEBUTTONDOWN:
            case SDL_MOUSEBUTTONUP:
                event.type = sdl_event.type == SDL_MOUSEBUTTONDOWN
                                 ? PlatformEventType_MouseDown
                                 : PlatformEventType_MouseUp;
                event.button = sdl_event.button.button;
                if (event.type == PlatformEventType_MouseDown &&
                    sdl_event.button.clicks == 2)
                    event.type = PlatformEventType_MouseDoubleClick;
                event.x = sdl_event.button.x;
                event.y = sdl_event.button.y;
                event.modifiers = sdl_modifiers(SDL_GetModState());
                break;
            case SDL_WINDOWEVENT:
                if (sdl_event.window.event ==
                    SDL_WINDOWEVENT_FOCUS_LOST) {
                    event.type = PlatformEventType_FocusLost;
                    break;
                }
                if (sdl_event.window.event ==
                    SDL_WINDOWEVENT_MINIMIZED) {
                    event.type = PlatformEventType_Minimized;
                    break;
                }
                if (sdl_event.window.event ==
                    SDL_WINDOWEVENT_FOCUS_GAINED) {
                    event.type = PlatformEventType_FocusGained;
                    break;
                }
                if (sdl_event.window.event ==
                    SDL_WINDOWEVENT_RESTORED) {
                    event.type = PlatformEventType_Restored;
                    break;
                }
                /* SIZE_CHANGED fires for every resize (maximize,
                 * restore, programmatic); RESIZED alone left the
                 * main loop's window size -- and mouse mapping --
                 * stale after those (item 6). */
                if (sdl_event.window.event != SDL_WINDOWEVENT_RESIZED &&
                    sdl_event.window.event !=
                        SDL_WINDOWEVENT_SIZE_CHANGED) {
                    continue;
                }
                event.type = PlatformEventType_Resize;
                event.width = sdl_event.window.data1;
                event.height = sdl_event.window.data2;
                break;
            case SDL_TEXTINPUT:
                sdl_push_text(self, sdl_event.text.text);
                continue;
            default:
                continue;
        }
#endif
        /* Held-button state + capture (sweep 3): capture so a
         * drag released outside the window still delivers the
         * button-up (Win32 backend SetCapture equivalent). */
        if (event.type == PlatformEventType_MouseDown ||
            event.type == PlatformEventType_MouseDoubleClick) {
            self->buttons_ |= sdl_button_bit(event.button);
            sdl_capture_mouse(true);
        } else if (event.type == PlatformEventType_MouseUp) {
            self->buttons_ &= ~sdl_button_bit(event.button);
            if (self->buttons_ == 0) sdl_capture_mouse(false);
        }
        if (event.type == PlatformEventType_MouseMove ||
            event.type == PlatformEventType_MouseDown ||
            event.type == PlatformEventType_MouseUp ||
            event.type == PlatformEventType_MouseDoubleClick)
            event.buttons = self->buttons_;
        PlatformEventQueue_push(&self->queue_, &event);
        if (event.type == PlatformEventType_KeyDown) {
            /* WM_CHAR equivalents for control keys (above). */
            const int vk = vk_from_backend_key(PlatformBackend_Sdl,
                                               event.key);
            if (vk == 0x0d || vk == 0x08 || vk == 0x1b || vk == 0x09)
                sdl_push_char(self, (uint32_t)vk);
        }
    }
}

static bool sdl_create_window(Platform *platform,
                              const PlatformWindowConfig *config) {
    SdlPlatform *self = (SdlPlatform *)platform->impl;
    if (self->window_ != NULL)
        return self->renderer_ != NULL; /* idempotent; no leak */
    SDL_SetMainReady();
#if SIMLIFE_SDL_MAJOR >= 3
    if (!SDL_Init(SDL_INIT_VIDEO)) return false;
#else
    if (SDL_Init(SDL_INIT_VIDEO) != 0) return false;
#endif
    self->initialised_ = true;
    {
        /* Session 32: default/remembered size may exceed a
         * small display (2x surface is 1280x996); clamp the
         * windowed size to the usable display area so the
         * title bar and dashboard stay reachable.  Fullscreen
         * ignores the size. */
        int want_w = config->width, want_h = config->height;
        SDL_Rect usable;
        bool have_usable;
#if SIMLIFE_SDL_MAJOR >= 3
        have_usable = SDL_GetDisplayUsableBounds(
            SDL_GetPrimaryDisplay(), &usable);
#else
        have_usable =
            SDL_GetDisplayUsableBounds(0, &usable) == 0;
#endif
        if (have_usable && usable.w > 0 && usable.h > 0 &&
            !config->fullscreen) {
            if (want_w > usable.w) want_w = usable.w;
            if (want_h > usable.h) want_h = usable.h;
        }
        if (want_w < 320) want_w = 320;
        if (want_h < 240) want_h = 240;
#if SIMLIFE_SDL_MAJOR >= 3
        /* HIGH_PIXEL_DENSITY: drawable may exceed window size on
         * HiDPI; mouse/resize stay in window (logical) coords and
         * RenderTexture stretches to the drawable, so the main
         * loop's window->framebuffer mapping stays correct
         * (hunt 3). */
        self->window_ = SDL_CreateWindow(
            sl_string_cstr(&config->title), want_w, want_h,
            SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY |
                (config->fullscreen ? SDL_WINDOW_FULLSCREEN : 0));
#else
        self->window_ = SDL_CreateWindow(
            sl_string_cstr(&config->title), SDL_WINDOWPOS_CENTERED,
            SDL_WINDOWPOS_CENTERED, want_w, want_h,
            SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE |
                SDL_WINDOW_ALLOW_HIGHDPI |
                (config->fullscreen
                     ? SDL_WINDOW_FULLSCREEN_DESKTOP
                     : 0));
#endif
        self->fullscreen_ = config->fullscreen;
    }
    if (self->window_ == NULL) return false;
    /* Sweep 3: without this SDL never sends text input and
     * rename typing is dead (see sdl_push_text). */
#if SIMLIFE_SDL_MAJOR >= 3
    SDL_StartTextInput(self->window_);
    self->renderer_ = SDL_CreateRenderer(self->window_, NULL);
#else
    SDL_StartTextInput();
    self->renderer_ = SDL_CreateRenderer(
        self->window_, -1,
        SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (self->renderer_ == NULL) {
        self->renderer_ =
            SDL_CreateRenderer(self->window_, -1, SDL_RENDERER_SOFTWARE);
    }
#endif
    return self->renderer_ != NULL;
}

static bool sdl_poll_event(Platform *platform, PlatformEvent *event) {
    SdlPlatform *self = (SdlPlatform *)platform->impl;
    sdl_pump_events(self);
    /* Item 6: enqueue a due timer even when input is queued.
     * Generating it only on an empty queue starved the timer
     * (and the frame) under a continuous mouse-move stream. */
    platform_queue_timer_if_due(&self->timer_, &self->queue_,
                                steady_now_ms());
    return PlatformEventQueue_pop(&self->queue_, event);
}

static bool sdl_present(Platform *platform,
                        const Framebuffer *framebuffer) {
    SdlPlatform *self = (SdlPlatform *)platform->impl;
    const SlBytes *pixels;
    size_t i;
    bool ok;
    int window_w = 0, window_h = 0;
    PlatformLetterbox box;
    if (self->renderer_ == NULL || Framebuffer_empty(framebuffer))
        return false;
    if (self->window_ != NULL)
        SDL_GetWindowSize(self->window_, &window_w, &window_h);
    if (window_w <= 0) window_w = Framebuffer_width(framebuffer);
    if (window_h <= 0) window_h = Framebuffer_height(framebuffer);
    /* Item 6: skip conversion/upload/blit for an unchanged
     * frame at an unchanged window size (paused, modal, splash,
     * static panel).  A resize re-presents via the size check. */
    if (platform_present_unchanged(
            self->prev_pixels_, self->prev_w_, self->prev_h_,
            self->prev_window_w_, self->prev_window_h_, framebuffer,
            window_w, window_h))
        return true;
    if (self->texture_ == NULL ||
        self->texture_w_ != Framebuffer_width(framebuffer) ||
        self->texture_h_ != Framebuffer_height(framebuffer)) {
        /* (A stray SDL_FreeCursor here used to dangle cursor_
         * for a later double-free; removed, item 6.) */
        if (self->texture_ != NULL) SDL_DestroyTexture(self->texture_);
        self->texture_ = SDL_CreateTexture(
            self->renderer_, SDL_PIXELFORMAT_ARGB8888,
            SDL_TEXTUREACCESS_STREAMING, Framebuffer_width(framebuffer),
            Framebuffer_height(framebuffer));
        self->texture_w_ = Framebuffer_width(framebuffer);
        self->texture_h_ = Framebuffer_height(framebuffer);
        if (self->texture_ == NULL) return false;
        /* Crisp pixels at integer/non-integer scales, matching
         * the Win32 COLORONCOLOR blit (SDL default is linear). */
#if SIMLIFE_SDL_MAJOR >= 3
        SDL_SetTextureScaleMode(self->texture_, SDL_SCALEMODE_NEAREST);
#else
        SDL_SetTextureScaleMode(self->texture_, SDL_ScaleModeNearest);
#endif
    }
    pixels = Framebuffer_pixels(framebuffer);
    if (self->argb_cap_ < pixels->size) {
        free(self->argb_);
        self->argb_ = (uint32_t *)sl_malloc(
            (pixels->size ? pixels->size : 1) * sizeof *self->argb_);
        self->argb_cap_ = pixels->size;
    }
    if (!self->lut_ready_) {
        platform_palette_argb_lut(self->lut_);
        self->lut_ready_ = true;
    }
    for (i = 0; i < pixels->size; ++i)
        self->argb_[i] = self->lut_[pixels->data[i]];
    ok = SDL_UpdateTexture(self->texture_, NULL, self->argb_,
                           Framebuffer_width(framebuffer) * 4) ==
#if SIMLIFE_SDL_MAJOR >= 3
         true;
#else
         0;
#endif
    if (!ok) return false;
    /* Aspect-preserving letterbox (item 6); bars are the clear
     * colour.  Mouse mapping in main.c uses the same rect. */
    box = platform_letterbox(window_w, window_h,
                             Framebuffer_width(framebuffer),
                             Framebuffer_height(framebuffer));
#if SIMLIFE_SDL_MAJOR >= 3
    SDL_SetRenderDrawColor(self->renderer_, 0, 0, 0, 255);
    SDL_RenderClear(self->renderer_);
    {
        SDL_FRect dst = {(float)box.x, (float)box.y, (float)box.w,
                         (float)box.h};
        SDL_RenderTexture(self->renderer_, self->texture_, NULL, &dst);
    }
#else
    SDL_SetRenderDrawColor(self->renderer_, 0, 0, 0, 255);
    SDL_RenderClear(self->renderer_);
    {
        SDL_Rect dst = {box.x, box.y, box.w, box.h};
        SDL_RenderCopy(self->renderer_, self->texture_, NULL, &dst);
    }
#endif
    SDL_RenderPresent(self->renderer_);
    if (self->prev_w_ != Framebuffer_width(framebuffer) ||
        self->prev_h_ != Framebuffer_height(framebuffer) ||
        self->prev_pixels_ == NULL) {
        free(self->prev_pixels_);
        self->prev_pixels_ =
            (uint8_t *)sl_malloc(pixels->size ? pixels->size : 1);
    }
    memcpy(self->prev_pixels_, pixels->data, pixels->size);
    self->prev_w_ = Framebuffer_width(framebuffer);
    self->prev_h_ = Framebuffer_height(framebuffer);
    self->prev_window_w_ = window_w;
    self->prev_window_h_ = window_h;
    return true;
}

static void sdl_set_timer(Platform *platform, uint64_t interval_ms) {
    SdlPlatform *self = (SdlPlatform *)platform->impl;
    PlatformTimer_start(&self->timer_, steady_now_ms(), interval_ms);
}
static uint64_t sdl_now_ms(Platform *platform) {
    (void)platform;
    return steady_now_ms();
}
static const char *sdl_backend_name(Platform *platform) {
    (void)platform;
    return "sdl";
}
static void sdl_destroy(Platform *platform) {
    SdlPlatform *self = (SdlPlatform *)platform->impl;
    if (self->cursor_ != NULL) SDL_FreeCursor(self->cursor_);
    if (self->texture_ != NULL) SDL_DestroyTexture(self->texture_);
    if (self->renderer_ != NULL) SDL_DestroyRenderer(self->renderer_);
    if (self->window_ != NULL) SDL_DestroyWindow(self->window_);
    if (self->initialised_) SDL_Quit();
    free(self->argb_);
    free(self->prev_pixels_);
    PlatformEventQueue_free(&self->queue_);
    free(self);
}
static void sdl_warp_cursor(Platform *platform, int x, int y) {
    SdlPlatform *self = (SdlPlatform *)platform->impl;
    if (self->window_ != NULL)
        SDL_WarpMouseInWindow(self->window_, x, y);
}
static bool sdl_set_cursor_image(Platform *platform, int hot_x,
                                 int hot_y,
                                 const uint8_t and_mask[128],
                                 const uint8_t xor_mask[128]) {
    SdlPlatform *self = (SdlPlatform *)platform->impl;
    uint8_t data[128], mask[128];
    SDL_Cursor *cursor;
    int i;
    /* Win16 AND/XOR -> SDL data/mask (see platform.h note):
     * data = XOR, mask = ~AND. */
    for (i = 0; i < 128; ++i) {
        data[i] = xor_mask[i];
        mask[i] = (uint8_t)~and_mask[i];
    }
    cursor = SDL_CreateCursor(data, mask, 32, 32, hot_x, hot_y);
    if (!cursor) return false;
    SDL_SetCursor(cursor);
    if (self->cursor_) SDL_FreeCursor(self->cursor_);
    self->cursor_ = cursor;
    return true;
}
static bool sdl_set_system_cursor(Platform *platform, int which) {
    SdlPlatform *self = (SdlPlatform *)platform->impl;
#if SIMLIFE_SDL_MAJOR >= 3
    SDL_Cursor *cursor = SDL_CreateSystemCursor(
        which == 1 ? SDL_SYSTEM_CURSOR_WAIT
                   : SDL_SYSTEM_CURSOR_DEFAULT);
#else
    SDL_Cursor *cursor = SDL_CreateSystemCursor(
        which == 1 ? SDL_SYSTEM_CURSOR_WAIT
                   : SDL_SYSTEM_CURSOR_ARROW);
#endif
    if (!cursor) return false;
    SDL_SetCursor(cursor);
    if (self->cursor_) SDL_FreeCursor(self->cursor_);
    self->cursor_ = cursor;
    return true;
}
static bool sdl_set_window_icon(Platform *platform,
                                const uint8_t rgba[32 * 32 * 4]) {
    SdlPlatform *self = (SdlPlatform *)platform->impl;
    SDL_Surface *surface;
    if (!self->window_) return false;
#if SIMLIFE_SDL_MAJOR >= 3
    surface = SDL_CreateSurfaceFrom(32, 32, SDL_PIXELFORMAT_RGBA32,
                                    (void *)rgba, 32 * 4);
#else
    surface = SDL_CreateRGBSurfaceWithFormatFrom(
        (void *)rgba, 32, 32, 32, 32 * 4, SDL_PIXELFORMAT_RGBA32);
#endif
    if (!surface) return false;
    SDL_SetWindowIcon(self->window_, surface);
#if SIMLIFE_SDL_MAJOR >= 3
    SDL_DestroySurface(surface);
#else
    SDL_FreeSurface(surface);
#endif
    return true;
}
static bool sdl_set_fullscreen(Platform *platform, bool fullscreen) {
    SdlPlatform *self = (SdlPlatform *)platform->impl;
    bool ok;
    if (!self->window_) return false;
    if (self->fullscreen_ == fullscreen) return true;
#if SIMLIFE_SDL_MAJOR >= 3
    ok = SDL_SetWindowFullscreen(self->window_, fullscreen);
#else
    ok = SDL_SetWindowFullscreen(
             self->window_,
             fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0) == 0;
#endif
    if (ok) self->fullscreen_ = fullscreen;
    return ok;
}
static bool sdl_is_fullscreen(Platform *platform) {
    return ((SdlPlatform *)platform->impl)->fullscreen_;
}
static bool sdl_set_window_size(Platform *platform, int width,
                                int height) {
    SdlPlatform *self = (SdlPlatform *)platform->impl;
    SDL_Rect usable;
    bool have_usable;
    if (!self->window_ || self->fullscreen_) return false;
    /* Same usable-display clamp as sdl_create_window: a 4x
     * request on a small display must not push the title bar
     * or dashboard off-screen.  The Resize event SDL then
     * sends carries the size actually granted. */
#if SIMLIFE_SDL_MAJOR >= 3
    have_usable = SDL_GetDisplayUsableBounds(
        SDL_GetPrimaryDisplay(), &usable);
#else
    have_usable = SDL_GetDisplayUsableBounds(0, &usable) == 0;
#endif
    if (have_usable && usable.w > 0 && usable.h > 0) {
        if (width > usable.w) width = usable.w;
        if (height > usable.h) height = usable.h;
    }
    if (width < 320) width = 320;
    if (height < 240) height = 240;
    SDL_SetWindowSize(self->window_, width, height);
    return true;
}
static const PlatformVTable kSdlVTable = {
    sdl_create_window, sdl_poll_event, sdl_present, sdl_set_timer,
    sdl_now_ms,        sdl_backend_name, sdl_destroy, sdl_warp_cursor,
    sdl_set_cursor_image, sdl_set_system_cursor,
    sdl_set_window_icon, sdl_set_fullscreen, sdl_is_fullscreen,
    sdl_set_window_size};

static Platform *sdl_platform_create(void) {
    SdlPlatform *self = (SdlPlatform *)sl_calloc(1, sizeof *self);
    self->platform.vtable = &kSdlVTable;
    self->platform.impl = self;
    PlatformEventQueue_init(&self->queue_);
    PlatformTimer_init(&self->timer_);
    return &self->platform;
}
#endif /* SIMLIFE_HAVE_SDL */

/* ------------------------------------------------------------------ */
/* Win32 backend (_WIN32 only; untested on session-4 machine)        */
/* ------------------------------------------------------------------ */
#ifdef _WIN32

typedef struct {
    Platform platform;
    HWND hwnd_;
    bool class_registered_;
    PlatformEventQueue queue_;
    PlatformTimer timer_;
    Framebuffer *last_frame_; /* heap clone, for WM_PAINT repaints */
    int buttons_; /* kButtonHeld* at last mouse event */
    int mouse_x_, mouse_y_;
    HCURSOR cursor_; /* s28 owned custom cursor */
    HICON icon_;     /* s28 item4 owned window icon */
    bool minimized_; /* s29 item5: SIZE_RESTORED also fires on
                      * every normal drag-resize, so Restored is
                      * only synthesised after SIZE_MINIMIZED */
    /* Session 28 item 6 present cache: DIB section + memory DC
     * created once per surface size (previously GetDC +
     * CreateCompatibleDC + CreateDIBSection + a framebuffer
     * clone on every present), palette LUT, and the last
     * presented client size for the unchanged-frame skip
     * (last_frame_ holds the pixels, for WM_PAINT + compare). */
    HDC memory_dc_;
    HBITMAP dib_;
    HGDIOBJ dib_old_;
    void *dib_bits_;
    int dib_w_, dib_h_;
    int prev_window_w_, prev_window_h_;
    uint32_t lut_[256];
    bool lut_ready_;
    /* Session 32 borderless fullscreen: saved windowed style
     * and placement, restored exactly on exit. */
    bool fullscreen_;
    LONG saved_style_;
    WINDOWPLACEMENT saved_placement_;
} Win32Platform;

static const wchar_t *const kWin32ClassName = L"SimLifePortWindow";

/* UTF-8 -> heap wide string (caller frees); fallback title on error,
 * as the C++ version returned. */
static wchar_t *utf8_to_wide(const char *text, size_t size) {
    int length;
    wchar_t *wide;
    if (size == 0) {
        wide = (wchar_t *)sl_malloc(sizeof *wide);
        wide[0] = L'\0';
        return wide;
    }
    length = MultiByteToWideChar(CP_UTF8, 0, text, (int)size, NULL, 0);
    if (length <= 0) {
        static const wchar_t fallback[] = L"SimLife (native port)";
        wide = (wchar_t *)sl_malloc(sizeof fallback);
        memcpy(wide, fallback, sizeof fallback);
        return wide;
    }
    wide = (wchar_t *)sl_malloc(((size_t)length + 1) * sizeof *wide);
    MultiByteToWideChar(CP_UTF8, 0, text, (int)size, wide, length);
    wide[length] = L'\0';
    return wide;
}

static int win32_modifiers(void) {
    int out = 0;
    if (GetKeyState(VK_SHIFT) & 0x8000) out |= kModShift;
    if (GetKeyState(VK_CONTROL) & 0x8000) out |= kModControl;
    if (GetKeyState(VK_MENU) & 0x8000) out |= kModAlt;
    if (GetKeyState(VK_CAPITAL) & 1) out |= kModCapsLock;
    if (GetKeyState(VK_NUMLOCK) & 1) out |= kModNumLock;
    return out;
}

static void win32_push_event(Win32Platform *self, PlatformEventType type) {
    PlatformEvent event;
    PlatformEvent_init(&event);
    event.type = type;
    event.timestamp_ms = steady_now_ms();
    PlatformEventQueue_push(&self->queue_, &event);
}

static bool win32_blit(Win32Platform *self,
                       const Framebuffer *framebuffer) {
    int w = Framebuffer_width(framebuffer);
    int h = Framebuffer_height(framebuffer);
    HDC window_dc;
    bool ok = false;
    RECT client;
    PlatformLetterbox box;
    window_dc = GetDC(self->hwnd_);
    if (window_dc == NULL) return false;
    GetClientRect(self->hwnd_, &client);
    if (client.right <= client.left ||
        client.bottom <= client.top) {
        /* Minimized (0x0 client): nothing to draw is not a
         * present failure (hunt 3; Wine StretchBlt succeeds
         * here, real GDI behaviour is not relied on). */
        ReleaseDC(self->hwnd_, window_dc);
        return true;
    }
    if (self->dib_ == NULL || self->dib_w_ != w ||
        self->dib_h_ != h || self->memory_dc_ == NULL) {
        BITMAPINFO info;
        if (self->memory_dc_ != NULL && self->dib_ != NULL)
            SelectObject(self->memory_dc_, self->dib_old_);
        if (self->dib_ != NULL) DeleteObject(self->dib_);
        if (self->memory_dc_ != NULL) DeleteDC(self->memory_dc_);
        self->dib_ = NULL;
        self->memory_dc_ = NULL;
        self->dib_bits_ = NULL;
        memset(&info, 0, sizeof info);
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = w;
        info.bmiHeader.biHeight = -h; /* top-down */
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;
        self->memory_dc_ = CreateCompatibleDC(window_dc);
        self->dib_ = CreateDIBSection(window_dc, &info,
                                     DIB_RGB_COLORS,
                                     &self->dib_bits_, NULL, 0);
        if (self->memory_dc_ == NULL || self->dib_ == NULL ||
            self->dib_bits_ == NULL) {
            if (self->dib_ != NULL) DeleteObject(self->dib_);
            if (self->memory_dc_ != NULL)
                DeleteDC(self->memory_dc_);
            self->dib_ = NULL;
            self->memory_dc_ = NULL;
            self->dib_bits_ = NULL;
            ReleaseDC(self->hwnd_, window_dc);
            return false;
        }
        self->dib_old_ = SelectObject(self->memory_dc_, self->dib_);
        self->dib_w_ = w;
        self->dib_h_ = h;
    }
    {
        const SlBytes *pixels = Framebuffer_pixels(framebuffer);
        uint32_t *bgra = (uint32_t *)self->dib_bits_;
        size_t i;
        if (!self->lut_ready_) {
            platform_palette_argb_lut(self->lut_);
            self->lut_ready_ = true;
        }
        for (i = 0; i < pixels->size; ++i)
            bgra[i] = self->lut_[pixels->data[i]];
    }
    /* Aspect-preserving letterbox (item 6), black bars; mouse
     * mapping in main.c uses the same rect. */
    box = platform_letterbox(client.right - client.left,
                             client.bottom - client.top, w, h);
    if (box.x > 0 || box.y > 0 ||
        box.w != client.right - client.left ||
        box.h != client.bottom - client.top)
        FillRect(window_dc, &client,
                 (HBRUSH)GetStockObject(BLACK_BRUSH));
    SetStretchBltMode(window_dc, COLORONCOLOR);
    ok = StretchBlt(window_dc, box.x, box.y, box.w, box.h,
                    self->memory_dc_, 0, 0, w, h, SRCCOPY) != FALSE;
    ReleaseDC(self->hwnd_, window_dc);
    return ok;
}

static LRESULT CALLBACK win32_window_proc(HWND hwnd, UINT message,
                                          WPARAM wparam, LPARAM lparam) {
    Win32Platform *self = NULL;
    PlatformEvent event;
    if (message == WM_NCCREATE) {
        const CREATESTRUCTW *create = (const CREATESTRUCTW *)lparam;
        self = (Win32Platform *)create->lpCreateParams;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)self);
    } else {
        self = (Win32Platform *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    }
    if (self == NULL) return DefWindowProcW(hwnd, message, wparam, lparam);
    /* Sweep 3: Alt+F4 / Alt+Space are system keys.  Swallowing
     * WM_SYSKEYDOWN (return 0 below) made Alt+F4 dead -- the
     * original closed via SC_CLOSE -- and killed the system
     * menu.  Let DefWindowProc turn them into WM_CLOSE /
     * WM_SYSCOMMAND; Alt+mnemonic still routes to the game. */
    if (message == WM_SYSKEYDOWN &&
        (wparam == VK_F4 || wparam == VK_SPACE))
        return DefWindowProcW(hwnd, message, wparam, lparam);
    if (message == WM_CAPTURECHANGED && self->buttons_ != 0) {
        /* Sweep 3: capture stolen mid-drag (another window's
         * SetCapture): the button-up will never arrive, so
         * synthesise ups at the last position or the held
         * object / drag state sticks. */
        const int held = self->buttons_;
        self->buttons_ = 0;
        const struct { int bit, button; } ups[3] = {
            {kButtonHeldLeft, 1}, {kButtonHeldMiddle, 2},
            {kButtonHeldRight, 3}};
        for (int i = 0; i < 3; ++i) {
            if (!(held & ups[i].bit)) continue;
            PlatformEvent up;
            PlatformEvent_init(&up);
            up.type = PlatformEventType_MouseUp;
            up.button = ups[i].button;
            up.x = self->mouse_x_;
            up.y = self->mouse_y_;
            up.timestamp_ms = steady_now_ms();
            PlatformEventQueue_push(&self->queue_, &up);
        }
        return 0;
    }

    PlatformEvent_init(&event);
    event.timestamp_ms = steady_now_ms();
    switch (message) {
        case WM_CLOSE:
            win32_push_event(self, PlatformEventType_Quit);
            return 0; /* main loop decides when to actually exit */
        case WM_DESTROY:
            /* No PostQuitMessage (hunt 3): WM_CLOSE already queued
             * the Quit event the main loop acts on, and a posted
             * WM_QUIT outlives Platform_destroy -- a recreated
             * platform then quit instantly on its first poll
             * (confirmed under Wine). */
            return 0;
        case WM_PAINT: {
            PAINTSTRUCT paint;
            BeginPaint(hwnd, &paint);
            if (self->last_frame_) win32_blit(self, self->last_frame_);
            EndPaint(hwnd, &paint);
            return 0;
        }
        case WM_KEYDOWN:
        case WM_KEYUP:
        case WM_SYSKEYDOWN:
        case WM_SYSKEYUP:
            event.type = (message == WM_KEYDOWN ||
                          message == WM_SYSKEYDOWN)
                             ? PlatformEventType_KeyDown
                             : PlatformEventType_KeyUp;
            event.key = (int)wparam;
            event.repeat = (lparam & (1L << 30)) != 0;
            event.modifiers = win32_modifiers();
            break;
        case WM_CHAR:
            event.type = PlatformEventType_Char;
            event.character = (uint32_t)wparam;
            event.modifiers = win32_modifiers();
            break;
        case WM_KILLFOCUS:
            event.type = PlatformEventType_FocusLost;
            break;
        case WM_SETFOCUS:
            event.type = PlatformEventType_FocusGained;
            break;
        case WM_MOUSEMOVE:
            event.type = PlatformEventType_MouseMove;
            event.modifiers = win32_modifiers(); /* was 0: hunt 3 */
            event.x = (short)LOWORD(lparam);
            event.y = (short)HIWORD(lparam);
            event.buttons =
                ((wparam & MK_LBUTTON) ? kButtonHeldLeft : 0) |
                ((wparam & MK_RBUTTON) ? kButtonHeldRight : 0) |
                ((wparam & MK_MBUTTON) ? kButtonHeldMiddle : 0);
            self->buttons_ = event.buttons;
            self->mouse_x_ = event.x;
            self->mouse_y_ = event.y;
            break;
        case WM_LBUTTONDOWN:
        case WM_MBUTTONDOWN:
        case WM_RBUTTONDOWN:
        case WM_LBUTTONUP:
        case WM_MBUTTONUP:
        case WM_RBUTTONUP:
        case WM_LBUTTONDBLCLK:
        case WM_MBUTTONDBLCLK:
        case WM_RBUTTONDBLCLK:
            event.type = (message == WM_LBUTTONDBLCLK ||
                          message == WM_MBUTTONDBLCLK ||
                          message == WM_RBUTTONDBLCLK)
                             ? PlatformEventType_MouseDoubleClick
                             : (message == WM_LBUTTONDOWN ||
                                message == WM_MBUTTONDOWN ||
                                message == WM_RBUTTONDOWN)
                                   ? PlatformEventType_MouseDown
                                   : PlatformEventType_MouseUp;
            event.button = (message == WM_LBUTTONDOWN ||
                            message == WM_LBUTTONUP ||
                            message == WM_LBUTTONDBLCLK)
                               ? 1
                               : (message == WM_MBUTTONDOWN ||
                                          message == WM_MBUTTONUP ||
                                          message == WM_MBUTTONDBLCLK
                                      ? 2
                                      : 3);
            event.modifiers = win32_modifiers();
            event.x = (short)LOWORD(lparam);
            event.y = (short)HIWORD(lparam);
            /* Capture (hunt 3): without it a drag released outside
             * the window never delivers button-up and the held
             * object sticks.  Release when the last button goes up
             * (wparam MK_* bits are the post-release state). */
            event.buttons =
                ((wparam & MK_LBUTTON) ? kButtonHeldLeft : 0) |
                ((wparam & MK_RBUTTON) ? kButtonHeldRight : 0) |
                ((wparam & MK_MBUTTON) ? kButtonHeldMiddle : 0);
            /* Record before ReleaseCapture: WM_CAPTURECHANGED
             * is delivered synchronously inside it and must see
             * the post-release state, not synthesise a second
             * button-up. */
            self->buttons_ = event.buttons;
            self->mouse_x_ = event.x;
            self->mouse_y_ = event.y;
            if (event.type == PlatformEventType_MouseDown ||
                event.type == PlatformEventType_MouseDoubleClick)
                SetCapture(hwnd);
            else if ((wparam & (MK_LBUTTON | MK_MBUTTON |
                                MK_RBUTTON)) == 0 &&
                     GetCapture() == hwnd)
                ReleaseCapture();
            break;
        case WM_SIZE:
            if (wparam == SIZE_MINIMIZED) {
                self->minimized_ = true;
                event.type = PlatformEventType_Minimized;
            } else if (wparam == SIZE_RESTORED && self->minimized_) {
                self->minimized_ = false;
                event.type = PlatformEventType_Restored;
            } else {
                /* SIZE_RESTORED (normal drag-resize) and
                 * SIZE_MAXIMIZED keep the Resize path so window
                 * size / mouse mapping stay current. */
                if (wparam != SIZE_MINIMIZED)
                    self->minimized_ = false;
                event.type = PlatformEventType_Resize;
            }
            event.width = (int)LOWORD(lparam);
            event.height = (int)HIWORD(lparam);
            break;
        default:
            return DefWindowProcW(hwnd, message, wparam, lparam);
    }
    PlatformEventQueue_push(&self->queue_, &event);
    return 0;
}

static bool win32_set_fullscreen(Platform *platform, bool fullscreen);
static bool win32_create_window(Platform *platform,
                                const PlatformWindowConfig *config) {
    Win32Platform *self = (Win32Platform *)platform->impl;
    if (self->hwnd_ != NULL) return true; /* idempotent; no leak */
    HINSTANCE instance = GetModuleHandleW(NULL);
    WNDCLASSEXW wc;
    RECT rect;
    DWORD style = WS_OVERLAPPEDWINDOW;
    wchar_t *title;
    memset(&wc, 0, sizeof wc);
    wc.cbSize = sizeof wc;
    /* CS_DBLCLKS: without it WM_LBUTTONDBLCLK is never
     * delivered and double-click paths are dead (hunt 4). */
    wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
    wc.lpfnWndProc = win32_window_proc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    wc.lpszClassName = kWin32ClassName;
    if (RegisterClassExW(&wc) == 0 &&
        GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return false;
    }
    self->class_registered_ = true;

    rect.left = 0;
    rect.top = 0;
    rect.right = config->width;
    rect.bottom = config->height;
    /* Session 32: clamp the windowed outer size to the work
     * area (default 2x surface is 1280x996, taller than a
     * 768p laptop) so chrome stays reachable. */
    {
        RECT work;
        if (SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0) &&
            work.right > work.left && work.bottom > work.top) {
            RECT outer = rect;
            AdjustWindowRectEx(&outer, style, FALSE, 0);
            if (outer.right - outer.left > work.right - work.left)
                rect.right -= (outer.right - outer.left) -
                              (work.right - work.left);
            if (outer.bottom - outer.top > work.bottom - work.top)
                rect.bottom -= (outer.bottom - outer.top) -
                               (work.bottom - work.top);
            if (rect.right < 320) rect.right = 320;
            if (rect.bottom < 240) rect.bottom = 240;
        }
    }
    AdjustWindowRectEx(&rect, style, FALSE, 0);
    title = utf8_to_wide(sl_string_cstr(&config->title), config->title.size);
    self->hwnd_ = CreateWindowExW(
        0, kWin32ClassName, title, style, CW_USEDEFAULT, CW_USEDEFAULT,
        rect.right - rect.left, rect.bottom - rect.top, NULL, NULL,
        instance, self);
    free(title);
    if (self->hwnd_ == NULL) return false;
    ShowWindow(self->hwnd_, SW_SHOW);
    UpdateWindow(self->hwnd_);
    if (config->fullscreen)
        win32_set_fullscreen(platform, true);
    return true;
}

static bool win32_poll_event(Platform *platform, PlatformEvent *event) {
    Win32Platform *self = (Win32Platform *)platform->impl;
    MSG msg;
    while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
        if (msg.message == WM_QUIT) {
            win32_push_event(self, PlatformEventType_Quit);
            continue;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    /* Item 6: due timer enqueues even with input queued (see
     * platform_queue_timer_if_due); empty-queue-only generation
     * starved the frame under a continuous mouse stream. */
    platform_queue_timer_if_due(&self->timer_, &self->queue_,
                                steady_now_ms());
    return PlatformEventQueue_pop(&self->queue_, event);
}

static bool win32_present(Platform *platform,
                          const Framebuffer *framebuffer) {
    Win32Platform *self = (Win32Platform *)platform->impl;
    RECT client;
    int window_w, window_h;
    if (self->hwnd_ == NULL || Framebuffer_empty(framebuffer))
        return false;
    GetClientRect(self->hwnd_, &client);
    window_w = client.right - client.left;
    window_h = client.bottom - client.top;
    /* Item 6: unchanged frame at unchanged client size skips
     * the clone/conversion/blit (last_frame_ still serves
     * WM_PAINT).  Minimized (0x0) is not a failure. */
    if (window_w > 0 && window_h > 0 && self->last_frame_ &&
        platform_present_unchanged(
            self->last_frame_->pixels.data, self->last_frame_->width,
            self->last_frame_->height, self->prev_window_w_,
            self->prev_window_h_, framebuffer, window_w, window_h))
        return true;
    if (self->last_frame_ &&
        self->last_frame_->width == Framebuffer_width(framebuffer) &&
        self->last_frame_->height ==
            Framebuffer_height(framebuffer)) {
        const SlBytes *pixels = Framebuffer_pixels(framebuffer);
        memcpy(self->last_frame_->pixels.data, pixels->data,
               pixels->size);
    } else {
        Framebuffer_destroy(self->last_frame_);
        self->last_frame_ = Framebuffer_clone(framebuffer);
    }
    self->prev_window_w_ = window_w;
    self->prev_window_h_ = window_h;
    return win32_blit(self, framebuffer);
}

static void win32_set_timer(Platform *platform, uint64_t interval_ms) {
    Win32Platform *self = (Win32Platform *)platform->impl;
    PlatformTimer_start(&self->timer_, steady_now_ms(), interval_ms);
}
static uint64_t win32_now_ms(Platform *platform) {
    (void)platform;
    return steady_now_ms();
}
static const char *win32_backend_name(Platform *platform) {
    (void)platform;
    return "win32";
}
static void win32_destroy(Platform *platform) {
    Win32Platform *self = (Win32Platform *)platform->impl;
    if (self->cursor_) DestroyCursor(self->cursor_);
    if (self->icon_) DestroyIcon(self->icon_);
    if (self->hwnd_ != NULL) DestroyWindow(self->hwnd_);
    if (self->class_registered_) {
        UnregisterClassW(kWin32ClassName, GetModuleHandleW(NULL));
    }
    if (self->memory_dc_ != NULL && self->dib_ != NULL)
        SelectObject(self->memory_dc_, self->dib_old_);
    if (self->dib_ != NULL) DeleteObject(self->dib_);
    if (self->memory_dc_ != NULL) DeleteDC(self->memory_dc_);
    Framebuffer_destroy(self->last_frame_);
    PlatformEventQueue_free(&self->queue_);
    free(self);
}
static void win32_warp_cursor(Platform *platform, int x, int y) {
    Win32Platform *self = (Win32Platform *)platform->impl;
    if (self->hwnd_ != NULL) {
        POINT pt = {x, y};
        if (ClientToScreen(self->hwnd_, &pt))
            SetCursorPos(pt.x, pt.y);
    }
}
static bool win32_set_cursor_image(Platform *platform, int hot_x,
                                   int hot_y,
                                   const uint8_t and_mask[128],
                                   const uint8_t xor_mask[128]) {
    Win32Platform *self = (Win32Platform *)platform->impl;
    HCURSOR cursor = CreateCursor(GetModuleHandleW(NULL), hot_x,
                                  hot_y, 32, 32, and_mask,
                                  xor_mask);
    if (!cursor) return false;
    SetCursor(cursor);
    if (self->cursor_) DestroyCursor(self->cursor_);
    self->cursor_ = cursor;
    return true;
}
static bool win32_set_system_cursor(Platform *platform, int which) {
    Win32Platform *self = (Win32Platform *)platform->impl;
    HCURSOR cursor = LoadCursorW(
        NULL, which == 1 ? IDC_WAIT : IDC_ARROW);
    if (!cursor) return false;
    SetCursor(cursor);
    if (self->cursor_) {
        DestroyCursor(self->cursor_);
        self->cursor_ = NULL;
    }
    return true;
}
static bool win32_set_window_icon(
    Platform *platform, const uint8_t rgba[32 * 32 * 4]) {
    Win32Platform *self = (Win32Platform *)platform->impl;
    uint8_t bgra[32 * 32 * 4];
    uint8_t and_mask[128];
    BITMAPV5HEADER bi;
    HDC dc;
    HBITMAP color_bmp, mask_bmp;
    ICONINFO info;
    HICON icon;
    int i, x, y;
    if (!self->hwnd_) return false;
    for (i = 0; i < 32 * 32; ++i) {
        bgra[i * 4 + 0] = rgba[i * 4 + 2];
        bgra[i * 4 + 1] = rgba[i * 4 + 1];
        bgra[i * 4 + 2] = rgba[i * 4 + 0];
        bgra[i * 4 + 3] = rgba[i * 4 + 3];
    }
    memset(and_mask, 0, sizeof and_mask);
    for (y = 0; y < 32; ++y)
        for (x = 0; x < 32; ++x)
            if (rgba[((size_t)y * 32 + x) * 4 + 3] == 0)
                and_mask[y * 4 + x / 8] |=
                    (uint8_t)(0x80u >> (x & 7));
    memset(&bi, 0, sizeof bi);
    bi.bV5Size = sizeof bi;
    bi.bV5Width = 32;
    bi.bV5Height = -32;
    bi.bV5Planes = 1;
    bi.bV5BitCount = 32;
    bi.bV5Compression = BI_BITFIELDS;
    bi.bV5RedMask = 0x00ff0000;
    bi.bV5GreenMask = 0x0000ff00;
    bi.bV5BlueMask = 0x000000ff;
    bi.bV5AlphaMask = 0xff000000;
    dc = GetDC(self->hwnd_);
    color_bmp = CreateDIBitmap(dc, (const BITMAPINFOHEADER *)&bi,
                               CBM_INIT, bgra,
                               (const BITMAPINFO *)&bi,
                               DIB_RGB_COLORS);
    mask_bmp = CreateBitmap(32, 32, 1, 1, and_mask);
    ReleaseDC(self->hwnd_, dc);
    if (!color_bmp || !mask_bmp) {
        if (color_bmp) DeleteObject(color_bmp);
        if (mask_bmp) DeleteObject(mask_bmp);
        return false;
    }
    memset(&info, 0, sizeof info);
    info.fIcon = TRUE;
    info.hbmColor = color_bmp;
    info.hbmMask = mask_bmp;
    icon = CreateIconIndirect(&info);
    DeleteObject(color_bmp);
    DeleteObject(mask_bmp);
    if (!icon) return false;
    SendMessageW(self->hwnd_, WM_SETICON, ICON_BIG, (LPARAM)icon);
    SendMessageW(self->hwnd_, WM_SETICON, ICON_SMALL, (LPARAM)icon);
    if (self->icon_) DestroyIcon(self->icon_);
    self->icon_ = icon;
    return true;
}
/* Borderless fullscreen (session 32): WS_POPUP over the whole
 * monitor, windowed style + placement saved and restored
 * exactly.  Present letterbox and mouse mapping follow the
 * WM_SIZE Resize events this generates.  Alt+Enter/F11 are
 * intercepted in main.c; Alt+F4 still closes via the system
 * menu path above. */
static bool win32_set_fullscreen(Platform *platform, bool fullscreen) {
    Win32Platform *self = (Win32Platform *)platform->impl;
    if (!self->hwnd_) return false;
    if (self->fullscreen_ == fullscreen) return true;
    if (fullscreen) {
        MONITORINFO mi;
        HMONITOR monitor;
        self->saved_style_ =
            (LONG)GetWindowLongPtrW(self->hwnd_, GWL_STYLE);
        memset(&self->saved_placement_, 0,
               sizeof self->saved_placement_);
        self->saved_placement_.length =
            sizeof self->saved_placement_;
        GetWindowPlacement(self->hwnd_, &self->saved_placement_);
        monitor = MonitorFromWindow(self->hwnd_,
                                    MONITOR_DEFAULTTONEAREST);
        memset(&mi, 0, sizeof mi);
        mi.cbSize = sizeof mi;
        if (!GetMonitorInfoW(monitor, &mi)) return false;
        SetWindowLongPtrW(self->hwnd_, GWL_STYLE,
                          WS_POPUP | WS_VISIBLE);
        SetWindowPos(self->hwnd_, HWND_TOP, mi.rcMonitor.left,
                     mi.rcMonitor.top,
                     mi.rcMonitor.right - mi.rcMonitor.left,
                     mi.rcMonitor.bottom - mi.rcMonitor.top,
                     SWP_FRAMECHANGED | SWP_NOOWNERZORDER);
    } else {
        SetWindowLongPtrW(self->hwnd_, GWL_STYLE,
                          self->saved_style_);
        SetWindowPlacement(self->hwnd_, &self->saved_placement_);
        SetWindowPos(self->hwnd_, NULL, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER |
                         SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    }
    self->fullscreen_ = fullscreen;
    return true;
}
static bool win32_is_fullscreen(Platform *platform) {
    return ((Win32Platform *)platform->impl)->fullscreen_;
}
static bool win32_set_window_size(Platform *platform, int width,
                                  int height) {
    Win32Platform *self = (Win32Platform *)platform->impl;
    RECT rect, work;
    DWORD style;
    if (!self->hwnd_ || self->fullscreen_) return false;
    style = (DWORD)GetWindowLongPtrW(self->hwnd_, GWL_STYLE);
    rect.left = 0;
    rect.top = 0;
    rect.right = width;
    rect.bottom = height;
    /* Same work-area clamp as win32_create_window. */
    if (SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0) &&
        work.right > work.left && work.bottom > work.top) {
        RECT outer = rect;
        AdjustWindowRectEx(&outer, style, FALSE, 0);
        if (outer.right - outer.left > work.right - work.left)
            rect.right -= (outer.right - outer.left) -
                          (work.right - work.left);
        if (outer.bottom - outer.top > work.bottom - work.top)
            rect.bottom -= (outer.bottom - outer.top) -
                           (work.bottom - work.top);
        if (rect.right < 320) rect.right = 320;
        if (rect.bottom < 240) rect.bottom = 240;
    }
    AdjustWindowRectEx(&rect, style, FALSE, 0);
    return SetWindowPos(self->hwnd_, NULL, 0, 0,
                        rect.right - rect.left,
                        rect.bottom - rect.top,
                        SWP_NOMOVE | SWP_NOZORDER |
                            SWP_NOOWNERZORDER) != 0;
}
static const PlatformVTable kWin32VTable = {
    win32_create_window, win32_poll_event, win32_present, win32_set_timer,
    win32_now_ms,        win32_backend_name, win32_destroy,
    win32_warp_cursor,  win32_set_cursor_image,
    win32_set_system_cursor, win32_set_window_icon,
    win32_set_fullscreen, win32_is_fullscreen,
    win32_set_window_size};

static Platform *win32_platform_create(void) {
    Win32Platform *self = (Win32Platform *)sl_calloc(1, sizeof *self);
    self->platform.vtable = &kWin32VTable;
    self->platform.impl = self;
    PlatformEventQueue_init(&self->queue_);
    PlatformTimer_init(&self->timer_);
    return &self->platform;
}
#endif /* _WIN32 */

/* ------------------------------------------------------------------ */
/* Input translation (session 5)                                     */
/* ------------------------------------------------------------------ */
int vk_from_backend_key(PlatformBackend backend, int key) {
    if (backend != PlatformBackend_Sdl) return key; /* Win32/headless: VK */
    /* SDL keycodes: printable keys are their ASCII code points
     * (lowercase letters), special keys are 0x40000000 | scancode. */
    if (key >= 'a' && key <= 'z') return key - 'a' + 'A';
    if ((key >= '0' && key <= '9') || key == ' ') return key;
    /* Sweep 3: SDL printable punctuation is its ASCII code,
     * which collides with Win16 VKs ('-' = 0x2d VK_INSERT,
     * '.' = 0x2e VK_DELETE): plain '-' acted on the object
     * under the cursor and Shift+'-' fired the Shift+Insert
     * paste accelerator.  Map to the VK_OEM_* codes a Win32
     * keyboard reports; shifted digit symbols (layout-
     * dependent SDL keysyms) map back to the digit VK, as
     * Win32 reports '1' + Shift state for '!'. */
    switch (key) {
        case '-': case '_': return 0xbd; /* VK_OEM_MINUS */
        case '=': case '+': return 0xbb; /* VK_OEM_PLUS */
        case '[': case '{': return 0xdb; /* VK_OEM_4 */
        case ']': case '}': return 0xdd; /* VK_OEM_6 */
        case '\\': case '|': return 0xdc; /* VK_OEM_5 */
        case ';': case ':': return 0xba; /* VK_OEM_1 */
        case '\'': case '"': return 0xde; /* VK_OEM_7 */
        case '`': case '~': return 0xc0; /* VK_OEM_3 */
        case ',': case '<': return 0xbc; /* VK_OEM_COMMA */
        case '.': case '>': return 0xbe; /* VK_OEM_PERIOD */
        case '/': case '?': return 0xbf; /* VK_OEM_2 */
        case '!': return '1';
        case '@': return '2';
        case '#': return '3';
        case '$': return '4';
        case '%': return '5';
        case '^': return '6';
        case '&': return '7';
        case '*': return '8';
        case '(': return '9';
        case ')': return '0';
        default: break; /* fall through to the key map below */
    }
    switch (key) {
        case 27: return 0x1b;  /* Escape */
        case 13: return 0x0d;  /* Return */
        case 8: return 0x08;   /* Backspace */
        case 9: return 0x09;   /* Tab */
        case 127: return 0x2e; /* Delete */
        /* SDLK_* special keys (scancode-based values, SDL2/SDL3). */
        case 1073741903: return 0x27; /* Right */
        case 1073741904: return 0x25; /* Left */
        case 1073741905: return 0x28; /* Down */
        case 1073741906: return 0x26; /* Up */
        case 1073741897: return 0x2d; /* Insert */
        case 1073741898: return 0x24; /* Home */
        case 1073741901: return 0x23; /* End */
        case 1073741899: return 0x21; /* PageUp */
        case 1073741902: return 0x22; /* PageDown */
        case 1073742049: return 0x10; /* LShift */
        case 1073742053: return 0x10; /* RShift */
        case 1073742048: return 0x11; /* LCtrl */
        case 1073742052: return 0x11; /* RCtrl */
        case 1073742050: return 0x12; /* LAlt */
        case 1073742054: return 0x12; /* RAlt */
        case 1073741881: return 0x14; /* CapsLock */
        /* Sweep 3: keypad + lock/system keys.  Keypad digits
         * matter: Shift+KP0..KP4 are speed accelerators in the
         * original table (vk 0x60..0x64).  Unmapped SDL special
         * keys return 0 (no VK) instead of the raw
         * 0x40000000|scancode value, whose low Word truncated
         * into arbitrary VK collisions in dispatch. */
        case 1073741913: return 0x61; /* KP1 -> VK_NUMPAD1 */
        case 1073741914: return 0x62;
        case 1073741915: return 0x63;
        case 1073741916: return 0x64;
        case 1073741917: return 0x65;
        case 1073741918: return 0x66;
        case 1073741919: return 0x67;
        case 1073741920: return 0x68;
        case 1073741921: return 0x69; /* KP9 */
        case 1073741922: return 0x60; /* KP0 -> VK_NUMPAD0 */
        case 1073741923: return 0x6e; /* KP. -> VK_DECIMAL */
        case 1073741908: return 0x6f; /* KP/ -> VK_DIVIDE */
        case 1073741909: return 0x6a; /* KP* -> VK_MULTIPLY */
        case 1073741910: return 0x6d; /* KP- -> VK_SUBTRACT */
        case 1073741911: return 0x6b; /* KP+ -> VK_ADD */
        case 1073741912: return 0x0d; /* KP Enter -> VK_RETURN */
        case 1073741907: return 0x90; /* NumLock */
        case 1073741895: return 0x91; /* ScrollLock */
        case 1073741896: return 0x13; /* Pause */
        case 1073741894: return 0x2c; /* PrintScreen */
        case 1073741925: return 0x5d; /* Application/Menu */
        case 1073742051: return 0x5b; /* LGui */
        case 1073742055: return 0x5c; /* RGui */
        default:
            if (key >= 1073741882 && key <= 1073741893)
                return 0x70 + (key - 1073741882); /* F1-F12 */
            if (key >= 0x40000000) return 0; /* unmapped special */
            return key;
    }
}


/* Session 52: --key name parser (see platform.h). */
static bool key_name_eq(const char *a, size_t len, const char *b) {
    size_t i;
    if (strlen(b) != len) return false;
    for (i = 0; i < len; ++i) {
        char ca = a[i], cb = b[i];
        if (ca >= 'A' && ca <= 'Z') ca = (char)(ca - 'A' + 'a');
        if (ca != cb) return false;
    }
    return true;
}
bool platform_parse_key_name(const char *name, int *vk_out,
                             int *modifiers_out,
                             uint32_t *character_out) {
    static const struct { const char *name; int vk; uint32_t ch; }
    kNamed[] = {
        {"esc", 0x1b, 0x1b}, {"escape", 0x1b, 0x1b},
        {"enter", 0x0d, 0x0d}, {"return", 0x0d, 0x0d},
        {"tab", 0x09, 0x09}, {"space", 0x20, ' '},
        {"backspace", 0x08, 0x08}, {"delete", 0x2e, 0},
        {"del", 0x2e, 0}, {"insert", 0x2d, 0}, {"ins", 0x2d, 0},
        {"home", 0x24, 0}, {"end", 0x23, 0},
        {"pageup", 0x21, 0}, {"pagedown", 0x22, 0},
        {"pgup", 0x21, 0}, {"pgdn", 0x22, 0},
        {"left", 0x25, 0}, {"right", 0x27, 0},
        {"up", 0x26, 0}, {"down", 0x28, 0},
        {"capslock", 0x14, 0}, {"numlock", 0x90, 0},
        /* Session 53: bare modifiers, for --key-down shift
         * holds.  The modifier bit itself is added below. */
        {"shift", 0x10, 0}, {"ctrl", 0x11, 0},
        {"control", 0x11, 0}, {"alt", 0x12, 0},
        {"pause", 0x13, 0}, {"printscreen", 0x2c, 0},
        {"menu", 0x5d, 0},
        {"f1", 0x70, 0}, {"f2", 0x71, 0}, {"f3", 0x72, 0},
        {"f4", 0x73, 0}, {"f5", 0x74, 0}, {"f6", 0x75, 0},
        {"f7", 0x76, 0}, {"f8", 0x77, 0}, {"f9", 0x78, 0},
        {"f10", 0x79, 0}, {"f11", 0x7a, 0}, {"f12", 0x7b, 0},
        {"kp0", 0x60, 0}, {"kp1", 0x61, 0}, {"kp2", 0x62, 0},
        {"kp3", 0x63, 0}, {"kp4", 0x64, 0}, {"kp5", 0x65, 0},
        {"kp6", 0x66, 0}, {"kp7", 0x67, 0}, {"kp8", 0x68, 0},
        {"kp9", 0x69, 0},
        {"minus", 0xbd, '-'}, {"plus", 0xbb, '+'},
        {"comma", 0xbc, ','}, {"period", 0xbe, '.'},
        {"slash", 0xbf, '/'},
    };
    int modifiers = 0;
    const char *p;
    size_t len, i;
    if (!name || !*name) return false;
    /* Modifier prefixes, any order, each at most once. */
    for (;;) {
        const char *plus = strchr(name, '+');
        size_t tok;
        if (!plus || plus == name) break;
        /* A trailing single '+' is the plus key itself. */
        if (plus[1] == '\0') break;
        tok = (size_t)(plus - name);
        if (key_name_eq(name, tok, "ctrl") ||
            key_name_eq(name, tok, "control")) {
            if (modifiers & kModControl) return false;
            modifiers |= kModControl;
        } else if (key_name_eq(name, tok, "alt")) {
            if (modifiers & kModAlt) return false;
            modifiers |= kModAlt;
        } else if (key_name_eq(name, tok, "shift")) {
            if (modifiers & kModShift) return false;
            modifiers |= kModShift;
        } else {
            break;
        }
        name = plus + 1;
        if (!*name) return false;
    }
    p = name;
    len = strlen(p);
    for (i = 0; i < sizeof kNamed / sizeof kNamed[0]; ++i) {
        if (key_name_eq(p, len, kNamed[i].name)) {
            if (vk_out) *vk_out = kNamed[i].vk;
            /* Bare modifier key: its own bit is down. */
            if (kNamed[i].vk == 0x10) modifiers |= kModShift;
            else if (kNamed[i].vk == 0x11)
                modifiers |= kModControl;
            else if (kNamed[i].vk == 0x12) modifiers |= kModAlt;
            if (modifiers_out) *modifiers_out = modifiers;
            if (character_out)
                *character_out =
                    (modifiers & (kModControl | kModAlt))
                        ? 0 : kNamed[i].ch;
            return true;
        }
    }
    if (len == 1) {
        unsigned char ch = (unsigned char)p[0];
        int vk;
        uint32_t character = ch;
        if (ch >= 'a' && ch <= 'z') vk = ch - 'a' + 'A';
        else if (ch >= 'A' && ch <= 'Z') {
            vk = ch;
            /* Typed capital implies Shift -- but not in a
             * Ctrl/Alt chord, where "ctrl+M" is how the chord
             * is written, not Ctrl+Shift+M. */
            if (!(modifiers & (kModControl | kModAlt)))
                modifiers |= kModShift;
        } else if (ch >= '0' && ch <= '9') vk = ch;
        else {
            /* Punctuation: reuse the SDL->VK OEM mapping. */
            vk = vk_from_backend_key(PlatformBackend_Sdl, ch);
            if (vk == ch && ch != ' ') return false;
            if (strchr("!@#$%^&*()_+{}|:\"<>?~", ch) &&
                !(modifiers & (kModControl | kModAlt)))
                modifiers |= kModShift;
        }
        if (modifiers & (kModControl | kModAlt)) character = 0;
        else if ((modifiers & kModShift) && ch >= 'a' && ch <= 'z')
            character = (uint32_t)(ch - 'a' + 'A');
        if (vk_out) *vk_out = vk;
        if (modifiers_out) *modifiers_out = modifiers;
        if (character_out) *character_out = character;
        return true;
    }
    return false;
}

static void pack_xy(PlatformTranslatedInput *out,
                    const PlatformEvent *event) {
    out->l_param = (intptr_t)(((uint32_t)(uint16_t)event->y << 16) |
                              (uint16_t)event->x);
}
static void pack_mk_flags(PlatformTranslatedInput *out,
                          const PlatformEvent *event) {
    int mk = 0;
    if (event->modifiers & kModShift) mk |= 0x0004;
    if (event->modifiers & kModControl) mk |= 0x0008;
    /* Sweep 3: held buttons (MK_LBUTTON 1 / MK_RBUTTON 2 /
     * MK_MBUTTON 0x10).  Move events previously carried none,
     * so _DoMouse cleared the selection on every held drag. */
    if (event->buttons & kButtonHeldLeft) mk |= 0x0001;
    if (event->buttons & kButtonHeldRight) mk |= 0x0002;
    if (event->buttons & kButtonHeldMiddle) mk |= 0x0010;
    out->w_param = mk;
}

int platform_scale_coord(int coord, int window, int surface) {
    int64_t v = coord;
    if (window > 0 && surface > 0 && window != surface) {
        v = (int64_t)coord * surface;
        /* Floor division (window > 0): C truncation toward
         * zero mapped negative off-window coords onto 0. */
        v = v >= 0 ? v / window : -((-v + window - 1) / window);
    }
    if (v < -32768) v = -32768;
    if (v > 32767) v = 32767;
    return (int)v;
}

/* Session 28 item 6 helpers (see platform.h). */
static int64_t floor_div_i64(int64_t v, int64_t d) {
    /* d > 0 at every call site. */
    return v >= 0 ? v / d : -((-v + d - 1) / d);
}
static int clamp_i16_i64(int64_t v) {
    if (v < -32768) return -32768;
    if (v > 32767) return 32767;
    return (int)v;
}
PlatformLetterbox platform_letterbox(int window_w, int window_h,
                                     int surface_w, int surface_h) {
    PlatformLetterbox box;
    box.x = 0;
    box.y = 0;
    box.w = window_w > 0 ? window_w : 0;
    box.h = window_h > 0 ? window_h : 0;
    if (window_w <= 0 || window_h <= 0 || surface_w <= 0 ||
        surface_h <= 0)
        return box;
    if ((int64_t)window_w * surface_h <=
        (int64_t)window_h * surface_w) {
        box.w = window_w;
        box.h = (int)((int64_t)window_w * surface_h / surface_w);
    } else {
        box.h = window_h;
        box.w = (int)((int64_t)window_h * surface_w / surface_h);
    }
    if (box.w < 1) box.w = 1;
    if (box.h < 1) box.h = 1;
    box.x = (window_w - box.w) / 2;
    box.y = (window_h - box.h) / 2;
    return box;
}
int platform_letterbox_map_coord(int coord, int origin, int dest_len,
                                 int surface_len) {
    if (dest_len <= 0 || surface_len <= 0)
        return clamp_i16_i64(coord);
    return clamp_i16_i64(floor_div_i64(
        ((int64_t)coord - origin) * surface_len, dest_len));
}
int platform_letterbox_unmap_coord(int coord, int origin, int dest_len,
                                   int surface_len) {
    if (dest_len <= 0 || surface_len <= 0)
        return clamp_i16_i64((int64_t)coord + origin);
    /* Centre of the destination pixel the surface coord covers. */
    return clamp_i16_i64(origin + floor_div_i64(
        ((int64_t)coord * 2 + 1) * dest_len, (int64_t)surface_len * 2));
}
bool platform_queue_timer_if_due(PlatformTimer *timer,
                                 PlatformEventQueue *queue,
                                 uint64_t now_ms) {
    PlatformEvent event;
    if (!timer || !queue || !PlatformTimer_poll(timer, now_ms))
        return false;
    PlatformEvent_init(&event);
    event.type = PlatformEventType_Timer;
    event.timestamp_ms = now_ms;
    PlatformEventQueue_push(queue, &event);
    return true;
}
bool platform_present_unchanged(const uint8_t *prev_pixels, int prev_w,
                                int prev_h, int prev_window_w,
                                int prev_window_h,
                                const Framebuffer *framebuffer,
                                int window_w, int window_h) {
    const SlBytes *pixels;
    if (!prev_pixels || !framebuffer || Framebuffer_empty(framebuffer))
        return false;
    if (prev_w != Framebuffer_width(framebuffer) ||
        prev_h != Framebuffer_height(framebuffer) ||
        prev_window_w != window_w || prev_window_h != window_h)
        return false;
    pixels = Framebuffer_pixels(framebuffer);
    return pixels->size == (size_t)prev_w * (size_t)prev_h &&
           memcmp(prev_pixels, pixels->data, pixels->size) == 0;
}
void platform_palette_argb_lut(uint32_t lut[256]) {
    Palette palette;
    int i;
    default_palette(&palette);
    for (i = 0; i < 256; ++i) {
        Rgb c = palette.entries[i];
        lut[i] = (0xffu << 24) | ((uint32_t)c.r << 16) |
                 ((uint32_t)c.g << 8) | (uint32_t)c.b;
    }
}

bool platform_left_down_after(const PlatformEvent *event, bool was) {
    if (!event) return was;
    switch (event->type) {
        case PlatformEventType_MouseDown:
        case PlatformEventType_MouseDoubleClick:
            return event->button == 1 ? true : was;
        case PlatformEventType_MouseUp:
            return event->button == 1 ? false : was;
        case PlatformEventType_FocusLost:
            return false;
        default:
            return was;
    }
}

PlatformTranslatedInput translate_event(const PlatformEvent *event,
                                        PlatformBackend backend) {
    PlatformTranslatedInput out;
    memset(&out, 0, sizeof out);
    out.kind = PlatformTranslatedInputKind_None;
    switch (event->type) {
        case PlatformEventType_Quit:
            out.kind = PlatformTranslatedInputKind_Quit;
            out.message = 0x0012; /* WM_QUIT */
            break;
        case PlatformEventType_KeyDown:
        case PlatformEventType_KeyUp: {
            bool down = event->type == PlatformEventType_KeyDown;
            bool alt = (event->modifiers & kModAlt) != 0;
            out.kind = down ? PlatformTranslatedInputKind_KeyDown
                            : PlatformTranslatedInputKind_KeyUp;
            out.vk = vk_from_backend_key(backend, event->key);
            out.message = alt ? (down ? 0x0104 : 0x0105)
                              : (down ? 0x0100 : 0x0101);
            out.w_param = out.vk;
            /* Unsigned shifts: 1L << 31 is UB where long is
             * 32-bit (Windows). */
            out.l_param = (intptr_t)(1u |
                                     (event->repeat ? (1u << 30) : 0u) |
                                     (down ? 0u : (1u << 31)) |
                                     (alt ? (1u << 29) : 0u));
            break;
        }
        case PlatformEventType_Char:
            out.kind = PlatformTranslatedInputKind_Char;
            out.message = 0x0102; /* WM_CHAR */
            out.w_param = (int)event->character;
            out.l_param = 1;
            break;
        case PlatformEventType_MouseMove:
            out.kind = PlatformTranslatedInputKind_MouseProx;
            out.message = 0x0200; /* WM_MOUSEMOVE */
            pack_mk_flags(&out, event);
            pack_xy(&out, event);
            break;
        case PlatformEventType_MouseDown:
        case PlatformEventType_MouseUp:
        case PlatformEventType_MouseDoubleClick: {
            bool down = event->type != PlatformEventType_MouseUp;
            bool dbl = event->type == PlatformEventType_MouseDoubleClick;
            /* WM_LBUTTONDOWN 0x201 / UP 0x202 / DBLCLK 0x203,
             * R 0x204-0x206, M 0x207-0x209. */
            if (event->button < 1 || event->button > 3)
                break; /* side buttons: not left (hunt 4) */
            int base = event->button == 3 ? 0x204
                       : event->button == 2 ? 0x207
                                            : 0x201;
            out.kind = PlatformTranslatedInputKind_MouseButton;
            out.message = base + (dbl ? 2 : down ? 0 : 1);
            pack_mk_flags(&out, event);
            if (down || dbl)
                out.w_param |= event->button == 3 ? 0x0002
                               : event->button == 2 ? 0x0010
                                                    : 0x0001;
            pack_xy(&out, event);
            break;
        }
        case PlatformEventType_Resize:
            out.kind = PlatformTranslatedInputKind_Resize;
            out.message = 0x0005; /* WM_SIZE */
            out.l_param =
                (intptr_t)(((uint32_t)(uint16_t)event->height << 16) |
                           (uint16_t)event->width);
            break;
        case PlatformEventType_Timer:
            out.kind = PlatformTranslatedInputKind_Timer;
            out.message = 0x0113; /* WM_TIMER */
            out.w_param = 1;      /* MAINWNDPROC timer id */
            break;
        default:
            out.kind = PlatformTranslatedInputKind_Other;
            break;
    }
    return out;
}

/* ------------------------------------------------------------------ */
/* Factory                                                           */
/* ------------------------------------------------------------------ */

bool backend_available(PlatformBackend backend) {
    switch (backend) {
        case PlatformBackend_Headless:
            return true;
        case PlatformBackend_Sdl:
#ifdef SIMLIFE_HAVE_SDL
            return true;
#else
            return false;
#endif
        case PlatformBackend_Win32:
#ifdef _WIN32
            return true;
#else
            return false;
#endif
    }
    return false;
}

Platform *create_platform(PlatformBackend backend) {
    switch (backend) {
        case PlatformBackend_Headless: {
            HeadlessPlatform *self =
                (HeadlessPlatform *)sl_malloc(sizeof *self);
            HeadlessPlatform_init(self);
            return &self->platform;
        }
        case PlatformBackend_Sdl:
#ifdef SIMLIFE_HAVE_SDL
            return sdl_platform_create();
#else
            return NULL;
#endif
        case PlatformBackend_Win32:
#ifdef _WIN32
            return win32_platform_create();
#else
            return NULL;
#endif
    }
    return NULL;
}

const char *backend_name(PlatformBackend backend) {
    switch (backend) {
        case PlatformBackend_Headless:
            return "headless";
        case PlatformBackend_Sdl:
            return "sdl";
        case PlatformBackend_Win32:
            return "win32";
    }
    return "unknown";
}

PlatformBackend default_backend(void) {
#ifdef SIMLIFE_HAVE_SDL
    return PlatformBackend_Sdl;
#elif defined(_WIN32)
    return PlatformBackend_Win32;
#else
    return PlatformBackend_Headless;
#endif
}
