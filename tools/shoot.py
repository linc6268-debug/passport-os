#!/usr/bin/env python3
"""tools/shoot.py —— 按脚本导航并逐屏抓取真机截图。

依赖调试固件（PASSPORT_DEBUG_TOOLS=ON）的串口命令通道：
  u/d/o/O/U 送按键，c 抓一帧，s 读状态。

设计要点：
  · 每步之后**断言**当前页面与关键状态（STATUS 行），不靠"按了几下"猜测；
  · 断言失败立即中止并打印实际值，避免像 P2.5 那样把界面走岔了还在继续按；
  · 截图保存为 docs/phase2/screenshots/NN_label.png，编号由设备递增。

用法：
  python tools/shoot.py --port COMx --out docs/phase2/screenshots
"""

import argparse
import pathlib
import re
import sys
import time

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import capture_screen as cs          # noqa: E402


class Device:
    def __init__(self, port, baud=115200, boot_wait=6.0):
        import serial
        self.ser = serial.Serial(port, baud, timeout=0.2)
        self.ser.setDTR(False)
        self.ser.setRTS(True)
        time.sleep(0.15)
        self.ser.setRTS(False)
        time.sleep(boot_wait)
        self.drain()

    def drain(self):
        self.ser.reset_input_buffer()

    def cmd(self, line, timeout=4.0, retries=2):
        """发一条命令，等到 STATUS 回来并解析成 dict（超时重发一次）。"""
        for attempt in range(retries):
            try:
                return self._cmd_once(line, timeout)
            except RuntimeError:
                if attempt == retries - 1:
                    raise
                print("    重发命令 %r" % line)
                time.sleep(0.3)

    def _cmd_once(self, line, timeout):
        self.ser.write((line + "\n").encode())
        self.ser.flush()
        deadline = time.time() + timeout
        buf = b""
        while time.time() < deadline:
            chunk = self.ser.read(512)
            if not chunk:
                continue
            buf += chunk
            # 只认到换行符为止的整行：splitlines() 会把"还没收完的最后一段"
            # 也当成一行返回，那样会解析出缺尾巴的 STATUS（曾经导致 KeyError）。
            parts = buf.split(b"\n")
            for raw in parts[:-1]:
                ln = raw.decode("utf-8", "replace").strip()
                if not ln.startswith("STATUS "):
                    continue
                fields = {}
                for part in ln[7:].split():
                    if "=" in part:
                        k, v = part.split("=", 1)
                        fields[k] = v
                if "page" in fields:
                    return fields
            buf = parts[-1]
        raise RuntimeError("命令 %r 没收到完整 STATUS" % line)

    def key(self, line):
        return self.cmd(line)

    def capture(self, out_dir, timeout=90.0, tries=3):
        last = None
        for attempt in range(1, tries + 1):
            self.ser.reset_input_buffer()
            self.ser.write(b"c\n")
            self.ser.flush()
            try:
                frame = cs.receive_frame(self.ser, time.time() + timeout)
            except cs.FrameError as exc:
                last = exc
                print("    重试 %d/%d：%s" % (attempt, tries, exc))
                time.sleep(0.5)
                continue
            missing = frame.w * frame.h - sum(frame.covered)
            if missing:
                last = RuntimeError("帧不完整：%d 像素未覆盖" % missing)
                print("    重试 %d/%d：%s" % (attempt, tries, last))
                continue
            path = out_dir / ("%02d_%s.png" % (frame.index, frame.label))
            cs.frame_to_png(frame.canvas, frame.w, frame.h, path)
            return path, frame
        raise last

    def close(self):
        self.ser.close()


