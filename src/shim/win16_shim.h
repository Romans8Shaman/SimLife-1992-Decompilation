/* Win16 shim for the SimLife port (session 3 skeleton; session 4
 * software-surface backend -- see notes/shim_backend.md).
 *
 * Surface: every callable import of SIMLIFEW.EXE (Ver 1.00z) -- 201 APIs,
 * 1,574 direct far-call sites, names/ordinals from notes/imports.tsv
 * (205 ordinals; the other 4 are equates/data: __AHSHIFT=3, __AHINCR=8,
 * __WINFLAGS, __FPMATH -- see constants below and notes/shim.md).
 * Session 4: drawing APIs render into an internal software surface
 * (per-window / per-bitmap RGBA framebuffer, no SDL dependency),
 * timers fire into the message queue, Dispatch/Send/Translate route
 * to registered window procs, profile strings persist to an INI file
 * when a path is set, and file paths map through a configurable root
 * with DOS case/backslash handling.  Categories are recounted in
 * notes/shim_backend.md; the 3 unimplemented APIs are unchanged.
 *
 * Portability: C17, no SDL.  Handles are 32-bit opaque ids (0 = null),
 * NOT 16-bit selectors; Win16Rect/Win16Point keep Win16 16-bit
 * coordinates.  Signatures follow Win16 Pascal forms adapted to flat
 * pointers; provisional ones are flagged in notes/shim.md
 * (Win16_TrackPopupMenu, Win16_OpenSound, Win16_GlobalWire, wvsprintf).  The Win16 API
 * function names are unchanged (do not include <windows.h> together
 * with this header).  Generic C++ types gained a Win16 prefix
 * (Rect -> Win16Rect, Win16Msg -> Win16Msg, Surface -> Win16Surface, ...);
 * C++ overloads gained _by_id / _by_name suffixes; std::function
 * handlers are {fn, ctx} structs (fn == NULL clears); structs
 * returned by value transfer ownership (matching *_free /
 * SL_VEC_FREE / sl_string_free).  Default arguments are explicit.
 */
#ifndef SIMLIFE_WIN16_SHIM_H
#define SIMLIFE_WIN16_SHIM_H

#include <stdarg.h>
#include "../c_util.h"

typedef uint16_t Word;
typedef uint32_t DWord;
/* Pointer-sized (LPARAM-style), NOT Win16's 32-bit long: lParam and
 * window longs must carry flat pointers in the port (e.g.
 * Win16_SendDlgItemMessage string pointers) without truncation on LP64. */
typedef intptr_t Win16_Long;
typedef bool Win16_Bool;
typedef uint32_t Handle;
typedef Handle Hwnd;  typedef Handle Hdc;   typedef Handle Hmenu;
typedef Handle Hgdi;  typedef Handle Hbrush; typedef Handle Hpen;
typedef Handle Hfont; typedef Handle Hbitmap; typedef Handle Hrgn;
typedef Handle Hpalette; typedef Handle Hcursor; typedef Handle Hicon;
typedef Handle Haccel; typedef Handle Hinstance; typedef Handle Hmodule;
typedef Handle Hglobal; typedef Handle Hlocal;
typedef int Hfile;  /* _lopen family: -1 = error (HFILE_ERROR) */
typedef void (*ProcPtr)(void);

typedef struct { int16_t x, y; } Win16Point;
typedef struct { int16_t left, top, right, bottom; } Win16Rect;
typedef struct {
    Hwnd hwnd; Word message; Word w_param; Win16_Long l_param;
    DWord time; Win16Point pt;
} Win16Msg;
void Win16Msg_init(Win16Msg *self);
typedef struct {
    Hdc hdc; Win16_Bool erase; Win16Rect paint;
    Win16_Bool restore; Win16_Bool inc_update;
    unsigned char reserved[16];
} Win16PaintStruct;
void Win16PaintStruct_init(Win16PaintStruct *self);
typedef Win16_Long (*WndProc)(Hwnd, Word, Word, Win16_Long);
typedef Win16_Bool (*DlgProc)(Hwnd, Word, Word, Win16_Long);
typedef Win16_Bool (*EnumProc)(Hwnd, Win16_Long);
typedef void (*TimerProc)(Hwnd, Word, Word, DWord);
typedef struct {
    Word style; WndProc proc;
    int cls_extra, wnd_extra;
    Hinstance instance; Hicon icon; Hcursor cursor;
    Hbrush background;
    const char *menu_name; const char *class_name; /* borrowed */
} Win16WndClass;
void Win16WndClass_init(Win16WndClass *self);
typedef struct {  /* subset of Win16 TEXTMETRIC, fields used by port */
    int height, ascent, descent, internal_leading;
    int external_leading, ave_char_width, max_char_width;
    int weight; unsigned char italic, underlined;
    unsigned char struck_out, first_char, last_char;
    unsigned char default_char, break_char;
    unsigned char pitch_family, charset;
    int overhang, digitized_aspect_x, digitized_aspect_y;
} Win16TextMetric;
void Win16TextMetric_init(Win16TextMetric *self);

/* Software surface: 32-bit RGBA pixels, 0xAARRGGBB, row-major,
 * origin top-left.  Window surfaces are client-area sized; memory-DC
 * surfaces belong to the selected bitmap.  A future SDL/Win32 backend
 * blits these; nothing here depends on a platform API.
 * Shim-owned surfaces are reference-counted internally
 * (ref_count_); pointers returned by shim_*_surface() are borrowed
 * and invalidated as documented there. */
typedef struct {
    DWord *data;
    size_t size, cap;
} Win16PixelVec;
typedef struct {
    int width, height;
    Win16PixelVec pixels;  /* width*height, 0xAARRGGBB */
    int ref_count_;        /* internal: shared_ptr replacement */
} Win16Surface;
void Win16Surface_init(Win16Surface *self);
void Win16Surface_free(Win16Surface *self);
static inline DWord Win16Surface_at(const Win16Surface *self, int x,
                                    int y) {
    return (x >= 0 && y >= 0 && x < self->width && y < self->height)
               ? self->pixels.data[(size_t)y * (size_t)self->width +
                                   (size_t)x]
               : 0;
}
static inline DWord colorref_to_rgba(DWord c) {  /* COLORREF 0x00BBGGRR */
    return 0xff000000u | ((c & 0x0000ffu) << 16) | (c & 0x00ff00u) |
           ((c & 0xff0000u) >> 16);
}
typedef struct { unsigned char r, g, b, flags; } Win16PaletteEntry;
typedef struct {
    Win16PaletteEntry *data;
    size_t size, cap;
} Win16PaletteEntryVec;
/* Port layouts for Win16_GetObject (not byte-identical Win16 structs). */
typedef struct { int style, width; DWord color; } Win16LogPen;
typedef struct { int style; DWord color; int hatch; } Win16LogBrush;
typedef struct {
    int height, width, weight;
    unsigned char italic, charset, pitch_family;
    char face[32];
} Win16LogFont;
typedef struct { int width, height, planes, bits_pixel; } Win16LogBitmap;
void Win16LogBitmap_init(Win16LogBitmap *self); /* planes=1, bits=32 */

