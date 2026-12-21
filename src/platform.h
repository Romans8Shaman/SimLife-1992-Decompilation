/* Platform abstraction for the SimLife native port (session 4).
 *
 * The lifted core (simlife_core) must stay free of POSIX/Win32/SDL
 * calls; everything OS-shaped lives behind this interface instead.
 * That mirrors the original's own structure: the sim core makes ~no
 * direct Win16 calls, while WINMAIN/Win16_MAINWNDPROC (segment 11) own the
 * window, the Win16_GetMessage loop, and the Win16_SetTimer that drives the
 * engine (notes/winmain_map.md).  In the port, Platform is that outer
 * shell: create a window, poll events, present an indexed
 * framebuffer, and fire a periodic timer event the engine can tick on.
 *
 * Backends:
 *   Headless -- always available, no display needed.  Deterministic
 *               manual clock; this is the backend the tests and the
 *               --headless-smoke CLI path exercise on every machine.
 *   Sdl      -- compiled only when CMake finds SDL2 or SDL3
 *               (SIMLIFE_HAVE_SDL).  NOT tested on the session-4
 *               machine (no SDL headers there); correct-by-inspection.
 *   Win32    -- compiled only under _WIN32 (native window + message
 *               pump + StretchBlt of a DIB).  NOT tested on the
 *               session-4 machine (no Windows toolchain there);
 *               correct-by-inspection.
 *
 * Event model: poll_event is non-blocking and returns one queued
 * event at a time.  The original blocked in Win16_GetMessage and ticked on
 * WM_TIMER; the port's main loop reproduces that by sleeping briefly
 * when no event is pending (see main.c) rather than spinning.  The
 * original timer interval/proc are not yet recovered
 * (notes/winmain_map.md, Gaps), so the interval is a caller choice.
 *
 * C form of the former virtual Platform: each backend embeds a
 * Platform as its first member, points platform.vtable at a static
 * PlatformVTable and platform.impl at itself.  Callers use the
 * Platform_* dispatchers.  create_platform() heap-allocates;
 * Platform_destroy() runs vtable->destroy (backend teardown + free).
 * HeadlessPlatform may also live on the stack via
 * HeadlessPlatform_init / HeadlessPlatform_free (do not
 * Platform_destroy a stack instance).
 *
 * Framebuffer is only forward-declared here so this header does not
 * depend on render.h; platform.c declares the deterministic render
 * accessors it uses (Framebuffer_width/height/empty/checksum/pixels,
 * Framebuffer_clone/destroy, Rgb/Palette/default_palette) -- see the
 * comment at the top of platform.c.  Those names must match the
 * render module's C conversion.
 */
#ifndef SIMLIFE_PLATFORM_H
#define SIMLIFE_PLATFORM_H

#include "c_util.h"

typedef struct Framebuffer Framebuffer; /* render module */

typedef enum {
    PlatformEventType_None,
    PlatformEventType_Quit,
    PlatformEventType_KeyDown,
    PlatformEventType_KeyUp,
    PlatformEventType_Char, /* text character (WM_CHAR equivalent) */
    PlatformEventType_MouseMove,
    PlatformEventType_MouseDown,
    PlatformEventType_MouseUp,
    PlatformEventType_MouseDoubleClick,
    PlatformEventType_Resize,
    PlatformEventType_Timer,
    /* Window keyboard focus (hunt 3): backends report loss/gain so
     * the coordinator can clear held-key state whose key-up will
     * never arrive.  Carry no modifiers/coords. */
    PlatformEventType_FocusLost,
    PlatformEventType_FocusGained
} PlatformEventType;

/* Modifier bits carried on key/mouse events (session 5).  The game
 * polls Shift/Ctrl directly (Win16_GetAsyncKeyState) and maps Ctrl ->
 * Option, Shift -> Command (Mac-compat naming); backends fill
 * these so the shim key registry can be kept in sync. */
