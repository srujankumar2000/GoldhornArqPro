#!/usr/bin/env python3
"""
Capture pixel-perfect 390x390 PNG screenshots from Goldhorn Arq Pro over USB-C.

Zero third-party dependencies — uses only Python 3 standard library (termios, zlib, struct).

Usage:
  python3 tools/capture_screenshot.py out.png
  python3 tools/capture_screenshot.py out.png --square
  python3 tools/capture_screenshot.py --port /dev/cu.usbmodem31201 docs/screenshots/master.png
"""

import argparse
import glob
import math
import os
import select
import struct
import sys
import termios
import time
import zlib


def find_serial_port() -> str:
    candidates = sorted(glob.glob("/dev/cu.usbmodem*"))
    if not candidates:
        candidates = sorted(glob.glob("/dev/cu.SLAB_USBtoUART*") + glob.glob("/dev/cu.wchusbserial*"))
    if not candidates:
        raise RuntimeError("No ESP32-S3 USB serial device found (/dev/cu.usbmodem*). Is the T-Encoder Pro plugged in?")
    return candidates[0]


def open_serial_raw(port: str) -> int:
    fd = os.open(port, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    attrs = termios.tcgetattr(fd)
    # Raw 8N1 mode, no echo, no canonical line processing, no flow control
    attrs[0] = 0
    attrs[1] = 0
    attrs[2] = termios.CS8 | termios.CREAD | termios.CLOCAL
    attrs[3] = 0
    attrs[4] = termios.B115200
    attrs[5] = termios.B115200
    attrs[6][termios.VMIN] = 0
    attrs[6][termios.VTIME] = 0
    termios.tcsetattr(fd, termios.TCSANOW, attrs)
    termios.tcflush(fd, termios.TCIOFLUSH)
    return fd


def read_exact(fd: int, n: int, timeout_s: float = 10.0) -> bytes:
    buf = bytearray()
    deadline = time.monotonic() + timeout_s
    while len(buf) < n:
        remaining = deadline - time.monotonic()
        if remaining <= 0:
            raise TimeoutError(f"Timed out after reading {len(buf)}/{n} bytes")
        r, _, _ = select.select([fd], [], [], min(0.25, remaining))
        if not r:
            continue
        chunk = os.read(fd, min(16384, n - len(buf)))
        if chunk:
            buf.extend(chunk)
    return bytes(buf)


def read_line(fd: int, timeout_s: float = 5.0) -> bytes:
    line = bytearray()
    deadline = time.monotonic() + timeout_s
    while True:
        remaining = deadline - time.monotonic()
        if remaining <= 0:
            raise TimeoutError(f"Timed out waiting for line (partial={line!r})")
        r, _, _ = select.select([fd], [], [], min(0.25, remaining))
        if not r:
            continue
        b = os.read(fd, 1)
        if not b:
            continue
        if b == b"\n":
            return bytes(line).rstrip(b"\r")
        line.extend(b)


def write_png(path: str, width: int, height: int, rgba_rows: list[bytes]) -> None:
    def png_chunk(chunk_type: bytes, data: bytes) -> bytes:
        crc = zlib.crc32(chunk_type + data) & 0xFFFFFFFF
        return struct.pack(">I", len(data)) + chunk_type + data + struct.pack(">I", crc)

    raw_scanlines = b"".join(b"\x00" + row for row in rgba_rows)
    ihdr = struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)  # 8-bit RGBA
    idat = zlib.compress(raw_scanlines, level=6)

    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n")
        f.write(png_chunk(b"IHDR", ihdr))
        f.write(png_chunk(b"IDAT", idat))
        f.write(png_chunk(b"IEND", b""))


