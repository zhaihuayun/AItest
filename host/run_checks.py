"""检查标注、检测、报文和固件。"""

from __future__ import annotations

import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "host"))

from annotate_gui import canvas_to_image, label_document
from brow_detect import apply_calib, detect_gray
from brow_protocol import StreamParser, finish, format_brow, packet_body, parse_brow
from calibrate import affine_mm, cal_command
from image_io import load_gray
from make_samples import W, H, generate
from robot_sim import Robot


def check(cond: bool, text: str) -> None:
    if not cond:
        raise SystemExit(text)


def near(a: int, b: int, tol: int, text: str) -> None:
    check(abs(a - b) <= tol, f"{text}: {a} 和 {b} 相差超过 {tol}")


def expect_brow(pose: dict, stats: dict, front: bool) -> None:
    check(pose["found"] == 1 and stats["reason"] == 0, f"应该找到眉片 side={pose['side']} reason={stats['reason']}")
    if front:
        check(pose["side"] == "F" and stats["tex10"] >= 80, f"正面纹理不对 tex10={stats['tex10']}")
    else:
        check(pose["side"] == "B" and stats["tex10"] <= 20, f"反面纹理不对 tex10={stats['tex10']}")
    check(pose["hx"] + 40 < pose["tx"], f"眉头眉尾左右不对 {pose['hx']} {pose['tx']}")
    check(pose["ay"] + 8 < pose["hy"] and pose["ay"] + 8 < pose["ty"],
          f"眉峰不在上方 hy={pose['hy']} ay={pose['ay']} ty={pose['ty']}")
    check(100 <= pose["cx"] <= 220 and 90 <= pose["cy"] <= 150, f"中心超出范围 {pose['cx']},{pose['cy']}")


def test_protocol() -> None:
    check(finish("$A") == "$A*41\r\n", "校验样例不对")
    check(packet_body("$A*41") == "A", "校验解析失败")
    check(packet_body("$A*00") is None, "坏校验不应该通过")
    parser = StreamParser()
    payload = bytes([0, 10, 255, 13])
    events = parser.feed(b"$IMG,2,2\r\n" + payload + b"$IMG,END\r\n$OK,PING\r\n")
    kinds = [e[0] for e in events]
    check(kinds == ["line", "img", "line", "line"], f"取图分帧不对 {kinds}")
    check(events[1][1:] == (2, 2, payload), "图像字节被改写了")


def test_images(images: dict[str, bytearray]) -> dict:
    pose, stats = detect_gray(images["front"], W, H)
    pose = apply_calib(pose)
    expect_brow(pose, stats, True)
    check(pose["flip"] == 1 and pose["z10"] == 50, "正面翻面或高度不对")
    check(abs(pose["x10"] - round_half(2.5 * pose["cx"])) <= 1, "默认标定没有落到 0.1mm")
    back, bstats = detect_gray(images["back"], W, H)
    back = apply_calib(back)
    expect_brow(back, bstats, False)
    check(back["flip"] == 0 and back["z10"] == 80, "反面翻面或高度不对")
    blank, blank_stats = detect_gray(images["blank"], W, H)
    check(not blank["found"] and blank_stats["reason"] == 1, "空皮带不该有坐标")
    blob, blob_stats = detect_gray(images["round"], W, H)
    check(not blob["found"] and blob_stats["reason"] == 3, "圆斑不该当成眉片")
    dust, _dust_stats = detect_gray(images["dust"], W, H)
    dust = apply_calib(dust)
    expect_brow(dust, _dust_stats, True)
    check(dust["cx"] >= 120 and dust["hx"] >= 50, "灰尘把眉片坐标拉偏了")
    loaded = load_gray(ROOT / "dataset" / "images" / "front.pgm")
    check(loaded[0] == W and loaded[1] == H and loaded[2] == images["front"], "PGM 和原始灰度不一致")
    return pose


def round_half(value: float) -> int:
    return int(value + 0.5) if value >= 0 else int(value - 0.5)


def test_robot(front_pose: dict) -> None:
    line = format_brow(7, front_pose, W, H)
    robot = Robot()
    move = robot.feed(line)
    check(move is not None and move.startswith("MOVE") and "side=F" in move, f"正面应该动作，得到 {move}")
    stuck = robot.feed(line)
    check(stuck is not None and "stuck" in stuck, "重复序号应该停")
    bad = line.replace("F", "B", 1)
    fresh = Robot()
    check(fresh.feed(bad) == "HOLD reason=crc", "坏校验必须停")
    none = format_brow(1, {"found": 0, "side": "N"}, W, H)
    parsed = parse_brow(none)
    check(parsed is not None and parsed["found"] == 0 and parsed["x10"] == 0, "没找到时坐标必须是 0")
    check(Robot().feed(none) == "HOLD seq=1 reason=none", "没找到时机械手必须保持")
    check(Robot().feed("$ANN,1,F,1,2,3,4,5,6,320,240*00\r\n") is None, "标注报文不该驱动机械手")