/* Message / ROP constants used by the port (Win16 values). */
enum {
    kWmCreate = 0x0001, kWmDestroy = 0x0002,
    kWmMove = 0x0003, kWmSize = 0x0005, kWmPaint = 0x000f,
    kWmClose = 0x0010, kWmQuit = 0x0012, kWmEraseBkgnd = 0x0014,
    kWmShowWindow = 0x0018, kWmSetFocus = 0x0007,
    kWmKillFocus = 0x0008, kWmKeyDown = 0x0100, kWmChar = 0x0102,
    kWmCommand = 0x0111, kWmTimer = 0x0113, kWmInitDialog = 0x0110
};
/* Session 5: full Win16_MAINWNDPROC message set (notes/session5_expansion.md;
 * message numbers are the standard Win16 values, dispatch targets
 * recovered from the decompiled Win16_MAINWNDPROC in work/). */
enum {
    kWmActivateApp = 0x001c, kWmSetCursor = 0x0020,
    kWmMouseActivate = 0x0021, kWmGetMinMaxInfo = 0x0024,
    kWmDrawItem = 0x002b, kWmMeasureItem = 0x002c,
    kWmCompacting = 0x0041, kWmNcActivate = 0x0086,
    kWmNcLButtonDown = 0x00a1, kWmNcLButtonDblClk = 0x00a3,
    kWmNcRButtonDown = 0x00a4, kWmKeyUp = 0x0101,
    kWmSysKeyDown = 0x0104, kWmSysKeyUp = 0x0105, kWmSysChar = 0x0106,
    kWmSysCommand = 0x0112, kWmHScroll = 0x0114, kWmVScroll = 0x0115,
    kWmInitMenuPopup = 0x0116, kWmMouseMove = 0x0200,
    kWmLButtonDown = 0x0201, kWmLButtonUp = 0x0202,
    kWmLButtonDblClk = 0x0203, kWmRButtonDown = 0x0204,
    kWmRButtonUp = 0x0205, kWmRButtonDblClk = 0x0206,
    kWmMButtonDown = 0x0207, kWmMButtonUp = 0x0208,
    kWmMButtonDblClk = 0x0209, kWmQueryNewPalette = 0x030f,
    kWmPaletteChanged = 0x0311
};
/* MK_* button/modifier flags in mouse-message wParam. */
enum {
    kMkLButton = 0x0001, kMkRButton = 0x0002,
    kMkShift = 0x0004, kMkControl = 0x0008, kMkMButton = 0x0010
};
/* Virtual-key codes the game polls (Win16_GetAsyncKeyState/Win16_GetKeyState). */
enum {
    kVkLButton = 0x01, kVkRButton = 0x02,
    kVkMButton = 0x04, kVkBack = 0x08, kVkTab = 0x09,
    kVkReturn = 0x0d, kVkShift = 0x10, kVkControl = 0x11,
    kVkMenu = 0x12, kVkCapital = 0x14, kVkEscape = 0x1b,
    kVkSpace = 0x20, kVkLeft = 0x25, kVkUp = 0x26, kVkRight = 0x27,
    kVkDown = 0x28, kVkInsert = 0x2d, kVkDelete = 0x2e
};
enum {
    kRopSrcCopy = 0x00cc0020, kRopSrcPaint = 0x00ee0086,
    kRopSrcAnd = 0x008800c6, kRopSrcInvert = 0x00660046,
    kRopNotSrcCopy = 0x00330008, kRopPatCopy = 0x00f00021,
    kRopPatInvert = 0x005a0049, kRopDstInvert = 0x00550009,
    kRopBlackness = 0x00000042, kRopWhiteness = 0x00ff0062
};

/* Equates / data imports (not callable): KERNEL.113/114/178, WIN87EM.1. */
enum { kAhShift = 3 };    /* __AHSHIFT */
enum { kAhIncr = 8 };     /* __AHINCR */
enum { kWinFlags = 0 };   /* __WINFLAGS: value TBD by oracle */
/* __FPMATH (WIN87EM.1): no port equivalent; FPU emulation is the
 * host compiler's job. Deliberately no declaration. */

/* Shim control (not Win16 APIs): logging, call counting, test hooks.
 * Handlers are {fn, ctx}; fn == NULL clears the handler. */
typedef struct {
    void (*fn)(void *ctx, const char *line);
    void *ctx;
} ShimLogHandler;
void shim_set_logger(ShimLogHandler handler); /* default: silent */
void shim_reset(void);             /* clear all registries/counters */
uint64_t shim_call_count(const char *api_name);
uint64_t shim_total_calls(void);
void shim_set_key_state(int vk, bool down);  /* feeds Win16_GetAsyncKeyState */
void shim_post_message(const Win16Msg *msg); /* feeds Peek/Win16_GetMessage */
void shim_register_proc(const char *name, ProcPtr proc); /* Win16_GetProcAddress */
void shim_set_exe_path(const char *path);
void shim_set_screen_size(int width, int height); /* metrics/caps source */
/* Time source: default monotonic clock.  Manual/injected time makes
 * Win16_GetTickCount and timer firing deterministic in tests.  The shim
 * core calls no Win32 API; a backend may inject its own clock. */
typedef struct {
    uint64_t (*fn)(void *ctx);
    void *ctx;
} ShimClockHandler;
void shim_set_clock(ShimClockHandler handler);
void shim_set_manual_time(uint64_t now_ms);
void shim_advance_time(uint64_t delta_ms);  /* also pumps timers */
void shim_use_real_clock(void);
uint64_t shim_now_ms(void);
void shim_pump_timers(void); /* post WM_TIMER for due timers (coalesced) */
size_t shim_queue_size(void);
/* Framebuffer access for the platform backend / tests (NULL if
 * the handle is unknown).  Pointers are invalidated by shim_reset(),
 * window destruction and window resize. */
