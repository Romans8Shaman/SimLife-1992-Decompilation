/* See render.h for design notes and palette provenance. */
#include "render.h"

#include <stdio.h>

void windows_rgb16(Rgb out[16]) {
    /* _rgb 14:0x08fc. */
    static const Rgb table[16] = {
        {0, 0, 0},       {128, 0, 0},     {0, 128, 0},   {128, 128, 0},
        {0, 0, 128},     {128, 0, 128},   {0, 128, 128}, {128, 128, 128},
        {192, 192, 192}, {255, 0, 0},     {0, 255, 0},   {255, 255, 0},
        {0, 0, 255},     {255, 0, 255},   {0, 255, 255}, {255, 255, 255}};
    memcpy(out, table, sizeof table);
}

void ega_rgb16(Rgb out[16]) {
    /* _egargb 14:0x08bc. */
    static const Rgb table[16] = {
        {0, 0, 0},       {0, 0, 170},     {0, 170, 0},   {0, 170, 170},
        {170, 0, 0},     {170, 0, 170},   {170, 85, 0},  {170, 170, 170},
        {85, 85, 85},    {85, 85, 255},   {85, 255, 85}, {85, 255, 255},
        {255, 85, 85},   {255, 85, 255},  {255, 255, 85}, {255, 255, 255}};
    memcpy(out, table, sizeof table);
}

void init_palette_entries(int num_colors, bool rc_palette, RgbVec *out) {
    Rgb rgb[16];
    windows_rgb16(rgb);
    SL_VEC_CLEAR(*out);
    if (!rc_palette || num_colors <= 20) {
        SL_VEC_RESERVE(*out, 16);
        memcpy(out->data, rgb, sizeof rgb);
        out->size = 16;
        return;
    }
    const int count = num_colors - 20;
    SL_VEC_RESIZE(*out, (size_t)count);
    for (int i = 0; i < count; ++i)
        out->data[i] = rgb[i % 15];
    for (int i = 0; i < 16 && i < count; ++i) {
        out->data[i] = rgb[i];
        if (count - 1 - i >= 0) out->data[count - 1 - i] = rgb[15 - i];
    }
    if (count > 31) {
        Rgb ega[16];
        ega_rgb16(ega);
        for (int i = 0; i < 16; ++i) {
            if (16 + i < count) out->data[16 + i] = ega[i];
            if (count - 17 - i >= 0 && count - 17 - i < count)
                out->data[count - 17 - i] = ega[15 - i];
        }
    }
}

void default_palette(Palette *out) {
    RgbVec entries;
    Rgb rgb[16];
    RgbVec_init(&entries);
    init_palette_entries(256, true, &entries);
    windows_rgb16(rgb);
    for (size_t i = 0; i < 256; ++i) {
        out->entries[i] = i < entries.size
                              ? entries.data[i]
                              : rgb[(i - entries.size) % 16];
    }
    /* Session 33 readable-map palette (port addition).  The
     * original map uses indices 0..15 only and _InitPalette's
     * EGA block is 16..31; entries 32..63 were padding cycling
     * _rgb, used by nothing.  They now hold the muted,
     * terrain-first colours of the readable map style
     * (lifemap.h kReadable*): land/water/wall bases, artifact
     * markers, and a desaturated variant of each species
     * colour 0..15 at 48..63.  Classic style never emits
     * these indices, so its output is unchanged. */
    {
        static const Rgb readable[32] = {
            {134, 179, 100}, /* 32 land low (grass) */
            {168, 175, 102}, /* 33 land dry */
            {154, 138, 95},  /* 34 hill */
            {141, 133, 120}, /* 35 rock */
            {207, 200, 187}, /* 36 peak */
            {58, 110, 165},  /* 37 water */
            {44, 79, 124},   /* 38 water deep */
            {111, 168, 200}, /* 39 water shallow */
            {107, 98, 89},   /* 40 walls */
            {176, 137, 104}, /* 41 house */
            {227, 200, 120}, /* 42 food */
            {155, 89, 182},  /* 43 toxins */
            {212, 160, 23},  /* 44 mutagens */
            {232, 224, 204}, /* 45 bones */
            {226, 88, 34},   /* 46 fire */
            {201, 79, 124},  /* 47 plague */
            {40, 40, 40},    /* 48 species 0 black */
            {165, 70, 60},   /* 49 species 1 maroon */
            {70, 140, 80},   /* 50 species 2 green */
            {170, 150, 70},  /* 51 species 3 olive */
            {70, 90, 160},   /* 52 species 4 navy */
            {150, 90, 150},  /* 53 species 5 purple */
            {80, 150, 150},  /* 54 species 6 teal */
            {150, 150, 150}, /* 55 species 7 grey */
            {190, 190, 190}, /* 56 species 8 silver */
            {215, 80, 70},   /* 57 species 9 red */
            {90, 190, 90},   /* 58 species 10 bright green */
            {225, 205, 90},  /* 59 species 11 yellow */
            {90, 120, 215},  /* 60 species 12 blue */
            {205, 110, 195}, /* 61 species 13 magenta */
            {110, 200, 205}, /* 62 species 14 cyan */
            {245, 245, 240}  /* 63 species 15 white */
        };
        memcpy(&out->entries[32], readable, sizeof readable);
    }
    RgbVec_free(&entries);
}

