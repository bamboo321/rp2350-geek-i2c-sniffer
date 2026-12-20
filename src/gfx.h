// フレームバッファへの描画(ハードウェア非依存。PC でのプレビューにも使う)
#pragma once
#include <stdint.h>

#include "fonts.h"
#include "lcd.h"

void gfx_fill(uint16_t c);
void gfx_rect(int x, int y, int w, int h, uint16_t c);
// 角の丸い四角(角はアンチエイリアス)
void gfx_round_rect(int x, int y, int w, int h, int r, uint16_t c);
void gfx_circle(int cx, int cy, int r, uint16_t c);

// 文字列を描く(背景はそのまま残して重ねる)。y は行の上端。戻り値は右端の x
int gfx_text(const font_t *f, int x, int y, const char *s, uint16_t c);
// 大文字の高さの中央が cy に来るように描く
int gfx_text_mid(const font_t *f, int x, int cy, const char *s, uint16_t c);
int gfx_text_width(const font_t *f, const char *s);
