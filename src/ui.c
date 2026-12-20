#include "ui.h"

#include <stdio.h>
#include <string.h>

#include "button.h"
#include "gfx.h"

// ---- 色(ダークテーマ) ----
#define C_BG      RGB(13, 17, 23)
#define C_BAR     RGB(22, 27, 34)
#define C_CARD    RGB(28, 34, 44)
#define C_STRIPE  RGB(19, 24, 31)
#define C_TEXT    RGB(230, 237, 243)
#define C_MUTED   RGB(125, 133, 144)
#define C_FAINT   RGB(60, 68, 80)
#define C_ACCENT  RGB(88, 166, 255)
#define C_CHIP    RGB(31, 52, 86)
#define C_WRITE   RGB(245, 182, 66)
#define C_READ    RGB(64, 214, 190)
#define C_NACK    RGB(248, 81, 73)
#define C_NACK_BG RGB(80, 28, 30)
#define C_OK      RGB(63, 185, 80)

#define BAR_H 20

// ---- ログの行: Repeated START でつながった区間は 1 行にまとめる ----
#define ROW_BYTES 8
#define LOG_ROWS 6

typedef struct {
    uint8_t addr;
    bool addr_nack;
    bool has_w, has_r;
    uint8_t nw, nr;          // 保存したバイト数
    uint16_t tw, tr;         // 実際のバイト数
    uint8_t w[ROW_BYTES], r[ROW_BYTES];
    uint8_t w_err;           // 書き込みで NACK されたバイト(ビットごと)
} row_t;

static row_t rows[LOG_ROWS];
static unsigned row_head, row_count;
static bool row_open;        // 直前の区間が Sr で終わった

typedef struct {
    uint32_t wr, rd, nack;
} dev_stat_t;

static dev_stat_t devs[128];
static uint32_t seg_total, byte_total, nack_addr, nack_data;
static int screen;

// 1 秒ごとの区間数(スパークライン用)
#define HIST 20
static uint16_t hist[HIST];
static unsigned hist_head;
static uint32_t hist_last_total, hist_next_ms, rate_now;

void ui_init(void) { ui_clear(); }

void ui_clear(void) {
    memset(rows, 0, sizeof rows);
    memset(devs, 0, sizeof devs);
    memset(hist, 0, sizeof hist);
    row_head = row_count = 0;
    row_open = false;
    seg_total = byte_total = nack_addr = nack_data = 0;
    hist_last_total = 0;
    rate_now = 0;
}

uint32_t ui_seg_total(void) { return seg_total; }
uint32_t ui_byte_total(void) { return byte_total; }
uint32_t ui_nack_total(void) { return nack_addr + nack_data; }

void ui_next_screen(void) { screen = (screen + 1) % SCREEN_COUNT; }
void ui_set_screen(int s) {
    if (s >= 0 && s < SCREEN_COUNT) screen = s;
}

void ui_tick(uint32_t now_ms) {
    if ((int32_t)(now_ms - hist_next_ms) < 0) return;
    hist_next_ms = now_ms + 1000;
    uint32_t d = seg_total - hist_last_total;
    hist_last_total = seg_total;
    hist[hist_head] = d > 0xFFFF ? 0xFFFF : (uint16_t)d;
    hist_head = (hist_head + 1) % HIST;
    rate_now = d;
}

static void row_append(uint8_t *buf, uint8_t *n, uint16_t *total, const seg_t *s, uint8_t *err) {
    unsigned avail = s->nbytes < SEG_MAX_BYTES ? s->nbytes : SEG_MAX_BYTES;
    for (unsigned i = 0; i < avail && *n < ROW_BYTES; i++) {
        if (err && seg_byte_is_error_nack(s, i)) *err |= (uint8_t)(1u << *n);
        buf[(*n)++] = s->data[i];
    }
    *total = (uint16_t)(*total + s->nbytes);
}

