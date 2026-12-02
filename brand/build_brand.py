#!/usr/bin/env python3
"""
build_brand.py - Draws the Outrun logo and writes every asset made from it.

The mark is the stalker: a dark round head with two angry, glowing eyes,
rushing at you (speed streaks behind it). The wordmark is OUTRUN in heavy
italic caps with two speed cuts through the lower letters, and the stalker's
eyes glow inside the O.

Watch assets are drawn for their exact pixel size (thresholded, then sheared a
whole pixel at a time) so stems keep one width and no edge pixel sits near 50%.
The app-store assets are SVG masters rendered with rsvg-convert.

    python3 brand/build_brand.py           # write everything
    python3 brand/build_brand.py --check   # fail if a written file would change

Needs Pillow and rsvg-convert (brew install librsvg).
"""

import io
import math
import os
import subprocess
import sys

from PIL import Image, ImageDraw

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BRAND = os.path.join(ROOT, "brand")
WATCH_IMAGES = os.path.join(ROOT, "outrun", "resources", "images")

SS = 16  # supersampling for coverage

# The app-store art isn't limited to the watch's 64 colors.
BLOOD = "#ff1f35"
NIGHT = "#0b0204"
HEAD = "#050102"


# --- Pixel drawing ---------------------------------------------------------


def coverage(w, h, shapes):
    """Coverage (0-255) of shapes drawn in order. A shape is
    (kind, args, keep): keep=1 adds ink, keep=0 cuts it back out."""
    im = Image.new("L", (w * SS, h * SS), 0)
    d = ImageDraw.Draw(im)
    for kind, args, keep in shapes:
        v = 255 if keep else 0
        if kind == "rrect":
            x0, y0, x1, y1, r = args
            d.rounded_rectangle([x0 * SS, y0 * SS, x1 * SS - 1, y1 * SS - 1],
                                radius=r * SS, fill=v)
        elif kind == "rect":
            x0, y0, x1, y1 = args
            d.rectangle([x0 * SS, y0 * SS, x1 * SS - 1, y1 * SS - 1], fill=v)
        elif kind == "poly":
            d.polygon([(x * SS, y * SS) for x, y in args], fill=v)
        elif kind == "ellipse":
            x0, y0, x1, y1 = args
            d.ellipse([x0 * SS, y0 * SS, x1 * SS - 1, y1 * SS - 1], fill=v)
    return im.resize((w, h), Image.BOX)


def threshold(img):
    return img.point(lambda v: 255 if v >= 128 else 0)


# --- Wordmark --------------------------------------------------------------

# One entry per watch size. H cap height, S stroke, W letter width, WO the O's
# width, G letter gap, ro/ri outer/inner corner radius, every: the italic
# shifts a row one pixel right every this many rows, cuts: the speed-cut rows,
# eye: (top row, rows, width, gap between the eyes on the top row).
WORDMARKS = {
    "wordmark.png": dict(H=24, S=5, W=17, WO=24, G=3, ro=7, ri=2, every=4,
                         cuts=(17, 20), eye=(9, 2, 4, 4)),
    "wordmark~200w.png": dict(H=32, S=7, W=23, WO=32, G=4, ro=9, ri=3, every=4,
                              cuts=(23, 27), eye=(12, 3, 5, 6)),
}


