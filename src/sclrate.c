#include "sclrate.h"

#include "hardware/clocks.h"
#include "hardware/pio.h"
#include "scl_period.pio.h"

static const PIO pio = pio1;
static uint sm, prog_offset;
static uint32_t min_loops = UINT32_MAX;
static uint32_t window_end;
static uint32_t khz;

void sclrate_init(void) {
    prog_offset = pio_add_program(pio, &scl_period_program);
    sm = pio_claim_unused_sm(pio, true);
}

void sclrate_set_pin(unsigned scl_pin) {
    pio_sm_set_enabled(pio, sm, false);
    pio_sm_config c = scl_period_program_get_default_config(prog_offset);
    sm_config_set_in_pins(&c, scl_pin);
#if PICO_PIO_VERSION > 0
    sm_config_set_in_pin_count(&c, 1);
#endif
    sm_config_set_jmp_pin(&c, scl_pin);
    sm_config_set_clkdiv(&c, 1.0f);
    pio_sm_init(pio, sm, prog_offset, &c);
    pio_sm_set_enabled(pio, sm, true);
    min_loops = UINT32_MAX;
    khz = 0;
}

void sclrate_poll(uint32_t now_ms) {
    while (!pio_sm_is_rx_fifo_empty(pio, sm)) {
        uint32_t n = pio_sm_get(pio, sm);
        // 8 ループ未満(約 6MHz 超)はノイズとみなす
        if (n >= 8 && n < min_loops) min_loops = n;
    }
    if ((int32_t)(now_ms - window_end) >= 0) {
        if (min_loops == UINT32_MAX) {
            khz = 0;
        } else {
            uint32_t cycles = 2 * min_loops + 4;
            khz = (clock_get_hz(clk_sys) / cycles + 500) / 1000;
        }
        min_loops = UINT32_MAX;
        window_end = now_ms + 500;
    }
}

uint32_t sclrate_khz(void) { return khz; }
