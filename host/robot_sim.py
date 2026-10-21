"""机械手侧报文检查。没有真机械手时，用它确认坐标能不能动。"""

from __future__ import annotations

import sys

from brow_protocol import parse_brow


class Robot:
    def __init__(self) -> None:
        self.last_seq: int | None = None

    def feed(self, line: str) -> str | None:
        text = line.strip()
        if not text.startswith("$BROW"):
            return None
        pose = parse_brow(text)
        if pose is None:
            self.last_seq = None
            return "HOLD reason=crc"
        if self.last_seq is not None and pose["seq"] == self.last_seq:
            return f"HOLD seq={pose['seq']} reason=stuck"
        self.last_seq = pose["seq"]
        if pose["side"] == "N" or pose["conf"] < 35 or not pose["found"]:
            return f"HOLD seq={pose['seq']} reason=none"
        return (
            f"MOVE seq={pose['seq']} side={pose['side']} "
            f"x={pose['x10'] / 10:.1f}mm y={pose['y10'] / 10:.1f}mm "
            f"z={pose['z10'] / 10:.1f}mm rz={pose['rz10'] / 10:.1f}deg "
            f"flip={pose['flip']}"
        )


def main() -> None:
    robot = Robot()
    for line in sys.stdin:
        action = robot.feed(line)
        if action:
            sys.stdout.write(action + "\n")


if __name__ == "__main__":
    main()
