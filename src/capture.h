// PIO + DMA による I2C キャプチャ
#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "sniff_proto.h"

void capture_init(void);
// 監視するピンを切り替える(SCL = sda_pin + 1)。たまっていたデータは捨てる
void capture_set_pins(unsigned sda_pin);
// リングバッファから 1 ワード取り出す。空なら false
bool capture_pop(uint32_t *word);
// PIO の RX FIFO があふれたか(読むとクリアされる)
bool capture_take_stall(void);