const Win16Surface *shim_window_surface(Hwnd w);
const Win16Surface *shim_dc_surface(Hdc dc);
const Win16Surface *shim_desktop_surface(void);
/* Caller-owned vectors (SL_VEC_FREE). */
Win16PaletteEntryVec shim_dc_palette(Hdc dc);
Win16PaletteEntryVec shim_system_palette(void);
/* Profile INI persistence: without a path the profile is in-memory
 * only (session-3 behaviour).  With a path, existing contents load
 * on set and every Win16_WriteProfileString rewrites the file. */
void shim_set_profile_path(const char *path);
SlString shim_profile_path(void); /* caller-owned */
void shim_set_file_root(const char *root);
SlString shim_map_path(const char *path); /* caller-owned */
void shim_set_windows_directory(const char *dir);
/* Window-proc / accelerator / popup hooks for port code that does
 * not go through Win16_RegisterClass / a real user. */
void shim_set_window_proc(Hwnd w, WndProc proc);
void shim_register_accelerator(Haccel accel, Word virt_key, Word cmd,
                               bool ctrl, bool alt, bool shift);
void shim_set_popup_choice(int cmd); /* next Win16_TrackPopupMenu picks cmd */
/* Backend event hooks (all optional; defaults are the documented
 * stateful behaviour).  Handlers must not call shim_reset(). */
typedef struct { int voice, value, length, cdots; } Win16VoiceNote;
typedef struct {
    Win16VoiceNote *data;
    size_t size, cap;
} Win16VoiceNoteVec;
typedef struct {
    int (*fn)(void *ctx, Hwnd parent, const char *text,
              const char *caption, Word type);
    void *ctx;
} ShimMessageBoxHandler;
typedef struct {
    void (*fn)(void *ctx, Word type);
    void *ctx;
} ShimBeepHandler;
typedef struct {
    bool (*fn)(void *ctx, Hwnd w, const char *file, Word cmd, DWord data);
    void *ctx;
} ShimHelpHandler;
typedef struct {
    void (*fn)(void *ctx, int code, const char *msg);
    void *ctx;
} ShimFatalHandler;
typedef struct {
    void (*fn)(void *ctx, const Win16VoiceNote *notes, size_t count);
    void *ctx;
} ShimSoundHandler;
void shim_set_message_box_handler(ShimMessageBoxHandler handler);
void shim_set_beep_handler(ShimBeepHandler handler);
void shim_set_help_handler(ShimHelpHandler handler);
void shim_set_fatal_handler(ShimFatalHandler handler);
void shim_set_sound_handler(ShimSoundHandler handler);
Win16VoiceNoteVec shim_voice_notes(int voice); /* caller-owned */
SlString shim_last_message_box_text(void);     /* caller-owned */
int shim_last_fatal_code(void); /* -1 if none since reset */

/* --- Session 5: input classification + dispatch (Win16_MAINWNDPROC map) ---
 * Kinds mirror where Win16_MAINWNDPROC routes each message (see
 * notes/session5_expansion.md for the full table and evidence).
 * This layer classifies and dispatches; the game-action handlers
 * themselves (_DoMouse/_DoKeyDown/_ProcMenu/...) are lifted UI code
 * registered through shim_set_game_input_handler. */
typedef enum {
    Win16InputActionKind_None,          /* not an input message */
    Win16InputActionKind_MouseProx,     /* WM_MOUSEMOVE */
    Win16InputActionKind_MouseButton,   /* WM_L/R/MBUTTON* */
    Win16InputActionKind_KeyDown,       /* WM_KEYDOWN */
    Win16InputActionKind_KeyUp,
    Win16InputActionKind_Char,          /* not handled by Win16_MAINWNDPROC */
    Win16InputActionKind_CommandMenu,   /* WM_COMMAND 0xfdxx/0xf8xx */
    Win16InputActionKind_CommandHelp,   /* WM_COMMAND with help mode */
    Win16InputActionKind_CommandWindow, /* WM_COMMAND 0xfda0..0xfdae */
    Win16InputActionKind_CommandOther,  /* WM_COMMAND 0xf9xx / other */
    Win16InputActionKind_SysCommand,    /* WM_SYSCOMMAND */
    Win16InputActionKind_Scroll,        /* WM_H/VSCROLL */
    Win16InputActionKind_Timer,         /* WM_TIMER */
    Win16InputActionKind_Paint,
    Win16InputActionKind_Close,
    Win16InputActionKind_Destroy,
    Win16InputActionKind_ActivateApp,
    Win16InputActionKind_Palette,
    Win16InputActionKind_MenuPopup,
    Win16InputActionKind_SoundBlaster,  /* registered SB message */
    Win16InputActionKind_Mci,           /* 0x3bd */
    Win16InputActionKind_Other
} Win16InputActionKind;
typedef struct {
    Win16InputActionKind kind;
    Word message;
    Word command;    /* WM_COMMAND/SYSCOMMAND wParam */
    int vk;          /* key messages */
    int x, y;        /* mouse client coords (signed 16-bit unpack) */
    int button;      /* 1=left 2=middle 3=right, 0=move/other */
    bool down;       /* button/key press vs release */
    bool double_click;
    Word mk_flags;   /* mouse wParam MK_* bits */
} Win16InputAction;
void Win16InputAction_init(Win16InputAction *self);
Win16InputAction shim_classify_input(const Win16Msg *msg);
/* Registered-message ids the game treats specially; defaults are the
 * values observed in Win16_MAINWNDPROC (MCI 0x3bd; the SoundBlaster id is
 * read from a global at runtime, so it is settable, 0 = unset). */
void shim_set_sound_blaster_message(Word msg);
void shim_set_help_mode(bool on);  /* Win16_MAINWNDPROC help-mode flag */
bool shim_help_mode(void);
/* Handler return value is the window-proc result.  Without a
 * handler, shim_dispatch_input falls back to Win16_DispatchMessage. */
typedef struct {
    Win16_Long (*fn)(void *ctx, const Win16Msg *msg,
               const Win16InputAction *action);
    void *ctx;
} ShimGameInputHandler;
void shim_set_game_input_handler(ShimGameInputHandler handler);
Win16_Long shim_dispatch_input(const Win16Msg *msg);
/* Backend injection: update key/cursor state and post the message
 * exactly as Win16 would shape it (lParam = y<<16|x, MK_* wParam).
 * repeat is explicit (was a defaulted argument). */
