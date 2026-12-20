# RP2350-GEEK I2C Sniffer

[![Build](https://github.com/bamboo321/rp2350-geek-i2c-sniffer/actions/workflows/build.yml/badge.svg?branch=main)](https://github.com/bamboo321/rp2350-geek-i2c-sniffer/actions/workflows/build.yml)
[![Release](https://img.shields.io/github/v/release/bamboo321/rp2350-geek-i2c-sniffer)](https://github.com/bamboo321/rp2350-geek-i2c-sniffer/releases/latest)
[![License: MIT](https://img.shields.io/github/license/bamboo321/rp2350-geek-i2c-sniffer)](LICENSE)
![Platform: RP2350 | RP2040](https://img.shields.io/badge/platform-RP2350%20%7C%20RP2040-blue)
![Pico SDK 2.3.1](https://img.shields.io/badge/Pico%20SDK-2.3.1-green)

English | [日本語](README.ja.md)

Passive I2C bus sniffer firmware for the Waveshare **RP2350-GEEK**. It listens to SDA and SCL without ever driving the bus, and shows the decoded traffic on the GEEK's built-in LCD and over USB serial.

The RP2040-GEEK uses the same pin assignments, so the firmware also runs there with a different build option (see [Build options](#build-options)).

| Log | Devices | Bus |
|---|---|---|
| ![Log screen: recent I2C transactions](docs/screen_1_log.png) | ![Devices screen: per-address counters](docs/screen_2_devices.png) | ![Bus screen: clock rate, throughput, NACKs and bus health](docs/screen_3_bus.png) |

*These screenshots are previews rendered on a PC by `tests/ui_preview.c`.*

## Features

- **Fully passive**: the monitored pins are inputs only
- **100 kHz, 400 kHz and 1 MHz** (Fast-mode Plus)
- **No dropped bytes**: PIO + DMA capture into a 32 KB ring buffer
- **Three LCD screens**: transaction log, per-device counters, bus statistics
- **Bus diagnostics**: measured SCL frequency, NACK counts, stuck-line detection
- **USB serial log** that never blocks capture
- **Built-in self-test** that generates its own I2C traffic, so you can check the firmware without a target
- **Host-side tests**, including an emulator that runs the actual PIO program

## How it works

```
SDA/SCL ──> PIO0 (i2c_sniff.pio) ──DMA──> 32 KB ring buffer ──> decoder ──> LCD / USB
SCL     ──> PIO1 (scl_period.pio) ──> clock frequency measurement
```

- The PIO samples SDA on each rising edge of SCL and emits one word for each START, STOP or 9-bit frame (8 data bits + ACK).
- DMA writes those words into a 32 KB ring buffer. That holds about 180 ms of continuous 400 kHz traffic, so nothing is lost while the CPU is busy drawing the screen.

## Hardware

### Pins

The assignments below come from the Waveshare schematics. The RP2350-GEEK and the RP2040-GEEK use the same GPIOs. Only the connector designators (H1 to H3) differ.

| Connector | Designator (RP2350 / RP2040) | Pin 1 | Pin 2 | Pin 3 | Pin 4 | Used for |
|---|---|---|---|---|---|---|
| I2C (4-pin) | H1 / H3 | GND | 3V3 | GP28 = SDA | GP29 = SCL | **Input from the bus under test** (PORT mode) |
| UART (3-pin) | H3 / H2 | GP4 | GND | GP5 | – | Self-test master (i2c0) |
| SWD (3-pin) | H2 / H1 | GP2 | GND | GP3 | – | Self-test fake slave (i2c1, address 0x50) |

## Building

Prebuilt `.uf2` files for both boards are on the [Releases page](https://github.com/bamboo321/rp2350-geek-i2c-sniffer/releases/latest). If you only want to use the sniffer, download the file for your board and go straight to [Flashing](#flashing).

### Prerequisites

- [Raspberry Pi Pico SDK](https://github.com/raspberrypi/pico-sdk), in a version that includes the `waveshare_rp2350_geek` board definition (tested with 2.3.1)
- CMake 3.13 or newer, and Ninja (or Make)
- The `arm-none-eabi-gcc` toolchain with newlib
- [picotool](https://github.com/raspberrypi/picotool) (optional, for flashing over USB)
- For the host tests: a native `gcc` and Python 3

### Build

From the repository root:

```bash
export PICO_SDK_PATH=/path/to/pico-sdk
cmake -S . -B build -G Ninja
cmake --build build
```

The firmware is written to `build/geek_i2c_sniffer.uf2`.

If your toolchain lives in a toolbx or distrobox container, run the same commands inside it, for example `toolbox run -c <container> bash -lc 'cmake -S . -B build -G Ninja && cmake --build build'`.

### Build options

| Option | Default | Effect |
|---|---|---|
| `-DPICO_BOARD=waveshare_rp2040_geek` | `waveshare_rp2350_geek` | Build for the RP2040-GEEK (delete `build` first) |
| `-DSNIFF_SELFTEST_DEFAULT=0` | `1` | Start in PORT mode, monitoring the I2C connector (GP28/29) |
| `-DLCD_ROTATION=1` | `0` | Rotate the display 180° (if it appears upside down) |

### Flashing

Use either method:

- **Hold the BOOTSEL button** while plugging the GEEK into USB, then copy `build/geek_i2c_sniffer.uf2` (or the file downloaded from Releases) to the drive that appears (`RP2350`, or `RPI-RP2` on the RP2040).
- Once the firmware is running, you can also flash without touching the button:

  ```bash
  picotool load -x -f build/geek_i2c_sniffer.uf2
  ```

  If picotool reports `no accessible RP-series devices`, the board did not reboot into BOOTSEL mode before picotool timed out. Run the command again without `-f`: the board is already in BOOTSEL mode by then.

## Self-test

By default the firmware boots in self-test mode. Every 250 ms the GEEK generates I2C traffic itself and captures it with the sniffer. The `SELFTST` line on the Bus screen shows how many segments were sent and how many the sniffer missed (`miss`).

**Stage 1: no wiring**

Just plug it in. Nothing answers on the bus, so every address is NACKed (for example `50W NACK P`). This stage checks that START, address, NACK and STOP are decoded correctly.

**Stage 2: connect the SWD and UART connectors**

Connect SWD pin 1 (GP2) to UART pin 1 (GP4), and SWD pin 3 (GP3) to UART pin 3 (GP5). GND is already shared on the board. The fake slave at 0x50 now responds, and you should see traffic like this:

```
  12.250  0x50 W  10 07 F8  P        <- write 2 bytes to register 0x10
  12.500  0x50 W  10  Sr             <- set the register address...
  12.500  0x50 R  07 F8  P           <- ...then read it back after a repeated START
  12.750  0x3C W  NACK  P            <- address with no device
  13.000  0x50 R  09  P
```

When `SLAVE` on the Bus screen shows `0x50 OK (read back)`, the values written were read back correctly.

**Stage 3: check the I2C connector input**

Connect UART pin 1 (GP4) to I2C pin 3 (GP28), and UART pin 3 (GP5) to I2C pin 4 (GP29). Then press `s` on the USB serial console (see [USB serial](#usb-serial)) to switch only the capture source to PORT. The self-test traffic keeps running, and you now see it through the same input you will use on a real bus.

## Sniffing a real bus

> [!WARNING]
> **3.3 V buses only.** Connecting a 5 V I2C bus directly will damage the chip.

1. **Connect the GEEK to USB first.** An unpowered GEEK attached to a live bus pulls the lines down through its protection diodes.
2. Connect I2C connector pin 1 (GND), pin 3 (SDA) and pin 4 (SCL) to the bus you want to observe. **Leave pin 2 (3V3) unconnected.**
3. Hold the BOOT button for 1 to 3 seconds and release it to switch to PORT mode. Sending `m` over USB serial does the same. To start in PORT mode at power-up, build with `-DSNIFF_SELFTEST_DEFAULT=0`.

Notes:

- The I2C connector pins are inputs only. Weak internal pull-ups (about 50 kΩ) keep the lines from floating when nothing is connected. A normal I2C bus already has much stronger pull-ups (typically a few kΩ), so the effect is negligible.
- Long wires pick up noise, which can show up as spurious START or STOP conditions. Keep the wiring as short as possible.

## USB serial

The GEEK appears as a USB CDC serial port. Any terminal program works:

```bash
picocom /dev/ttyACM0     # exit with Ctrl-A Ctrl-X
```

Each segment (from a START to the next START or STOP) is printed on one line:

```
  <seconds.milliseconds>  <address> <R/W>  <data...>  <P | Sr>
```

- `XX!` marks a byte that was NACKed. A NACK on the last byte of a read is normal, so it is not marked.
- A line with only `NACK` means nothing acknowledged the address.
- The timestamp is when the CPU processed the segment, not a precise capture time. It can be off by a few milliseconds.

Commands: **type the character, then press Enter**. Only lines with a single character count as commands, so a terminal that echoes input will not trigger anything by accident.

| Key | Action |
|---|---|
| `m` | Toggle PORT mode ⇔ self-test mode (capture source and self-test traffic together; same as holding the button for 1 to 3 seconds) |
| `s` | Toggle only the capture source: SELF (GP4/5) ⇔ PORT (GP28/29) |
| `g` | Start or stop only the self-test traffic |
| `c` | Clear the log and statistics |
| `l` | Pause or resume log output over USB |
| `1` `2` `3` | Show the Log, Devices or Bus screen |
| `i` | Print the full status |
| `h` | Help |

If the host stops reading, lines that cannot be sent are dropped and counted (`drop` on the Bus screen). Capture itself never stalls.

## Button and screens

The BOOT (BOOTSEL) button does different things depending on how long you hold it. The action happens when you release it.

| Press | Action |
|---|---|
| Short press (under 1 s) | Next screen (Log → Devices → Bus) |
| Hold 1 to 3 s, then release | Toggle PORT mode ⇔ self-test mode |
| Hold 3 s or longer, then release | Clear the log and statistics |

After 0.3 s, the bottom of the screen shows `Release: <what will happen>` and a progress bar. The tick on the bar marks 1 second, and the bar changes color from blue (next screen) to yellow (toggle mode) to red (clear). After the action, a short result message appears at the bottom.

The two modes:

| Mode | Capture source | Self-test traffic |
|---|---|---|
| Self-test (SELF-TEST) | SELF: GP4 = SDA / GP5 = SCL | On |
| Port (PORT) | PORT: I2C connector, GP28 = SDA / GP29 = SCL | Off |

In the top bar, the three dots on the left show which screen you are on (Log, Devices, Bus from left to right). The label on the right shows the SCL frequency and the capture source (SELF or PORT).

- **Log**: the six most recent transactions, newest at the top. A register read with a repeated START (write the register number, then read) is merged into one line, for example `76  W F7  R 51 2A 80`. Written bytes are yellow, read bytes are aqua, and NACKs are red. A `>` at the end of a line means it continues past the edge of the screen.
- **Devices**: write, read and NACK counts for each address seen, with the name of a common chip at that address. The name is a guess based only on the address, so it may be a different chip that uses the same address. With six or more devices, the page changes every 3 seconds.
- **Bus**: four tiles show the measured clock frequency, segments per second (TRAFFIC) with a 20-second graph, NACK counts (broken down into address NACKs and data NACKs), and bus health. Large numbers are shortened to `1.2k`, `12k`, `1.2M` and so on. The strip at the bottom shows the USB connection and the self-test result.

The HEALTH tile on the Bus screen:

| Shows | Meaning |
|---|---|
| `OK` | No problems. The dots show the current line levels (green = high, yellow = low) |
| `STUCK` | SDA or SCL has been low for 200 ms or longer |
| `ERR` | Malformed data (`bad`) or a PIO FIFO overflow (`ovr`). Both are normally 0 |

Sending `i` over USB serial prints every counter, including bytes that arrived before any START (`orphan`, which appears when capture starts in the middle of a transaction).

### Fonts

Text is drawn with anti-aliased bitmap fonts generated from Adwaita Sans and Adwaita Mono (SIL Open Font License 1.1, see `fonts/OFL.txt`). To change sizes or weights, edit the table in `tools/gen_fonts.py` and run `python3 tools/gen_fonts.py` to regenerate `src/fonts.c`. The script needs Pillow on the host and reads the fonts from their Fedora install paths under `/usr/share/fonts/`. If your system keeps them elsewhere, change the paths at the top of the script.

## Tests (on a PC, no hardware needed)

Build the firmware once first: the tests use the `pioasm` binary that the firmware build places in `build/`. Then run:

```bash
tests/run_tests.sh
```

- `tests/pio_sim.py` runs the instructions produced by pioasm in an emulator on the PC and feeds it I2C waveforms. It covers 100 kHz to 1 MHz, zero hold time, clock stretching, repeated START, a START right after a STOP, capture starting mid-transaction, and 40 random patterns.
- `tests/test_decoder.c` tests the decoder and the log format.
- `tests/ui_preview.c` renders the LCD screens (no traffic, all three screens, and the Bus screen in error states) to images in `build/host-tests/*.ppm`.

## Project layout

| File | Contents |
|---|---|
| `src/i2c_sniff.pio` | PIO program that reads I2C (30 instructions) |
| `src/scl_period.pio` | PIO program that measures the SCL period |
| `src/capture.c` | PIO and DMA ring buffer setup |
| `src/decoder.c` | Assembles the word stream into transactions (no Pico SDK dependency) |
| `src/ui.c` / `src/gfx.c` / `src/lcd.c` | Screens, anti-aliased drawing, ST7789 driver |
| `src/fonts.c` | Bitmap fonts (generated by `tools/gen_fonts.py`) |
| `src/selftest.c` | Self-test master and fake slave |
| `src/usbout.c` | Non-blocking USB serial output |
| `src/button.c` | BOOTSEL button handling |
| `src/config.h` | Pin assignments |

## License

This project is licensed under the [MIT License](LICENSE).

The bundled fonts are derived from Adwaita Sans and Adwaita Mono and are licensed under the SIL Open Font License 1.1 (`fonts/OFL.txt`).

The firmware binaries also contain the Pico SDK, TinyUSB and the newlib C library. Their copyright notices and licenses are in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
