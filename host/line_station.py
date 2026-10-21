"""电脑侧流水线：读图、检测、输出 $BROW。需要时把同一行发给机械手串口。"""

from __future__ import annotations

import argparse
import json
import sys
import time
from pathlib import Path

from brow_detect import apply_calib, default_calib, detect_gray
from brow_protocol import format_brow
from image_io import load_gray

ROOT = Path(__file__).resolve().parents[1]


def load_calib(path: Path | None) -> dict:
    calib = default_calib()
    if path is None:
        path = ROOT / "calib" / "default_calib.json"
    if path.is_file():
        data = json.loads(path.read_text(encoding="utf-8"))
        for key in ("ax", "bx", "cx", "ay", "by", "cy",
                    "z_front_mm10", "z_back_mm10", "rz_offset_deg10", "flip_when_front"):
            if key in data:
                calib[key] = data[key]
    return calib


def measure(path: Path, calib: dict, seq: int) -> tuple[str, dict]:
    w, h, gray = load_gray(path)
    pose, _stats = detect_gray(gray, w, h)
    pose = apply_calib(pose, calib)
    return format_brow(seq, pose, w, h), pose


def _summary(pose: dict) -> str:
    if not pose["found"]:
        return "没有可靠眉片，机械手保持不动"
    side = "正面" if pose["side"] == "F" else "反面"
    flip = "需要翻面" if pose["flip"] else "不用翻面"
    return (
        f"{side} 中心像素({pose['cx']},{pose['cy']}) "
        f"机械手 x={pose['x10'] / 10:.1f}mm y={pose['y10'] / 10:.1f}mm "
        f"z={pose['z10'] / 10:.1f}mm 转角={pose['rz10'] / 10:.1f}度 {flip}"
    )


def _emit(line: str, pose: dict, ser) -> None:
    sys.stdout.write(line)
    sys.stdout.flush()
    print(_summary(pose), file=sys.stderr)
    if ser is not None:
        ser.write(line.encode("ascii"))


def main() -> int:
    parser = argparse.ArgumentParser(description="眉片坐标检测并输出机械手报文")
    parser.add_argument("--image", type=Path)
    parser.add_argument("--watch", type=Path)
    parser.add_argument("--serial")
    parser.add_argument("--baud", type=int, default=115200)
    parser.add_argument("--calib", type=Path)
    args = parser.parse_args()
    if (args.image is None) == (args.watch is None):
        parser.error("指定 --image 或 --watch 其中一个")
    calib = load_calib(args.calib)
    ser = None
    if args.serial:
        import serial
        ser = serial.Serial(args.serial, args.baud, timeout=1)
    seq = 1
    try:
        if args.image:
            line, pose = measure(args.image, calib, seq)
            _emit(line, pose, ser)
            return 0 if pose["found"] else 3
        seen: dict[str, float] = {}
        print(f"监视 {args.watch}", file=sys.stderr)
        while True:
            for path in sorted(args.watch.glob("*")):
                if path.suffix.lower() not in {".pgm", ".png", ".jpg", ".jpeg", ".bmp"}:
                    continue
                mtime = path.stat().st_mtime
                if seen.get(path.name) == mtime:
                    continue
                seen[path.name] = mtime
                line, pose = measure(path, calib, seq)
                seq += 1
                _emit(line, pose, ser)
            time.sleep(0.5)
    finally:
        if ser is not None:
            ser.close()


if __name__ == "__main__":
    sys.exit(main())
