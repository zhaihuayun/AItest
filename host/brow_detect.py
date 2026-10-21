"""
与 firmware/App/Src/brow_detect.c 同一套规则。
默认参数必须和 brow_detect_cfg_default 保持一致。
"""

from __future__ import annotations

import math


def lround(value: float) -> int:
    if value >= 0:
        return int(math.floor(value + 0.5))
    return int(math.ceil(value - 0.5))


def default_cfg() -> dict:
    return {
        "thresh": 100,
        "polar": "dark",
        "min_area": 80,
        "min_elong": 2.0,
        "front_tex_min": 8.0,
        "min_conf": 35,
    }


def default_calib() -> dict:
    return {
        "ax": 2.5,
        "bx": 0.0,
        "cx": 0.0,
        "ay": 0.0,
        "by": 2.5,
        "cy": 0.0,
        "z_front_mm10": 50.0,
        "z_back_mm10": 80.0,
        "rz_offset_deg10": 0.0,
        "flip_when_front": 1,
    }


def _is_fg(g: int, cfg: dict) -> bool:
    if cfg["polar"] == "light":
        return g > cfg["thresh"]
    return g < cfg["thresh"]


def _largest_blob(gray: bytearray, w: int, h: int, cfg: dict) -> tuple[list[int], int, int]:
    label = [0] * (w * h)
    best_id = 0
    best_n = 0
    next_id = 1
    for i, g in enumerate(gray):
        if label[i] or not _is_fg(g, cfg):
            continue
        q = [i]
        label[i] = next_id
        qh = 0
        while qh < len(q):
            p = q[qh]
            qh += 1
            x = p % w
            y = p // w
            for nx, ny in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)):
                if nx < 0 or ny < 0 or nx >= w or ny >= h:
                    continue
                ni = ny * w + nx
                if label[ni] or not _is_fg(gray[ni], cfg):
                    continue
                label[ni] = next_id
                q.append(ni)
        count = len(q)
        if count > best_n:
            best_n = count
            best_id = next_id
        if next_id == 65535:
            break
        next_id += 1
    return label, best_id, best_n


def _empty(reason: int, area: int = 0, elong: float = 0.0, tex: float = 0.0) -> tuple[dict, dict]:
    pose = {
        "found": 0,
        "side": "N",
        "conf": 0,
        "cx": 0,
        "cy": 0,
        "ang10": 0,
        "hx": 0,
        "hy": 0,
        "ax": 0,
        "ay": 0,
        "tx": 0,
        "ty": 0,
        "x10": 0,
        "y10": 0,
        "z10": 0,
        "rz10": 0,
        "flip": 0,
        "area": 0,
    }
    if elong > 3200:
        elong = 3200
    stats = {
        "area": area,
        "elong10": lround(max(0.0, elong) * 10),
        "tex10": lround(max(0.0, tex) * 10),
        "reason": reason,
    }
    return pose, stats


