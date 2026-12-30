import io
import json
import socket
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "Cloud"))
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "PC"))
from device import frame
from PIL import Image
from remote import CloudClient
from server import Station
from station import Panel

s = Station(False, image="test-only-not-for-production")
s.start()
raw = Path("captured.http").read_bytes()
with socket.create_connection(("127.0.0.1", s.port), timeout=3) as c:
    c.sendall(raw)
    status = c.recv(2048)
    assert b" 201 " in status, status
    print("PASS captured C L610 output -> HTTP", status.splitlines()[0])
ui = CloudClient("http://127.0.0.1:" + str(s.port), s.user)
assert Image.open(io.BytesIO(ui.request("/photo"))).size == (320, 240)
d = json.loads(Path("telemetry.json").read_text())
assert not s.exchange(d)
state = json.loads(ui.request("/state"))
assert state["capture_id"] == state["photo_id"] != 0
assert d["modem_error"] == state["modem_error"] == 0
assert state["photo_status"] == "服务器已收图" and state["sent_ms"] == 0xFFFFFFFF
assert state["photo_size"] == len(ui.request("/photo"))
assert s.state()["can"]["snapshot"] and s.command("snapshot")


class SerialLoop:
    is_open = True
    reply = b""

    def read_until(self, terminator, limit):
        assert terminator == b"\n" and limit >= 448
        self.is_open = False
        return Path("telemetry.json").read_bytes()

    def write(self, data):
        self.reply = data


port = SerialLoop()
Panel.receive(port, s)
assert port.reply == frame("snapshot")
print("PASS full-length serial telemetry -> PC -> snapshot command")
s.exchange(dict(d, capture_id=d["capture_id"] + 1))
assert "尚未确认" in s.state()["photo_status"]
print("PASS C telemetry, PC view, matching capture ID, stale-image protection")
s.done.set()
