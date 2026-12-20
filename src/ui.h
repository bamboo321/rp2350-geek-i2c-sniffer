// 液晶の画面(ログ / デバイス / バスの状態)
#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "decoder.h"
#include "selftest.h"

enum { SCREEN_LOG, SCREEN_DEVICES, SCREEN_BUS, SCREEN_COUNT };

typedef struct {
    bool src_self;              // true = 自己テストの線(GP4/GP5)、false = I2C ポート(GP28/GP29)
    uint32_t scl_khz;
    bool sda, scl;              // 今の線のレベル
    bool sda_stuck, scl_stuck;  // Low に張り付いている
    uint32_t orphan, empty, bad, stalls;
    bool usb;
    uint32_t usb_drop;
    bool logging;
    uint32_t uptime_ms;
    uint32_t hold_ms;           // ボタンを押している時間(0 = 押していない)
    const selftest_status_t *st;
} ui_status_t;

void ui_init(void);
void ui_add_seg(const seg_t *s);
void ui_tick(uint32_t now_ms);   // 1 秒ごとの通信量を記録する(メインループで呼ぶ)
void ui_clear(void);
void ui_next_screen(void);
void ui_set_screen(int screen);
void ui_render(const ui_status_t *st);
// 画面の下に短いお知らせを出す(1.5 秒)
void ui_toast(const char *msg, uint32_t now_ms);

uint32_t ui_seg_total(void);
uint32_t ui_byte_total(void);
uint32_t ui_nack_total(void);
