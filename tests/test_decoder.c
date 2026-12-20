// decoder.c の単体テスト(PC 上で実行)
//   cc -I../src test_decoder.c ../src/decoder.c && ./a.out
#include <stdio.h>
#include <string.h>

#include "decoder.h"
#include "sniff_proto.h"

#define B(v) ((uint32_t)(v) << 1)          // ACK のバイト
#define BN(v) (((uint32_t)(v) << 1) | 1)   // NACK のバイト

static seg_t got[16];
static int ngot;
static int fails;

static void cb(const seg_t *s, void *ctx) {
    (void)ctx;
    if (ngot < 16) got[ngot] = *s;
    ngot++;
}

static void feed(decoder_t *d, const uint32_t *w, int n) {
    for (int i = 0; i < n; i++) decoder_feed(d, w[i], 12345);
}

static void expect_line(int idx, const char *exp) {
    char buf[200];
    if (idx >= ngot) {
        printf("[NG ] 区間 %d がない(期待: %s)\n", idx, exp);
        fails++;
        return;
    }
    seg_format(&got[idx], buf, sizeof buf);
    const char *body = buf + 12;   // 時刻 "    12.345  " を除く
    int ok = strcmp(body, exp) == 0;
    fails += !ok;
    printf("[%s] %s\n", ok ? "OK " : "NG ", buf);
    if (!ok) printf("      期待: %s\n", exp);
}

static void expect_int(const char *what, long got_v, long exp) {
    int ok = got_v == exp;
    fails += !ok;
    printf("[%s] %s = %ld%s\n", ok ? "OK " : "NG ", what, got_v, ok ? "" : " (期待と違う)");
    if (!ok) printf("      期待: %ld\n", exp);
}

int main(void) {
    decoder_t d;
    decoder_init(&d, cb, NULL);

    // 書き込み、Sr 付き読み出し、アドレス NACK、データ NACK
    const uint32_t w1[] = {
        CAP_START, B(0x50 << 1), B(0x10), B(0xA5), B(0x5A), CAP_STOP,
        CAP_START, B(0x50 << 1), B(0x10),
        CAP_START, B((0x50 << 1) | 1), B(0xA5), BN(0x5A), CAP_STOP,
        CAP_START, BN(0x3C << 1), CAP_STOP,
        CAP_START, B(0x20 << 1), B(0x01), BN(0x02), CAP_STOP,
    };
    feed(&d, w1, sizeof w1 / sizeof w1[0]);
    expect_int("区間の数", ngot, 5);
    expect_line(0, "0x50 W  10 A5 5A  P");
    expect_line(1, "0x50 W  10  Sr");
    expect_line(2, "0x50 R  A5 5A  P");          // 読み出し最後の NACK は正常なので印なし
    expect_line(3, "0x3C W  NACK  P");
    expect_line(4, "0x20 W  01 02!  P");         // 書き込みでの NACK は印あり

    // 観測の途中から: START 前のバイトは数えるだけ
    decoder_reset(&d);
    ngot = 0;
    const uint32_t w2[] = {B(0x11), B(0x22), CAP_STOP, CAP_START, B(0x68 << 1 | 1), BN(0x99), CAP_STOP};
    feed(&d, w2, 7);
    expect_int("途中から: 区間の数", ngot, 1);
    expect_int("途中から: orphan", d.n_orphan, 2);
    expect_line(0, "0x68 R  99  P");

    // アドレスなしの START..STOP、範囲外のワード
    decoder_reset(&d);
    ngot = 0;
    const uint32_t w3[] = {CAP_START, CAP_STOP, CAP_START, CAP_START, B(0x00), CAP_STOP, 0x12345678};
    feed(&d, w3, 7);
    expect_int("空の区間", d.n_empty, 2);
    expect_int("不正なワード", d.n_bad, 1);
    expect_line(0, "0x00 W   P");

    // 長いデータ(SEG_MAX_BYTES 超え)
    decoder_reset(&d);
    ngot = 0;
    decoder_feed(&d, CAP_START, 0);
    decoder_feed(&d, B(0x50 << 1), 0);
    for (int i = 0; i < 40; i++) decoder_feed(&d, B(i), 0);
    decoder_feed(&d, CAP_STOP, 0);
    expect_int("長いデータ: バイト数", got[0].nbytes, 40);
    char buf[200];
    seg_format(&got[0], buf, sizeof buf);
    expect_int("長いデータ: 省略表示あり", strstr(buf, "...(+8)") != NULL, 1);

    // 時刻の書式
    decoder_reset(&d);
    ngot = 0;
    decoder_feed(&d, CAP_START, 61234);
    decoder_feed(&d, B(0x50 << 1), 0);
    decoder_feed(&d, CAP_STOP, 0);
    seg_format(&got[0], buf, sizeof buf);
    expect_int("時刻 61.234", strncmp(buf, "    61.234  ", 12) == 0, 1);

    // 小さなバッファでもあふれない
    int n = seg_format(&got[0], buf, 8);
    expect_int("小さなバッファ", n == 7 && buf[7] == '\0', 1);

    printf("失敗: %d\n", fails);
    return fails ? 1 : 0;
}
