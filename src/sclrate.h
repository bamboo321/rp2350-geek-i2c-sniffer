// SCL のクロック周波数を測る(PIO1 を使う)
#pragma once
#include <stdint.h>

void sclrate_init(void);
void sclrate_set_pin(unsigned scl_pin);
void sclrate_poll(uint32_t now_ms);
// 直近 0.5 秒で一番短かった周期から求めた周波数 [kHz]。通信がなければ 0
uint32_t sclrate_khz(void);
