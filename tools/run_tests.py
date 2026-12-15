#!/usr/bin/env python3
"""tools/run_tests.py —— 真机回归测试（Device automated test）。

思路：
  · 用调试固件的串口命令通道发送按键，**每步用 STATUS 断言**页面/深度/锁屏/背光/配置；
  · 断言失败立刻抛错，不继续盲按（P2.5 的教训）；
  · 测试前给配置拍快照，结束后恢复并复核，避免把设备留在测试状态；
  · 结果分 PASS / FAIL / NOT RUN 三类，FAIL 不是异常退出，而是汇总后非零退出。

用法：
  python tools/run_tests.py --port COMx [--rounds 100]
"""

import argparse
import pathlib
import sys
import time

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
from shoot import Device                      # noqa: E402  （复用同一套命令通道）


class Fail(AssertionError):
    pass


REQUIRED = ("page", "sel", "top", "depth", "locked", "power", "frozen", "ui_tick", "stdby",
            "bright", "cfg_bright", "auto_off", "tz", "free", "largest", "in_drop",
            "nvs_w", "nvs_noop")


def snap(d):
    f = d.cmd("s")
    return {k: int(f[k]) for k in REQUIRED if k in f and f[k].lstrip("-").isdigit()}


def check(f, **want):
    for k, v in want.items():
        if f.get(k) != str(v):
            raise Fail("%s 期望 %s，实际 %s" % (k, v, f.get(k)))


def select(d, index, count):
    """把当前列表的选中项精确挪到 index（用 STATUS.sel 闭环，不数按键次数）。"""
    f = d.cmd("s")
    cur = int(f["sel"])
    if cur < 0:
        raise Fail("当前页面没有列表（page=%s）" % f["page"])
    for _ in range((index - cur) % count):
        d.key("d")
    f = d.cmd("s")
    if int(f["sel"]) != index:
        raise Fail("选中项没到 %d（实际 %s）" % (index, f["sel"]))


def open_menu(d):
    """回到根页（菜单）。P2.6 起菜单就是根页，开机即到，没有桌面层。"""
    return to_root(d)


def open_settings(d):
    open_menu(d)
    select(d, 1, 2)         # 菜单：0=诊断，1=设置
    f = d.key("o")
    check(f, page="settings")
    return f


def to_root(d):
    """回到根页（菜单）且亮屏未锁屏；路径不对就一步步退，不靠固定次数。"""
    for _ in range(12):
        f = d.cmd("s")
        if f["page"] == "menu" and f["locked"] == "0" and f["power"] != "2":
            return f
        if f["power"] == "2":
            d.key("o")          # 熄屏：第一下只亮屏
        elif f["locked"] == "1":
            d.key("o")          # 锁屏：任意键解锁 → 直接回菜单
        else:
            d.key("O")          # 普通页：返回上一级（菜单是根，长按无动作）
    raise Fail("无法回到根页（菜单）")


# ---------------------------------------------------------------------------
# 用例
# ---------------------------------------------------------------------------
def t_boot_menu(d):
    f = to_root(d)
    check(f, page="menu", depth=1, locked=0)


def t_menu_enter_back(d):
    """根页 = 菜单：进入设置再返回，深度 1 → 2 → 1。"""
    to_root(d)
    f = open_settings(d)
    check(f, depth=2)
    f = d.key("O")
    check(f, page="menu", depth=1)


def t_menu_focus_restore(d):
    """菜单记住上次选中项：选到"设置"→进→退，回来仍停在"设置"。"""
    to_root(d)
    select(d, 1, 2)         # 选中"设置"
    f = d.key("o")
    check(f, page="settings")
    f = d.key("O")
    check(f, page="menu")
    f = d.cmd("s")
    if int(f["sel"]) != 1:
        raise Fail("菜单没有恢复选中项（sel=%s）" % f["sel"])


def t_settings_enter_leave(d):
    f = open_settings(d)
    check(f, depth=2)
    f = d.key("O")
    check(f, page="menu", depth=1)


def t_list_wrap(d):
    """菜单只有 2 项：首项按上应到末项（设置）。"""
    open_menu(d)
    select(d, 0, 2)         # 首项
    d.key("u")              # 回绕到末项 = 设置
    f = d.cmd("s")
    if int(f["sel"]) != 1:
        raise Fail("首项按上未回绕到末项（sel=%s）" % f["sel"])
    f = d.key("o")
    check(f, page="settings")
    f = d.key("O")
    check(f, page="menu", depth=1)