void ui_add_seg(const seg_t *s) {
    // 統計
    seg_total++;
    byte_total += s->nbytes;
    dev_stat_t *d = &devs[s->addr & 0x7F];
    if (s->read) d->rd++;
    else d->wr++;
    if (s->addr_nack) {
        d->nack++;
        nack_addr++;
    } else {
        for (unsigned i = 0; i < s->nbytes && i < SEG_MAX_BYTES; i++)
            if (seg_byte_is_error_nack(s, i)) {
                d->nack++;
                nack_data++;
            }
    }

    // ログの行
    row_t *r;
    unsigned last = (row_head + LOG_ROWS - 1) % LOG_ROWS;
    if (row_open && row_count && rows[last].addr == s->addr) {
        r = &rows[last];
    } else {
        r = &rows[row_head];
        memset(r, 0, sizeof *r);
        r->addr = s->addr;
        row_head = (row_head + 1) % LOG_ROWS;
        if (row_count < LOG_ROWS) row_count++;
    }
    if (s->addr_nack) r->addr_nack = true;
    if (s->read) {
        r->has_r = true;
        row_append(r->r, &r->nr, &r->tr, s, NULL);
    } else {
        r->has_w = true;
        row_append(r->w, &r->nw, &r->tw, s, &r->w_err);
    }
    row_open = s->end == SEG_END_RESTART;
}

// ---- 部品 ----

static const char *device_name(uint8_t a) {
    // よくあるチップの「たぶんこれ」。同じアドレスを使う別のチップもある
    if (a >= 0x50 && a <= 0x57) return "EEPROM";
    if (a == 0x3C || a == 0x3D) return "SSD1306";
    if (a == 0x76 || a == 0x77) return "BME280";
    if (a == 0x68) return "RTC/IMU";
    if (a == 0x69) return "IMU";
    if (a == 0x44 || a == 0x45) return "SHT3x";
    if (a == 0x38) return "AHT20";
    if (a == 0x23) return "BH1750";
    if (a == 0x29) return "VL53L0X";
    if (a >= 0x48 && a <= 0x4B) return "ADS1115";
    if (a >= 0x40 && a <= 0x41) return "INA219";
    if (a >= 0x20 && a <= 0x27) return "IO exp";
    return "";
}

// 大きな数を 4 文字以内に縮める: 999, 1.2k, 12k, 123k, 1.2M, 12M
static void compact(char *buf, size_t len, uint32_t v) {
    if (v < 1000) snprintf(buf, len, "%lu", (unsigned long)v);
    else if (v < 10000) snprintf(buf, len, "%lu.%luk", (unsigned long)(v / 1000), (unsigned long)(v / 100 % 10));
    else if (v < 1000000) snprintf(buf, len, "%luk", (unsigned long)(v / 1000));
    else if (v < 10000000) snprintf(buf, len, "%lu.%luM", (unsigned long)(v / 1000000), (unsigned long)(v / 100000 % 10));
    else snprintf(buf, len, "%luM", (unsigned long)(v / 1000000));
}

static void top_bar(const char *title, const char *sub, const ui_status_t *st) {
    gfx_rect(0, 0, LCD_W, BAR_H, C_BAR);

    // 画面の位置を示す点。左端に固定して、タイトルの長さで動かないようにする
    for (int i = 0; i < SCREEN_COUNT; i++)
        gfx_circle(9 + i * 8, BAR_H / 2, i == screen ? 3 : 2, i == screen ? C_ACCENT : C_FAINT);

    int x = gfx_text_mid(&font_md, 9 + SCREEN_COUNT * 8 + 4, BAR_H / 2, title, C_TEXT);
    if (sub) gfx_text_mid(&font_sm, x + 5, BAR_H / 2, sub, C_MUTED);

    // 右: クロックと監視元
    char buf[24];
    if (st->scl_khz >= 1000)
        snprintf(buf, sizeof buf, "%lu.%lu MHz", (unsigned long)(st->scl_khz / 1000),
                 (unsigned long)(st->scl_khz / 100 % 10));
    else if (st->scl_khz) snprintf(buf, sizeof buf, "%lu kHz", (unsigned long)st->scl_khz);
    else snprintf(buf, sizeof buf, "idle");
    const char *src = st->src_self ? "SELF" : "PORT";
    int w = gfx_text_width(&font_sm, buf) + gfx_text_width(&font_sm, src) + 28;
    int px = LCD_W - 4 - w;
    gfx_round_rect(px, 3, w, BAR_H - 6, (BAR_H - 6) / 2, C_CARD);
    gfx_circle(px + 8, BAR_H / 2, 3, st->scl_khz ? C_OK : C_MUTED);
    int tx = gfx_text_mid(&font_sm, px + 15, BAR_H / 2, buf, C_TEXT);
    gfx_text_mid(&font_sm, tx + 6, BAR_H / 2, src, C_MUTED);
}

