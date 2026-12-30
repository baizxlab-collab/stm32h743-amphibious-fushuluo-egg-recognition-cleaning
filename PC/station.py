"""Windows ground station. No real hardware is opened unless explicitly selected."""

import ctypes
import io
import json
import socket
import sys
import threading
import time
import tkinter as tk
import webbrowser
from http.client import HTTPException
from pathlib import Path
from tkinter import filedialog, messagebox, simpledialog, ttk

import qrcode
import serial
import serial.tools.list_ports
from PIL import Image, ImageTk
from remote import CloudClient

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "Cloud"))
from device import frame
from server import Station
from touchscreen import Display, TouchWindow, library_path

BG = "#edf3f2"
INK = "#0c3638"
GREEN = "#00685d"


def link_address():
    try:
        for addr in socket.gethostbyname_ex(socket.gethostname())[2]:
            a, b = map(int, addr.split(".")[:2])
            if a == 10 or (a == 192 and b == 168) or (a == 172 and 16 <= b < 32):
                return addr
    except OSError:
        pass
    return None


class Panel:
    def __init__(self, root):
        self.root = root
        self.service = Station()
        self.service.start()
        self.remote = None
        self.conn = None
        self.held = False
        self.display = self.touch = None
        self.feedback_until = 0
        self.images = None
        self.lan = None
        self.image_at = 0
        self.slog = None
        self.root.title("水陆巡检上位机  ·  H743")
        sw, sh = root.winfo_screenwidth(), root.winfo_screenheight()
        root.geometry(f"{min(1160, sw - 35)}x{min(758, sh - 88)}+12+12")
        root.minsize(840, 595)
        root.configure(bg=BG)

        def box(parent, c="white", **kw):
            return tk.Frame(parent, bg=c, **kw)

        def label(p, text, size=11, fg=INK, bold=False, **kw):
            return tk.Label(
                p,
                text=text,
                fg=fg,
                bg=p["bg"],
                font=("Microsoft YaHei UI", size, "bold" if bold else "normal"),
                **kw,
            )

        def button(p, title, cb, bg="#deefeb", fg=GREEN):
            return tk.Button(
                p,
                text=title,
                command=cb,
                relief="flat",
                bd=0,
                fg=fg,
                bg=bg,
                activeforeground="white",
                activebackground="#215b58",
                font=("Microsoft YaHei UI", 11, "bold"),
                pady=8,
                padx=12,
                cursor="hand2",
            )

        header = box(root, INK, padx=20, pady=12)
        header.pack(fill="x")
        label(header, "水陆巡检   /   上位机", 16, "white", True).pack(side="left")
        self.badge = label(header, "", 11, "#9bead5")
        self.badge.pack(side="left", padx=20)
        button(header, "手机配对", self.pair, "#245858", "white").pack(side="right")
        button(header, "打开控制网站", self.site, "#a4edd8", INK).pack(side="right", padx=10)
        self.touchbtn = button(header, "LVGL 触屏", self.open_touch, "#245858", "white")
        self.touchbtn.pack(side="right")
        row = box(root, BG, padx=18, pady=10)
        row.pack(fill="x")
        label(row, "串口直连").pack(side="left")
        self.port = ttk.Combobox(row, state="readonly", width=13, postcommand=self.ports)
        self.port.pack(side="left", padx=10)
        self.port.set("选择串口")
        self.connect = button(row, "连接", self.connect_port)
        self.connect.pack(side="left")
        label(row, "115200   8N1", 10, "#577373").pack(side="left", padx=12)
        self.cloudbtn = button(row, "连接云端", self.cloud)
        self.cloudbtn.pack(side="left", padx=6)
        self.savebtn = button(row, "保存图像", self.save)
        self.savebtn.pack(side="right")
        self.testbtn = button(row, "载入测试图", self.test_photo)
        self.testbtn.pack(side="right", padx=6)
        body = box(root, BG)
        body.pack(fill="both", expand=True, padx=18, pady=(0, 12))
        body.columnconfigure(0, weight=6, uniform="wide")
        body.columnconfigure(1, weight=4, uniform="wide")
        body.rowconfigure(0, weight=1)
        left = box(body, padx=15, pady=12)
        left.grid(row=0, column=0, sticky="nsew", padx=(0, 12))
        self.caption = label(left, "模拟抓拍  /  距离示意图", 13, INK, True)
        self.caption.pack(anchor="w", pady=(0, 8))
        self.canvas = tk.Canvas(left, bg="#092c30", highlightthickness=0, width=1, height=1)
        self.canvas.pack(fill="both", expand=True)
        self.photo_info = label(left, "", 10, "#426367", justify="left", anchor="w")
        self.photo_info.pack(fill="x", pady=(6, 0))
        self.photo_msg = label(left, "", 10, GREEN, justify="left", anchor="w")
        self.photo_msg.pack(fill="x")
        label(left, "运行记录", 11, INK, True).pack(anchor="w", pady=(10, 2))
        self.events = tk.Listbox(
            left,
            height=4,
            fg="#315454",
            bg="white",
            highlightthickness=0,
            bd=0,
            font=("Microsoft YaHei UI", 10),
        )
        self.events.pack(fill="x")
        right = box(body, padx=16, pady=12)
        right.grid(row=0, column=1, sticky="nsew")
        self.mode = label(right, "", 15, INK, True)
        self.mode.pack(anchor="w")
        self.metrics = label(right, "", 13, GREEN, True)
        self.metrics.pack(anchor="w", pady=(5, 4))
        self.home_info = label(right, "", 11, INK, True)
        self.home_info.pack(anchor="w")
        self.sensor = label(right, "", 10, "#4e6b70")
        self.sensor.pack(anchor="w", pady=(3, 6))
        self.graph = tk.Canvas(right, bg="#f2f8f6", height=64, width=1, highlightthickness=0)
        self.graph.pack(fill="both", expand=True, pady=(0, 10))
        pad = box(right)
        pad.pack(fill="x")
        for j in range(2):
            pad.columnconfigure(j, weight=1, uniform="button")
        self.runbtn = run = button(pad, "按住巡航", None, GREEN, "white")
        run.grid(row=0, column=0, sticky="ew", padx=(0, 4), pady=4)
        run.bind("<ButtonPress-1>", lambda e: self.hold())
        for event in ("<ButtonRelease-1>", "<Leave>"):
            run.bind(event, lambda e: self.release())
        run.bind("<KeyPress-space>", lambda e: self.hold())
        run.bind("<KeyRelease-space>", lambda e: self.release())
        root.bind("<FocusOut>", lambda e: self.release())
        self.normalstopbtn = button(pad, "停止运行", self.normal_stop)
        self.normalstopbtn.grid(row=0, column=1, sticky="ew", padx=(4, 0))
        self.stopbtn = button(pad, "急停", lambda: self.release(True), "#bd4037", "white")
        self.stopbtn.grid(row=1, column=0, sticky="ew", padx=(0, 4))
        self.resetbtn = button(pad, "复位至待机", lambda: self.issue("reset"))
        self.resetbtn.grid(row=1, column=1, sticky="ew", padx=(4, 0))
        self.led = button(
            pad,
            "指示灯",
            lambda: self.issue("light_off" if self.service.state()["light"] else "light_on"),
        )
        self.homebtn = button(pad, "云台回正", lambda: self.issue("home"))
        self.homebtn.grid(row=2, column=0, sticky="ew", padx=(0, 4), pady=(4, 0))
        self.disinfectbtn = button(pad, "开启激光消杀", self.toggle_aux, "#95520b", "white")
        self.aux_pressed = None
        self.disinfectbtn.bind("<ButtonPress-1>", self.remember_aux)
        self.disinfectbtn.bind("<ButtonRelease-1>", self.forget_aux)
        self.disinfectbtn.bind("<KeyPress-space>", self.remember_aux)
        self.disinfectbtn.bind("<KeyRelease-space>", self.forget_aux)
        self.disinfectbtn.grid(row=2, column=1, sticky="ew", padx=(4, 0), pady=(4, 0))
        self.led.grid(row=3, column=0, sticky="ew", padx=(0, 4), pady=(4, 0))
        self.capturebtn = button(pad, "请求抓拍", lambda: self.issue("snapshot"))
        self.capturebtn.grid(row=3, column=1, sticky="ew", padx=(4, 0), pady=(4, 0))
        self.hint = label(
            right, "模拟演示，不驱动实物。", 10, "#795830", wraplength=320, justify="left"
        )
        self.hint.pack(anchor="w", pady=(7, 0))
        self.feedback = label(right, "", 10, GREEN, justify="left")
        self.feedback.pack(anchor="w")
        self.refresh()
        root.protocol("WM_DELETE_WINDOW", self.close)

    def open_touch(self):
        if not self.service.demo:
            return
        if self.touch and self.touch.window.winfo_exists():
            self.touch.window.deiconify()
            self.touch.window.lift()
            return
        try:
            if not self.display:
                self.display = Display(library_path())
            self.touch = TouchWindow(self.root, self.service, self.display)
        except (OSError, RuntimeError, AttributeError):
            if "--check" in sys.argv:
                raise
            messagebox.showerror("无法打开触屏", "请完整解压演示包，源码运行需先构建 PC/PanelSim。")

    def remember_aux(self, event):
        self.aux_pressed = self.aux_op

    def forget_aux(self, event):
        # Tk invokes the button's command after its release binding.
        self.root.after_idle(lambda: setattr(self, "aux_pressed", None))

    def toggle_aux(self):
        # Do not reverse an operator's intent when a timeout or another client
        # changes the displayed toggle between pressing and releasing it.
        op, self.aux_pressed = self.aux_pressed or self.aux_op, None
        if op == self.aux_op:
            self.issue(op)

    def test_photo(self):
        if not self.service.demo:
            return
        path = filedialog.askopenfilename(
            title="仅用于本次模拟，配对的浏览器也能看到", filetypes=[("JPEG 图像", "*.jpg *.jpeg")]
        )
        if not path:
            return
        try:
            with open(path, "rb") as f:
                self.service.accept_photo(f.read(262145), source="test")
        except (ValueError, OSError, Image.DecompressionBombError):
            messagebox.showerror(
                "无法载入", "请选择有效的 JPEG，最大 1920 × 1080 且不超过 256 KiB。"
            )

    def switch(self, service):
        self.shutdown()
        self.aux_pressed = None
        self.lan = self.images = self.remote = None
        self.service = service
        service.start()
        self.canvas.delete("all")
        for btn in (
            self.runbtn,
            self.normalstopbtn,
            self.capturebtn,
            self.resetbtn,
            self.homebtn,
            self.disinfectbtn,
            self.led,
        ):
            btn.config(state="disabled")
        self.image_at = self.feedback_until = 0
        self.touchbtn.config(state="normal" if service.demo else "disabled")
        self.testbtn.config(state="normal" if service.demo else "disabled")
        self.connect.config(state="normal", text="连接")
        self.cloudbtn.config(text="连接云端", state="normal")

    def cloud(self):
        if self.remote:
            self.release(True)
            self.switch(Station())
            return
        if self.held:
            return
        base = simpledialog.askstring(
            "连接云端", "输入 HTTPS 服务根地址，或本机 http://127.0.0.1:端口"
        )
        if not base:
            return
        key = simpledialog.askstring("连接云端", "输入操作员密钥，本次连接结束后清除。", show="*")
        if not key:
            return
        try:
            client = CloudClient(base.strip(), key.strip())
            if client.state.get("demo") or client.state.get("serial"):
                raise ValueError("请使用独立云端服务")
        except (OSError, ValueError, HTTPException):
            messagebox.showerror("未连接", "请核对服务类型、地址、证书和密钥。")
            return
        if self.conn:
            self.images = client
            self.cloudbtn.config(text="云端收图中", state="disabled")
            self.service.note("串口控制，云端仅读取照片")
            threading.Thread(target=client.pictures, args=(self.service,), daemon=True).start()
            return
        self.switch(Station(False))
        self.remote = client
        self.connect.config(state="disabled")
        self.cloudbtn.config(text="断开云端")
        threading.Thread(target=client.mirror, args=(self.service,), daemon=True).start()

    def ports(self):
        self.port["values"] = [p.device for p in serial.tools.list_ports.comports()]

    def connect_port(self):
        if self.conn:
            self.release(True)
            self.conn.close()
            self.conn = None
            self.switch(Station())
            return
        if self.port.get() not in [p.device for p in serial.tools.list_ports.comports()]:
            messagebox.showinfo("串口直连", "请先选择已接入的 H743 串口。")
            return
        if not messagebox.askokcancel(
            "串口直连", "将退出模拟并连接真实设备。请先断开动力负载。网页和手机控制会断开。"
        ):
            return
        try:
            conn = serial.Serial(self.port.get(), 115200, timeout=0.25, write_timeout=0.15)
        except serial.SerialException as e:
            messagebox.showerror("连接失败", str(e))
            return
        self.switch(Station(False, serial=True))
        self.conn = conn
        self.cloudbtn.config(text="连接云端收图")
        self.connect.config(text="断开")
        self.hint.config(text="直连模式，等待 H743 遥测。")
        self.caption.config(text="串口监视  /  图像由云端接收")
        self.canvas.delete("all")
        threading.Thread(target=self.receive, args=(conn, self.service), daemon=True).start()

    @staticmethod
    def receive(conn, station):
        while not station.done.is_set() and conn.is_open:
            try:
                raw = conn.read_until(b"\n", 448)
                if raw.startswith(b"{") and raw.endswith(b"\n"):
                    reply = station.exchange(json.loads(raw))
                    if reply:
                        conn.write(reply)
            except (ValueError, UnicodeError):
                continue
            except (OSError, serial.SerialException, TypeError):
                break

    def issue(self, op):
        accepted = self.service.command(op)
        self.feedback_until = time.monotonic() + 2.5
        self.feedback.config(text="已提交，等待设备回报" if accepted else "未下发，请检查设备状态")
        return accepted

    def hold(self):
        if self.held or not self.service.state()["can"]["run"]:
            return
        self.held = True
        self.renew()

    def renew(self):
        if self.held:
            if not self.issue("run"):
                s = self.service.state()
                self.release(notify=not s["run_blocked"] and s["mode"] < 5)
                return
            self.job = self.root.after(250, self.renew)

    def normal_stop(self):
        self.release(explicit=True)

    def release(self, force=False, *, explicit=False, notify=True):
        if not self.held and not force and not explicit:
            return
        if self.held and getattr(self, "job", None):
            self.root.after_cancel(self.job)
        self.held = False
        self.job = None
        if not notify:
            return
        op = "stop" if force else "normal_stop"
        accepted = self.issue(op)
        if self.conn and (force or accepted):
            try:
                self.conn.write(frame(op))
            except (OSError, serial.SerialException):
                self.feedback.config(text="串口发送失败，请使用现场急停")

    def site(self):
        webbrowser.open(f"http://127.0.0.1:{self.service.port}/#" + self.service.pairing())

    def pair(self):
        if self.remote:
            if not self.remote.base.startswith("https://"):
                messagebox.showinfo(
                    "手机配对", "本机回环地址不能跨设备使用。请连接手机可以访问的 HTTPS 服务。"
                )
                return
            try:
                token = json.loads(self.remote.request("/pair", {}))["token"]
            except (OSError, ValueError, KeyError):
                messagebox.showerror("未生成配对码", "请确认使用了云端操作员密钥，且服务支持配对。")
                return
            self.show_qr(
                self.remote.base + "/#" + token,
                "云端设备",
                "扫码可控制云端设备，配对码仅一次有效，限两分钟。",
            )
            return
        if not self.service.demo:
            messagebox.showinfo("手机配对", "串口控制仅限本机。请先切换到云端控制。")
            return
        addr = link_address()
        if not addr:
            messagebox.showinfo("手机配对", "请将电脑和手机接入同一局域网。")
            return
        if not self.lan:
            if not messagebox.askokcancel(
                "局域网演示", "在本机局域网地址开放模拟演示，关闭上位机即停止。请仅在可信网络使用。"
            ):
                return
            from waitress import create_server

            try:
                self.lan = create_server(self.service.app, host=addr, port=0, threads=8)
            except OSError as e:
                messagebox.showerror("无法启动", str(e))
                return
            threading.Thread(target=self.lan.run, daemon=True).start()
        url = f"http://{addr}:{self.lan.effective_port}/#" + self.service.pairing()
        self.show_qr(url, "模拟设备", "同一局域网扫码，配对码仅一次有效，限两分钟。")

    def show_qr(self, url, mode, hint):
        win = tk.Toplevel(self.root)
        win.title("手机配对 · " + mode)
        win.configure(bg="white")
        image = qrcode.make(url).convert("RGB")
        side = max(1, 340 // (image.width // 10)) * (image.width // 10)
        qr = ImageTk.PhotoImage(image.resize((side, side), Image.Resampling.NEAREST))
        win.qr = qr
        tk.Label(win, image=qr, bg="white").pack(padx=15)
        tk.Label(win, text=hint, bg="white", fg=INK).pack(pady=6)
        tk.Button(
            win,
            text="复制一次性链接",
            command=lambda: (win.clipboard_clear(), win.clipboard_append(url)),
        ).pack(pady=12)

    def save(self):
        with self.service.lock:
            data, stamp = self.service.photo, self.service.stamp
        if not data:
            return
        path = filedialog.asksaveasfilename(
            defaultextension=".jpg", initialfile=f"capture-{stamp}.jpg"
        )
        if path:
            try:
                Path(path).write_bytes(data)
            except OSError as exc:
                messagebox.showerror("未保存", str(exc))

    def refresh(self):
        with self.service.lock:
            s = self.service.state()
            image = self.service.photo
        online = s["online"]
        mode = "模拟设备" if s["demo"] else "云端设备" if self.remote else "串口直连"
        self.badge.config(text=mode + ("  ·  在线" if online else "  ·  离线"))
        self.mode.config(text="运动状态    " + (s["label"] if online else "离线"))
        self.metrics.config(
            text=f"前方 {s['mm'] or '—'} mm     左履带 {s['rpm']} rpm"
            if online
            else "— mm    /    — rpm"
        )
        elapsed = f"   {s['home_ms'] / 1000:.2f} s" if s["home_ms"] else ""
        self.home_info.config(text="水平云台    " + (s["home_label"] + elapsed if online else "—"))
        hall = "低电平触发" if s["hall"] else "高电平释放"
        aux = "开启中" if s["disinfection"] else "已关闭" if s["disinfection_capable"] else "未启用"
        self.sensor.config(
            text=f"PB6  {hall if online else '—'}     消杀测试  {aux if online else '—'}",
            fg="#95520b" if online and s["disinfection"] else "#4e6b70",
        )
        self.hint.config(text=s["hint"], wraplength=max(225, self.hint.master.winfo_width() - 30))
        if time.monotonic() > self.feedback_until:
            self.feedback.config(
                text="模拟演示，未连接实物"
                if s["demo"]
                else "电机输出已启用"
                if s["out"] and online
                else ""
            )
        self.led.config(text="关闭指示灯" if s["light"] else "打开指示灯")
        self.aux_op = "disinfect_off" if s["disinfection"] else "disinfect_on"
        self.disinfectbtn.config(text=s["aux_label"])
        for btn, op in [
            (self.runbtn, "run"),
            (self.normalstopbtn, "normal_stop"),
            (self.stopbtn, "stop"),
            (self.resetbtn, "reset"),
            (self.homebtn, "home"),
            (self.disinfectbtn, self.aux_op),
            (self.capturebtn, "snapshot"),
            (self.led, "light_on"),
        ]:
            btn.config(state="normal" if s["can"][op] and (online or op == "stop") else "disabled")
        if self.held and not s["can"]["run"]:
            self.release(notify=not s["run_blocked"] and s["mode"] < 5)
        self.savebtn.config(state="normal" if image else "disabled")
        self.caption.config(
            text="本地测试图"
            if s["source"] == "test"
            else "模拟抓拍   /   测距示意图"
            if s["demo"]
            else "最近抓拍   /   广和通 L610"
        )
        info = "等待图像上传"
        if image:
            stamp = time.strftime("%m-%d %H:%M:%S", time.localtime(s["photo"] / 1000))
            info = f"收到于 {stamp}    {s['photo_width']} × {s['photo_height']}    {len(image) / 1024:.1f} KiB"
        self.photo_info.config(text=info)
        self.photo_msg.config(
            text="串口模式下，点击「连接云端收图」查看照片"
            if self.conn and not self.images
            else s["photo_status"],
            fg="#a3372e" if s["upload_state"] == 4 else GREEN,
        )
        c = self.canvas
        size = (c.winfo_width(), c.winfo_height())
        if min(size) > 5 and image and self.image_at != (size, s["photo"]):
            self.image_at = (size, s["photo"])
            with Image.open(io.BytesIO(image)) as im:
                ratio = min(size[0] / im.width, size[1] / im.height)
                fit = (max(1, round(im.width * ratio)), max(1, round(im.height * ratio)))
                self.preview = ImageTk.PhotoImage(im.resize(fit, Image.Resampling.LANCZOS))
            c.delete("all")
            c.create_image(size[0] // 2, size[1] // 2, image=self.preview)
        g = self.graph
        g.delete("all")
        w, h = g.winfo_width(), g.winfo_height()
        g.create_line(0, h * 0.8, w, h * 0.8, fill="#ce9658", dash=(4, 3))
        g.create_text(10, 12, anchor="w", text="ToF   /   mm", fill="#427470")
        data = s["samples"]
        if len(data) > 1:
            g.create_line(
                *[
                    (i * w / (len(data) - 1), h * (1 - min(x, 1200) / 1250))
                    for i, x in enumerate(data)
                ],
                width=2,
                fill=GREEN,
            )
        if self.slog != s["log"]:
            self.slog = s["log"]
            self.events.delete(0, "end")
            for t, msg in s["log"]:
                self.events.insert("end", t + "     " + msg)
        self.root.after(180, self.refresh)

    def shutdown(self):
        if self.touch:
            self.touch.close()
            self.touch = None
        if self.held:
            self.release()
        if self.remote:
            try:
                self.remote.request("/command", {"op": "stop"})
            except (OSError, ValueError):
                pass
        self.service.done.set()
        if self.lan:
            self.lan.close()
        if self.service.server:
            self.service.server.close()

    def close(self):
        if self.conn or self.remote or self.held:
            self.release(True)
        if self.conn:
            self.conn.close()
        self.shutdown()
        self.root.destroy()


if __name__ == "__main__":
    if sys.platform == "win32":
        ctypes.windll.user32.SetProcessDPIAware()
    root = tk.Tk()
    panel = Panel(root)
    if "--web" in sys.argv:
        root.after(500, panel.site)
    if "--touch" in sys.argv:
        root.after(500, panel.open_touch)
    if "--check" in sys.argv:
        # Loopback smoke test for the packaged binary. No hardware or LAN access.
        import urllib.request as req

        urlopen = req.build_opener(req.ProxyHandler({})).open

        def check():
            base = "http://127.0.0.1:" + str(panel.service.port)
            html = urlopen(base + "/").read()
            assert all(
                key in html for key in (b"assets/app.js", b'id="normalStop"', b'id="disinfect"')
            )
            assert b"function show" in urlopen(base + "/assets/app.js").read()
            assert panel.service.photo and panel.service.state()["online"]
            panel.open_touch()
            assert panel.touch and panel.display.image().size == (1024, 600)
            root.after(900, check_touch)

        def check_touch():
            # Simulate an immediate tap of the indicator on the actual LVGL canvas.
            assert panel.service.demo and panel.service.state()["homed"]
            canvas = panel.touch.canvas
            x, y = int(636 * panel.touch.scale), int(540 * panel.touch.scale)
            for action in ("<ButtonPress-1>", "<ButtonRelease-1>"):
                canvas.event_generate(action, x=x, y=y)
            root.after(550, check_state)

        def check_state():
            base = "http://127.0.0.1:" + str(panel.service.port)
            client = CloudClient(base, panel.service.pairing())
            assert client.state["demo"] and client.state["light"] == 1
            assert client.request("/photo?t=" + str(client.state["photo"])) == panel.service.photo
            Path("station_test_ok.txt").write_text(
                "OK LVGL -> HTTP LED + JPEG " + str(panel.service.port), encoding="ascii"
            )
            root.title("Station test OK")
            root.after(2500, panel.close)

        def report(*args):
            import traceback

            Path("station_test_error.txt").write_text(traceback.format_exc(), encoding="utf8")
            panel.close()

        root.report_callback_exception = report
        root.after(1200, check)
    root.mainloop()