void Framebuffer_init(Framebuffer *self, int width, int height,
                      uint8_t clear_index) {
    self->width = 0;
    self->height = 0;
    /* Fresh-init (C++ constructor) semantics: callers pass an
     * uninitialised Framebuffer, so do not clear/free whatever
     * garbage is in pixels; a live framebuffer must be freed
     * before re-init. */
    sl_bytes_init(&self->pixels);
    if (width <= 0 || height <= 0) return;
    /* Sweep 5: cap total pixels.  width*height wrapped size_t on
     * 32-bit hosts (the Win32 target) and huge surfaces aborted in
     * the allocator; an oversized request yields an empty
     * framebuffer, like non-positive dimensions.  2^28 px is far
     * above any surface the port creates (<= 2048x1152 in tests). */
    if ((int64_t)width * (int64_t)height > (int64_t)1 << 28) return;
    self->width = width;
    self->height = height;
    sl_bytes_resize(&self->pixels, (size_t)width * (size_t)height);
    memset(self->pixels.data, clear_index, self->pixels.size);
}

void Framebuffer_free(Framebuffer *self) {
    sl_bytes_free(&self->pixels);
    self->width = 0;
    self->height = 0;
}

void Framebuffer_clear(Framebuffer *self, uint8_t index) {
    if (self->pixels.size)
        memset(self->pixels.data, index, self->pixels.size);
}

bool Framebuffer_set_pixel(Framebuffer *self, int x, int y, uint8_t index) {
    if (x < 0 || y < 0 || x >= self->width || y >= self->height)
        return false;
    self->pixels.data[(size_t)y * (size_t)self->width + (size_t)x] = index;
    return true;
}

bool Framebuffer_get_pixel(const Framebuffer *self, int x, int y,
                           uint8_t *out) {
    if (x < 0 || y < 0 || x >= self->width || y >= self->height)
        return false;
    *out = self->pixels.data[(size_t)y * (size_t)self->width + (size_t)x];
    return true;
}

void Framebuffer_fill_rect(Framebuffer *self, int x, int y, int w, int h,
                           uint8_t index) {
    if (w <= 0 || h <= 0 || Framebuffer_empty(self)) return;
    /* Clip in int64: x + w overflowed for extreme caller coords
     * (crafted font advances, sweep 4). */
    const int x0 = sl_max_i(x, 0);
    const int y0 = sl_max_i(y, 0);
    const int64_t xe = (int64_t)x + w;
    const int64_t ye = (int64_t)y + h;
    const int x1 = xe > self->width ? self->width : (int)xe;
    const int y1 = ye > self->height ? self->height : (int)ye;
    /* Guard: a rect entirely past the right/bottom edge gives
     * x1 < x0 / y1 < y0.  The C++ original passed that reversed
     * range to std::fill (UB; a candidate for the session-8
     * quarantined-test segfaults).  The header promises clipping,
     * so clip.  In-bounds rendering is unchanged. */
    if (x1 <= x0 || y1 <= y0) return;
    for (int row = y0; row < y1; ++row) {
        uint8_t *line =
            self->pixels.data + (size_t)row * (size_t)self->width;
        memset(line + x0, index, (size_t)(x1 - x0));
    }
}