static int hex_bytes(int x, int cy, const uint8_t *b, unsigned n, uint16_t c, uint8_t err, int xmax,
                     bool *cut) {
    char t[4];
    for (unsigned i = 0; i < n; i++) {
        if (x + gfx_text_width(&font_mono, "00") > xmax) {
            *cut = true;
            return x;
        }
        snprintf(t, sizeof t, "%02X", b[i]);
        x = gfx_text_mid(&font_mono, x, cy, t, (err >> i) & 1 ? C_NACK : c) + 5;
    }
    return x;
}

// ---- ログ画面 ----

static void render_log(const ui_status_t *st) {
    top_bar("Log", NULL, st);
    if (row_count == 0) {
        const char *m = "Waiting for I2C traffic";
        gfx_text_mid(&font_md, (LCD_W - gfx_text_width(&font_md, m)) / 2, 62, m, C_MUTED);
        const char *p = st->src_self ? "SELF   SDA GP4  /  SCL GP5" : "PORT   SDA GP28  /  SCL GP29";
        gfx_text_mid(&font_sm, (LCD_W - gfx_text_width(&font_sm, p)) / 2, 84, p, C_FAINT);
        return;
    }
    const int top = BAR_H + 2, h = 19;
    for (unsigned i = 0; i < row_count; i++) {
        // 新しいものを上に
        const row_t *r = &rows[(row_head + LOG_ROWS - 1 - i) % LOG_ROWS];
        int y = top + (int)i * h, cy = y + h / 2;
        if (i & 1) gfx_rect(0, y, LCD_W, h, C_STRIPE);

        char t[8];
        snprintf(t, sizeof t, "%02X", r->addr);
        gfx_round_rect(4, y + 2, 26, h - 4, 4, r->addr_nack ? C_NACK_BG : C_CHIP);
        gfx_text_mid(&font_mono, 4 + (26 - gfx_text_width(&font_mono, t)) / 2, cy, t,
                     r->addr_nack ? C_NACK : C_ACCENT);

        int x = 36;
        const int xmax = LCD_W - 14;
        bool cut = false;
        if (r->addr_nack) {
            x = gfx_text_mid(&font_sm, x, cy, r->has_r ? "R" : "W", C_MUTED) + 5;
            gfx_text_mid(&font_md, x, cy, "NACK", C_NACK);
            continue;
        }
        if (r->has_w) {
            x = gfx_text_mid(&font_sm, x, cy, "W", C_MUTED) + 4;
            x = hex_bytes(x, cy, r->w, r->nw, C_WRITE, r->w_err, xmax, &cut);
            if (r->tw > r->nw) cut = true;
        }
        if (r->has_r && !cut) {
            if (r->has_w) x += 3;
            x = gfx_text_mid(&font_sm, x, cy, "R", C_MUTED) + 4;
            x = hex_bytes(x, cy, r->r, r->nr, C_READ, 0, xmax, &cut);
            if (r->tr > r->nr) cut = true;
        }
        if (cut) gfx_text_mid(&font_md, LCD_W - 10, cy, ">", C_MUTED);
    }
}

// ---- デバイス画面 ----

