// Desktop launcher layout in logical pixels. The static artwork is rasterized once at
// display resolution, into an XImage on Linux or a top-down 32-bit DIB on Windows.
#ifndef HALO3_LAUNCHER_THEME_H
#define HALO3_LAUNCHER_THEME_H

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

enum {
    UI_WIDTH = 800, UI_HEIGHT = 554,
    UI_INP_X = 480, UI_INP_Y = 166, UI_INP_W = 230, UI_INP_H = 36,
    UI_DRP_X = 716, UI_DRP_Y = 166, UI_DRP_W = 40, UI_DRP_H = 36,
    UI_CHK_X = 480, UI_CHK_Y = 228, UI_CHK_W = 276, UI_CHK_H = 44,
    UI_ORIG_CHK_X = 480, UI_ORIG_CHK_Y = 282, UI_ORIG_CHK_W = 276, UI_ORIG_CHK_H = 58
};

enum {
    COL_BG = 0x111f2b, COL_TEXT = 0xedf4f8, COL_TEXT_DIM = 0xb2c2cf,
    COL_TEXT_DIS = 0x8395a2, COL_INK = 0x101923, COL_ACCENT = 0x9ddcef,
    COL_GOLD = 0xefc477, COL_GOLD_HI = 0xffda99, COL_GOLD_DN = 0xd8aa60,
    COL_BTN = 0x273946, COL_BTN_HI = 0x344b59, COL_BTN_DN = 0x20303c,
    COL_BTN_DIS = 0x1e2c36, COL_LINE = 0x405462, COL_BAR_BG = 0x101b25,
    COL_ERR = 0xffaaa2
};

typedef struct { int x, y, w, h; } UiRect;
static const UiRect ui_primary = {44, 218, 382, 40}, ui_folder = {44, 266, 382, 40},
    ui_change_iso = {44, 266, 185, 40}, ui_change_folder = {237, 266, 189, 40},
    ui_odst = {44, 436, 382, 38}, ui_odst_narrow = {44, 436, 217, 38},
    ui_rebuild = {269, 436, 157, 38}, ui_data = {480, 436, 276, 38},
    ui_close = {668, 506, 108, 32}, ui_menu = {24, 506, 246, 32},
    ui_status = {40, 100, 390, 214};

typedef struct {
    int w, h; // physical pixels
    float scale;
    uint32_t *px;
} Surface;

// Keep release and prerelease names intact. A git-describe suffix is displayed
// the same way as Android, e.g. "v0.9.1-4-gf18c44087" becomes "v0.9.1 · build 4".
static inline void version_tag(char *out, size_t cap, const char *version) {
    const char *hash = strrchr(version, '-');
    if (hash && hash[1] == 'g' && hash[2] &&
        hash[2 + strspn(hash + 2, "0123456789abcdefABCDEF")] == 0) {
        const char *count = hash;
        while (count > version && count[-1] >= '0' && count[-1] <= '9') --count;
        if (count < hash && count > version + 1 && count[-1] == '-') {
            snprintf(out, cap, "%.*s · build %.*s", (int)(count - version - 1), version,
                     (int)(hash - count), count);
            return;
        }
    }
    if (!*version || strcmp(version, "unknown") == 0) out[0] = 0;
    else snprintf(out, cap, "%s", version);
}

static inline float unit(float t) { return t < 0 ? 0 : t > 1 ? 1 : t; }

static inline uint32_t blend_pixel(uint32_t dst, uint32_t src, unsigned a) {
    unsigned b = 255 - a;
    unsigned r = ((dst >> 16) * b + (src >> 16) * a + 127) / 255;
    unsigned g = (((dst >> 8) & 255) * b + ((src >> 8) & 255) * a + 127) / 255;
    unsigned blue = ((dst & 255) * b + (src & 255) * a + 127) / 255;
    return (r << 16) | (g << 8) | blue;
}

static inline uint32_t mix_color(uint32_t a, uint32_t b, float t) {
    return blend_pixel(a, b, (unsigned)(unit(t) * 255 + .5f));
}

