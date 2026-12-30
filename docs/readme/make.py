"""The pictures of the README, written next to this file: what build\\readme_shots.exe read back from the island's
renderer, laid on our own backdrop, with a pointer drawn on the hero. Also the picture GitHub shows where the link
is shared (social.png).

    test\\build_readme.cmd, then build\\readme_shots.exe build\\readme, then python docs\\readme\\make.py
"""
import math
from functools import lru_cache
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

HERE = Path(__file__).resolve().parent
SHOTS = HERE.parents[1] / "build" / "readme"
FONT = HERE.parents[1] / "assets" / "fonts" / "Inter-slim.ttf"
MIDDLE = 520  # the screen's middle on the island's stage, at 200 %

# deep blue to violet: top left, top right, bottom left, bottom right; and the warm light, low on the left
CORNERS = ((19, 31, 72), (37, 29, 90), (17, 22, 60), (58, 30, 101))
WARM = (255, 128, 92)
ROUND = 28  # the picture's corners, px
STILLS = ("slim", "lyrics", "player", "player-lyrics", "both", "needs-you", "card", "line", "menu", "keys",
          "whatsapp", "timer", "meeting", "headphones", "limits", "dictation", "dictation-song")
HIGH = {"menu": 1060, "keys": 700, "whatsapp": 440}  # the tall cards; else 600
SLIM = ("line", "meeting", "slim", "lyrics", "both", "needs-you", "timer", "headphones", "dictation", "dictation-song")  # only a pill, or little of it: a lower picture

INK, SOFT = (255, 255, 255), (214, 210, 240)  # text: white, and a quieter one