def rgb565_to_rgba_rows(raw: bytes, width: int, height: int, circular: bool) -> list[bytes]:
    cx = (width - 1) * 0.5
    cy = (height - 1) * 0.5
    radius = min(width, height) * 0.5 - 0.5

    rows: list[bytes] = []
    idx = 0
    for y in range(height):
        row = bytearray(width * 4)
        dy = y - cy
        dy2 = dy * dy
        out_off = 0
        for x in range(width):
            px = raw[idx] | (raw[idx + 1] << 8)
            idx += 2

            r5 = (px >> 11) & 0x1F
            g6 = (px >> 5) & 0x3F
            b5 = px & 0x1F

            r = (r5 << 3) | (r5 >> 2)
            g = (g6 << 2) | (g6 >> 4)
            b = (b5 << 3) | (b5 >> 2)

            if circular:
                dx = x - cx
                dist = math.sqrt(dx * dx + dy2)
                if dist <= radius - 0.75:
                    a = 255
                elif dist >= radius + 0.75:
                    a = 0
                else:
                    a = int(round((radius + 0.75 - dist) / 1.5 * 255.0))
                    a = max(0, min(255, a))
            else:
                a = 255

            row[out_off] = r
            row[out_off + 1] = g
            row[out_off + 2] = b
            row[out_off + 3] = a
            out_off += 4
        rows.append(bytes(row))
    return rows


def capture_once(port: str, out_path: str, circular: bool) -> None:
    fd = open_serial_raw(port)
    try:
        # Drain any pending boot/log lines briefly before requesting capture
        time.sleep(0.08)
        termios.tcflush(fd, termios.TCIFLUSH)

        os.write(fd, b"S")

        # Wait for header: ARQSHOT <w> <h> <bytes>
        width = height = total_bytes = 0
        deadline = time.monotonic() + 5.0
        while time.monotonic() < deadline:
            line = read_line(fd, timeout_s=max(0.2, deadline - time.monotonic()))
            text = line.decode("ascii", errors="ignore").strip()
            if text.startswith("ARQSHOT_ERR"):
                raise RuntimeError(f"Device reported error: {text}")
            if text.startswith("ARQSHOT "):
                parts = text.split()
                if len(parts) == 4:
                    width, height, total_bytes = int(parts[1]), int(parts[2]), int(parts[3])
                    break
        else:
            raise TimeoutError("Did not receive ARQSHOT header — is v0.2.0 screenshot firmware flashed?")

        if total_bytes != width * height * 2:
            raise RuntimeError(f"Unexpected frame byte count: {total_bytes} for {width}x{height}")

        t0 = time.monotonic()
        raw = read_exact(fd, total_bytes, timeout_s=12.0)
        elapsed = time.monotonic() - t0

        # Verify CRC32 trailer
        expected_crc = None
        for _ in range(4):
            trailer = read_line(fd, timeout_s=2.0).decode("ascii", errors="ignore").strip()
            if trailer.startswith("ARQSHOT_END "):
                expected_crc = int(trailer.split()[1], 16)
                break

        actual_crc = zlib.crc32(raw) & 0xFFFFFFFF
        if expected_crc is None:
            raise RuntimeError("Missing ARQSHOT_END trailer")
        if actual_crc != expected_crc:
            raise RuntimeError(f"CRC mismatch: got {actual_crc:08X}, expected {expected_crc:08X}")

        rows = rgb565_to_rgba_rows(raw, width, height, circular=circular)
        write_png(out_path, width, height, rows)
        print(f"Saved {width}x{height} {'round' if circular else 'square'} PNG -> {out_path} ({elapsed:.2f}s, CRC {actual_crc:08X})")
    finally:
        os.close(fd)


def main() -> int:
    parser = argparse.ArgumentParser(description="Capture 390x390 PNG screenshot from Goldhorn Arq Pro over USB-C.")
    parser.add_argument("output", help="Output PNG path (e.g. screenshot.png)")
    parser.add_argument("--port", default=None, help="Serial port (auto-detects /dev/cu.usbmodem*)")
    parser.add_argument("--square", action="store_true", help="Keep full 390x390 square instead of circular AMOLED mask")
    args = parser.parse_args()

    port = args.port or find_serial_port()
    capture_once(port, args.output, circular=not args.square)
    return 0


if __name__ == "__main__":
    sys.exit(main())