def letter_shapes(p):
    """Upright letters, each drawn from x=0 in its own box."""
    H, S, W, WO, ro, ri = p["H"], p["S"], p["W"], p["WO"], p["ro"], p["ri"]
    o = [("rrect", (0, 0, WO, H, ro), 1), ("rrect", (S, S, WO - S, H - S, ri), 0)]
    # U: an O whose top corners sit above the box (cut off), so its arms end
    # square.
    u = [("rrect", (0, -ro - 2, W, H, ro), 1),
         ("rrect", (S, -ro - 2, W - S, H - S, ri), 0),
         ("rect", (-1, -ro - 3, W + 1, 0), 0)]
    stem_x = (W - S) // 2
    t = [("rect", (0, 0, W, S), 1), ("rect", (stem_x, 0, stem_x + S, H), 1)]
    # R: stem, a bowl rounded on the right only, and a leg kicking out.
    mid = H // 2 - 1
    bowl_b = mid + S
    r = [
        ("rrect", (0, 0, W, bowl_b, ro), 1),
        ("rrect", (S, S, W - S, mid, ri), 0),
        ("rect", (0, 0, S + 2, bowl_b), 1),
        ("rect", (S, S, S + 2, mid), 0),
        ("rect", (0, 0, S, H), 1),
        ("poly", [(W - S - (3 * S) // 5, bowl_b - 1), (W - S + (2 * S) // 5, bowl_b - 1),
                  (W, H), (W - S - 1, H)], 1),
    ]
    n = [("rect", (0, 0, S, H), 1), ("rect", (W - S, 0, W, H), 1),
         ("poly", [(0, 0), (S + 1, 0), (W, H), (W - S - 1, H)], 1)]
    return [("O", WO, o), ("U", W, u), ("T", W, t), ("R", W, r), ("U", W, u), ("N", W, n)]


def upright_width(p):
    widths = [w for _, w, _ in letter_shapes(p)]
    return sum(widths) + p["G"] * (len(widths) - 1)


def shear_of(p, y):
    """How far row y moves right in the italic."""
    return (p["H"] - 1 - y) // p["every"]


def wordmark_bits(p):
    """The pixel wordmark: white letters on black, 1-bit."""
    H = p["H"]
    uw = upright_width(p)
    upright = Image.new("L", (uw, H), 0)
    x = 0
    for _, lw, shapes in letter_shapes(p):
        ink = threshold(coverage(lw, H, shapes))
        upright.paste(ink, (x, 0), mask=ink)
        x += lw + p["G"]
    for cy in p["cuts"]:
        ImageDraw.Draw(upright).line([(0, cy), (uw, cy)], fill=0)
    out = Image.new("L", (uw + shear_of(p, 0), H), 0)
    for y in range(H):
        out.paste(upright.crop((0, y, uw, y + 1)), (shear_of(p, y), y))
    return out.convert("1")


def eye_rows(p):
    """The eyes in the O as (row, left x, right x, width), after the shear.
    Each row steps a pixel in toward the middle: an angry squint."""
    top, rows, ew, gap = p["eye"]
    out = []
    for i in range(rows):
        y = top + i
        g = gap - 2 * i
        dx = shear_of(p, y)
        out.append((y, (p["WO"] - g) // 2 - ew + dx, (p["WO"] + g) // 2 + dx, ew))
    return out


# --- Launcher icon (25x25) -------------------------------------------------

ICON = 25
ICON_DISC = (6, 3, 24, 21)  # 18 px across, centered on (15, 12)
ICON_STREAKS = [(7, 1, 5), (11, 1, 4), (15, 1, 5)]  # (top row, x0, x1), 2 rows each
# Angry slits cut out of the head: (row, x0, x1), x1 exclusive.
ICON_EYES = [(10, 10, 13), (11, 11, 14), (10, 17, 20), (11, 16, 19)]


def icon_alpha(antialias):
    disc = coverage(ICON, ICON, [("ellipse", ICON_DISC, 1)])
    a = disc if antialias else threshold(disc)
    d = ImageDraw.Draw(a)
    for top, x0, x1 in ICON_STREAKS:
        d.rectangle([x0, top, x1 - 1, top + 1], fill=255)
    for row, x0, x1 in ICON_EYES:
        d.rectangle([x0, row, x1 - 1, row], fill=0)
    return a


def menu_icon_bw():
    """Black on white, no transparency: aplite's launcher inverts it on the
    selected row, and diorite and flint read transparency as white anyway."""
    return icon_alpha(False).point(lambda v: 0 if v else 255).convert("1")


def menu_icon_color():
    """Black on transparent, edges antialiased to the watch's four alpha
    levels. The launcher shows app icons in greyscale on color watches."""
    im = Image.new("RGBA", (ICON, ICON), (0, 0, 0, 0))
    im.putalpha(icon_alpha(True).point(lambda v: int(round(v / 85.0)) * 85))
    return im


# --- SVG masters -----------------------------------------------------------


def svg_wordmark(p, fill, mask_id):
    """The wordmark as vector: the same letters, sheared smoothly. Returns
    (mask, body, width) in the wordmark's own units (cap height H)."""
    H = p["H"]
    k = 1.0 / p["every"]
    parts = []
    xo = 0
    for _, lw, shapes in letter_shapes(p):
        for kind, args, keep in shapes:
            col = "#fff" if keep else "#000"
            if kind == "rrect":
                x0, y0, x1, y1, r = args
                parts.append('<rect x="%g" y="%g" width="%g" height="%g" rx="%g" fill="%s"/>'
                             % (x0 + xo, y0, x1 - x0, y1 - y0, r, col))
            elif kind == "rect":
                x0, y0, x1, y1 = args
                parts.append('<rect x="%g" y="%g" width="%g" height="%g" fill="%s"/>'
                             % (x0 + xo, y0, x1 - x0, y1 - y0, col))
            elif kind == "poly":
                pts = " ".join("%g,%g" % (px + xo, py) for px, py in args)
                parts.append('<polygon points="%s" fill="%s"/>' % (pts, col))
        xo += lw + p["G"]
    for cy in p["cuts"]:
        parts.append('<rect x="-4" y="%g" width="%g" height="1" fill="#000"/>' % (cy, xo + 8))
    w = upright_width(p) + (H - 1) * k
    mask = ('<mask id="%s" maskUnits="userSpaceOnUse" x="-10" y="-10" width="%g" height="%g">'
            '<g transform="translate(%g 0) skewX(%g)">%s</g></mask>'
            % (mask_id, w + 20, H + 20, (H - 1) * k, -math.degrees(math.atan(k)), "".join(parts)))
    body = ('<rect x="-10" y="-10" width="%g" height="%g" fill="%s" mask="url(#%s)"/>'
            % (w + 20, H + 20, fill, mask_id))
    return mask, body, w


def svg_eyes(p, fill, attrs=""):
    """The eyes in the vector O, in the wordmark's units."""
    rects = []
    for row, left, right, ew in eye_rows(p):
        for x in (left, right):
            rects.append('<rect x="%g" y="%g" width="%g" height="1.02"/>' % (x, row, ew))
    return '<g fill="%s" %s>%s</g>' % (fill, attrs, "".join(rects))


def glow_filter(fid, sd):
    return ('<filter id="%s" x="-1" y="-2" width="3" height="5">'
            '<feGaussianBlur stdDeviation="%g" result="b"/>'
            '<feMerge><feMergeNode in="b"/><feMergeNode in="b"/><feMergeNode in="SourceGraphic"/>'
            '</feMerge></filter>' % (fid, sd))


def sky(cx, cy):
    return ('<radialGradient id="sky" cx="%g" cy="%g" r="0.8">'
            '<stop offset="0" stop-color="#5c0613"/><stop offset="0.5" stop-color="#22040a"/>'
            '<stop offset="1" stop-color="%s"/></radialGradient>' % (cx, cy, NIGHT))


def eclipse(cx, cy, r, glow_sd):
    """The big mark: the stalker's head eclipsing a blood-red corona, the lower
    half cut by stripes like an outrun sunset. Returns (defs, body)."""
    eye_w, eye_h = r * 0.42, r * 0.14
    eye_y, gap, slant = cy - r * 0.20, r * 0.20, r * 0.10
    lx1 = cx - gap / 2
    lx0 = lx1 - eye_w
    rx0 = cx + gap / 2
    rx1 = rx0 + eye_w
    # Slits: high at the outer corner, low at the nose, tapered outward.
    left = "%g,%g %g,%g %g,%g %g,%g" % (lx0, eye_y - slant, lx1, eye_y + slant,
                                         lx1, eye_y + slant + eye_h,
                                         lx0 + eye_w * 0.25, eye_y - slant + eye_h)
    right = "%g,%g %g,%g %g,%g %g,%g" % (rx1, eye_y - slant, rx0, eye_y + slant,
                                          rx0, eye_y + slant + eye_h,
                                          rx1 - eye_w * 0.25, eye_y - slant + eye_h)
    stripes = "".join(
        '<rect x="%g" y="%g" width="%g" height="%g" fill="#000"/>'
        % (cx - r - 2, cy + r * off, 2 * r + 4, r * h)
        for off, h in [(0.30, 0.035), (0.48, 0.055), (0.64, 0.075), (0.80, 0.095)])
    defs = (
        '<radialGradient id="corona"><stop offset="0.58" stop-color="%s" stop-opacity="0.95"/>'
        '<stop offset="0.66" stop-color="%s" stop-opacity="0.45"/>'
        '<stop offset="1" stop-color="%s" stop-opacity="0"/></radialGradient>%s'
        '<mask id="head" maskUnits="userSpaceOnUse" x="%g" y="%g" width="%g" height="%g">'
        '<circle cx="%g" cy="%g" r="%g" fill="#fff"/>%s</mask>'
        % (BLOOD, BLOOD, BLOOD, glow_filter("glow", glow_sd), cx - r - 4, cy - r - 4,
           2 * r + 8, 2 * r + 8, cx, cy, r, stripes))
    body = (
        '<circle cx="%g" cy="%g" r="%g" fill="url(#corona)"/>'
        '<rect x="%g" y="%g" width="%g" height="%g" fill="%s" mask="url(#head)"/>'
        '<g filter="url(#glow)" fill="%s"><polygon points="%s"/><polygon points="%s"/></g>'
        % (cx, cy, r * 1.45, cx - r - 2, cy - r - 2, 2 * r + 4, 2 * r + 4, HEAD, BLOOD,
           left, right))
    return defs, body


def icon_svg():
    """App-store icon master (144x144, full bleed)."""
    defs, body = eclipse(80, 70, 40, 2.2)
    streaks = "".join('<rect x="%g" y="%g" width="%g" height="7" rx="3.5" fill="%s"/>'
                      % (x0, y, x1 - x0, HEAD)
                      for y, x0, x1 in [(50, 14, 30), (66, 8, 26), (82, 14, 30)])
    return ('<svg xmlns="http://www.w3.org/2000/svg" width="144" height="144" viewBox="0 0 144 144">'
            '<defs>%s%s</defs><rect width="144" height="144" fill="url(#sky)"/>%s%s</svg>'
            % (sky(0.56, 0.48), defs, body, streaks))


def banner_svg():
    """App-store banner master (720x320): the wordmark beside the eclipse."""
    p = WORDMARKS["wordmark.png"]
    defs, body = eclipse(560, 168, 104, 4.5)
    mask, wm, _ = svg_wordmark(p, "#ffffff", "wm")
    x0, y0, scale = 52, 112, 3.0
    return ('<svg xmlns="http://www.w3.org/2000/svg" width="720" height="320" viewBox="0 0 720 320">'
            '<defs>%s%s%s%s</defs><rect width="720" height="320" fill="url(#sky)"/>%s'
            '<g transform="translate(%g %g) scale(%g)">%s%s</g>'
            '<text x="%g" y="%g" fill="#ff8a95" font-family="Avenir Next Condensed, Helvetica Neue,'
            ' Arial, sans-serif" font-weight="700" font-size="22" letter-spacing="4.5">'
            'THE HORROR PACER FOR PEBBLE</text></svg>'
            % (sky(0.76, 0.52), defs, mask, glow_filter("eyeglow", 0.35), body, x0, y0, scale,
               wm, svg_eyes(p, BLOOD, 'filter="url(#eyeglow)"'), x0 + 4, y0 + p["H"] * scale + 40))


def wordmark_svg():
    """The vector wordmark alone, white with blood-red eyes, on transparent."""
    p = WORDMARKS["wordmark.png"]
    mask, wm, w = svg_wordmark(p, "#ffffff", "wm")
    return ('<svg xmlns="http://www.w3.org/2000/svg" width="%g" height="%g" viewBox="0 0 %g %g">'
            '<defs>%s</defs>%s%s</svg>'
            % (w * 10, p["H"] * 10, w, p["H"], mask, wm, svg_eyes(p, BLOOD)))


# --- Writing ---------------------------------------------------------------


def png_bytes(img):
    buf = io.BytesIO()
    img.save(buf, "PNG", optimize=True)
    return buf.getvalue()


def rsvg(svg_text, w, h):
    return subprocess.run(["rsvg-convert", "-w", str(w), "-h", str(h), "-f", "png"],
                          input=svg_text.encode(), stdout=subprocess.PIPE, check=True).stdout


def outputs():
    files = {
        os.path.join(WATCH_IMAGES, "menu_icon~bw.png"): png_bytes(menu_icon_bw()),
        os.path.join(WATCH_IMAGES, "menu_icon~color.png"): png_bytes(menu_icon_color()),
    }
    for name, p in WORDMARKS.items():
        files[os.path.join(WATCH_IMAGES, name)] = png_bytes(wordmark_bits(p))
    icon, banner = icon_svg(), banner_svg()
    files[os.path.join(BRAND, "outrun-icon.svg")] = icon.encode()
    files[os.path.join(BRAND, "outrun-banner.svg")] = banner.encode()
    files[os.path.join(BRAND, "outrun-wordmark.svg")] = wordmark_svg().encode()
    files[os.path.join(BRAND, "png", "outrun-icon-144.png")] = rsvg(icon, 144, 144)
    files[os.path.join(BRAND, "png", "outrun-icon-80.png")] = rsvg(icon, 80, 80)
    files[os.path.join(BRAND, "png", "outrun-banner-720x320.png")] = rsvg(banner, 720, 320)
    return files


def main():
    check = "--check" in sys.argv
    stale = []
    for path, data in sorted(outputs().items()):
        old = open(path, "rb").read() if os.path.exists(path) else None
        if old == data:
            continue
        if check:
            stale.append(path)
            continue
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "wb") as f:
            f.write(data)
        print("wrote", os.path.relpath(path, ROOT))
    for name, p in WORDMARKS.items():
        print("%s %dx%d, eyes (row, left x, right x, width): %s"
              % (name, wordmark_bits(p).size[0], p["H"], eye_rows(p)))
    if stale:
        print("out of date (run python3 brand/build_brand.py):")
        for path in stale:
            print("  " + os.path.relpath(path, ROOT))
        sys.exit(1)


if __name__ == "__main__":
    main()