def expect(fields, **want):
    """断言 STATUS 字段；返回 None 或错误描述。"""
    for k, v in want.items():
        got = fields.get(k)
        if got != str(v):
            return "%s: 期望 %s，实际 %s" % (k, v, got)
    return None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", required=True)
    ap.add_argument("--out", default="docs/phase2/screenshots")
    args = ap.parse_args()

    out_dir = pathlib.Path(args.out)
    out_dir.mkdir(parents=True, exist_ok=True)

    dev = Device(args.port)
    shots = []

    def step(cmd, note, **want):
        f = dev.key(cmd)
        err = expect(f, **want)
        if err:
            raise RuntimeError("%s 后断言失败 —— %s（当前 page=%s）" % (note, err, f.get("page")))
        print("  步进 %-28s page=%-9s bright=%s cfg=%s auto=%s tz=%s"
              % (note, f.get("page"), f.get("bright"), f.get("cfg_bright"),
                 f.get("auto_off"), f.get("tz")))
        return f

    def sel_to(index):
        """把当前列表选中项挪到 index（按 sel 闭环，不靠按键次数）。"""
        guard = 0
        while int(dev.cmd("s")["sel"]) != index and guard < 8:
            dev.key("d")
            guard += 1
        if int(dev.cmd("s")["sel"]) != index:
            raise RuntimeError("选中项没到 %d（实际 %s）" % (index, dev.cmd("s")["sel"]))

    def shot(hint, slug):
        """hint 给人看（可中文），slug 决定文件名（ASCII，便于引用）。"""
        p, fr = dev.capture(out_dir)
        target = out_dir / ("%02d_%s.png" % (fr.index, slug))
        p.replace(target)
        shots.append(target)
        print("  截图 %-12s -> %s" % (hint, target.name))

    try:
        f = dev.cmd("s")
        if f.get("page") != "menu":
            raise RuntimeError("起点不在菜单（根页）：page=%s" % f.get("page"))
        shot("主菜单", "menu")

        sel_to(0)

        step("o", "菜单→诊断", page="diag")
        shot("诊断页", "diag")

        step("O", "诊断→菜单", page="menu")
        step("d", "菜单选中设置")
        step("o", "菜单→设置", page="settings")
        shot("设置浏览", "settings")

        before = int(dev.cmd("s")["cfg_bright"])
        step("o", "设置→进入亮度编辑")
        f = step("u", "亮度 +10（预览）")
        if int(f["bright"]) == before:
            raise RuntimeError("亮度预览没有改变实际值")
        if int(f["cfg_bright"]) != before:
            raise RuntimeError("预览不应写入配置")
        shot("亮度编辑态", "settings_bright_edit")
        step("O", "取消亮度编辑")
        f = dev.cmd("s")
        if int(f["bright"]) != before:
            raise RuntimeError("取消后亮度没有回到 %d" % before)

        step("d", "选中自动熄屏")
        step("o", "进入熄屏编辑")
        step("d", "档位切换一次")
        shot("熄屏编辑态", "settings_autooff_edit")
        step("O", "取消熄屏编辑")

        step("d", "选中日期时间")
        step("d", "选中时区")
        f = step("o", "进入时区编辑")
        if f.get("page") != "settings":
            raise RuntimeError("时区就地编辑应仍停在 settings，实际 %s" % f.get("page"))
        f = step("u", "时区 +30 分钟")
        if int(f["tz"]) == 480:
            raise RuntimeError("时区预览没有生效")
        shot("时区编辑态", "settings_tz_edit")
        f = step("O", "取消时区编辑")
        if int(f["tz"]) != 480:
            raise RuntimeError("取消后时区没有回到 480")

        step("u", "退回日期时间")
        step("o", "进入日期时间", page="set_clock")
        shot("校时浏览", "clock_browse")

        step("o", "选定年")
        step("u", "年 +1")
        shot("校时编辑", "clock_edit")
        step("O", "放弃字段修改")

        step("O", "返回设置", page="settings")
        step("d", "选中时区")
        step("d", "选中关于")
        step("o", "进入关于", page="about")
        shot("关于-首页", "about_p1")
        step("d", "关于下翻")
        shot("关于-次页", "about_p2")

        # 锁屏单独拍一张：记录"已锁定"标题与「任意键 / 解锁进菜单」提示。
        step("O", "关于→设置", page="settings")
        step("O", "设置→菜单", page="menu")
        step("U", "UP 长按锁屏", page="lock", locked=1)
        shot("锁屏", "lock")
        step("o", "任意键解锁→菜单（根页）", page="menu", locked=0)

        print("\n完成：%d 张截图 -> %s" % (len(shots), out_dir))
    finally:
        dev.close()


if __name__ == "__main__":
    main()