def t_edit_confirm(d):
    """亮度：进入编辑 → +10 → 确认，配置应 +10；随后改回。"""
    open_settings(d)
    base = snap(d)["cfg_bright"]
    select(d, 0, 5)                        # 亮度
    d.key("o")                              # 进入亮度编辑
    f = d.key("u")
    check(f, page="settings")               # 就地编辑仍在本页
    if int(f["bright"]) == base:
        raise Fail("预览没有改变实际亮度")
    f = d.key("o")                          # 确认
    if int(f["cfg_bright"]) != base + 10:
        raise Fail("确认后配置未变成 %d" % (base + 10))
    select(d, 0, 5)                        # 再进亮度
    d.key("o")                              # 进入编辑
    d.key("d"); d.key("o")                  # 减 10 并确认
    f = d.cmd("s")
    if int(f["cfg_bright"]) != base:
        raise Fail("未能改回 %d" % base)
    to_root(d)


def t_edit_cancel(d):
    open_settings(d)
    base = snap(d)["cfg_bright"]
    select(d, 0, 5)                        # 亮度
    d.key("o")                              # 编辑
    d.key("u")                              # 预览 +10
    f = d.key("O")                          # 取消
    check(f, page="settings")
    if int(f["cfg_bright"]) != base or int(f["bright"]) != base:
        raise Fail("取消后亮度没有恢复（cfg=%s bright=%s，基线 %d）"
                   % (f["cfg_bright"], f["bright"], base))
    to_root(d)


def t_clock_browse_edit(d):
    """校时页：进入后是浏览态；OK 才是"选定字段"。"""
    open_settings(d)
    select(d, 2, 5)                        # 日期时间
    f = d.key("o")
    check(f, page="set_clock", depth=3)
    d.key("o")                              # 选定"年"
    f = d.key("u")                          # 改值不应离开本页
    check(f, page="set_clock")
    d.key("O")                              # 放弃该字段
    f = d.key("O")                          # 返回设置
    check(f, page="settings")
    to_root(d)


def t_manual_lock(d):
    to_root(d)
    f = d.key("U")                          # UP 长按
    check(f, locked=1, page="lock", depth=1)  # 锁屏不进栈
    f = d.key("o")                          # 任意键短按解锁 → 回菜单
    check(f, locked=0, page="menu", depth=1)


def t_lock_long_noop(d):
    to_root(d)
    d.key("U")
    f = d.key("U")                          # 锁屏下长按无动作
    check(f, locked=1, page="lock")
    d.key("o")


def t_auto_off_and_wake(d, set_off, restore_off):
    """把熄屏设为 15 s：10 s 暗屏、15 s 熄屏并锁屏；第一下仅唤醒。"""
    to_root(d)
    set_off(15)
    t0 = time.time()
    off_deadline = t0 + 25
    seen_off = False
    while time.time() < off_deadline:
        f = d.cmd("s")
        if f["power"] == "2":
            seen_off = True
            check(f, locked=1)
            break
        time.sleep(2)
    if not seen_off:
        raise Fail("25 秒内没有熄屏")

    f = d.key("o")                          # 第一下：只唤醒
    check(f, power=0)
    if f["locked"] != "1":
        raise Fail("第一下就解锁了（应仍为锁屏）")
    f = d.key("o")                          # 第二下：解锁 → 菜单
    check(f, locked=0, page="menu")
    restore_off()


def t_standby_wake(d):
    """待机（熄屏+面板睡眠+UI 暂停）与两段唤醒。"""
    to_root(d)
    f0 = d.cmd("s")
    epoch0 = int(f0["epoch"])
    stdby0 = int(f0["stdby"])

    d.key("z")                              # 立即进入待机（走真实状态机）
    f = d.cmd("s")
    check(f, power=2, frozen=1, locked=1)
    if int(f["stdby"]) != stdby0 + 1:
        raise Fail("待机计数未增加（%s -> %s）" % (stdby0, f["stdby"]))
    # 以"已冻结"这一刻的计数为基线：tick0 在 z 之前读取，最后一拍心跳
    # 可能恰好落在两者之间，拿它比较会误报"仍在跑"。
    tick_frozen = int(f["ui_tick"])

    time.sleep(2.5)                         # 跨 2 个以上心跳
    f = d.cmd("s")
    if int(f["ui_tick"]) != tick_frozen:
        raise Fail("待机期间 UI 心跳仍在跑（%s -> %s），应冻结" % (tick_frozen, f["ui_tick"]))
    if int(f["epoch"]) <= epoch0:
        raise Fail("待机期间系统时间停了（%d -> %s）" % (epoch0, f["epoch"]))

    f = d.key("o")                          # 第一下：只亮屏
    check(f, power=0, frozen=0)
    if f["locked"] != "1":
        raise Fail("第一下就解锁了（应仍锁屏）")
    if int(f["bright"]) != int(f["cfg_bright"]):
        raise Fail("背光没有回到配置值（%s vs %s）" % (f["bright"], f["cfg_bright"]))

    f = d.key("o")                          # 第二下：解锁回菜单
    check(f, locked=0, page="menu")
    time.sleep(1.3)                         # UI 心跳 1 Hz，等一个周期再看
    f = d.cmd("s")
    if int(f["ui_tick"]) <= tick_frozen:
        raise Fail("唤醒后 UI 心跳没恢复（%s -> %s）" % (tick_frozen, f["ui_tick"]))


