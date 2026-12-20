#include "capture.h"

#include "hardware/dma.h"
#include "hardware/pio.h"
#include "i2c_sniff.pio.h"

// DMA のリング機能で書き込み先を回す。32KB(8192 ワード)が上限。
// 400kHz で休みなく通信しても 180ms 分ためられる。
#define RING_SIZE_BITS 15
#define RING_WORDS (1u << (RING_SIZE_BITS - 2))
static uint32_t ring[RING_WORDS] __attribute__((aligned(1u << RING_SIZE_BITS)));

// 制御用 DMA が読み出す値。BOOTSEL ボタンを読む間はフラッシュが使えないので RAM に置く
static uint32_t rearm_count = RING_WORDS;

static const PIO pio = pio0;
static uint sm;
static uint prog_offset;
static int dma_data, dma_ctrl;
static uint32_t rd;

static inline uint32_t write_index(void) {
    return ((uint32_t)dma_hw->ch[dma_data].write_addr - (uint32_t)ring) / 4u & (RING_WORDS - 1);
}

void capture_init(void) {
    prog_offset = pio_add_program(pio, &i2c_sniff_program);
    sm = pio_claim_unused_sm(pio, true);
    dma_data = dma_claim_unused_channel(true);
    dma_ctrl = dma_claim_unused_channel(true);

    // 制御チャンネル: データチャンネルの転送数を書き戻して再起動する
    dma_channel_config cc = dma_channel_get_default_config(dma_ctrl);
    channel_config_set_transfer_data_size(&cc, DMA_SIZE_32);
    channel_config_set_read_increment(&cc, false);
    channel_config_set_write_increment(&cc, false);
    dma_channel_configure(dma_ctrl, &cc, &dma_hw->ch[dma_data].al1_transfer_count_trig,
                          &rearm_count, 1, false);

    // データチャンネル: PIO RX FIFO -> リングバッファ
    dma_channel_config dc = dma_channel_get_default_config(dma_data);
    channel_config_set_transfer_data_size(&dc, DMA_SIZE_32);
    channel_config_set_read_increment(&dc, false);
    channel_config_set_write_increment(&dc, true);
    channel_config_set_ring(&dc, true, RING_SIZE_BITS);
    channel_config_set_dreq(&dc, pio_get_dreq(pio, sm, false));
    channel_config_set_chain_to(&dc, dma_ctrl);
    dma_channel_configure(dma_data, &dc, ring, &pio->rxf[sm], RING_WORDS, true);
    rd = 0;
}

void capture_set_pins(unsigned sda_pin) {
    pio_sm_set_enabled(pio, sm, false);

    pio_sm_config c = i2c_sniff_program_get_default_config(prog_offset);
    sm_config_set_in_pins(&c, sda_pin);              // bit0 = SDA, bit1 = SCL
#if PICO_PIO_VERSION > 0
    sm_config_set_in_pin_count(&c, 2);               // RP2350: 残りのピンは 0 として読む
#endif
    sm_config_set_jmp_pin(&c, sda_pin);
    sm_config_set_in_shift(&c, false, true, 9);      // 左シフト、9 ビットで自動 push
    sm_config_set_out_shift(&c, true, false, 32);    // OSR は SCL を読む作業用
    sm_config_set_clkdiv(&c, 1.0f);
    // ピンの機能(SIO や I2C)は変えない。PIO は入力をどの機能からでも読める
    pio_sm_init(pio, sm, prog_offset + i2c_sniff_offset_entry, &c);
    pio->fdebug = 1u << (PIO_FDEBUG_RXSTALL_LSB + sm);

    rd = write_index();   // 古いデータは捨てる
    pio_sm_set_enabled(pio, sm, true);
}

bool capture_pop(uint32_t *word) {
    if (rd == write_index()) return false;
    *word = ring[rd];
    rd = (rd + 1) & (RING_WORDS - 1);
    return true;
}

bool capture_take_stall(void) {
    const uint32_t bit = 1u << (PIO_FDEBUG_RXSTALL_LSB + sm);
    if (!(pio->fdebug & bit)) return false;
    pio->fdebug = bit;
    return true;
}