void shim_inject_key(Hwnd w, int vk, bool down, bool repeat);
void shim_inject_mouse(Hwnd w, Word message, int x, int y);
/* Modifier snapshot in the game's own terms: _GetCurModifierKeys
 * maps VK_CONTROL -> _gOptionKey and VK_SHIFT -> _gCommandKey /
 * _gControlKey (Mac-compat naming, verified from disassembly). */
typedef struct {
    bool shift, control, alt;
    bool option_key;   /* == control */
    bool command_key;  /* == shift */
    bool caps_lock, num_lock, scroll_lock;
} Win16ModifierKeys;
Win16ModifierKeys shim_modifier_keys(void);
void shim_set_key_toggle(int vk, bool toggled); /* Win16_GetKeyState low bit */

/* --- Session 5: NE resources, dialog templates, accelerators ---
 * Bring-your-own-data: parsers take bytes the caller loaded from the
 * user's own EXE; nothing is bundled.  Formats verified against the
 * supplied disc (aggregate counts in notes/session5_expansion.md). */
typedef struct {
    const uint8_t *data;
    size_t size;
} ShimByteSpan;
static inline ShimByteSpan shim_byte_span(const uint8_t *data,
                                          size_t size) {
    ShimByteSpan s;
    s.data = data;
    s.size = size;
    return s;
}
typedef struct {
    int type_id;    /* RT_* (5 dialog, 9 accelerator, ...) */
    SlString name;  /* named resource, empty if numeric */
    int id;         /* numeric id, -1 if named */
    size_t offset;  /* file offset of payload */
    size_t size;    /* alignment-padded size (payload <= size) */
    Word flags;
} Win16NeResource;
void Win16NeResource_init(Win16NeResource *self);
void Win16NeResource_free(Win16NeResource *self);
typedef struct {
    Win16NeResource *data;
    size_t size, cap;
} Win16NeResourceVec;
typedef struct {
    bool ok;
    SlString error;
    Win16NeResourceVec resources;
} Win16NeParseResult;
void Win16NeParseResult_init(Win16NeParseResult *self);
void Win16NeParseResult_free(Win16NeParseResult *self);
Win16NeParseResult shim_parse_ne_resources(ShimByteSpan exe);
const Win16NeResource *shim_find_ne_resource_by_id(
    const Win16NeParseResult *parsed, int type_id, int id);
const Win16NeResource *shim_find_ne_resource_by_name(
    const Win16NeParseResult *parsed, int type_id, const char *name);

typedef struct {
    int x, y, cx, cy;  /* dialog units */
    int id;            /* signed (IDC_STATIC = -1) */
    DWord style;
    int class_atom;    /* 0x80 button 0x81 edit 0x82 static
                        * 0x83 listbox 0x84 scrollbar 0x85 combobox */
    SlString class_name; /* when class_atom == 0 */
    SlString text;       /* caption (may be empty) */
    int text_id;         /* resource id when text is 0xffff+id */
    SlBytes extra;
} Win16DialogItemTemplate;
void Win16DialogItemTemplate_init(Win16DialogItemTemplate *self);
void Win16DialogItemTemplate_free(Win16DialogItemTemplate *self);
typedef struct {
    Win16DialogItemTemplate *data;
    size_t size, cap;
} Win16DialogItemTemplateVec;
typedef struct {
    DWord style;
    int x, y, cx, cy;  /* dialog units */
    SlString menu;       int menu_id;
    SlString class_name; int class_id;
    SlString caption;
    int font_points;     /* DS_SETFONT (0x40) only */
    SlString font_face;
    Win16DialogItemTemplateVec items;
    size_t bytes_consumed; /* <= padded resource size */
} Win16DialogTemplate;
void Win16DialogTemplate_init(Win16DialogTemplate *self);
void Win16DialogTemplate_free(Win16DialogTemplate *self);
/* Deep copy; dst must be initialised. */
void Win16DialogTemplate_assign(Win16DialogTemplate *dst,
                                const Win16DialogTemplate *src);
typedef struct {
    bool ok;
    SlString error;
    Win16DialogTemplate dialog;
} Win16DialogParseResult;
void Win16DialogParseResult_init(Win16DialogParseResult *self);
void Win16DialogParseResult_free(Win16DialogParseResult *self);
/* Win16 DLGTEMPLATE: DWORD style, BYTE cdit, x/y/cx/cy WORDs,
 * menu/class/caption (sz or 0xffff+id), optional font, then items
 * (x/y/cx/cy/id WORDs, DWORD style, class byte-atom or sz, text,
 * BYTE extra-count + extra bytes).  Bounds-checked throughout. */
Win16DialogParseResult shim_parse_dialog_template(ShimByteSpan bytes);
/* Register a parsed template so Win16_DialogBox_by_id/Win16_DialogBox(name)
 * build real child controls from it; returns false on parse failure. */
bool shim_register_dialog_template_by_id(int id, ShimByteSpan bytes);
bool shim_register_dialog_template_by_name(const char *name,
                                           ShimByteSpan bytes);
/* Load every RT_DIALOG + the named RT_ACCELERATOR from an NE image.
 * Returns the accelerator handle (0 if none) and fills counts.
 * dialogs_loaded may be NULL. */
Haccel shim_load_ne_ui_resources(ShimByteSpan exe, int *dialogs_loaded);
const Win16DialogTemplate *shim_dialog_template(int id);

/* Session 28 item 2: NE RT_CURSOR_GROUP (12) + RT_CURSOR (1)
 * decode.  _LoadFancyCursor (7:0xc866) loads named cursors;
 * _QSetCursorNum (2:0x009a) maps cursor numbers 0 (arrow),
 * 1 (wait) and 0x3e9..0x3fd (tools) to those handles, storing
 * the handle for WM_SETCURSOR (only 0/1 call SetCursor
 * immediately -- preserved quirk, noted for the caller).
 * shim_cursor_name_for_num returns the resource name for a
 * tool cursor number, or NULL for 0/1/unknown (system
 * cursors).  shim_cursor_from_ne resolves group -> image id
 * -> DIB (hotspot words, BITMAPINFOHEADER 32x64 1bpp,
 * 2-entry palette, XOR mask then AND mask, bottom-up rows)
 * and returns top-down AND/XOR masks for the platform. */
