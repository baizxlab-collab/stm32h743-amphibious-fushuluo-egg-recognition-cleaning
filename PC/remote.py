"""Authenticated readback for a real station. Do not follow redirects carrying login data."""

import http.cookiejar as cookies
import json
import threading
import time
import urllib.request as http
from http.client import HTTPException
from urllib.parse import urlsplit

from PIL import Image


class StopRedirect(http.HTTPRedirectHandler):
    def redirect_request(self, *args, **kw):
        return None


class CloudClient:
    def __init__(self, base, key):
        parts = urlsplit(base)
        if (
            not parts.hostname
            or parts.username
            or parts.password
            or parts.fragment
            or parts.query
            or parts.path not in ("", "/")
            or (
                parts.scheme != "https"
                and not (parts.scheme == "http" and parts.hostname == "127.0.0.1")
            )
        ):
            raise ValueError("请填写 HTTPS 根地址，或本机 http://127.0.0.1:端口")
        self.base = base.rstrip("/")
        self.opener = http.build_opener(
            http.ProxyHandler({}), StopRedirect(), http.HTTPCookieProcessor(cookies.CookieJar())
        )
        self.request("/login", {"token": key})
        self.state = json.loads(self.request("/state"))
        if not isinstance(self.state, dict):
            raise ValueError("云端设备状态格式异常")
        self.photo_at = 0

    def request(self, route, body=None):
        raw = json.dumps(body).encode() if body is not None else None
        req = http.Request(
            self.base + route,
            data=raw,
            headers={"Content-Type": "application/json", "X-Station": "ui"},
        )
        with self.opener.open(req, timeout=1.5) as resp:
            data = resp.read(300001)
            if len(data) > 300000:
                raise ValueError("response too large")
            return data

    def copy_photo(self, local, s):
        if not s["photo"] or s["photo"] == self.photo_at:
            return
        data = self.request("/photo?t=" + str(s["photo"]))
        source = s.get("source")
        if source not in ("demo", "test", "l610"):
            source = "l610"
        local.accept_photo(data, s.get("photo_id", 0), stamp=s["photo"], source=source)
        self.photo_at = s["photo"]

    def pictures(self, local):
        # Keep large downloads off the motion command path. A serial station can
        # attach this worker alone without forwarding commands to the cloud.
        while not local.done.is_set():
            try:
                self.copy_photo(local, json.loads(self.request("/state")))
            except (
                OSError,
                HTTPException,
                ValueError,
                KeyError,
                TypeError,
                Image.DecompressionBombError,
            ):
                pass  # A newer frame may have replaced this one. Read the next status.
            local.done.wait(0.45)

    def mirror(self, local):
        from urllib.error import HTTPError

        from device import OPS, frame

        commands = {frame(op): op for op in OPS}
        threading.Thread(target=self.pictures, args=(local,), daemon=True).start()
        while not local.done.is_set():
            try:
                started = time.monotonic()
                s = json.loads(self.request("/state"))
                age = (s.get("age") or 0) + time.monotonic() - started
                if s["online"] and age < 1.5 and not s["demo"]:
                    cmd = local.exchange(s, age)
                    if cmd:
                        self.request("/command", {"op": commands[cmd]})
                else:
                    with local.lock:
                        local.last = 0
                        local.pending = None
            except HTTPError as exc:
                local.note("云端拒绝请求，HTTP " + str(exc.code))
                with local.lock:
                    local.pending = None
            except (OSError, HTTPException, ValueError, KeyError, TypeError):
                with local.lock:
                    local.pending = None
                    local.last = 0
            local.done.wait(0.12)
