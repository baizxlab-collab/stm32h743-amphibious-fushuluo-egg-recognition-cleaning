import io
import json
import sys
import threading
import time
import urllib.error as err
import urllib.request as req
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "Cloud"))
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "PC"))
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "K230"))
import h743_link
from device import allowed, telemetry
from remote import CloudClient
from server import Station, frame

s = Station(False)
s.start()
base = "http://127.0.0.1:" + str(s.port)
local = Station(False)
opener = req.build_opener(req.ProxyHandler({}))
html = opener.open(base + "/").read()
assert b'id="home"' in html and b'id="photoMeta"' in html


def machine(route, data, key):
    binary = isinstance(data, bytes)
    r = req.Request(
        base + "/v1/" + route,
        data=data if binary else json.dumps(data).encode(),
        headers={
            "Authorization": "Bearer " + key,
            "Content-Type": "image/jpeg" if binary else "application/json",
        },
    )
    with opener.open(r, timeout=3) as resp:
        return resp.read()


def refused(code, fn):
    try:
        fn()
    except err.HTTPError as ex:
        assert ex.code == code, (code, ex)
        return
    raise AssertionError(f"expected HTTP {code}, got success")


dct = {"mode": 0, "mm": 715, "rpm": 0, "out": 0, "light": 0, "fault": 0, "target": 0}
refused(401, lambda: opener.open(base + "/state"))
refused(403, lambda: machine("exchange", dct, s.image_key))
refused(400, lambda: machine("exchange", {**dct, "mode": 9}, s.device))
refused(400, lambda: machine("image", b"not an image", s.image_key))
assert not machine("exchange", dct, s.device)
user = CloudClient(base, s.user)
key = json.loads(user.request("/pair", {}))["token"]
phone = CloudClient(base, key)
refused(403, lambda: phone.request("/pair", {}))
refused(403, lambda: CloudClient(base, key))
refused(409, lambda: phone.request("/command", {"op": "mos"}))
phone.request("/command", {"op": "light_on"})
assert machine("exchange", dct, s.device) == frame("light_on") == bytes.fromhex("AA55010001001471")
assert machine("exchange", dct, s.device) == b""
ready = dict(dct, home=3, homed=1, homing=0, home_fault=0, out=1, key1=1)
for error_code, phrase in ((3, "UART4"), (4, "超时"), (7, "SIM"), (9, "网关"), (10, "分包")):
    report = dict(ready, upload_state=4, photo_error=5, modem_error=error_code)
    assert not machine("exchange", report, s.device)
    assert phrase in json.loads(phone.request("/state"))["photo_status"]
refused(400, lambda: machine("exchange", dict(ready, modem_error=11), s.device))
assert telemetry(ready)["modem_error"] == 0
print("PASS L610 diagnostics and compatibility with legacy telemetry")
assert machine("exchange", ready, s.device) == b""
phone.request("/command", {"op": "home"})
assert machine("exchange", ready, s.device) == frame("home") == bytes.fromhex("AA551400000011ED")
safe = dict(ready, disinfection_capable=1)
refused(409, lambda: phone.request("/command", {"op": "disinfect_on"}))
for change in (
    {"key1": 0},
    {"out": 0},
    {"mm": 250},
    {"upload_state": 1},
    {"mode": 1},
    {"disinfection": 1},
    {"run_blocked": 1, "mm": 0},
):
    report = telemetry(dict(safe, **change))
    for remote in (True, False):
        assert not allowed(report, True, False, remote)["disinfect_on"]
assert machine("exchange", safe, s.device) == b""
phone.request("/command", {"op": "disinfect_on"})
assert (
    machine("exchange", safe, s.device)
    == frame("disinfect_on")
    == bytes.fromhex("AA551600010011C5")
)
assert machine("exchange", dict(safe, disinfection=1), s.device) == b""
for op in ("disinfect_on", "run", "snapshot", "home"):
    refused(409, lambda op=op: phone.request("/command", {"op": op}))
