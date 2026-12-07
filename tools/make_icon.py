"""Draw PodBridge Companion's icon art, and render previews of the finished icon.

    uv run --with pillow python tools/make_icon.py

app/icon_art.png   white artwork (sync arrows around a music note). NanoApps' packager puts
                   it on the same glossy disc as the nano's own icons, in Info.plist's
                   HBIconColor (PodBridge's blue).
docs/icon.png      the finished icon at the iPod's size (112 px), as the packager draws it
docs/icon-512.png  the same, 512 px, for store listings

The disc below follows NanoApps' tools/build_apps.py make_png (gradient, top gloss,
1 px rim, drop shadow), scaled so the preview can be drawn at any size.
"""
import math
import plistlib
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw, ImageFilter

ROOT = Path(__file__).resolve().parent.parent
ART = 1024                                  # artwork canvas (square)


def draw_art() -> Image.Image:
    SS = 2
    S = ART * SS
    white = Image.new("L", (S, S), 0)
    d = ImageDraw.Draw(white)
    c = S / 2
    r, w = S * 0.395, S * 0.085             # sync ring radius and stroke

    # two arcs with arrowheads, clockwise: right side going down, left side going up
    for start in (-60, 120):
        span = 130
        R = r + w / 2                                   # PIL strokes inward from the box
        box = [c - R, c - R, c + R, c + R]
        d.arc(box, start, start + span, fill=255, width=int(w))
        # round off the tail
        a0 = math.radians(start)
        tx, ty = c + r * math.cos(a0), c + r * math.sin(a0)
        d.ellipse([tx - w / 2 + 1, ty - w / 2 + 1, tx + w / 2 - 1, ty + w / 2 - 1], fill=255)
        # arrowhead at the head end, pointing along the clockwise tangent
        a1 = math.radians(start + span)
        hx, hy = c + r * math.cos(a1), c + r * math.sin(a1)
        tx_, ty_ = -math.sin(a1), math.cos(a1)          # tangent (clockwise in screen coords)
        nx, ny = math.cos(a1), math.sin(a1)             # outward normal
        L, half = w * 1.55, w * 1.25
        tip = (hx + tx_ * L, hy + ty_ * L)
        base1 = (hx + nx * half - tx_ * w * 0.15, hy + ny * half - ty_ * w * 0.15)
        base2 = (hx - nx * half - tx_ * w * 0.15, hy - ny * half - ty_ * w * 0.15)
        d.polygon([tip, base1, base2], fill=255)

    # music note (two beamed eighth notes) in the middle
    u = S * 0.00088
    stem_w = 30 * u
    head_rx, head_ry = 78 * u, 58 * u
    xl, xr = c - 120 * u, c + 135 * u                  # stems' right edges
    yb_l, yb_r = c + 165 * u, c + 130 * u              # head centres
    top_l, top_r = c - 175 * u, c - 210 * u            # stem tops
    for xs, yb, top in ((xl, yb_l, top_l), (xr, yb_r, top_r)):
        d.rectangle([xs - stem_w, top, xs, yb - 10 * u], fill=255)
        head = Image.new("L", (S, S), 0)
        hd = ImageDraw.Draw(head)
        hcx, hcy = xs - head_rx + stem_w * 0.6, yb
        hd.ellipse([hcx - head_rx, hcy - head_ry, hcx + head_rx, hcy + head_ry], fill=255)
        head = head.rotate(22, center=(hcx, hcy), resample=Image.BICUBIC)
        white = ImageChops.lighter(white, head)
        d = ImageDraw.Draw(white)
    beam = 62 * u
    d.polygon([(xl - stem_w, top_l), (xr, top_r), (xr, top_r + beam), (xl - stem_w, top_l + beam)], fill=255)

    white = white.resize((ART, ART), Image.LANCZOS)
    # faint dark outline, like the packager's glyphs (about 0.5 px at the iPod's size)
    outline = white.filter(ImageFilter.MaxFilter(9)).point(lambda v: int(v * 0.20))
    img = Image.new("RGBA", (ART, ART), (0, 0, 0, 0))
    img.putalpha(outline)
    top = Image.new("RGBA", (ART, ART), (255, 255, 255, 0))
    top.putalpha(white)
    return Image.alpha_composite(img, top)


