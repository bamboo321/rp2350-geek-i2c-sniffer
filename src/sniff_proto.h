// PIO が出すワードの形式。ホスト側のテストからも使うので pico の依存なし。
#pragma once
#include <stdint.h>

#define CAP_START 0xFFFFFFFFu   // START または Repeated START
#define CAP_STOP  0xFFFFFFFEu   // STOP
// それ以外で 0x200 未満: (byte << 1) | nack

static inline int cap_is_data(uint32_t w) { return w < 0x200u; }
static inline uint8_t cap_byte(uint32_t w) { return (uint8_t)(w >> 1); }
static inline int cap_nack(uint32_t w) { return (int)(w & 1u); }
