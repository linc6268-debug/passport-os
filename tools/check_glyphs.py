# tools/check_glyphs.py —— 校验屏幕上的每个字都在字库子集里。
#
# 为什么需要：LVGL 找不到字形时不会报错，只是不画（表现成"文字缺一块"）。
# 中文字库是子集，改文案后忘记重跑 tools/gen_fonts.sh 就会出现这种静默故障。
#
# 用法：python tools/check_glyphs.py
# 退出码 0 表示全覆盖；1 表示有缺字（会列出缺的字与来源文件）。
import glob
import io
import re
import sys

# printf 与 strftime 两种格式符都要覆盖（%luK、%dmV、%H:%M、%Y年）
FORMAT_SPEC = re.compile(r"%(?:[-+ #0-9.*hljztL]*[diouxXeEfgGaAcspn%]|[A-Za-z%])")

FONT_FILES = {
    14: "main/ui_font_cjk_14.c",
    20: "main/ui_font_cjk_20.c",
}


def cmap_of(path):
    """解析 lv_font_conv 生成的 cmap。

    两种格式都要处理：
      · FORMAT0（连续段）：.unicode_list = NULL，[range_start, +range_length) 全部覆盖；
        本次把 ASCII 扩成 0x20-0x7E 全集后就走这条路径。
      · SPARSE（稀疏段）：.unicode_list = unicode_list_N，码位 = range_start + 元素值。
    """
    src = io.open(path, encoding="utf-8").read()

    lists = {}
    for name, body in re.findall(
            r"unicode_list_(\d+)\[\]\s*=\s*\{([^}]*)\}", src, flags=re.S):
        lists[int(name)] = [int(v, 16) if v.lower().startswith("0x") else int(v)
                            for v in re.findall(r"0x[0-9a-fA-F]+|\b\d+\b", body)]

    covered = set()
    pattern = re.compile(
        r"\.range_start\s*=\s*(\d+)\s*,"
        r".*?\.range_length\s*=\s*(\d+)\s*,"
        r".*?\.unicode_list\s*=\s*(NULL|unicode_list_(\d+))",
        flags=re.S)

    for start, length, token, list_id in pattern.findall(src):
        base = int(start)
        if token == "NULL":
            covered.update(range(base, base + int(length)))
        else:
            for value in lists.get(int(list_id), []):
                covered.add(base + value)

    return covered


def strip_comments(src):
    src = re.sub(r"/\*.*?\*/", "", src, flags=re.S)
    src = re.sub(r"//[^\n]*", "", src)
    src = re.sub(r"^\s*#include[^\n]*", "", src, flags=re.M)
    # 页面 id（.id = "menu"）只用于日志，不上屏
    src = re.sub(r"\.id\s*=\s*\"[^\"]*\"", "", src)
    # 日志 TAG（static const char *TAG = "diag";）同样不上屏
    src = re.sub(r'TAG\s*=\s*"[^"]*"', "", src)
    return src


def literals(src):
    src = strip_comments(src)
    src = re.sub(r"ESP_LOG[A-Z]\s*\([^;]*\);", "", src, flags=re.S)
    return re.findall(r'"((?:[^"\\]|\\.)*)"', src)


def main():
    covered = set()
    for path in FONT_FILES.values():
        covered |= cmap_of(path)
    if not covered:
        print("解析不到字库覆盖范围，检查生成文件是否正常")
        return 1

    missing = {}
    for path in sorted(glob.glob("main/page_*.c") + glob.glob("main/ui_clock.c") +
                       glob.glob("main/ui_kit.c")):
        for text in literals(io.open(path, encoding="utf-8").read()):
            # printf / strftime 的格式符不显示，例如 %luK 里的 l/u、%Y年 里的 Y
            text = FORMAT_SPEC.sub("", text)
            for ch in text:
                if ord(ch) >= 0x20 and ord(ch) not in covered:
                    missing.setdefault(ch, set()).add(path)

    if not missing:
        print("字库覆盖检查：PASS（%d 个码位）" % len(covered))
        return 0

    print("字库缺字：")
    for ch, files in sorted(missing.items()):
        print("  U+%04X %r  <- %s" % (ord(ch), ch, ", ".join(sorted(files))))
    return 1


if __name__ == "__main__":
    sys.exit(main())