uint64_t Framebuffer_checksum(const Framebuffer *self) {
    /* FNV-1a 64-bit.  Dimensions mixed first so e.g. 2x1 and 1x2
     * framebuffers with the same bytes differ. */
    uint64_t hash = 14695981039346656037ull; /* offset basis */
    const uint64_t prime = 1099511628211ull;
    for (int shift = 0; shift < 32; shift += 8) {
        hash ^= (uint8_t)(((uint32_t)self->width >> shift) & 0xffu);
        hash *= prime;
    }
    for (int shift = 0; shift < 32; shift += 8) {
        hash ^= (uint8_t)(((uint32_t)self->height >> shift) & 0xffu);
        hash *= prime;
    }
    for (size_t i = 0; i < self->pixels.size; ++i) {
        hash ^= self->pixels.data[i];
        hash *= prime;
    }
    return hash;
}

void Framebuffer_ppm_bytes(const Framebuffer *self, const Palette *palette,
                           SlBytes *out) {
    sl_bytes_clear(out);
    if (Framebuffer_empty(self)) return;
    char header[64];
    const int header_len = snprintf(header, sizeof header, "P6\n%d %d\n255\n",
                                    self->width, self->height);
    sl_bytes_append(out, header, (size_t)header_len);
    SL_VEC_RESERVE(*out, out->size + self->pixels.size * 3);
    for (size_t i = 0; i < self->pixels.size; ++i) {
        const Rgb c = palette->entries[self->pixels.data[i]];
        sl_bytes_push(out, c.r);
        sl_bytes_push(out, c.g);
        sl_bytes_push(out, c.b);
    }
}

bool Framebuffer_write_ppm_err(const Framebuffer *self,
                               const char *path,
                               const Palette *palette,
                               SlString *error) {
    SlBytes bytes;
    sl_bytes_init(&bytes);
    Framebuffer_ppm_bytes(self, palette, &bytes);
    if (bytes.size == 0) {
        sl_bytes_free(&bytes);
        sl_io_error(error, "cannot write PPM (empty framebuffer)",
                    path, 0);
        return false;
    }
    /* Atomic (session 23 item 7): the direct write truncated
     * an existing PPM before a disk-full was discovered. */
    const bool ok =
        sl_write_file_atomic_err(path, bytes.data, bytes.size,
                                 error);
    sl_bytes_free(&bytes);
    return ok;
}
bool Framebuffer_write_ppm(const Framebuffer *self, const char *path,
                           const Palette *palette) {
    return Framebuffer_write_ppm_err(self, path, palette, NULL);
}

int draw_grid(Framebuffer *fb, const GridView *grid) {
    if (grid->cells == NULL || grid->cols <= 0 || grid->rows <= 0 ||
        grid->cell_w <= 0 || grid->cell_h <= 0 || Framebuffer_empty(fb)) {
        return 0;
    }
    int drawn = 0;
    /* First row/col that can intersect, so a far-off origin does
     * not spin through invisible cells.  Skipped prefix indices
     * still count against cell_count (short-buffer stop). */
    int64_t row_lo = 0, col_lo = 0;
    if (grid->origin_y < 0)
        row_lo = (-(int64_t)grid->origin_y) / grid->cell_h;
    if (grid->origin_x < 0)
        col_lo = (-(int64_t)grid->origin_x) / grid->cell_w;
    if (row_lo > 0 && (uint64_t)row_lo * (uint64_t)grid->cols >=
                          grid->cell_count)
        return 0;
    /* Sweep 5: coordinates in int64 (origin + col*cell_w overflowed
     * int for extreme views) and iteration bounded to cells that
     * can intersect the framebuffer or the supplied buffer, so a
     * crafted cols/rows of INT_MAX cannot hang the renderer.
     * Short-buffer semantics preserved: cells are visited in
     * row-major order and the first index past cell_count stops. */
    for (int64_t row = row_lo; row < grid->rows; ++row) {
        const int64_t y =
            (int64_t)grid->origin_y + (int64_t)row * grid->cell_h;
        if (y >= fb->height) break;
        for (int64_t col = col_lo; col < grid->cols; ++col) {
            const size_t i =
                (size_t)row * (size_t)grid->cols + (size_t)col;
            if (i >= grid->cell_count) return drawn; /* short buffer */
            const int64_t x =
                (int64_t)grid->origin_x + (int64_t)col * grid->cell_w;
            if (x >= fb->width) break;
            if (x + grid->cell_w <= 0 || y + grid->cell_h <= 0) {
                continue; /* fully off-screen */
            }
            Framebuffer_fill_rect(fb, (int)x, (int)y, grid->cell_w,
                                  grid->cell_h, grid->cells[i]);
            ++drawn;
        }
        /* Rows entirely above the framebuffer still consume buffer
         * indices; the short-buffer stop above handles the bound.
         * But a huge row count with a huge buffer and origin far
         * above would spin: cap visited rows by buffer size. */
        if ((uint64_t)row > grid->cell_count) break;
    }
    return drawn;
}

