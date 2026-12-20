# RP2350-GEEK I2C スニファー

[![ビルド](https://github.com/bamboo321/rp2350-geek-i2c-sniffer/actions/workflows/build.yml/badge.svg?branch=main)](https://github.com/bamboo321/rp2350-geek-i2c-sniffer/actions/workflows/build.yml)
[![最新のリリース](https://img.shields.io/github/v/release/bamboo321/rp2350-geek-i2c-sniffer)](https://github.com/bamboo321/rp2350-geek-i2c-sniffer/releases/latest)
[![ライセンス: MIT](https://img.shields.io/github/license/bamboo321/rp2350-geek-i2c-sniffer)](LICENSE)
![対応チップ: RP2350 / RP2040](https://img.shields.io/badge/platform-RP2350%20%7C%20RP2040-blue)
![Pico SDK 2.3.1](https://img.shields.io/badge/Pico%20SDK-2.3.1-green)

[English](README.md) | 日本語

I2C バスにつなぎ、自分からは信号を出さずに通信を読み取ります。読み取った内容は GEEK の液晶と USB シリアルに出します。

対象は **RP2350-GEEK** です。ピン割り当てが同じなので、RP2040-GEEK でもビルドのオプションを変えれば動きます(下記)。

| Log | Devices | Bus |
|---|---|---|
| ![](docs/screen_1_log.png) | ![](docs/screen_2_devices.png) | ![](docs/screen_3_bus.png) |

画像は、`tests/ui_preview.c` で PC 上に描いたプレビューです。

## しくみ

```
SDA/SCL ──> PIO0 (i2c_sniff.pio) ──DMA──> リングバッファ 32KB ──> デコーダ ──> 液晶 / USB
SCL     ──> PIO1 (scl_period.pio) ──> クロック周波数の測定
```

- PIO は SCL の立ち上がりで SDA を読み、START・STOP・9 ビット(データ + ACK)を 1 ワードずつ出します。
- DMA がそのワードを 32KB のリングバッファに書きます。400kHz で休みなく通信が続いても約 180ms 分たまるので、CPU が描画している間も取りこぼしません。
- 100kHz・400kHz・1MHz(Fast-mode Plus)に対応しています。

## ピン

Waveshare の回路図で確認した割り当てです。RP2350-GEEK と RP2040-GEEK で GPIO は同じで、基板上のコネクタ番号(H1〜H3)だけが違います。

| コネクタ | RP2350 / RP2040 での番号 | ピン 1 | ピン 2 | ピン 3 | ピン 4 | このファームウェアでの用途 |
|---|---|---|---|---|---|---|
| I2C(4 ピン) | H1 / H3 | GND | 3V3 | GP28 = SDA | GP29 = SCL | **監視する I2C の入力**(PORT モード) |
| UART(3 ピン) | H3 / H2 | GP4 | GND | GP5 | - | 自己テストのマスター(i2c0) |
| SWD(3 ピン) | H2 / H1 | GP2 | GND | GP3 | - | 自己テストの偽スレーブ(i2c1、アドレス 0x50) |

## ビルドと書き込み

両方のボード用のビルド済みの `.uf2` を、[リリースページ](https://github.com/bamboo321/rp2350-geek-i2c-sniffer/releases/latest)に置いています。使うだけなら、ボードに合うファイルをダウンロードし、下の「書き込みは次のどちらかで行います」の手順に進んでください。

必要なもの:

- [Raspberry Pi Pico SDK](https://github.com/raspberrypi/pico-sdk)。`waveshare_rp2350_geek` のボード定義が入った版(2.3.1 で確認済み)
- CMake 3.13 以降と Ninja(Make でもよい)
- `arm-none-eabi-gcc` のツールチェーンと newlib
- [picotool](https://github.com/raspberrypi/picotool)(USB 経由で書き込むときだけ)
- PC 上のテストには、ホストの `gcc` と Python 3

リポジトリのルートで次を実行すると、`build/geek_i2c_sniffer.uf2` ができます。

```bash
export PICO_SDK_PATH=/path/to/pico-sdk
cmake -S . -B build -G Ninja
cmake --build build
```

ツールチェーンを toolbx や distrobox のコンテナに入れているときは、同じコマンドをその中で実行します。たとえば `toolbox run -c <コンテナ名> bash -lc 'cmake -S . -B build -G Ninja && cmake --build build'` のようにします。

書き込みは次のどちらかで行います。

- **BOOTSEL ボタンを押しながら** GEEK を USB に挿し、現れた `RP2350` ドライブ(RP2040 では `RPI-RP2`)に `build/geek_i2c_sniffer.uf2`(またはリリースページからダウンロードしたファイル)をコピーする
- 2 回目以降は、動いたまま `picotool load -x -f build/geek_i2c_sniffer.uf2` でも書き込める。BOOTSEL モードへの切り替えが picotool の待ち時間に間に合わず「no accessible RP-series devices」と出ることがある。そのときは、もう BOOTSEL モードに入っているので、`-f` を外してもう一度実行すればよい

ビルドのオプション:

| オプション | 既定 | 意味 |
|---|---|---|
| `-DPICO_BOARD=waveshare_rp2040_geek` | `waveshare_rp2350_geek` | RP2040-GEEK 用にビルドする(`build` を消してから) |
| `-DSNIFF_SELFTEST_DEFAULT=0` | 1 | 起動時から I2C ポート(GP28/29)を監視する |
| `-DLCD_ROTATION=1` | 0 | 液晶の表示を 180 度回す(上下が逆に見えるとき) |

## 自己テスト

既定のファームウェアは自己テストのモードで起動します。GEEK が 250ms ごとに I2C の通信を自分で出し、それをスニファーで読みます。Bus 画面の `SELFTST` に、出した区間(START から次の START か STOP まで)の数と、スニファーが数え損ねた回数(`miss`)が出ます。

**段階 1: 配線なし**
挿すだけで動きます。相手がいないので、アドレスはすべて NACK になります(`50W NACK P` など)。START・アドレス・NACK・STOP を正しく読めているかを確かめる段階です。

**段階 2: SWD ポートと UART ポートをつなぐ**
SWD ポートのピン 1(GP2)と UART ポートのピン 1(GP4)、SWD ポートのピン 3(GP3)と UART ポートのピン 3(GP5)をつなぎます。GND は基板の中でつながっています。偽スレーブ(0x50)が応答するようになり、次のような流れが見えます。

```
  12.250  0x50 W  10 07 F8  P        <- 0x10 番地に 2 バイト書く
  12.500  0x50 W  10  Sr             <- 番地を指定して
  12.500  0x50 R  07 F8  P           <- Repeated START で読み戻す
  12.750  0x3C W  NACK  P            <- いないアドレス
  13.000  0x50 R  09  P
```

Bus 画面の `SLAVE` が `0x50 OK (read back)` になれば、書いた値を読み戻せています。

**段階 3: I2C ポートの入力を確かめる**
UART ポートのピン 1(GP4)を I2C ポートのピン 3(GP28)に、UART ポートのピン 3(GP5)を I2C ポートのピン 4(GP29)につなぎます。USB シリアルの `s` キー(下記)で、監視先だけを PORT に切り替えます。自己テストの信号は出したまま、本番と同じ入力から見えるはずです。

## 本番の使い方

1. **GEEK を先に USB につなぐ**。電源の入っていない GEEK を動いているバスにつなぐと、保護ダイオードを通じてバスを引っぱってしまう
2. I2C ポートのピン 1(GND)、ピン 3(SDA)、ピン 4(SCL)を、調べたいバスにつなぐ。**ピン 2(3V3)はつながない**
3. BOOT ボタンを 1〜3 秒押して離し、PORT モード(本番)にする。USB シリアルの `m` でも同じ。起動時から PORT モードにしたいときは `-DSNIFF_SELFTEST_DEFAULT=0` でビルドする

注意点:

- **3.3V のバス専用**です。5V の I2C を直接つなぐとチップが壊れます。
- I2C ポートのピンは入力のみです。何もつないでいないときに線が浮かないよう、内蔵の弱いプルアップ(約 50kΩ)を入れています。I2C はもともとプルアップで使うバスなので、普通のバス(プルアップは数 kΩ)にはほとんど影響しません。
- 長い配線はノイズを拾い、偽の START/STOP として読まれることがあります。できるだけ短くしてください。

## USB シリアル

GEEK は USB CDC のシリアルポートとして見えます。端末ソフトは何でも使えます。

```bash
picocom /dev/ttyACM0     # 終了は Ctrl-A Ctrl-X
```

ログは 1 区間(START から次の START か STOP まで)を 1 行で出します。

```
  <秒.ミリ秒>  <アドレス> <R/W>  <データ...>  <P | Sr>
```

- `XX!` は NACK が返ったバイトです。読み出しの最後のバイトへの NACK は正常なので印を付けません。
- `NACK` だけの行は、アドレスに応答がなかったことを表します。
- 時刻は CPU が処理した時点で、正確なタイムスタンプではありません(数 ms ずれることがある)。

キー操作では、**文字を打ってから Enter** を押します。端末がエコーを返しても誤動作しないよう、1 文字だけの行をコマンドとして扱います。

| キー | 動作 |
|---|---|
| `m` | 監視先と自己テストの信号をまとめて、本番 ⇔ 自己テストを切り替える(ボタンの 1〜3 秒押しと同じ) |
| `s` | 監視先だけを切り替える: SELF(GP4/5)⇔ PORT(GP28/29) |
| `g` | 自己テストの信号だけを出す / 止める |
| `c` | ログと統計を消す |
| `l` | USB へのログ出力を止める / 再開する |
| `1` `2` `3` | 液晶の画面を Log / Devices / Bus に切り替える |
| `i` | 状態をまとめて表示する |
| `h` | ヘルプ |

ホスト側が読まないときは、出せなかった行を捨てて数えます(Bus 画面の `drop`)。キャプチャが止まることはありません。

## ボタンと画面

BOOT ボタン(BOOTSEL)は、押していた長さで動作が変わります。動作するのはボタンを離したときです。

| 押し方 | 動作 |
|---|---|
| 短く押す(1 秒未満) | 画面を切り替える(Log → Devices → Bus) |
| 1〜3 秒押して離す | 本番 ⇔ 自己テストを切り替える |
| 3 秒以上押して離す | ログと統計を消す |

0.3 秒以上押していると、画面の下に「Release: (離すと起きること)」と進み具合のバーが出ます。バーの縦線が 1 秒の位置で、色が青(画面切り替え)→ 黄(モード切り替え)→ 赤(消去)と変わります。動作すると、画面の下に結果が短く出ます。

2 つのモード:

| モード | 監視先 | 自己テストの信号 |
|---|---|---|
| 自己テスト(SELF-TEST) | SELF: GP4 = SDA / GP5 = SCL | 出す |
| 本番(PORT) | PORT: I2C ポートの GP28 = SDA / GP29 = SCL | 止める |

上のバーでは、左端の 3 つの点が今の画面の位置を示します(左から Log / Devices / Bus)。右の丸いラベルは、クロック周波数と監視元(SELF / PORT)です。

- **Log**: 最近の 6 件。新しいものが上です。Repeated START でつながった「レジスタ番号を書いてから読む」やり取りは 1 行にまとめます(例: `76  W F7  R 51 2A 80`)。書いたバイトは黄、読んだバイトは青緑、NACK は赤で表示します。行末の `>` は、続きが画面に入りきらないことを表します。
- **Devices**: 見つかったアドレスごとの書き込み・読み出し・NACK の回数。よくあるチップの名前を添えます。名前はアドレスからの推測なので、同じアドレスを使う別のチップのこともあります。6 個以上あれば 3 秒ごとにページが切り替わります。
- **Bus**: 4 つのタイルで、クロック周波数(実測)、1 秒あたりの区間の数(TRAFFIC)と直近 20 秒のグラフ、NACK の数(右に内訳: アドレスへの NACK / データへの NACK)、バスの状態を表示します。大きな数は `1.2k` `12k` `1.2M` のように縮めます。下の帯は USB の接続と自己テストの結果です。

Bus 画面の HEALTH タイル:

| 表示 | 意味 |
|---|---|
| `OK` | 問題なし。右の点は今の線のレベル(緑 = High、黄 = Low) |
| `STUCK` | SDA か SCL が 200ms 以上 Low のまま |
| `ERR` | 形式の合わないデータ(`bad`)か、PIO の FIFO があふれた(`ovr`)。どちらも普通は 0 |

USB シリアルで `i` を送ると、START より前に来たバイトの数(`orphan`)なども含めて、すべての数を表示します。`orphan` は、観測を途中から始めると出ます。

文字は Adwaita Sans / Adwaita Mono(SIL Open Font License 1.1、`fonts/OFL.txt`)から作ったアンチエイリアス付きのビットマップです。大きさや太さを変えるときは `tools/gen_fonts.py` の表を書き換え、`python3 tools/gen_fonts.py` で `src/fonts.c` を作り直します(ホストの Pillow を使う)。スクリプトは、フォントを Fedora のインストール先(`/usr/share/fonts/` の下)から読みます。別の場所にあるときは、スクリプトの先頭のパスを書き換えます。

## テスト(実機なしで PC 上で動く)

先にファームウェアを一度ビルドしておきます。テストは、ファームウェアのビルドで `build/` にできる pioasm を使います。

```bash
tests/run_tests.sh
```

- `tests/pio_sim.py`: pioasm が出した命令をそのまま PC でエミュレートし、I2C の波形を流します。100kHz〜1MHz、ホールド時間 0、クロックストレッチ、Repeated START、STOP 直後の START、途中からの観測、ランダムな 40 パターンを確認します。
- `tests/test_decoder.c`: デコーダとログの書式。
- `tests/ui_preview.c`: 液晶の画面(通信なし、3 画面、異常時の Bus 画面)を画像に描き出します(`build/host-tests/*.ppm`)。

## ファイル

| ファイル | 内容 |
|---|---|
| `src/i2c_sniff.pio` | I2C を読む PIO プログラム(30 命令) |
| `src/scl_period.pio` | SCL の周期を測る PIO プログラム |
| `src/capture.c` | PIO と DMA のリングバッファ |
| `src/decoder.c` | ワード列を区間に組み立てる(pico 非依存) |
| `src/ui.c` / `src/gfx.c` / `src/lcd.c` | 画面、描画(アンチエイリアス)、ST7789 ドライバ |
| `src/fonts.c` | ビットマップフォント(`tools/gen_fonts.py` が生成) |
| `src/selftest.c` | 自己テストのマスターと偽スレーブ |
| `src/usbout.c` | キャプチャを止めない USB シリアル出力 |
| `src/button.c` | BOOTSEL ボタン |
| `src/config.h` | ピン割り当て |

## ライセンス

[MIT License](LICENSE) です。

フォントは Adwaita Sans / Adwaita Mono から作ったもので、SIL Open Font License 1.1(`fonts/OFL.txt`)に従います。

ファームウェアのバイナリには、Pico SDK、TinyUSB、C ライブラリの newlib も入っています。それぞれの著作権表示とライセンスは [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) にまとめています。
