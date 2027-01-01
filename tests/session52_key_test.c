/* Session 52: --key name parser (platform_parse_key_name).
 * Keyboard journeys were unfuzzable before this hook existed
 * (session 51 known limit): mouse injection had --click, keys
 * had no CLI path.  The parser is pure; main.c injection
 * feeds KeyDown/WM_CHAR/KeyUp through the real event path. */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "platform.h"

static int g_checks = 0, g_failures = 0;
#define CHECK(cond, ...) do { ++g_checks; if (!(cond)) { \
    ++g_failures; printf("FAIL %s:%d: ", __FILE__, __LINE__); \
    printf(__VA_ARGS__); printf("\n"); } } while (0)

static void expect(const char *name, int vk, int modifiers,
                   uint32_t character) {
    int got_vk = -1, got_mod = -1;
    uint32_t got_ch = 0xdead;
    bool ok = platform_parse_key_name(name, &got_vk, &got_mod,
                                      &got_ch);
    CHECK(ok, "'%s' parses", name);
    CHECK(got_vk == vk, "'%s' vk 0x%02x want 0x%02x", name,
          got_vk, vk);
    CHECK(got_mod == modifiers, "'%s' modifiers %d want %d",
          name, got_mod, modifiers);
    CHECK(got_ch == character, "'%s' char %u want %u", name,
          got_ch, character);
}
static void reject(const char *name) {
    int vk, mod;
    uint32_t ch;
    CHECK(!platform_parse_key_name(name, &vk, &mod, &ch),
          "'%s' rejected", name ? name : "(null)");
}

int main(void) {
    expect("esc", 0x1b, 0, 0x1b);
    expect("Escape", 0x1b, 0, 0x1b);
    expect("enter", 0x0d, 0, 0x0d);
    expect("tab", 0x09, 0, 0x09);
    expect("space", 0x20, 0, ' ');
    expect("backspace", 0x08, 0, 0x08);
    expect("delete", 0x2e, 0, 0);
    expect("left", 0x25, 0, 0);
    expect("right", 0x27, 0, 0);
    expect("up", 0x26, 0, 0);
    expect("down", 0x28, 0, 0);
    expect("home", 0x24, 0, 0);
    expect("end", 0x23, 0, 0);
    expect("pageup", 0x21, 0, 0);
    expect("pagedown", 0x22, 0, 0);
    expect("f1", 0x70, 0, 0);
    expect("F9", 0x78, 0, 0);
    expect("f11", 0x7a, 0, 0);
    expect("f12", 0x7b, 0, 0);
    expect("kp0", 0x60, 0, 0);
    expect("kp4", 0x64, 0, 0);
    expect("a", 'A', 0, 'a');
    expect("Z", 'Z', kModShift, 'Z');
    expect("7", '7', 0, '7');
    expect("-", 0xbd, 0, '-');
    expect("+", 0xbb, kModShift, '+');
    expect(".", 0xbe, 0, '.');
    expect("ctrl+m", 'M', kModControl, 0);
    expect("Ctrl+M", 'M', kModControl, 0);
    expect("alt+enter", 0x0d, kModAlt, 0);
    expect("shift+tab", 0x09, kModShift, 0x09);
    expect("shift+a", 'A', kModShift, 'A');
    expect("ctrl+shift+a", 'A', kModControl | kModShift, 0);
    expect("shift+ctrl+left", 0x25, kModShift | kModControl, 0);
    expect("alt+f4", 0x73, kModAlt, 0);
    expect("ctrl+plus", 0xbb, kModControl, 0);
    reject(NULL);
    reject("");
    reject("boguskey");
    reject("f13");
    reject("ctrl+");
    reject("ctrl+ctrl+a");
    reject("hyper+a");
    reject("ab");
    /* NULL outputs tolerated. */
    CHECK(platform_parse_key_name("esc", NULL, NULL, NULL),
          "NULL outputs ok");
    printf("session52_key_test: %d checks, %d failures\n",
           g_checks, g_failures);
    return g_failures ? 1 : 0;
}
