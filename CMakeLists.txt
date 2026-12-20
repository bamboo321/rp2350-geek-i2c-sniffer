cmake_minimum_required(VERSION 3.13)

# RP2350-GEEK が既定。RP2040-GEEK なら -DPICO_BOARD=waveshare_rp2040_geek
set(PICO_BOARD waveshare_rp2350_geek CACHE STRING "Board type")
include(pico_sdk_import.cmake)

project(geek_i2c_sniffer C CXX ASM)
set(CMAKE_C_STANDARD 11)
pico_sdk_init()

add_executable(geek_i2c_sniffer
    src/main.c
    src/button.c
    src/capture.c
    src/decoder.c
    src/fonts.c
    src/gfx.c
    src/lcd.c
    src/sclrate.c
    src/selftest.c
    src/ui.c
    src/usbout.c
)

pico_generate_pio_header(geek_i2c_sniffer ${CMAKE_CURRENT_LIST_DIR}/src/i2c_sniff.pio)
pico_generate_pio_header(geek_i2c_sniffer ${CMAKE_CURRENT_LIST_DIR}/src/scl_period.pio)

target_include_directories(geek_i2c_sniffer PRIVATE ${CMAKE_CURRENT_LIST_DIR}/src)

# 1 = 自己テストのモードで起動(GP4/GP5 を監視し、信号も出す)
set(SNIFF_SELFTEST_DEFAULT 1 CACHE STRING "Start in self-test mode (1) or port mode (0)")
set(LCD_ROTATION 0 CACHE STRING "LCD rotation: 0 = normal, 1 = 180 degrees")

target_compile_definitions(geek_i2c_sniffer PRIVATE
    # tud_task() はメインループから呼ぶ(USB の出力で止まらないようにするため)
    PICO_STDIO_USB_ENABLE_IRQ_BACKGROUND_TASK=0
    SNIFF_SELFTEST_DEFAULT=${SNIFF_SELFTEST_DEFAULT}
    LCD_ROTATION=${LCD_ROTATION}
    USBD_PRODUCT="GEEK I2C Sniffer"
)
target_compile_options(geek_i2c_sniffer PRIVATE -Wall -Wextra -Wno-unused-parameter)

target_link_libraries(geek_i2c_sniffer
    pico_stdlib
    pico_i2c_slave
    hardware_dma
    hardware_i2c
    hardware_pio
    hardware_spi
)

# USB シリアルのみ。GP4/GP5(UART ポート)は自己テストで I2C に使うので UART の stdio は切る
pico_enable_stdio_usb(geek_i2c_sniffer 1)
pico_enable_stdio_uart(geek_i2c_sniffer 0)
pico_add_extra_outputs(geek_i2c_sniffer)
