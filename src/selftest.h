// 自己テスト: UART ポート (GP4/GP5) で I2C マスター、SWD ポート (GP2/GP3) で偽スレーブを動かす
#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    bool enabled;
    uint32_t sent_segs;     // 送ったはずの区間(START..Sr/P)の数
    uint32_t checks;        // 照合した回数
    uint32_t mismatches;    // スニファーが見た数と合わなかった回数
    bool slave_ok;          // 偽スレーブから書いた値が読み戻せた
    uint32_t slave_reads;   // 読み戻しを試した回数
} selftest_status_t;

void selftest_init(void);
void selftest_enable(bool on);
// seen_segs: スニファーがこれまでに組み立てた区間の数
// verify: スニファーが自己テストの線(GP4/GP5)を見ているときだけ true にして照合する
void selftest_task(uint32_t now_ms, uint32_t seen_segs, bool verify);
// 照合の基準をそろえ直す(統計を消したときなど)
void selftest_resync(uint32_t seen_segs);
const selftest_status_t *selftest_status(void);
