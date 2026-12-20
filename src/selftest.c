#include "selftest.h"

#include <string.h>

#include "config.h"
#include "hardware/i2c.h"
#include "pico/i2c_slave.h"
#include "pico/stdlib.h"

#define STEP_MS 250
#define TIMEOUT_US 20000

static selftest_status_t st;
static uint32_t next_step_ms;
static uint32_t step;
static uint8_t counter;
static uint32_t base_seen;   // 照合の基準: このときの seen と sent_segs が対応する
static uint32_t base_sent;

// ---- 偽スレーブ(256 バイトのメモリ。最初の 1 バイトでアドレスを指定) ----
static struct {
    uint8_t mem[256];
    uint8_t addr;
    bool addr_written;
} slave;

static void slave_handler(i2c_inst_t *i2c, i2c_slave_event_t ev) {
    switch (ev) {
    case I2C_SLAVE_RECEIVE:
        if (!slave.addr_written) {
            slave.addr = i2c_read_byte_raw(i2c);
            slave.addr_written = true;
        } else {
            slave.mem[slave.addr++] = i2c_read_byte_raw(i2c);
        }
        break;
    case I2C_SLAVE_REQUEST:
        i2c_write_byte_raw(i2c, slave.mem[slave.addr++]);
        break;
    case I2C_SLAVE_FINISH:
        slave.addr_written = false;
        break;
    }
}

static void pins_idle(uint sda, uint scl) {
    // 何も出さず、プルアップだけ有効にする(線が浮いてノイズを拾わないように)
    gpio_init(sda);
    gpio_init(scl);
    gpio_pull_up(sda);
    gpio_pull_up(scl);
}

void selftest_init(void) {
    for (int i = 0; i < 256; i++) slave.mem[i] = (uint8_t)i;
    pins_idle(ST_MASTER_SDA, ST_MASTER_SCL);
    pins_idle(ST_SLAVE_SDA, ST_SLAVE_SCL);
}

void selftest_enable(bool on) {
    if (on == st.enabled) return;
    if (on) {
        i2c_init(i2c0, ST_BAUD);
        gpio_set_function(ST_MASTER_SDA, GPIO_FUNC_I2C);
        gpio_set_function(ST_MASTER_SCL, GPIO_FUNC_I2C);
        gpio_pull_up(ST_MASTER_SDA);
        gpio_pull_up(ST_MASTER_SCL);

        i2c_init(i2c1, ST_BAUD);
        gpio_set_function(ST_SLAVE_SDA, GPIO_FUNC_I2C);
        gpio_set_function(ST_SLAVE_SCL, GPIO_FUNC_I2C);
        gpio_pull_up(ST_SLAVE_SDA);
        gpio_pull_up(ST_SLAVE_SCL);
        i2c_slave_init(i2c1, ST_SLAVE_ADDR, slave_handler);
    } else {
        i2c_slave_deinit(i2c1);
        i2c_deinit(i2c1);
        i2c_deinit(i2c0);
        pins_idle(ST_MASTER_SDA, ST_MASTER_SCL);
        pins_idle(ST_SLAVE_SDA, ST_SLAVE_SCL);
    }
    st.enabled = on;
}

void selftest_resync(uint32_t seen_segs) {
    base_seen = seen_segs;
    base_sent = st.sent_segs;
}

void selftest_task(uint32_t now_ms, uint32_t seen_segs, bool verify) {
    if (!st.enabled || (int32_t)(now_ms - next_step_ms) < 0) return;
    next_step_ms = now_ms + STEP_MS;

    // 前の手順から 250ms たっているので、スニファーも処理し終えているはず
    if (!verify) {
        selftest_resync(seen_segs);
    } else if (step > 0) {
        st.checks++;
        if (seen_segs - base_seen != st.sent_segs - base_sent) {
            st.mismatches++;
            selftest_resync(seen_segs);
        }
    }

    // 区間の数は、スレーブがつながっていてもいなくても同じになるようにしてある
    switch (step++ % 4) {
    case 0: {   // 書き込み: [0x10] = counter, ~counter
        uint8_t buf[3] = {0x10, counter, (uint8_t)~counter};
        i2c_write_timeout_us(i2c0, ST_SLAVE_ADDR, buf, 3, false, TIMEOUT_US);
        st.sent_segs += 1;
        break;
    }
    case 1: {   // Repeated START で読み戻す
        uint8_t reg = 0x10, rx[2] = {0};
        i2c_write_timeout_us(i2c0, ST_SLAVE_ADDR, &reg, 1, true, TIMEOUT_US);
        int r = i2c_read_timeout_us(i2c0, ST_SLAVE_ADDR, rx, 2, false, TIMEOUT_US);
        st.slave_reads++;
        st.slave_ok = (r == 2 && rx[0] == counter && rx[1] == (uint8_t)~counter);
        st.sent_segs += 2;
        counter++;
        break;
    }
    case 2: {   // いないアドレスへ書く -> NACK
        uint8_t buf[2] = {0x00, 0xAF};
        i2c_write_timeout_us(i2c0, ST_ABSENT_ADDR, buf, 2, false, TIMEOUT_US);
        st.sent_segs += 1;
        break;
    }
    case 3: {   // カレントアドレスからの読み出し
        uint8_t rx;
        i2c_read_timeout_us(i2c0, ST_SLAVE_ADDR, &rx, 1, false, TIMEOUT_US);
        st.sent_segs += 1;
        break;
    }
    }
}

const selftest_status_t *selftest_status(void) { return &st; }
