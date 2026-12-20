// RP2350-GEEK / RP2040-GEEK のピン割り当て(Waveshare の回路図より。両者で同じ)
// 基板上のコネクタ番号は違う: I2C は RP2350 で H1 / RP2040 で H3、
// SWD は H2 / H1、UART は H3 / H2
#pragma once

// 液晶 ST7789 1.14インチ 240x135
#define LCD_SPI      spi1
#define LCD_PIN_DC   8
#define LCD_PIN_CS   9
#define LCD_PIN_SCK  10
#define LCD_PIN_MOSI 11
#define LCD_PIN_RST  12
#define LCD_PIN_BL   25   // NPN トランジスタ経由、High で点灯

// I2C ポート (4ピン): 1=GND 2=3V3 3=GP28(SDA) 4=GP29(SCL)
#define PORT_SDA 28
#define PORT_SCL 29

// UART ポート (3ピン): 1=GP4 2=GND 3=GP5 -> 自己テストのマスター (i2c0)
#define ST_MASTER_SDA 4
#define ST_MASTER_SCL 5

// SWD ポート (3ピン): 1=GP2 2=GND 3=GP3 -> 自己テストのスレーブ (i2c1)
#define ST_SLAVE_SDA 2
#define ST_SLAVE_SCL 3

// 自己テストの I2C クロックと、偽スレーブのアドレス
#define ST_BAUD       100000
#define ST_SLAVE_ADDR 0x50
#define ST_ABSENT_ADDR 0x3C  // 応答しないアドレス(NACK の確認用)

// 起動時の既定値。1 = 自己テスト(GP4/GP5 を監視し、信号も出す)
#ifndef SNIFF_SELFTEST_DEFAULT
#define SNIFF_SELFTEST_DEFAULT 1
#endif

// 液晶の向き。0 = 通常、1 = 180度回転
#ifndef LCD_ROTATION
#define LCD_ROTATION 0
#endif
