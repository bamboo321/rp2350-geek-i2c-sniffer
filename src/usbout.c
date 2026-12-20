#include "usbout.h"

#include <string.h>

#include "pico/stdio_usb.h"
#include "tusb.h"

// PICO_STDIO_USB_ENABLE_IRQ_BACKGROUND_TASK=0 でビルドしているので、
// tud_task() はここ(メインループ)からしか呼ばれない。TinyUSB を直接使っても競合しない。

#define QSIZE 16384u
static char q[QSIZE];
static uint32_t qhead, qtail;   // head = 書き込み位置, tail = 読み出し位置
static uint32_t dropped;

void usbout_init(void) { stdio_usb_init(); }

bool usbout_connected(void) { return tud_cdc_connected(); }

void usbout_task(void) {
    tud_task();
    if (!tud_cdc_connected()) {
        qtail = qhead;   // 誰も聞いていないので捨てる
        return;
    }
    while (qtail != qhead) {
        uint32_t avail = tud_cdc_write_available();
        if (!avail) break;
        uint32_t t = qtail % QSIZE, h = qhead % QSIZE;
        uint32_t chunk = (h > t) ? h - t : QSIZE - t;
        if (chunk > avail) chunk = avail;
        uint32_t w = tud_cdc_write(&q[t], chunk);
        qtail += w;
        if (w < chunk) break;
    }
    tud_cdc_write_flush();
}

bool usbout_puts(const char *s) {
    if (!tud_cdc_connected()) return false;
    uint32_t n = (uint32_t)strlen(s);
    if (QSIZE - (qhead - qtail) < n) {
        dropped++;
        return false;
    }
    for (uint32_t i = 0; i < n; i++) q[(qhead + i) % QSIZE] = s[i];
    qhead += n;
    return true;
}

int usbout_getc(void) {
    if (!tud_cdc_connected() || !tud_cdc_available()) return -1;
    return tud_cdc_read_char();
}

uint32_t usbout_dropped(void) { return dropped; }
