// ST7789 1.14インチ (240x135) のフレームバッファ型ドライバ
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define LCD_W 240
#define LCD_H 135

// RGB565。SPI に 8 ビットずつ送るので、上位バイトが先になるよう入れ替えて持つ
#define RGB565_(r, g, b) ((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3))
#define RGB(r, g, b) ((uint16_t)((RGB565_(r, g, b) >> 8) | (RGB565_(r, g, b) << 8)))

extern uint16_t lcd_fb[LCD_W * LCD_H];

void lcd_init(void);
bool lcd_busy(void);            // 転送中なら true
void lcd_flush_async(void);     // フレームバッファを DMA で送り始める
void lcd_task(void);            // 転送の後始末(メインループで呼ぶ)
