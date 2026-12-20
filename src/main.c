// RP2350-GEEK / RP2040-GEEK I2C スニファー
//
//   - PIO で I2C を受動的に読み取り、DMA でリングバッファにためる
//   - 液晶に ログ / アドレス別 / バスの状態 を表示(BOOTSEL ボタンで切り替え)
//   - USB シリアルにテキストのログを流す
//   - 自己テスト: GP4/GP5 で I2C マスター、GP2/GP3 で偽スレーブを動かして自分で読む

#include <stdio.h>
#include <string.h>

#include "button.h"
#include "capture.h"
#include "config.h"
#include "decoder.h"
#include "hardware/gpio.h"
#include "lcd.h"
#include "pico/stdlib.h"
#include "sclrate.h"
#include "selftest.h"
#include "ui.h"
#include "usbout.h"

static decoder_t dec;
static bool src_self;
static bool logging = true;
static uint32_t stalls;
static uint32_t sda_high_at, scl_high_at;   // 線が最後に High だった時刻(張り付きの検出用)

static unsigned src_sda(void) { return src_self ? ST_MASTER_SDA : PORT_SDA; }

static void on_seg(const seg_t *s, void *ctx) {
    (void)ctx;
    ui_add_seg(s);
    if (logging && usbout_connected()) {
        char line[200];
        int n = seg_format(s, line, sizeof line - 2);
        line[n] = '\r';
        line[n + 1] = '\n';
        line[n + 2] = '\0';
        usbout_puts(line);
    }
}

static void apply_source(bool self) {
    src_self = self;
    capture_set_pins(src_sda());
    sclrate_set_pin(src_sda() + 1);
    decoder_reset(&dec);
    selftest_resync(ui_seg_total());
    sda_high_at = scl_high_at = to_ms_since_boot(get_absolute_time());   // 前の線の状態を持ち越さない
}

// 本番 ⇔ 自己テスト: 監視先と自己テストの信号をまとめて切り替える
//   自己テスト = SELF(GP4/GP5)を監視 + 信号を出す
//   本番       = PORT(GP28/GP29)を監視 + 信号を止める
static void set_mode(bool selftest, uint32_t now) {
    selftest_enable(selftest);
    apply_source(selftest);
    ui_toast(selftest ? "SELF-TEST mode" : "PORT mode", now);
    usbout_puts(selftest ? "mode: SELF-TEST (GP4/GP5, generator on)\r\n"
                         : "mode: PORT (GP28/GP29, generator off)\r\n");
}

static void clear_all(void) {
    ui_clear();
    decoder_reset(&dec);
    stalls = 0;
    selftest_resync(0);
}

static void print_help(void) {
    usbout_puts("\r\n== GEEK I2C sniffer ==\r\n"
                "  m : mode SELF-TEST <-> PORT (source + generator)\r\n"
                "  s : source only SELF(GP4/5) <-> PORT(GP28/29)\r\n"
                "  g : generator only on/off\r\n"
                "  c : clear      l : log on/off\r\n"
                "  1/2/3 : screen Log/Devices/Bus\r\n"
                "  i : status     h : this help\r\n"
                "(type the letter, then Enter)\r\n"
                "format: <sec.ms>  <addr> <R/W>  <data...>  <P|Sr>\r\n"
                "        XX! = NACK (last byte of a read is not marked)\r\n\r\n");
}

static void print_status(void) {
    char t[256];
    const selftest_status_t *st = selftest_status();
    snprintf(t, sizeof t,
             "source=%s scl=%lukHz trans=%lu bytes=%lu nack=%lu orphan=%lu empty=%lu bad=%lu "
             "overrun=%lu usb_drop=%lu gen=%s sent=%lu miss=%lu/%lu slave=%s\r\n",
             src_self ? "SELF" : "PORT", (unsigned long)sclrate_khz(),
             (unsigned long)ui_seg_total(), (unsigned long)ui_byte_total(),
             (unsigned long)ui_nack_total(), (unsigned long)dec.n_orphan,
             (unsigned long)dec.n_empty, (unsigned long)dec.n_bad, (unsigned long)stalls,
             (unsigned long)usbout_dropped(), st->enabled ? "on" : "off",
             (unsigned long)st->sent_segs, (unsigned long)st->mismatches,
             (unsigned long)st->checks, st->slave_ok ? "ok" : "none");
    usbout_puts(t);
}

