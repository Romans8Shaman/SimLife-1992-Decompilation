// Self-contained Win16 shim + sound test (sessions 3-4).
// Build/run manually (CMake wiring is the coordinator's; sound.cpp
// must join the win16_shim target -- see notes/shim_backend.md):
//   g++ -std=c++20 -Wall -Wextra -Isrc tests/shim_test.cpp
//       src/shim/win16_shim.cpp src/sound.cpp -o /tmp/shim_test
//   /tmp/shim_test [WINGALF-dir]   // optional user-data check

#include <ctype.h>
#include "test_compat.h" /* dirent.h + rmdir, MSVC-safe */
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#define sl_test_mkdir(p) _mkdir(p)
#else
#define sl_test_mkdir(p) mkdir((p), 0777)
#endif
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dialog_render.h"
#include "input_handlers.h"
#include "ui_windows.h"
#include "shim/win16_shim.h"
#include "sound.h"

static int checks = 0, failures = 0;
#define CHECK(cond) do { ++checks; if (!(cond)) { ++failures; \
    printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); } } while (0)

static void fake_sound_proc(void) {}

typedef struct { Word *data; size_t size, cap; } WordVec;
typedef struct { int *data; size_t size, cap; } IntVec;
typedef struct { SlString *data; size_t size, cap; } StrVec;
static void strvec_push(StrVec *v, const char *str) {
    SlString item; sl_string_init(&item);
    sl_string_assign(&item, str);
    SL_VEC_PUSH(*v, item);
}
static void strvec_free(StrVec *v) {
    for (size_t i = 0; i < v->size; ++i) sl_string_free(&v->data[i]);
    SL_VEC_FREE(*v);
}
static bool read_whole_file(const char *path, SlBytes *out) {
    sl_bytes_init(out);
    return sl_read_file(path, out);
}
static void remove_tree(const char *path) {
    struct stat st;
    if (stat(path, &st) != 0) return;
    if (!S_ISDIR(st.st_mode)) {
        remove(path);
        return;
    }
    DIR *d = opendir(path);
    if (d) {
        struct dirent *e;
        while ((e = readdir(d)) != NULL) {
            if (strcmp(e->d_name, ".") == 0 ||
                strcmp(e->d_name, "..") == 0)
                continue;
            char joined[4096];
            if (sl_path_join(joined, sizeof joined, path, e->d_name))
                remove_tree(joined);
        }
        closedir(d);
    }
    rmdir(path);
}
typedef struct { int *counter; } CountCtx;
static void count_log(void *ctx, const char *line) {
    CountCtx *c = (CountCtx *)ctx; (void)line; ++*c->counter;
}
static int message_box_two(void *ctx, Hwnd parent, const char *text,
                           const char *caption, Word type) {
    (void)ctx; (void)parent; (void)text; (void)caption; (void)type;
    return 2;
}
static void count_beep(void *ctx, Word type) {
    CountCtx *c = (CountCtx *)ctx; (void)type; ++*c->counter;
}
static void record_fatal(void *ctx, int code, const char *msg) {
    CountCtx *c = (CountCtx *)ctx; (void)msg; *c->counter = code;
}
typedef struct { Win16VoiceNoteVec *heard; } HeardCtx;
static void record_sound(void *ctx, const Win16VoiceNote *notes,
                         size_t count) {
    HeardCtx *c = (HeardCtx *)ctx;
    SL_VEC_CLEAR(*c->heard);
    for (size_t i = 0; i < count; ++i)
        SL_VEC_PUSH(*c->heard, notes[i]);
}
typedef struct { Win16InputActionKind *seen_kind; } ClassifyCtx;
static Win16_Long record_input_kind(void *ctx, const Win16Msg *msg,
                              const Win16InputAction *action) {
    ClassifyCtx *c = (ClassifyCtx *)ctx; (void)msg;
    *c->seen_kind = action->kind;
    return 99;
}
typedef struct { GameInputHandler *handler; } HandlerCtx;
static Win16_Long forward_to_handler(void *ctx, const Win16Msg *msg,
                               const Win16InputAction *action) {
    HandlerCtx *c = (HandlerCtx *)ctx;
    return GameInputHandler_handle(c->handler, msg, action);
}
typedef struct {
    IntVec *applied_tools, *inspected, *menu_ids, *help_topics;
    StrVec *cheats;
    int *ui_events, *scrolls;
} InputTestCtx;
static void hook_ui_event(void *ctx, const UiEvent *ev) {
    InputTestCtx *c = (InputTestCtx *)ctx; (void)ev;
    ++*c->ui_events;
}
static void hook_apply_tool(void *ctx, int tool, int cx, int cy,
                            int num) {
    InputTestCtx *c = (InputTestCtx *)ctx;
    SL_VEC_PUSH(*c->applied_tools, tool);
    CHECK(cx == 2 && cy == 3 && num == 2 + 3 * 512);
}
static void hook_inspect_cell(void *ctx, int cx, int cy, int num) {
    InputTestCtx *c = (InputTestCtx *)ctx;
    SL_VEC_PUSH(*c->inspected, num);
    CHECK(cx == 2 && cy == 3);
}
static void hook_menu_action(void *ctx, const MenuEvent *ev) {
    InputTestCtx *c = (InputTestCtx *)ctx;
    SL_VEC_PUSH(*c->menu_ids, ev->do_command_id);
}
static void hook_help_topic(void *ctx, int t) {
    InputTestCtx *c = (InputTestCtx *)ctx;
    SL_VEC_PUSH(*c->help_topics, t);
}
static void hook_cheat(void *ctx, const char *code) {
    InputTestCtx *c = (InputTestCtx *)ctx;
    strvec_push(c->cheats, code);
}
static void hook_edit_scroll(void *ctx, int dx, int dy) {
    InputTestCtx *c = (InputTestCtx *)ctx; (void)dx; (void)dy;
    ++*c->scrolls;
}
static bool edit_percent_true(void *ctx, int pct) {
    (void)ctx; (void)pct; return true;
}
static uint8_t edit_random_zero(void *ctx) {
    (void)ctx; return 0;
}

// Session-4 recording procs (function pointers cannot capture).
static WordVec seen_msgs;
static int paint_count = 0, timer_count = 0;
static Win16_Long test_wndproc(Hwnd w, Word msg, Word wp, Win16_Long lp) {
    (void)w; (void)wp; (void)lp;
    SL_VEC_PUSH(seen_msgs, msg);
    if (msg == kWmPaint) ++paint_count;
    if (msg == kWmCommand) return 7;
    return 0;
}
static void test_timerproc(Hwnd w, Word msg, Word id, DWord t) {
    (void)w; (void)msg; (void)id; (void)t; ++timer_count;
}
static Win16_Bool test_dlgproc(Hwnd dlg, Word msg, Word wp, Win16_Long lp) {
    (void)wp; (void)lp;
    if (msg == kWmInitDialog) {
        Win16_SetDlgItemText(dlg, 1001, "from-init");
        Win16_EndDialog(dlg, 42);
        return true;
    }
    return false;
}
static DWord px(const Win16Surface *s, int x, int y) {
    return s ? Win16Surface_at(s, x, y) : 0;
}
static SlString dlg_seen_text;
static Hwnd dlg_seen_item = 0;
static Win16_Bool test_template_dlgproc(Hwnd dlg, Word msg, Word wp,
                                  Win16_Long lp) {
    (void)wp; (void)lp;
    if (msg == kWmInitDialog) {
        char buf[64] = {0};
        Win16_GetDlgItemText(dlg, 101, buf, sizeof buf);
        sl_string_assign(&dlg_seen_text, buf);
        dlg_seen_item = Win16_GetDlgItem(dlg, 103);
        Win16_EndDialog(dlg, 7);
        return true;
    }
    return false;
}

static uint64_t dlg_surface_checksum = 0;
static size_t dlg_surface_nonface = 0;
static Win16_Bool test_render_dlgproc(Hwnd dlg, Word msg, Word wp, Win16_Long lp) {
    (void)wp; (void)lp;
    if (msg == kWmInitDialog) {
        const Win16Surface *surf = shim_window_surface(dlg);
        if (surf) {
            dlg_surface_checksum = surface_checksum(surf);
            dlg_surface_nonface =
                count_not_color(surf, 0xffc0c0c0u);
        }
        Win16_EndDialog(dlg, 9);
        return true;
    }
    return false;
}

static Win16_Long dispatch_command(Word cmd) {
    Win16Msg m; Win16Msg_init(&m);
    m.message = kWmCommand;
    m.w_param = cmd;
    return shim_dispatch_input(&m);
}

