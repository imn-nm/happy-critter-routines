"""
Measures a MyToki board from the computer: sends it taps, swipes and button presses over USB and
prints how long its frames took. The board must run a build with CONFIG_MYTOKI_BENCH (see
platform/esp32s3/main/Kconfig.projbuild; the bench part of hal_esp32.c lists the commands).

  python device/tools/bench.py COM3 device/tools/bench/day.txt

A script is one step a line:
  tap X Y | swipe X0 Y0 X1 Y1 MS | button | home | time HH:MM | say WORDS | play N | vol N
  store KEY [VALUE]   set (or empty) a value the board keeps, e.g. "store progress" for a fresh day
  restart             restart the board (give it "wait 10000" after)
  tree DEPTH          list what is on the screen: a path for each object, its class, place and size
  hide PATH 1|0       hide (or show again) the object at a path from "tree"
  redraw N [PATHS] # LABEL   draw the whole screen N times and print how long one took, with the
                      objects at those paths hidden meanwhile (the app shows its own parts again
                      every quarter second, so "hide" alone does not last)
  prof N [PATHS] # LABEL     the same under LVGL's profiler: its dearest functions, per frame
                      (the build needs CONFIG_LV_USE_PROFILER and _BUILTIN)
  wait MS             let the board run
  stat LABEL          print what happened since the last stat, under this label
  shot NAME           the board's screen as NAME.png beside the script's output
                      (device/build/bench/<script>/board/; the build needs CONFIG_LV_USE_SNAPSHOT)
  # a comment

Each stat line: frames drawn, their mean and longest time (ms), the longest the app's task went
without running (stall), how busy each processor core was, and the free memory (internal RAM now,
its lowest ever, its largest free piece; PSRAM now).
Needs pyserial (the ESP-IDF Python has it).
"""
import struct
import sys
import time
import zlib
from pathlib import Path

import serial


def png(path, w, h, raw):
    """RGB565 pixels (as the board sends them, low byte first) as a PNG."""
    rows = bytearray()
    for y in range(h):
        rows.append(0)
        for x in range(w):
            v = raw[(y * w + x) * 2] | raw[(y * w + x) * 2 + 1] << 8
            rows += bytes((((v >> 11) * 255) // 31, (((v >> 5) & 63) * 255) // 63, ((v & 31) * 255) // 31))

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
                     + chunk(b"IDAT", zlib.compress(bytes(rows))) + chunk(b"IEND", b""))


def main():
    port, script = sys.argv[1], sys.argv[2]
    shots = Path(__file__).resolve().parents[1] / "build" / "bench" / Path(script).stem / "board"
    s = serial.Serial()
    s.port = port
    s.baudrate = 115200
    s.timeout = 0.2
    s.dtr = False
    s.rts = False
    s.open()

    def ask(line, wait=3.0):
        s.reset_input_buffer()
        s.write((line + "\n").encode())
        end, buf = time.time() + wait, b""
        while time.time() < end:
            buf += s.read(256)
            for out in buf.decode("utf-8", "replace").splitlines():
                if out.startswith(("ok", "stat ", "what?")) and buf.endswith(b"\n"):
                    return out
        return "(no answer)"

    def shot(name):
        s.reset_input_buffer()
        s.write(b"shot\n")
        end, buf = time.time() + 8, b""
        while b"\n" not in buf and time.time() < end:
            buf += s.read(64)
        head, _, rest = buf.partition(b"\n")
        parts = head.split()
        if len(parts) != 3 or parts[0] != b"shot" or parts[1] == b"0":
            print(f"shot {name}: no picture ({head[:40]!r})")
            return
        w, h = int(parts[1]), int(parts[2])
        end = time.time() + 30
        while len(rest) < w * h * 2 and time.time() < end:
            rest += s.read(w * h * 2 - len(rest))
        if len(rest) < w * h * 2:
            print(f"shot {name}: only {len(rest)} of {w * h * 2} bytes")
            return
        shots.mkdir(parents=True, exist_ok=True)
        png(shots / f"{name}.png", w, h, rest)

    ask("stat")   # start counting from here
    print(f"{'':32} {'sec':>5} {'frames':>6} {'fps':>5} {'avg':>6} {'max':>6} {'stall':>6} {'busy':>7}  {'internal free/min/big':>22} {'psram':>8}")
    for raw in open(script, encoding="utf-8"):
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        if line.startswith("wait "):
            time.sleep(int(line.split()[1]) / 1000)
        elif line.startswith("shot"):
            shot(line[5:].strip() or "shot")
            ask("stat")   # taking the picture is not part of what is measured next
        elif line.startswith("stat"):
            got = ask("stat")
            v = dict(p.split("=") for p in got.split()[1:]) if got.startswith("stat ") else {}
            if not v:
                print(f"{line[5:]:32} {got}")
                continue
            sec = float(v["sec"])
            print(f"{line[5:]:32} {sec:5.1f} {v['frames']:>6} {int(v['frames']) / sec:5.1f} {v['avg_ms']:>6} {v['max_ms']:>6} {v['stall_ms']:>6} "
                  f"{v['busy0'] + '/' + v['busy1']:>7}  {int(v['int_free']) // 1024:>6}K/{int(v['int_min']) // 1024}K/{int(v['int_big']) // 1024}K {int(v['psram_free']) // 1024:>7}K")
        elif line.startswith("tree"):
            s.reset_input_buffer()
            s.write((line + "\n").encode())
            end, buf = time.time() + 6, b""
            while time.time() < end and not buf.endswith(b"ok\n"):
                buf += s.read(4096)
            print(buf.decode("utf-8", "replace"))
        elif line.startswith("prof"):
            label = line.split("#")[1].strip() if "#" in line else ""
            s.reset_input_buffer()
            s.write((line.split("#")[0].strip() + "\n").encode())
            end, buf = time.time() + 90, b""
            while time.time() < end and not buf.endswith(b"ok\n"):
                buf += s.read(4096)
            print(f"--- {label}")
            print(buf.decode("utf-8", "replace").replace("prof ", "  ").rstrip().removesuffix("ok"))
        elif line.startswith("redraw"):
            label = line.split("#")[1].strip() if "#" in line else ""
            s.reset_input_buffer()
            s.write((line.split("#")[0].strip() + "\n").encode())
            end, buf = time.time() + 40, b""
            while time.time() < end and b"\n" not in buf:
                buf += s.read(256)
            print(f"{label:40} {buf.decode('utf-8', 'replace').strip()}")
        elif line == "restart":
            ask(line)
            s.close()
            time.sleep(1.5)
            end = time.time() + 15
            while time.time() < end:   # the USB port goes away for a moment
                try:
                    s.open()
                    break
                except Exception:
                    time.sleep(0.2)
        else:
            got = ask(line, 6.0)
            if not got.startswith("ok"):
                print(f"{line}: {got}")
    s.close()


if __name__ == "__main__":
    main()
