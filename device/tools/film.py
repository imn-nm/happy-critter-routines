"""Make the films platform/sim/fxtour.mjs shot (its f_<name> scenes) into GIFs and contact strips:
python tools/film.py [name...]  ->  build/fx/<name>.gif, build/fx/film_<name>.png"""
import os, sys
from PIL import Image, ImageDraw
d = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'build', 'fx')
names = sys.argv[1:] or sorted(os.listdir(os.path.join(d, 'film')))
for n in names:
    fd = os.path.join(d, 'film', n)
    files = sorted(f for f in os.listdir(fd) if f.endswith('.png'))
    frames = [Image.open(os.path.join(fd, f)).convert('RGB') for f in files]
    # the screen is round: black outside the circle, as on the device
    mask = Image.new('L', frames[0].size, 0)
    ImageDraw.Draw(mask).ellipse((0, 0, frames[0].size[0] - 1, frames[0].size[1] - 1), fill=255)
    black = Image.new('RGB', frames[0].size, (0, 0, 0))
    frames = [Image.composite(f, black, mask) for f in frames]
    hold = [frames[-1]] * 20
    q = [f.quantize(colors=255, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE) for f in frames + hold]
    q[0].save(os.path.join(d, n + '.gif'), save_all=True, append_images=q[1:], duration=33, loop=0, optimize=False)
    # a strip: every 3rd frame (100 ms), 10 a row
    pick = frames[::3]
    cols, cell = 10, 190
    rows = (len(pick) + cols - 1) // cols
    im = Image.new('RGB', (cols * cell, rows * (cell + 14)), (24, 24, 24))
    dr = ImageDraw.Draw(im)
    for i, f in enumerate(pick):
        x, y = (i % cols) * cell, (i // cols) * (cell + 14)
        im.paste(f.resize((cell - 2, cell - 2), Image.LANCZOS), (x + 1, y + 13))
        dr.text((x + 3, y + 1), '+%d ms' % (i * 99), fill=(230, 230, 230))
    im.save(os.path.join(d, 'film_' + n + '.png'))
    print(n, len(frames), 'frames')
