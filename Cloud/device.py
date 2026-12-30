"""Wire protocol and operator-facing status shared by the PC and the web UI."""

MODES = ["待机", "巡航", "避障", "跟踪", "稳定", "已急停", "故障"]
HOME = ["待回零", "寻找零点", "确认零点", "已回零", "回零中断", "退出磁区", "确认退出"]
HOME_ERRORS = [
    "",
    "未找到磁铁，请检查方向和行程",
    "霍尔持续触发，请检查接线及磁铁位置",
    "霍尔信号不稳定",
    "驱动器未确认动作",
    "已中止，请重新回零",
]
PHOTO_ERRORS = [
    "",
    "相机超时，请检查 K230",
    "图像校验失败，请重拍",
    "相机串口异常",
    "请先配置 L610 的 APN、网关和上传令牌",
    "模组发送失败，请检查网络",
]
# Numeric order matches L610Result in Network/l610.h.
MODEM_ERRORS = (
    "",
    "照片格式或长度无效",
    "请先配置 L610 的 APN、网关和上传令牌",
    "L610 串口异常，请检查 UART4",
    "L610 应答超时",
    "L610 应答格式异常",
    "L610 拒绝 AT 指令",
    "SIM 卡未就绪",
    "L610 未获取网络地址",
    "L610 无法连接图像网关",
    "L610 分包发送失败",
)
OPS = {
    "stop": (0x10, 0),
    "normal_stop": (0x15, 0),
    "reset": (0x11, 0),
    "run": (0x12, 20),
    "light_on": (1, 1),
    "light_off": (1, 0),
    "snapshot": (0x13, 0),
    "home": (0x14, 0),
    "disinfect_on": (0x16, 1),
    "disinfect_off": (0x16, 0),
}
NAMES = {
    "stop": "急停",
    "normal_stop": "停止运行",
    "reset": "复位",
    "run": "巡航",
    "light_on": "开灯",
    "light_off": "关灯",
    "snapshot": "抓拍",
    "home": "云台回正",
    "disinfect_on": "开启消杀输出",
    "disinfect_off": "关闭消杀输出",
}
LIMITS = {
    "mode": 6,
    "mm": 4000,
    "rpm": 60,
    "light": 1,
    "out": 1,
    "fault": 5,
    "disinfection": 1,
    "disinfection_capable": 1,
    "run_blocked": 1,
    "target": 1,
    "home": 6,
    "home_ms": 0xFFFFFFFF,
    "hall": 1,
    "home_error": 5,
    "key1": 1,
    "capture_id": 0xFFFFFFFF,
    "sent_bytes": 49152,
    "sent_ms": 0xFFFFFFFF,
    "upload_state": 4,
    "upload_ok": 1,
    "photo_error": len(PHOTO_ERRORS) - 1,
    "modem_error": len(MODEM_ERRORS) - 1,
}


def frame(op):
    cmd, val = OPS[op]
    raw = bytes((170, 85, cmd, 0, val, 0))
    crc = 65535
    for b in raw:
        crc ^= b
        for _ in range(8):
            crc = (crc >> 1) ^ (0xA001 if crc & 1 else 0)
    return raw + crc.to_bytes(2, "little")


def telemetry(raw):
    # Legacy firmware can report distance, but cannot assert a missing home reference.
    if (
        not isinstance(raw, dict)
        or not {"mode", "mm", "rpm", "light", "out", "fault", "target"} <= raw.keys()
    ):
        raise ValueError("missing telemetry")
    d = {k: raw.get(k, 0) for k in LIMITS}
    for k, upper in LIMITS.items():
        if type(d[k]) is not int or not (-60 if k == "rpm" else 0) <= d[k] <= upper:
            raise ValueError("invalid " + k)
    for k, b in [
        ("homed", d["home"] == 3),
        ("homing", d["home"] in (1, 2, 5, 6)),
        ("home_fault", d["home"] == 4),
    ]:
        if k in raw and (type(raw[k]) is not int or raw[k] != int(b)):
            raise ValueError("inconsistent " + k)
        d[k] = int(b)
    if d["home_error"] and not d["home_fault"]:
        raise ValueError("inconsistent home error")
    return d


