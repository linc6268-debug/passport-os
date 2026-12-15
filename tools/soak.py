#!/usr/bin/env python3
"""tools/soak.py —— 长时间运行采样（稳定性测试）。

每 60 s 采一次 STATUS，每 10 次采样做一轮"锁屏→解锁"保持交互活跃；
结果写到 CSV，便于判断 free / largest 是否持续下降，以及是否发生异常。

用法：
  python tools/soak.py --port COMx --minutes 45 --csv docs/phase2/soak.csv
"""

import argparse
import csv
import pathlib
import sys
import time

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
from shoot import Device      # noqa: E402


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", required=True)
    ap.add_argument("--minutes", type=int, default=45)
    ap.add_argument("--interval", type=int, default=60)
    ap.add_argument("--csv", default="docs/phase2/soak.csv")
    args = ap.parse_args()

    out = pathlib.Path(args.csv)
    out.parent.mkdir(parents=True, exist_ok=True)

    dev = Device(args.port)
    t0 = time.time()
    deadline = t0 + args.minutes * 60
    rows = 0

    with open(out, "w", newline="", encoding="utf-8") as fh:
        writer = csv.writer(fh)
        writer.writerow(["elapsed_s", "free", "largest", "epoch", "page", "locked",
                         "power", "in_drop", "nvs_w"])

        try:
            while time.time() < deadline:
                if rows and rows % 10 == 0:
                    dev.key("U")          # 锁屏
                    time.sleep(1)
                    dev.key("o")          # 解锁
                f = dev.cmd("s")
                elapsed = int(time.time() - t0)
                writer.writerow([elapsed, f["free"], f["largest"], f["epoch"],
                                 f["page"], f["locked"], f["power"],
                                 f["in_drop"], f["nvs_w"]])
                fh.flush()
                print("%5ds free=%s largest=%s page=%s locked=%s power=%s"
                      % (elapsed, f["free"], f["largest"], f["page"], f["locked"], f["power"]))
                rows += 1
                time.sleep(max(1, args.interval - (time.time() - t0) % args.interval))
        finally:
            dev.close()

    print("采样 %d 次 -> %s" % (rows, out))


if __name__ == "__main__":
    main()