# 8 x 8 ordered noise: as fine as random noise against banding, and a PNG of it is a third the size
BAYER = [[0]]
for _ in range(3):
    BAYER = [[4 * BAYER[y % len(BAYER)][x % len(BAYER)] + ((0, 2), (3, 1))[y // len(BAYER)][x // len(BAYER)]
              for x in range(2 * len(BAYER))] for y in range(2 * len(BAYER))]
NOISE = [[(v + .5) / 64 for v in row] for row in BAYER]


@lru_cache(maxsize=None)
def backdrop(w, h):
    pixels = bytearray(w * h * 3)
    at = 0
    for y in range(h):
        v = y / (h - 1)
        left = [a + (b - a) * v for a, b in zip(CORNERS[0], CORNERS[2])]
        right = [a + (b - a) * v for a, b in zip(CORNERS[1], CORNERS[3])]
        low = ((y - 1.08 * h) / max(.9 * h, 330)) ** 2
        for x in range(w):
            u = x / (w - 1)
            warm = .25 * math.exp(-2.2 * (((x - .1 * w) / (.46 * w)) ** 2 + low))
            noise = NOISE[y & 7][x & 7]
            for i in range(3):
                c = left[i] + (right[i] - left[i]) * u
                pixels[at] = int(c + (WARM[i] - c) * warm + noise)
                at += 1
    picture = Image.frombytes("RGB", (w, h), bytes(pixels)).convert("RGBA")
    corners = Image.new("L", (4 * w, 4 * h), 0)
    ImageDraw.Draw(corners).rounded_rectangle((0, 0, 4 * w - 1, 4 * h - 1), 4 * ROUND, fill=255)
    picture.putalpha(corners.resize((w, h), Image.LANCZOS))
    return picture


def shot(*path):
    return Image.open(SHOTS.joinpath(*path)).convert("RGBA")


def lines(name):
    return [tuple(map(float, line.split())) for line in (SHOTS / name).read_text().splitlines()]


def lay(w, h, stage, name):
    """The stage on a backdrop of w x h, its middle on the backdrop's. Nothing of the island may reach an edge."""
    left = MIDDLE - w // 2
    seen = stage.getchannel("A").crop((max(left, 0), 0, min(left + w, stage.width), h))
    for side in ((0, 0, 2, h), (seen.width - 2, 0, seen.width, h), (0, h - 2, seen.width, h)):
        assert seen.crop(side).getextrema()[1] <= 8, f"{name}: the island or its shadow is cut off"
    back = backdrop(w, h)
    out = back.copy()
    if left >= 0:
        out.alpha_composite(stage.crop((left, 0, left + w, h)))
    else:
        out.alpha_composite(stage, (-left, 0))
    out.putalpha(back.getchannel("A"))
    return out


def arrow():
    """A plain white pointer with a dark edge and a soft shadow; `tip` is where its point is in the picture."""
    s, k, tip = 8, 2.35, 10
    shape = ((0, 0), (0, 16.6), (3.9, 13), (6.6, 19.2), (9.7, 17.9), (7.1, 11.9), (12.1, 11.9))
    size = (int(13 * k) + 2 * tip, int(20 * k) + 2 * tip)
    points = [((x * k + tip) * s, (y * k + tip) * s) for x, y in shape]
    big = (size[0] * s, size[1] * s)
    shadow = Image.new("RGBA", big)
    ImageDraw.Draw(shadow).polygon([(x + 2 * s, y + 3 * s) for x, y in points], fill=(0, 0, 0, 120))
    shadow = shadow.filter(ImageFilter.GaussianBlur(2.5 * s))
    body = Image.new("RGBA", big)
    draw = ImageDraw.Draw(body)
    draw.line(points + points[:2], fill=(18, 18, 26, 255), width=int(3.2 * s), joint="curve")
    draw.polygon(points, fill=(255, 255, 255, 255))
    shadow.alpha_composite(body)
    return shadow.resize(size, Image.LANCZOS), tip


def same(a, b):
    return max(high for _, high in ImageChops.difference(a.convert("RGB"), b.convert("RGB")).getextrema())


def animation(name, frames, **how):
    # 30 a second in whole milliseconds: 33, 33, 34
    spans = [round((i + 1) * 1000 / 30) - round(i * 1000 / 30) for i in range(len(frames))]
    frames[0].save(HERE / name, save_all=True, append_images=frames[1:], duration=spans, loop=0, **how)


def hero():
    pointer, tip = arrow()
    frames = []
    for i, (x, y) in enumerate(lines("hero.txt")):
        frame = lay(1200, 520, shot("hero", f"{i:03}.png"), f"hero {i}")
        frame.alpha_composite(pointer, (round(x + 1200 / 2 - MIDDLE) - tip, round(y) - tip))
        frame.putalpha(backdrop(1200, 520).getchannel("A"))
        frames.append(frame)
    # the frame after the last one is the first one again
    assert same(frames[0], frames.pop()) <= 3, "hero: the loop has a seam"
    animation("hero.webp", frames, quality=92, method=4)


def split():
    rows = lines("split.txt")
    frames = [lay_split(i) for i in range(len(rows))]
    assert rows[0][0] == 0 and rows[-1][0] == 0, "split: the loop does not start and end as one shape"
    animation("split.webp", frames, quality=85, method=4)

    # eight moments at equal steps of the circle's way, from the one shape to the two at rest
    parted = next(i for i, (s, _) in enumerate(rows) if s > .999)
    back_again = next(i for i in range(parted, len(rows)) if rows[i][0] < .99)
    moments = [0] + [next(i for i, (s, _) in enumerate(rows) if s >= k / 7) for k in range(1, 7)] + [back_again - 1]
    wide, high, gap, k = 376, 240, 12, .75
    fade = Image.linear_gradient("L").rotate(90).resize((44, high))  # the pill's left part goes out of each tile
    fade_left = Image.new("L", (wide, high), 255)
    fade_left.paste(fade, (0, 0))
    tiles = []
    for i in moments:
        stage = shot("split", f"{i:03}.png")
        right = round(rows[i][1])
        tile = stage.crop((right - 160, 0, right - 160 + wide, high))
        tile.putalpha(ImageChops.multiply(tile.getchannel("A"), fade_left))
        tiles.append(tile.resize((int(wide * k), int(high * k)), Image.LANCZOS))
    w = 8 * tiles[0].width + 9 * gap
    strip = backdrop(w, tiles[0].height).copy()
    for i, tile in enumerate(tiles):
        strip.alpha_composite(tile, (gap + i * (tile.width + gap), 0))
    strip.putalpha(backdrop(w, tiles[0].height).getchannel("A"))
    strip.save(HERE / "split.png", optimize=True)


def lay_split(i):
    stage = shot("split", f"{i:03}.png")  # already cut around the middle
    back = backdrop(*stage.size)
    out = back.copy()
    out.alpha_composite(stage)
    out.putalpha(back.getchannel("A"))
    return out


def assistant():
    """Its pill while it does a step, and under it the card that asks before it sends: two states in one picture."""
    stage = shot("still", "assistant-pill.png")
    stage.alpha_composite(shot("still", "assistant-card.png").crop((0, 0, stage.width, stage.height - 110)), (0, 110))
    lay(960, 520, stage, "assistant").save(HERE / "assistant.png", optimize=True)


def today():
    """The pill of an island with nothing on, and under it the card a click on it opens."""
    stage = shot("still", "today-pill.png")
    stage.alpha_composite(shot("still", "today-card.png").crop((0, 0, stage.width, stage.height - 110)), (0, 110))
    lay(960, 660, stage, "today").save(HERE / "today.png", optimize=True)


def inter(size, weight):
    font = ImageFont.truetype(FONT, size)
    font.set_variation_by_axes([min(size, 32), weight])  # optical size, weight
    return font


def social():
    """The open card at the top edge, as on a screen, and the name under it. A full rectangle: GitHub rounds it itself."""
    w, h = 1280, 640
    out = lay(w, h, shot("still", "card.png"), "social").convert("RGB")
    draw = ImageDraw.Draw(out)
    draw.text((w / 2, 516), "Dynamic Island for Windows", font=inter(56, 700), fill=INK, anchor="mm")
    draw.text((w / 2, 576), "Your music and your Claude Code sessions in one living black pill.", font=inter(29, 400),
              fill=SOFT, anchor="mm")
    out.save(HERE / "social.png", optimize=True)


def main():
    for name in STILLS:
        high = 240 if name in SLIM else HIGH.get(name, 600)
        lay(960, high, shot("still", f"{name}.png"), name).save(HERE / f"{name}.png", optimize=True)
    assistant()
    today()
    hero()
    split()
    social()
    sizes = {p.name: p.stat().st_size for p in sorted(HERE.glob("*.[pw]*[gp]"))}
    for name, size in sizes.items():
        w, h = Image.open(HERE / name).size
        print(f"{name:18}{size / 1024:8.0f} KB  {w} x {h}")
    total = sum(sizes.values())
    print(f"{'all':18}{total / 1024:8.0f} KB")
    assert sizes["hero.webp"] < 5 * 2**20, "hero.webp is over 5 MB"
    assert sizes["split.webp"] < 1.5 * 2**20, "split.webp is over 1.5 MB"
    assert total < 9 * 2**20, "the pictures are over 9 MB together"
    assert sizes["social.png"] < 2**20, "social.png is over 1 MB, more than GitHub takes"


if __name__ == "__main__":
    main()