def test_calibrate() -> None:
    pts = [(0, 0, 10, 20), (1, 0, 12, 20), (0, 1, 10, 25)]
    ax, bx, cx, ay, by, cy = affine_mm(pts)
    near(round(ax * 100), 200, 0, "ax")
    near(round(cx * 100), 1000, 0, "cx")
    near(round(by * 100), 500, 0, "by")
    near(round(cy * 100), 2000, 0, "cy")
    check(abs(bx) < 1e-6 and abs(ay) < 1e-6, "不该有交叉项")
    cmd = cal_command(pts, 5, 8, 0)
    check(cmd.startswith("CAL 20 "), cmd)


def test_label() -> None:
    check(canvas_to_image(10, 21, 2) == (5, 10), "点击坐标换算不对")
    doc = label_document("front.pgm", 320, 240, "back", {
        "head": [1, 2], "arch": [3, 4], "tail": [5, 6]
    })
    check(doc["side"] == "back" and doc["points"]["tail"] == [5, 6], "标注文件内容不对")


def test_line_station() -> None:
    py = sys.executable
    front = ROOT / "dataset" / "images" / "front.pgm"
    blob = ROOT / "dataset" / "images" / "round.pgm"
    station = ROOT / "host" / "line_station.py"
    robot = ROOT / "host" / "robot_sim.py"
    env = os.environ.copy()
    env["PYTHONIOENCODING"] = "utf-8"
    got = subprocess.run([py, str(station), "--image", str(front)], capture_output=True, check=False, env=env)
    check(got.returncode == 0, got.stderr.decode("utf-8", "replace"))
    pose = parse_brow(got.stdout.decode("ascii"))
    check(pose is not None and pose["side"] == "F", "流水线stdout不是正面报文")
    check("正面" in got.stderr.decode("utf-8", "replace"), "流水线说明里没有正面")
    moved = subprocess.run([py, str(robot)], input=got.stdout, capture_output=True, check=False, env=env)
    check(b"MOVE" in moved.stdout and b"side=F" in moved.stdout, moved.stdout.decode())
    missed = subprocess.run([py, str(station), "--image", str(blob)], capture_output=True, check=False, env=env)
    check(missed.returncode == 3, "圆斑应该返回保持")
    held = subprocess.run([py, str(robot)], input=missed.stdout, capture_output=True, check=False)
    check(b"HOLD" in held.stdout and b"none" in held.stdout, held.stdout.decode())


def test_firmware(front_pose: dict) -> None:
    from run_firmware import build, execute

    elf, binary = build()
    result = execute(elf, binary)
    names = {
        0: "通过",
        1: "图像转换",
        2: "报文校验",
        3: "串口环形缓冲",
        4: "长条自检",
        5: "测试图尺寸",
        6: "正面几何",
        7: "反面几何",
        8: "空皮带",
        9: "圆斑",
        10: "灰尘",
        11: "标注命令",
        12: "取图字节",
        13: "标定毫米",
        14: "RGB565 预览",
    }
    if result["code"] != 0:
        detail = {k: result[k] for k in ("cx", "cy", "side", "found", "hx", "hy", "ax", "ay", "tx", "ty", "tex10", "flip", "x_mm10", "z_mm10", "ann_ok")}
        raise SystemExit(f"固件测试失败：{names.get(result['code'], result['code'])} {detail}")
    check(result["found"] == 1 and result["side"] == 1, "固件正面结果不对")
    near(result["cx"], front_pose["cx"], 2, "固件和电脑的中心 x")
    near(result["cy"], front_pose["cy"], 2, "固件和电脑的中心 y")
    near(result["hx"], front_pose["hx"], 8, "眉头")
    near(result["tx"], front_pose["tx"], 8, "眉尾")
    near(result["ay"], front_pose["ay"], 8, "眉峰")
    check(result["flip"] == 1 and result["ann_ok"] == 1, "固件翻面标志或标注没通过")


def main() -> None:
    images = generate(ROOT)
    test_protocol()
    front = test_images(images)
    test_robot(front)
    test_calibrate()
    test_label()
    test_line_station()
    test_firmware(front)
    print("全部通过：标注、正反面、空皮带、圆斑、灰尘、机械手保持、固件仿真")


if __name__ == "__main__":
    main()
