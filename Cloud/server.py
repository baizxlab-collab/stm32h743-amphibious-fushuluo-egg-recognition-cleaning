"""Single-device development server. Transport and simulator share the exchange state machine."""

import io
import math
import os
import secrets
import sys
import threading
import time
from collections import deque
from pathlib import Path

from device import (
    HOME,
    MODES,
    NAMES,
    OPS,
    allowed,
    aux_label,
    frame,
    guidance,
    photo_status,
    telemetry,
)
from flask import Flask, Response, abort, jsonify, request, send_from_directory, session
from flask_socketio import SocketIO
from PIL import Image, ImageDraw, ImageFont
from waitress import create_server

ROOT = (
    Path(sys._MEIPASS) / "Cloud"
    if getattr(sys, "frozen", False)
    else Path(__file__).resolve().parent
)


class Station:
    def __init__(self, demo=True, user=None, device=None, image=None, *, serial=False):
        self.demo, self.serial = demo, serial
        self.needs_key = not demo and not serial
        self.user = user or secrets.token_urlsafe(24)
        self.device = device or secrets.token_urlsafe(32)
        self.image_key = image or secrets.token_urlsafe(32)
        self.lock = threading.RLock()
        self.last = self.stamp = 0
        self.data = telemetry(
            {
                "mode": 0,
                "mm": 0,
                "light": 0,
                "rpm": 0,
                "out": 0,
                "fault": 0,
                "target": 0,
                "disinfection": 0,
                "disinfection_capable": int(demo),
            }
        )
        self.samples = deque(maxlen=90)
        self.log = deque(maxlen=30)
        self.photo, self.photo_id, self.source = None, 0, ""
        self.dimensions = (0, 0)
        self.pending = self.server = None
        self.done = threading.Event()
        self.pair_token = ""
        self.pair_until = 0
        self.note("本机模拟已启动" if demo else "等待硬件上报")
        self.routes()

    def note(self, msg):
        with self.lock:
            self.log.appendleft([time.strftime("%H:%M:%S"), msg])

    def pairing(self):
        with self.lock:
            self.pair_token = secrets.token_urlsafe(18)
            self.pair_until = time.monotonic() + 120
            return self.pair_token

    def state(self):
        with self.lock:
            age = time.monotonic() - self.last
            online = bool(self.last and age < 1.5)
            d = self.data
            return dict(
                d,
                demo=self.demo,
                serial=self.serial,
                online=online,
                photo=self.stamp,
                photo_id=self.photo_id,
                source=self.source,
                photo_size=len(self.photo or b""),
                photo_width=self.dimensions[0],
                photo_height=self.dimensions[1],
                photo_age_ms=max(0, int(time.time() * 1000) - self.stamp) if self.stamp else 0,
                photo_status=photo_status(d, self.stamp, self.photo_id, self.source),
                age=round(age, 2) if self.last else None,
                samples=list(self.samples),
                log=list(self.log)[:10],
                label=MODES[d["mode"]],
                aux_label=aux_label(d, self.demo),
                home_label=HOME[d["home"]],
                can=allowed(d, online, self.demo, self.needs_key),
                hint=guidance(d, online, self.demo, self.needs_key),
            )

    def command(self, op):
        if not isinstance(op, str) or op not in OPS:
            return False
        with self.lock:
            now = time.monotonic()
            online = bool(self.last and now - self.last < 1.5)
            if not allowed(self.data, online, self.demo, self.needs_key)[op]:
                return False
            # A late pointer-up or a second client must never downgrade a HALT.
            priority = {"stop": 3, "normal_stop": 2, "disinfect_off": 1}
            if self.pending and now < self.pending[1]:
                old = self.pending[0]
                if old == op and op in priority:
                    return True
                if priority.get(op, 0) <= priority.get(old, 0) and not (old == op == "run"):
                    return False
            if op != "run" or self.data["mode"] == 0:
                self.note("请求" + NAMES[op])
            # HOME has a short dispatch lifetime, independent of its mechanical timeout.
            self.pending = (op, now + (2.0 if op in priority else 0.45))
            return True

    def exchange(self, raw, age=0):
        d = telemetry(raw)
        with self.lock:
            now = time.monotonic()
            if d["mode"] != self.data["mode"]:
                self.note("设备进入" + MODES[d["mode"]])
            if d["home"] != self.data["home"]:
                self.note("水平轴" + HOME[d["home"]])
            if d["light"] != self.data["light"]:
                self.note("指示灯已" + ("开启" if d["light"] else "关闭"))
            if d["disinfection"] != self.data["disinfection"]:
                self.note("消杀输出已" + ("开启" if d["disinfection"] else "关闭"))
            if d["upload_state"] == 4 and self.data["upload_state"] != 4:
                self.note("抓拍失败，请检查图像通道")
            self.data = d
            self.last = now - age
            self.samples.append(d["mm"])
            order, self.pending = self.pending, None
            if order:
                op, expires = order
                if now < expires and allowed(d, age < 1.5, self.demo, self.needs_key)[op]:
                    return frame(op)
                self.note(NAMES[op] + "未下发，指令过期或设备状态已变化")
            return b""

    def accept_photo(self, data, capture_id=0, *, stamp=None, source=None):
        if (
            not data
            or len(data) > 262144
            or not data.endswith(b"\xff\xd9")
            or type(capture_id) is not int
            or not 0 <= capture_id <= 0xFFFFFFFF
        ):
            raise ValueError("invalid photo")
        with Image.open(io.BytesIO(data), formats=["JPEG"]) as im:
            if im.width > 1920 or im.height > 1080:
                raise ValueError("oversized image")
            im.load()
            dimensions = im.size
            if stamp is None:
                # Discard metadata, including location, before serving the preview.
                clean = io.BytesIO()
                im.convert("RGB").save(clean, "JPEG", quality=91)
                data = clean.getvalue()
        if len(data) > 262144:
            raise ValueError("oversized preview")
        with self.lock:
            if stamp is not None and (type(stamp) is not int or stamp <= 0):
                raise ValueError("invalid timestamp")
            self.photo = data
            self.stamp = (
                stamp if stamp is not None else max(self.stamp + 1, int(time.time() * 1000))
            )
            self.dimensions = dimensions
            self.photo_id = capture_id
            self.source = source or ("demo" if self.demo else "l610")
            self.note(
                {"demo": "已更新模拟示意图", "test": "已载入本地测试图"}.get(
                    self.source, "图像通道收到 JPEG"
                )
                + f"  {dimensions[0]} × {dimensions[1]}"
            )

    def routes(self):
        app = self.app = Flask(__name__, static_folder=None)
        app.config.update(
            SECRET_KEY=secrets.token_hex(32),
            SESSION_COOKIE_NAME="station_" + secrets.token_hex(6),
            MAX_CONTENT_LENGTH=270000,
            SESSION_COOKIE_SAMESITE="Strict",
            SESSION_COOKIE_HTTPONLY=True,
        )
        io_server = self.io = SocketIO(
            app, async_mode="threading", logger=False, engineio_logger=False, allow_upgrades=False
        )
        from werkzeug.exceptions import HTTPException

        @app.errorhandler(HTTPException)
        def error(exc):
            return jsonify(error=exc.name), exc.code

        def ui():
            if not session.get("ok"):
                abort(401)
            if request.method == "POST" and request.headers.get("X-Station") != "ui":
                abort(403)

        def machine(key):
            if (
                self.demo
                or self.serial
                or not secrets.compare_digest(
                    request.headers.get("Authorization", "").encode(), ("Bearer " + key).encode()
                )
            ):
                abort(403)

        @app.after_request
        def secure(r):
            r.headers["Cache-Control"] = "no-store"
            r.headers["X-Content-Type-Options"] = "nosniff"
            r.headers["X-Frame-Options"] = "DENY"
            r.headers["Referrer-Policy"] = "no-referrer"
            return r

        @app.get("/")
        def home():
            return send_from_directory(ROOT, "index.html")

        @app.get("/assets/<name>")
        def static_file(name):
            if name not in ["style.css", "app.js", "socket.io.min.js"]:
                abort(404)
            return send_from_directory(ROOT, name)

        @app.post("/login")
        def login():
            if request.headers.get("X-Station") != "ui":
                abort(403)
            body = request.get_json(silent=True)
            token = body.get("token", "") if isinstance(body, dict) else ""
            if not isinstance(token, str) or not token:
                abort(403)
            with self.lock:
                if (
                    self.pair_token
                    and time.monotonic() < self.pair_until
                    and secrets.compare_digest(token.encode(), self.pair_token.encode())
                ):
                    self.pair_token = ""
                    session["owner"] = False
                elif secrets.compare_digest(token.encode(), self.user.encode()):
                    session["owner"] = True
                else:
                    abort(403)
            session["ok"] = True
            return "", 204

        @io_server.on("connect")
        def connect(auth=None):
            return bool(session.get("ok"))

        @app.post("/pair")
        def pair():
            ui()
            if not session.get("owner") or self.serial:
                abort(403)
            return jsonify(token=self.pairing(), expires_in=120)

        @app.get("/state")
        def state():
            ui()
            return jsonify(self.state())

        @app.post("/command")
        def cmd():
            ui()
            d = request.get_json(silent=True)
            if not isinstance(d, dict) or set(d) != {"op"} or not self.command(d["op"]):
                abort(409)
            return "", 202

        @app.get("/photo")
        def photo():
            ui()
            with self.lock:
                if not self.photo:
                    abort(404)
                if "t" in request.args and request.args["t"] != str(self.stamp):
                    abort(409)
                return Response(self.photo, mimetype="image/jpeg")

        @app.post("/v1/exchange")
        def telemetry():
            machine(self.device)
            try:
                cmd = self.exchange(request.get_json(silent=True))
            except ValueError:
                abort(400)
            return Response(cmd, mimetype="application/octet-stream")

        @app.post("/v1/image")
        def upload():
            machine(self.image_key)
            if request.mimetype != "image/jpeg":
                abort(415)
            try:
                value = request.headers.get("X-Capture-Id", "0")
                if len(value) > 10 or not value.isdecimal():
                    abort(400)
                self.accept_photo(request.get_data(), int(value))
            except (ValueError, OSError, Image.DecompressionBombError):
                abort(400)
            return "", 201

    def publish(self):
        while not self.done.wait(0.3):
            self.io.emit("status", self.state())

    def start(self, host="127.0.0.1", port=0):
        self.server = create_server(
            self.app,
            host=host,
            port=port,
            threads=12,
            max_request_body_size=280000,
            channel_timeout=40,
        )
        self.port = self.server.effective_port
        for fn in [self.server.run, self.publish] + ([self.simulate] if self.demo else []):
            threading.Thread(target=fn, daemon=True).start()

    def simulation_image(self, phase, capture=0):
        # Schematic from simulated range samples. Never used as live camera evidence.
        im = Image.new("RGB", (900, 470), "#092c30")
        dr = ImageDraw.Draw(im)
        for x in range(0, 900, 36):
            dr.line((x, 0, x, 470), fill="#113b3e")
        for y in range(0, 470, 36):
            dr.line((0, y, 900, y), fill="#113b3e")
        for r in [90, 180, 270, 360, 450]:
            dr.arc((450 - r, 440 - r, 450 + r, 440 + r), 195, 345, "#336365", 2)
        for i in range(-4, 5):
            a = math.radians(15 * i)
            dr.line((450, 440, 450 + 475 * math.sin(a), 440 - 475 * math.cos(a)), fill="#336365")
        for i in range(-63, 64):
            a = math.radians(i)
            r = (
                285
                + 42 * math.sin(i * 0.1 + phase)
                + 32 * math.cos(i * 0.18)
                - 90 * math.exp(-((i - 16) ** 2) / 65)
            )
            x, y = 450 + r * math.sin(a), 440 - r * math.cos(a)
            dr.line((450, 440, x, y), fill="#1b5953")
            dr.ellipse((x - 3, y - 3, x + 3, y + 3), fill="#ebbc6e" if r < 220 else "#6ceac0")
        dr.polygon([(450, 384), (430, 434), (450, 425), (470, 434)], fill="#ecfff8")
        dr.text(
            (25, 23), "SIM   /   RANGE PROFILE", font=ImageFont.load_default(22), fill="#a2d6cc"
        )
        dr.text(
            (724, 23), time.strftime("%H:%M:%S"), font=ImageFont.load_default(22), fill="#a2d6cc"
        )
        buf = io.BytesIO()
        # Fit the LCD decoder's 1/2 scale exactly across its 320px preview.
        im.resize((640, 334), Image.Resampling.LANCZOS).save(buf, "JPEG", quality=90)
        self.accept_photo(buf.getvalue(), capture)

    def simulate(self):
        # Time-based UI demonstration. Never send simulated data to a serial device.
        start_home = start = time.monotonic()
        light = mode = lease = upload = capture = next_photo = disinfection = 0
        disinfect_until = pause_until = 0
        homing, home, home_ms = True, 1, 0
        self.simulation_image(0)
        while not self.done.wait(0.10):
            t = time.monotonic()
            phase = t - start
            mm = int(
                645
                + 250 * math.cos(phase * 0.45)
                + 120 * math.sin(phase * 1.3)
                + 65 * math.cos(phase * 1.73)
            )
            if homing:
                home_ms = int((t - start_home) * 1000)
                if home_ms >= 1300:
                    home, homing = 3, False
                elif home_ms >= 900:
                    home = 2
            if mode in (1, 2):
                mode = 5 if t >= lease or mm <= 120 else 2 if mm <= 250 else 1
            if next_photo:
                if t >= next_photo:
                    self.simulation_image(phase, capture)
                    next_photo = upload = 0
                elif next_photo - t < 0.55:
                    upload = 3
            if disinfection and (t >= disinfect_until or mode or home != 3 or mm <= 250 or upload):
                disinfection = 0
            cmd = self.exchange(
                {
                    "mode": mode,
                    "mm": mm,
                    "light": light,
                    "rpm": 20 if mode in (1, 2) else 0,
                    "out": 0,
                    "fault": 0,
                    "target": 0,
                    "disinfection": disinfection,
                    "disinfection_capable": 1,
                    "run_blocked": int(t < pause_until),
                    "home": home,
                    "home_ms": home_ms,
                    "hall": int(home in (2, 3)),
                    "home_error": 5 if home == 4 else 0,
                    "upload_state": upload,
                    "capture_id": capture,
                }
            )
            if not cmd:
                continue
            if cmd[2] == 0x10:
                mode = 5
                lease = disinfection = 0
                if homing:
                    homing, home = False, 4
            elif cmd[2] == 0x11:
                mode = 0
            elif cmd[2] == 0x12:
                mode, lease = 1, t + 0.75
            elif cmd[2] == 0x15:
                mode = lease = disinfection = 0
                pause_until = t + 0.75
                if homing:
                    homing, home, home_ms = False, 0, 0
            elif cmd[2] == 1:
                light = cmd[4]
            elif cmd[2] == 0x13:
                capture += 1
                next_photo, upload = t + 1, 1
            elif cmd[2] == 0x14:
                home, start_home, homing, home_ms = 1, t, True, 0
            elif cmd[2] == 0x16:
                disinfection = cmd[4]
                disinfect_until = t + 2.0 if disinfection else 0


if __name__ == "__main__":
    # Server mode: no default passwords or external endpoints.
    keys = [os.environ.get(k, "") for k in ["STATION_USER", "STATION_DEVICE", "STATION_IMAGE"]]
    if min(map(len, keys)) < 24 or len(set(keys)) != 3:
        raise SystemExit(
            "Set three unique STATION_USER, STATION_DEVICE and STATION_IMAGE secrets (24+ characters)."
        )
    service = Station(False, *keys)
    service.start(os.getenv("STATION_BIND", "127.0.0.1"), int(os.getenv("STATION_PORT", "8787")))
    service.done.wait()
