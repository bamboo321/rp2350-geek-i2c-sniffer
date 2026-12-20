// 液晶の画面を PC 上で描いて PPM 画像に書き出す
//   cc -Isrc tests/ui_preview.c src/ui.c src/gfx.c src/fonts.c src/decoder.c -lm && ./a.out <出力先>
#include <stdio.h>
#include <string.h>

#include "decoder.h"
#include "lcd.h"
#include "sniff_proto.h"
#include "ui.h"

static void save_ppm(const char *dir, const char *name) {
    char path[512];
    snprintf(path, sizeof path, "%s/%s.ppm", dir, name);
    FILE *f = fopen(path, "wb");
    if (!f) {
        perror(path);
        return;
    }
    fprintf(f, "P6\n%d %d\n255\n", LCD_W, LCD_H);
    for (int i = 0; i < LCD_W * LCD_H; i++) {
        uint16_t v = (uint16_t)(lcd_fb[i] >> 8 | lcd_fb[i] << 8);   // 送信用の並びを戻す
        unsigned char px[3] = {(unsigned char)((v >> 8) & 0xF8), (unsigned char)((v >> 3) & 0xFC),
                               (unsigned char)((v << 3) & 0xF8)};
        fwrite(px, 1, 3, f);
    }
    fclose(f);
    printf("%s\n", path);
}

static void cb(const seg_t *s, void *ctx) {
    (void)ctx;
    ui_add_seg(s);
}

#define B(v) ((uint32_t)(v) << 1)
#define BN(v) (((uint32_t)(v) << 1) | 1)

static decoder_t d;

static void feed(const uint32_t *w, size_t n) {
    for (size_t i = 0; i < n; i++) decoder_feed(&d, w[i], 0);
}

int main(int argc, char **argv) {
    const char *dir = argc > 1 ? argv[1] : ".";
    decoder_init(&d, cb, NULL);
    ui_init();

    selftest_status_t sts = {.enabled = true, .sent_segs = 1234, .checks = 300,
                             .mismatches = 0, .slave_ok = true, .slave_reads = 75};
    ui_status_t st = {
        .src_self = true, .scl_khz = 0, .sda = true, .scl = true,
        .usb = true, .logging = true, .uptime_ms = 754000, .st = &sts,
    };

    // 0) 何も来ていないとき
    ui_set_screen(SCREEN_LOG);
    ui_render(&st);
    save_ppm(dir, "screen_0_empty");

    // 通信量の履歴を作る(1 秒ごとに少しずつ違う量)
    uint32_t t = 1000;
    for (int sec = 0; sec < 24; sec++) {
        int n = 3 + (sec * 7) % 9;
        for (int k = 0; k < n; k++) {
            const uint32_t w[] = {CAP_START, B(0x76 << 1), B(0xF7),
                                  CAP_START, B(0x76 << 1 | 1), B(0x51), B(0x2A), B(0x80), BN(0x7F), CAP_STOP};
            feed(w, sizeof w / sizeof w[0]);
        }
        t += 1000;
        ui_tick(t);
    }

    // 自己テストと同じやり取り + OLED + 長い書き込み
    for (int k = 0; k < 2; k++) {
        const uint32_t w[] = {
            CAP_START, B(0x50 << 1), B(0x10), B(k), B(~k & 0xFF), CAP_STOP,
            CAP_START, B(0x50 << 1), B(0x10),
            CAP_START, B(0x50 << 1 | 1), B(k), BN(~k & 0xFF), CAP_STOP,
            CAP_START, BN(0x3C << 1), CAP_STOP,
        };
        feed(w, sizeof w / sizeof w[0]);
    }
    decoder_feed(&d, CAP_START, 0);
    decoder_feed(&d, B(0x3D << 1), 0);
    decoder_feed(&d, B(0x40), 0);
    for (int i = 0; i < 40; i++) decoder_feed(&d, B(i * 7), 0);
    decoder_feed(&d, CAP_STOP, 0);
    const uint32_t w2[] = {CAP_START, B(0x20 << 1), B(0x01), BN(0x02), CAP_STOP};
    feed(w2, 5);

    st.scl_khz = 100;
    const char *names[] = {"screen_1_log", "screen_2_devices", "screen_3_bus"};
    for (int s = 0; s < SCREEN_COUNT; s++) {
        ui_set_screen(s);
        ui_render(&st);
        save_ppm(dir, names[s]);
    }

    // 4) 異常があるときのバス画面
    st.scl_stuck = true;
    st.scl = false;
    sts.mismatches = 3;
    sts.slave_ok = false;
    st.usb = false;
    ui_set_screen(SCREEN_BUS);
    ui_render(&st);
    save_ppm(dir, "screen_4_bus_error");

    // 5) 数が大きいとき(NACK と通信量が 4〜5 桁、1MHz、PORT)
    for (int i = 0; i < 12345; i++) {
        const uint32_t w[] = {CAP_START, BN(0x3C << 1), CAP_STOP};
        feed(w, 3);
    }
    for (int i = 0; i < 1234; i++) {
        const uint32_t w[] = {CAP_START, B(0x21 << 1), B(0x00), BN(0xFF), CAP_STOP};
        feed(w, 5);
    }
    t += 1000;
    ui_tick(t);   // 直前の 1 秒に 13579 件
    st.scl_stuck = false;
    st.scl = true;
    st.usb = true;
    st.src_self = false;
    st.scl_khz = 1000;
    ui_render(&st);
    save_ppm(dir, "screen_5_bus_busy");

    // 6) デバイスが多いとき(ページ送りあり)
    for (int a = 0x10; a < 0x17; a++) {
        const uint32_t w[] = {CAP_START, B(a << 1), B(0x00), CAP_STOP};
        feed(w, 4);
    }
    ui_set_screen(SCREEN_DEVICES);
    st.uptime_ms = 0;
    ui_render(&st);
    save_ppm(dir, "screen_6_devices_paged");

    // 7) ボタンを押している途中(0.6 秒 / 1.8 秒 / 3.2 秒)と、離したあとのお知らせ
    ui_set_screen(SCREEN_LOG);
    st.src_self = true;
    const uint32_t holds[] = {600, 1800, 3200};
    const char *hn[] = {"screen_7a_hold_short", "screen_7b_hold_mode", "screen_7c_hold_clear"};
    for (int i = 0; i < 3; i++) {
        st.hold_ms = holds[i];
        ui_render(&st);
        save_ppm(dir, hn[i]);
    }
    st.hold_ms = 0;
    ui_toast("PORT mode", st.uptime_ms);
    ui_render(&st);
    save_ppm(dir, "screen_7d_toast");
    return 0;
}