int main(int argc, char** argv) {
    shim_reset();
    int log_lines = 0;
    CountCtx log_ctx; log_ctx.counter = &log_lines;
    ShimLogHandler logger; logger.fn = count_log; logger.ctx = &log_ctx;
    shim_set_logger(logger);

    // Memory arena: alloc/lock/write/unlock/free, realloc preserves.
    Hglobal g = Win16_GlobalAlloc(0x0040, 100);
    CHECK(g != 0);
    CHECK(Win16_GlobalSize(g) == 100);
    char* p = (char*)(Win16_GlobalLock(g));
    CHECK(p != NULL && p[0] == 0);  // zero-initialised
    strcpy(p, "simlife");
    CHECK(Win16_GlobalUnlock(g) == false);   // lock count back to 0
    g = Win16_GlobalReAlloc(g, 200, 0);
    CHECK(Win16_GlobalSize(g) == 200);
    p = (char*)(Win16_GlobalLock(g));
    CHECK(strcmp(p, "simlife") == 0);
    Win16_GlobalUnlock(g);
    CHECK(Win16_GlobalFree(g) == 0);         // 0 = success in Win16
    CHECK(Win16_GlobalLock(g) == NULL);
    Hlocal l = Win16_LocalAlloc(0, 16);
    CHECK(Win16_LocalLock(l) != NULL);
    Win16_LocalUnlock(l);
    CHECK(Win16_LocalFree(l) == 0);
    CHECK(Win16_GlobalCompact(0) > 0);
    CHECK(Win16_GetFreeSpace(0) > 0);

    // File I/O round-trip in cwd temp file.
    const char* path = "shim_test_tmp.bin";
    Hfile f = _lcreat(path, 0);
    CHECK(f >= 0);
    CHECK(_lwrite(f, "abcd", 4) == 4);
    CHECK(_llseek(f, 0, 0) == 0);
    char buf[8] = {0};
    CHECK(_lread(f, buf, 4) == 4 && memcmp(buf, "abcd", 4) == 0);
    CHECK(_lclose(f) == 0);
    f = _lopen(path, 0);
    CHECK(f >= 0);
    CHECK(_llseek(f, 0, 2) == 4);
    _lclose(f);
    CHECK(_lopen("shim_test_no_such_file.bin", 0) == -1);
    remove(path);

    // Strings / profile / version.
    char s[32] = "ab";
    CHECK(lstrlen(s) == 2);
    lstrcat(s, "cd");
    CHECK(strcmp(s, "abcd") == 0);
    lstrcpy(s, "xy");
    CHECK(strcmp(s, "xy") == 0);
    CHECK(Win16_GetProfileInt("SimLife", "Missing", 7) == 7);
    Win16_WriteProfileString("SimLife", "Speed", "3");
    CHECK(Win16_GetProfileInt("SimLife", "Speed", 7) == 3);
    CHECK(Win16_GetVersion() == 0x0a03);
    char dir[64];
    CHECK(Win16_GetWindowsDirectory(dir, sizeof dir) > 0);

    // Module/proc registry (sound-driver pattern: Win16_GetProcAddress).
    shim_register_proc("sndPlay", &fake_sound_proc);
    Hinstance lib = Win16_LoadLibrary("SOUND.DRV");
    CHECK(lib != 0);
    CHECK(Win16_GetProcAddress(lib, "sndPlay") == &fake_sound_proc);
    CHECK(Win16_GetProcAddress(lib, "nope") == NULL);
    char mod[64];
    CHECK(Win16_GetModuleFileName(lib, mod, sizeof mod) > 0);
    Win16_FreeLibrary(lib);

    // Window registry + props + coords.
    Win16WndClass wc; Win16WndClass_init(&wc);
    wc.class_name = "SimLifeMain";
    CHECK(Win16_RegisterClass(&wc) != 0);
    Win16WndClass got; Win16WndClass_init(&got);
    CHECK(Win16_GetClassInfo(0, "SimLifeMain", &got));
    Hwnd w = Win16_CreateWindow("SimLifeMain", "SimLife", 0x10000000L, 10, 20, 640, 480, 0, 0, 0, NULL);
    CHECK(w != 0 && Win16_IsWindowVisible(w));
    CHECK(Win16_ShowWindow(w, 0) == true && !Win16_IsWindowVisible(w));
    Win16_ShowWindow(w, 1);
    Win16Rect cr = {0};
    Win16_GetClientRect(w, &cr);
    CHECK(cr.right == 640 && cr.bottom == 480);
    Win16Point pt = {110, 120};
    Win16_ScreenToClient(w, &pt);
    CHECK(pt.x == 100 && pt.y == 100);
    Win16_ClientToScreen(w, &pt);
    CHECK(pt.x == 110 && pt.y == 120);
    Win16_SetWindowText(w, "World");
    char title[32];
    CHECK(Win16_GetWindowText(w, title, sizeof title) == 5);
    CHECK(strcmp(title, "World") == 0);
    CHECK(Win16_SetProp(w, "state", 42));
    CHECK(Win16_GetProp(w, "state") == 42);
    CHECK(Win16_RemoveProp(w, "state") == 42);
    CHECK(Win16_GetProp(w, "state") == 0);
    Win16_SetWindowLong(w, 0, 12345);
    CHECK(Win16_GetWindowLong(w, 0) == 12345);
    Win16_InvalidateRect(w, NULL, true);
    Win16PaintStruct ps; Win16PaintStruct_init(&ps);
    Hdc pdc = Win16_BeginPaint(w, &ps);
    CHECK(pdc != 0 && ps.hdc == pdc);
    Win16_EndPaint(w, &ps);
    CHECK(Win16_FindWindow("SimLifeMain", "World") == w);
    CHECK(Win16_GetDesktopWindow() != 0);

    // Menus.
    Hmenu menu = Win16_CreateMenu();
    CHECK(Win16_AppendMenu(menu, 0, 101, "&File"));
    CHECK(Win16_AppendMenu(menu, 0, 102, "&Edit"));
    CHECK(Win16_GetMenuItemCount(menu) == 2);
    CHECK(Win16_CheckMenuItem(menu, 101, 0x0008) == false);
    CHECK(Win16_CheckMenuItem(menu, 101, 0x0000) == true);
    CHECK(Win16_SetMenu(w, menu) && Win16_GetMenu(w) == menu);
    CHECK(Win16_RemoveMenu(menu, 0, 0));
    CHECK(Win16_GetMenuItemCount(menu) == 1);
    CHECK(Win16_DestroyMenu(menu));

    // Dialog item text + stub Win16_DialogBox.
    Win16_SetDlgItemText(w, 1001, "hello");
    char dt[32];
    CHECK(Win16_GetDlgItemText(w, 1001, dt, sizeof dt) == 5);
    CHECK(Win16_GetDlgItem(w, 1001) != 0);
    CHECK(Win16_DialogBox(0, "ABOUT", w, NULL) == -1);
    CHECK(Win16_DialogBox_by_id(0, 100, w, NULL) == -1);

    // Message queue / timer / keyboard / cursor.
    Win16Msg m; Win16Msg_init(&m); m.hwnd = w; m.message = 0x0111;  // WM_COMMAND
    shim_post_message(&m);
    Win16Msg out; Win16Msg_init(&out);
    CHECK(Win16_PeekMessage(&out, 0, 0, 0, 0) && out.message == 0x0111);
    CHECK(Win16_PeekMessage(&out, 0, 0, 0, 1));
    CHECK(!Win16_PeekMessage(&out, 0, 0, 0, 1));
    CHECK(Win16_SetTimer(w, 1, 100, NULL) == 1);
    CHECK(Win16_KillTimer(w, 1));
    CHECK(!Win16_KillTimer(w, 1));
    shim_set_key_state(0x10, true);  // VK_SHIFT
    CHECK(Win16_GetAsyncKeyState(0x10) == 0x8000);
    CHECK(Win16_GetKeyState(0x11) == 0);
    shim_set_key_state(0x10, false);
    Hcursor cur = Win16_LoadCursor(0, "WORLD0");
    CHECK(cur != 0 && Win16_LoadCursor(0, "WORLD0") == cur);  // cached
    CHECK(Win16_SetCursor(cur) == 0);
    CHECK(Win16_SetCursor(0) == cur);
    CHECK(Win16_GetTickCount() < 60000);

    // GDI objects / DC state / regions.
    Hdc dc = Win16_GetDC(w);
    CHECK(dc != 0);
    CHECK(Win16_GetDeviceCaps(dc, 8) == 1024);   // HORZRES
    CHECK(Win16_GetDeviceCaps(dc, 12) == 8);     // BITSPIXEL
    Hbrush brush = Win16_CreateSolidBrush(0x0000ff);
    Hgdi prev = Win16_SelectObject(dc, Win16_GetStockObject(0));  // WHITE_BRUSH
    /* Hunt 4: stock objects start selected (Win16), so prev is
     * the stock brush itself, not 0 -- returning 0 made the
     * save/restore/delete pattern leak the caller's objects. */
    CHECK(prev == Win16_GetStockObject(0));
    CHECK(Win16_SelectObject(dc, brush) == Win16_GetStockObject(0));
    CHECK(Win16_SelectObject(dc, Win16_GetStockObject(0)) == brush);
    CHECK(Win16_SetBkColor(dc, 0x123456) == 0xffffff);
    CHECK(Win16_SetBkColor(dc, 0) == 0x123456);
    int saved = Win16_SaveDC(dc);
    CHECK(saved >= 1);
    Win16_SetTextColor(dc, 0xff0000);
    CHECK(Win16_RestoreDC(dc, saved));
    Hrgn rgn = Win16_CreateRectRgn(0, 0, 100, 100);
    Win16Rect inside = {10, 10, 20, 20}, outside = {200, 200, 210, 210};
    CHECK(Win16_RectInRegion(rgn, &inside));
    CHECK(!Win16_RectInRegion(rgn, &outside));
    CHECK(Win16_DeleteObject(rgn));
    CHECK(Win16_DeleteObject(brush));
    CHECK(Win16_GetStockObject(13) != 0);  // SYSTEM_FONT
    CHECK(Win16_GetStockObject(13) == Win16_GetStockObject(13));
    Win16TextMetric tm; Win16TextMetric_init(&tm);
    CHECK(Win16_GetTextMetrics(dc, &tm) && tm.height == 16);
    CHECK(Win16_ReleaseDC(w, dc) == 1);
    CHECK(Win16_DestroyWindow(w));

    // Metrics / colours / rect math / misc stubs.
    CHECK(Win16_GetSystemMetrics(0) == 1024 && Win16_GetSystemMetrics(1) == 768);
    shim_set_screen_size(800, 600);
    CHECK(Win16_GetSystemMetrics(0) == 800);
    shim_set_screen_size(1024, 768);
    Win16Rect a = {0, 0, 100, 100}, b = {50, 50, 150, 150}, inter = {0};
    CHECK(Win16_IntersectRect(&inter, &a, &b));
    CHECK(inter.left == 50 && inter.right == 100);
    CHECK(Win16_EqualRect(&a, &a) && !Win16_EqualRect(&a, &b));
    CHECK(Win16_MessageBox(0, "hi", "cap", 0) == 1);
    CHECK(Win16_OpenSound() == 0);
    Win16_CloseSound();
    CHECK(Win16_StartSound() == 0);
    CHECK(Win16_DOS3Call() == false);       // documented unimplemented
    CHECK(Win16_GetDOSEnvironment() == NULL);
    CHECK(kAhShift == 3 && kAhIncr == 8);

    // Logging/counting actually happened.
    CHECK(shim_call_count("GlobalAlloc") == 1);
    CHECK(shim_total_calls() > 100);
    CHECK(log_lines > 100);

    // ===== session 4: software surface backend =====
    shim_reset();
    shim_set_manual_time(1000);
    CHECK(Win16_GetTickCount() == 1000);
    shim_advance_time(250);
    CHECK(Win16_GetTickCount() == 1250 && shim_now_ms() == 1250);

    Win16WndClass wc4; Win16WndClass_init(&wc4);
    wc4.class_name = "BackendMain";
    wc4.proc = &test_wndproc;
    wc4.background = Win16_CreateSolidBrush(0x00ff0000);  // COLORREF blue
    CHECK(Win16_RegisterClass(&wc4) != 0);
    SL_VEC_CLEAR(seen_msgs);
    Hwnd bw = Win16_CreateWindow("BackendMain", "Backend", 0x10000000L, 10, 10, 100, 80, 0, 0, 0, NULL);
    CHECK(bw != 0);
    CHECK(seen_msgs.size != 0 && seen_msgs.data[0] == kWmCreate);
    const Win16Surface* surf = shim_window_surface(bw);
    CHECK(surf && surf->width == 100 && surf->height == 80);
    CHECK(px(surf, 0, 0) == 0xff0000ffu);  // blue background
    CHECK(Win16_WindowFromPoint((Win16Point){15, 15}) == bw);
    CHECK(Win16_WindowFromPoint((Win16Point){500, 500}) == 0);

    Hdc bdc = Win16_GetDC(bw);
    CHECK(bdc != 0 && shim_dc_surface(bdc) == surf);
    Hbrush red = Win16_CreateSolidBrush(0x000000ff);  // COLORREF red
    Win16Rect rr = {2, 2, 6, 6};
    CHECK(Win16_FillRect(bdc, &rr, red) == 1);
    CHECK(px(surf, 3, 3) == 0xffff0000u);
    CHECK(px(surf, 6, 6) == 0xff0000ffu);
    Win16_InvertRect(bdc, &rr);
    CHECK(px(surf, 3, 3) == 0xff00ffffu);  // red inverted = cyan
    CHECK(Win16_PatBlt(bdc, 10, 10, 4, 4, kRopBlackness));
    CHECK(px(surf, 11, 11) == 0xff000000u);
    CHECK(Win16_PatBlt(bdc, 10, 10, 4, 4, kRopWhiteness));
    CHECK(px(surf, 11, 11) == 0xffffffffu);
    Win16_SelectObject(bdc, red);
    CHECK(Win16_PatBlt(bdc, 20, 10, 2, 2, kRopPatCopy));
    CHECK(px(surf, 20, 10) == 0xffff0000u);
    // Clip rect limits drawing.
    CHECK(Win16_IntersectClipRect(bdc, 0, 0, 5, 80) == 2);
    Win16Rect wide = {0, 20, 50, 24};
    Win16_FillRect(bdc, &wide, red);
    CHECK(px(surf, 4, 21) == 0xffff0000u);
    CHECK(px(surf, 6, 21) == 0xff0000ffu);
    CHECK(Win16_SelectClipRgn(bdc, 0) == 2);

    // Memory DC + bitmap + Win16_BitBlt ROPs.
    Hdc mdc = Win16_CreateCompatibleDC(bdc);
    Hbitmap bmp = Win16_CreateCompatibleBitmap(mdc, 4, 4);
    Hgdi default_bmp = Win16_SelectObject(mdc, bmp);
    CHECK(default_bmp != 0 && default_bmp != bmp);
    Hbrush green = Win16_CreateSolidBrush(0x0000ff00);
    Win16Rect all4 = {0, 0, 4, 4};
    Win16_FillRect(mdc, &all4, green);
    CHECK(Win16_DeleteObject(bmp) == false);  // selected into a DC
    CHECK(Win16_BitBlt(bdc, 30, 10, 4, 4, mdc, 0, 0, kRopSrcCopy));
    CHECK(px(surf, 31, 11) == 0xff00ff00u);
    CHECK(Win16_BitBlt(bdc, 30, 10, 4, 4, mdc, 0, 0, kRopSrcInvert));
    CHECK(px(surf, 31, 11) == 0xff000000u);  // SRCINVERT: green^green=black
    Win16_SelectObject(mdc, default_bmp);
    CHECK(Win16_DeleteObject(bmp));

    // Win16_SetDIBitsToDevice: 8bpp, bottom-up, palette black/red.
    {
        unsigned char dib[40 + 8 + 8] = {0};
        dib[0] = 40; dib[4] = 2; dib[8] = 2; dib[32] = 2;  // clrUsed
        dib[12] = 1; dib[14] = 8;            // planes, bpp
        dib[40 + 4 + 2] = 255;               // palette[1] = red (BGRA)
        unsigned char bits[8] = {1, 0, 0, 0, 0, 1, 0, 0};  // bottom, top
        CHECK(Win16_SetDIBitsToDevice(bdc, 40, 10, 2, 2, 0, 0, 0, 2, bits, dib, 0) == 2);
        CHECK(px(surf, 40, 10) == 0xff000000u);  // top-left black
        CHECK(px(surf, 41, 10) == 0xffff0000u);  // top-right red
        CHECK(px(surf, 40, 11) == 0xffff0000u);  // bottom-left red
        Hbitmap dbmp = Win16_CreateDIBitmap(bdc, dib, 4, bits, dib, 0);
        CHECK(dbmp != 0);
        Win16_SelectObject(mdc, dbmp);
        CHECK(px(shim_dc_surface(mdc), 1, 0) == 0xffff0000u);
        Win16_SelectObject(mdc, default_bmp);
        CHECK(Win16_DeleteObject(dbmp));
    }
    // 24bpp DIB, 1x1 blue.
    {
        unsigned char dib[40] = {0};
        dib[0] = 40; dib[4] = 1; dib[8] = 1; dib[12] = 1; dib[14] = 24;
        unsigned char bits[4] = {255, 0, 0, 0};  // BGR
        CHECK(Win16_SetDIBitsToDevice(bdc, 44, 10, 1, 1, 0, 0, 0, 1, bits, dib, 0) == 1);
        CHECK(px(surf, 44, 10) == 0xff0000ffu);
    }
    Win16_DeleteDC(mdc);

    // Win16_TextOut placeholder glyphs + extent; Win16_LineTo; Win16_ScrollWindow.
    Win16_SetTextColor(bdc, 0x000000);
    Win16_SetBkColor(bdc, 0xffffff);
    Win16_SetBkMode(bdc, 2);
    CHECK(Win16_TextOut(bdc, 50, 30, "A", 1));
    int dark = 0;
    for (int y = 30; y < 46; ++y)
        for (int x = 50; x < 58; ++x)
            if (px(surf, x, y) == 0xff000000u) ++dark;
    CHECK(dark > 5);
    CHECK(px(surf, 50, 30) == 0xffffffffu);  // opaque bk cell corner
    CHECK(Win16_GetTextExtent(bdc, "ABC", 3) == (16u << 16 | 24u));
    Hpen pen = Win16_CreatePen(0, 1, 0x000000ff);
    Win16_SelectObject(bdc, pen);
    Win16_MoveTo(bdc, 60, 50);
    CHECK(Win16_LineTo(bdc, 64, 54));
    CHECK(px(surf, 62, 52) == 0xffff0000u);
    DWord before_scroll = px(surf, 3, 3);
    Win16_ScrollWindow(bw, 1, 0, NULL, NULL);
    CHECK(px(surf, 4, 3) == before_scroll);

    // Palette: create/select/realize + PALETTEINDEX brush.
    {
        unsigned char logpal[4 + 8] = {0, 3, 2, 0,
                                       255, 0, 0, 0, 0, 255, 0, 0};
        Hpalette pal = Win16_CreatePalette(logpal);
        CHECK(pal != 0);
        Win16_SelectPalette(bdc, pal, false);
        CHECK(Win16_RealizePalette(bdc) == 2);
        {
            Win16PaletteEntryVec sys_pal = shim_system_palette();
            CHECK(sys_pal.size == 2);
            SL_VEC_FREE(sys_pal);
            Win16PaletteEntryVec dc_pal = shim_dc_palette(bdc);
            CHECK(dc_pal.data[1].g == 255);
            SL_VEC_FREE(dc_pal);
        }
        Hbrush pal_brush = Win16_CreateSolidBrush(0x01000001);  // index 1
        Win16Rect pr = {70, 10, 74, 14};
        Win16_FillRect(bdc, &pr, pal_brush);
        CHECK(px(surf, 71, 11) == 0xff00ff00u);
        Win16_DeleteObject(pal_brush);
    }
    {
        int elem = 5;
        DWord col = 0x00112233;
        Win16_SetSysColors(1, &elem, &col);
        CHECK(Win16_GetSysColor(5) == 0x00112233u);
    }
    // Win16_GetObject layouts.
    {
        Win16LogBrush lb = {0};
        CHECK(Win16_GetObject(red, sizeof lb, &lb) == (int)sizeof lb);
        CHECK(lb.color == 0x000000ffu);
        Win16LogPen lp = {0};
        CHECK(Win16_GetObject(pen, sizeof lp, &lp) == (int)sizeof lp);
        CHECK(lp.width == 1 && lp.color == 0x000000ffu);
        CHECK(Win16_GetObject(red, 0, NULL) == (int)sizeof(Win16LogBrush));
    }
    Win16_ReleaseDC(bw, bdc);

    // Message routing: post/peek/get/dispatch/send/translate/quit.
    while (Win16_PeekMessage(&out, 0, 0, 0, 1)) {}
    CHECK(Win16_PostMessage(bw, kWmCommand, 99, 0));
    CHECK(Win16_PeekMessage(&out, 0, 0, 0, 0) && out.w_param == 99);
    CHECK(Win16_GetMessage(&out, 0, 0, 0));
    CHECK(Win16_DispatchMessage(&out) == 7);
    CHECK(Win16_SendMessage(bw, kWmCommand, 1, 0) == 7);
    Win16Msg key; Win16Msg_init(&key);
    key.hwnd = bw; key.message = kWmKeyDown; key.w_param = 'A';
    CHECK(Win16_TranslateMessage(&key));
    // Session 5: shift-aware translation -- VK 'A' unshifted is 'a'.
    CHECK(Win16_GetMessage(&out, 0, 0, 0) && out.message == kWmChar &&
          out.w_param == 'a');
    Win16_PostQuitMessage(5);
    CHECK(Win16_GetMessage(&out, 0, 0, 0) == false && out.w_param == 5);
    CHECK(Win16_GetMessage(&out, 0, 0, 0) == false);  // non-blocking empty

    // Timers on the manual clock: due, dispatch, coalescing, kill.
    timer_count = 0;
    CHECK(Win16_SetTimer(bw, 9, 100, &test_timerproc) == 9);
    shim_advance_time(99);
    CHECK(!Win16_PeekMessage(&out, bw, kWmTimer, kWmTimer, 0));
    shim_advance_time(1);
    CHECK(Win16_PeekMessage(&out, bw, kWmTimer, kWmTimer, 1));
    CHECK(Win16_DispatchMessage(&out) == 0 && timer_count == 1);
    shim_advance_time(1000);  // 10 periods -> one coalesced message
    CHECK(shim_queue_size() == 1);
    while (Win16_PeekMessage(&out, 0, 0, 0, 1)) {}
    CHECK(Win16_KillTimer(bw, 9));
    shim_advance_time(500);
    CHECK(shim_queue_size() == 0);

    // Win16_UpdateWindow dispatches WM_PAINT only when invalid.
    paint_count = 0;
    Win16_InvalidateRect(bw, NULL, false);
    Win16_UpdateWindow(bw);
    CHECK(paint_count == 1);
    Win16_UpdateWindow(bw);
    CHECK(paint_count == 1);
    // Win16_DefWindowProc WM_CLOSE destroys.
    Hwnd temp_w = Win16_CreateWindow("BackendMain", "Temp", 0, 0, 0, 10, 10, 0, 0, 0, NULL);
    CHECK(Win16_DefWindowProc(temp_w, kWmClose, 0, 0) == 0);
    CHECK(!Win16_IsWindow(temp_w));

    // Profile INI persistence across reset.
    const char* ini = "shim_test_profile.ini";
    remove(ini);
    shim_set_profile_path(ini);
    CHECK(Win16_WriteProfileString("SimLife", "Speed", "3"));
    CHECK(Win16_WriteProfileString("Sound", "On", "1"));
    char pbuf[32];
    CHECK(Win16_GetProfileString("simlife", "speed", "x", pbuf, sizeof pbuf) == 1);
    CHECK(strcmp(pbuf, "3") == 0);
    shim_reset();
    CHECK(Win16_GetProfileInt("SimLife", "Speed", 7) == 7);  // path cleared
    shim_set_profile_path(ini);
    CHECK(Win16_GetProfileInt("SimLife", "Speed", 7) == 3);
    CHECK(Win16_GetProfileInt("Sound", "On", 0) == 1);
    CHECK(Win16_WriteProfileString("SimLife", "Speed", NULL));
    CHECK(Win16_GetProfileInt("SimLife", "Speed", 7) == 7);
    shim_reset();
    remove(ini);

    // File root + DOS path mapping (backslash, case).
    remove_tree("shim_test_data");
    sl_test_mkdir("shim_test_data");
    sl_test_mkdir("shim_test_data/SOUND");
    sl_write_file("shim_test_data/SOUND/X.MID",
                  (const uint8_t *)"MThd", 4);
    shim_set_file_root("shim_test_data");
    {
        SlString mapped = shim_map_path("sound\\x.mid");
        /* Case-sensitive FS: resolver rewrites to on-disk X.MID.
         * Case-insensitive FS (NTFS/Wine): as-typed path exists and
         * is returned unchanged. Either proves the mapping resolves. */
        CHECK(strstr(sl_string_cstr(&mapped), "X.MID") != NULL ||
              strstr(sl_string_cstr(&mapped), "x.mid") != NULL);
        sl_string_free(&mapped);
    }
    Hfile mf = _lopen("sound\\x.mid", 0);
    CHECK(mf >= 0);
    char mbuf[5] = {0};
    CHECK(_lread(mf, mbuf, 4) == 4 && memcmp(mbuf, "MThd", 4) == 0);
    _lclose(mf);
    CHECK(_lopen("sound\\missing.mid", 0) == -1);

    // Memory flags / lock counts / wire / discard.
    Hglobal mg = Win16_GlobalAlloc(0x0042, 32);  // MOVEABLE|ZEROINIT
    void* mp1 = Win16_GlobalLock(mg);
    CHECK(mp1 != NULL && Win16_GlobalLock(mg) == mp1);
    CHECK((Win16_GlobalFlags(mg) & 0x00ff) == 2);
    CHECK(Win16_GlobalUnlock(mg) == true);
    CHECK(Win16_GlobalUnlock(mg) == false);
    CHECK(Win16_GlobalPageLock(mg) && Win16_GlobalPageUnlock(mg));
    CHECK(Win16_GlobalWire(mg) == mp1);
    CHECK(Win16_GlobalUnWire(mg));
    CHECK(Win16_GlobalLRUNewest(mg) == mg);
    mg = Win16_GlobalReAlloc(mg, 0, 0x0042);
    CHECK(Win16_GlobalSize(mg) == 0 && Win16_GlobalLock(mg) == NULL);
    mg = Win16_GlobalReAlloc(mg, 16, 0x0042);
    CHECK(Win16_GlobalSize(mg) == 16 && Win16_GlobalLock(mg) != NULL);
    Win16_GlobalUnlock(mg);
    CHECK(Win16_GlobalFree(mg) == 0);

    // Dialog-item control messages + Win16_DlgDirList/Select.
    Hwnd dlgw = Win16_CreateWindow("BackendMain", "Dlg", 0, 0, 0, 50, 50, 0, 0, 0, NULL);
#define lp_of(s_) ((Win16_Long)(uintptr_t)(s_))
    CHECK(Win16_SendDlgItemMessage(dlgw, 101, 0x0180, 0, lp_of("alpha")) == 0);
    CHECK(Win16_SendDlgItemMessage(dlgw, 101, 0x0180, 0, lp_of("beta")) == 1);
    CHECK(Win16_SendDlgItemMessage(dlgw, 101, 0x018b, 0, 0) == 2);
    CHECK(Win16_SendDlgItemMessage(dlgw, 101, 0x0186, 1, 0) == 1);
    char item_buf[32] = {0};
    CHECK(Win16_SendDlgItemMessage(dlgw, 101, 0x0189, 1, lp_of(item_buf)) == 4);
    CHECK(strcmp(item_buf, "beta") == 0);
    Win16_SendDlgItemMessage(dlgw, 102, 0x00f1, 1, 0);  // BM_SETCHECK
    CHECK(Win16_SendDlgItemMessage(dlgw, 102, 0x00f0, 0, 0) == 1);
    char spec[] = "SOUND\\*.MID";
    CHECK(Win16_DlgDirList(dlgw, spec, 103, 104, 0) == 1);
    char sel_buf[64] = {0};
    CHECK(Win16_DlgDirSelect(dlgw, sel_buf, 103));
    CHECK(strcmp(sel_buf, "X.MID") == 0);
    remove_tree("shim_test_data");
    shim_set_file_root("");
    {
        SlString mapped = shim_map_path("/nonexistent-xyz/file.bin");
        CHECK(sl_string_eq(&mapped, "/nonexistent-xyz/file.bin"));
        sl_string_free(&mapped);
    }

    // Win16_DialogBox runs the proc to Win16_EndDialog; null proc still -1.
    CHECK(Win16_DialogBox(0, "ABOUT", dlgw, &test_dlgproc) == 42);
    CHECK(Win16_DialogBox(0, "ABOUT", dlgw, NULL) == -1);

    // Accelerators + popup choice post WM_COMMAND.
    Haccel accel = Win16_LoadAccelerators(0, "ACCELERATORTABLE");
    shim_register_accelerator(accel, 'S', 777, true, false, false);
    Win16Msg skey; Win16Msg_init(&skey);
    skey.hwnd = dlgw; skey.message = kWmKeyDown; skey.w_param = 'S';
    CHECK(Win16_TranslateAccelerator(dlgw, accel, &skey) == 0);
    shim_set_key_state(0x11, true);  // VK_CONTROL
    CHECK(Win16_TranslateAccelerator(dlgw, accel, &skey) == 1);
    shim_set_key_state(0x11, false);
    CHECK(Win16_GetMessage(&out, 0, 0, 0) && out.message == kWmCommand &&
          out.w_param == 777);
    Hmenu pop = Win16_CreatePopupMenu();
    Win16_AppendMenu(pop, 0, 555, "Pick");
    shim_set_popup_choice(555);
    CHECK(Win16_TrackPopupMenu(pop, 0, 0, 0, 0, dlgw, NULL));
    CHECK(Win16_GetMessage(&out, 0, 0, 0) && out.w_param == 555);
    CHECK(!Win16_TrackPopupMenu(pop, 0, 0, 0, 0, dlgw, NULL));

    // Backend hooks: message box / beep / fatal / sound voices.
    ShimMessageBoxHandler mb_handler;
    mb_handler.fn = message_box_two; mb_handler.ctx = NULL;
    shim_set_message_box_handler(mb_handler);
    CHECK(Win16_MessageBox(0, "pick", "cap", 0) == 2);
    {
        SlString last = shim_last_message_box_text();
        CHECK(sl_string_eq(&last, "pick"));
        sl_string_free(&last);
    }
    int beeps = 0;
    CountCtx beep_ctx; beep_ctx.counter = &beeps;
    ShimBeepHandler beep_handler;
    beep_handler.fn = count_beep; beep_handler.ctx = &beep_ctx;
    shim_set_beep_handler(beep_handler);
    Win16_MessageBeep(0);
    CHECK(beeps == 1);
    int fatal_code = -1;
    CountCtx fatal_ctx; fatal_ctx.counter = &fatal_code;
    ShimFatalHandler fatal_handler;
    fatal_handler.fn = record_fatal; fatal_handler.ctx = &fatal_ctx;
    shim_set_fatal_handler(fatal_handler);
    Win16_FatalExit(9);
    CHECK(fatal_code == 9 && shim_last_fatal_code() == 9);
    Win16VoiceNoteVec heard = {0};
    HeardCtx heard_ctx; heard_ctx.heard = &heard;
    ShimSoundHandler sound_handler;
    sound_handler.fn = record_sound; sound_handler.ctx = &heard_ctx;
    shim_set_sound_handler(sound_handler);
    CHECK(Win16_OpenSound() == 0);
    CHECK(Win16_SetVoiceQueueSize(1, 256) == 0);
    CHECK(Win16_SetVoiceNote(1, 60, 10, 0) == 0);
    CHECK(Win16_SetVoiceNote(1, 64, 10, 1) == 0);
    CHECK(Win16_StartSound() == 0);
    CHECK(heard.size == 2 && heard.data[0].value == 60);
    {
        Win16VoiceNoteVec notes = shim_voice_notes(1);
        CHECK(notes.size == 2);
        SL_VEC_FREE(notes);
    }
    Win16_CloseSound();
    {
        Win16VoiceNoteVec notes = shim_voice_notes(1);
        CHECK(notes.size == 0);
        SL_VEC_FREE(notes);
    }
    SL_VEC_FREE(heard);
    Win16_DestroyWindow(dlgw);
    Win16_DestroyWindow(bw);

    // ===== session 4: sound decode (synthetic vectors) =====
    {
        // Delta table: [0]=-10 [1]=+5 [2]=+20 [15]=+100, rest 0.
        SlBytes payload; sl_bytes_init(&payload);
        sl_bytes_resize(&payload, 16);
        payload.data[0] = (uint8_t)-10;
        payload.data[1] = 5;
        payload.data[2] = 20;
        payload.data[15] = 100;
        {
            static const uint8_t tail[4] = {0x12, 0x21, 0x0f, 0xff};
            sl_bytes_append(&payload, tail, 4);
        }
        // acc: 128 -(+5)->133 -(+20)->153 -(+20)->173 -(+5)->178
        //      -(-10)->168 -(+100)->12 (wrap) -(+100)->112 ->212
        SoundDecodeResult r = decode_dpcm_type5(
            sound_byte_span_bytes(&payload), 8000);
        CHECK(r.ok && r.pcm.sample_rate == 8000 && r.pcm.channels == 1);
        const uint8_t want_u8[] = {133, 153, 173, 178,
                                        168, 12, 112, 212};
        CHECK(r.u8.size == 8 &&
              memcmp(r.u8.data, want_u8, 8) == 0);
        CHECK(r.pcm.samples.data[0] == (133 - 128) * 256);
        CHECK(r.pcm.samples.data[5] == (12 - 128) * 256);
        SoundDecodeResult def = decode_dpcm_type5(
            sound_byte_span_bytes(&payload), 0);
        CHECK(def.ok && def.pcm.sample_rate == kDefaultRate);
        {
            uint8_t zeros[10] = {0};
            SoundDecodeResult bad = decode_dpcm_type5(
                sound_byte_span(zeros, sizeof zeros), 0);
            CHECK(!bad.ok);
            SoundDecodeResult_free(&bad);
        }
        SoundDecodeResult_free(&r);
        SoundDecodeResult_free(&def);
        sl_bytes_free(&payload);
    }
    {
        // Format-2 snd: 0002 0000 0001 8050 0000 <off=14> header+data.
        static const uint8_t p_init[] = {
            0x00, 0x02, 0x00, 0x00, 0x00, 0x01, 0x80, 0x50,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x0e,
            0, 0, 0, 0,              // samplePtr
            0, 0, 0, 4,              // length
            0x2b, 0x77, 0x00, 0x00,  // rate 11127.0 Fixed
            0, 0, 0, 0, 0, 0, 0, 4,  // loops
            0x00, 60,                // encode, baseFreq
            0x80, 0xff, 0x00, 0x40}; // samples
        SlBytes p; sl_bytes_init(&p);
        sl_bytes_append(&p, p_init, sizeof p_init);
        SoundDecodeResult r = decode_snd_type51(
            sound_byte_span_bytes(&p));
        CHECK(r.ok && !r.offset_corrected && r.trailing_bytes == 0);
        CHECK(r.pcm.sample_rate == 11127 && PcmBuffer_frames(&r.pcm) == 4);
        CHECK(r.pcm.samples.data[0] == 0);
        CHECK(r.pcm.samples.data[1] == (255 - 128) * 256);
        CHECK(r.pcm.samples.data[2] == (0 - 128) * 256);
        // Trailing bytes tolerated and reported.
        sl_bytes_push(&p, 0x80);
        sl_bytes_push(&p, 0x80);
        SoundDecodeResult rt = decode_snd_type51(
            sound_byte_span_bytes(&p));
        CHECK(rt.ok && rt.trailing_bytes == 2 && PcmBuffer_frames(&rt.pcm) == 4);
        // Wrong command offset (disc idx-17 shape) corrected+flagged.
        p.data[13] = 20;
        SoundDecodeResult rc = decode_snd_type51(
            sound_byte_span_bytes(&p));
        CHECK(rc.ok && rc.offset_corrected && PcmBuffer_frames(&rc.pcm) == 4);
        SoundDecodeResult_free(&r);
        SoundDecodeResult_free(&rt);
        SoundDecodeResult_free(&rc);
        sl_bytes_free(&p);
    }
    {
        // Format-1 snd: 0001 0001 0005 <init> 0001 8051 0000 <off=20>.
        static const uint8_t p_init[] = {
            0x00, 0x01, 0x00, 0x01, 0x00, 0x05, 0x00, 0x00, 0x00, 0xa0,
            0x00, 0x01, 0x80, 0x51, 0x00, 0x00, 0x00, 0x00, 0x00, 0x14,
            0, 0, 0, 0, 0, 0, 0, 2,
            0x15, 0xbb, 0x80, 0x00,  // 5563.5 Hz
            0, 0, 0, 0, 0, 0, 0, 2, 0x00, 60, 0x80, 0xc0};
        SlBytes p; sl_bytes_init(&p);
        sl_bytes_append(&p, p_init, sizeof p_init);
        SoundDecodeResult r = decode_snd_type51(
            sound_byte_span_bytes(&p));
        CHECK(r.ok && PcmBuffer_frames(&r.pcm) == 2);
        CHECK(r.rate_fixed == 0x15bb8000u);
        CHECK(r.pcm.sample_rate == 5564);  // rounded
        CHECK(r.pcm.samples.data[1] == (0xc0 - 128) * 256);
        // Compressed header and garbage are errors, not guesses.
        p.data[20 + 20] = 0xff;
        {
            SoundDecodeResult bad = decode_snd_type51(
                sound_byte_span_bytes(&p));
            CHECK(!bad.ok);
            SoundDecodeResult_free(&bad);
            uint8_t zeros[32] = {0};
            SoundDecodeResult bad2 = decode_snd_type51(
                sound_byte_span(zeros, sizeof zeros));
            CHECK(!bad2.ok);
            SoundDecodeResult_free(&bad2);
        }
        SoundDecodeResult_free(&r);
        sl_bytes_free(&p);
    }
    {
        // WAV serialisation: header fields + round-trip via file.
        PcmBuffer pcm; PcmBuffer_init(&pcm);
        pcm.sample_rate = 8000;
        pcm.channels = 1;
        {
            static const int16_t init_samples[3] = {0, 256, -256};
            for (int i = 0; i < 3; ++i)
                SL_VEC_PUSH(pcm.samples, init_samples[i]);
        }
        SlBytes wav = wav_bytes_pcm16(&pcm);
        CHECK(wav.size == 44 + 6);
        CHECK(memcmp(wav.data, "RIFF", 4) == 0);
        CHECK(memcmp(wav.data + 8, "WAVE", 4) == 0);
        CHECK(wav.data[22] == 1 && wav.data[24] == 0x40 && wav.data[25] == 0x1f);
        CHECK(wav.data[34] == 16);  // bits per sample
        CHECK(write_wav_pcm16("shim_test_tmp.wav", &pcm));
        SlBytes back;
        read_whole_file("shim_test_tmp.wav", &back);
        CHECK(back.size == wav.size &&
              memcmp(back.data, wav.data, wav.size) == 0);
        remove("shim_test_tmp.wav");
        static const uint8_t u8_init[3] = {128, 255, 0};
        SlBytes u8wav = wav_bytes_u8(
            sound_byte_span(u8_init, sizeof u8_init), 4096, 1);
        CHECK(u8wav.size == 44 + 4 && u8wav.data[34] == 8);
        PcmBuffer_free(&pcm);
        sl_bytes_free(&wav);
        sl_bytes_free(&back);
        sl_bytes_free(&u8wav);
    }
    {
        SfxInfo info = {0};
        CHECK(sfx_info_for_id(10000, &info) && info.index == 16 &&
              info.type == 121 && info.reachable);
        CHECK(sfx_info_for_id(10005, &info) && info.index == 21 &&
              !info.reachable);
        CHECK(sfx_info_for_id(10010, &info) && info.index == 26);
        CHECK(!sfx_info_for_id(9999, &info));
    }

    // ===== session 5: input dispatch, dialogs, accelerators, sound =====
    {
        shim_reset();
        shim_set_manual_time(5000);
        // Classification mirrors Win16_MAINWNDPROC routing.
        Win16Msg m; Win16Msg_init(&m);
        m.message = kWmLButtonDown;
        m.w_param = kMkLButton;
        m.l_param = (Win16_Long)((20u << 16) | 10u);
        Win16InputAction a = shim_classify_input(&m);
        CHECK(a.kind == Win16InputActionKind_MouseButton && a.button == 1 &&
              a.down && a.x == 10 && a.y == 20);
        m.message = kWmMouseMove;
        CHECK(shim_classify_input(&m).kind == Win16InputActionKind_MouseProx);
        m.message = kWmCommand; m.w_param = 0xfd03;  // Ctrl+N accel cmd
        CHECK(shim_classify_input(&m).kind == Win16InputActionKind_CommandMenu);
        shim_set_help_mode(true);
        CHECK(shim_classify_input(&m).kind == Win16InputActionKind_CommandHelp);
        shim_set_help_mode(false);
        m.w_param = 0xfda6;
        CHECK(shim_classify_input(&m).kind ==
              Win16InputActionKind_CommandWindow);
        m.w_param = 0xf901;
        CHECK(shim_classify_input(&m).kind == Win16InputActionKind_CommandOther);
        m.message = kWmKeyDown; m.w_param = kVkLeft;
        a = shim_classify_input(&m);
        CHECK(a.kind == Win16InputActionKind_KeyDown && a.vk == kVkLeft);
        m.message = 0x03bd;
        CHECK(shim_classify_input(&m).kind == Win16InputActionKind_Mci);
        shim_set_sound_blaster_message(0x0400);
        m.message = 0x0400;
        CHECK(shim_classify_input(&m).kind ==
              Win16InputActionKind_SoundBlaster);

        // Injection shapes messages and syncs key/cursor state.
        Hwnd iw = Win16_CreateWindow("MAIN", "in", 0x10000000L, 0, 0, 100, 80, 0, 0, 0, NULL);
        shim_inject_mouse(iw, kWmLButtonDown, 7, 9);
        CHECK(Win16_GetAsyncKeyState(kVkLButton) == 0x8000);
        Win16Msg out; Win16Msg_init(&out);
        CHECK(Win16_GetMessage(&out, 0, 0, 0) &&
              out.message == kWmLButtonDown &&
              (out.w_param & kMkLButton) && out.pt.x == 7 && out.pt.y == 9);
        shim_inject_mouse(iw, kWmLButtonUp, 7, 9);
        CHECK(Win16_GetAsyncKeyState(kVkLButton) == 0);
        CHECK(Win16_GetMessage(&out, 0, 0, 0) &&
              out.message == kWmLButtonUp);
        shim_inject_key(iw, kVkShift, true, false);
        shim_inject_key(iw, 'A', true, false);
        Win16ModifierKeys mods = shim_modifier_keys();
        CHECK(mods.shift && mods.command_key && !mods.option_key);
        CHECK(Win16_GetMessage(&out, 0, 0, 0) && out.w_param == kVkShift);
        CHECK(Win16_GetMessage(&out, 0, 0, 0) && out.w_param == 'A');
        // Win16_TranslateMessage honours Shift (and CapsLock toggle).
        Win16Msg key; Win16Msg_init(&key);
        key.hwnd = iw; key.message = kWmKeyDown; key.w_param = 'A';
        CHECK(Win16_TranslateMessage(&key));
        CHECK(Win16_GetMessage(&out, 0, 0, 0) && out.message == kWmChar &&
              out.w_param == 'A');
        shim_inject_key(iw, 'A', false, false);
        shim_inject_key(iw, kVkShift, false, false);
        while (Win16_GetMessage(&out, 0, 0, 0)) {}
        CHECK(Win16_TranslateMessage(&key));
        CHECK(Win16_GetMessage(&out, 0, 0, 0) && out.w_param == 'a');
        shim_set_key_toggle(kVkCapital, true);
        CHECK((Win16_GetKeyState(kVkCapital) & 1) == 1);
        CHECK(Win16_TranslateMessage(&key));
        CHECK(Win16_GetMessage(&out, 0, 0, 0) && out.w_param == 'A');
        shim_set_key_toggle(kVkCapital, false);
        // Win16_MapVirtualKey scan-code table.
        CHECK(Win16_MapVirtualKey(kVkEscape, 1) == 0x01);
        CHECK(Win16_MapVirtualKey(0x01, 0) == kVkEscape);
        CHECK(Win16_MapVirtualKey(kVkLeft, 1) == 0x4b);
        CHECK(Win16_MapVirtualKey('A', 2) == 'A');

        // Game input handler receives classified actions.
        Win16InputActionKind seen_kind = Win16InputActionKind_None;
        ClassifyCtx classify_ctx; classify_ctx.seen_kind = &seen_kind;
        ShimGameInputHandler classify_handler;
        classify_handler.fn = record_input_kind;
        classify_handler.ctx = &classify_ctx;
        shim_set_game_input_handler(classify_handler);
        Win16Msg cmd; Win16Msg_init(&cmd);
        cmd.hwnd = iw; cmd.message = kWmCommand; cmd.w_param = 0xfd05;
        CHECK(shim_dispatch_input(&cmd) == 99);
        CHECK(seen_kind == Win16InputActionKind_CommandMenu);
        {
            ShimGameInputHandler none = {0};
            shim_set_game_input_handler(none);
        }
        Win16_DestroyWindow(iw);
    }
    {
        // Synthetic Win16 dialog template (built here, no disc data):
        // style DS_SETFONT, 3 items: static 101, edit 103, button 1.
        SlBytes t; sl_bytes_init(&t);
#define T_W16(v_)                                                       \
        do {                                                            \
            int v__ = (v_);                                             \
            sl_bytes_push(&t, (uint8_t)v__);                            \
            sl_bytes_push(&t, (uint8_t)(v__ >> 8));                     \
        } while (0)
#define T_W32(v_)                                                       \
        do {                                                            \
            uint32_t w__ = (v_);                                        \
            T_W16((int)w__);                                            \
            T_W16((int)(w__ >> 16));                                    \
        } while (0)
#define T_SZ(s_)                                                        \
        do {                                                            \
            const char *s__ = (s_);                                     \
            while (*s__) sl_bytes_push(&t, (uint8_t)*s__++);            \
            sl_bytes_push(&t, 0);                                       \
        } while (0)
#define T_ITEM(x_, y_, cx_, cy_, id_, style_, atom_, text_)             \
        do {                                                            \
            T_W16(x_); T_W16(y_); T_W16(cx_); T_W16(cy_);               \
            T_W16(id_); T_W32(style_);                                  \
            sl_bytes_push(&t, (uint8_t)(atom_));                        \
            T_SZ(text_);                                                \
            sl_bytes_push(&t, 0);                                       \
        } while (0)
        T_W32(0x90c800c0u); sl_bytes_push(&t, 3);  // style, cdit
        T_W16(100); T_W16(30); T_W16(150); T_W16(90);
        sl_bytes_push(&t, 0); sl_bytes_push(&t, 0); T_SZ("TestDlg");
        T_W16(8); T_SZ("MS Sans Serif");
        T_ITEM(5, 5, 35, 10, 101, 0x50020000u, 0x82, "Name");
        T_ITEM(45, 5, 100, 12, 103, 0x50810080u, 0x81, "");
        T_ITEM(83, 60, 40, 14, 1, 0x50010001u, 0x80, "OK");
#undef T_W16
#undef T_W32
#undef T_SZ
#undef T_ITEM
        Win16DialogParseResult parsed = shim_parse_dialog_template(
            shim_byte_span(t.data, t.size));
        CHECK(parsed.ok && parsed.dialog.items.size == 3);
        CHECK(sl_string_eq(&parsed.dialog.caption, "TestDlg") &&
              parsed.dialog.font_points == 8);
        CHECK(parsed.dialog.items.data[0].id == 101 &&
              parsed.dialog.items.data[0].class_atom == 0x82 &&
              sl_string_eq(&parsed.dialog.items.data[0].text, "Name"));
        CHECK(parsed.dialog.bytes_consumed == t.size);
        // Truncation is an error, not a crash.
        {
            Win16DialogParseResult bad = shim_parse_dialog_template(
                shim_byte_span(t.data, 20));
            CHECK(!bad.ok);
            Win16DialogParseResult_free(&bad);
        }
        CHECK(shim_register_dialog_template_by_id(
            300, shim_byte_span(t.data, t.size)));
        sl_string_clear(&dlg_seen_text); dlg_seen_item = 0;
        CHECK(Win16_DialogBox_by_id(0, 300, 0, &test_template_dlgproc) == 7);
        CHECK(sl_string_eq(&dlg_seen_text, "Name") &&
              dlg_seen_item != 0);
        CHECK(shim_dialog_box_indirect_bytes(
                  shim_byte_span(t.data, t.size), 0,
                  &test_template_dlgproc) == 7);
        Win16DialogParseResult_free(&parsed);
        sl_bytes_free(&t);

        // Accelerator table bytes: Ctrl+N -> 0xfd03, Shift+. -> 0xfd13
        // (last), matching the disc table's encoding.
        Haccel accel = Win16_LoadAccelerators(0, "TESTACCEL");
        static const uint8_t at[] = {0x09, 'N', 0, 0x03, 0xfd,
                                     0x85, '.', 0, 0x13, 0xfd};
        CHECK(shim_register_accelerator_table(
                  accel, shim_byte_span(at, sizeof at)) == 2);
        CHECK(shim_accelerator_count(accel) == 2);
        CHECK(shim_register_accelerator_table(
                  accel, shim_byte_span(at, 3)) == -1);
        Win16Msg key; Win16Msg_init(&key);
        key.message = kWmKeyDown; key.w_param = 'N';
        CHECK(Win16_TranslateAccelerator(0, accel, &key) == 0);
        shim_set_key_state(kVkControl, true);
        CHECK(Win16_TranslateAccelerator(0, accel, &key) == 1);
        shim_set_key_state(kVkControl, false);
        Win16Msg out; Win16Msg_init(&out);
        CHECK(Win16_GetMessage(&out, 0, 0, 0) && out.message == kWmCommand &&
              out.w_param == 0xfd03 && (out.l_param >> 16) == 1);
    }
    {
        // Sound player / sinks / limiter / voice notes.
        MemorySink sink; MemorySink_init(&sink, 8000, 1);
        SoundPlayer player;
        SoundPlayer_init(&player, MemorySink_as_sink(&sink));
        PcmBuffer pcm; PcmBuffer_init(&pcm);
        pcm.sample_rate = 8000; pcm.channels = 1;
        SL_VEC_RESIZE(pcm.samples, 800);
        for (size_t i = 0; i < pcm.samples.size; ++i)
            pcm.samples.data[i] = 1000;  // 100 ms
        {
            PcmBuffer copy; PcmBuffer_init(&copy);
            PcmBuffer_assign(&copy, &pcm);
            CHECK(SoundPlayer_enqueue(&player, &copy,
                                      SoundPlayMode_Replace));
            PcmBuffer_free(&copy);
        }
        CHECK(SoundPlayer_advance_time_ms(&player, 50) == 400);
        CHECK(SoundPlayer_playing(&player) &&
              SoundPlayer_queued_frames(&player) == 400);
        CHECK(SoundPlayer_advance_time_ms(&player, 100) == 400);
        CHECK(!SoundPlayer_playing(&player));
        {
            PcmBuffer buf = MemorySink_buffer(&sink);
            CHECK(PcmBuffer_frames(&buf) == 800);
            PcmBuffer_free(&buf);
        }
        // Replace mode stops the current sound.
        {
            PcmBuffer copy; PcmBuffer_init(&copy);
            PcmBuffer_assign(&copy, &pcm);
            CHECK(SoundPlayer_enqueue(&player, &copy,
                                      SoundPlayMode_Replace));
            PcmBuffer_free(&copy);
        }
        PcmBuffer short_pcm; PcmBuffer_init(&short_pcm);
        PcmBuffer_assign(&short_pcm, &pcm);
        SL_VEC_RESIZE(short_pcm.samples, 80);
        for (size_t i = 0; i < short_pcm.samples.size; ++i)
            short_pcm.samples.data[i] = -1000;
        CHECK(SoundPlayer_enqueue(&player, &short_pcm,
                                  SoundPlayMode_Replace));
        PcmBuffer_free(&short_pcm);
        CHECK(SoundPlayer_queued_frames(&player) == 80);
        // Queue mode appends; resample 4000 -> 8000 doubles frames.
        PcmBuffer slow; PcmBuffer_init(&slow);
        slow.sample_rate = 4000; slow.channels = 1;
        SL_VEC_RESIZE(slow.samples, 400);
        for (size_t i = 0; i < slow.samples.size; ++i)
            slow.samples.data[i] = 500;
        CHECK(SoundPlayer_enqueue(&player, &slow, SoundPlayMode_Queue));
        PcmBuffer_free(&slow);
        CHECK(SoundPlayer_queued_frames(&player) == 80 + 800);
        SoundPlayer_stop(&player);
        CHECK(!SoundPlayer_playing(&player));
        PcmBuffer_free(&pcm);
        // WAV file sink patches header sizes on close.
        {
            WavFileSink wav;
            WavFileSink_init(&wav, "shim_test_tmp2.wav", 8000, 1);
            CHECK(WavFileSink_ok(&wav));
            int16_t frames[80];
            for (int i = 0; i < 80; ++i) frames[i] = 1234;
            PcmFrameSpan span; span.data = frames; span.size = 80;
            CHECK(WavFileSink_write(&wav, span));
            CHECK(WavFileSink_close(&wav));
            WavFileSink_free(&wav);
        }
        SlBytes back;
        read_whole_file("shim_test_tmp2.wav", &back);
        CHECK(back.size == 44 + 160);
        CHECK(back.data[40] == 160 && back.data[41] == 0);
        sl_bytes_free(&back);
        remove("shim_test_tmp2.wav");
        // Rate limiter: first two play, then 1-in-16.
        SfxRateLimiter limiter; SfxRateLimiter_init(&limiter);
        int played = 0;
        for (int i = 0; i < 18; ++i)
            if (SfxRateLimiter_should_play(&limiter, 10001)) ++played;
        CHECK(played == 3);  // calls 1, 2, 16
        CHECK(SfxRateLimiter_should_play(&limiter, 10000));  // ungated
        CHECK(sfx_rate_for_id(10000, true, 0) == 0x1000);
        CHECK(sfx_rate_for_id(10002, false, 3) == 0x39 + 3);
        CHECK(sfx_rate_for_id(10005, true, 0) == 0);
        CHECK(sfx_rate_for_id(10007, true, 0) == kDefaultRate);
        // Voice notes: 8 units at 120bpm = one quarter = 0.5 s.
        static const VoiceNoteSpec note_spec[1] = {{1, 69, 8, 0}};
        VoiceNoteSpecSpan note_span;
        note_span.data = note_spec; note_span.size = 1;
        PcmBuffer notes = voice_notes_to_pcm(note_span, 8000, 120);
        CHECK(PcmBuffer_frames(&notes) == 4000);
        static const VoiceNoteSpec rest_spec[1] = {{1, 0, 8, 1}};
        VoiceNoteSpecSpan rest_span;
        rest_span.data = rest_spec; rest_span.size = 1;
        PcmBuffer rest = voice_notes_to_pcm(rest_span, 8000, 120);
        CHECK(PcmBuffer_frames(&rest) == 6000);  // dotted
        CHECK(rest.samples.data[0] == 0);
        PcmBuffer_free(&notes);
        PcmBuffer_free(&rest);
        SfxRateLimiter_free(&limiter);
        SoundPlayer_free(&player);
        MemorySink_free(&sink);
    }


    // ===== session 6: game input handlers + dialog rendering =====
    {
        shim_reset();
        shim_set_manual_time(5500);
        SimState sim; SimState_init(&sim);
        sim.gBioEditTool = 1;
        sim.gMapPixelsH = 512;
        sim.gMapPixelsV = 256;
        IntVec applied_tools = {0}, inspected = {0};
        IntVec menu_ids = {0}, help_topics = {0};
        StrVec cheats = {0};
        int ui_events = 0, scrolls = 0;
        InputTestCtx input_ctx;
        input_ctx.applied_tools = &applied_tools;
        input_ctx.inspected = &inspected;
        input_ctx.menu_ids = &menu_ids;
        input_ctx.help_topics = &help_topics;
        input_ctx.cheats = &cheats;
        input_ctx.ui_events = &ui_events;
        input_ctx.scrolls = &scrolls;
        InputHooks hooks; InputHooks_init(&hooks);
        hooks.ui_event.fn = hook_ui_event;
        hooks.ui_event.ctx = &input_ctx;
        hooks.apply_tool.fn = hook_apply_tool;
        hooks.apply_tool.ctx = &input_ctx;
        hooks.inspect_cell.fn = hook_inspect_cell;
        hooks.inspect_cell.ctx = &input_ctx;
        hooks.menu_action.fn = hook_menu_action;
        hooks.menu_action.ctx = &input_ctx;
        hooks.help_topic.fn = hook_help_topic;
        hooks.help_topic.ctx = &input_ctx;
        hooks.cheat.fn = hook_cheat;
        hooks.cheat.ctx = &input_ctx;
        hooks.edit_scroll.fn = hook_edit_scroll;
        hooks.edit_scroll.ctx = &input_ctx;
        GameInputHandler handler;
        GameInputHandler_init(&handler, &sim, &hooks);
        {
            SlString code; sl_string_init(&code);
            sl_string_assign(&code, "test");
            GameInputHandler_set_cheat_codes(&handler, &code, 1);
            sl_string_free(&code);
        }
#define ADD_OBJ(id_, kind_, x_, y_, w_, h_, f24_)                       \
        do {                                                            \
            UiObject o; UiObject_init(&o);                              \
            o.id = (id_); o.kind = (kind_);                             \
            o.rect.left = (int16_t)(x_);                                \
            o.rect.top = (int16_t)(y_);                                 \
            o.rect.right = (int16_t)((x_) + (w_));                      \
            o.rect.bottom = (int16_t)((y_) + (h_));                     \
            o.flags24 = (uint8_t)(f24_);                                \
            GameInputHandler_add_object(&handler, &o);                  \
        } while (0)
        ADD_OBJ(0x001, UiWindowKind_Edit, 0, 0, 512, 256, 0);
        ADD_OBJ(0x404, UiWindowKind_EditRibbon, 0, 0, 20, 20,
                kObjSelectable);
        ADD_OBJ(0x40f, UiWindowKind_EditRibbon, 20, 0, 20, 20,
                kObjSelectable | kObjProx);
        ADD_OBJ(0x415, UiWindowKind_EditRibbon, 40, 0, 20, 20,
                kObjSelectable);
#undef ADD_OBJ
        /* Session 49: foreground pair follows edit mode. */
        GameInputHandler_set_edit_mode(&handler, true);
        HandlerCtx handler_ctx; handler_ctx.handler = &handler;
        ShimGameInputHandler game_handler;
        game_handler.fn = forward_to_handler;
        game_handler.ctx = &handler_ctx;
        shim_set_game_input_handler(game_handler);
#define DISPATCH_NEXT()                                                 \
        do {                                                            \
            Win16Msg out_; Win16Msg_init(&out_);                        \
            CHECK(Win16_GetMessage(&out_, 0, 0, 0));                          \
            shim_dispatch_input(&out_);                                 \
        } while (0)
#define CLICK(x_, y_)                                                   \
        do {                                                            \
            shim_inject_mouse(0, kWmLButtonDown, (x_), (y_));           \
            DISPATCH_NEXT();                                            \
            shim_inject_mouse(0, kWmLButtonUp, (x_), (y_));             \
            DISPATCH_NEXT();                                            \
        } while (0)
#define COMMAND(cmd_)                                                   \
        (dispatch_command(cmd_))
        // Pause button toggles speed deterministically (2 -> 0 -> 2).
        CHECK(handler.state.sim_speed == 2);
        CLICK(10, 10);
        CHECK(handler.state.sim_speed == 0 &&
              handler.state.saved_sim_speed == 2);
        CHECK(GameInputHandler_speed_menu_checked(&handler) == 0x31);
        CLICK(10, 10);
        CHECK(handler.state.sim_speed == 2);
        // Menu speed + pause commands (0xfd36 = speed 4, 0xfd31 pause).
        CHECK(COMMAND(0xfd36) == 1 && handler.state.sim_speed == 4);
        CHECK(GameInputHandler_speed_menu_checked(&handler) == 0x36);
        CHECK(COMMAND(0xfd31) == 1 && handler.state.sim_speed == 0 &&
              handler.state.saved_sim_speed == 4);
        CHECK(COMMAND(0xfd31) == 1 && handler.state.sim_speed == 4);
        // Tool selection writes SimState + str index, then the edit
        // click applies the tool at the computed cell.
        CLICK(30, 10);
        CHECK(sim.gBioEditTool == 0x7d7 &&
              handler.state.edit_tool_str_index == 1);
        CHECK(sim.gTempEditOnBool == -1 && sim.gMoistEditOnBool == 0);
        CLICK(32, 48);
        CHECK(applied_tools.size == 1 && applied_tools.data[0] == 0x7d7);
        CHECK(handler.state.click_cell_num == 2 + 3 * 512);
        // Select tool (0x415) -> same click inspects instead.
        CLICK(50, 10);
        CHECK(sim.gBioEditTool == 1 && sim.gBioSelectEditOnBool == -1);
        CLICK(32, 48);
        CHECK(inspected.size == 1);
        // Prox highlight on mouse move.
        shim_inject_mouse(0, kWmMouseMove, 30, 10);
        DISPATCH_NEXT();
        CHECK(handler.state.prox_object == 0x40f);
        // Arrow keys move the shim cursor by 8 px (_DoKeyDown).
        Win16_SetCursorPos(100, 100);
        shim_inject_key(0, kVkLeft, true, false);
        DISPATCH_NEXT();
        Win16Point pos = {0};
        Win16_GetCursorPos(&pos);
        CHECK(pos.x == 92 && pos.y == 100);
        // Insert acts on the object under the cursor (pause button).
        Win16_SetCursorPos(10, 10);
        shim_inject_key(0, kVkInsert, true, false);
        DISPATCH_NEXT();
        CHECK(handler.state.sim_speed == 0);
        COMMAND(0xfd31);  // resume for later checks
        // Cheat ring: four letters, lowercase without Shift.
        for (int vki = 0; vki < 4; ++vki) {
            int vk = "TEST"[vki];
            shim_inject_key(0, vk, true, false);
            DISPATCH_NEXT();
            shim_inject_key(0, vk, false, false);
            DISPATCH_NEXT();
        }
        CHECK(cheats.size == 1 && sl_string_eq(&cheats.data[0], "test"));
        // Right-button-down toggles help mode, not forwarded; the
        // next menu command becomes a help topic.
        shim_inject_mouse(0, kWmRButtonDown, 5, 5);
        DISPATCH_NEXT();
        CHECK(shim_help_mode());
        CHECK(COMMAND(0xfd03) == 1);
        CHECK(!shim_help_mode() && help_topics.size == 1 &&
              help_topics.data[0] == 0xfd03);
        // Window commands: edit scroll + zoom toggle + stored 0xf9.
        CHECK(COMMAND(0xfda6) == 1 && handler.state.edit_scroll_y == -1 &&
              scrolls == 1);
        CHECK(COMMAND(0xfda5) == 1 && handler.state.zoomed);
        CHECK(COMMAND(0xf942) == 1 && handler.state.stored_f9 == 0x42);
        // _DoCommand menu table + submenu handling.
        CHECK(COMMAND(0xfd51) == 1 && menu_ids.size != 0 &&
              menu_ids.data[menu_ids.size - 1] == 0x888);
        CHECK(menu_do_command_id(0x21, 1) == 0x7d8);
        CHECK(menu_do_command_id(0x21, 4) == -1);
        CHECK(COMMAND(0xf841) == 1 && handler.state.submenu == 1 &&
              menu_ids.data[menu_ids.size - 1] == -1);  // table not lifted: raw report
        CHECK(ui_events >= 8);
        {
            ShimGameInputHandler none = {0};
            shim_set_game_input_handler(none);
        }
#undef DISPATCH_NEXT
#undef CLICK
#undef COMMAND
        GameInputHandler_free(&handler);
        SL_VEC_FREE(applied_tools); SL_VEC_FREE(inspected);
        SL_VEC_FREE(menu_ids); SL_VEC_FREE(help_topics);
        strvec_free(&cheats);
    }
    {
        // Dialog rendering: synthetic template, all control classes.
        Win16DialogTemplate dlg; Win16DialogTemplate_init(&dlg);
        dlg.style = 0x90c800c0u;
        dlg.cx = 160; dlg.cy = 110;
        sl_string_assign(&dlg.caption, "Render &Test");
#define DLG_ITEM(x_, y_, cx_, cy_, id_, style_, atom_, text_)           \
        do {                                                            \
            Win16DialogItemTemplate it;                                 \
            Win16DialogItemTemplate_init(&it);                          \
            it.x = (x_); it.y = (y_); it.cx = (cx_); it.cy = (cy_);     \
            it.id = (id_); it.style = (style_);                         \
            it.class_atom = (atom_);                                    \
            sl_string_assign(&it.text, (text_));                        \
            SL_VEC_PUSH(dlg.items, it);                                 \
        } while (0)
        DLG_ITEM(5, 18, 60, 10, 101, 0x50020000u, 0x82, "&Name");
        DLG_ITEM(70, 18, 80, 12, 103, 0x50810080u, 0x81, "hello");
        DLG_ITEM(5, 36, 70, 12, 104, 0x50010003u, 0x80, "&Check");
        DLG_ITEM(85, 36, 70, 12, 105, 0x50010009u, 0x80, "&Radio");
        DLG_ITEM(5, 52, 70, 30, 106, 0x50010007u, 0x80, "Group");
        DLG_ITEM(85, 52, 65, 30, 107, 0x50810001u, 0x83, "");
        DLG_ITEM(5, 88, 70, 12, 108, 0x50810003u, 0x85, "");
        DLG_ITEM(150, 18, 8, 64, 109, 0x50000001u, 0x84, "");
        DLG_ITEM(110, 88, 40, 14, 1, 0x50010001u, 0x80, "OK");
#undef DLG_ITEM
        Win16DialogRenderOptions opts;
        Win16DialogRenderOptions_init(&opts);
        {
            static const struct {
                int id, check, cursel;
                bool focused;
                const char *items[2];
            } ctl_init[4] = {
                {104, 1, -1, false, {NULL, NULL}},
                {105, 1, -1, false, {NULL, NULL}},
                {107, 0, 1, false, {"one", "two"}},
                {108, 0, 0, true, {"alpha", "beta"}},
            };
            for (int i = 0; i < 4; ++i) {
                Win16DialogControlState ctl;
                Win16DialogControlState_init(&ctl);
                ctl.id = ctl_init[i].id;
                ctl.check = ctl_init[i].check;
                ctl.has_text = false;
                ctl.cursel = ctl_init[i].cursel;
                ctl.focused = ctl_init[i].focused;
                for (int j = 0; j < 2; ++j) {
                    if (!ctl_init[i].items[j]) continue;
                    SlString item; sl_string_init(&item);
                    sl_string_assign(&item, ctl_init[i].items[j]);
                    SL_VEC_PUSH(ctl.items, item);
                }
                SL_VEC_PUSH(opts.controls, ctl);
            }
        }
        Win16Surface surf; Win16Surface_init(&surf);
        render_dialog(&dlg, &opts, &surf);
        CHECK(surf.width == 320 && surf.height == 220);
        CHECK(Win16Surface_at(&surf, 10, 5) == opts.caption_bg);  // title bar
        uint64_t sum1 = surface_checksum(&surf);
        Win16Surface surf2; Win16Surface_init(&surf2);
        render_dialog(&dlg, &opts, &surf2);
        CHECK(surface_checksum(&surf2) == sum1);
        size_t nonface =
            count_not_color(&surf, opts.face);
        CHECK(nonface > 5000);
        // Unchecking changes pixels deterministically.
        opts.controls.data[0].check = 0;
        Win16Surface surf3; Win16Surface_init(&surf3);
        render_dialog(&dlg, &opts, &surf3);
        CHECK(surface_checksum(&surf3) != sum1);
        printf("dialog render: %dx%d nonface=%zu checksum=%016llx\n",
                    surf.width, surf.height, nonface,
                    (unsigned long long)sum1);
        // Pure helpers (DIALOG/BIOLAB/CENSUS).
        CHECK(is_clipboard_full(1) &&
              !is_clipboard_full(0));
        CHECK(is_species_lab(3, 4, 3, 4) &&
              !is_species_lab(3, 4, 3, 5));
        CHECK(status_string_index(0xc100, 0) == 11);
        CHECK(status_string_index(0x2, 0) == 2);
        CHECK(status_string_index(0, 0) == -1);
        CHECK(immediate_status_string_index(0x1, 5) == 12);
        PhenoBucket bucket = pheno_animal_first_bucket(7);
        CHECK(bucket.group == 6 && bucket.sub == 2);
        static const uint8_t ha[3] = {1, 2, 3}, hb[3] = {9, 8, 7};
        CHECK(history_message_present(sl_const_byte_span(ha, 3),
                                      sl_const_byte_span(hb, 3),
                                      2, 8, 200));
        CHECK(!history_message_present(sl_const_byte_span(ha, 3),
                                       sl_const_byte_span(hb, 3),
                                       2, 7, 200));
        CHECK(biomass_slot(10, 5) == 16);
        CHECK(biomass_slot(40, 20) == 11);
        uint64_t total = 5;
        uint32_t selected = 0;
        biomass_accumulate(7, &total, &selected, true);
        CHECK(total == 12 && selected == 7);
        SimState sim; SimState_init(&sim);
        GeneOrderSaved saved; GeneOrderSaved_init(&saved);
        saved.use_alternate_ga = 1;
        saved.meat_gene_order[0] = 9;
        saved.leaf_gene_order[8] = 4;
        saved.num_cross_overs = 3;
        close_gene_order_restore(&sim, &saved, 1);
        CHECK(sim.gUseAlternateGA == 0);  // param != 0 keeps edits
        close_gene_order_restore(&sim, &saved, 0);
        CHECK(sim.gUseAlternateGA == 1 && sim.gMeatGeneOrder[0] == 9 &&
              sim.gLeafGeneOrder[8] == 4 && sim.gNumCrossOvers == 3);
        Win16Surface_free(&surf);
        Win16Surface_free(&surf2);
        Win16Surface_free(&surf3);
        Win16DialogRenderOptions_free(&opts);
        Win16DialogTemplate_free(&dlg);
    }


    // ===== session 7: WINGALF windows + edit tools + census =====
    {
        // Synthetic window: frame + self-anchored button + radio pair.
        SlBytes payload; sl_bytes_init(&payload);
        sl_bytes_resize(&payload, 0x2c + 3 * 4);
#define P_W16(o_, v_)                                                   \
        do {                                                            \
            size_t o__ = (o_); int v__ = (v_);                          \
            payload.data[o__] = (uint8_t)(v__ & 0xff);                  \
            payload.data[o__ + 1] = (uint8_t)((v__ >> 8) & 0xff);       \
        } while (0)
        P_W16(0, 100); P_W16(2, 50); P_W16(4, 300); P_W16(6, 200);
        P_W16(0x0c, 3);
        {
            struct Obj { int rect[4], off[4], anch[4], mode[4];
                         int group, type, f24, f25; };
            static const struct Obj objs[3] = {
                {{100,50,300,200},{100,50,200,150},{0,0,0x400,0x400},{0,0,1,2},0,0,1,0},
                {{110,60,150,80},{10,10,40,20},{0x400,0x400,0x401,0x401},{1,2,1,2},1,13,0x3b,0},
                {{160,60,200,80},{60,10,40,20},{0x400,0x400,0x402,0x402},{1,2,1,2},1,13,0x3b,0},
            };
            for (int oi = 0; oi < 3; ++oi) {
                const struct Obj *o = &objs[oi];
                const size_t base = payload.size;
                sl_bytes_resize(&payload, base + 0x26);
                for (int c = 0; c < 4; ++c) {
                    P_W16(base + (size_t)c * 2, o->rect[c]);
                    P_W16(base + 8 + (size_t)c * 2, o->off[c]);
                    P_W16(base + 0x10 + (size_t)c * 2, o->anch[c]);
                    P_W16(base + 0x18 + (size_t)c * 2, o->mode[c]);
                }
                payload.data[base + 0x20] = (uint8_t)o->group;
                payload.data[base + 0x21] = (uint8_t)o->type;
                P_W16(base + 0x22, 0x26);
                payload.data[base + 0x24] = (uint8_t)o->f24;
                payload.data[base + 0x25] = (uint8_t)o->f25;
            }
        }
        P_W16(0x0e, (int)payload.size);
#undef P_W16
        WingalfWindows all; WingalfWindows_init(&all);
        WindowDef win; WindowDef_init(&win);
        CHECK(parse_window_def(
            4, sl_const_byte_span(payload.data, payload.size), &win));
        CHECK(win.objects.size == 3 &&
              win.objects.data[1].group == 1);
        CHECK(!parse_window_def(
            4, sl_const_byte_span(payload.data, 20), &win));
        SL_VEC_PUSH(all.windows, win);
        WindowDef_init(&win);  // ownership moved into all.windows
        recalc_windows(&all, false);
        const WindowDef *w = &all.windows.data[0];
        CHECK(w->objects.data[1].rect_resolved);
        // Client rect: absolute (110,60,150,80) - origin (100,50),
        // right/bottom inclusive.
        CHECK(w->objects.data[1].client_rect[0] == 10 &&
              w->objects.data[1].client_rect[1] == 10 &&
              w->objects.data[1].client_rect[2] == 49 &&
              w->objects.data[1].client_rect[3] == 29);
        // Registration + radio selection through the input handler.
        shim_reset();
        SimState sim; SimState_init(&sim);
        InputHooks hooks; InputHooks_init(&hooks);
        int ui_events7 = 0;
        InputTestCtx input_ctx7 = {0};
        input_ctx7.ui_events = &ui_events7;
        hooks.ui_event.fn = hook_ui_event;
        hooks.ui_event.ctx = &input_ctx7;
        GameInputHandler handler;
        GameInputHandler_init(&handler, &sim, &hooks);
        CHECK(register_window_objects(&handler, w, false) == 3);
        GameInputHandler_set_edit_mode(&handler, true);
        HandlerCtx handler_ctx; handler_ctx.handler = &handler;
        ShimGameInputHandler game_handler;
        game_handler.fn = forward_to_handler;
        game_handler.ctx = &handler_ctx;
        shim_set_game_input_handler(game_handler);
#define CLICK7(x_, y_)                                                  \
        do {                                                            \
            Win16Msg out_; Win16Msg_init(&out_);                        \
            shim_inject_mouse(0, kWmLButtonDown, (x_), (y_));           \
            CHECK(Win16_GetMessage(&out_, 0, 0, 0));                          \
            shim_dispatch_input(&out_);                                 \
            shim_inject_mouse(0, kWmLButtonUp, (x_), (y_));             \
            CHECK(Win16_GetMessage(&out_, 0, 0, 0));                          \
            shim_dispatch_input(&out_);                                 \
        } while (0)
        CLICK7(20, 20);
        CHECK(handler.objects.data[1].selected &&
              !handler.objects.data[2].selected);
        CLICK7(70, 20);
        CHECK(!handler.objects.data[1].selected &&
              handler.objects.data[2].selected);
#undef CLICK7
        CHECK(ui_events7 == 4);
        // Terrain tools: deterministic modifier path + ring path.
        SlBytes cell_lo, pres;
        sl_bytes_init(&cell_lo); sl_bytes_resize(&cell_lo, 64 * 64);
        sl_bytes_init(&pres); sl_bytes_resize(&pres, 64 * 64);
        EditToolLayers layers; EditToolLayers_init(&layers);
        layers.cell_lo.data = cell_lo.data;
        layers.cell_lo.size = cell_lo.size;
        layers.pres.data = pres.data;
        layers.pres.size = pres.size;
        layers.cols = 64;
        layers.rows = 64;
        EditToolRng no_rng; EditToolRng_init(&no_rng);
        int changed = 0;
        // Moist raise at (10,10): quadrant (even,even) +8.
        CHECK(apply_terrain_tool(0x7d3, 11, 11, &layers, &no_rng, true, &changed) ==
              EditToolResult_Applied);
        CHECK(changed == 1 && (cell_lo.data[10 * 64 + 10] & 0x38) == 8);
        // Temp raise snaps to odd x.
        CHECK(apply_terrain_tool(0x7d7, 10, 10, &layers, &no_rng, true, &changed) ==
              EditToolResult_Applied);
        CHECK((cell_lo.data[10 * 64 + 11] & 0x38) == 8);
        // Hill raise: pres +8, cell_lo dirty bit set, top bits clear.
        cell_lo.data[20 * 64 + 20] = 0xc0;
        CHECK(apply_terrain_tool(0x7db, 20, 20, &layers, &no_rng, true, &changed) ==
              EditToolResult_Applied);
        CHECK((pres.data[20 * 64 + 20] & 0x78) == 8 &&
              cell_lo.data[20 * 64 + 20] == 4);
        // Hill lower floor: 0x78 field of 8 does not lower.
        CHECK(apply_terrain_tool(0x7d9, 20, 20, &layers, &no_rng, true, &changed) ==
              EditToolResult_Applied);
        CHECK(changed == 0 && (pres.data[20 * 64 + 20] & 0x78) == 8);
        // Ring path with always-true percent: centre gate draws
        // random_byte; radius-2/4 perimeters at stride 2.
        EditToolRng always; EditToolRng_init(&always);
        always.percent.fn = edit_percent_true;
        always.percent.ctx = NULL;
        always.random_byte.fn = edit_random_zero;
        always.random_byte.ctx = NULL;
        memset(cell_lo.data, 0, cell_lo.size);
        CHECK(apply_terrain_tool(0x7d3, 32, 32, &layers, &always, false, &changed) ==
              EditToolResult_Applied);
        // centre + r2 perimeter (8) + r4 perimeter (16) at stride 2
        CHECK(changed == 25);
        CHECK((cell_lo.data[32 * 64 + 32] & 0x38) == 8 &&
              (cell_lo.data[28 * 64 + 28] & 0x38) == 8 &&
              (cell_lo.data[32 * 64 + 31] & 0x38) == 0);
        CHECK(apply_terrain_tool(0x16, 1, 1, &layers, &always,
                                 false, NULL) ==
              EditToolResult_NotTerrainTool);
        CHECK(apply_terrain_tool(0x7d3, -1, 1, &layers, &always,
                                 false, NULL) ==
              EditToolResult_OutOfBounds);
        // Census/graph pure helpers.
        CHECK(kStatBlockBytes == 0x44c &&
              sizeof kStatSeriesFields / sizeof kStatSeriesFields[0] == 16);
        CHECK(kStatSeriesFields[7].proto_offset == 0x180 &&
              kStatSeriesFields[7].block_offset == 350);
        CHECK(stat_ring_slot(0) == 0 && stat_ring_slot(50) == 0 &&
              stat_ring_slot(51) == 1);
        CHECK(census_species_box_filled(0x0e, 0) &&
              census_species_box_filled(0, 3) &&
              !census_species_box_filled(0, 0));
        CHECK(kCensusGraphSlots[0].object_id == 0x1405 &&
              kWinCensusGenePool == 0x1600 &&
              kWinCensusPopulation == 0x1900);
        {
            ShimGameInputHandler none = {0};
            shim_set_game_input_handler(none);
        }
        GameInputHandler_free(&handler);
        sl_bytes_free(&cell_lo);
        sl_bytes_free(&pres);
        sl_bytes_free(&payload);
        WindowDef_free(&win);
        WingalfWindows_free(&all);
    }

    // Optional user-data check: argv[1] = dir holding WINGALF.DAT/NDX
    // from the user's own copy.  Aggregates only; nothing is copied
    // into the repo.
    if (argc > 1) {
        const char *dir = argv[1];
        {
            // NE dialog/accelerator resources from the user's EXE:
            // aggregates only (counts/ids), no asset bytes recorded.
            char exe_path[4096];
            sl_path_join(exe_path, sizeof exe_path, dir, "SIMLIFEW.EXE");
            SlBytes exe;
            if (read_whole_file(exe_path, &exe)) {
                Win16NeParseResult ne = shim_parse_ne_resources(
                    shim_byte_span(exe.data, exe.size));
                CHECK(ne.ok);
                int dialogs = 0;
                Haccel accel = shim_load_ne_ui_resources(
                    shim_byte_span(exe.data, exe.size), &dialogs);
                CHECK(dialogs == 5);
                CHECK(accel != 0 && shim_accelerator_count(accel) == 62);
                const Win16DialogTemplate* d300 = shim_dialog_template(300);
                CHECK(d300 && d300->items.size == 11);
                const Win16DialogTemplate* d100 = shim_dialog_template(100);
                CHECK(d100 && d100->items.size == 26);
                printf("disc NE: %zu resources, %d dialogs, "
                            "%zu accelerators\n",
                            ne.resources.size, dialogs,
                            shim_accelerator_count(accel));
                // Session 6: render every disc dialog template
                // into a surface; aggregates only.
                for (int idi = 0; idi < 5; ++idi) {
                    int id = 100 + idi * 100;
                    const Win16DialogTemplate* t = shim_dialog_template(id);
                    CHECK(t != NULL);
                    if (!t) continue;
                    Win16Surface surf; Win16Surface_init(&surf);
                    render_dialog(t, NULL, &surf);
                    CHECK(surf.width == t->cx * 2 &&
                          surf.height == t->cy * 2);
                    size_t nonface =
                        count_not_color(&surf, 0xffc0c0c0u);
                    CHECK(nonface > 0);
                    printf("disc dialog %d: %zu items %dx%d "
                                "nonface=%zu checksum=%016llx\n",
                                id, t->items.size, surf.width,
                                surf.height, nonface,
                                (unsigned long long)
                                    surface_checksum(&surf));
                    Win16Surface_free(&surf);
                }
                dlg_surface_checksum = 0;
                dlg_surface_nonface = 0;
                CHECK(Win16_DialogBox_by_id(0, 100, 0,
                                      &test_render_dlgproc) == 9);
                CHECK(dlg_surface_checksum != 0 &&
                      dlg_surface_nonface > 0);
                Win16NeParseResult_free(&ne);
                sl_bytes_free(&exe);
            }
        }
        char dat_path[4096], ndx_path[4096];
        sl_path_join(dat_path, sizeof dat_path, dir, "WINGALF.DAT");
        sl_path_join(ndx_path, sizeof ndx_path, dir, "WINGALF.NDX");
        SlBytes dat, ndx;
        bool dat_ok = read_whole_file(dat_path, &dat);
        bool ndx_ok = read_whole_file(ndx_path, &ndx);
        CHECK(dat_ok && ndx_ok);
        if (dat_ok && ndx_ok) {
#define RD32(v_, o_)                                                    \
            ((uint32_t)(v_).data[(o_)] |                                \
             ((uint32_t)(v_).data[(o_) + 1] << 8) |                     \
             ((uint32_t)(v_).data[(o_) + 2] << 16) |                    \
             ((uint32_t)(v_).data[(o_) + 3] << 24))
            int decoded5 = 0, decoded51 = 0, corrected = 0;
            uint32_t count = RD32(ndx, 0);
            for (uint32_t i = 0; i < count; ++i) {
                size_t e = 20 + (size_t)i * 8;
                uint32_t off = RD32(ndx, e);
                int index = ndx.data[e + 4] | (ndx.data[e + 5] << 8);
                int type = ndx.data[e + 6];
                if (index < 16 || index > 26) continue;
                if (type != 5 && type != 51) continue;
                size_t pos = 14 + off;
                int size = dat.data[pos + 6] | (dat.data[pos + 7] << 8);
                SoundByteSpan payload = sound_byte_span(
                    dat.data + pos + 10, (size_t)size);
                SoundDecodeResult r = type == 5
                    ? decode_dpcm_type5(payload, 0)
                    : decode_snd_type51(payload);
                CHECK(r.ok);
                if (!r.ok) {
                    SoundDecodeResult_free(&r);
                    continue;
                }
                double mean = 0;
                for (size_t vi = 0; vi < r.u8.size; ++vi)
                    mean += r.u8.data[vi];
                mean /= (double)r.u8.size;
                CHECK(mean > 110 && mean < 145);
                if (type == 5) ++decoded5; else ++decoded51;
                if (r.offset_corrected) ++corrected;
                printf("disc type%d idx%d frames=%zu rate=%d "
                            "mean=%.1f trailing=%zu corrected=%d\n",
                            type, index, PcmBuffer_frames(&r.pcm),
                            r.pcm.sample_rate, mean, r.trailing_bytes,
                            (int)r.offset_corrected);
                SoundDecodeResult_free(&r);
            }
#undef RD32
            CHECK(decoded5 == 11 && decoded51 == 11);
            printf("disc check: %d type5, %d type51, %d corrected\n",
                        decoded5, decoded51, corrected);
            // Session 7: WINGALF window definitions decode + recalc.
            WingalfWindows wingalf; WingalfWindows_init(&wingalf);
            SlString werr; sl_string_init(&werr);
            CHECK(parse_wingalf_windows(
                sl_const_byte_span(dat.data, dat.size),
                sl_const_byte_span(ndx.data, ndx.size),
                &wingalf, &werr));
            CHECK(wingalf.windows.size == 56);
            CHECK(wingalf.skipped_type0 == 3);
            CHECK(WingalfWindows_object_count(&wingalf) == 1254);
            recalc_windows(&wingalf, false);
            size_t resolved = 0, selectable = 0;
            for (size_t wi = 0; wi < wingalf.windows.size; ++wi)
                for (size_t oi = 0;
                     oi < wingalf.windows.data[wi].objects.size; ++oi) {
                    const ObjectDef *obj =
                        &wingalf.windows.data[wi].objects.data[oi];
                    if (obj->rect_resolved) ++resolved;
                    if (obj->flags24 & kFlagSelectable)
                        ++selectable;
                }
            CHECK(resolved == 1254);
            const WindowDef *ribbon = WingalfWindows_find(&wingalf, 4);
            CHECK(ribbon != NULL && ribbon->objects.size == 50);
            CHECK(ribbon != NULL &&
                  (ribbon->objects.data[4].flags24 &
                   kFlagSelectable) != 0);
            printf("disc WINGALF windows: %zu windows, %zu objects, "
                        "%zu resolved, %zu selectable, %d skipped\n",
                        wingalf.windows.size, WingalfWindows_object_count(&wingalf),
                        resolved, selectable, wingalf.skipped_type0);
            WingalfWindows_free(&wingalf);
            sl_string_free(&werr);
        }
        sl_bytes_free(&dat);
        sl_bytes_free(&ndx);
    }

    printf("shim_test: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