def allowed(d, online, demo, needs_key):
    result = {k: False for k in OPS}
    result["stop"] = True
    result["disinfect_off"] = bool(d["disinfection"])
    if not online:
        return result
    result["normal_stop"] = d["mode"] not in (5, 6) and not d["fault"]
    if d["homing"]:
        return result
    if d["mode"] in (5, 6):
        result["reset"] = True
        return result
    if d["fault"]:
        return result
    idle = d["mode"] == 0
    result["light_on"] = result["light_off"] = idle
    if d["disinfection"] or d["upload_state"] in (1, 2, 3):
        return result
    drive = demo or bool(d["out"] and (not needs_key or d["key1"]))
    result["home"] = idle and drive
    result["snapshot"] = idle and not d["home_fault"] and bool(d["homed"] or not d["out"])
    result["run"] = (
        drive and bool(d["homed"]) and not d["run_blocked"] and d["mm"] > (250 if idle else 120)
    )
    result["disinfect_on"] = (
        bool(d["disinfection_capable"])
        and idle
        and drive
        and (demo or bool(d["key1"]))
        and bool(d["homed"])
        and d["mm"] > 250
    )
    return result


def guidance(d, online, demo, needs_key):
    if not online:
        return "等待设备遥测，当前仅可发送急停"
    if d["homing"]:
        return "水平轴回正中，停止后需要重新回正"
    if d["home_fault"]:
        why = HOME_ERRORS[d["home_error"]] or "回零失败"
        return why + ("，先复位" if d["mode"] >= 5 else "，检查后再回零")
    if d["mode"] == 6 or d["fault"]:
        return "电机通信故障，请现场检查后复位"
    if d["mode"] == 5:
        return "急停已锁定，请复位至待机"
    if d["disinfection"]:
        return "消杀测试中，最长 2 秒，可随时关闭"
    if d["upload_state"] in (1, 2, 3):
        return "抓拍传输中，运动和消杀已锁定"
    if not demo and not d["out"]:
        return "电机输出已关闭，可在待机时测试抓拍和指示灯"
    if not d["homed"]:
        return "请先让水平云台回正" + ("，远程操作需按住 KEY1" if needs_key else "")
    if d["mm"] <= 120:
        return "测距无效或距离过近，巡航和消杀已锁定"
    if d["mode"] == 0 and d["mm"] <= 250:
        return "前方距离不足，巡航和消杀已锁定"
    if d["run_blocked"]:
        return "已停止，请松开巡航键"
    if needs_key and not d["key1"]:
        return "远程巡航和回正需现场按住 KEY1"
    if not demo and d["disinfection_capable"] and not d["key1"]:
        return "消杀测试需现场按住 KEY1"
    return "按住巡航，松开即停。急停后需复位。"


def aux_label(d, demo):
    if not demo and d["disinfection_capable"]:
        return "关闭消杀测试" if d["disinfection"] else "开启消杀测试"
    return "关闭激光消杀" if d["disinfection"] else "开启激光消杀"


def photo_status(d, stamp, photo_id, source):
    if d["capture_id"] and d["capture_id"] == photo_id and stamp:
        return (
            "模拟图已更新"
            if source == "demo"
            else "测试图已载入"
            if source == "test"
            else "服务器已收图"
        )
    if d["upload_state"] == 4:
        message = MODEM_ERRORS[d.get("modem_error", 0)] or PHOTO_ERRORS[d["photo_error"]]
        return (message or "本次抓拍失败") + ("，保留上一张" if stamp else "")
    if d["upload_state"] in (1, 2, 3):
        return ("", "等待 K230 图像", "图像已校验", "正在上传")[d["upload_state"]]
    if d["upload_ok"] and d["capture_id"]:
        if d["sent_ms"] > 15000:
            return "模组已发送，服务器尚未确认" + ("，仍显示上一张" if stamp else "")
        return "模组已发送，等待服务器收图"
    if source == "test":
        return "本地测试图"
    if source == "demo":
        return "模拟测距示意"
    return "最近一次收图" if stamp else "等待图像上传"
