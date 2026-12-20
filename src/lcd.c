#include "lcd.h"

#include "gfx.h"

#include "config.h"
#include "hardware/dma.h"
#include "hardware/gpio.h"
#include "hardware/spi.h"
#include "pico/stdlib.h"

// 240x135 のパネルは 240x320 の RAM の一部に載っている
#if LCD_ROTATION == 0
#define LCD_MADCTL 0x70
#define LCD_X_OFF 40
#define LCD_Y_OFF 53
#else
#define LCD_MADCTL 0xA0
#define LCD_X_OFF 40
#define LCD_Y_OFF 52
#endif

static int dma_ch = -1;
static bool flushing;

static void cmd(uint8_t c, const uint8_t *data, size_t n) {
    gpio_put(LCD_PIN_CS, 0);
    gpio_put(LCD_PIN_DC, 0);
    spi_write_blocking(LCD_SPI, &c, 1);
    if (n) {
        gpio_put(LCD_PIN_DC, 1);
        spi_write_blocking(LCD_SPI, data, n);
    }
    gpio_put(LCD_PIN_CS, 1);
}

#define CMD(c, ...)                                         \
    do {                                                    \
        static const uint8_t d_[] = {__VA_ARGS__};          \
        cmd((c), d_, sizeof d_);                            \
    } while (0)

void lcd_init(void) {
    // 32MHz を指定(実際は 31.25MHz)
    spi_init(LCD_SPI, 32 * 1000 * 1000);
    gpio_set_function(LCD_PIN_SCK, GPIO_FUNC_SPI);
    gpio_set_function(LCD_PIN_MOSI, GPIO_FUNC_SPI);

    const uint outs[] = {LCD_PIN_CS, LCD_PIN_DC, LCD_PIN_RST, LCD_PIN_BL};
    for (unsigned i = 0; i < 4; i++) {
        gpio_init(outs[i]);
        gpio_set_dir(outs[i], GPIO_OUT);
    }
    gpio_put(LCD_PIN_CS, 1);
    gpio_put(LCD_PIN_BL, 0);

    gpio_put(LCD_PIN_RST, 1);
    sleep_ms(10);
    gpio_put(LCD_PIN_RST, 0);
    sleep_ms(20);
    gpio_put(LCD_PIN_RST, 1);
    sleep_ms(120);

    // Waveshare 1.14インチ LCD のサンプルと同じ初期化手順
    CMD(0x36, LCD_MADCTL);                  // MADCTL: 横向き
    CMD(0x3A, 0x05);                        // COLMOD: 16 ビット
    CMD(0xB2, 0x0C, 0x0C, 0x00, 0x33, 0x33);
    CMD(0xB7, 0x35);
    CMD(0xBB, 0x19);
    CMD(0xC0, 0x2C);
    CMD(0xC2, 0x01);
    CMD(0xC3, 0x12);
    CMD(0xC4, 0x20);
    CMD(0xC6, 0x0F);
    CMD(0xD0, 0xA4, 0xA1);
    CMD(0xE0, 0xD0, 0x04, 0x0D, 0x11, 0x13, 0x2B, 0x3F, 0x54, 0x4C, 0x18, 0x0D, 0x0B, 0x1F, 0x23);
    CMD(0xE1, 0xD0, 0x04, 0x0C, 0x11, 0x13, 0x2C, 0x3F, 0x44, 0x51, 0x2F, 0x1F, 0x1F, 0x20, 0x23);
    cmd(0x21, NULL, 0);                     // 色反転 ON(IPS パネル)
    cmd(0x11, NULL, 0);                     // スリープ解除
    sleep_ms(120);
    cmd(0x29, NULL, 0);                     // 表示 ON

    dma_ch = dma_claim_unused_channel(true);
    dma_channel_config c = dma_channel_get_default_config(dma_ch);
    channel_config_set_transfer_data_size(&c, DMA_SIZE_8);
    channel_config_set_read_increment(&c, true);
    channel_config_set_write_increment(&c, false);
    channel_config_set_dreq(&c, spi_get_dreq(LCD_SPI, true));
    dma_channel_configure(dma_ch, &c, &spi_get_hw(LCD_SPI)->dr, lcd_fb, 0, false);

    gfx_fill(0);
    lcd_flush_async();
    while (lcd_busy()) lcd_task();
    gpio_put(LCD_PIN_BL, 1);
}

bool lcd_busy(void) { return flushing; }

void lcd_flush_async(void) {
    if (flushing) return;
    const uint16_t x0 = LCD_X_OFF, x1 = LCD_X_OFF + LCD_W - 1;
    const uint16_t y0 = LCD_Y_OFF, y1 = LCD_Y_OFF + LCD_H - 1;
    uint8_t ca[4] = {x0 >> 8, x0 & 0xFF, x1 >> 8, x1 & 0xFF};
    uint8_t ra[4] = {y0 >> 8, y0 & 0xFF, y1 >> 8, y1 & 0xFF};
    cmd(0x2A, ca, 4);
    cmd(0x2B, ra, 4);

    gpio_put(LCD_PIN_CS, 0);
    gpio_put(LCD_PIN_DC, 0);
    const uint8_t ramwr = 0x2C;
    spi_write_blocking(LCD_SPI, &ramwr, 1);
    gpio_put(LCD_PIN_DC, 1);
    flushing = true;
    dma_channel_transfer_from_buffer_now(dma_ch, lcd_fb, sizeof lcd_fb);
}

void lcd_task(void) {
    if (!flushing || dma_channel_is_busy(dma_ch)) return;
    while (spi_is_busy(LCD_SPI)) tight_loop_contents();
    // DMA 送信中に RX FIFO にたまったゴミを捨てる
    while (spi_is_readable(LCD_SPI)) (void)spi_get_hw(LCD_SPI)->dr;
    spi_get_hw(LCD_SPI)->icr = SPI_SSPICR_RORIC_BITS;
    gpio_put(LCD_PIN_CS, 1);
    flushing = false;
}