static void render_devices(const ui_status_t *st) {
    int addrs[128], n = 0;
    for (int a = 0; a < 128; a++)
        if (devs[a].wr || devs[a].rd) addrs[n++] = a;

    const int per_page = 5;
    int pages = n ? (n + per_page - 1) / per_page : 1;
    int page = (int)((st->uptime_ms / 3000) % (uint32_t)pages);
    char sub[24];
    snprintf(sub, sizeof sub, "%d/%d", page + 1, pages);
    top_bar("Devices", pages > 1 ? sub : NULL, st);

    if (n == 0) {
        const char *m = "No devices seen yet";
        gfx_text_mid(&font_md, (LCD_W - gfx_text_width(&font_md, m)) / 2, 70, m, C_MUTED);
        return;
    }
    const int top = BAR_H + 3, h = 22;
    for (int i = 0; i < per_page && page * per_page + i < n; i++) {
        int a = addrs[page * per_page + i];
        const dev_stat_t *d = &devs[a];
        int y = top + i * h, cy = y + (h - 2) / 2;
        gfx_round_rect(4, y, LCD_W - 8, h - 2, 5, C_CARD);

        char t[24];
        snprintf(t, sizeof t, "0x%02X", a);
        int x = gfx_text_mid(&font_mono, 10, cy, t, C_ACCENT);
        gfx_text_mid(&font_sm, x + 8, cy, device_name((uint8_t)a), C_MUTED);

        int rx = LCD_W - 10;
        if (d->nack) {
            snprintf(t, sizeof t, "NACK %lu", (unsigned long)d->nack);
            int w = gfx_text_width(&font_sm, t) + 12;
            rx -= w;
            gfx_round_rect(rx, y + 3, w, h - 8, (h - 8) / 2, C_NACK_BG);
            gfx_text_mid(&font_sm, rx + 6, cy, t, C_NACK);
            rx -= 8;
        }
        // 読み書きの回数(右寄せ)
        char rs[12], ws[12];
        snprintf(rs, sizeof rs, "%lu", (unsigned long)d->rd);
        snprintf(ws, sizeof ws, "%lu", (unsigned long)d->wr);
        rx -= gfx_text_width(&font_sm, rs);
        gfx_text_mid(&font_sm, rx, cy, rs, C_READ);
        rx -= gfx_text_width(&font_sm, "R ");
        gfx_text_mid(&font_sm, rx, cy, "R", C_MUTED);
        rx -= 10 + gfx_text_width(&font_sm, ws);
        gfx_text_mid(&font_sm, rx, cy, ws, C_WRITE);
        rx -= gfx_text_width(&font_sm, "W ");
        gfx_text_mid(&font_sm, rx, cy, "W", C_MUTED);
    }
}

// ---- バス画面 ----

static void tile(int x, int y, int w, int h, const char *label, const char *value, uint16_t vc,
                 const char *unit) {
    gfx_round_rect(x, y, w, h, 6, C_CARD);
    gfx_text_mid(&font_sm, x + 8, y + 10, label, C_MUTED);
    int vx = gfx_text_mid(&font_big, x + 8, y + 30, value, vc);
    if (unit && *unit) gfx_text_mid(&font_sm, vx + 4, y + 33, unit, C_MUTED);
}

// タイルの右側に小さな 2 行を右寄せで出す
static void tile_side(int x_right, int y, const char *l1, const char *v1, const char *l2, const char *v2,
                      uint16_t vc) {
    const char *ls[2] = {l1, l2}, *vs[2] = {v1, v2};
    for (int i = 0; i < 2; i++) {
        int cy = y + 24 + i * 12;
        int vx = x_right - gfx_text_width(&font_sm, vs[i]);
        gfx_text_mid(&font_sm, vx, cy, vs[i], vc);
        gfx_text_mid(&font_sm, vx - 4 - gfx_text_width(&font_sm, ls[i]), cy, ls[i], C_MUTED);
    }
}