def _scale(rgb, f):
    return tuple(max(0, min(255, int(v * f))) for v in rgb)


def render(art: Image.Image, rgb, size: int) -> Image.Image:
    """NanoApps' make_png (art variant) at `size` px instead of 112."""
    k = size / 112
    SS = 4
    S = size * SS
    x0, y0 = int(round(12 * k * SS)), int(round(6 * k * SS))
    dw, dh = int(round(88 * k * SS)), int(round(89 * k * SS))
    x1, y1 = x0 + dw, y0 + dh
    img = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    sm = Image.new("L", (S, S), 0)
    ImageDraw.Draw(sm).ellipse([x0 + 4 * k * SS, y0 + 7 * k * SS, x1 - 4 * k * SS, y1 + 3 * k * SS], fill=70)
    sm = sm.filter(ImageFilter.GaussianBlur(3 * k * SS))
    sh = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    sh.putalpha(sm)
    img = Image.alpha_composite(img, sh)
    mask = Image.new("L", (S, S), 0)
    ImageDraw.Draw(mask).ellipse([x0, y0, x1, y1], fill=255)
    top, bot = _scale(rgb, 1.18), _scale(rgb, 0.86)
    grad = Image.new("RGBA", (S, S))
    gd = ImageDraw.Draw(grad)
    for y in range(S):
        t = min(1.0, max(0.0, (y - y0) / dh))
        gd.line([(0, y), (S, y)], fill=tuple(int(top[i] + (bot[i] - top[i]) * t) for i in range(3)) + (255,))
    grad.putalpha(mask)
    img = Image.alpha_composite(img, grad)
    axc = 12 + 88 / 2.0
    acu = (46 - 52) / (12 - axc) ** 2
    pts = [(0, 0), (S, 0)]
    for n in range(97):
        x = 112 * (96 - n) / 96
        pts.append((x * k * SS, (acu * (x - axc) ** 2 + 52) * k * SS))
    ga = Image.new("L", (S, S), 0)
    ImageDraw.Draw(ga).polygon(pts, fill=105)
    ga = ImageChops.multiply(ga, mask)
    gloss = Image.new("RGBA", (S, S), (255, 255, 255, 0))
    gloss.putalpha(ga)
    img = Image.alpha_composite(img, gloss)
    aw, ah = art.size
    sc = min(dw * 0.94 / aw, dh * 0.74 / ah)
    a2 = art.resize((max(1, int(aw * sc)), max(1, int(ah * sc))), Image.LANCZOS)
    layer = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    layer.paste(a2, (x0 + (dw - a2.size[0]) // 2, y0 + (dh - a2.size[1]) // 2 + SS), a2)
    layer.putalpha(ImageChops.multiply(layer.getchannel("A"), mask))
    img = Image.alpha_composite(img, layer)
    bw = max(SS, int(round(k * SS)))
    inner = Image.new("L", (S, S), 0)
    ImageDraw.Draw(inner).ellipse([x0 + bw, y0 + bw, x1 - bw, y1 - bw], fill=255)
    ring = ImageChops.subtract(mask, inner)
    bdr = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    bdr.putalpha(ring.point(lambda v: int(v * 0.25)))
    img = Image.alpha_composite(img, bdr)
    return img.resize((size, size), Image.LANCZOS)


def main():
    info = plistlib.loads((ROOT / "app/Info.plist").read_bytes())
    hexc = info["HBIconColor"].lstrip("#")
    rgb = tuple(int(hexc[i:i + 2], 16) for i in (0, 2, 4))
    art = draw_art()
    art.save(ROOT / "app/icon_art.png")
    (ROOT / "docs").mkdir(exist_ok=True)
    render(art, rgb, 112).save(ROOT / "docs/icon.png")
    render(art, rgb, 512).save(ROOT / "docs/icon-512.png")
    print("app/icon_art.png, docs/icon.png, docs/icon-512.png")


if __name__ == "__main__":
    main()