const char *shim_cursor_name_for_num(int cursor_num);
bool shim_cursor_from_ne(ShimByteSpan exe, const char *name,
                         int *hot_x, int *hot_y,
                         uint8_t and_mask[128],
                         uint8_t xor_mask[128]);
/* Session 28 item 4: NE RT_GROUP_ICON (14) + RT_ICON (3)
 * decode to top-down RGBA 32x32 (AND mask -> alpha).
 * _InitApplication loads SIMLIFE; MYTIMERFUNC cycles
 * HELIX0..2 while iconic. */
bool shim_icon_from_ne(ShimByteSpan exe, const char *name,
                       uint8_t rgba[32 * 32 * 4]);

/* --- Session 6: dialog rendering into a shim surface ---
 * Dialog units convert as Win16 defines them (x unit = 1/4 average
 * char width, y unit = 1/8 char height); the default scale 2x2 px
 * assumes an 8x16 dialog font cell (DS_SETFONT 8pt in all five
 * disc dialogs).  Real FONTRES.FON metrics remain backend work, so
 * the scale is injectable.  Colours are 0xAARRGGBB surface pixels;
 * defaults approximate the Win16 system palette (face 192 grey,
 * active caption navy).  Text uses the same embedded 5x7 glyphs
 * as Win16_TextOut -- legible and deterministic, not 1:1 font rendering. */
typedef struct {
    SlString *data;
    size_t size, cap;
} ShimStringVec;
void ShimStringVec_free(ShimStringVec *self);
typedef struct {
    int id;
    int check;          /* BM_GETCHECK value */
    bool has_text;
    SlString text;      /* overrides template text */
    ShimStringVec items; /* listbox/combobox rows */
    int cursel;
    bool focused;
} Win16DialogControlState;
void Win16DialogControlState_init(Win16DialogControlState *self);
void Win16DialogControlState_free(Win16DialogControlState *self);
typedef struct {
    Win16DialogControlState *data;
    size_t size, cap;
} Win16DialogControlStateVec;
typedef struct {
    int scale_x, scale_y;    /* pixels per dialog unit */
    int origin_x, origin_y;
    int char_w, char_h;      /* glyph cell */
    DWord face, text;
    DWord caption_bg, caption_text;
    DWord field_bg, highlight;
    DWord highlight_text, shadow;
    DWord light, dark;
    bool draw_caption;
    Win16DialogControlStateVec controls;
} Win16DialogRenderOptions;
/* Former C++ defaults (scale 2x2, cell 7x13, Win16-ish colours). */
void Win16DialogRenderOptions_init(Win16DialogRenderOptions *self);
void Win16DialogRenderOptions_free(Win16DialogRenderOptions *self);
static inline int shim_dialog_pixels(int units, int scale) {
    /* Sweep 5: saturate; units*scale overflowed for crafted
     * templates/scales. */
    const int64_t v = (int64_t)units * scale;
    return v > 2147483647LL ? 2147483647
           : v < -2147483647LL ? -2147483647
                               : (int)v;
}
/* Draw embedded-glyph text directly into a surface (clipped).
 * Returns the pixel width consumed (len * char_w).
 * char_w/char_h explicit (were defaulted 7/13). */
int shim_surface_draw_text(Win16Surface *surface, int x, int y,
                           const char *text, int len, DWord fg,
                           int char_w, int char_h);
/* Render caption + every control of a parsed template.  The dialog
 * rect is (origin, cx*scale_x, cy*scale_y); controls outside the
 * surface are clipped, never wrapped.  options required (init it
 * for the former defaults). */
void shim_render_dialog_template(
    Win16Surface *surface, const Win16DialogTemplate *dialog,
    const Win16DialogRenderOptions *options);
/* Win16_DialogBoxIndirect with an explicit length (the Win16 signature
 * carries none, so the plain API can only use registered data). */
int shim_dialog_box_indirect_bytes(ShimByteSpan templ, Hwnd parent,
                                   DlgProc proc);
/* Accelerator table bytes: 5-byte entries (BYTE fVirt, WORD key,
 * WORD cmd), last entry flagged 0x80 in fVirt.  fVirt bits:
 * FVIRTKEY 0x01, FNOINVERT 0x02, FSHIFT 0x04, FCONTROL 0x08,
 * FALT 0x10.  Returns entries registered, -1 on malformed input. */
int shim_register_accelerator_table(Haccel accel, ShimByteSpan bytes);
size_t shim_accelerator_count(Haccel accel);

/* ---- KERNEL ---- */
Hglobal Win16_GlobalAlloc(Word flags, DWord bytes);  /* functional */
Hglobal Win16_GlobalReAlloc(Hglobal h, DWord bytes, Word flags);  /* functional */
void* Win16_GlobalLock(Hglobal h);  /* functional */
Win16_Bool Win16_GlobalUnlock(Hglobal h);  /* functional */
Hglobal Win16_GlobalFree(Hglobal h);  /* functional */
DWord Win16_GlobalSize(Hglobal h);  /* functional */
Word Win16_GlobalFlags(Hglobal h);  /* stateful */
Hglobal Win16_GlobalHandle(Handle h);  /* stateful */
DWord Win16_GlobalCompact(DWord min_free);  /* stateful */
Win16_Bool Win16_GlobalPageLock(Hglobal h);  /* stateful */
Win16_Bool Win16_GlobalPageUnlock(Hglobal h);  /* stateful */
void* Win16_GlobalWire(Hglobal h);  /* stateful */
Win16_Bool Win16_GlobalUnWire(Hglobal h);  /* stateful */
Hglobal Win16_GlobalLRUNewest(Hglobal h);  /* stateful */
Handle Win16_LockSegment(Handle h);  /* stateful */
Hlocal Win16_LocalAlloc(Word flags, Word bytes);  /* functional */
Hlocal Win16_LocalFree(Hlocal h);  /* functional */
void* Win16_LocalLock(Hlocal h);  /* functional */
Win16_Bool Win16_LocalUnlock(Hlocal h);  /* functional */
DWord Win16_GetFreeSpace(Word flags);  /* stateful */
Hfile _lopen(const char* path, int mode);  /* functional */
Hfile _lcreat(const char* path, int attr);  /* functional */
Word _lread(Hfile h, void* buf, Word bytes);  /* functional */
Word _lwrite(Hfile h, const void* buf, Word bytes);  /* functional */
Win16_Long _llseek(Hfile h, Win16_Long off, int origin);  /* functional */
Hfile _lclose(Hfile h);  /* functional */
int lstrlen(const char* s);  /* functional */
/* Faithful Win16 signatures: no size parameter, so the CALLER
 * must size dst for the full result (as in Win16).  Session 47
 * hardening: copies are additionally capped at 65535 chars +
 * NUL (the Win16 segment limit), truncating past that rather
 * than writing unboundedly.  No live callers in the port. */
