#include "file_io.h"

#include <string.h>


char *cvt_pascal_to_c_str(char *s) {
    if (!s) return NULL;
    char *out = s;
    for (char *in = s; *in; ++in) {
        if (*in == '\\' && in[1]) {
            char c = in[1];
            char replacement = 0;
            if (c == '\\') replacement = '\\';
            else if (c == 'n') replacement = '\n';
            else if (c == 'r') replacement = '\r';
            else if (c == 't') replacement = '\t';
            /* 7:0x71ba: unknown escape emits following char only. */
            *out++ = replacement ? replacement : c;
            ++in;
            continue;
        }
        *out++ = *in;
    }
    *out = '\0';
    return s;
}

void cvt_species_color_icon2mono(const uint8_t src[128], uint8_t dst[32]) {
    memset(dst, 0, 32);
    for (int i = 0; i < 128; ++i) {
        int bit_hi = 7 - (2 * i) % 8;
        int bit_lo = 7 - (2 * i + 1) % 8;
        if (src[i] & 0xf0) dst[i / 4] |= (uint8_t)(1 << bit_hi);
        if (src[i] & 0x0f) dst[i / 4] |= (uint8_t)(1 << bit_lo);
    }
}

void cvt_species_mono_icon2color(const uint8_t src[32], uint8_t dst[128]) {
    for (int i = 0; i < 128; ++i) {
        uint8_t byte = src[i / 4];
        bool hi = (byte >> (7 - (2 * i) % 8)) & 1;
        bool lo = (byte >> (7 - (2 * i + 1) % 8)) & 1;
        dst[i] = (uint8_t)((hi ? 0xf0 : 0) | (lo ? 0x0f : 0));
    }
}

bool is_simlife_file_header(const uint8_t *data, size_t size) {
    if (!data || size < 0x49) return false;
    return memcmp(data + 69, "SMLS", 4) == 0;
}

