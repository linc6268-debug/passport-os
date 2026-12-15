#!/usr/bin/env python3
"""tools/capture_screen.py —— 从设备抓取真实屏幕帧并保存为 PNG。

数据来自设备的 LVGL flush 回调（BSP 的 bsp_display_capture 钩子），
由调试固件按 40 行一带、逐带重绘后经 USB Serial/JTAG 发出。因此：

  · 抓的是**实际送进 ST7789 的像素**（圆角遮蔽已在钩子里应用），
  · 不是 LVGL 对象截图，也不是主机模拟器截图，
  · 不需要设备端 153,600 B 的整屏缓冲（本机最大连续块只有约 112 KB）。

协议（全部小端）：
  BEGIN  'PCF1' 01 idx(label_len) width(hi) | height_lo height_hi band_rows 00 | label
  AREA   'PCF1' 02 x(u16) y(u16) w(u16) h(u16) len(u32) crc32(u32) | payload
  END    'PCF1' 03 idx(u8) areas(u16) dropped(u16)

用法：
  python tools/capture_screen.py --port COMx --out docs/phase2/screenshots --count 1
  或由 tools/run_tests.py 作为库调用（capture_one）。
"""

import argparse
import struct
import zlib
import sys
import time

MAGIC = b"PCF1"
T_BEGIN, T_AREA, T_END = 1, 2, 3
HEADER_LEN = 5          # magic(4) + type(1)


class FrameError(Exception):
    pass


def _read_exact(ser, n, deadline):
    buf = b""
    while len(buf) < n:
        if time.time() > deadline:
            raise FrameError("等待数据超时（已收 %d/%d 字节）" % (len(buf), n))
        chunk = ser.read(n - len(buf))
        if chunk:
            buf += chunk
    return buf


def _take(ser, rest, n, deadline):
    """从 rest 里取 n 字节，不够就继续读。返回 (data, 新的 rest)。"""
    if len(rest) >= n:
        return rest[:n], rest[n:]
    more = _read_exact(ser, n - len(rest), deadline)
    return rest + more, b""


def _sync_magic(ser, rest, deadline):
    """跳过日志文本，返回 magic 之后的字节。"""
    while True:
        idx = rest.find(MAGIC)
        if idx >= 0:
            return rest[idx + len(MAGIC):]
        keep = rest[-(len(MAGIC) - 1):] if len(rest) >= len(MAGIC) - 1 else rest
        if time.time() > deadline:
            raise FrameError("没等到帧起始标记（设备在抓帧吗？）")
        more = ser.read(256)
        rest = keep + (more or b"")
        if not more:
            time.sleep(0.01)


class Frame:
    def __init__(self, index, label, w, h):
        self.index = index
        self.label = label
        self.w = w
        self.h = h
        self.canvas = bytearray(w * h * 2)
        self.covered = bytearray(w * h)
        self.areas = 0
        self.dropped = 0


def receive_frame(ser, deadline):
    """读取一帧，返回 Frame。协议见文件头注释。"""
    rest = _sync_magic(ser, b"", deadline)

    head, rest = _take(ser, rest, 1, deadline)
    if head[0] != T_BEGIN:
        raise FrameError("期望 BEGIN（type=%d）" % head[0])

    body, rest = _take(ser, rest, 7, deadline)     # idx len w(2) h(2) band
    idx, label_len, w, h, _band = struct.unpack("<BBHHB", body)
    label_bytes, rest = _take(ser, rest, label_len, deadline)
    label = label_bytes.decode("utf-8", "replace")

    frame = Frame(idx, label, w, h)

    while True:
        rest = _sync_magic(ser, rest, deadline)
        t, rest = _take(ser, rest, 1, deadline)

        if t[0] == T_END:
            body, rest = _take(ser, rest, 5, deadline)
            end_idx, n_areas, dropped = struct.unpack("<BHH", body)
            if end_idx != idx:
                raise FrameError("END 序号 %d 与 BEGIN 的 %d 不一致" % (end_idx, idx))
            frame.areas = n_areas
            frame.dropped = dropped
            return frame

        if t[0] != T_AREA:
            raise FrameError("未知包类型 %d" % t[0])

        body, rest = _take(ser, rest, 16, deadline)
        x, y, aw, ah, nbytes, crc = struct.unpack("<HHHHII", body)
        payload, rest = _take(ser, rest, nbytes, deadline)

        if zlib.crc32(payload) & 0xFFFFFFFF != crc:
            raise FrameError("块 CRC 失败 @(%d,%d)" % (x, y))
        if x + aw > w or y + ah > h:
            raise FrameError("块越界 @(%d,%d,%d,%d)" % (x, y, aw, ah))
        if len(payload) < aw * ah * 2:
            raise FrameError("块数据不足 @(%d,%d)" % (x, y))

        for row in range(ah):
            src = row * aw * 2
            dst = ((y + row) * w + x) * 2
            frame.canvas[dst:dst + aw * 2] = payload[src:src + aw * 2]
            for col in range(aw):
                frame.covered[(y + row) * w + x + col] = 1





def rgb565_to_rgb888(canvas):
    """小端 RGB565 → RGB888。5/6/5 位扩到 8 位（高位复制补低位）。"""
    out = bytearray(len(canvas) // 2 * 3)
    for i in range(0, len(canvas), 2):
        v = canvas[i] | (canvas[i + 1] << 8)
        r = (v >> 11) & 0x1F
        g = (v >> 5) & 0x3F
        b = v & 0x1F
        o = (i // 2) * 3
        out[o] = (r << 3) | (r >> 2)
        out[o + 1] = (g << 2) | (g >> 4)
        out[o + 2] = (b << 3) | (b >> 2)
    return bytes(out)


def write_png(path, w, h, rgb):
    """纯 Python PNG 编码（不依赖 Pillow）。filter 0，zlib 压缩。"""
    def chunk(tag, data):
        return (struct.pack(">I", len(data)) + tag + data +
                struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF))

    rows = b"".join(b"\x00" + rgb[y * w * 3:(y + 1) * w * 3] for y in range(h))
    ihdr = struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)
    png = (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) +
           chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b""))
    with open(path, "wb") as f:
        f.write(png)
    return path


def frame_to_png(canvas, w, h, path):
    write_png(path, w, h, rgb565_to_rgb888(canvas))
    return path


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", required=True)
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--out", default="docs/phase2/screenshots")
    ap.add_argument("--count", type=int, default=1)
    ap.add_argument("--timeout", type=float, default=40.0)
    args = ap.parse_args()

    import pathlib
    import serial

    out_dir = pathlib.Path(args.out)
    out_dir.mkdir(parents=True, exist_ok=True)

    ser = serial.Serial(args.port, args.baud, timeout=0.2)
    try:
        for _ in range(args.count):
            ser.write(b"c\n")               # 让设备抓一帧
            ser.flush()
            deadline = time.time() + args.timeout
            frame = receive_frame(ser, deadline)
            missing = frame.w * frame.h - sum(frame.covered)
            path = out_dir / ("%02d_%s.png" % (frame.index, frame.label))
            frame_to_png(frame.canvas, frame.w, frame.h, path)
            print("帧 %02d %-10s %dx%d 块=%d 丢弃=%d 未覆盖=%d -> %s"
                  % (frame.index, frame.label, frame.w, frame.h, frame.areas,
                     frame.dropped, missing, path))
            # 丢弃的块通常是同一带被重复渲染（先覆盖过了），只要像素全覆盖就算完整。
            if missing:
                raise SystemExit("帧不完整：%d 像素未覆盖" % missing)
    finally:
        ser.close()


if __name__ == "__main__":
    main()
