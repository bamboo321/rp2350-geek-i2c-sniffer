// PIO のワード列を I2C のトランザクションに組み立てる(pico 非依存)
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SEG_MAX_BYTES 32

enum seg_end {
    SEG_END_STOP,      // STOP で終わった
    SEG_END_RESTART,   // Repeated START で次に続く
};

// START(または Sr)から、次の START か STOP までの 1 区間
typedef struct {
    uint32_t t_ms;              // START を処理した時刻(目安)
    uint8_t addr;               // 7 ビットアドレス
    bool read;                  // R/W ビット
    bool addr_nack;             // アドレスに応答がなかった
    uint8_t end;                // enum seg_end
    uint16_t nbytes;            // データのバイト数(SEG_MAX_BYTES を超えることもある)
    uint8_t data[SEG_MAX_BYTES];
    uint32_t nack_mask;         // データの各バイトの NACK(先頭 32 バイト分)
} seg_t;

typedef void (*seg_cb_t)(const seg_t *seg, void *ctx);

typedef struct {
    int state;
    seg_t cur;
    seg_cb_t cb;
    void *ctx;
    uint32_t n_orphan;   // START より前に来たバイト(観測の開始直後など)
    uint32_t n_empty;    // アドレスのない START..STOP
    uint32_t n_bad;      // 形式の合わないワード
} decoder_t;

void decoder_init(decoder_t *d, seg_cb_t cb, void *ctx);
void decoder_reset(decoder_t *d);   // 状態と統計を消す
void decoder_feed(decoder_t *d, uint32_t word, uint32_t now_ms);

// NACK として表示すべきバイトか。読み出しの最後の NACK は正常なので false
bool seg_byte_is_error_nack(const seg_t *s, unsigned i);

// 1 行のテキストにする(USB 出力用)。例: "   12.345  0x50 W  10 A5 5A  P"
int seg_format(const seg_t *s, char *buf, size_t len);
