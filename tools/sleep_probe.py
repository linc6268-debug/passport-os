"""Single-shot PassportOS pin + sleep checks. Never resets or retransmits nap."""
import argparse
import json
import time
from pathlib import Path


def require(ok, msg):
    if not ok:
        raise ValueError(msg)


def fields(line):
    result = {}
    for pair in line.split()[1:]:
        key, value = pair.split("=", 1)
        require(key and value and key not in result, "invalid field: " + pair)
        result[key] = value
    return result


def check_status(status, cause):
    active = cause == "gpio"
    require(status["page"] == "lock" and status["locked"] == "1", "unexpected unlock")
    require(int(status["power"]) == (0 if active else 2), "unexpected screen state")
    require(int(status["frozen"]) == int(not active), "UI freeze mismatch")


def verify(probe, status, previous, baseline, cause):
    require(probe["boot"] == previous["boot"], "device restarted")
    require(int(probe["seq"]) == int(previous["seq"]) + 1, "stale or skipped sample")
    require(probe["mode"] == ("pin" if cause == "none" else "nap"), "wrong command")
    require(probe["stage"] == "restored", "failed at " + probe["stage"])
    for key in ("err", "cleanup", "resume"):
        require(probe[key] == "0", key + " failed")
    require(probe["cause"] == cause, "unexpected wake source")
    require(probe["level"] == "1" and int(probe["mv"]) >= 1900, "key held at entry")
    require(int(probe["after"]) >= (0 if cause == "gpio" else 1900), "bad ADC restore")
    require(probe["ready"] == "1", "release not confirmed")
    if cause == "none":
        require(probe["armed"] == "1", "pin check did not arm nap")
        require(int(probe["us"]) == 0, "pin unexpectedly slept")
    else:
        require(probe["armed"] == "0", "nap did not consume pin check")
        us = int(probe["us"])
        lower = 1_800_000 if cause == "timer" else 1
        require(lower <= us <= 2_300_000, "unexpected sleep duration")
        if int(baseline["epoch"]) >= 0:
            require(int(status["epoch"]) >= int(baseline["epoch"]), "clock went backwards")
            require(abs(int(probe["wall"]) - us / 1e6) <= 1.05, "wall clock mismatch")
    check_status(status, cause)
    for key in ("in_drop", "stdby", "auto_off", "cfg_bright", "tz"):
        require(status[key] == baseline[key], key + " changed")
    if cause != "gpio":
        require(status["ui_tick"] == baseline["ui_tick"], "UI advanced in standby")


def lines(port, timeout):
    # pySerial readline can return a partial line on timeout, even mid-codepoint.
    deadline = time.monotonic() + timeout
    pending = bytearray()
    while time.monotonic() < deadline:
        pending.extend(port.readline())
        require(len(pending) < 4096, "oversized serial line")
        if pending.endswith(b"\n"):
            yield pending.decode("utf8", "replace").strip()
            pending.clear()


def exchange(port, cmd):
    port.write((cmd + "\n").encode("ascii"))
    probe = None
    for line in lines(port, 5):
        if line.startswith("PROBE "):
            probe = fields(line)
        elif line.startswith("STATUS "):
            if cmd in ("last", "pin", "nap"):
                require(probe is not None, "missing PROBE, check build flags")
            return probe, fields(line)
    raise TimeoutError("no response to " + cmd + ", retrieve last without resetting")


def cycle(port, key=None, pin_only=False, arm=None):
    previous, state = exchange(port, "last")
    require(pin_only or previous.get("offline") == "1", "unsafe legacy nap firmware")
    require(int(state["auto_off"]) > 0, "auto-off disabled")
    if state["power"] != "2":
        _, state = exchange(port, "z")
    check_status(state, "none")
    time.sleep(.35)
    pin, status = exchange(port, "pin")
    print(json.dumps([pin, status]), flush=True)
    verify(pin, status, previous, state, "none")
    if pin_only:
        return
    # ADC sampling restarts after pin. Ready at 60 ms, handoff allowed at 250 ms.
    time.sleep(.30)
    if arm:
        require(pin.get("window") == "120", "wrong offline window")
        with Path(arm).open("x", encoding="utf8") as out:
            json.dump([pin, state, key], out)
        port.write(b"unplug\n")
        for line in lines(port, 3):
            if line == "OFFLINE waiting seq=" + str(int(pin["seq"]) + 1):
                print("已受理，请在 110 秒内拔线。等待 5 秒后重新连接。")
                return
            require(line != "OFFLINE refused", "offline test refused")
        raise TimeoutError("no offline acknowledgement, keep USB connected for 125 seconds")
    result, status = exchange(port, "nap")
    print(json.dumps([result, status]), flush=True)
    require(result["boot"] == pin["boot"] and int(result["seq"]) == int(pin["seq"]) + 1,
            "stale USB guard result")
    require(result["stage"] == "usb" and result["armed"] == "0" and result["us"] == "0",
            "connected nap was not rejected")
    check_status(status, "none")


def read_trial(port, record):
    pin, state, key = json.loads(Path(record).read_text(encoding="utf8"))
    result, status = exchange(port, "last")
    print(json.dumps([result, status]), flush=True)
    cause = "gpio" if key else "timer"
    verify(result, status, pin, state, cause)
    time.sleep(.6)
    again, final = exchange(port, "last")
    require(again == result, "result changed after wake")
    verify(again, final, pin, state, cause)
    if key:
        input("确认仍显示锁屏。再短按一次实体键，松开后按回车。")
        _, menu = exchange(port, "s")
        require(menu["page"] == "menu" and menu["locked"] == "0", "second press failed")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", required=True)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--last", action="store_true")
    mode.add_argument("--pin-only", action="store_true")
    mode.add_argument("--arm", type=Path)
    mode.add_argument("--read", type=Path)
    parser.add_argument("--key", choices=("UP", "DOWN", "OK"))
    parser.add_argument("--rounds", type=int, default=1)
    args = parser.parse_args()
    require(1 <= args.rounds <= 100, "rounds must be 1..100")
    require(not args.key or args.arm, "--key requires --arm")
    require(not (args.arm or args.read) or args.rounds == 1, "one offline trial at a time")
    import serial
    with serial.Serial(port=None, baudrate=115200, timeout=.25, write_timeout=1) as port:
        port.dtr = port.rts = False
        port.port = args.port
        port.open()
        port.reset_input_buffer()
        if args.last:
            print(json.dumps(exchange(port, "last")))
            return
        if args.read:
            read_trial(port, args.read)
            print("PASS offline")
            return
        for n in range(args.rounds):
            cycle(port, args.key, args.pin_only, args.arm)
            if args.arm:
                return
            print("PASS", "pin" if args.pin_only else "USB guard", n + 1, flush=True)


if __name__ == "__main__":
    main()
