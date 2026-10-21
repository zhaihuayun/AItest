"""生成正面、反面、空皮带、圆斑和带灰尘的测试图。"""

from __future__ import annotations

import math
from pathlib import Path

from image_io import save_pgm

W = 320
H = 240


def _blank() -> bytearray:
    return bytearray([210]) * (W * H)


def _paint_brow(buf: bytearray, textured: bool) -> None:
    x0, x1 = 80, 240
    for x in range(x0, x1 + 1):
        t = (x - x0) / (x1 - x0)
        y = 120 - 28 * math.sin(math.pi * t)
        rad = 8 * (1 - t) + 2 * t
        r = int(math.ceil(rad))
        yi = int(round(y))
        for yy in range(yi - r - 1, yi + r + 2):
            for xx in range(x - r - 1, x + r + 2):
                if xx < 0 or yy < 0 or xx >= W or yy >= H:
                    continue
                if (xx - x) ** 2 + (yy - yi) ** 2 <= rad * rad:
                    if textured:
                        buf[yy * W + xx] = 15 if (xx // 3) % 2 == 0 else 90
                    else:
                        buf[yy * W + xx] = 35


def _paint_disk(buf: bytearray, cx: int, cy: int, radius: int, value: int) -> None:
    r2 = radius * radius
    for y in range(cy - radius, cy + radius + 1):
        for x in range(cx - radius, cx + radius + 1):
            if x < 0 or y < 0 or x >= W or y >= H:
                continue
            if (x - cx) ** 2 + (y - cy) ** 2 <= r2:
                buf[y * W + x] = value


def build_images() -> dict[str, bytearray]:
    front = _blank()
    _paint_brow(front, True)
    back = _blank()
    _paint_brow(back, False)
    blank = _blank()
    round_blob = _blank()
    _paint_disk(round_blob, 160, 120, 28, 30)
    dust = bytearray(front)
    for y in range(8, 38):
        for x in range(8, 38):
            dust[y * W + x] = 40
    return {
        "front": front,
        "back": back,
        "blank": blank,
        "round": round_blob,
        "dust": dust,
    }


def generate(root: Path) -> dict[str, bytearray]:
    images = build_images()
    img_dir = root / "dataset" / "images"
    raw_dir = root / "firmware" / "sim" / "samples"
    img_dir.mkdir(parents=True, exist_ok=True)
    raw_dir.mkdir(parents=True, exist_ok=True)
    (root / "dataset" / "labels").mkdir(parents=True, exist_ok=True)
    for name, gray in images.items():
        save_pgm(img_dir / f"{name}.pgm", W, H, gray)
        (raw_dir / f"{name}.raw").write_bytes(gray)
    return images


if __name__ == "__main__":
    root = Path(__file__).resolve().parents[1]
    generate(root)
    print(f"已写入 {root / 'dataset' / 'images'}")
