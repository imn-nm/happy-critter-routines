"""The pet's seven scenes in the night-glade style, as pixel art in the product's colours.
A study, not firmware: python scenes.py <out_dir> writes bg_<scene>.png (466 x 466)."""
import math, os, random, sys
from PIL import Image

G, CELL = 156, 3
FLOOR = 112


def hexc(h): return ((h >> 16) & 255, (h >> 8) & 255, h & 255)
def mix(a, b, t): t = max(0, min(1, t)); return tuple(a[i] + (b[i] - a[i]) * t for i in range(3))


NIGHT, DEEP, MIST = hexc(0x070912), hexc(0x101630), hexc(0x364A86)
WALL_LO, WALL_HI, NEAR, SHADE = hexc(0x0F1429), hexc(0x1D2650), hexc(0x090B18), hexc(0x0D1022)
FAR, MID = hexc(0x202B55), hexc(0x141B38)
MINT, LILAC, LILAC_HI, SKY, BUTTER, PINK, CREAM, CORAL = (hexc(0x65CDAA), hexc(0xA89AF0), hexc(0xC9B8FF), hexc(0x879BFF),
                                                          hexc(0xFFCD4D), hexc(0xEAB5DE), hexc(0xE9E4CF), hexc(0xFF8F91))
INK6, INK5 = hexc(0x2C3558), hexc(0x3C4770)
SUN = hexc(0xFFE9B0)
DAY = False
_NIGHT_SET = dict(NIGHT=NIGHT, DEEP=DEEP, MIST=MIST, WALL_LO=WALL_LO, WALL_HI=WALL_HI, NEAR=NEAR, SHADE=SHADE, FAR=FAR, MID=MID)
_DAY_SET = dict(NIGHT=hexc(0x0E0D1A), DEEP=hexc(0x3A5878), MIST=hexc(0x86A8BE), WALL_LO=hexc(0x2A2233), WALL_HI=hexc(0x4A3D52),
                NEAR=hexc(0x1A1626), SHADE=hexc(0x241E30), FAR=hexc(0x4F8F7C), MID=hexc(0x2B5560))


def daylight(on):
    """Day: a pale sky in the windows, green outside, lighter walls, warm sun on the floor, lamps and glows resting."""
    global DAY
    DAY = on
    globals().update(_DAY_SET if on else _NIGHT_SET)



