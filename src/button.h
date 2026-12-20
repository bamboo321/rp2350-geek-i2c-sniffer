// BOOTSEL ボタン(GEEK で唯一のボタン)
#pragma once
#include <stdint.h>

#define BTN_HOLD1_MS 1000   // これ以上押して離すと HOLD1
#define BTN_HOLD2_MS 3000   // これ以上押して離すと HOLD2

typedef enum {
    BTN_NONE,
    BTN_SHORT,   // 1 秒未満で離した
    BTN_HOLD1,   // 1〜3 秒で離した
    BTN_HOLD2,   // 3 秒以上で離した
} btn_event_t;

// 10ms ごとくらいに呼ぶ。イベントはボタンを離したときに返す
btn_event_t button_poll(uint32_t now_ms);
// 押している時間 [ms]。押していなければ 0(画面に「離すと何が起きるか」を出すため)
uint32_t button_held_ms(uint32_t now_ms);
