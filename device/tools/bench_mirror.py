"""
What a bench script (device/tools/bench.py) shows on the screen: the same steps run in the
simulator, a picture at every "stat", laid out as one sheet. The board has no camera on it, so
this is how to see what was being measured.

  python device/tools/bench_mirror.py device/tools/bench/day.txt
      -> device/build/bench/<name>/sheet.png

Needs the board-style simulator (python device/platform/sim/build.py --board) and Pillow.
"""
import json
import os
import subprocess
import sys
from pathlib import Path

from PIL import Image, ImageDraw

DEVICE = Path(__file__).resolve().parents[1]


def main():
    script = Path(sys.argv[1])
    out = DEVICE / "build" / "bench" / script.stem
    out.mkdir(parents=True, exist_ok=True)
    steps, labels, at, now = [], [], None, None
    for raw in script.read_text(encoding="utf-8").splitlines():
        p = raw.split()
        if not p or p[0].startswith("#"):
            continue
        if p[0] == "time":
            h, m = map(int, p[1].split(":"))
            if at is None:
                at = p[1]
            else:
                steps.append({"advance": (h * 60 + m - now) * 60})
            now = h * 60 + m
        elif p[0] == "wait":
            steps.append({"wait": int(p[1])})
        elif p[0] == "tap":
            steps.append({"tap": [int(p[1]), int(p[2])]})
        elif p[0] == "swipe":
            steps.append({"drag": [int(v) for v in p[1:5]], "ms": int(p[5]), "after": 16})
        elif p[0] == "button":
            steps.append({"button": True})
        elif p[0] == "home":
            steps.append({"home": True})
        elif p[0] == "stat":
            labels.append(" ".join(p[1:]))
            steps.append({"save": f"{len(labels):02d}"})
    shots = [{"name": "end", "at": at or "15:20", "steps": steps, "settleMs": 0}]
    (out / "shots.json").write_text(json.dumps(shots), encoding="utf-8")
    env = dict(os.environ, MYTOKI_WASM=str(DEVICE / "build" / "sim-board" / "mytoki.wasm"))
    subprocess.run(["node", str(DEVICE / "platform" / "sim" / "snap.mjs"), str(out / "shots.json"), str(out)], check=True, env=env,
                   stdout=subprocess.DEVNULL)
    cols, cell = 6, 240
    rows = (len(labels) + cols - 1) // cols
    sheet = Image.new("RGB", (cols * cell, rows * (cell + 22)), "white")
    d = ImageDraw.Draw(sheet)
    for i, label in enumerate(labels):
        f = next(iter(sorted(out.glob(f"*{i + 1:02d}.png"))), None)
        x, y = (i % cols) * cell, (i // cols) * (cell + 22)
        if f:
            sheet.paste(Image.open(f).resize((cell - 6, cell - 6)), (x + 3, y + 22))
        d.text((x + 4, y + 5), f"{i + 1}. {label}"[:38], fill="black")
    sheet.save(out / "sheet.png")
    print(out / "sheet.png")
    # the board's own pictures (bench.py "shot NN" after each stat), the same way
    if (out / "board").is_dir():
        sheet = Image.new("RGB", (cols * cell, rows * (cell + 22)), "white")
        d = ImageDraw.Draw(sheet)
        for i, label in enumerate(labels):
            f = out / "board" / f"{i + 1:02d}.png"
            x, y = (i % cols) * cell, (i // cols) * (cell + 22)
            if f.exists():
                sheet.paste(Image.open(f).resize((cell - 6, cell - 6)), (x + 3, y + 22))
            d.text((x + 4, y + 5), f"{i + 1}. {label}"[:38], fill="black")
        sheet.save(out / "board.png")
        print(out / "board.png")


if __name__ == "__main__":
    main()
