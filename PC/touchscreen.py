"""Local simulator only. The LVGL library owns the RGB565 buffer and pointer handling."""

import ctypes as ct
import sys
import time
import tkinter as tk
from pathlib import Path

from device import OPS
from PIL import Image, ImageTk

WIDTH, HEIGHT = 1024, 600
FIELDS = (
    "mode",
    "mm",
    "rpm",
    "light",
    "home",
    "home_ms",
    "hall",
    "home_error",
    "upload_state",
    "disinfection",
    "run_blocked",
    "target",
    "capture_id",
    "fault",
)
OPS_BY_VALUE = {(cmd << 16) | val: op for op, (cmd, val) in OPS.items()}


def library_path():
    if getattr(sys, "frozen", False):
        return Path(sys._MEIPASS) / "panel_sim.dll"
    return Path(__file__).resolve().with_name("panel_sim.dll")


class Display:
    def __init__(self, path):
        self.dll = ct.CDLL(str(path))
        self.dll.panel_tick.argtypes = [
            ct.c_uint32,
            ct.c_int,
            ct.c_int,
            ct.POINTER(ct.c_int32),
            ct.c_uint,
        ]
        self.dll.panel_tick.restype = ct.c_uint32
        self.dll.panel_frame.argtypes = []
        self.dll.panel_frame.restype = ct.c_void_p
        self.dll.panel_photo.argtypes = [ct.c_char_p, ct.c_uint32]
        self.dll.panel_photo.restype = None

    def tick(self, s, now, pos=(-1, -1), jpeg=None):
        if not s.get("demo"):
            raise ValueError("触屏预览仅用于本机模拟")
        if jpeg:
            self.dll.panel_photo(jpeg, len(jpeg))
        data = (ct.c_int32 * len(FIELDS))(*(s[k] for k in FIELDS))
        code = self.dll.panel_tick(now, *pos, data, len(FIELDS))
        return OPS_BY_VALUE[code] if code else None

    def image(self):
        address = self.dll.panel_frame()
        if not address:
            raise RuntimeError("LVGL 初始化失败")
        rgb = ct.string_at(address, WIDTH * HEIGHT * 2)
        return Image.frombytes("RGB", (WIDTH, HEIGHT), rgb, "raw", "BGR;16")


class TouchWindow:
    def __init__(self, root, service, display):
        if not service.demo:
            raise ValueError("触屏预览仅用于本机模拟")
        self.service, self.display = service, display
        self.window = win = tk.Toplevel(root)
        win.title("水陆巡检  ·  LVGL 触屏模拟  /  1024 × 600")
        self.scale = min(
            1, (win.winfo_screenwidth() - 46) / WIDTH, (win.winfo_screenheight() - 92) / HEIGHT
        )
        self.size = (int(WIDTH * self.scale), int(HEIGHT * self.scale))
        win.resizable(False, False)
        self.canvas = tk.Canvas(win, width=self.size[0], height=self.size[1], highlightthickness=0)
        self.canvas.pack()
        self.frame = self.canvas.create_image(0, 0, anchor="nw")
        self.pos = (-1, -1)
        self.photo = self.last_paint = 0
        self.running = False
        self.job = None
        self.canvas.bind("<ButtonPress-1>", self.press)
        self.canvas.bind("<B1-Motion>", self.move)
        for name in ("<ButtonRelease-1>", "<Leave>"):
            self.canvas.bind(name, self.release)
        win.bind("<FocusOut>", self.release)
        win.protocol("WM_DELETE_WINDOW", self.close)
        self.update()

    def press(self, event):
        self.pos = (int(event.x / self.scale), int(event.y / self.scale))
        self.sample()

    def move(self, event):
        if self.pos != (-1, -1):
            self.pos = (int(event.x / self.scale), int(event.y / self.scale))

    def release(self, event=None):
        if self.pos == (-1, -1):
            return
        self.pos = (-1, -1)
        self.sample()

    def sample(self):
        # Both edges must reach LVGL, even if a click fits between GUI timers.
        if self.service.done.is_set():
            return
        with self.service.lock:
            s = self.service.state()
            jpeg = self.service.photo if s["photo"] != self.photo else None
            self.photo = s["photo"]
        now = int(time.monotonic() * 1000)
        op = self.display.tick(s, now, self.pos if s["online"] else (-1, -1), jpeg)
        if op:
            if not self.service.command(op):
                self.pos = (-1, -1)
                if self.running:
                    self.service.command("normal_stop")
            self.running = op == "run" and self.pos != (-1, -1)
        if s["run_blocked"] or s["mode"] >= 5:
            self.running = False

    def update(self):
        if self.service.done.is_set():
            self.close()
            return
        self.sample()
        now = int(time.monotonic() * 1000)
        if now - self.last_paint >= 50:
            self.last_paint = now
            image = self.display.image()
            if image.size != self.size:
                image = image.resize(self.size, Image.Resampling.BILINEAR)
            self.pixels = ImageTk.PhotoImage(image)
            self.canvas.itemconfigure(self.frame, image=self.pixels)
        self.job = self.window.after(15, self.update)

    def close(self):
        if not self.window.winfo_exists():
            return
        if self.job:
            self.window.after_cancel(self.job)
        self.release()
        if self.running:
            self.service.command("normal_stop")
        self.window.destroy()
