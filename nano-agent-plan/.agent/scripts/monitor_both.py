#!/usr/bin/env python3
"""Live dual-serial logger for Nano 33 BLE Sense Rev 2 + XIAO ESP32S3.

Writes flushed, timestamped logs to:
  /tmp/nanovib_nano.log   (Nano 33 BLE Sense Rev 2 / Zephyr)
  /tmp/nanovib_s3.log     (Seeed XIAO ESP32S3 / ESP-IDF v6.0)
  /tmp/nanovib_both.log   (Combined stream tagged [NANO] / [S3])

View in any terminal with:
  tail -f /tmp/nanovib_both.log
"""

import glob
import os
import select
import sys
import termios
import threading
import time
from datetime import datetime

NANO_PORT = os.environ.get("NANO_PORT", "/dev/cu.usbmodem21201")
S3_PORT = os.environ.get("S3_PORT", "/dev/cu.usbmodem211301")

NANO_LOG = "/tmp/nanovib_nano.log"
S3_LOG = "/tmp/nanovib_s3.log"
BOTH_LOG = "/tmp/nanovib_both.log"

both_lock = threading.Lock()


def ts() -> str:
    return datetime.now().strftime("%H:%M:%S.%f")[:-3]


def write_line(tag: str, dev_fp, both_fp, line: str) -> None:
    stamped = f"{ts()} [{tag:4s}] {line}\n"
    dev_fp.write(stamped)
    dev_fp.flush()
    with both_lock:
        both_fp.write(stamped)
        both_fp.flush()
    sys.stdout.write(stamped)
    sys.stdout.flush()


def configure_raw_115200(fd: int) -> None:
    attrs = termios.tcgetattr(fd)
    # raw input/output/local modes, 8N1, ignore modem control (CLOCAL)
    attrs[0] = 0
    attrs[1] = 0
    attrs[2] = termios.CS8 | termios.CREAD | termios.CLOCAL
    attrs[3] = 0
    attrs[4] = termios.B115200
    attrs[5] = termios.B115200
    attrs[6][termios.VMIN] = 0
    attrs[6][termios.VTIME] = 0
    termios.tcsetattr(fd, termios.TCSANOW, attrs)


def watch(tag: str, port: str, log_path: str, both_fp) -> None:
    connected_once = False
    with open(log_path, "a", encoding="utf-8", buffering=1) as dev_fp:
        while True:
            if not glob.glob(port):
                if connected_once:
                    write_line(tag, dev_fp, both_fp, f"--- port disconnected ({port}) ---")
                    connected_once = False
                time.sleep(0.25)
                continue

            fd = None
            try:
                fd = os.open(port, os.O_RDONLY | os.O_NOCTTY | os.O_NONBLOCK)
                configure_raw_115200(fd)
            except Exception:
                if fd is not None:
                    try:
                        os.close(fd)
                    except Exception:
                        pass
                time.sleep(0.3)
                continue

            if not connected_once:
                write_line(tag, dev_fp, both_fp, f"--- connected ({port}) ---")
                connected_once = True

            buf = ""
            try:
                while True:
                    ready, _, _ = select.select([fd], [], [], 0.5)
                    if not ready:
                        continue
                    chunk = os.read(fd, 512)
                    if not chunk:
                        # EOF (board reset / USB CDC endpoint bounce)
                        raise OSError("EOF on serial port")
                    buf += chunk.decode("utf-8", errors="replace").replace("\r", "")
                    while "\n" in buf:
                        line, buf = buf.split("\n", 1)
                        line = line.strip("\x00")
                        if line:
                            write_line(tag, dev_fp, both_fp, line)
            except Exception:
                if fd is not None:
                    try:
                        os.close(fd)
                    except Exception:
                        pass
                time.sleep(0.3)


def main() -> None:
    for path in (NANO_LOG, S3_LOG, BOTH_LOG):
        with open(path, "w", encoding="utf-8") as f:
            f.write(f"=== NanoVib dual log started {datetime.now().isoformat(timespec='seconds')} ===\n")

    with open(BOTH_LOG, "a", encoding="utf-8", buffering=1) as both_fp:
        t_nano = threading.Thread(target=watch, args=("NANO", NANO_PORT, NANO_LOG, both_fp), daemon=True)
        t_s3 = threading.Thread(target=watch, args=("S3", S3_PORT, S3_LOG, both_fp), daemon=True)
        t_nano.start()
        t_s3.start()
        while True:
            time.sleep(1)


if __name__ == "__main__":
    main()
