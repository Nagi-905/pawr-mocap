"""event_*.bin を CSV に変換するスクリプト 

usage:
    python bin2csv.py INPUT.bin [-o OUT.csv] [--slot N]
    python bin2csv.py DIR       [-o OUT.csv]

1 行 = 1 サンプル。時刻は event_counter を基準に求める:
    t_us = event_counter * 10000 + sample_idx * 2000
"""

from __future__ import annotations

import argparse
import csv
import struct
import sys
from pathlib import Path

EVENT_SIZE = 396
HEADER_SIZE = 12
NODE_SIZE = 64
NODE_SLOT_MAX = 6
SAMPLES_PER_EVENT = 5

# LSM6DSV16X の感度 (データシートの typ 値)
GYRO_DPS_PER_LSB = 70.0 / 1000.0     # FS ±2000 dps -> 70 mdps/LSB
ACCEL_G_PER_LSB = 0.244 / 1000.0     # FS ±8 g      -> 0.244 mg/LSB

_HDR = struct.Struct("<HQH")
_SAMPLE = struct.Struct("<6h")


def rows(path: Path, only_slot: int | None):
    """1 ファイルを読み、受信済みサンプルを 1 行ずつ返す。"""
    data = path.read_bytes()
    if len(data) % EVENT_SIZE:
        print(f"warning: {path.name} is not a multiple of {EVENT_SIZE} B", file=sys.stderr)

    for i in range(len(data) // EVENT_SIZE):
        ev = data[i * EVENT_SIZE:(i + 1) * EVENT_SIZE]
        ec, ts_us, bitmap = _HDR.unpack_from(ev, 0)

        for slot in range(NODE_SLOT_MAX):
            if not (bitmap >> slot) & 1:
                continue          # そのイベントで応答がなかった slot
            if only_slot is not None and slot != only_slot:
                continue

            off = HEADER_SIZE + slot * NODE_SIZE
            node_id, flags = ev[off], ev[off + 1]
            for s in range(SAMPLES_PER_EVENT):
                gx, gy, gz, ax, ay, az = _SAMPLE.unpack_from(ev, off + 2 + s * 12)
                yield {
                    "t_us": ec * 10000 + s * 2000,
                    "event_counter": ec,
                    "sample_idx": s,
                    "slot": slot,
                    "node_id": node_id,
                    "flags": flags,
                    "gx_dps": round(gx * GYRO_DPS_PER_LSB, 4),
                    "gy_dps": round(gy * GYRO_DPS_PER_LSB, 4),
                    "gz_dps": round(gz * GYRO_DPS_PER_LSB, 4),
                    "ax_g": round(ax * ACCEL_G_PER_LSB, 5),
                    "ay_g": round(ay * ACCEL_G_PER_LSB, 5),
                    "az_g": round(az * ACCEL_G_PER_LSB, 5),
                }


def main() -> None:
    p = argparse.ArgumentParser(description=__doc__,
                                formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("input", type=Path, help="event_*.bin かディレクトリ")
    p.add_argument("-o", "--out", type=Path, default=None, help="出力 CSV (既定: 入力名.csv)")
    p.add_argument("--slot", type=int, default=None, help="この slot だけ出力")
    p.add_argument("--per-slot", action="store_true",
                   help="slot ごとに別ファイルへ分けて出力 (入力名_slotN.csv)")
    a = p.parse_args()

    files = sorted(a.input.glob("event_*.bin")) if a.input.is_dir() else [a.input]
    if not files:
        p.error(f"no event_*.bin under {a.input}")

    base = a.out or files[0].with_suffix(".csv")
    fields = ["t_us", "event_counter", "sample_idx", "slot", "node_id", "flags",
              "gx_dps", "gy_dps", "gz_dps", "ax_g", "ay_g", "az_g"]

    # slot ごとに書き出し先を切り替える (--per-slot 時のみ複数)
    writers: dict[int | None, tuple] = {}

    def writer_for(slot: int):
        key = slot if a.per_slot else None
        if key not in writers:
            path = (base.with_name(f"{base.stem}_slot{slot}{base.suffix}")
                    if a.per_slot else base)
            fp = path.open("w", newline="")
            w = csv.DictWriter(fp, fieldnames=fields)
            w.writeheader()
            writers[key] = (fp, w, path, 0)
        return key

    for f in files:
        for r in rows(f, a.slot):
            key = writer_for(r["slot"])
            fp, w, path, n = writers[key]
            w.writerow(r)
            writers[key] = (fp, w, path, n + 1)

    if not writers:
        print("no samples found", file=sys.stderr)
        return

    for fp, _, path, n in writers.values():
        fp.close()
        print(f"{path}  ({n:,} rows)")


if __name__ == "__main__":
    main()