def detect_gray(gray: bytearray, w: int, h: int, cfg: dict | None = None, use_cc: bool = True):
    cfg = default_cfg() if cfg is None else cfg
    if w <= 0 or h <= 0 or len(gray) < w * h:
        raise ValueError("图像尺寸不对")
    if use_cc:
        label, blob, _area = _largest_blob(gray, w, h, cfg)
        if blob == 0:
            return _empty(1)
    else:
        label = None
        blob = 0

    def on_blob(x: int, y: int) -> bool:
        g = gray[y * w + x]
        if label is None:
            return _is_fg(g, cfg)
        return label[y * w + x] == blob

    n = 0
    sumx = sumy = sumxx = sumyy = sumxy = 0
    sumg = sumg2 = 0
    for y in range(h):
        for x in range(w):
            if not on_blob(x, y):
                continue
            g = gray[y * w + x]
            sumx += x
            sumy += y
            sumxx += x * x
            sumyy += y * y
            sumxy += x * y
            sumg += g
            sumg2 += g * g
            n += 1
    if n == 0:
        return _empty(1)
    if n < cfg["min_area"]:
        return _empty(2, n)

    cx = sumx / n
    cy = sumy / n
    cxx = sumxx / n - cx * cx
    cyy = sumyy / n - cy * cy
    cxy = sumxy / n - cx * cy
    cxx = max(0.0, cxx)
    cyy = max(0.0, cyy)
    mean = sumg / n
    var = sumg2 / n - mean * mean
    tex = math.sqrt(var) if var > 0 else 0.0
    tr = cxx + cyy
    det = cxx * cyy - cxy * cxy
    disc = tr * tr * 0.25 - det
    if disc < 0:
        disc = 0.0
    l1 = tr * 0.5 + math.sqrt(disc)
    l2 = tr * 0.5 - math.sqrt(disc)
    if l2 < 0.25:
        l2 = 0.25
    elong = l1 / l2
    if elong < cfg["min_elong"]:
        return _empty(3, n, elong, tex)

    ang = 0.5 * math.atan2(2 * cxy, cxx - cyy)
    cs = math.cos(ang)
    sn = math.sin(ang)
    have = False
    tmin = tmax = 0.0
    minx = miny = maxx = maxy = 0
    for y in range(h):
        for x in range(w):
            if not on_blob(x, y):
                continue
            t = (x - cx) * cs + (y - cy) * sn
            if not have or t < tmin:
                tmin, minx, miny = t, x, y
            if not have or t > tmax:
                tmax, maxx, maxy = t, x, y
            have = True
    span = tmax - tmin
    if not have or span < 1:
        return _empty(3, n, elong, tex)

    bins = [0] * 8
    for y in range(h):
        for x in range(w):
            if not on_blob(x, y):
                continue
            t = (x - cx) * cs + (y - cy) * sn
            b = int(((t - tmin) / span) * 8)
            if b < 0:
                b = 0
            if b > 7:
                b = 7
            bins[b] += 1
    if bins[0] + bins[1] >= bins[6] + bins[7]:
        hx, hy, tx, ty = minx, miny, maxx, maxy
    else:
        hx, hy, tx, ty = maxx, maxy, minx, miny
    vx = float(tx - hx)
    vy = float(ty - hy)
    length = math.hypot(vx, vy)
    if length < 1:
        return _empty(3, n, elong, tex)

    best_abs = -1.0
    archx = archy = 0
    for y in range(h):
        for x in range(w):
            if not on_blob(x, y):
                continue
            dist = (vx * (y - hy) - vy * (x - hx)) / length
            ad = abs(dist)
            if ad > best_abs:
                best_abs = ad
                archx, archy = x, y
    if best_abs < 1.5:
        mx = 0.5 * (hx + tx)
        my = 0.5 * (hy + ty)
        best_d = 1e30
        for y in range(h):
            for x in range(w):
                if not on_blob(x, y):
                    continue
                d2 = (x - mx) ** 2 + (y - my) ** 2
                if d2 < best_d:
                    best_d = d2
                    archx, archy = x, y

    side = "F" if tex >= cfg["front_tex_min"] else "B"
    conf = 45.0
    if elong >= 4:
        conf += 20
    elif elong >= 2.5:
        conf += 10
    if abs(tex - cfg["front_tex_min"]) >= 8:
        conf += 15
    if n >= 400:
        conf += 10
    conf = min(99.0, conf)
    confidence = lround(conf)
    if confidence < cfg["min_conf"]:
        return _empty(4, n, elong, tex)

    ang10 = lround(math.atan2(ty - hy, tx - hx) * 57.2957795 * 10)
    pose = {
        "found": 1,
        "side": side,
        "conf": confidence,
        "cx": lround(cx),
        "cy": lround(cy),
        "ang10": ang10,
        "hx": hx,
        "hy": hy,
        "ax": archx,
        "ay": archy,
        "tx": tx,
        "ty": ty,
        "area": n,
        "x10": 0,
        "y10": 0,
        "z10": 0,
        "rz10": 0,
        "flip": 0,
    }
    stats = {
        "area": n,
        "elong10": lround(min(3200.0, elong) * 10),
        "tex10": lround(tex * 10),
        "reason": 0,
    }
    return pose, stats


def _clamp16(value: float) -> int:
    if value >= 32767:
        return 32767
    if value <= -32768:
        return -32768
    return lround(value)


def apply_calib(pose: dict, calib: dict | None = None) -> dict:
    calib = default_calib() if calib is None else calib
    if not pose["found"]:
        return pose
    pose = dict(pose)
    pose["x10"] = _clamp16(calib["ax"] * pose["cx"] + calib["bx"] * pose["cy"] + calib["cx"])
    pose["y10"] = _clamp16(calib["ay"] * pose["cx"] + calib["by"] * pose["cy"] + calib["cy"])
    z = calib["z_back_mm10"] if pose["side"] == "B" else calib["z_front_mm10"]
    pose["z10"] = _clamp16(z)
    rz = pose["ang10"] + lround(calib["rz_offset_deg10"])
    while rz > 1800:
        rz -= 3600
    while rz < -1800:
        rz += 3600
    pose["rz10"] = rz
    pose["flip"] = 1 if calib.get("flip_when_front", 1) and pose["side"] == "F" else 0
    return pose