enum {
    kModShift = 1,
    kModControl = 2,
    kModAlt = 4,
    kModCapsLock = 8,
    kModNumLock = 16
};

/* Held-button bits on mouse events (sweep 3): the Win16
 * WM_MOUSEMOVE/button wParam MK_* state.  Without these a
 * held-button move reached _DoMouse with no MK_LBUTTON and
 * cleared the selection mid-drag. */
enum {
    kButtonHeldLeft = 1,
    kButtonHeldRight = 2,
    kButtonHeldMiddle = 4
};

typedef struct {
    PlatformEventType type;
    int key;      /* backend key code (SDL keysym / Win32 VK) */
    int x;        /* mouse position, window client pixels */
    int y;
    int button;   /* mouse button (1=left, 2=middle, 3=right) */
    int buttons;  /* kButtonHeld* bits held after this event */
    int width;    /* Resize: new client size */
    int height;
    uint64_t timestamp_ms;
    int modifiers;    /* kMod* bits at event time */
    uint32_t character; /* Char events (was char32_t) */
    bool repeat;        /* key auto-repeat */
} PlatformEvent;
void PlatformEvent_init(PlatformEvent *self); /* former defaults */
/* True for event types whose modifiers field is meaningful
 * (key/char/mouse).  Timer/Resize/Quit/Focus events carry
 * modifiers == 0; feeding that into held-key state would clear
 * Shift/Ctrl/Alt every timer frame (hunt 3). */
bool platform_event_carries_modifiers(PlatformEventType type);

/* FIFO event queue shared by all backends; separately testable.
 * Vector + head index (was std::deque).  Push compacts the consumed
 * prefix (a never-empty queue must not grow without bound, hunt 3)
 * and coalesces a MouseMove onto a pending tail MouseMove, as
 * Win16/Win32 WM_MOUSEMOVE queueing does; that bounds motion-flood
 * queueing and frame starvation.  Other events are never dropped
 * or reordered. */
typedef struct {
    PlatformEvent *data;
    size_t size, cap;
} PlatformEventVec;
typedef struct {
    PlatformEventVec queue_;
    size_t head_;
} PlatformEventQueue;
void PlatformEventQueue_init(PlatformEventQueue *self);
void PlatformEventQueue_free(PlatformEventQueue *self);
void PlatformEventQueue_push(PlatformEventQueue *self,
                             const PlatformEvent *event);
/* false when empty (was std::optional); *out untouched then. */
bool PlatformEventQueue_pop(PlatformEventQueue *self, PlatformEvent *out);
bool PlatformEventQueue_empty(const PlatformEventQueue *self);
size_t PlatformEventQueue_size(const PlatformEventQueue *self);
void PlatformEventQueue_clear(PlatformEventQueue *self);

/* Periodic timer with an explicit clock, so tests and the headless
 * backend are deterministic.  poll(now) returns true once per elapsed
 * interval; if the caller falls several intervals behind, successive
 * poll calls at the same `now` catch up one firing at a time (the
 * caller decides whether to cap catch-up; the main loop coalesces
 * to one frame, like WM_TIMER).  interval 0 = disabled.  Deadline
 * arithmetic saturates instead of wrapping (hunt 3). */
typedef struct {
    bool running_;
    uint64_t interval_ms_;
    uint64_t deadline_ms_;
} PlatformTimer;
void PlatformTimer_init(PlatformTimer *self);
void PlatformTimer_start(PlatformTimer *self, uint64_t now_ms,
                         uint64_t interval_ms);
void PlatformTimer_stop(PlatformTimer *self);
bool PlatformTimer_running(const PlatformTimer *self);
uint64_t PlatformTimer_interval_ms(const PlatformTimer *self);
uint64_t PlatformTimer_deadline_ms(const PlatformTimer *self);
bool PlatformTimer_poll(PlatformTimer *self, uint64_t now_ms);