char* lstrcpy(char* dst, const char* src);  /* functional */
char* lstrcat(char* dst, const char* src);  /* functional */
int Win16_GetProfileInt(const char* app, const char* key, int def);  /* functional */
Win16_Bool Win16_WriteProfileString(const char* app, const char* key, const char* val);  /* functional */
Word Win16_GetVersion(void);  /* stateful */
Word Win16_GetWindowsDirectory(char* buf, Word size);  /* stateful */
Word Win16_GetSystemDirectory(char* buf, Word size);  /* stateful */
void Win16_OutputDebugString(const char* s);  /* stateful */
void Win16_FatalExit(int code);  /* stateful */
void Win16_FatalAppExit(Word action, const char* msg);  /* stateful */
int Win16_WaitEvent(Handle task);  /* stateful */
const char* Win16_GetDOSEnvironment(void);  /* unimplemented */
Win16_Bool Win16_DOS3Call(void);  /* unimplemented */
Win16_Bool Win16_InitTask(void);  /* unimplemented */
Hinstance Win16_LoadLibrary(const char* name);  /* stateful */
void Win16_FreeLibrary(Hinstance h);  /* stateful */
int Win16_GetModuleFileName(Hinstance h, char* buf, int size);  /* stateful */
ProcPtr Win16_GetProcAddress(Hmodule h, const char* name);  /* stateful */
ProcPtr Win16_MakeProcInstance(ProcPtr proc, Hinstance h);  /* stateful */
void Win16_FreeProcInstance(ProcPtr proc);  /* stateful */

/* ---- USER ---- */
Word Win16_RegisterClass(const Win16WndClass* wc);  /* stateful */
Win16_Bool Win16_GetClassInfo(Hinstance h, const char* name, Win16WndClass* out);  /* stateful */
Hwnd Win16_CreateWindow(const char* cls, const char* title, Win16_Long style, int x, int y, int w, int h, Hwnd parent, Hmenu menu, Hinstance inst, void* param);  /* stateful */
Win16_Bool Win16_DestroyWindow(Hwnd w);  /* stateful */
Win16_Bool Win16_ShowWindow(Hwnd w, int cmd);  /* stateful */
Win16_Bool Win16_IsWindowVisible(Hwnd w);  /* stateful */
Win16_Bool Win16_IsIconic(Hwnd w);  /* stateful */
Win16_Bool Win16_IsZoomed(Hwnd w);  /* stateful */
Win16_Bool Win16_BringWindowToTop(Hwnd w);  /* stateful */
Win16_Bool Win16_SetWindowPos(Hwnd w, Hwnd after, int x, int y, int cx, int cy, Word flags);  /* stateful */
void Win16_GetClientRect(Hwnd w, Win16Rect* r);  /* stateful */
void Win16_GetWindowRect(Hwnd w, Win16Rect* r);  /* stateful */
void Win16_ScreenToClient(Hwnd w, Win16Point* p);  /* stateful */
void Win16_ClientToScreen(Hwnd w, Win16Point* p);  /* stateful */
void Win16_SetWindowText(Hwnd w, const char* s);  /* stateful */
int Win16_GetWindowText(Hwnd w, char* buf, int size);  /* stateful */
Hwnd Win16_GetWindow(Hwnd w, Word cmd);  /* stateful */
Hwnd Win16_GetNextWindow(Hwnd w, Word cmd);  /* stateful */
Hwnd Win16_GetTopWindow(Hwnd parent);  /* stateful */
Hwnd Win16_GetDesktopWindow(void);  /* stateful */
Hwnd Win16_FindWindow(const char* cls, const char* title);  /* stateful */
Hwnd Win16_WindowFromPoint(Win16Point p);  /* stateful */
Win16_Bool Win16_EnumChildWindows(Hwnd parent, EnumProc proc, Win16_Long param);  /* stateful */
Win16_Long Win16_SetWindowLong(Hwnd w, int index, Win16_Long val);  /* stateful */
Win16_Long Win16_GetWindowLong(Hwnd w, int index);  /* stateful */
Word Win16_GetClassWord(Hwnd w, int index);  /* stateful */
Word Win16_SetClassWord(Hwnd w, int index, Word val);  /* stateful */
Win16_Long Win16_DefWindowProc(Hwnd w, Word msg, Word wp, Win16_Long lp);  /* stateful */
Win16_Long Win16_CallWindowProc(WndProc proc, Hwnd w, Word msg, Word wp, Win16_Long lp);  /* stateful */
Win16_Bool Win16_InitApp(Hinstance h);  /* stateful */
Handle Win16_GetProp(Hwnd w, const char* name);  /* stateful */
Win16_Bool Win16_SetProp(Hwnd w, const char* name, Handle val);  /* stateful */
Handle Win16_RemoveProp(Hwnd w, const char* name);  /* stateful */
Hwnd Win16_SetFocus(Hwnd w);  /* stateful */
Hwnd Win16_SetCapture(Hwnd w);  /* stateful */
Win16_Bool Win16_ReleaseCapture(void);  /* stateful */
Hwnd Win16_GetCapture(void);  /* stateful */
int Win16_SetScrollPos(Hwnd w, int bar, int pos, Win16_Bool redraw);  /* stateful */
int Win16_GetScrollPos(Hwnd w, int bar);  /* stateful */
void Win16_SetScrollRange(Hwnd w, int bar, int lo, int hi, Win16_Bool redraw);  /* stateful */
void Win16_GetScrollRange(Hwnd w, int bar, int* lo, int* hi);  /* stateful */
void Win16_ScrollWindow(Hwnd w, int dx, int dy, const Win16Rect* scroll, const Win16Rect* clip);  /* functional */
void Win16_InvalidateRect(Hwnd w, const Win16Rect* r, Win16_Bool erase);  /* stateful */
void Win16_InvalidateRgn(Hwnd w, Hrgn rgn, Win16_Bool erase);  /* stateful */
void Win16_ValidateRgn(Hwnd w, Hrgn rgn);  /* stateful */
int Win16_GetUpdateRgn(Hwnd w, Hrgn rgn, Win16_Bool erase);  /* stateful */
void Win16_UpdateWindow(Hwnd w);  /* functional */
Hdc Win16_BeginPaint(Hwnd w, Win16PaintStruct* ps);  /* stateful */
void Win16_EndPaint(Hwnd w, const Win16PaintStruct* ps);  /* stateful */
int Win16_FillRect(Hdc dc, const Win16Rect* r, Hbrush brush);  /* functional */
void Win16_InvertRect(Hdc dc, const Win16Rect* r);  /* functional */
Hdc Win16_GetDC(Hwnd w);  /* stateful */
int Win16_ReleaseDC(Hwnd w, Hdc dc);  /* stateful */
Win16_Bool Win16_PeekMessage(Win16Msg* msg, Hwnd w, Word lo, Word hi, Word remove);  /* functional */
Win16_Bool Win16_GetMessage(Win16Msg* msg, Hwnd w, Word lo, Word hi);  /* functional */
void Win16_PostQuitMessage(int code);  /* functional */
Win16_Bool Win16_TranslateMessage(const Win16Msg* msg);  /* functional */
Win16_Long Win16_DispatchMessage(const Win16Msg* msg);  /* functional */
Win16_Long Win16_SendMessage(Hwnd w, Word msg, Word wp, Win16_Long lp);  /* functional */
Word Win16_RegisterWindowMessage(const char* name);  /* stateful */
int Win16_TranslateAccelerator(Hwnd w, Haccel accel, Win16Msg* msg);  /* functional */
Word Win16_SetTimer(Hwnd w, Word id, Word elapse_ms, TimerProc proc);  /* functional */
Win16_Bool Win16_KillTimer(Hwnd w, Word id);  /* functional */
DWord Win16_GetTickCount(void);  /* functional */
int Win16_GetAsyncKeyState(int vk);  /* stateful */
int Win16_GetKeyState(int vk);  /* stateful */

