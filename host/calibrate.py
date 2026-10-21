"""三点标定：输入毫米，输出固件 CAL 命令（0.1 mm）。"""

from __future__ import annotations

import argparse
import json
from pathlib import Path


def solve3(eqs: list[list[float]]) -> list[float]:
    a = [row[:] for row in eqs]
    for col in range(3):
        pivot = max(range(col, 3), key=lambda r: abs(a[r][col]))
        if abs(a[pivot][col]) < 1e-9:
            raise ValueError("这三个点不能算出平面变换，换一组不共线的点")
        a[col], a[pivot] = a[pivot], a[col]
        div = a[col][col]
        for j in range(col, 4):
            a[col][j] /= div
        for r in range(3):
            if r == col:
                continue
            factor = a[r][col]
            for j in range(col, 4):
                a[r][j] -= factor * a[col][j]
    return [a[0][3], a[1][3], a[2][3]]


def affine_mm(points: list[tuple[float, float, float, float]]) -> tuple[float, float, float, float, float, float]:
    """points: (px, py, x_mm, y_mm) -> 毫米系数。"""
    if len(points) != 3:
        raise ValueError("需要 3 个点")
    xeq = [[px, py, 1.0, xm] for px, py, xm, _ym in points]
    yeq = [[px, py, 1.0, ym] for px, py, _xm, ym in points]
    ax, bx, cx = solve3(xeq)
    ay, by, cy = solve3(yeq)
    return ax, bx, cx, ay, by, cy


def cal_command(points: list[tuple[float, float, float, float]],
                z_front_mm: float = 5.0, z_back_mm: float = 8.0, rz_deg: float = 0.0) -> str:
    ax, bx, cx, ay, by, cy = affine_mm(points)
    nums = [ax * 10, bx * 10, cx * 10, ay * 10, by * 10, cy * 10,
            z_front_mm * 10, z_back_mm * 10, rz_deg * 10]
    text = " ".join(f"{n:.6g}" for n in nums)
    return f"CAL {text}"


def write_calib(path: Path, points: list[tuple[float, float, float, float]],
                z_front_mm: float, z_back_mm: float, rz_deg: float) -> None:
    ax, bx, cx, ay, by, cy = affine_mm(points)
    data = {
        "ax": ax * 10,
        "bx": bx * 10,
        "cx": cx * 10,
        "ay": ay * 10,
        "by": by * 10,
        "cy": cy * 10,
        "z_front_mm10": z_front_mm * 10,
        "z_back_mm10": z_back_mm * 10,
        "rz_offset_deg10": rz_deg * 10,
        "flip_when_front": 1,
        "note": "系数直接产出 0.1 mm。1 像素的默认比例见 README。",
    }
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(data, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")


def main() -> None:
    parser = argparse.ArgumentParser(description="用三个像素-毫米点生成 CAL 命令")
    parser.add_argument("--point", action="append", required=True,
                        help="px,py,x_mm,y_mm ，需要三次")
    parser.add_argument("--z-front", type=float, default=5.0)
    parser.add_argument("--z-back", type=float, default=8.0)
    parser.add_argument("--rz", type=float, default=0.0)
    parser.add_argument("--out", type=Path, default=None)
    args = parser.parse_args()
    points = []
    for item in args.point:
        px, py, xm, ym = (float(v) for v in item.split(","))
        points.append((px, py, xm, ym))
    cmd = cal_command(points, args.z_front, args.z_back, args.rz)
    print(cmd)
    if args.out:
        write_calib(args.out, points, args.z_front, args.z_back, args.rz)
        print(f"已写入 {args.out}")


if __name__ == "__main__":
    main()
