"""眉片串口报文。机械手只执行 $BROW。"""

from __future__ import annotations


def xor_crc(body: str) -> int:
    crc = 0
    for ch in body:
        crc ^= ord(ch)
    return crc & 0xFF


def finish(body_with_dollar: str) -> str:
    if not body_with_dollar.startswith("$"):
        raise ValueError("报文要以 $ 开头")
    return f"{body_with_dollar}*{xor_crc(body_with_dollar[1:]):02X}\r\n"


def packet_body(line: str) -> str | None:
    s = line.strip()
    if not s.startswith("$") or "*" not in s:
        return None
    inside, rest = s[1:].split("*", 1)
    if len(rest) < 2:
        return None
    try:
        got = int(rest[:2], 16)
    except ValueError:
        return None
    if got != xor_crc(inside):
        return None
    return inside


def _zero_pose(w: int, h: int) -> dict:
    return {
        "found": 0,
        "side": "N",
        "conf": 0,
        "cx": 0,
        "cy": 0,
        "ang10": 0,
        "x10": 0,
        "y10": 0,
        "z10": 0,
        "rz10": 0,
        "flip": 0,
        "hx": 0,
        "hy": 0,
        "ax": 0,
        "ay": 0,
        "tx": 0,
        "ty": 0,
        "w": w,
        "h": h,
        "seq": 0,
    }


def format_brow(seq: int, pose: dict, w: int, h: int) -> str:
    if not pose.get("found") or pose.get("side") in (None, "N", 0):
        p = _zero_pose(w, h)
        side = "N"
    else:
        p = pose
        side = pose["side"]
    body = (
        f"$BROW,{seq},{side},{int(p['conf'])},{int(p['cx'])},{int(p['cy'])},"
        f"{int(p['ang10'])},{int(p['x10'])},{int(p['y10'])},{int(p['z10'])},"
        f"{int(p['rz10'])},{int(p['flip'])},{int(p['hx'])},{int(p['hy'])},"
        f"{int(p['ax'])},{int(p['ay'])},{int(p['tx'])},{int(p['ty'])},{int(w)},{int(h)}"
    )
    return finish(body)


def parse_brow(line: str) -> dict | None:
    inside = packet_body(line)
    if inside is None or not inside.startswith("BROW,"):
        return None
    parts = inside.split(",")
    if len(parts) < 20:
        return None
    try:
        nums = [int(parts[i]) for i in range(1, 20) if i != 2]
    except ValueError:
        return None
    # nums skips side at index 2: seq, conf, cx, cy, ang, x, y, z, rz, flip, hx, hy, ax, ay, tx, ty, w, h
    side = parts[2]
    if side not in {"F", "B", "N"}:
        return None
    seq, conf, cx, cy, ang, x10, y10, z10, rz, flip, hx, hy, ax, ay, tx, ty, w, h = nums
    found = 0 if side == "N" or conf == 0 else 1
    return {
        "seq": seq,
        "side": side,
        "conf": conf,
        "cx": cx,
        "cy": cy,
        "ang10": ang,
        "x10": x10,
        "y10": y10,
        "z10": z10,
        "rz10": rz,
        "flip": flip,
        "hx": hx,
        "hy": hy,
        "ax": ax,
        "ay": ay,
        "tx": tx,
        "ty": ty,
        "w": w,
        "h": h,
        "found": found,
    }


class StreamParser:
    """把串口字节拆成文本行，以及 $IMG 后面的定长灰度图。"""

    def __init__(self) -> None:
        self.buf = bytearray()
        self.mode = "line"
        self.need = 0
        self.iw = 0
        self.ih = 0

    def feed(self, data: bytes) -> list[tuple]:
        self.buf.extend(data)
        events: list[tuple] = []
        while True:
            if self.mode == "bin":
                if len(self.buf) < self.need:
                    break
                raw = bytes(self.buf[: self.need])
                del self.buf[: self.need]
                events.append(("img", self.iw, self.ih, raw))
                self.mode = "line"
                continue
            nl = self.buf.find(b"\n")
            if nl < 0:
                break
            raw_line = bytes(self.buf[: nl + 1])
            del self.buf[: nl + 1]
            text = raw_line.decode("ascii", "replace").strip()
            if text.startswith("$IMG,") and not text.startswith("$IMG,END"):
                parts = text.split(",")
                if len(parts) >= 3:
                    self.iw = int(parts[1])
                    self.ih = int(parts[2])
                    self.need = self.iw * self.ih
                    self.mode = "bin"
            events.append(("line", text))
        return events