/* ---- KEYBOARD ---- */
Word Win16_MapVirtualKey(Word code, Word mode);  /* stateful */

/* ---- USER ---- */
Hcursor Win16_LoadCursor(Hinstance inst, const char* name);  /* stateful */
Hicon Win16_LoadIcon(Hinstance inst, const char* name);  /* stateful */
Haccel Win16_LoadAccelerators(Hinstance inst, const char* name);  /* stateful */
Hcursor Win16_SetCursor(Hcursor c);  /* stateful */
void Win16_GetCursorPos(Win16Point* p);  /* stateful */
void Win16_SetCursorPos(int x, int y);  /* stateful */
Win16_Bool Win16_SwapMouseButton(Win16_Bool swap);  /* stateful */
int Win16_GetSystemMetrics(int index);  /* stateful */
DWord Win16_GetSysColor(int index);  /* stateful */
void Win16_SetSysColors(int count, const int* elements, const DWord* colors);  /* stateful */
int Win16_MessageBox(Hwnd parent, const char* text, const char* caption, Word type);  /* stateful */
void Win16_MessageBeep(Word type);  /* stateful */
Win16_Bool Win16_WinHelp(Hwnd w, const char* file, Word cmd, DWord data);  /* stateful */
/* Same contract/cap as lstrcpy above (65535 chars + NUL). */
#if defined(__GNUC__) || defined(__clang__)
__attribute__((format(printf, 2, 0)))
#endif
int wvsprintf(char* buf, const char* fmt, va_list args);  /* functional */
const char* Win16_AnsiPrev(const char* start, const char* cur);  /* functional */
Win16_Bool Win16_IntersectRect(Win16Rect* dst, const Win16Rect* a, const Win16Rect* b);  /* functional */
Win16_Bool Win16_EqualRect(const Win16Rect* a, const Win16Rect* b);  /* functional */
int Win16_DialogBox(Hinstance inst, const char* templ, Hwnd parent, DlgProc proc);  /* functional */
int Win16_DialogBoxIndirect(Hinstance inst, const void* templ, Hwnd parent, DlgProc proc);  /* functional */
void Win16_EndDialog(Hwnd dlg, int result);  /* stateful */
Win16_Long Win16_SendDlgItemMessage(Hwnd dlg, int id, Word msg, Word wp, Win16_Long lp);  /* stateful */
Hwnd Win16_GetDlgItem(Hwnd dlg, int id);  /* stateful */
void Win16_SetDlgItemText(Hwnd dlg, int id, const char* s);  /* stateful */
int Win16_GetDlgItemText(Hwnd dlg, int id, char* buf, int size);  /* stateful */
int Win16_DlgDirList(Hwnd dlg, char* path, int listbox, int statik, Word attrs);  /* stateful */
Win16_Bool Win16_DlgDirSelect(Hwnd dlg, char* buf, int listbox);  /* stateful */
Hmenu Win16_CreateMenu(void);  /* stateful */
Hmenu Win16_CreatePopupMenu(void);  /* stateful */
Win16_Bool Win16_DestroyMenu(Hmenu m);  /* stateful */
Win16_Bool Win16_AppendMenu(Hmenu m, Word flags, Word id, const char* text);  /* stateful */
Win16_Bool Win16_InsertMenu(Hmenu m, Word pos, Word flags, Word id, const char* text);  /* stateful */
Win16_Bool Win16_RemoveMenu(Hmenu m, Word pos, Word flags);  /* stateful */
Win16_Bool Win16_EnableMenuItem(Hmenu m, Word id, Word flags);  /* stateful */
Win16_Bool Win16_CheckMenuItem(Hmenu m, Word id, Word flags);  /* stateful */
int Win16_GetMenuItemCount(Hmenu m);  /* stateful */
Win16_Long Win16_GetMenuCheckMarkDimensions(void);  /* stateful */
Hmenu Win16_GetMenu(Hwnd w);  /* stateful */
Win16_Bool Win16_SetMenu(Hwnd w, Hmenu m);  /* stateful */
Hmenu Win16_GetSystemMenu(Hwnd w, Win16_Bool revert);  /* stateful */
void Win16_DrawMenuBar(Hwnd w);  /* stateful */
Win16_Bool Win16_TrackPopupMenu(Hmenu m, Word flags, int x, int y, int reserved, Hwnd w, const Win16Rect* r);  /* stateful */
Hpalette Win16_SelectPalette(Hdc dc, Hpalette pal, Win16_Bool background);  /* stateful */
Word Win16_RealizePalette(Hdc dc);  /* stateful */

