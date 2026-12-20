// USB シリアル出力。ホストが読まなくても止まらない(あふれた分は捨てて数える)
#pragma once
#include <stdbool.h>
#include <stdint.h>

void usbout_init(void);
void usbout_task(void);          // メインループで毎回呼ぶ(tud_task もここで回す)
bool usbout_connected(void);
bool usbout_puts(const char *s); // 入りきらなければ false(何も書かない)
int usbout_getc(void);           // 受信した 1 文字。なければ -1
uint32_t usbout_dropped(void);   // 捨てた行の数
