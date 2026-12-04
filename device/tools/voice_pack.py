"""
MyToki's voice for the board: every recorded clip in one file, found by what the words are.

  python device/tools/voice_pack.py            writes device/build/voice/voice.bin
  python device/tools/voice_pack.py --check    also looks every sentence up the way the board does

The clips are artifacts/voice-clips/clips/<voice>/*.mp3 (24 kHz mono MP3, recorded by
artifacts/voice-clips/generate.py); clips.json beside them says which words each one holds. The
file goes into the board's "voice" partition (partitions.csv):

  parttool.py -p <port> write_partition --partition-name voice --input device/build/voice/voice.bin

Layout, little endian: "MTV1", the number of clips, then one row per clip sorted by key
(key, where it starts in the file, how many bytes), then the MP3s. A clip's key is the FNV-1a hash
of its words made plain (voice_key below; hal_esp32.c does the same), so "Bath." and "Bath" are one
clip and a curly apostrophe is as good as a straight one.
"""
import json
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
CLIPS = ROOT / "artifacts" / "voice-clips"
VOICE = "emma-up"
OUT = ROOT / "device" / "build" / "voice" / "voice.bin"
ROOM = 0x6E0000   # the voice partition


def voice_key(text: str) -> str:
    """Lower case letters and digits, one space between words; apostrophes and anything that is
    not plain ASCII are dropped."""
    out = []
    for ch in text:
        if ch in "'’":
            continue
        if ord(ch) < 128:
            out.append(ch.lower() if ch.isalnum() else " ")
    return " ".join("".join(out).split())


def fnv(key: str) -> int:
    h = 0x811C9DC5
    for b in key.encode("ascii"):
        h = ((h ^ b) * 0x01000193) & 0xFFFFFFFF
    return h


def lookup(text: str, have: set) -> list:
    """The clips the board plays for a sentence (hal_speak in hal_esp32.c), as keys."""
    whole = voice_key(text)
    if whole in have:
        return [whole]
    cut = text.find(" Next step: ")
    if cut >= 0:
        return [k for k in (voice_key(text[:cut]), voice_key(text[cut:])) if k in have]
    cut = text.rfind(",")
    if cut >= 0 and voice_key(text[:cut]) in have:
        return [voice_key(text[:cut])]
    return []


def main():
    clips = json.loads((CLIPS / "clips.json").read_text(encoding="utf-8"))
    rows, seen = [], {}
    for c in clips:
        key = voice_key(c["text"])
        h = fnv(key)
        if h in seen:
            if seen[h] != key:
                raise SystemExit(f"two sentences share a key: {seen[h]!r} and {key!r}")
            continue   # the same words twice (a step that is also a task): one clip does
        seen[h] = key
        rows.append((h, (CLIPS / "clips" / VOICE / c["file"]).read_bytes()))
    rows.sort(key=lambda r: r[0])
    at = 8 + 12 * len(rows)
    head, body = [struct.pack("<4sI", b"MTV1", len(rows))], []
    for h, data in rows:
        head.append(struct.pack("<III", h, at, len(data)))
        body.append(data)
        at += len(data)
    blob = b"".join(head + body)
    if len(blob) > ROOM:
        raise SystemExit(f"{len(blob)} bytes do not fit the voice partition ({ROOM})")
    OUT.parent.mkdir(parents=True, exist_ok=True)
    OUT.write_bytes(blob)
    print(f"{len(rows)} clips, {len(blob) / 1e6:.2f} MB of {ROOM / 1e6:.2f} MB, longest {max(len(d) for _, d in rows)} bytes -> {OUT}")

    if "--check" in sys.argv:
        have = set(seen.values())
        tests = ["Hi!", "We’ve got this!", "Zzz…", "I’m up! Are you?", "See you tomorrow!",
                 "Good morning, Noora!", "You did it, Amira!", "Bath. Next step: Wash hair", "Bath",
                 "Get ready for Soccer. Next step: Shin guards", "Time for Get dressed!", "Mmm, breakfast!",
                 "Homework after this!", "Time to get ready for Dinner. See you later!", "A task nobody recorded"]
        for t in tests:
            print(f"  {t!r:50} -> {lookup(t, have) or 'silent'}")


if __name__ == "__main__":
    main()