phone.request("/command", {"op": "disinfect_off"})
assert machine("exchange", dict(safe, disinfection=1), s.device) == frame("disinfect_off")
phone.request("/command", {"op": "normal_stop"})
assert machine("exchange", dict(safe, mode=1, rpm=20), s.device) == frame("normal_stop")
busy = dict(ready, home=1, homed=0, homing=1)
assert not machine("exchange", busy, s.device)
for op in ("run", "snapshot", "home", "reset", "disinfect_on"):
    refused(409, lambda op=op: phone.request("/command", {"op": op}))
refused(400, lambda: machine("exchange", dict(busy, homed=1), s.device))
for changed in [
    {"key1": 0},
    {"mm": 120},
    {"out": 0},
    {"upload_state": 3},
    {"mode": 5},
    {"home": 4, "home_fault": 1, "homed": 0, "home_error": 2},
]:
    assert not machine("exchange", dict(ready, **changed), s.device)
    refused(409, lambda: phone.request("/command", {"op": "run"}))
assert not machine("exchange", ready, s.device)
phone.request("/command", {"op": "run"})
assert not machine("exchange", busy, s.device)
assert not machine("exchange", ready, s.device)
phone.request("/command", {"op": "run"})
time.sleep(0.53)
assert machine("exchange", dct, s.device) == b""
phone.request("/command", {"op": "stop"})
refused(409, lambda: phone.request("/command", {"op": "normal_stop"}))
refused(409, lambda: phone.request("/command", {"op": "run"}))
assert machine("exchange", dct, s.device) == frame("stop")
print("PASS role / malformed JPEG / one-time pairing / command expiry and priority")
buf = io.BytesIO()
card = Image.new("RGB", (320, 240), "#15383f")
draw = ImageDraw.Draw(card)
draw.text((16, 13), "JPEG   /   LINK TEST", fill="white", font=ImageFont.load_default(18))
draw.text((237, 17), "320 x 240", fill="#abd7d6", font=ImageFont.load_default(13))
for i, color in enumerate(
    ["#eeeeee", "#efe589", "#54dbd0", "#39b290", "#d286cb", "#e76856", "#4271a3", "#142a39"]
):
    draw.rectangle((i * 40, 52, i * 40 + 39, 172), fill=color)
    draw.rectangle((i * 40, 173, i * 40 + 39, 190), fill=(255 - 35 * i,) * 3)
draw.text(
    (16, 205),
    "K230     /     H743     /     L610     /     SIM",
    fill="#c7e5dc",
    font=ImageFont.load_default(15),
)
card.save(buf, format="JPEG", quality=90)
jpg = buf.getvalue()


class UART:
    out = bytearray()

    def any(self):
        return True

    def read(self):
        return b"SNAP\n"

    def write(self, data):
        # Deliberate short serial writes.
        n = min(37, len(data))
        self.out.extend(data[:n])
        return n


class BrokenPort:
    def write(self, data):
        return -1


assert not h743_link.write_all(BrokenPort(), b"123")
uart = UART()
h743_link.service(uart, None, lambda: jpg)
assert uart.out[:2] == b"JP" and uart.out[6:-2] == jpg and uart.out[-2:] == h743_link.crc(jpg)
Path("testframe.bin").write_bytes(uart.out)
machine("image", jpg, s.image_key)
assert Image.open(io.BytesIO(phone.request("/photo"))).size == (320, 240)
assert s.state()["photo_size"] == len(s.photo) and s.state()["source"] == "l610"
assert s.state()["photo_width"] == 320 and s.state()["photo_height"] == 240
assert not machine("exchange", dict(dct, mode=5), s.device)
t = threading.Thread(target=user.mirror, args=(local,), daemon=True)
t.start()
time.sleep(0.5)
assert local.photo and local.state()["mm"] == 715
assert local.command("reset")
time.sleep(0.29)
assert machine("exchange", dict(dct, mode=5), s.device) == frame("reset")
print("PASS K230 framing / HTTP JPEG / PC cloud mirror / mobile status / reset")
local.done.set()
s.done.set()
t.join(1)
