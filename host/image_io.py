"""灰度图读写。PGM 不依赖第三方库。"""

from __future__ import annotations

from pathlib import Path


def save_pgm(path: Path, w: int, h: int, gray: bytes) -> None:
    if len(gray) != w * h:
        raise ValueError("gray size")
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("wb") as f:
        f.write(f"P5\n{w} {h}\n255\n".encode("ascii"))
        f.write(gray)


def _load_pgm(data: bytes) -> tuple[int, int, bytearray]:
    if not data.startswith(b"P5"):
        raise ValueError("不是 P5 PGM")
    i = 2
    tokens: list[bytes] = []
    while len(tokens) < 3:
        while i < len(data) and data[i] in b" \t\r\n":
            i += 1
        if i >= len(data):
            raise ValueError("PGM 头不完整")
        if data[i] == ord("#"):
            while i < len(data) and data[i] != ord("\n"):
                i += 1
            continue
        j = i
        while j < len(data) and data[j] not in b" \t\r\n":
            j += 1
        tokens.append(data[i:j])
        i = j
    if i >= len(data) or data[i] not in b" \t\r\n":
        raise ValueError("PGM 缺少分隔")
    i += 1
    w, h, mx = int(tokens[0]), int(tokens[1]), int(tokens[2])
    if w <= 0 or h <= 0 or mx != 255:
        raise ValueError("PGM 尺寸或灰阶不对")
    raw = data[i : i + w * h]
    if len(raw) != w * h:
        raise ValueError("PGM 像素不够")
    return w, h, bytearray(raw)


def _load_pillow(path: Path) -> tuple[int, int, bytearray]:
    from PIL import Image

    im = Image.open(path).convert("RGB")
    w, h = im.size
    px = im.tobytes()
    gray = bytearray(w * h)
    for i in range(w * h):
        r = px[i * 3]
        g = px[i * 3 + 1]
        b = px[i * 3 + 2]
        gray[i] = (r * 76 + g * 150 + b * 30) >> 8
    return w, h, gray


def load_gray(path: str | Path) -> tuple[int, int, bytearray]:
    path = Path(path)
    suffix = path.suffix.lower()
    if suffix == ".pgm":
        return _load_pgm(path.read_bytes())
    if suffix in {".png", ".jpg", ".jpeg", ".bmp"}:
        return _load_pillow(path)
    raise ValueError(f"不认识的图片格式: {path.name}")
