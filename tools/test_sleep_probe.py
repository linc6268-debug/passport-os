"""Synthetic protocol tests. No serial port or hardware required."""
import unittest
from unittest.mock import patch
from contextlib import redirect_stdout
from io import StringIO

import json
from sleep_probe import fields, verify, cycle, read_trial, lines

BASE = fields("STATUS page=lock locked=1 power=2 frozen=1 epoch=1800000000 "
              "ui_tick=9 stdby=1 in_drop=0 cfg_bright=80 auto_off=30 tz=480")
PIN = fields("PROBE offline=1 boot=feed1234 seq=1 mode=pin stage=restored err=0 cleanup=0 "
             "resume=0 mv=2970 level=1 after=2920 cause=none us=0 wall=0 ready=1 armed=1")
NAP = dict(PIN, seq="2", mode="nap", armed="0", cause="timer", us="2000100", wall="2")
AWAKE = dict(BASE, power="0", frozen="0")
GPIO = dict(NAP, cause="gpio", us="450000", wall="1", after="595")


def record(tag, row):
    return (tag + " " + " ".join(f"{k}={v}" for k, v in row.items()) + "\n").encode()


class Port:
    def __init__(self, replies):
        self.replies = iter(replies)
        self.commands = []

    def write(self, data):
        self.commands.append(data)
        probe, state = next(self.replies)
        self.lines = iter([b"other log\r\n"] +
                          ([record("PROBE", probe)] if probe else []) +
                          [record("STATUS", state)])

    def readline(self):
        return next(self.lines)


class ProbeTests(unittest.TestCase):
    def test_split_line(self):
        port = Port([])
        port.lines = iter([b"STATUS pag", b"", b"e=lock\r", b"\n"])
        self.assertEqual(next(lines(port, 1)), "STATUS page=lock")

    def test_timer(self):
        verify(NAP, BASE, PIN, BASE, "timer")

    def test_gpio(self):
        verify(GPIO, AWAKE, PIN, BASE, "gpio")

    def test_clock_unset(self):
        verify(dict(NAP, wall="0"), BASE, PIN, dict(BASE, epoch="-1"), "timer")

    def test_reject_probe_faults(self):
        for key, value in dict(boot="dead", seq="1", mode="pin", stage="adc", err="1",
                               cleanup="1", resume="1", mv="1899", level="0", after="-1",
                               cause="gpio", us="8000", wall="0", ready="0", armed="1").items():
            with self.subTest(key=key), self.assertRaises(ValueError):
                verify(dict(NAP, **{key: value}), BASE, PIN, BASE, "timer")

    def test_reject_state_faults(self):
        for key, value in dict(page="menu", locked="0", frozen="0", power="0",
                               ui_tick="10", stdby="2", epoch="10", in_drop="1",
                               cfg_bright="70", tz="0", auto_off="60").items():
            with self.subTest(key=key), self.assertRaises(ValueError):
                verify(NAP, dict(BASE, **{key: value}), PIN, BASE, "timer")

    def test_no_unlock(self):
        with self.assertRaises(ValueError):
            verify(GPIO, dict(AWAKE, locked="0"), PIN, BASE, "gpio")

    def test_duplicate(self):
        with self.assertRaises(ValueError):
            fields("PROBE seq=2 seq=2")

    @patch("sleep_probe.time.sleep")
    def test_cycle(self, _):
        port = Port([(dict(PIN, seq="0"), AWAKE), (None, BASE), (PIN, BASE),
                     (dict(NAP, stage="usb", us="0", cause="none"), BASE)])
        with redirect_stdout(StringIO()):
            cycle(port)
        self.assertGreaterEqual(_.call_args_list[1].args[0], .25)
        self.assertEqual(port.commands, [b"last\n", b"z\n", b"pin\n", b"nap\n"])

    @patch("sleep_probe.time.sleep")
    def test_never_replay(self, _):
        port = Port([(dict(PIN, seq="0"), BASE), (PIN, BASE), (None, BASE)])
        with self.assertRaises(ValueError), redirect_stdout(StringIO()):
            cycle(port)
        self.assertEqual(port.commands.count(b"nap\n"), 1)

    @patch("sleep_probe.time.sleep")
    def test_failed_pin_stops(self, _):
        port = Port([(dict(PIN, seq="0"), BASE), (dict(PIN, armed="0"), BASE)])
        with self.assertRaises(ValueError), redirect_stdout(StringIO()):
            cycle(port)
        self.assertNotIn(b"nap\n", port.commands)

    @patch("builtins.input", return_value="")
    @patch("sleep_probe.time.sleep")
    def test_physical_sequence(self, *_):
        menu = dict(AWAKE, page="menu", locked="0")
        port = Port([(GPIO, AWAKE),
                     (GPIO, AWAKE), (None, menu)])
        with redirect_stdout(StringIO()):
            with patch("pathlib.Path.read_text", return_value=json.dumps([PIN, BASE, "UP"])):
                read_trial(port, "test")
        self.assertEqual(port.commands, [b"last\n", b"last\n", b"s\n"])

    @patch("sleep_probe.time.sleep")
    def test_delayed_unlock(self, _):
        port = Port([(NAP, BASE),
                     (NAP, dict(BASE, locked="0"))])
        with self.assertRaises(ValueError), redirect_stdout(StringIO()):
            with patch("pathlib.Path.read_text", return_value=json.dumps([PIN, BASE, None])):
                read_trial(port, "test")

    def test_old_firmware(self):
        port = Port([(dict(PIN, offline="0"), BASE)])
        with self.assertRaises(ValueError):
            cycle(port)
        self.assertEqual(port.commands, [b"last\n"])

    @patch("sleep_probe.time.sleep")
    def test_connected_sleep_rejected(self, _):
        port = Port([(dict(PIN, seq="0"), BASE), (PIN, BASE), (NAP, BASE)])
        with self.assertRaises(ValueError), redirect_stdout(StringIO()):
            cycle(port)

    def test_never_setting(self):
        port = Port([(PIN, dict(BASE, auto_off="0"))])
        with self.assertRaises(ValueError):
            cycle(port)
        self.assertEqual(port.commands, [b"last\n"])


if __name__ == "__main__":
    unittest.main()
