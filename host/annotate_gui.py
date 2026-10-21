"""拍照标注窗口。点眉头、眉峰、眉尾，标正面或反面。"""

from __future__ import annotations

import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
LABEL_DIR = ROOT / "dataset" / "labels"


def canvas_to_image(x: int, y: int, scale: int) -> tuple[int, int]:
    if scale < 1:
        scale = 1
    return int(x // scale), int(y // scale)


def label_document(image_name: str, w: int, h: int, side: str, points: dict) -> dict:
    return {
        "image": image_name,
        "width": w,
        "height": h,
        "side": side,
        "points": {
            "head": list(points["head"]) if points.get("head") else None,
            "arch": list(points["arch"]) if points.get("arch") else None,
            "tail": list(points["tail"]) if points.get("tail") else None,
        },
    }


def main() -> None:
    import tkinter as tk
    from tkinter import filedialog, messagebox, ttk

    try:
        from PIL import Image, ImageTk
    except ImportError:
        raise SystemExit("请先安装 Pillow：python -m pip install pillow")

    from brow_protocol import StreamParser
    from image_io import load_gray

    class Station(tk.Tk):
        def __init__(self) -> None:
            super().__init__()
            self.title("眉片拍照标注")
            self.geometry("980x640")
            self.gray = None
            self.w = 0
            self.h = 0
            self.scale = 2
            self.photo = None
            self.path: Path | None = None
            self.points = {"head": None, "arch": None, "tail": None}
            self.side = tk.StringVar(value="front")
            self.which = tk.StringVar(value="head")
            self.port = tk.StringVar(value="COM11")
            self.status = tk.StringVar(value="打开一张图，或从板子取图")
            self.ser = None
            self._build()
            self.bind("h", lambda _e: self.which.set("head"))
            self.bind("a", lambda _e: self.which.set("arch"))
            self.bind("t", lambda _e: self.which.set("tail"))
            self.bind("f", lambda _e: self.side.set("front"))
            self.bind("b", lambda _e: self.side.set("back"))

        def _build(self) -> None:
            left = ttk.Frame(self)
            left.pack(side=tk.LEFT, fill=tk.BOTH, expand=True)
            self.canvas = tk.Canvas(left, bg="#202020", width=680, height=500)
            self.canvas.pack(fill=tk.BOTH, expand=True, padx=8, pady=8)
            self.canvas.bind("<Button-1>", self.on_click)
            right = ttk.Frame(self, padding=8)
            right.pack(side=tk.RIGHT, fill=tk.Y)
            ttk.Button(right, text="打开图片", command=self.open_image).pack(fill=tk.X, pady=2)
            ttk.Label(right, text="正反面").pack(anchor=tk.W, pady=(8, 0))
            ttk.Radiobutton(right, text="正面（毛面）", value="front", variable=self.side).pack(anchor=tk.W)
            ttk.Radiobutton(right, text="反面（胶面）", value="back", variable=self.side).pack(anchor=tk.W)
            ttk.Label(right, text="当前点").pack(anchor=tk.W, pady=(8, 0))
            ttk.Radiobutton(right, text="眉头", value="head", variable=self.which).pack(anchor=tk.W)
            ttk.Radiobutton(right, text="眉峰", value="arch", variable=self.which).pack(anchor=tk.W)
            ttk.Radiobutton(right, text="眉尾", value="tail", variable=self.which).pack(anchor=tk.W)
            ttk.Button(right, text="清空点", command=self.clear_points).pack(fill=tk.X, pady=(8, 2))
            ttk.Button(right, text="保存标注", command=self.save_label).pack(fill=tk.X, pady=2)
            ttk.Separator(right).pack(fill=tk.X, pady=8)
            ttk.Label(right, text="板子串口").pack(anchor=tk.W)
            ttk.Entry(right, textvariable=self.port).pack(fill=tk.X, pady=2)
            ttk.Button(right, text="连接", command=self.open_serial).pack(fill=tk.X, pady=2)
            ttk.Button(right, text="从板子取图", command=self.grab_board).pack(fill=tk.X, pady=2)
            ttk.Button(right, text="下发标注到板子", command=self.push_board).pack(fill=tk.X, pady=2)
            ttk.Label(right, textvariable=self.status, wraplength=220).pack(anchor=tk.W, pady=12)

        def open_image(self) -> None:
            name = filedialog.askopenfilename(
                initialdir=str(ROOT / "dataset" / "images"),
                filetypes=[("图片", "*.pgm *.png *.jpg *.jpeg *.bmp"), ("全部", "*.*")],
            )
            if name:
                self.load_path(Path(name))

        def load_path(self, path: Path) -> None:
            w, h, gray = load_gray(path)
            self.path = path
            self._set_image(w, h, gray)
            self.status.set(f"已打开 {path.name}")

        def _set_image(self, w: int, h: int, gray: bytearray) -> None:
            self.w, self.h, self.gray = w, h, gray
            self.scale = 2 if w <= 400 else 1
            im = Image.frombytes("L", (w, h), bytes(gray)).resize(
                (w * self.scale, h * self.scale), Image.Resampling.NEAREST
            )
            self.photo = ImageTk.PhotoImage(im)
            self.redraw()

        def redraw(self) -> None:
            self.canvas.delete("all")
            if self.photo is not None:
                self.canvas.create_image(0, 0, image=self.photo, anchor=tk.NW)
            colors = {"head": "#ff4d4f", "arch": "#52c41a", "tail": "#3c9dff"}
            names = {"head": "眉头", "arch": "眉峰", "tail": "眉尾"}
            for key, pt in self.points.items():
                if not pt:
                    continue
                x, y = pt[0] * self.scale, pt[1] * self.scale
                r = 5
                self.canvas.create_oval(x - r, y - r, x + r, y + r, outline=colors[key], width=2)
                self.canvas.create_text(x + 8, y - 8, text=names[key], fill=colors[key], anchor=tk.W)

        def on_click(self, event) -> None:
            if self.gray is None:
                return
            x, y = canvas_to_image(event.x, event.y, self.scale)
            if x < 0 or y < 0 or x >= self.w or y >= self.h:
                return
            self.points[self.which.get()] = [x, y]
            self.redraw()
            self.status.set(f"{self.which.get()} = ({x}, {y})")

        def clear_points(self) -> None:
            self.points = {"head": None, "arch": None, "tail": None}
            self.redraw()

        def save_label(self) -> None:
            if self.path is None or any(self.points[k] is None for k in ("head", "arch", "tail")):
                messagebox.showwarning("标注", "先打开图片，并点齐眉头、眉峰、眉尾")
                return
            doc = label_document(self.path.name, self.w, self.h, self.side.get(), self.points)
            LABEL_DIR.mkdir(parents=True, exist_ok=True)
            out = LABEL_DIR / f"{self.path.stem}.json"
            out.write_text(json.dumps(doc, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
            self.status.set(f"已保存 {out.name}")

        def open_serial(self) -> None:
            import serial

            if self.ser is not None:
                self.ser.close()
            self.ser = serial.Serial(self.port.get(), 115200, timeout=0.2)
            self.status.set(f"已连接 {self.port.get()}")

        def _read_until(self, seconds: float, want_img: bool = False):
            parser = StreamParser()
            import time
            deadline = time.time() + seconds
            image = None
            lines = []
            while time.time() < deadline:
                chunk = self.ser.read(4096)
                if chunk:
                    for event in parser.feed(chunk):
                        if event[0] == "img":
                            image = event
                        else:
                            lines.append(event[1])
                    if want_img and image is not None:
                        break
                    if not want_img and any(text.startswith("$ANN") or text.startswith("$ERR") for text in lines):
                        break
                else:
                    time.sleep(0.05)
            return lines, image

        def grab_board(self) -> None:
            if self.ser is None:
                self.open_serial()
            self.status.set("正在取图，大约 8 秒")
            self.update()
            self.ser.write(b"MODE ANNOTATE\nCAP\nIMG\n")
            _lines, image = self._read_until(20, want_img=True)
            if image is None:
                messagebox.showerror("取图", "没有收到完整图像。确认串口、供电，以及板子在标注模式。")
                return
            _tag, w, h, raw = image
            self.path = ROOT / "dataset" / "images" / "board_capture.pgm"
            from image_io import save_pgm
            save_pgm(self.path, w, h, raw)
            self._set_image(w, h, bytearray(raw))
            self.status.set(f"已取图 {w}x{h}")

        def push_board(self) -> None:
            if any(self.points[k] is None for k in ("head", "arch", "tail")):
                messagebox.showwarning("下发", "先点齐三个点")
                return
            if self.ser is None:
                self.open_serial()
            side = "F" if self.side.get() == "front" else "B"
            hx, hy = self.points["head"]
            ax, ay = self.points["arch"]
            tx, ty = self.points["tail"]
            text = (
                "MODE ANNOTATE\n"
                f"SIDE {side}\n"
                f"CUR {hx} {hy}\nMARK H\n"
                f"CUR {ax} {ay}\nMARK A\n"
                f"CUR {tx} {ty}\nMARK T\n"
                "COMMIT\n"
            )
            self.ser.write(text.encode("ascii"))
            lines, _image = self._read_until(3, want_img=False)
            hit = [ln for ln in lines if ln.startswith("$ANN") or ln.startswith("$ERR")]
            self.status.set(hit[-1] if hit else "板子没有返回 $ANN")

    app = Station()
    app.mainloop()


if __name__ == "__main__":
    main()