typedef struct {
    SlString title;
    int width;  /* SIMINIT gMapPixelsH default */
    int height; /* SIMINIT gMapPixelsV default */
} PlatformWindowConfig;
/* Former defaults: title "SimLife (native port)", 512x256. */
void PlatformWindowConfig_init(PlatformWindowConfig *self);
void PlatformWindowConfig_free(PlatformWindowConfig *self);
void PlatformWindowConfig_assign(PlatformWindowConfig *dst,
                                 const PlatformWindowConfig *src);

typedef struct Platform Platform;
typedef struct {
    /* Create the window (headless: records the config, always true). */
    bool (*create_window)(Platform *self,
                          const PlatformWindowConfig *config);
    /* Non-blocking: true and fills `event` if one was pending. */
    bool (*poll_event)(Platform *self, PlatformEvent *event);
    /* Show one framebuffer frame.  False if no window / OS failure. */
    bool (*present)(Platform *self, const Framebuffer *framebuffer);
    /* (Re)arm the periodic Timer event; 0 disables it. */
    void (*set_timer)(Platform *self, uint64_t interval_ms);
    uint64_t (*now_ms)(Platform *self);
    const char *(*backend_name)(Platform *self);
    void (*destroy)(Platform *self); /* heap instances only */
    /* Hunt 7: move the visible cursor to client coords (the
     * original's SetCursorPos in _DoKeyDown arrow handling).
     * May be NULL; dispatcher no-ops then. */
    void (*warp_cursor)(Platform *self, int x, int y);
} PlatformVTable;
struct Platform {
    const PlatformVTable *vtable;
    void *impl; /* concrete backend struct (== the Platform address) */
};
bool Platform_create_window(Platform *self,
                            const PlatformWindowConfig *config);
bool Platform_poll_event(Platform *self, PlatformEvent *event);
bool Platform_present(Platform *self, const Framebuffer *framebuffer);
void Platform_set_timer(Platform *self, uint64_t interval_ms);
uint64_t Platform_now_ms(Platform *self);
const char *Platform_backend_name(Platform *self);
void Platform_destroy(Platform *self); /* NULL-safe, heap only */
void Platform_warp_cursor(Platform *self, int x, int y);

/* Deterministic, display-free backend.  Time only moves when
 * advance_time() is called; timer firings become queued Timer events.
 * present() records frame count + last checksum instead of drawing. */
typedef struct {
    Platform platform;
    PlatformWindowConfig config_;
    PlatformEventQueue queue_;
    PlatformTimer timer_;
    uint64_t now_ms_;
    uint64_t frames_presented_;
    uint64_t last_checksum_;
    int cursor_x_, cursor_y_; /* hunt 7 warp record */
} HeadlessPlatform;
void HeadlessPlatform_init(HeadlessPlatform *self);
void HeadlessPlatform_free(HeadlessPlatform *self);
static inline Platform *HeadlessPlatform_as_platform(HeadlessPlatform *self) {
    return &self->platform;
}
/* Non-NULL only if `platform` is a headless backend instance. */
HeadlessPlatform *HeadlessPlatform_from_platform(Platform *platform);
bool HeadlessPlatform_create_window(HeadlessPlatform *self,
                                    const PlatformWindowConfig *config);
bool HeadlessPlatform_poll_event(HeadlessPlatform *self,
                                 PlatformEvent *event);
bool HeadlessPlatform_present(HeadlessPlatform *self,
                              const Framebuffer *framebuffer);
void HeadlessPlatform_set_timer(HeadlessPlatform *self,
                                uint64_t interval_ms);
uint64_t HeadlessPlatform_now_ms(const HeadlessPlatform *self);
const char *HeadlessPlatform_backend_name(const HeadlessPlatform *self);
/* Test/smoke hooks. */
void HeadlessPlatform_inject_event(HeadlessPlatform *self,
                                   const PlatformEvent *event);
void HeadlessPlatform_advance_time(HeadlessPlatform *self,
                                   uint64_t delta_ms);