static void render_bus(const ui_status_t *st) {
    top_bar("Bus", NULL, st);
    const int tw = (LCD_W - 12) / 2, th = 44;
    const int x0 = 4, x1 = 8 + tw, y0 = BAR_H + 3, y1 = y0 + th + 4;
    char v[16], u[48];

    // クロック
    if (st->scl_khz) {
        snprintf(v, sizeof v, "%lu", (unsigned long)st->scl_khz);
        tile(x0, y0, tw, th, "CLOCK", v, C_TEXT, "kHz");
    } else {
        tile(x0, y0, tw, th, "CLOCK", "--", C_FAINT, "idle");
    }

    // 通信量(1 秒あたり)とスパークライン
    compact(v, sizeof v, rate_now);
    tile(x1, y0, tw, th, "TRAFFIC", v, C_TEXT, "/s");
    compact(u, sizeof u, seg_total);
    gfx_text_mid(&font_sm, x1 + tw - 8 - gfx_text_width(&font_sm, u), y0 + 10, u, C_FAINT);
    {
        uint16_t mx = 1;
        for (int i = 0; i < HIST; i++)
            if (hist[i] > mx) mx = hist[i];
        const int bx = x1 + tw - 8 - HIST * 2, by = y0 + th - 6, bh = 18;
        for (int i = 0; i < HIST; i++) {
            uint16_t val = hist[(hist_head + i) % HIST];
            int hh = val ? 1 + (val * (bh - 1) + mx - 1) / mx : 0;
            gfx_rect(bx + i * 2, by - bh, 1, bh, C_STRIPE);
            if (hh) gfx_rect(bx + i * 2, by - hh, 1, hh, C_ACCENT);
        }
    }

    // NACK: 合計を大きく、内訳を右に 2 段で
    uint32_t nacks = nack_addr + nack_data;
    compact(v, sizeof v, nacks);
    tile(x0, y1, tw, th, "NACK", v, nacks ? C_NACK : C_TEXT, "");
    if (nacks) {
        char a[12], d[12];
        compact(a, sizeof a, nack_addr);
        compact(d, sizeof d, nack_data);
        tile_side(x0 + tw - 8, y1, "addr", a, "data", d, C_TEXT);
    }

    // 健全性
    const int rx = x1 + tw - 8;
    if (st->sda_stuck || st->scl_stuck) {
        tile(x1, y1, tw, th, "HEALTH", "STUCK", C_NACK, "");
        const char *m = st->scl_stuck ? "SCL" : "SDA";
        int mx = rx - gfx_text_width(&font_sm, m);
        gfx_text_mid(&font_sm, mx, y1 + 10, m, C_NACK);
        gfx_circle(mx - 6, y1 + 10, 3, C_NACK);
    } else if (st->stalls || st->bad) {
        gfx_round_rect(x1, y1, tw, th, 6, C_CARD);
        snprintf(u, sizeof u, "ovr %lu  bad %lu", (unsigned long)st->stalls, (unsigned long)st->bad);
        gfx_text_mid(&font_sm, x1 + 8, y1 + 10, u, C_NACK);
        gfx_text_mid(&font_big, x1 + 8, y1 + 30, "ERR", C_NACK);
    } else {
        tile(x1, y1, tw, th, "HEALTH", "OK", C_OK, "");
        // 線のレベル(緑 = High、黄 = Low)を右に 2 段で
        int lx = rx - gfx_text_width(&font_sm, "SDA");
        gfx_text_mid(&font_sm, lx, y1 + 24, "SDA", C_MUTED);
        gfx_circle(lx - 7, y1 + 24, 3, st->sda ? C_OK : C_WRITE);
        gfx_text_mid(&font_sm, lx, y1 + 36, "SCL", C_MUTED);
        gfx_circle(lx - 7, y1 + 36, 3, st->scl ? C_OK : C_WRITE);
    }

    // 下の帯: USB と自己テスト
    const int cy = LCD_H - 9;
    int x = 9;
    gfx_circle(x, cy, 3, st->usb ? C_OK : C_FAINT);
    x = gfx_text_mid(&font_sm, x + 7, cy, "USB", st->usb ? C_TEXT : C_MUTED) + 14;
    const selftest_status_t *s = st->st;
    if (s->enabled) {
        bool ok = s->mismatches == 0;
        gfx_circle(x, cy, 3, ok ? C_OK : C_NACK);
        if (ok) snprintf(u, sizeof u, "Self-test OK");
        else snprintf(u, sizeof u, "Self-test miss %lu", (unsigned long)s->mismatches);
        x = gfx_text_mid(&font_sm, x + 7, cy, u, C_TEXT) + 14;
        gfx_circle(x, cy, 3, s->slave_ok ? C_OK : C_WRITE);
        gfx_text_mid(&font_sm, x + 7, cy, s->slave_ok ? "Slave 0x50" : "No slave", C_TEXT);
    } else {
        gfx_circle(x, cy, 3, C_FAINT);
        gfx_text_mid(&font_sm, x + 7, cy, "Self-test off", C_MUTED);
    }
}