def t_standby_rounds(d, rounds):
    """N 轮待机/唤醒：三键轮流唤醒，Heap 不持续下降。"""
    to_root(d)
    first = snap(d)
    keys = ("o", "u", "d")                  # 三键分别唤醒
    for i in range(rounds):
        d.key("z")
        f = d.cmd("s")
        if f["power"] != "2":
            raise Fail("第 %d 轮没进入待机" % (i + 1))
        if f["locked"] != "1":
            raise Fail("第 %d 轮待机后没锁屏（locked=%s）" % (i + 1, f["locked"]))
        d.key(keys[i % 3])                  # 第一下：唤醒（亮屏，吞掉整轮）
        d.key("o")                          # 第二下：解锁
        f = d.cmd("s")
        if f["page"] != "menu" or f["locked"] != "0":
            raise Fail("第 %d 轮没回到菜单（page=%s locked=%s）" % (i + 1, f["page"], f["locked"]))
    last = snap(d)
    if last["free"] < first["free"] - 2048 or last["largest"] < first["largest"] - 2048:
        raise Fail("待机/唤醒 %d 轮后堆下降：free %d→%d largest %d→%d"
                   % (rounds, first["free"], last["free"], first["largest"], last["largest"]))
    return "free %d→%d largest %d→%d stdby=%d" % (first["free"], last["free"],
                                                   first["largest"], last["largest"],
                                                   last["stdby"] - first["stdby"])


def t_round_trips(d, rounds):
    """菜单 ↔ 设置 ↔ 页 往返：页面成对创建销毁，堆不持续下降。"""
    to_root(d)
    first = snap(d)
    for i in range(rounds):
        select(d, 1, 2)
        d.key("o")                          # 菜单 → 设置
        d.key("O")                          # 设置 → 菜单
    last = snap(d)
    if last["free"] < first["free"] - 2048 or last["largest"] < first["largest"] - 2048:
        raise Fail("往返 %d 轮后堆下降：free %d→%d largest %d→%d"
                   % (rounds, first["free"], last["free"], first["largest"], last["largest"]))
    return "free %d→%d largest %d→%d" % (first["free"], last["free"],
                                          first["largest"], last["largest"])


def t_lock_rounds(d, rounds):
    to_root(d)
    first = snap(d)
    for i in range(rounds):
        f = d.key("U")
        if f["locked"] != "1":
            raise Fail("第 %d 轮没锁上" % (i + 1))
        f = d.key("o")
        if f["locked"] != "0" or f["page"] != "menu":
            raise Fail("第 %d 轮没解锁回菜单（page=%s）" % (i + 1, f["page"]))
    last = snap(d)
    if last["free"] < first["free"] - 2048 or last["largest"] < first["largest"] - 2048:
        raise Fail("锁/解锁 %d 轮后堆下降" % rounds)
    return "free %d→%d largest %d→%d" % (first["free"], last["free"],
                                          first["largest"], last["largest"])


def t_list_scroll(d):
    """关于页 7 项、可见 6 行：逐行滚动，不跳页、不出现空行。

    sel 0–5 时 top=0；sel 6 时 top=1（末项贴底）。若退回按页跳，sel=6 会 top=6
    （上面 2 项 + 4 行空）或 top 突跳，都会被这里抓到。
    """
    open_settings(d)
    select(d, 4, 5)                        # 关于
    d.key("o")
    f = d.cmd("s")
    check(f, page="about")
    if int(f["sel"]) != 0 or int(f["top"]) != 0:
        raise Fail("首屏应 sel=0 top=0，实际 sel=%s top=%s" % (f["sel"], f["top"]))
    for i in range(1, 6):
        d.key("d")
        f = d.cmd("s")
        if int(f["top"]) != 0:
            raise Fail("sel=%d 时 top 应仍为 0，实际 %s" % (i, f["top"]))
    d.key("d")                              # sel=6，最后一项
    f = d.cmd("s")
    if int(f["sel"]) != 6 or int(f["top"]) != 1:
        raise Fail("末项应 sel=6 top=1（逐行、贴底），实际 sel=%s top=%s" % (f["sel"], f["top"]))
    d.key("O")
    to_root(d)