uint64_t HeadlessPlatform_frames_presented(const HeadlessPlatform *self);
uint64_t HeadlessPlatform_last_checksum(const HeadlessPlatform *self);
void HeadlessPlatform_cursor_pos(const HeadlessPlatform *self,
                                 int *x, int *y);
const PlatformWindowConfig *HeadlessPlatform_config(
    const HeadlessPlatform *self);

typedef enum {
    PlatformBackend_Headless,
    PlatformBackend_Sdl,
    PlatformBackend_Win32
} PlatformBackend;

/* NULL when the backend was not compiled in (no SDL found by
 * CMake, or Win32 requested on a non-Windows build).
 * Heap instance: release with Platform_destroy(). */
Platform *create_platform(PlatformBackend backend);
bool backend_available(PlatformBackend backend);
const char *backend_name(PlatformBackend backend);
/* SDL if compiled in, else Win32 on Windows, else headless. */
PlatformBackend default_backend(void);

/* Portable helpers (monotonic clock / sleep; no OS headers in this
 * header).  sleep_ms(0) is a no-op. */
uint64_t steady_now_ms(void);
void sleep_ms(uint64_t ms);

/* File-path interface.  Bring-your-own-data: the port ships no game
 * assets, so user-supplied original data files are searched, in
 * order, next to the executable, in the working directory, then in
 * the per-user data directory.  (Search order is a port decision,
 * not a recovered original behaviour.)  Returned strings are
 * caller-owned (sl_string_free); paths are UTF-8 on Windows. */
SlString executable_dir(void);
SlString user_data_dir(void);
SlString resolve_data_file(const char *filename);

/* --- Session 5: input translation to the Win16 message model ---
 * Backend key codes differ (Win32 VK, SDL keycode, headless test
 * codes are VK by convention).  vk_from_backend_key normalises to
 * Win16 virtual-key codes; translate_event shapes an event as the
 * Win16 message Win16_MAINWNDPROC would have received (message number,
 * wParam, lParam packing) plus the dispatch kind.  The coordinator
 * wires this to shim_post_message / shim_dispatch_input; platform
 * itself stays shim-free. */
int vk_from_backend_key(PlatformBackend backend, int key);
typedef enum {
    PlatformTranslatedInputKind_None,
    PlatformTranslatedInputKind_MouseProx,
    PlatformTranslatedInputKind_MouseButton,
    PlatformTranslatedInputKind_KeyDown,
    PlatformTranslatedInputKind_KeyUp,
    PlatformTranslatedInputKind_Char,
    PlatformTranslatedInputKind_Quit,
    PlatformTranslatedInputKind_Resize,
    PlatformTranslatedInputKind_Timer,
    PlatformTranslatedInputKind_Other
} PlatformTranslatedInputKind;
typedef struct {
    int message; /* Win16 WM_* number, 0 = no message */
    int w_param;
    intptr_t l_param;
    int vk;
    /* Win16_MAINWNDPROC dispatch kind, mirroring the shim's
     * Win16InputActionKind values by name only. */
    PlatformTranslatedInputKind kind;
} PlatformTranslatedInput;
PlatformTranslatedInput translate_event(const PlatformEvent *event,
                                        PlatformBackend backend);

/* Sweep 3 input helpers (pure, unit-tested; main.c routing
 * uses them so the shipped path is the tested path).
 * scale_coord maps a window client coord to framebuffer
 * coords with floor division: truncating division mapped a
 * click 1px left of/above a scaled-up window onto framebuffer
 * column/row 0 (an edge-object click).  Result clamped to the
 * Win16 int16 coord range.  window<=0 or surface<=0: identity
 * clamped. */
int platform_scale_coord(int coord, int window, int surface);
/* Left-button held state after an event: Down and
 * DoubleClick press (the second click of a double-click is a
 * press; tracking only Down left drag-paint dead after it),
 * Up releases, FocusLost releases (the matching up may never
 * arrive), everything else keeps the previous state. */
bool platform_left_down_after(const PlatformEvent *event, bool was);

#endif /* SIMLIFE_PLATFORM_H */
