"""眉片训练样本上位机：电脑摄像头拍照，标注眉头、眉峰、眉尾和正反面。"""

from __future__ import annotations

import tkinter as tk
from pathlib import Path
from tkinter import filedialog, messagebox, ttk

import cv2
from PIL import Image, ImageTk

from train_store import POINTS, save_training_sample, train_dirs

ROOT = Path(__file__).resolve().parents[1]
NAMES = {"head": "眉头", "arch": "眉峰", "tail": "眉尾"}
COLORS = {"head": "#ff4d4f", "arch": "#52c41a", "tail": "#3c9dff"}


def canvas_to_image(x: int, y: int, scale: float) -> tuple[int, int]:
    if scale <= 0:
        scale = 1
    return int(x / scale), int(y / scale)


def fit_scale(w: int, h: int, max_w: int = 860, max_h: int = 640) -> float:
    if w <= 0 or h <= 0:
        return 1
    return min(max_w / w, max_h / h, 2)


class TrainApp(tk.Tk):
    def __init__(self, start_camera: bool = True) -> None:
        super().__init__()
        self.title("眉片训练样本上位机")
        self.geometry("1180x760")
        self.rgb = None
        self.w = 0
        self.h = 0
        self.scale = 1.0
        self.photo = None
        self.points = {name: None for name in POINTS}
        self.side = tk.StringVar(value="front")
        self.which = tk.StringVar(value="head")
        self.status = tk.StringVar(value="先打开摄像头，再按拍照")
        self.source = "pc-camera"
        self.dataset_root = ROOT
        self.cap = None
        self.live = False
        self._build()
        self.bind("<space>", lambda _e: self.snap())
        self.bind("h", lambda _e: self.which.set("head"))
        self.bind("a", lambda _e: self.which.set("arch"))
        self.bind("t", lambda _e: self.which.set("tail"))
        self.bind("f", lambda _e: self.side.set("front"))
        self.bind("b", lambda _e: self.side.set("back"))
        self.bind("s", lambda _e: self.save_sample())
        self.protocol("WM_DELETE_WINDOW", self.on_close)
        self.refresh_list()
        if start_camera:
            self.after(200, self.open_camera)

    def _build(self) -> None:
        left = ttk.Frame(self)
        left.pack(side=tk.LEFT, fill=tk.BOTH, expand=True)
        self.canvas = tk.Canvas(left, bg="#202020", width=900, height=680, highlightthickness=0)
        self.canvas.pack(fill=tk.BOTH, expand=True, padx=8, pady=8)
        self.canvas.bind("<Button-1>", self.on_click)
        right = ttk.Frame(self, padding=8)
        right.pack(side=tk.RIGHT, fill=tk.Y)
        ttk.Button(right, text="打开摄像头", command=self.open_camera).pack(fill=tk.X, pady=2)
        ttk.Button(right, text="拍照（空格）", command=self.snap).pack(fill=tk.X, pady=2)
        ttk.Button(right, text="继续预览", command=self.resume_live).pack(fill=tk.X, pady=2)
        ttk.Button(right, text="打开已有图片", command=self.open_image).pack(fill=tk.X, pady=2)
        ttk.Label(right, text="正反面").pack(anchor=tk.W, pady=(10, 0))
        ttk.Radiobutton(right, text="正面（毛面）", value="front", variable=self.side).pack(anchor=tk.W)
        ttk.Radiobutton(right, text="反面（胶面）", value="back", variable=self.side).pack(anchor=tk.W)
        ttk.Label(right, text="当前点").pack(anchor=tk.W, pady=(10, 0))
        ttk.Radiobutton(right, text="眉头  H", value="head", variable=self.which).pack(anchor=tk.W)
        ttk.Radiobutton(right, text="眉峰  A", value="arch", variable=self.which).pack(anchor=tk.W)
        ttk.Radiobutton(right, text="眉尾  T", value="tail", variable=self.which).pack(anchor=tk.W)
        ttk.Button(right, text="清空点", command=self.clear_points).pack(fill=tk.X, pady=(10, 2))
        ttk.Button(right, text="保存训练样本  S", command=self.save_sample).pack(fill=tk.X, pady=2)
        ttk.Label(right, text="已保存样本").pack(anchor=tk.W, pady=(12, 0))
        self.samples = tk.Listbox(right, height=12, width=28)
        self.samples.pack(fill=tk.BOTH, expand=True, pady=4)
        self.samples.bind("<Double-Button-1>", self.open_selected)
        ttk.Label(right, textvariable=self.status, wraplength=230).pack(anchor=tk.W, pady=8)

    def open_camera(self) -> None:
        self.close_camera()
        cap = cv2.VideoCapture(0, cv2.CAP_DSHOW)
        if not cap.isOpened():
            cap.release()
            self.status.set("没有打开摄像头。可以改用「打开已有图片」。")
            return
        cap.set(cv2.CAP_PROP_FRAME_WIDTH, 640)
        cap.set(cv2.CAP_PROP_FRAME_HEIGHT, 480)
        self.cap = cap
        self.live = True
        self.source = "pc-camera"
        self.status.set("预览中。对准样机后按空格拍照。")
        self.after(30, self.poll_camera)

    def close_camera(self) -> None:
        self.live = False
        if self.cap is not None:
            self.cap.release()
            self.cap = None

    def poll_camera(self) -> None:
        if not self.live or self.cap is None:
            return
        ok, frame = self.cap.read()
        if ok:
            rgb = cv2.cvtColor(frame, cv2.COLOR_BGR2RGB)
            self._set_rgb(rgb, keep_points=False)
        self.after(30, self.poll_camera)

    def snap(self) -> None:
        if self.rgb is None:
            self.status.set("还没有画面")
            return
        self.live = False
        self.clear_points()
        self.status.set("已冻结。点眉头、眉峰、眉尾，选正反面，再保存。")

    def resume_live(self) -> None:
        if self.cap is None or not self.cap.isOpened():
            self.open_camera()
            return
        self.live = True
        self.clear_points()
        self.status.set("继续预览")
        self.after(30, self.poll_camera)

    def open_image(self) -> None:
        name = filedialog.askopenfilename(
            initialdir=str(ROOT / "dataset"),
            filetypes=[("图片", "*.png *.jpg *.jpeg *.bmp"), ("全部", "*.*")],
        )
        if not name:
            return
        self._load_file(Path(name))

    def open_selected(self, _event=None) -> None:
        sel = self.samples.curselection()
        if not sel:
            return
        name = self.samples.get(sel[0])
        self._load_file(train_dirs(self.dataset_root)[0] / name)

    def _load_file(self, path: Path) -> None:
        bgr = cv2.imread(str(path), cv2.IMREAD_COLOR)
        if bgr is None:
            messagebox.showerror("打开图片", f"读不了 {path.name}")
            return
        self.live = False
        self.source = "file"
        self.clear_points()
        self._set_rgb(cv2.cvtColor(bgr, cv2.COLOR_BGR2RGB), keep_points=True)
        self._load_label(path)
        self.status.set(f"已打开 {path.name}")

    def _load_label(self, image_path: Path) -> None:
        label = train_dirs(self.dataset_root)[1] / f"{image_path.stem}.json"
        if not label.is_file():
            return
        import json
        doc = json.loads(label.read_text(encoding="utf-8"))
        self.side.set(doc.get("side", "front"))
        for name in POINTS:
            pt = doc.get("points", {}).get(name)
            self.points[name] = list(pt) if pt else None
        self.redraw()

    def _set_rgb(self, rgb, keep_points: bool) -> None:
        self.h, self.w = rgb.shape[:2]
        self.rgb = rgb
        self.scale = fit_scale(self.w, self.h)
        if not keep_points:
            pass
        view = Image.fromarray(rgb).resize(
            (max(1, int(self.w * self.scale)), max(1, int(self.h * self.scale))),
            Image.Resampling.BILINEAR,
        )
        self.photo = ImageTk.PhotoImage(view)
        self.redraw()

    def redraw(self) -> None:
        self.canvas.delete("all")
        if self.photo is not None:
            self.canvas.create_image(0, 0, image=self.photo, anchor=tk.NW)
        if self.live:
            return
        for key, pt in self.points.items():
            if not pt:
                continue
            x, y = pt[0] * self.scale, pt[1] * self.scale
            r = 6
            self.canvas.create_oval(x - r, y - r, x + r, y + r, outline=COLORS[key], width=2)
            self.canvas.create_text(x + 8, y - 10, text=NAMES[key], fill=COLORS[key], anchor=tk.W)

    def on_click(self, event) -> None:
        if self.live or self.rgb is None:
            self.status.set("先拍照，再在冻结的画面上标注")
            return
        x, y = canvas_to_image(event.x, event.y, self.scale)
        if x < 0 or y < 0 or x >= self.w or y >= self.h:
            return
        self.points[self.which.get()] = [x, y]
        order = list(POINTS)
        idx = order.index(self.which.get())
        if idx + 1 < len(order) and self.points[order[idx + 1]] is None:
            self.which.set(order[idx + 1])
        self.redraw()
        self.status.set(f"{NAMES[order[idx]]} = ({x}, {y})")

    def clear_points(self) -> None:
        self.points = {name: None for name in POINTS}
        self.which.set("head")
        self.redraw()

    def save_sample(self) -> None:
        if self.rgb is None or self.live:
            messagebox.showwarning("保存", "先拍照或打开一张静止图片")
            return
        try:
            image_path, label_path = save_training_sample(
                self.dataset_root, self.rgb.tobytes(), self.w, self.h,
                self.side.get(), self.points, self.source,
            )
        except ValueError as exc:
            messagebox.showwarning("保存", str(exc))
            return
        self.refresh_list()
        self.status.set(f"已保存 {image_path.name} 和 {label_path.name}")

    def refresh_list(self) -> None:
        images, _labels = train_dirs(self.dataset_root)
        self.samples.delete(0, tk.END)
        for path in sorted(images.glob("*.png")):
            self.samples.insert(tk.END, path.name)

    def on_close(self) -> None:
        self.close_camera()
        self.destroy()


def main() -> None:
    TrainApp().mainloop()


if __name__ == "__main__":
    main()
