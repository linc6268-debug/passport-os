"""Exercise the on-board decoder via USB. No CPU sleep, no config writes."""
import argparse
import json
import re
import time

from sleep_probe import fields, require, exchange, check_status, lines


def issue(port, command):
    port.write((command + "\n").encode("ascii"))
    events = []
    sim = None
    for line in lines(port, 4):
        m = re.search(r"key=(\S+) ev=(\S+) seq=(\d+) dropped=(\d+)", line)
        if m:
            events.append(m.groups())
        if line.startswith("SIM "):
            sim = fields(line)
        if line.startswith("STATUS "):
            state = fields(line)
            print(json.dumps([command, sim, events, state], ensure_ascii=False), flush=True)
            return sim, events, state
    raise TimeoutError(command)


def inject(port, command, baseline):
    key = command[-1]
    tail = command.startswith("end-")
    label, mv = {"u": ("上", 0), "d": ("下", 300), "o": ("确定", 595)}[key.lower()]
    sim, events, state = issue(port, command)
    require(sim and sim["err"] == "0" and sim["ready"] == "1", "injection failed")
    require(sim["key"] == key and int(sim["mv"]) == mv and int(sim["tail"]) == tail,
            "wrong input")
    require(int(sim["ms"]) == (720 if key.isupper() else 120), "duration")
    require(int(sim["samples"]) >= (100 if key.isupper() else 15), "insufficient samples")
    expected = [] if tail else [(label, "按下"), (label, "长按" if key.isupper() else "单击")]
    require([ev[:2] for ev in events] == expected, "unexpected events")
    for field in ("in_drop", "cfg_bright", "auto_off", "tz", "nvs_w"):
        require(state[field] == baseline[field], field + " changed")
    return state


def run(port, rounds):
    initial, state = exchange(port, "last")
    require(initial.get("offline") == "1" and int(state["auto_off"]) > 0, "check firmware")
    require(state["page"] in ("menu", "lock"), "start from menu or lock")
    for _ in range(rounds):
        for mode in ("sim-", "end-"):
            for key in "uUdDoO":
                _, standby = exchange(port, "z")
                check_status(standby, "none")
                time.sleep(.35)
                check_status(inject(port, mode + key, state), "gpio")
                check_status(inject(port, "sim-" + key.upper(), state), "gpio")
                menu = inject(port, "sim-" + key.lower(), state)
                require(menu["page"] == "menu" and menu["locked"] == "0" and
                        menu["depth"] == "1", "second short press failed")
                current, _ = exchange(port, "last")
                require(current["boot"] == initial["boot"], "restart")
                print("PASS", mode + key, flush=True)


if __name__ == "__main__":
    import serial
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", required=True)
    parser.add_argument("--rounds", type=int, default=1, choices=range(1, 11))
    args = parser.parse_args()
    with serial.Serial(port=None, baudrate=115200, timeout=.25, write_timeout=1) as port:
        port.dtr = port.rts = False
        port.port = args.port
        port.open()
        port.reset_input_buffer()
        run(port, args.rounds)