// ---- 重ねて出すもの: 長押しのガイドとお知らせ ----

static char toast_msg[48];
static uint32_t toast_until;

void ui_toast(const char *msg, uint32_t now_ms) {
    snprintf(toast_msg, sizeof toast_msg, "%s", msg);
    toast_until = now_ms + 1500;
}

// 押している間、下に「離すと何が起きるか」と進み具合を出す
static void render_hold(const ui_status_t *st) {
    const uint32_t ms = st->hold_ms;
    const char *action;
    uint16_t c;
    if (ms >= BTN_HOLD2_MS) {
        action = "Clear all";
        c = C_NACK;
    } else if (ms >= BTN_HOLD1_MS) {
        action = st->src_self ? "PORT mode" : "SELF-TEST mode";
        c = C_WRITE;
    } else {
        action = "Next screen";
        c = C_ACCENT;
    }
    // 画面の下端に付いたシート(下の角は画面の外に出して見せない)
    const int x = 0, w = LCD_W, h = 40, y = LCD_H - h;
    gfx_round_rect(x, y - 1, w, h + 12, 10, C_FAINT);
    gfx_round_rect(x, y, w, h + 12, 10, C_BAR);
    int tx = gfx_text_mid(&font_sm, x + 12, y + 13, "Release:", C_MUTED);
    gfx_text_mid(&font_md, tx + 6, y + 13, action, c);

    // 進み具合のバー(0〜3 秒)。1 秒と 3 秒のところで色が変わる
    const int bx = x + 12, bw = w - 24, by = y + 28, bh = 4;
    gfx_round_rect(bx, by, bw, bh, 2, C_FAINT);
    uint32_t t = ms > BTN_HOLD2_MS ? BTN_HOLD2_MS : ms;
    int fill = (int)((uint32_t)bw * t / BTN_HOLD2_MS);
    if (fill > 0) gfx_round_rect(bx, by, fill < bh ? bh : fill, bh, 2, c);
    int m1 = bx + bw * BTN_HOLD1_MS / BTN_HOLD2_MS;
    gfx_rect(m1, by - 2, 1, bh + 4, C_MUTED);
}

static void render_toast(void) {
    int w = gfx_text_width(&font_md, toast_msg) + 24, h = 22;
    int x = (LCD_W - w) / 2, y = LCD_H - h - 6;
    gfx_round_rect(x, y, w, h, h / 2, C_CHIP);
    gfx_text_mid(&font_md, x + 12, y + h / 2, toast_msg, C_TEXT);
}

void ui_render(const ui_status_t *st) {
    gfx_fill(C_BG);
    switch (screen) {
    case SCREEN_LOG: render_log(st); break;
    case SCREEN_DEVICES: render_devices(st); break;
    default: render_bus(st); break;
    }
    // 短い押し方で一瞬出るとうるさいので、0.3 秒以上押したときだけ出す
    if (st->hold_ms >= 300) render_hold(st);
    else if ((int32_t)(st->uptime_ms - toast_until) < 0) render_toast();
}