void make_synthetic_grid(int cols, int rows, uint32_t seed, SlBytes *out) {
    sl_bytes_clear(out);
    if (cols <= 0 || rows <= 0) return;
    sl_bytes_resize(out, (size_t)cols * (size_t)rows);
    /* xorshift32; seed 0 is a fixed point of xorshift, so remap it. */
    uint32_t state = seed == 0 ? 0x9e3779b9u : seed;
    for (int row = 0; row < rows; ++row) {
        for (int col = 0; col < cols; ++col) {
            const size_t i = (size_t)row * (size_t)cols + (size_t)col;
            state ^= state << 13;
            state ^= state >> 17;
            state ^= state << 5;
            /* Checkerboard base (indices 1/2) perturbed by the PRNG. */
            const uint32_t base = ((col + row) % 2 == 0) ? 1u : 2u;
            out->data[i] = (uint8_t)(1u + ((base + (state % 14u)) % 15u));
        }
    }
}

void render_draw_map_cell(Framebuffer *fb, int col, int row, int zoom,
                          uint8_t colors1, uint8_t colors2, int origin_x,
                          int origin_y) {
    if (zoom <= 0 || Framebuffer_empty(fb)) return;
    const uint8_t c1 = (uint8_t)(colors1 & 0x0f);
    const uint8_t c2 = (uint8_t)(colors2 & 0x0f);
    /* Sweep 5: clip the cell square to the framebuffer in int64
     * before iterating (col*zoom overflowed int and a huge zoom
     * iterated billions of off-screen pixels). */
    const int64_t x0 = (int64_t)origin_x + (int64_t)col * zoom;
    const int64_t y0 = (int64_t)origin_y + (int64_t)row * zoom;
    const int64_t px_lo = x0 < 0 ? -x0 : 0;
    const int64_t py_lo = y0 < 0 ? -y0 : 0;
    const int64_t px_hi =
        zoom < fb->width - x0 ? zoom : fb->width - x0;
    const int64_t py_hi =
        zoom < fb->height - y0 ? zoom : fb->height - y0;
    for (int64_t py = py_lo; py < py_hi; ++py) {
        for (int64_t px = px_lo; px < px_hi; ++px) {
            const uint8_t c = zoom == 1 ? (((col + row) & 1) ? c1 : c2)
                                        : (((px + py) & 1) ? c1 : c2);
            Framebuffer_set_pixel(fb, (int)(x0 + px), (int)(y0 + py), c);
        }
    }
}

Framebuffer *Framebuffer_clone(const Framebuffer *self) {
    if (!self) return NULL;
    Framebuffer *copy = (Framebuffer *)sl_calloc(1, sizeof *copy);
    copy->width = self->width;
    copy->height = self->height;
    sl_bytes_assign(&copy->pixels, &self->pixels);
    return copy;
}
void Framebuffer_destroy(Framebuffer *self) {
    if (!self) return;
    Framebuffer_free(self);
    free(self);
}
