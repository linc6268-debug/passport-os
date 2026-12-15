"""Validate the two P3.2 build outputs offline with the active ESP-IDF Python."""
import hashlib
import json
from pathlib import Path
import re
import struct
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
FILES = {"0x0": "bootloader/bootloader.bin",
         "0x8000": "partition_table/partition-table.bin",
         "0x10000": "PassportOS.bin"}
PROBE_SYMBOLS = ("dbg_console_init", "dbg_sleep_command", "svc_power_probe_wake",
                 "bsp_button_probe_begin", "bsp_button_probe_end", "bsp_button_probe_ready",
                 "esp_light_sleep_start")


def require(condition, message):
    if not condition:
        raise ValueError(message)


def image(path, limit):
    data = path.read_bytes()
    require(32 < len(data) <= limit, f"{path} invalid size")
    require(data[0] == 0xE9 and data[12:14] == b"\x05\0", f"{path} expected ESP32-C3")
    require(hashlib.sha256(data[:-32]).digest() == data[-32:], f"{path} bad digest")
    info = subprocess.check_output([sys.executable, "-m", "esptool", "--chip", "esp32c3",
                                    "image_info", str(path)], text=True)
    for label in ("Checksum", "Validation Hash"):
        require(re.search(rf"^{label}: .*\(valid\)", info, re.M), f"{path} {label}")
    print(path.name, len(data), hashlib.sha256(data).hexdigest())
    return data


def check(probe):
    directory = ROOT / ("build-p32-dbg" if probe else "build-p32")
    print(directory.name)
    cache = (directory / "CMakeCache.txt").read_text(encoding="utf8")
    args = json.loads((directory / "flasher_args.json").read_text(encoding="utf8"))
    project = json.loads((directory / "project_description.json").read_text(encoding="utf8"))
    require(project["project_name"] == "PassportOS", "wrong project")
    require(args["extra_esptool_args"]["chip"] == "esp32c3", "wrong chip")
    require(args["flash_settings"] == dict(flash_mode="dio", flash_size="8MB", flash_freq="80m"),
            "unexpected flash configuration")
    require(args["flash_files"] == FILES, "unexpected segment or offset")
    for option in ("PASSPORT_DEBUG_TOOLS", "PASSPORT_SLEEP_PROBE"):
        require(option + ":BOOL=" + ("ON" if probe else "OFF") in cache.splitlines(), option)
    nm = re.search(r"^CMAKE_NM:FILEPATH=(.+)$", cache, re.M).group(1)
    symbols = subprocess.check_output([nm, str(directory / "PassportOS.elf")], text=True)
    for name in PROBE_SYMBOLS:
        require(bool(re.search(" " + name + "$", symbols, re.M)) == probe, name)

    table = (directory / FILES["0x8000"]).read_bytes()
    for index, (name, kind, sub, start, size) in enumerate([
        (b"nvs", 1, 2, 0x9000, 0x6000), (b"phy_init", 1, 1, 0xf000, 0x1000),
        (b"factory", 0, 0, 0x10000, 0x7f0000)
    ]):
        entry = struct.unpack_from("<HBBII16sI", table, 32 * index)
        require(entry == (0x50aa, kind, sub, start, size, name.ljust(16, b"\0"), 0),
                f"unexpected partition: {name}")
    require(table[96:112] == b"\xeb\xeb" + b"\xff" * 14 and
            table[112:128] == hashlib.md5(table[:96]).digest(), "partition checksum")
    image(directory / FILES["0x0"], 0x8000)
    app = image(directory / FILES["0x10000"], 0x7f0000)
    for marker in (b"P3.2-test", b"PROBE offline=1 window=120 boot="):
        require((marker in app) == probe, f"wrong build marker: {marker}")
    elf = (directory / "PassportOS.elf").read_bytes()
    # First segment data starts at 32, esp_app_desc_t.app_elf_sha256 at +144.
    require(hashlib.sha256(elf).digest() == app[176:208], "ELF and app do not match")
    return table


if __name__ == "__main__":
    require(check(False) == check(True), "partition tables differ")
    print("PASS: both variants, no device access")
