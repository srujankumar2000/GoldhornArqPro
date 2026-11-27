#!/usr/bin/env python3
"""
Hardware FPS regression test for Goldhorn Arq Pro.
Triggers the built-in 'F' serial profiler and asserts minimum FPS across all 5 passes.

Usage:
    python3 tools/check_fps.py [--port /dev/cu.usbmodem31101]
"""
import argparse
import glob
import os
import re
import select
import sys
import termios
import time

THRESHOLDS = {
    "Arc+Needle (uncapped)": 120.0,
    "Arc+Digits (uncapped)": 55.0,
    "Arc+Digits (60Hz cap)": 55.0,
    "Slide Vert (M->Set)": 45.0,
    "Slide Horz (Set->Pre)": 40.0,
    "Settings Scroll": 25.0,
}


def find_port() -> str:
    ports = sorted(glob.glob("/dev/cu.usbmodem*"))
    if not ports:
        raise RuntimeError("No /dev/cu.usbmodem* device found")
    return ports[0]


def main() -> int:
    ap = argparse.ArgumentParser(description="Run hardware FPS regression check on Goldhorn Arq Pro.")
    ap.add_argument("--port", default="", help="Serial port (auto-detected if omitted)")
    ap.add_argument("--timeout", type=float, default=18.0, help="Seconds to wait for all 6 passes")
    args = ap.parse_args()

    port = args.port or find_port()
    fd = os.open(port, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    try:
        attrs = termios.tcgetattr(fd)
        attrs[4] = attrs[5] = termios.B115200
        attrs[3] &= ~(termios.ECHO | termios.ICANON)
        termios.tcsetattr(fd, termios.TCSANOW, attrs)

        # Drain any pending serial output before sending 'F'
        t_drain = time.time() + 0.25
        while time.time() < t_drain:
            r, _, _ = select.select([fd], [], [], 0.05)
            if r:
                os.read(fd, 4096)

        os.write(fd, b"F")
        buf = bytearray()
        results = {}
        t_end = time.time() + args.timeout
        pat = re.compile(r"\[FPS\]\s+(.+?)\s*\|\s*([0-9.]+)\s+FPS(.*)")

        while time.time() < t_end and len(results) < len(THRESHOLDS):
            r, _, _ = select.select([fd], [], [], 0.2)
            if not r:
                continue
            buf.extend(os.read(fd, 4096))
            for m in pat.finditer(buf.decode("utf-8", "replace")):
                name = m.group(1).strip()
                if name in THRESHOLDS and name not in results:
                    results[name] = float(m.group(2))
                    detail = m.group(3).strip()
                    print(f"  {name:24s}: {results[name]:6.1f} FPS (min {THRESHOLDS[name]:.0f})  {detail}")
    finally:
        os.close(fd)

    ok = True
    for name, min_fps in THRESHOLDS.items():
        if name not in results:
            print(f"FAIL: missing pass '{name}'")
            ok = False
        elif results[name] < min_fps:
            print(f"FAIL: '{name}' {results[name]:.1f} FPS < {min_fps:.0f} FPS")
            ok = False

    if ok:
        print("PASS: all 5 hardware FPS benchmarks met targets.")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
