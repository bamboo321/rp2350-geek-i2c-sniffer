#!/usr/bin/env bash
# PC 上のテストをまとめて実行する(ホストの gcc と Python 3 を使う)
#   ファームウェアを一度ビルドして build/ に pioasm がある状態で:
#   tests/run_tests.sh
set -euo pipefail
cd "$(dirname "$0")/.."

PIOASM=build/pioasm-install/pioasm/pioasm
[ -x "$PIOASM" ] || PIOASM=build/pioasm/pioasm
[ -x "$PIOASM" ] || { echo "pioasm がありません。先にファームウェアをビルドしてください"; exit 1; }

OUT=build/host-tests
mkdir -p "$OUT"

echo "== PIO エミュレーション =="
python3 tests/pio_sim.py "$PIOASM"

echo
echo "== デコーダ =="
gcc -std=c11 -Wall -Wextra -Werror -Isrc tests/test_decoder.c src/decoder.c -o "$OUT/test_decoder"
"$OUT/test_decoder"

echo
echo "== 画面プレビュー(PPM を書き出す) =="
gcc -std=c11 -Wall -Wextra -Werror -Isrc tests/ui_preview.c src/ui.c src/gfx.c src/fonts.c src/decoder.c -lm -o "$OUT/ui_preview"
"$OUT/ui_preview" "$OUT"

echo
echo "すべて成功"