/* ---- GDI ---- */
Hdc Win16_CreateCompatibleDC(Hdc dc);  /* stateful */
Win16_Bool Win16_DeleteDC(Hdc dc);  /* stateful */
int Win16_SaveDC(Hdc dc);  /* stateful */
Win16_Bool Win16_RestoreDC(Hdc dc, int level);  /* stateful */
int Win16_GetDeviceCaps(Hdc dc, int index);  /* stateful */
int Win16_Escape(Hdc dc, int code, int in_count, const char* in, char* out);  /* stateful */
DWord Win16_SetBkColor(Hdc dc, DWord color);  /* stateful */
int Win16_SetBkMode(Hdc dc, int mode);  /* stateful */
int Win16_SetMapMode(Hdc dc, int mode);  /* stateful */
DWord Win16_SetTextColor(Hdc dc, DWord color);  /* stateful */
Word Win16_SetTextAlign(Hdc dc, Word align);  /* stateful */
Hgdi Win16_SelectObject(Hdc dc, Hgdi obj);  /* stateful */
Win16_Bool Win16_DeleteObject(Hgdi obj);  /* stateful */
Hgdi Win16_GetStockObject(int index);  /* stateful */
Hbrush Win16_CreateSolidBrush(DWord color);  /* stateful */
Hpen Win16_CreatePen(int style, int width, DWord color);  /* stateful */
Hfont Win16_CreateFont(int height, int width, int esc, int orient, int weight, unsigned char italic, unsigned char underline, unsigned char strike, unsigned char charset, unsigned char out_prec, unsigned char clip_prec, unsigned char quality, unsigned char pitch, const char* face);  /* stateful */
int Win16_GetObject(Hgdi obj, int bytes, void* buf);  /* stateful */
Win16_Bool Win16_UnrealizeObject(Hgdi obj);  /* stateful */
Hrgn Win16_CreateRectRgn(int l, int t, int r, int b);  /* stateful */
int Win16_CombineRgn(Hrgn dst, Hrgn a, Hrgn b, int mode);  /* stateful */
Win16_Bool Win16_FillRgn(Hdc dc, Hrgn rgn, Hbrush brush);  /* functional */
Win16_Bool Win16_RectInRegion(Hrgn rgn, const Win16Rect* r);  /* stateful */
int Win16_IntersectClipRect(Hdc dc, int l, int t, int r, int b);  /* stateful */
int Win16_SelectClipRgn(Hdc dc, Hrgn rgn);  /* stateful */
Win16_Bool Win16_BitBlt(Hdc dst, int x, int y, int w, int h, Hdc src, int sx, int sy, DWord rop);  /* functional */
int Win16_SetDIBitsToDevice(Hdc dc, int x, int y, Word w, Word h, int sx, int sy, Word start_scan, Word scans, const void* bits, const void* info, Word usage);  /* functional */
Hbitmap Win16_CreateDIBitmap(Hdc dc, const void* info, DWord init, const void* bits, const void* bitmap_info, Word usage);  /* functional */
Win16_Bool Win16_TextOut(Hdc dc, int x, int y, const char* s, int len);  /* stateful */
DWord Win16_GetTextExtent(Hdc dc, const char* s, int len);  /* stateful */
Win16_Bool Win16_GetTextMetrics(Hdc dc, Win16TextMetric* tm);  /* stateful */
int Win16_AddFontResource(const char* file);  /* stateful */
Win16_Bool Win16_RemoveFontResource(const char* file);  /* stateful */
DWord Win16_SetMapperFlags(Hdc dc, DWord flags);  /* stateful */
Hpalette Win16_CreatePalette(const void* log_palette);  /* stateful */
Word Win16_SetSystemPaletteUse(Hdc dc, Word use);  /* stateful */
Win16_Bool Win16_LineTo(Hdc dc, int x, int y);  /* functional */
DWord Win16_MoveTo(Hdc dc, int x, int y);  /* functional */

/* ---- SOUND ---- */
int Win16_OpenSound(void);  /* stateful */
void Win16_CloseSound(void);  /* stateful */
int Win16_SetVoiceQueueSize(int voice, int bytes);  /* stateful */
int Win16_SetVoiceNote(int voice, int value, int length, int cdots);  /* stateful */
int Win16_StartSound(void);  /* stateful */

/* ---- USER ---- */
Win16_Bool Win16_ModifyMenu(Hmenu m, Word pos, Word flags, Word id, const char* text);  /* stateful */

/* MAKEINTRESOURCE-style id forms (C has no overloads: _by_id suffix; (numeric resource ids; the EXE's */
/* cursors/icons are named, dialogs are numeric 100-500). */
Hcursor Win16_LoadCursor_by_id(Hinstance inst, Word id);
Hicon Win16_LoadIcon_by_id(Hinstance inst, Word id);
Haccel Win16_LoadAccelerators_by_id(Hinstance inst, Word id);
int Win16_DialogBox_by_id(Hinstance inst, Word templ_id, Hwnd parent, DlgProc proc);

/* Port extras: NOT among the 201 imports (the original reaches these */
/* effects through other paths or not at all), provided because the */
/* backend/lifted code needs them.  Excluded from the category count. */
Win16_Bool Win16_PostMessage(Hwnd w, Word msg, Word wp, Win16_Long lp);
Win16_Bool Win16_PatBlt(Hdc dc, int x, int y, int w, int h, DWord rop);
Hbitmap Win16_CreateCompatibleBitmap(Hdc dc, int w, int h);
Hbitmap Win16_CreateBitmap(int w, int h, Word planes, Word bits_pixel,
                     const void* bits);
DWord Win16_SetPixel(Hdc dc, int x, int y, DWord colorref);
DWord Win16_GetPixel(Hdc dc, int x, int y);
int Win16_GetProfileString(const char* app, const char* key, const char* def,
                     char* buf, int size);
Word Win16_LocalSize(Hlocal h);
Hlocal Win16_LocalReAlloc(Hlocal h, Word bytes, Word flags);
Win16_Bool Win16_ValidateRect(Hwnd w, const Win16Rect* r);
Hwnd Win16_GetFocus(void);
Win16_Bool Win16_IsWindow(Hwnd w);



#endif /* SIMLIFE_WIN16_SHIM_H */
