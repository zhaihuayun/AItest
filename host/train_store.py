"""把一张彩色训练图和三个眉点写成样本。"""

from __future__ import annotations

import json
from datetime import datetime
from pathlib import Path

from PIL import Image

POINTS = ("head", "arch", "tail")
POINT_NAMES = {"head": "眉头", "arch": "眉峰", "tail": "眉尾"}


def train_dirs(root: Path) -> tuple[Path, Path]:
    images = root / "dataset" / "train" / "images"
    labels = root / "dataset" / "train" / "labels"
    images.mkdir(parents=True, exist_ok=True)
    labels.mkdir(parents=True, exist_ok=True)
    return images, labels


def check_points(w: int, h: int, points: dict) -> None:
    for name in POINTS:
        pt = points.get(name)
        if not pt or len(pt) != 2:
            raise ValueError(f"还没标{POINT_NAMES[name]}")
        x, y = int(pt[0]), int(pt[1])
        if x < 0 or y < 0 or x >= w or y >= h:
            raise ValueError(f"{POINT_NAMES[name]}超出画面")


def save_training_sample(root: Path, rgb: bytes, w: int, h: int, side: str,
                         points: dict, source: str) -> tuple[Path, Path]:
    if side not in {"front", "back"}:
        raise ValueError("正反面必须是 front 或 back")
    if len(rgb) != w * h * 3:
        raise ValueError("彩色图像长度不对")
    check_points(w, h, points)
    images, labels = train_dirs(root)
    tag = "F" if side == "front" else "B"
    stamp = datetime.now().strftime("%Y%m%d_%H%M%S")
    stem = f"brow_{stamp}_{tag}"
    seq = 1
    while (images / f"{stem}.png").exists():
        stem = f"brow_{stamp}_{tag}_{seq}"
        seq += 1
    image_path = images / f"{stem}.png"
    label_path = labels / f"{stem}.json"
    Image.frombytes("RGB", (w, h), rgb).save(image_path)
    doc = {
        "image": image_path.name,
        "width": w,
        "height": h,
        "side": side,
        "points": {name: [int(points[name][0]), int(points[name][1])] for name in POINTS},
        "source": source,
    }
    label_path.write_text(json.dumps(doc, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    return image_path, label_path
