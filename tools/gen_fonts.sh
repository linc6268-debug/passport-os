#!/usr/bin/env bash
# tools/gen_fonts.sh —— 从源码里的实际文案生成三个 LVGL 字库子集。
#
# 为什么要有这个脚本：
#   P2.4 起界面是中文，但只嵌入"实际用到的字形"。字形清单由 tools/gen_fonts_chars.py
#   从 main/ 的字符串字面量里抽取；改文案后重跑本脚本，不要手改生成的 .c 文件。
#
# 用法（Git Bash / WSL）：
#   bash tools/gen_fonts.sh
#   FONT_SRC=/path/to/font.otf bash tools/gen_fonts.sh
#
# 源字体：Noto Sans SC Regular（SIL Open Font License 1.1）。
#   只嵌入子集，字体本身不入库；换字体只需改 FONT_SRC，代码不用动。
#
# 依赖：node/npm（npx 自动获取 lv_font_conv@1.5.3）、python。
set -euo pipefail

cd "$(dirname "$0")/.."

FONT_SRC="${FONT_SRC:-/tmp/NotoSansSC-Regular.otf}"
LVCONV="npx -y lv_font_conv@1.5.3"

if [ ! -f "$FONT_SRC" ]; then
  echo "找不到源字体：$FONT_SRC" >&2
  echo "提示：FONT_SRC=/path/to/NotoSansSC-Regular.otf bash tools/gen_fonts.sh" >&2
  exit 1
fi

SYMBOLS=$(python tools/gen_fonts_chars.py)
echo "字形数：$(printf '%s' "$SYMBOLS" | wc -m)"

for SIZE in 14 20; do
  $LVCONV --size "$SIZE" --bpp 4 --no-compress --no-kerning \
    --font "$FONT_SRC" --symbols "$SYMBOLS" \
    --format lvgl --lv-include "lvgl.h" \
    --output "main/ui_font_cjk_${SIZE}.c"
  echo "  -> main/ui_font_cjk_${SIZE}.c"
done

$LVCONV --size 64 --bpp 4 --no-compress --no-kerning \
  --font "$FONT_SRC" --symbols "0123456789:- " \
  --format lvgl --lv-include "lvgl.h" \
  --output "main/ui_font_clock_64.c"
echo "  -> main/ui_font_clock_64.c"

ls -l main/ui_font_*.c
