// アンチエイリアス付きビットマップフォント(tools/gen_fonts.py で生成)
#pragma once
#include <stdint.h>

typedef struct {
    uint32_t off;      // bits の中の位置(バイト)
    uint8_t w, h;      // 字形の外接矩形
    int8_t xo, yo;     // 描画位置(行の左上)からのずれ
    uint8_t adv;       // 次の文字までの幅
} glyph_t;

typedef struct {
    const uint8_t *bits;     // 4 ビット/ピクセル、上位ニブルが先
    const glyph_t *glyphs;
    uint8_t first, last;
    uint8_t height;          // 行の高さ
    uint8_t ascent;
} font_t;

extern const font_t font_sm;     // 12px 小さなラベル
extern const font_t font_md;     // 15px 見出し・本文
extern const font_t font_big;    // 24px 大きな数値
extern const font_t font_mono;   // 15px 等幅(16 進のデータ)
