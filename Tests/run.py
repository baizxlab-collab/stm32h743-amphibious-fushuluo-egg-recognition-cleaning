"""Run in a temporary directory using native GCC and dependencies in Cloud/requirements.txt."""

import os
import subprocess
import sys
import tempfile
from pathlib import Path

here = Path(__file__).resolve().parent
root = here.parent
a = root / "01_H743"
os.environ["PYTHONDONTWRITEBYTECODE"] = "1"
cc = os.getenv("CC", "gcc")
flags = [
    cc,
    "-std=c11",
    "-Wall",
    "-Wextra",
    "-Werror",
    "-I" + str(here),
]
flags += [
    "-I" + str(a / d) for d in ["App", "Protocol", "UartRx", "Network", "Motor", "Load", "Display"]
]
protocol = [a / "Protocol/protocol.c", a / "Protocol/protocol_parser.c"]
with tempfile.TemporaryDirectory() as temp:
    tmp = Path(temp)

    def run(*args):
        subprocess.run(args, cwd=tmp, check=True)

    run(sys.executable, here / "cloud_test.py")
    run(
        *flags,
        here / "unit.c",
        a / "App/motion.c",
        a / "UartRx/ring_buffer.c",
        a / "Motor/zdt_motor.c",
        *protocol,
        "-o",
        tmp / "unit.exe",
    )
    run(tmp / "unit.exe")
    run(
        *flags,
        here / "home_test.c",
        a / "App/gimbal_home.c",
        a / "App/controls.c",
        "-o",
        tmp / "home.exe",
    )
    run(tmp / "home.exe")
    run(
        *flags,
        here / "controls_test.c",
        a / "App/controls.c",
        "-o",
        tmp / "controls.exe",
    )
    run(tmp / "controls.exe")
    run(
        flags[0],
        "-I" + str(here / "TaskMock"),
        *flags[1:],
        "-DROBOT_MOTOR_OUTPUT=1",
        here / "stop_test.c",
        a / "App/controls.c",
        a / "App/gimbal_home.c",
        a / "App/motion.c",
        *protocol,
        "-o",
        tmp / "stop.exe",
    )
    run(tmp / "stop.exe")
    modem = [a / "Network" / name for name in ("l610.c", "l610_at.c", "l610_port.c")]
    board = here / "link_mock.c"
    for switch in [[], ["-DROBOT_DISINFECTION_OUTPUT=1"]]:
        target = tmp / ("link_bench.exe" if switch else "link_safe.exe")
        run(
            *flags,
            *switch,
            "-include",
            here / "link_config.h",
            here / "link_test.c",
            board,
            *modem,
            a / "Network/camera.c",
            a / "Network/uplink.c",
            a / "Load/aux_lamp.c",
            *protocol,
            "-o",
            target,
        )
        run(target)
    for test_config in (False, True):
        target = tmp / ("modem.exe" if test_config else "unconfigured.exe")
        defines = ["-include", here / "link_config.h"] if test_config else ["-DL610_TEST=1"]
        run(*flags, *defines, here / "modem_test.c", board, *modem, "-o", target)
        run(target)
    run(sys.executable, here / "replay.py")
    sdk = a / "ThirdParty"
    jpeg = sdk / "lvgl/src/extra/libs/sjpg/tjpgd.c"
    run(
        *flags,
        "-DLV_CONF_INCLUDE_SIMPLE",
        "-I" + str(sdk / "lvgl"),
        here / "preview_test.c",
        a / "Display/preview.c",
        jpeg,
        "-o",
        tmp / "preview.exe",
    )
    run(tmp / "preview.exe")
