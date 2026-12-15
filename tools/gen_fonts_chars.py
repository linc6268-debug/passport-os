# tools/gen_fonts_chars.py —— 从 main/ 的字符串字面量里抽出屏幕上会用到的字形。
#
# 只取双引号字符串里的字符；注释一律跳过。否则中文注释会把几百个用不到的字塞进字库。
import glob
import io
import re


def strip_comments(src):
    src = re.sub(r"/\*.*?\*/", "", src, flags=re.S)
    src = re.sub(r"//[^\n]*", "", src)
    # #include "..." 里的路径不是界面文字，先剔掉
    src = re.sub(r"^\s*#include[^\n]*", "", src, flags=re.M)
    return src


def literals(src):
    src = strip_comments(src)
    # 日志宏里的中文是串口输出，不进字库：整段 ESP_LOGx(...); 先剔掉。
    src = re.sub(r"ESP_LOG[A-Z]\s*\([^;]*\);", "", src, flags=re.S)
    return re.findall(r'"((?:[^"\\]|\\.)*)"', src)


def main():
    chars = set()
    for path in sorted(glob.glob("main/*.c") + glob.glob("main/*.h")):
        for text in literals(io.open(path, encoding="utf-8").read()):
            for ch in text:
                if "\u4e00" <= ch <= "\u9fff":
                    chars.add(ch)

    # 屏幕上的 ASCII：时间 4:35、电量 95%、电压 4122mV、堆 240K/112K、占位符 --、
    # 关于页的 ESP32-C3 / v5.5.3 / UTC+8 / git 短哈希 等。
    # 直接取可见 ASCII 全集（0x20-0x7E）：95 个字形约 15 KB，换掉"某个拉丁字符没字形
    # 就静默空白"这一整类问题，比逐字枚举划算。
    ascii_extra = "".join(chr(c) for c in range(0x20, 0x7F))
    return "".join(sorted(chars)) + ascii_extra


if __name__ == "__main__":
    import sys

    sys.stdout.write(main())