// Android's LibraryCard motif: two tilted, cropped ellipses, fading at the left.
static inline uint32_t orbit_color(uint32_t base, float x, float y, float scale) {
    if (x < -148 || y > 95) return base;
    float u = (x * .883f - y * .469f + 41) / 107;
    float v = (x * .469f + y * .883f + 1) / 49;
    float d = sqrtf(u * u + v * v);
    float band = unit(.5f + (0.063f - fabsf(d - 1)) * 49 * scale);
    float line = unit(.5f + (0.013f - fabsf(d - .86f)) * 49 * scale);
    return mix_color(base, 0x82b8c5, unit((x + 148) / 148) * (.23f * band + .30f * line));
}

static inline void paint_shape(Surface *s, UiRect box, float radius, uint32_t first,
                               uint32_t last, uint32_t edge, int orbit) {
    int xmin = (int)(box.x * s->scale), ymin = (int)(box.y * s->scale);
    int xmax = (int)ceilf((box.x + box.w) * s->scale);
    int ymax = (int)ceilf((box.y + box.h) * s->scale);
    float half_w = box.w * .5f, half_h = box.h * .5f;
    radius = fminf(radius, fminf(half_w, half_h));
    for (int py = ymin < 0 ? 0 : ymin; py < ymax && py < s->h; ++py) {
        float y = (py + .5f) / s->scale - box.y;
        for (int px = xmin < 0 ? 0 : xmin; px < xmax && px < s->w; ++px) {
            float x = (px + .5f) / s->scale - box.x;
            float dx = fabsf(x - half_w) - half_w + radius;
            float dy = fabsf(y - half_h) - half_h + radius;
            float d = dx > 0 && dy > 0 ? sqrtf(dx * dx + dy * dy) : fmaxf(dx, dy);
            float inside = (radius - d) * s->scale;
            if (inside <= -.5f) continue;
            uint32_t fill = first;
            if (first != last) fill = mix_color(first, last, .65f * x / box.w + .35f * y / box.h);
            if (orbit) fill = orbit_color(fill, x - box.w, y, s->scale);
            if (fill != edge && inside < s->scale + .5f)
                fill = mix_color(edge, fill, inside - s->scale + .5f);
            uint32_t *p = &s->px[py * s->w + px];
            *p = inside >= .5f ? fill : mix_color(*p, fill, inside + .5f);
        }
    }
}

static inline void surf_round_rect(Surface *s, int x, int y, int w, int h, int radius,
                                   uint32_t fill, uint32_t edge) {
    paint_shape(s, (UiRect){x, y, w, h}, radius, fill, fill, edge, 0);
}

static inline uint32_t ring_color(float t) {
    static const float pos[] = {0, .35f, .56f, .78f, 1};
    static const uint32_t color[] = {0x94dcff, 0x2e8fd6, 0x284664, 0xe58316, 0xffd166};
    int i = 0;
    while (i < 3 && t > pos[i + 1]) ++i;
    return mix_color(color[i], color[i + 1], (t - pos[i]) / (pos[i + 1] - pos[i]));
}

static inline void paint_backdrop(Surface *s, int error_only) {
    for (int y = 0; y < s->h; ++y) {
        for (int x = 0; x < s->w; ++x) {
            uint32_t bg = mix_color(COL_BG, 0x090f15, .65f * x / s->w + .35f * y / s->h);
            float dx = (x + .5f) / s->scale - 49, dy = (y + .5f) / s->scale - 46;
            if (fabsf(dx) < 26 && fabsf(dy) < 26) {
                float r = sqrtf(dx * dx + dy * dy);
                uint32_t ring = ring_color(.5f + (dx + dy) / 80);
                uint32_t mark = mix_color(0x122130, 0x7396aa, .8f * unit(.5f + (.45f - fabsf(r - 18)) * s->scale));
                mark = mix_color(mark, ring, .5f + (r - 20) * s->scale);
                bg = mix_color(bg, mark, .5f + (24.5f - r) * s->scale);
            }
            s->px[y * s->w + x] = bg;
        }
    }
    paint_shape(s, (UiRect){24, 88, error_only ? 752 : 422, error_only ? 218 : 272}, 16, 0x243a49, 0x152330, 0x4d6878, 1);
    if (!error_only) {
        paint_shape(s, (UiRect){460, 88, 316, 272}, 16, 0x1a2834, 0x16212a, 0x344651, 0);
        paint_shape(s, (UiRect){24, 374, 422, 116}, 16, 0x1a2834, 0x16212a, 0x344651, 0);
        paint_shape(s, (UiRect){460, 374, 316, 116}, 16, 0x1a2834, 0x16212a, 0x344651, 0);
    }
}

#endif
