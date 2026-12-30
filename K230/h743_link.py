"""CanMV UART framing for 320 × 240 coordinates and on-demand baseline JPEGs."""

import struct

MAX_JPEG_BYTES = 48 * 1024
UART_BLOCK_BYTES = 256


def crc(data):
    c = 0xFFFF
    for b in data:
        c ^= b
        for _ in range(8):
            c = (c >> 1) ^ (0xA001 if c & 1 else 0)
    return struct.pack("<H", c)


def write_all(uart, raw):
    # CanMV UART.write can return a partial count. Never resend a committed prefix.
    while raw:
        n = uart.write(raw)
        if not isinstance(n, int) or n <= 0 or n > len(raw):
            return False
        raw = raw[n:]
    return True


pending = b""


def service(uart, xy, get_jpeg):
    global pending
    if uart.any():
        pending = (pending + (uart.read() or b""))[-32:]
    if b"SNAP\n" in pending:
        pending = b""
        data = get_jpeg()
        if data and len(data) <= MAX_JPEG_BYTES:
            head = b"JP" + struct.pack("<H", len(data))
            if not write_all(uart, head + crc(head)):
                return
            for offset in range(0, len(data), UART_BLOCK_BYTES):
                if not write_all(uart, data[offset : offset + UART_BLOCK_BYTES]):
                    return
            write_all(uart, crc(data))
            return
    if not xy or not (0 <= xy[0] < 320 and 0 <= xy[1] < 240):
        xy = (65535, 65535)
    data = struct.pack("<BBHH", 0xA5, 0x5A, int(xy[0]), int(xy[1]))
    write_all(uart, data + crc(data))
