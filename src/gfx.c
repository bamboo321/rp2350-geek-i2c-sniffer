#include "gfx.h"

#include <math.h>

uint16_t lcd_fb[LCD_W * LCD_H];

static inline uint16_t swap16(uint16_t v) { return (uint16_t)(v >> 8 | v << 8); }

// a = 0..255。色はどちらも送信用の並び(バイト入れ替え済み)
static inline uint16_t blend(uint16_t bg, uint16_t fg, unsigned a) {
    if (a >= 255) return fg;
    if (a == 0) return bg;
    uint16_t b = swap16(bg), f = swap16(fg);
    int rb = b >> 11, gb = (b >> 5) & 63, bb = b & 31;
    int rf = f >> 11, gf = (f >> 5) & 63, bf = f & 31;
    int r = rb + ((rf - rb) * (int)a + 127) / 255;
    int g = gb + ((gf - gb) * (int)a + 127) / 255;
    int bl = bb + ((bf - bb) * (int)a + 127) / 255;
    return swap16((uint16_t)(r << 11 | g << 5 | bl));
}

static inline void plot(int x, int y, uint16_t c, unsigned a) {
    if (x < 0 || y < 0 || x >= LCD_W || y >= LCD_H) return;
    uint16_t *p = &lcd_fb[y * LCD_W + x];
    *p = blend(*p, c, a);
}

void gfx_fill(uint16_t c) {
    for (int i = 0; i < LCD_W * LCD_H; i++) lcd_fb[i] = c;
}

void gfx_rect(int x, int y, int w, int h, uint16_t c) {
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > LCD_W) w = LCD_W - x;
    if (y + h > LCD_H) h = LCD_H - y;
    for (int j = 0; j < h; j++) {
        uint16_t *p = &lcd_fb[(y + j) * LCD_W + x];
        for (int i = 0; i < w; i++) p[i] = c;
    }
}

// 中心 (cx, cy)、半径 r の円がピクセル (px, py) を覆う割合 (0..255)
static unsigned coverage(float cx, float cy, float r, int px, int py) {
    float dx = (float)px + 0.5f - cx, dy = (float)py + 0.5f - cy;
    float d = sqrtf(dx * dx + dy * dy);
    float cov = r - d + 0.5f;
    if (cov <= 0.0f) return 0;
    if (cov >= 1.0f) return 255;
    return (unsigned)(cov * 255.0f);
}

void gfx_round_rect(int x, int y, int w, int h, int r, uint16_t c) {
    if (r * 2 > h) r = h / 2;
    if (r * 2 > w) r = w / 2;
    if (r <= 0) {
        gfx_rect(x, y, w, h, c);
        return;
    }
    gfx_rect(x + r, y, w - 2 * r, h, c);
    gfx_rect(x, y + r, r, h - 2 * r, c);
    gfx_rect(x + w - r, y + r, r, h - 2 * r, c);
    const float fr = (float)r;
    for (int j = 0; j < r; j++) {
        for (int i = 0; i < r; i++) {
            plot(x + i, y + j, c, coverage(x + fr, y + fr, fr, x + i, y + j));
            plot(x + w - 1 - i, y + j, c, coverage(x + w - fr, y + fr, fr, x + w - 1 - i, y + j));
            plot(x + i, y + h - 1 - j, c, coverage(x + fr, y + h - fr, fr, x + i, y + h - 1 - j));
            plot(x + w - 1 - i, y + h - 1 - j, c,
                 coverage(x + w - fr, y + h - fr, fr, x + w - 1 - i, y + h - 1 - j));
        }
    }
}

void gfx_circle(int cx, int cy, int r, uint16_t c) {
    const float fcx = (float)cx + 0.5f, fcy = (float)cy + 0.5f, fr = (float)r;
    for (int y = cy - r - 1; y <= cy + r + 1; y++)
        for (int x = cx - r - 1; x <= cx + r + 1; x++) plot(x, y, c, coverage(fcx, fcy, fr, x, y));
}

static const glyph_t *glyph(const font_t *f, char ch) {
    unsigned char u = (unsigned char)ch;
    if (u < f->first || u > f->last) u = '?';
    return &f->glyphs[u - f->first];
}

int gfx_text(const font_t *f, int x, int y, const char *s, uint16_t c) {
    for (; *s; s++) {
        const glyph_t *g = glyph(f, *s);
        const uint8_t *bits = f->bits + g->off;
        unsigned n = 0;
        for (int j = 0; j < g->h; j++) {
            for (int i = 0; i < g->w; i++, n++) {
                uint8_t v = bits[n >> 1];
                unsigned a = (n & 1) ? (v & 0x0F) : (v >> 4);
                if (a) plot(x + g->xo + i, y + g->yo + j, c, a * 17);
            }
        }
        x += g->adv;
    }
    return x;
}

int gfx_text_mid(const font_t *f, int x, int cy, const char *s, uint16_t c) {
    const glyph_t *h = glyph(f, 'H');
    return gfx_text(f, x, cy - h->yo - h->h / 2, s, c);
}

int gfx_text_width(const font_t *f, const char *s) {
    int w = 0;
    for (; *s; s++) w += glyph(f, *s)->adv;
    return w;
}