static void handle_command(int c, uint32_t now) {
    switch (c) {
    case 'm': set_mode(!src_self, now); break;
    case 's': apply_source(!src_self); usbout_puts(src_self ? "source: SELF\r\n" : "source: PORT\r\n"); break;
    case 'g':
        selftest_enable(!selftest_status()->enabled);
        selftest_resync(ui_seg_total());
        usbout_puts(selftest_status()->enabled ? "generator: on\r\n" : "generator: off\r\n");
        break;
    case 'c': clear_all(); usbout_puts("cleared\r\n"); break;
    case 'l': logging = !logging; usbout_puts(logging ? "log: on\r\n" : "log: off\r\n"); break;
    case '1': case '2': case '3': ui_set_screen(c - '1'); break;
    case 'i': print_status(); break;
    case 'h': case '?': print_help(); break;
    default: break;
    }
}

int main(void) {
    lcd_init();       // 約 250ms かかるので USB より先に済ませる
    usbout_init();

    // I2C ポートは入力専用。起動時のプルダウンを外し、弱いプルアップ(約 50kΩ)にする。
    // I2C はもともとプルアップのバスなので相手への影響はほぼなく、何もつないでいないときに
    // 線が浮いてノイズを拾うのを防げる(RP2350 のエラッタ E9 の対策にもなる)
    gpio_init(PORT_SDA);
    gpio_init(PORT_SCL);
    gpio_pull_up(PORT_SDA);
    gpio_pull_up(PORT_SCL);

    decoder_init(&dec, on_seg, NULL);
    ui_init();
    capture_init();
    sclrate_init();
    selftest_init();
    selftest_enable(SNIFF_SELFTEST_DEFAULT);
    apply_source(SNIFF_SELFTEST_DEFAULT);

    bool was_connected = false;
    char cmd_buf[4];
    int cmd_len = 0;
    uint32_t next_10ms = 0, next_ui = 0;
    bool sda = true, scl = true;

    while (true) {
        usbout_task();
        uint32_t now = to_ms_since_boot(get_absolute_time());

        // キャプチャしたワードを解析(1 回に処理する量は区切る)
        uint32_t w;
        for (int i = 0; i < 4096 && capture_pop(&w); i++) decoder_feed(&dec, w, now);
        if (capture_take_stall()) stalls++;

        sclrate_poll(now);
        ui_tick(now);
        selftest_task(now, ui_seg_total(), src_self);

        bool conn = usbout_connected();
        if (conn && !was_connected) print_help();
        was_connected = conn;
        // コマンドは「1 文字 + Enter」。ホストの端末がエコーを返しても、
        // ヘルプやログの行は 1 文字だけの行にならないのでコマンドとして扱われない
        int c;
        while ((c = usbout_getc()) >= 0) {
            if (c == '\r' || c == '\n') {
                if (cmd_len == 1) handle_command(cmd_buf[0], now);
                cmd_len = 0;
            } else if (c != ' ' && c != '\t') {
                if (cmd_len < (int)sizeof cmd_buf) cmd_buf[cmd_len] = (char)c;
                cmd_len++;
            }
        }

        if ((int32_t)(now - next_10ms) >= 0) {
            next_10ms = now + 10;
            // 短押し: 画面を切り替える / 1〜3 秒: 本番 ⇔ 自己テスト / 3 秒以上: 消去
            switch (button_poll(now)) {
            case BTN_SHORT: ui_next_screen(); next_ui = now; usbout_puts("button: next screen\r\n"); break;
            case BTN_HOLD1: set_mode(!src_self, now); next_ui = now; break;
            case BTN_HOLD2:
                clear_all();
                ui_toast("Cleared", now);
                next_ui = now;
                usbout_puts("button: clear\r\n");
                break;
            default: break;
            }
            // 押している間は、ガイドがなめらかに進むよう描き直しを早める
            if (button_held_ms(now) && (int32_t)(next_ui - now) > 40) next_ui = now + 40;
            sda = gpio_get(src_sda());
            scl = gpio_get(src_sda() + 1);
            if (sda) sda_high_at = now;
            if (scl) scl_high_at = now;
        }

        lcd_task();
        if ((int32_t)(now - next_ui) >= 0 && !lcd_busy()) {
            next_ui = now + 100;
            ui_status_t st = {
                .src_self = src_self,
                .scl_khz = sclrate_khz(),
                .sda = sda,
                .scl = scl,
                .sda_stuck = now - sda_high_at > 200,
                .scl_stuck = now - scl_high_at > 200,
                .orphan = dec.n_orphan,
                .empty = dec.n_empty,
                .bad = dec.n_bad,
                .stalls = stalls,
                .usb = conn,
                .usb_drop = usbout_dropped(),
                .logging = logging,
                .uptime_ms = now,
                .hold_ms = button_held_ms(now),
                .st = selftest_status(),
            };
            ui_render(&st);
            lcd_flush_async();
        }
    }
}