def t_nvs_same_value(d):
    """同值保存不应产生 NVS 写入。"""
    open_settings(d)
    select(d, 0, 5)
    f0 = d.cmd("s")
    w0 = int(f0["nvs_w"])
    d.key("o")            # 进入亮度编辑
    d.key("o")            # 不改值直接确认
    f1 = d.cmd("s")
    if int(f1["nvs_w"]) != w0:
        raise Fail("同值确认产生了 %d 次写入" % (int(f1["nvs_w"]) - w0))
    if int(f1["nvs_noop"]) <= int(f0["nvs_noop"]):
        raise Fail("没有记录到 noop（同值跳写）计数")
    to_root(d)


# ---------------------------------------------------------------------------
def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", required=True)
    ap.add_argument("--rounds", type=int, default=100)
    args = ap.parse_args()

    dev = Device(args.port)
    results = []

    def run(name, fn, *extra):
        t0 = time.time()
        try:
            note = fn(dev, *extra)
            results.append((name, "PASS", note or "", time.time() - t0))
            print("PASS  %-28s %5.1fs %s" % (name, time.time() - t0, note or ""))
        except Exception as exc:                     # noqa: BLE001
            results.append((name, "FAIL", str(exc), time.time() - t0))
            print("FAIL  %-28s %5.1fs %s" % (name, time.time() - t0, exc))
            try:
                to_root(dev)
            except Exception:
                pass

    try:
        base = snap(dev)
        print("配置快照：亮度 %d，熄屏 %d s，时区 %d min\n"
              % (base["cfg_bright"], base["auto_off"], base["tz"]))

        def cycle_auto_off_to(target):
            """在"自动熄屏"编辑态里循环到目标秒数。

            不假设当前是哪个档位：UP = 档位增大、DOWN = 减小，最多 6 步就能绕一圈。
            之前两个失败的用例都是"假设初值"造成的，这里改成闭环。
            """
            open_settings(dev)
            select(dev, 1, 5)                        # 自动熄屏
            dev.key("o")                             # 进入编辑
            for _ in range(6):
                f = dev.cmd("s")
                if int(f["auto_off"]) == target:
                    break
                dev.key("u")
            f = dev.key("o")                         # 确认
            if int(f["auto_off"]) != target:
                raise Fail("熄屏没能调到 %d s（实际 %s）" % (target, f["auto_off"]))
            dev.key("O"); dev.key("O")

        def set_off(seconds):
            cycle_auto_off_to(seconds)

        def restore_off():
            cycle_auto_off_to(base["auto_off"])

        run("启动落到菜单", t_boot_menu)
        run("菜单进入设置并返回", t_menu_enter_back)
        run("菜单焦点恢复", t_menu_focus_restore)
        run("设置进入与返回", t_settings_enter_leave)
        run("列表首尾循环", t_list_wrap)
        run("数值编辑确认", t_edit_confirm)
        run("数值编辑取消", t_edit_cancel)
        run("校时浏览/编辑切换", t_clock_browse_edit)
        run("手动锁屏与任意键解锁", t_manual_lock)
        run("锁屏下长按无动作", t_lock_long_noop)
        run("列表逐行滚动不跳页", t_list_scroll)
        run("同值保存不写 NVS", t_nvs_same_value)
        run("自动熄屏/第一下仅唤醒", t_auto_off_and_wake, set_off, restore_off)
        run("待机与两段唤醒", t_standby_wake)
        run("待机/唤醒 %d 轮" % args.rounds, t_standby_rounds, args.rounds)
        run("菜单↔设置往返 %d 轮" % args.rounds, t_round_trips, args.rounds)
        run("锁屏解锁 %d 轮" % args.rounds, t_lock_rounds, args.rounds)

        # 恢复并复核用户配置
        fin = snap(dev)
        drift = [k for k in ("cfg_bright", "auto_off", "tz") if fin[k] != base[k]]
        if drift:
            results.append(("配置恢复", "FAIL", "与快照不一致：%s" % drift, 0.0))
        else:
            results.append(("配置恢复", "PASS", "亮度/熄屏/时区与快照一致", 0.0))
    finally:
        dev.close()

    print("\n== 汇总 ==")
    bad = 0
    for name, verdict, note, secs in results:
        print("%-5s %-30s %s" % (verdict, name, note))
        bad += (verdict == "FAIL")
    print("\n%d 项，失败 %d 项" % (len(results), bad))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
