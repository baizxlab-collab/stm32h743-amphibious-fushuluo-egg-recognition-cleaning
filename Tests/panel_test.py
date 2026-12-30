"""Drive the real LVGL input callback with deterministic touches on the host."""

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "Cloud"))
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "PC"))
from device import OPS, allowed, frame, telemetry
from touchscreen import Display, library_path

panel = Display(Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else library_path())
clock = 0
ready = {
    "mode": 0,
    "mm": 600,
    "rpm": 0,
    "light": 0,
    "out": 0,
    "fault": 0,
    "target": 0,
    "home": 3,
    "home_ms": 1300,
    "hall": 1,
    "disinfection_capable": 1,
}
ops = ("run", "normal_stop", "stop", "reset", "home", "disinfect_on", "light_on", "snapshot")


def point(i):
    return (138 + 249 * (i % 4), 448 + 92 * (i // 4))


def advance(s, pos=(-1, -1), cycles=1):
    global clock
    sent = []
    for _ in range(cycles):
        clock += 20
        op = panel.tick(s, clock, pos)
        if op:
            sent.append(op)
    return sent


for delta in [
    {},
    {"mode": 1, "rpm": 20},
    {"home": 1, "hall": 0},
    {"home": 4, "home_error": 5},
    {"mode": 5},
    {"mode": 6, "fault": 1},
    {"upload_state": 3},
    {"mm": 250},
    {"mm": 120},
    {"mm": 0},
    {"run_blocked": 1},
    {"light": 1, "disinfection": 1},
]:
    s = dict(telemetry(dict(ready, **delta)), demo=True)
    assert not advance(s, cycles=7)
    enabled = allowed(s, True, True, False)
    for i, name in enumerate(ops):
        if i == 5 and s["disinfection"]:
            name = "disinfect_off"
        if i == 6 and s["light"]:
            name = "light_off"
        sent = advance(s, point(i), 2)
        assert sent == ([name] if enabled[name] else []), (delta, name, sent)
        if sent:
            assert frame(sent[0])[2:6] == bytes([OPS[name][0], 0, OPS[name][1], 0])
        released = advance(s, cycles=2)
        assert released == (["normal_stop"] if sent == ["run"] else []), (delta, released)
    assert panel.image().size == (1024, 600)
print("PASS LVGL eight keys x 12 states agree with server including both toggles")
s = dict(telemetry(ready), demo=True)
advance(s, cycles=8)
assert advance(s, point(0), 23) == ["run"] * 3
assert advance(s, point(5), 4) == ["normal_stop"]
assert not advance(s, point(4), 4)
advance(s, cycles=4)
assert advance(s, point(0), 2) == ["run"]
assert not advance(dict(s, run_blocked=1), point(0), 12)
assert not advance(s, point(0), 14)
advance(s, cycles=3)
assert advance(s, point(0), 1) == ["run"]
assert advance(s, cycles=3) == ["normal_stop"]
try:
    panel.tick(dict(s, demo=False), clock, point(5))
    raise AssertionError("host must not accept hardware")
except ValueError:
    pass
print("PASS LVGL press, 200 ms renewals, drag out, remote stop, release, no hardware binding")
