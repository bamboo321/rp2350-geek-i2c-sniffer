#include "button.h"

#include <stdbool.h>

#include "hardware/structs/ioqspi.h"
#include "hardware/structs/sio.h"
#include "hardware/sync.h"
#include "pico/stdlib.h"

// BOOTSEL ボタンはフラッシュの CS 線につながっている。読む間は CS の出力を止めるので、
// その間フラッシュは使えない。この関数は RAM に置き、割り込みも止める。
// (pico-examples の picoboard/button と同じ方法)
// io_qspi の io[] は SCLK, SS, SD0..SD3 の順。RP2350 では USB の 2 本は io[] の外の
// 別の項目なので、SS はどちらのチップでも io[1]。SIO で読むビットの位置だけが違う
#define CS_INDEX 1
#if PICO_RP2040
#define CS_IN_BIT (1u << CS_INDEX)
#else
#define CS_IN_BIT SIO_GPIO_HI_IN_QSPI_CSN_BITS
#endif

static bool __no_inline_not_in_flash_func(bootsel_pressed)(void) {
    const uint cs_index = CS_INDEX;
    uint32_t flags = save_and_disable_interrupts();
    hw_write_masked(&ioqspi_hw->io[cs_index].ctrl,
                    GPIO_OVERRIDE_LOW << IO_QSPI_GPIO_QSPI_SS_CTRL_OEOVER_LSB,
                    IO_QSPI_GPIO_QSPI_SS_CTRL_OEOVER_BITS);
    for (volatile int i = 0; i < 1000; ++i);
    bool pressed = !(sio_hw->gpio_hi_in & CS_IN_BIT);
    hw_write_masked(&ioqspi_hw->io[cs_index].ctrl,
                    GPIO_OVERRIDE_NORMAL << IO_QSPI_GPIO_QSPI_SS_CTRL_OEOVER_LSB,
                    IO_QSPI_GPIO_QSPI_SS_CTRL_OEOVER_BITS);
    restore_interrupts(flags);
    return pressed;
}

static bool stable;
static uint32_t pressed_at;

btn_event_t button_poll(uint32_t now_ms) {
    static bool last_raw;
    static uint32_t changed_at;

    bool raw = bootsel_pressed();
    if (raw != last_raw) {
        last_raw = raw;
        changed_at = now_ms;
    }
    if (raw == stable || now_ms - changed_at < 30) return BTN_NONE;   // チャタリング除去

    stable = raw;
    if (stable) {
        pressed_at = now_ms;
        return BTN_NONE;
    }
    // 離したときに、押していた長さで決める
    uint32_t held = now_ms - pressed_at;
    if (held >= BTN_HOLD2_MS) return BTN_HOLD2;
    if (held >= BTN_HOLD1_MS) return BTN_HOLD1;
    return BTN_SHORT;
}

uint32_t button_held_ms(uint32_t now_ms) {
    return stable ? now_ms - pressed_at : 0;
}