class Scene:
    def __init__(self, seed):
        self.px = [[NIGHT] * G for _ in range(G)]
        self.rnd = random.Random(seed)

    def put(self, x, y, c, a=1.0):
        x, y = int(x), int(y)
        if 0 <= x < G and 0 <= y < G: self.px[y][x] = mix(self.px[y][x], c, a)

    def rect(self, x0, y0, x1, y1, c, a=1.0):
        for y in range(int(y0), int(y1) + 1):
            for x in range(int(x0), int(x1) + 1): self.put(x, y, c, a)

    def disc(self, cx, cy, r, c, a=1.0):
        for y in range(int(cy - r), int(cy + r) + 1):
            for x in range(int(cx - r), int(cx + r) + 1):
                if (x - cx) ** 2 + (y - cy) ** 2 <= r * r: self.put(x, y, c, a)

    def halo(self, x, y, c, r, a):
        for yy in range(y - r, y + r + 1):
            for xx in range(x - r, x + r + 1):
                d = math.hypot(xx - x, yy - y)
                if d <= r: self.put(xx, yy, c, a * (0.3 if DAY else 1) * (1 - d / (r + 1)))

    # ---- the parts every room shares ----
    def wall(self, cx=78, cy=70, hi=None, lo=None):
        hi = WALL_HI if hi is None else (mix(hi, WALL_HI, 0.5) if DAY else hi)
        lo = WALL_LO if lo is None else lo
        for y in range(G):
            for x in range(G):
                t = max(0, 1 - math.hypot((x - cx) / 70, (y - cy) / 60))
                self.px[y][x] = mix(lo, hi, math.floor(t * 5 + ((x + y) % 2) * 0.35) / 5)

    def panelling(self, top=92):
        for x in range(G):
            for y in range(top, FLOOR): self.put(x, y, WALL_LO, 0.55)
            self.put(x, top, hexc(0x5E4F66) if DAY else hexc(0x26305E), 0.7)
            if x % 13 == 4:
                for y in range(top + 2, FLOOR): self.put(x, y, NEAR, 0.5)

    def window(self, x0, x1, y0, y1, arch=True, moon=None, trees=True, stars=0, bars=(1, 1), glow=(78, 76)):
        r = (x1 - x0) / 2

        def inside(x, y):
            if not (x0 <= x <= x1 and y <= y1): return False
            if not arch: return y >= y0
            return y >= y0 + r or (x - (x0 + r)) ** 2 + (y - (y0 + r)) ** 2 <= r * r
        for y in range(y0 - 2, y1 + 1):
            for x in range(x0, x1 + 1):
                if not inside(x, y): continue
                d = math.hypot((x - glow[0]) / 38, (y - glow[1]) / 40)
                band = math.floor(max(0, 1 - d) * 6 + ((x + y) % 2) * 0.35) / 6
                self.px[y][x] = mix(DEEP, MIST, 0.25 + 0.75 * band)
        if trees:
            x = x0 + 3
            while x < x1 - 2:
                w = self.rnd.choice([2, 3])
                if not (glow[0] - 6 < x < glow[0] + 4):
                    for y in range(y0, y1 + 1):
                        for i in range(w):
                            if inside(x + i, y): self.put(x + i, y, FAR, 0.75)
                x += self.rnd.choice([6, 7, 9])
        for _ in range(stars):
            sx, sy = self.rnd.randrange(x0 + 2, x1 - 1), self.rnd.randrange(y0 + 2, y1 - 4)
            if inside(sx, sy): self.put(sx, sy, CREAM, self.rnd.choice([0.5, 0.8]))
        if moon and DAY:                                  # by day: a cloud or two where the moon was
            mx, my, _ = moon
            for cx_, cy_, r_ in ((mx - 3, my, 3), (mx + 1, my - 1, 4), (mx + 5, my, 3), (x0 + 9, my + 12, 3), (x0 + 13, my + 12, 2)):
                for yy in range(cy_ - r_, cy_ + 1):
                    for xx in range(cx_ - r_, cx_ + r_ + 1):
                        if (xx - cx_) ** 2 + (yy - cy_) ** 2 <= r_ * r_ and inside(xx, yy): self.put(xx, yy, CREAM, 0.55)
        elif moon:
            mx, my, crescent = moon
            self.halo(mx, my, CREAM, 10, 0.16)
            for y in range(my - 4, my + 5):
                for x in range(mx - 4, mx + 5):
                    if (x - mx) ** 2 + (y - my) ** 2 <= 14 and inside(x, y):
                        if crescent and (x - mx - 2) ** 2 + (y - my + 1) ** 2 <= 10: continue
                        self.put(x, y, CREAM, 0.9)
        for y in range(y0 - 3, y1 + 2):
            for x in range(x0 - 2, x1 + 3):
                if not inside(x, y) and any(inside(x + dx, y + dy) for dx in (-2, -1, 0, 1, 2) for dy in (-2, -1, 0, 1, 2)):
                    self.put(x, y, NEAR)
        for k in range(1, bars[0] + 1):
            bx = x0 + (x1 - x0) * k // (bars[0] + 1)
            for y in range(y0, y1 + 1):
                if inside(bx, y): self.put(bx, y, NEAR); self.put(bx + 1, y, NEAR)
        for k in range(1, bars[1] + 1):
            by = (y0 + (r if arch else 0)) + (y1 - y0 - (r if arch else 0)) * k / (bars[1] + 1) if bars[1] > 1 else (y0 + y1) / 2 + 2
            self.rect(x0, by, x1, by + 1, NEAR)
        self.rect(x0 - 4, y1 + 1, x1 + 4, y1 + 3, hexc(0x1A2247))

    def sun_patch(self, x0=58, y0=46, w=30, h=40):
        """Sunlight from a window out of view: a slanted, paned patch on the wall and its beam down to the floor."""
        for y in range(y0, y0 + h):
            for x in range(w):
                xx = x0 + x + (y - y0) * 0.35
                if x in (w // 2, w // 2 - 1) or (y - y0) in (h // 2, h // 2 - 1): continue   # the window's bars, as shadow
                self.put(xx, y, SUN, 0.13)
        for y in range(y0 + h, G):
            for x in range(w): self.put(x0 + x + (y - y0) * 0.35, y, SUN, 0.05 * max(0, 1 - (y - y0 - h) / 50))

    def moonlight(self, shafts, top=66):
        for sx, w in shafts:
            for y in range(top, G):
                x0 = sx - (y - top) * 0.30
                for i in range(w): self.put(x0 + i, y, SUN if DAY else LILAC_HI, (0.085 if DAY else 0.05) * (1 - (y - top) / 110))

    def floor(self, edge=LILAC, boards=True, tiles=False, body=hexc(0x131A33)):
        if DAY: body, edge = hexc(0x33283A), SUN
        for x in range(G):
            for y in range(FLOOR, G): self.px[y][x] = mix(body, NIGHT, (y - FLOOR) / 30)
            self.put(x, FLOOR, edge, 0.30); self.put(x, FLOOR + 1, edge, 0.12)
        if tiles:
            for y in range(FLOOR + 2, G):
                for x in range(G):
                    if ((x + (y - FLOOR) // 4 * 6) // 6 + (y - FLOOR) // 4) % 2 == 0: self.put(x, y, INK6, 0.35 * max(0, 1 - (y - FLOOR) / 18))
        elif boards:
            for y in range(FLOOR + 3, G, 5):
                for x in range(G): self.put(x, y, NEAR, 0.35)

    def rug(self, x0=40, x1=117, c0=INK6, c1=INK5):
        for y in range(FLOOR + 2, FLOOR + 9):
            for x in range(x0, x1 + 1):
                e = ((x - (x0 + x1) / 2) / ((x1 - x0) / 2)) ** 2 + ((y - (FLOOR + 5)) / 3.6) ** 2
                if e <= 1: self.put(x, y, c0 if e <= 0.6 else c1, 0.9)

    def lamp(self, x, top=66, c=BUTTER):
        self.rect(x, top + 8, x, FLOOR - 1, hexc(0x4A4670)); self.rect(x - 3, FLOOR - 1, x + 3, FLOOR - 1, hexc(0x4A4670))
        if DAY: c = hexc(0xB9A777)                      # the lamp rests by day
        self.halo(x, top + 4, c, 16, 0.20)
        for i, y in enumerate(range(top, top + 8)): self.rect(x - 3 - i // 2, y, x + 3 + i // 2, y, c, 0.92 if i > 1 else 0.75)
        if not DAY: self.rect(x - 2, top + 2, x + 1, top + 3, CREAM, 0.5)

    def jar(self, x, y, c):
        self.halo(x, y, c, 7, 0.22); self.rect(x - 1, y - 2, x + 1, y + 1, c, 0.75); self.put(x, y - 1, CREAM); self.rect(x - 1, y - 3, x + 1, y - 3, NEAR)

    def vines(self, xs, top, potted=True):
        for vx, n in xs:
            for k in range(n):
                self.put(vx + (1 if (k // 5) % 2 else 0), top + k, MINT, 0.16)
                if k % 4 == 2: self.put(vx + self.rnd.choice([-1, 2]), top + k, MINT, 0.5)
        if potted:
            lo, hi = min(v for v, _ in xs), max(v for v, _ in xs)
            self.rect(lo - 2, top - 4, hi + 2, top, NEAR)

    def motes(self, pts, c=CREAM):
        for x, y in pts: self.halo(x, y, c, 2, 0.14); self.put(x, y, c, 0.8)

    def firefly(self, x, y, c):
        self.halo(x, y, c, 4, 0.16); self.put(x, y, mix(c, (255, 255, 240), 0.45))
        for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)): self.put(x + dx, y + dy, c, 0.5)

    def shelf_of_books(self, x0, x1, y0):
        self.rect(x0, y0, x1, FLOOR - 1, NEAR)
        for sy in range(y0 + 2, FLOOR - 6, 16):
            self.rect(x0 + 2, sy, x1 - 2, sy + 12, SHADE)
            x = x0 + 2
            while x < x1 - 3:
                w = self.rnd.choice([2, 2, 3]); h = self.rnd.randrange(7, 12)
                if self.rnd.random() < 0.82: self.rect(x, sy + 12 - h, x + w - 1, sy + 12, self.rnd.choice([LILAC, SKY, MINT, PINK, BUTTER]), self.rnd.choice([0.30, 0.38, 0.46]))
                x += w + 1

    def finish(self, dim=1.0):
        for y in range(G):
            for x in range(G):
                r = math.hypot(x - 77.5, y - 77.5) / 78
                c = mix(self.px[y][x], NIGHT, max(0, (r - 0.66) / 0.34) ** 1.6 * (0.7 if DAY else 0.9))
                self.px[y][x] = mix(NIGHT, c, dim) if dim < 1 else c
        im = Image.new('RGB', (G, G))
        im.putdata([tuple(int(round(v)) for v in self.px[y][x]) for y in range(G) for x in range(G)])
        return im.resize((G * CELL, G * CELL), Image.NEAREST).crop((1, 1, 467, 467))


# ================================================================ the scenes
def study():
    s = Scene(5)
    s.wall(); s.panelling()
    s.window(48, 108, 38, 92, moon=(92, 56, False))
    s.moonlight(((58, 10), (80, 12)))
    s.floor(); s.rug()
    s.shelf_of_books(14, 38, 44)
    s.jar(20, 41, MINT); s.jar(32, 41, LILAC)
    # the desk with an open book
    s.rect(36, 99, 61, 101, hexc(0x3A2E48)); s.rect(36, 99, 61, 99, hexc(0x54456A))
    s.rect(38, 102, 39, FLOOR - 1, hexc(0x2A2238)); s.rect(58, 102, 59, FLOOR - 1, hexc(0x2A2238))
    s.rect(42, 97, 49, 98, CREAM, 0.85); s.rect(51, 97, 58, 98, CREAM, 0.85); s.rect(50, 96, 50, 98, hexc(0x8E88A8))
    s.halo(50, 96, CREAM, 6, 0.10)
    s.lamp(118)
    s.vines(((132, 30), (136, 22), (128, 16), (140, 34)), 56)
    s.motes(((66, 84), (90, 98), (72, 104), (100, 80), (48, 78)))
    return s.finish()


def den():
    """The everyday room: a round window, a little fire, an armchair, a picture."""
    s = Scene(7)
    s.wall(); s.panelling()
    if DAY:
        s.sun_patch(56, 44, 30, 42)
    else:
        s.window(52, 104, 40, 92, moon=(64, 58, False))
        s.moonlight(((60, 10), (84, 10)))
    s.floor(); s.rug()
    # the fireplace, left: the one warm light
    s.rect(14, 78, 40, FLOOR - 1, NEAR); s.rect(12, 74, 42, 77, hexc(0x1A2247))
    s.rect(19, 90, 35, FLOOR - 1, SHADE)
    s.halo(27, 104, BUTTER, 15, 0.20)
    for x, h, c in ((23, 6, CORAL), (26, 10, BUTTER), (29, 7, CORAL), (27, 5, CREAM), (31, 4, BUTTER)):
        s.rect(x, FLOOR - 2 - h, x + 1, FLOOR - 2, c, 0.85)
    s.rect(20, FLOOR - 2, 34, FLOOR - 1, hexc(0x3A2E48))
    s.jar(18, 71, LILAC); s.rect(30, 68, 36, 73, SHADE); s.rect(31, 69, 35, 72, SKY, 0.35)   # on the mantel
    # a picture on the wall
    s.rect(22, 48, 38, 62, NEAR); s.rect(24, 50, 36, 60, DEEP)
    s.rect(24, 56, 36, 60, MINT, 0.28); s.disc(32, 53, 2, BUTTER, 0.7)
    # the armchair, right
    s.rect(112, 84, 134, FLOOR - 1, hexc(0x241F3D)); s.rect(110, 96, 136, FLOOR - 1, hexc(0x2E2850))
    s.rect(114, 86, 132, 95, hexc(0x38305F)); s.rect(112, 84, 134, 84, LILAC, 0.25)
    s.rect(118, 90, 126, 96, PINK, 0.30)                                                        # a cushion
    s.vines(((140, 26), (136, 18)), 58)
    s.motes(((66, 84), (92, 100), (100, 78), (50, 96)))
    return s.finish(dim=1.0 if DAY else 0.86)


def kitchen():
    """A wide window over the counter, pans on a rail, jars, a cupboard with a plant, a tiled floor."""
    s = Scene(9)
    s.wall(); s.panelling(96)
    if DAY:
        s.sun_patch(62, 56, 28, 34)
        for sy in (62, 78):                                            # two shelves of cups and plates
            s.rect(50, sy, 108, sy + 1, hexc(0x5E4F66))
            for x, c in ((54, SKY), (60, CREAM), (66, PINK), (92, MINT), (98, CREAM), (104, LILAC)):
                if sy == 78 and x in (60, 98): s.disc(x, sy - 4, 3, c, 0.40)
                else: s.rect(x - 2, sy - 5, x + 1, sy - 1, c, 0.42)
    else:
        s.window(40, 116, 54, 88, arch=False, moon=(100, 64, False), bars=(3, 0))
        s.moonlight(((52, 12), (86, 12)), top=70)
    s.floor(tiles=True, body=hexc(0x10162E))
    # a rail of pans and a pendant lamp
    s.rect(44, 46, 112, 46, hexc(0x26305E))
    for x, r in ((52, 3), (62, 4), (96, 3), (106, 4)):
        s.rect(x, 47, x, 49, NEAR); s.disc(x, 52 + r, r, NEAR); s.put(x - 1, 51 + r, INK5, 0.6)
    for i, y in enumerate(range(47, 52)): s.rect(78 - 2 - i, y, 78 + 2 + i, y, BUTTER, 0.9)
    s.halo(78, 53, BUTTER, 14, 0.18)
    # the counter under the window, with jars
    s.rect(14, 92, 46, FLOOR - 1, NEAR); s.rect(12, 90, 48, 91, hexc(0x26305E))
    s.rect(18, 96, 30, FLOOR - 3, SHADE); s.rect(32, 96, 44, FLOOR - 3, SHADE); s.put(29, 103, LILAC, 0.6); s.put(33, 103, LILAC, 0.6)
    s.jar(20, 87, MINT); s.jar(28, 87, PINK); s.jar(38, 87, LILAC)
    # the cupboard with a plant, right
    s.rect(112, 84, 140, FLOOR - 1, NEAR); s.rect(110, 82, 142, 83, hexc(0x26305E))
    s.rect(115, 88, 125, FLOOR - 3, SHADE); s.rect(127, 88, 137, FLOOR - 3, SHADE)
    s.rect(122, 76, 130, 81, hexc(0x3A2E48))
    for x, h in ((123, 5), (126, 8), (129, 6)): s.rect(x, 76 - h, x, 76, MINT, 0.6); s.put(x + (1 if h > 6 else -1), 76 - h, MINT, 0.6)
    s.motes(((66, 96), (90, 102), (58, 80)))
    return s.finish()


def bath(game=False):
    """A round window, a tub with glowing bubbles rising, a mirror, tiles."""
    s = Scene(13)
    s.wall(hi=hexc(0x2E4A52) if DAY else hexc(0x1B2852), lo=hexc(0x1E2B33) if DAY else None)
    for x in range(G):                                   # tiles, very faint
        for y in range(20, FLOOR):
            if x % 12 == 0 or y % 12 == 4: s.put(x, y, hexc(0x5E8088) if DAY else hexc(0x2A3566), 0.22)
    if DAY:                                              # by day: no window, sun on the tiles, towels on a rail
        s.sun_patch(60, 44, 28, 40)
        s.rect(60, 88, 98, 88, hexc(0x6C8E96)); s.rect(64, 89, 74, 100, SKY, 0.35); s.rect(82, 89, 92, 98, PINK, 0.32)
    else:
        r = 22
        for y in range(40, 86):                              # the porthole
            for x in range(56, 101):
                d = math.hypot(x - 78, y - 62)
                if d <= r:
                    band = math.floor(max(0, 1 - math.hypot((x - 78) / 30, (y - 66) / 30)) * 6 + ((x + y) % 2) * 0.35) / 6
                    s.px[y][x] = mix(DEEP, MIST, 0.3 + 0.7 * band)
                elif d <= r + 2.5: s.put(x, y, NEAR)
        for tx, w in ((62, 2), (68, 3), (88, 2), (93, 3)):
            for y in range(42, 84):
                for i in range(w):
                    if math.hypot(tx + i - 78, y - 62) <= r: s.put(tx + i, y, FAR, 0.75)
        if DAY:
            for cx_, r_ in ((84, 3), (88, 4), (92, 3)): s.disc(cx_, 54, r_, CREAM, 0.5)
        else:
            s.halo(86, 52, CREAM, 9, 0.16); s.disc(86, 52, 3.6, CREAM, 0.9)
        s.rect(56, 61, 100, 62, NEAR); s.rect(77, 40, 78, 84, NEAR)
        s.moonlight(((62, 10), (84, 10)), top=74)
    s.floor(tiles=True, edge=SKY, body=hexc(0x10162E))
    # the tub, left, on little feet, full of foam (the bath game brings its own tub and bubbles)
    if not game:
        s.rect(12, 96, 48, FLOOR - 3, hexc(0x2B3566)); s.rect(10, 94, 50, 95, hexc(0x4A5688))
        s.rect(14, FLOOR - 2, 16, FLOOR - 1, hexc(0x4A5688)); s.rect(44, FLOOR - 2, 46, FLOOR - 1, hexc(0x4A5688))
        s.rect(12, 96, 48, 96, SKY, 0.25)
        for x, rr in ((16, 3), (22, 4), (29, 3), (35, 4), (42, 3), (26, 2), (38, 2)): s.disc(x, 92, rr, hexc(0xC9CEFF), 0.40)
        for x, y, c, rr in ((20, 78, SKY, 3), (32, 66, LILAC, 2), (40, 82, SKY, 2), (26, 54, LILAC, 3), (46, 60, SKY, 2), (14, 62, LILAC, 2)):
            s.halo(x, y, c, rr + 4, 0.18)                    # bubbles rising, glowing
            for a in range(0, 360, 20): s.put(round(x + rr * math.cos(math.radians(a))), round(y + rr * math.sin(math.radians(a))), c, 0.85)
            s.put(x - 1, y - 1, CREAM, 0.8)
    # the mirror and a shelf, right
    m = -92 if game else 0                               # in the game the mirror hangs at the left, clear of the pet's words
    s.rect(112 + m, 52, 134 + m, 84, NEAR); s.rect(114 + m, 54, 132 + m, 82, hexc(0x1C2752))
    for k in range(10): s.put(118 + m + k, 76 - k * 2, LILAC_HI, 0.35); s.put(119 + m + k, 76 - k * 2, LILAC_HI, 0.2)
    s.rect(110, 90, 138, 91, hexc(0x26305E)); s.jar(116, 87, MINT); s.rect(124, 84, 126, 89, PINK, 0.5); s.rect(130, 85, 133, 89, SKY, 0.45)
    if not game: s.rug(52, 104, c0=hexc(0x27386A), c1=hexc(0x34488A))
    return s.finish(dim=1.0 if DAY else 0.64)


def playroom():
    """A piano, blocks that glow a little, a star mobile, a toy chest."""
    s = Scene(17)
    s.wall(); s.panelling()
    s.window(52, 104, 40, 92, moon=(90, 56, False))
    s.moonlight(((60, 10), (84, 10)))
    s.floor(); s.rug(c0=hexc(0x2E2850), c1=hexc(0x40366E))
    # the piano, left
    s.rect(14, 80, 44, FLOOR - 1, NEAR); s.rect(12, 78, 46, 79, hexc(0x26305E))
    s.rect(16, 92, 46, 94, CREAM, 0.8)
    for x in range(18, 46, 3): s.put(x, 92, NEAR); s.put(x, 93, NEAR, 0.5)
    s.rect(22, 84, 34, 90, SHADE); s.rect(24, 85, 32, 89, CREAM, 0.30)       # the music
    s.rect(46, 96, 47, FLOOR - 1, NEAR)
    for x, y, c in ((40, 70, BUTTER), (46, 64, PINK), (36, 60, SKY)):          # notes drifting up
        s.halo(x, y, c, 4, 0.16); s.rect(x, y, x + 1, y + 1, c, 0.9); s.rect(x + 2, y - 4, x + 2, y + 1, c, 0.9); s.put(x + 3, y - 4, c, 0.9)
    # blocks and a chest, right
    for x, y, w, c in ((112, FLOOR - 7, 7, SKY), (120, FLOOR - 7, 7, PINK), (116, FLOOR - 14, 7, BUTTER), (130, FLOOR - 6, 6, MINT)):
        s.halo(x + w // 2, y + 3, c, 7, 0.12); s.rect(x, y, x + w - 1, FLOOR - 1 if y > FLOOR - 9 else y + 6, c, 0.55); s.rect(x, y, x + w - 1, y, c, 0.9)
    # a mobile of stars
    s.rect(126, 30, 126, 44, NEAR); s.rect(116, 44, 136, 44, NEAR)
    for x, n, c in ((117, 8, BUTTER), (126, 13, LILAC), (135, 6, SKY)):
        s.rect(x, 45, x, 45 + n, NEAR)
        cy = 47 + n
        s.halo(x, cy, c, 5, 0.2)
        for dx, dy in ((0, 0), (1, 0), (-1, 0), (0, 1), (0, -1), (2, 0), (-2, 0), (0, 2), (0, -2)): s.put(x + dx, cy + dy, c, 0.95 if abs(dx) + abs(dy) < 2 else 0.6)
    s.motes(((66, 84), (92, 100), (100, 80)))
    return s.finish()


def bedroom(dawn=False):
    """Night: a window of stars and a crescent moon, a bed, a night light, stars on the wall. The darkest scene.
    Dawn (waking up, getting dressed): the same room as the sun comes up, a peach sky, the night light paling."""
    s = Scene(21)
    if dawn:
        globals().update(DEEP=hexc(0x5B4E86), MIST=hexc(0xE8A58E))
        s.wall(hi=hexc(0x3A2D4E), lo=hexc(0x1E1830))
        s.window(84, 128, 40, 90, moon=None, trees=False, stars=3, glow=(117, 92))
        # the sun coming up in the right-hand pane: it and its glow stay inside the glass (they ran over
        # the frame and showed under the sill; 2026-12-08)
        for y in range(70, 91):
            for x in range(109, 128):
                d = math.hypot(x - 117, y - 91)
                if d <= 6: s.put(x, y, SUN, 0.85)
                elif d <= 16: s.put(x, y, SUN, 0.30 * (1 - (d - 6) / 10))
        for sx, w in ((88, 12),):
            for y in range(68, G):
                for i in range(w): s.put(sx - (y - 68) * 0.30 + i, y, SUN, 0.07 * (1 - (y - 68) / 110))
        s.floor(edge=PINK, body=hexc(0x221B33))
    else:
        s.wall(hi=hexc(0x182048))
        s.window(84, 128, 40, 90, moon=(114, 56, True), trees=False, stars=16, glow=(106, 64))
        s.moonlight(((88, 12),), top=68)
        s.floor(edge=SKY)
    # the bed the pet sleeps on
    s.rect(40, 104, 112, FLOOR - 1, hexc(0x2E2850)); s.rect(40, 103, 112, 104, hexc(0x40366E))
    s.rect(36, 90, 40, FLOOR - 1, NEAR); s.rect(112, 98, 115, FLOOR - 1, NEAR)
    s.rect(42, 97, 56, 103, hexc(0xC9CEFF), 0.55); s.rect(42, 97, 56, 97, CREAM, 0.6)     # the pillow
    # the bedside table with a night light
    s.rect(18, 94, 32, FLOOR - 1, NEAR); s.rect(16, 92, 34, 93, hexc(0x26305E))
    s.halo(25, 86, SKY, 12, 0.22); s.disc(25, 87, 3.2, SKY, 0.85); s.put(24, 86, CREAM, 0.9); s.rect(23, 90, 27, 91, NEAR)
    # stars that glow on the wall
    for x, y, c in ((30, 52, BUTTER), (46, 44, CREAM), (60, 58, BUTTER), (38, 68, CREAM), (66, 42, BUTTER), (22, 70, CREAM), (138, 60, BUTTER), (134, 84, CREAM)):
        s.halo(x, y, c, 3, 0.14)
        for dx, dy in ((0, 0), (1, 0), (-1, 0), (0, 1), (0, -1)): s.put(x + dx, y + dy, c, 0.9 if dx == dy == 0 else 0.45)
    return s.finish(dim=0.95 if dawn else 0.82)


def dressing():
    """My buddy's room: a quiet dressing room. A plain wall with one soft pool of light, heavy curtains at
    either side, a clothes rail at the back with a few things on it, a round rug. Nothing bright: the
    pet and what it tries on are the picture."""
    s = Scene(31)
    s.wall(cx=78, cy=76, hi=hexc(0x3B3046), lo=hexc(0x211B2A))
    for x in range(G):                                   # a faint rail line round the wall
        s.put(x, 96, hexc(0x5E4F66), 0.22)
    # the clothes rail, behind where the pet sits: a thin bar on two posts, a few quiet things hanging
    s.rect(44, 62, 112, 62, hexc(0x6C5E78), 0.55)
    s.rect(44, 62, 44, FLOOR - 1, hexc(0x4A3D56), 0.6); s.rect(112, 62, 112, FLOOR - 1, hexc(0x4A3D56), 0.6)
    for x0, w, h, c in ((48, 9, 30, PINK), (59, 8, 24, SKY), (69, 9, 34, LILAC), (88, 9, 26, MINT), (99, 9, 32, BUTTER)):
        s.put(x0 + w // 2, 63, hexc(0x8A7C96), 0.6)                          # the hanger's hook
        for y in range(65, 65 + h):
            for x in range(x0, x0 + w):
                edge = x in (x0, x0 + w - 1)
                s.put(x, y, c, 0.10 if edge else 0.16)
        s.rect(x0, 64, x0 + w - 1, 64, c, 0.28)                              # its shoulders
    s.floor(boards=False)
    # heavy curtains at the sides, in folds
    for side in (0, 1):
        for i in range(24):
            x = i if side == 0 else G - 1 - i
            fold = 0.5 + 0.5 * math.sin(i * 0.9)
            for y in range(14, FLOOR + 3):
                s.put(x, y, mix(hexc(0x2A2136), hexc(0x4A3A56), fold), 0.85 * max(0.0, 1 - i / 26))
        tx = 22 if side == 0 else G - 23
        s.rect(tx - 1, 70, tx + 1, 72, BUTTER, 0.35)                         # the tie-back
    s.rug(44, 112, c0=hexc(0x3A2F48), c1=hexc(0x2E2539))
    s.motes(((60, 88), (98, 94)))
    return s.finish(dim=0.92)


def garden():
    """The glade: tall trees in mist, glowing mushrooms and flowers, fireflies."""
    s = Scene(11); rnd = s.rnd
    if DAY: globals().update(DEEP=hexc(0x1E4A4C), MIST=hexc(0x7FBFA6), FAR=hexc(0x3E7F76), MID=hexc(0x1F4A4C), NEAR=hexc(0x10282E))
    for y in range(G):
        for x in range(G):
            d = math.hypot((x - 78) / 62, (y - 86) / 54); t = max(0, 1 - d)
            s.px[y][x] = mix(DEEP, MIST, math.floor(t * 7 + ((x + y) % 2) * 0.35) / 7) if t > 0 else mix(NIGHT, DEEP, max(0, 1.5 - d))
    for _ in range(15):
        x = rnd.randrange(14, 142); w = rnd.choice([2, 2, 3])
        s.rect(x, 0, x + w - 1, FLOOR - 1, FAR, 0.72)
    for sx, w in ((46, 9), (70, 6), (92, 11)):
        for y in range(18, FLOOR):
            for i in range(w): s.put(sx + (y - 18) * 0.42 + i, y, SUN if DAY else LILAC_HI, (0.10 if DAY else 0.055) * (1 - (y - 18) / 150))
    for x in (30, 52, 104, 122):
        w = rnd.choice([4, 5]); s.rect(x, 0, x + w - 1, FLOOR - 1, MID)
        by = rnd.randrange(46, 70); d = rnd.choice([-1, 1])
        for k in range(9):
            bx = x + (w if d > 0 else -1) + d * k
            s.put(bx, by - k // 2, MID); s.put(bx, by - k // 2 + 1, MID)
    for x0, w in ((6, 15), (135, 15)):
        for y in range(0, FLOOR + 2):
            flare = max(0, y - (FLOOR - 10)) // 2
            s.rect(x0 - flare, y, x0 + w + flare - 1, y, NEAR)
    for n, ymax, rmin, rmax, c in ((22, 34, 7, 14, MID), (30, 20, 8, 17, NEAR)):
        for _ in range(n): s.disc(rnd.randrange(-4, G + 4), rnd.randrange(-8, ymax), rnd.randrange(rmin, rmax), c)
    for _ in range(9):
        x = rnd.randrange(22, 136)
        if 58 < x < 98: continue
        top = next((y for y in range(G) if s.px[y][x] not in (NEAR, MID)), 30)
        for k in range(rnd.randrange(8, 24)):
            s.put(x + (1 if (k // 5) % 2 else 0), top + k, NEAR)
            if k % 5 == 3: s.put(x + rnd.choice([-1, 2]), top + k, MINT, 0.45)
    gy_of = lambda x: FLOOR + (1 if (x // 7) % 3 == 0 else 0)
    for x in range(G):
        gy = gy_of(x)
        for y in range(gy, G): s.px[y][x] = mix(hexc(0x1F4A40) if DAY else hexc(0x0E1D20), NIGHT, (y - gy) / 26)
        s.put(x, gy, MINT, 0.50); s.put(x, gy + 1, MINT, 0.22)
        if rnd.random() < 0.3: s.put(x, gy - 1, MINT, 0.42)
        if rnd.random() < 0.08: s.put(x, gy - 2, MINT, 0.32)
    for x, k in ((36, 2), (47, 0), (114, 2), (125, 1), (20, 0)):
        gy = gy_of(x); s.halo(x, gy - 4, LILAC, 9, 0.26)
        s.rect(x, gy - 2 - k, x, gy - 1, hexc(0xCFC8B4)); top = gy - 2 - k
        s.rect(x - 2 - k, top - 1, x + 2 + k, top - 1, LILAC); s.rect(x - 1 - k, top - 2, x + 1 + k, top - 2, LILAC)
        s.put(x - 1, top - 2, LILAC_HI); s.put(x + 1 + k, top - 1, LILAC_HI)
    for x in (26, 132, 100):
        gy = gy_of(x); s.halo(x, gy - 5, SKY, 6, 0.20); s.rect(x, gy - 3, x, gy - 1, MINT, 0.6)
        for dx, dy in ((0, -1), (-1, 0), (1, 0), (0, 1)): s.put(x + dx, gy - 5 + dy, SKY)
        s.put(x, gy - 5, BUTTER)
    for x, y, c in ((24, 74, BUTTER), (44, 58, BUTTER), (60, 96, MINT), (98, 62, BUTTER), (112, 88, PINK), (128, 70, BUTTER), (36, 94, PINK), (104, 100, BUTTER), (54, 76, MINT)):
        if not DAY: s.firefly(x, y, c)
        elif c != MINT:                                  # by day: butterflies
            s.put(x - 1, y, c, 0.95); s.put(x + 1, y, c, 0.95); s.put(x - 1, y - 1, c, 0.8); s.put(x + 1, y - 1, c, 0.8); s.put(x, y, NEAR)
    return s.finish()


SCENES = {'den': den, 'study': study, 'kitchen': kitchen, 'bath': bath, 'playroom': playroom, 'garden': garden, 'bedroom': bedroom,
          'bedroom_dawn': lambda: bedroom(dawn=True), 'bath_game': lambda: bath(game=True), 'dressing': dressing}
if __name__ == '__main__':
    out = sys.argv[1]
    for name, fn in SCENES.items():
        if len(sys.argv) > 2 and name not in sys.argv[2:]: continue
        daylight(not name.startswith('bedroom'))
        fn().save(os.path.join(out, 'bg_' + name + '.png')); print(name)
