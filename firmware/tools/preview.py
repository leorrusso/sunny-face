#!/usr/bin/env python3
"""Generates PNGs of each expression and reaction, mirroring src/face.cpp (same
constants and primitives). Usage: python3 tools/preview.py [output_dir]"""
import math, sys, os
from PIL import Image, ImageDraw, ImageFont

S = 4                       # supersampling for smooth edges
CX = 120
NAMES = ["idle", "happy", "thinking", "listening", "talking", "sleeping", "sad"]
RX_NAMES = ["happy", "surprised", "giggle", "wink", "hearts", "dizzy", "tongue", "angry", "yawn"]
# eyeW eyeH eyeY eyeGap radius lookX lookY happy sad blush mouth  (same as kTargets)
T = {
    "idle":      (46, 66, 98, 42, 20, 0, 0, 0, 0, 0, 0),
    "happy":     (50, 62, 96, 42, 22, 0, 0, 1, 0, 1, 1),
    "thinking":  (42, 56, 94, 42, 18, 12, -12, 0, 0, 0, 0),
    "listening": (50, 72, 98, 42, 22, 0, 0, 0, 0, 0, 0),
    "talking":   (46, 62, 96, 42, 20, 0, 0, 0, 0, 0, 0),
    "sleeping":  (48, 6, 108, 42, 3, 0, 0, 0, 0, 0, 0),
    "sad":       (46, 58, 104, 42, 20, 0, 4, 0, 18, 0, -1),
}
RX = {
    "happy":     (50, 62, 96, 42, 22, 0, 0, 1, 0, 1, 1),
    "surprised": (56, 80, 90, 40, 28, 0, -2, 0, 0, 0, 0),
    "giggle":    (48, 34, 100, 42, 14, 0, 0, 1, 0, 1, 1),
    "wink":      (50, 62, 96, 42, 22, 0, 0, 0.35, 0, 0.7, 0.9),
    "hearts":    (52, 56, 96, 42, 20, 0, 0, 0, 0, 1, 0.9),
    "dizzy":     (52, 68, 96, 42, 24, 0, 0, 0, 0, 0, 0),
    "tongue":    (50, 48, 96, 42, 18, 0, 0, 0.75, 0, 0.55, 1),
    "angry":     (44, 48, 100, 42, 16, 0, 2, 0, 10, 0, -0.7),
    "yawn":      (50, 14, 102, 42, 6, 0, 4, 0, 0, 0, 0),
}
FONT_DIR = "/usr/share/fonts/truetype/dejavu/"
ACCENT_DEFAULT = 0x7C3AED

def s(v): return v * S

def hexcol(n):
    return "#{:06X}".format(n & 0xFFFFFF)

def lerp_color(a, b, t):
    t = max(0.0, min(1.0, t))
    ar, ag, ab = (a >> 16) & 255, (a >> 8) & 255, a & 255
    br, bg, bb = (b >> 16) & 255, (b >> 8) & 255, b & 255
    r = int(ar + (br - ar) * t)
    g = int(ag + (bg - ag) * t)
    bl = int(ab + (bb - ab) * t)
    return (r << 16) | (g << 8) | bl

def palette(dark=False, accent=ACCENT_DEFAULT):
    if dark:
        bg, ink, muted, tongue = 0x16141E, 0xF2EFEA, 0x9A96A8, 0xFF8AA0
    else:
        bg, ink, muted, tongue = 0xFAF7F2, 0x1E1B2E, 0x8A8698, 0xE85A7A
    soft = lerp_color(bg, accent, 0.38)
    return dict(bg=bg, ink=ink, muted=muted, tongue=tongue, accent=accent, soft=soft,
                BG=hexcol(bg), INK=hexcol(ink), MUTED=hexcol(muted), TONGUE=hexcol(tongue),
                ACCENT=hexcol(accent), SOFT=hexcol(soft))

def ellipse(d, cx, cy, rx, ry, col):
    d.ellipse([s(cx - rx), s(cy - ry), s(cx + rx), s(cy + ry)], fill=col)

def circle(d, cx, cy, r, col):
    d.ellipse([s(cx - r), s(cy - r), s(cx + r), s(cy + r)], fill=col)

def arc(img, cx, cy, r0, r1, a0, a1, col):
    m = Image.new("L", img.size, 0)
    md = ImageDraw.Draw(m)
    md.pieslice([s(cx - r1), s(cy - r1), s(cx + r1), s(cy + r1)], a0, a1, fill=255)
    md.ellipse([s(cx - r0), s(cy - r0), s(cx + r0), s(cy + r0)], fill=0)
    img.paste(Image.new("RGB", img.size, col), (0, 0), m)

def heart(d, cx, cy, w, h, col):
    r = w * 0.28
    circle(d, cx - w * 0.22, cy - h * 0.10, r, col)
    circle(d, cx + w * 0.22, cy - h * 0.10, r, col)
    d.polygon([
        (s(cx - w * 0.50), s(cy - h * 0.02)),
        (s(cx + w * 0.50), s(cy - h * 0.02)),
        (s(cx), s(cy + h * 0.55)),
    ], fill=col)

def eye(d, pal, p, cx, cy, side, open_=1.0, happy=None):
    if happy is None:
        happy = p["happy"]
    w, h, r = p["eyeW"], p["eyeH"], p["radius"]
    he = max(4, h * open_)
    rr = min(r, he / 2)
    d.rounded_rectangle([s(cx - w / 2), s(cy - he / 2), s(cx + w / 2), s(cy + he / 2)],
                        radius=s(rr), fill=pal["INK"])
    if happy > 0.02:
        ecy = cy + h * (0.35 + (1 - happy) * 1.0)
        ellipse(d, cx, ecy, w * 0.62, h * 0.55, pal["BG"])
    if p["sad"] > 0.5:
        top = cy - he / 2
        outer = cx + side * (w / 2 + 2)
        inner = cx - side * (w / 2 + 2)
        d.polygon([(s(outer), s(top - 2)), (s(inner), s(top - 2)),
                   (s(outer), s(top + p["sad"] * open_))], fill=pal["BG"])

def params_of(src, name):
    return dict(zip(
        ["eyeW", "eyeH", "eyeY", "eyeGap", "radius", "lookX", "lookY", "happy", "sad", "blush", "mouth"],
        src[name]))

USAGE_R0, USAGE_R1 = 114, 118
USAGE_AMBER, USAGE_RED = 0xF59E0B, 0xEF4444

def usage_ring(img, pal, pct, busy=False, note="", caption="", clock=None, head=40.0, pulse=0.55):
    """ESPELHA Face::drawUsage (src/face.cpp)."""
    p = max(0.0, min(100.0, pct if pct is not None else 0.0))
    col = USAGE_RED if p >= 90 else USAGE_AMBER if p >= 75 else pal["accent"]
    rm = (USAGE_R0 + USAGE_R1) / 2
    arc(img, CX, CX, USAGE_R0, USAGE_R1, 0, 360, hexcol(lerp_color(pal["bg"], pal["muted"], 0.14)))
    fill = col
    if busy:
        fill = lerp_color(lerp_color(pal["bg"], col, 0.35), col, pulse)
    deg = p * 3.6
    d = ImageDraw.Draw(img)
    if deg >= 1:
        arc(img, CX, CX, USAGE_R0, USAGE_R1, 270, 270 + deg, hexcol(fill))
        d = ImageDraw.Draw(img)
        circle(d, CX, CX - rm, 2, hexcol(fill))
        a = math.radians(deg - 90)
        circle(d, CX + math.cos(a) * rm, CX + math.sin(a) * rm, 2, hexcol(fill))
    if busy:
        arc(img, CX, CX, USAGE_R0, USAGE_R1, 270 + head, 270 + head + 26, hexcol(col))
        d = ImageDraw.Draw(img)
    if caption:
        return
    txt = note or ("%d%%" % round(pct) if pct is not None else "")
    if not txt:
        return
    f = ImageFont.truetype(FONT_DIR + "DejaVuSans.ttf", s(11))
    tcol = pal["INK"] if note else (hexcol(col) if p >= 75 else pal["MUTED"])
    d.text((s(CX), s(196 if clock else 210)), txt, font=f, fill=tcol, anchor="mm")

def frame(p, pal, *, name=None, reaction=None, caption="", offline=False, clock=None,
          usage=None, usage_busy=False, usage_note=""):
    img = Image.new("RGB", (s(240), s(240)), pal["BG"])
    d = ImageDraw.Draw(img)
    y = p["eyeY"] + p["lookY"]
    lx = CX - p["eyeGap"] + p["lookX"]
    rx = CX + p["eyeGap"] + p["lookX"]

    if reaction == "hearts":
        heart(d, lx, y, p["eyeW"] + 4, p["eyeH"], pal["ACCENT"])
        heart(d, rx, y, p["eyeW"] + 4, p["eyeH"], pal["ACCENT"])
    elif reaction == "dizzy":
        for si, cx in enumerate((lx, rx)):
            er = p["radius"] + 2
            circle(d, cx, y, er + 6, pal["INK"])
            circle(d, cx, y, er + 1, pal["BG"])
            ang = 0.8 + (1.2 if si else 0)
            for i in range(14):
                a = ang + i * 0.48
                rad = 2 + i * 1.05
                pr = 3 if i > 9 else 2
                circle(d, cx + math.cos(a) * rad, y + math.sin(a) * rad, pr, pal["INK"])
    else:
        happy_l = happy_r = p["happy"]
        open_l = open_r = 1.0
        if reaction == "wink":
            open_l, happy_l = 1.0, 1.0  # left eye blinking (arc)
        eye(d, pal, p, lx, y, -1, open_l, happy_l)
        eye(d, pal, p, rx, y, +1, open_r, happy_r)

    my = 152
    if reaction == "surprised":
        ellipse(d, CX, my + 2, 8, 11, pal["INK"])
    elif reaction == "yawn":
        ellipse(d, CX, my + 2, 18, 24, pal["INK"])
        inner = hexcol(lerp_color(int(pal["INK"].lstrip("#"), 16),
                                  int(pal["BG"].lstrip("#"), 16), 0.35))
        ellipse(d, CX, my + 4, 18 * 0.55, 24 * 0.55, inner)
    elif reaction == "tongue":
        arc(img, CX, my - 12, 13, 17, 35, 145, pal["INK"])
        d = ImageDraw.Draw(img)
        ellipse(d, CX + 4, my + 6, 8, 11, pal["TONGUE"])
        d.line([s(CX + 4), s(my + 1), s(CX + 4), s(my + 11)],
               fill=hexcol(lerp_color(int(pal["TONGUE"].lstrip("#"), 16),
                                      int(pal["INK"].lstrip("#"), 16), 0.25)), width=s(1))
    elif reaction == "dizzy":
        arc(img, CX, my - 8, 8, 11, 40, 140, pal["INK"])
        d = ImageDraw.Draw(img)
    elif name == "talking" and not reaction:
        ellipse(d, CX, my, 12, 10, pal["INK"])
    elif p["mouth"] > 0.5:
        arc(img, CX, my - 12, 13, 17, 35, 145, pal["INK"])
        d = ImageDraw.Draw(img)
    elif p["mouth"] < -0.5:
        arc(img, CX, my + 14, 13, 17, 215, 325, pal["INK"])
        d = ImageDraw.Draw(img)
    d = ImageDraw.Draw(img)

    if p["blush"] > 0.05 and reaction != "angry":
        ellipse(d, CX - 66, 136, 13, 7, pal["SOFT"])
        ellipse(d, CX + 66, 136, 13, 7, pal["SOFT"])

    if reaction == "angry":
        puff = hexcol(lerp_color(int(pal["BG"].lstrip("#"), 16),
                                 int(pal["TONGUE"].lstrip("#"), 16), 0.45))
        ellipse(d, CX - 70, 132, 16, 11, puff)
        ellipse(d, CX + 70, 132, 16, 11, puff)
        up = y - p["eyeH"] * 0.72
        d.line([s(lx - 18), s(up - 6), s(lx + 16), s(up + 4)], fill=pal["INK"], width=max(1, int(round(s(3.2)))))
        d.line([s(rx + 18), s(up - 6), s(rx - 16), s(up + 4)], fill=pal["INK"], width=max(1, int(round(s(3.2)))))
    elif not reaction:
        if name == "thinking":
            active = 1
            for i in range(3):
                ellipse(d, CX - 16 + i * 16, 152 - (4 if i == active else 0), 5, 5,
                        pal["ACCENT"] if i == active else pal["SOFT"])
        if name == "listening":
            for ring in range(2):
                col = pal["ACCENT"] if ring == 0 else pal["SOFT"]
                r0 = 90 + ring * 11
                arc(img, CX, 98, r0, r0 + 4, -20, 20, col)
                arc(img, CX, 98, r0, r0 + 4, 160, 200, col)
            d = ImageDraw.Draw(img)
        if name == "sleeping":
            pz = 0.3
            f1 = ImageFont.truetype(FONT_DIR + "DejaVuSans-Bold.ttf", s(13))
            f2 = ImageFont.truetype(FONT_DIR + "DejaVuSans-Bold.ttf", s(18))
            d.text((s(158), s(72 - pz * 10)), "z", font=f1, fill=pal["ACCENT"], anchor="mm")
            d.text((s(176), s(54 - pz * 10)), "Z", font=f2, fill=pal["ACCENT"], anchor="mm")

    if caption:
        f = ImageFont.truetype(FONT_DIR + "DejaVuSans.ttf", s(13))
        words, lines, cur = caption[:40].split(), [], ""
        for wd in words:
            t = (cur + " " + wd).strip()
            if d.textlength(t, font=f) <= s(168) or not cur:
                cur = t
            else:
                lines.append(cur); cur = wd
        if cur:
            lines.append(cur)
        for i, ln in enumerate(lines[:2]):
            d.text((s(CX), s(176 + i * 18)), ln, font=f, fill=pal["INK"], anchor="mt")
    if clock:
        f = ImageFont.truetype(FONT_DIR + "DejaVuSans.ttf", s(16))
        d.text((s(CX), s(214)), clock, font=f, fill=pal["MUTED"], anchor="mm")
    if offline:
        x, yy = CX, 46
        arc(img, x, yy, 15, 18, 225, 315, pal["MUTED"])
        arc(img, x, yy, 8, 11, 225, 315, pal["MUTED"])
        d = ImageDraw.Draw(img)
        ellipse(d, x, yy - 2, 2, 2, pal["MUTED"])
        d.line([s(x - 12), s(yy - 22), s(x + 12), s(yy + 2)], fill=pal["ACCENT"], width=max(1, int(round(s(3)))))
    if usage is not None or usage_busy:
        usage_ring(img, pal, usage, usage_busy, usage_note, caption, clock)

    img = img.resize((240, 240), Image.LANCZOS)
    out = Image.new("RGB", (280, 280), "#2A2733" if not pal["bg"] == 0x16141E else "#0E0C14")
    # frame: sheet background slightly darker than the theme
    out = Image.new("RGB", (280, 280), "#0E0C14" if pal["bg"] == 0x16141E else "#2A2733")
    mask = Image.new("L", (240 * S, 240 * S), 0)
    ImageDraw.Draw(mask).ellipse([0, 0, 240 * S - 1, 240 * S - 1], fill=255)
    # re-render at full res already resized; rebuild mask at 240
    mask = Image.new("L", (240, 240), 0)
    ImageDraw.Draw(mask).ellipse([0, 0, 239, 239], fill=255)
    out.paste(img, (20, 20), mask)
    return out

def render(name, caption="", offline=False, dark=False, clock=None, accent=ACCENT_DEFAULT, **kw):
    pal = palette(dark, accent)
    return frame(params_of(T, name), pal, name=name, caption=caption, offline=offline, clock=clock, **kw)

def render_rx(name, dark=False, accent=ACCENT_DEFAULT):
    pal = palette(dark, accent)
    return frame(params_of(RX, name), pal, reaction=name)

def sheet(tiles, cols, bg, label_fill="#EDE9FE"):
    rows = (len(tiles) + cols - 1) // cols
    img = Image.new("RGB", (cols * 280, rows * 310), bg)
    f = ImageFont.truetype(FONT_DIR + "DejaVuSans.ttf", 16)
    sd = ImageDraw.Draw(img)
    for i, (n, im) in enumerate(tiles):
        x, y = (i % cols) * 280, (i // cols) * 310
        img.paste(im, (x, y))
        sd.text((x + 140, y + 292), n, font=f, fill=label_fill, anchor="mm")
    return img


# ------------------------------------------------------------- watchface
# MIRRORS Face::drawWatch in src/face.cpp (same measurements).
WEEKDAYS = ["seg", "ter", "qua", "qui", "sex", "s\u00e1b", "dom"]   # datetime.weekday()
MONTHS = ["jan", "fev", "mar", "abr", "mai", "jun", "jul", "ago", "set", "out", "nov", "dez"]

def pil_arc(img, cx, cy, r0, r1, a0, a1, col):
    arc(img, cx, cy, r0, r1, a0, a1, col)

def watch_frame(pal, *, hh="19", mm="05", sec=38.4, date=(2, 18, 11), expr="idle",
                caption="", wifi="online"):
    img = Image.new("RGB", (s(240), s(240)), pal["BG"])
    track = hexcol(lerp_color(pal["bg"], pal["muted"], 0.16))
    tick = hexcol(lerp_color(pal["bg"], pal["muted"], 0.55))
    arc(img, CX, CX, 111, 117, 0, 360, track)
    d = ImageDraw.Draw(img)
    for i in range(12):
        a = math.radians(i * 30 - 90)
        q = i % 3 == 0
        circle(d, CX + math.cos(a) * 102, CX + math.sin(a) * 102, 3 if q else 2, pal["MUTED"] if q else tick)
    deg = sec * 6
    if deg > 0.5:
        arc(img, CX, CX, 111, 117, 270, 270 + deg, pal["ACCENT"])
        d = ImageDraw.Draw(img)
        circle(d, CX, CX - 114, 3, pal["ACCENT"])
    a = math.radians(deg - 90)
    hx, hy = CX + math.cos(a) * 114, CX + math.sin(a) * 114
    circle(d, hx, hy, 6, pal["ACCENT"])
    circle(d, hx, hy, 2, pal["BG"])

    # mini face (k = 0.30)
    p = params_of(T, expr)
    k = 0.30
    mp = dict(p)
    mp["eyeW"] = max(6, p["eyeW"] * k); mp["eyeH"] = max(3, p["eyeH"] * k)
    mp["radius"] = p["radius"] * k; mp["sad"] = p["sad"] * k
    gap = p["eyeGap"] * 0.34
    y = 58 + (p["eyeY"] - 98) * k + p["lookY"] * k
    x0 = CX + p["lookX"] * k
    eye(d, pal, mp, x0 - gap, y, -1)
    eye(d, pal, mp, x0 + gap, y, +1)
    if p["blush"] > 0.3:
        ellipse(d, CX - gap - 9, 58 + 9, 4, 2, pal["SOFT"])
        ellipse(d, CX + gap + 9, 58 + 9, 4, 2, pal["SOFT"])

    # HH:MM (baseline 132)
    f = ImageFont.truetype(FONT_DIR + "DejaVuSans.ttf", s(56))
    wh, wc, wm = (d.textlength(t, font=f) for t in (hh, ":", mm))
    x = s(CX) - (wh + wc + wm + s(1)) / 2
    for b in (0, s(1)):
        d.text((x + b, s(132)), hh, font=f, fill=pal["INK"], anchor="ls")
        d.text((x + wh + b, s(130)), ":", font=f, fill=pal["ACCENT"], anchor="ls")
        d.text((x + wh + wc + b, s(132)), mm, font=f, fill=pal["INK"], anchor="ls")

    # date in pt-BR
    wd_i, day, mon = date
    f2 = ImageFont.truetype(FONT_DIR + "DejaVuSans.ttf", s(15))
    wd, rest = WEEKDAYS[wd_i], ", %d %s" % (day, MONTHS[mon - 1])
    w1, w2 = d.textlength(wd, font=f2), d.textlength(rest, font=f2)
    dx = s(CX) - (w1 + w2) / 2
    d.text((dx, s(156)), wd, font=f2, fill=pal["ACCENT"], anchor="lm")
    d.text((dx + w1, s(156)), rest, font=f2, fill=pal["MUTED"], anchor="lm")

    if caption:
        f3 = ImageFont.truetype(FONT_DIR + "DejaVuSans.ttf", s(13))
        line = caption
        if d.textlength(line, font=f3) > s(150):
            while line and d.textlength(line + "...", font=f3) > s(150):
                line = line[:-1]
            line = line.rstrip() + "..."
        d.text((s(CX), s(180)), line, font=f3, fill=pal["INK"], anchor="mm")

    # wi-fi
    col = pal["ACCENT"] if wifi == "online" else pal["MUTED"]
    wx, wy = CX, 207
    arc(img, wx, wy, 10, 12, 225, 315, col)
    arc(img, wx, wy, 5, 7, 225, 315, col)
    d = ImageDraw.Draw(img)
    circle(d, wx, wy - 1, 2, col)
    if wifi == "offline":
        d.line([s(wx - 8), s(wy - 14), s(wx + 8), s(wy + 1)], fill=pal["TONGUE"], width=max(1, int(round(s(1.4)))))

    img = img.resize((240, 240), Image.LANCZOS)
    out = Image.new("RGB", (280, 280), "#0E0C14" if pal["bg"] == 0x16141E else "#2A2733")
    mask = Image.new("L", (240, 240), 0)
    ImageDraw.Draw(mask).ellipse([0, 0, 239, 239], fill=255)
    out.paste(img, (20, 20), mask)
    return out

def render_watch(dark=False, accent=ACCENT_DEFAULT, **kw):
    return watch_frame(palette(dark, accent), **kw)

if __name__ == "__main__":
    outdir = sys.argv[1] if len(sys.argv) > 1 else "preview"
    os.makedirs(outdir, exist_ok=True)
    tiles = []
    for n in NAMES:
        im = render(n)
        im.save(f"{outdir}/{n}.png")
        tiles.append((n, im))
    extra = [
        ("talking_legenda", render("talking", caption="Oi Leo! Seu DAS vence dia 20.")),
        ("offline", render("idle", offline=True)),
        ("idle_relogio", render("idle", clock="19:05")),
    ]
    for n, im in extra:
        im.save(f"{outdir}/{n}.png")
        tiles.append((n, im))
    sheet(tiles, 3, "#1A1822").save(f"{outdir}/todas.png")

    # dark theme
    dark_tiles = []
    for n in NAMES:
        im = render(n, dark=True)
        im.save(f"{outdir}/{n}_dark.png")
        dark_tiles.append((n, im))
    dark_tiles.append(("talking_legenda", render("talking", caption="Oi Leo! Seu DAS vence dia 20.", dark=True)))
    dark_tiles.append(("offline", render("idle", offline=True, dark=True)))
    dark_tiles.append(("idle_relogio", render("idle", clock="19:05", dark=True)))
    sheet(dark_tiles, 3, "#0B0A10", "#EDE9FE").save(f"{outdir}/todas_dark.png")
    render("idle", dark=True).save(f"{outdir}/idle_dark.png")  # already saved in the loop, ok

    # reactions (tap / config.reaction)
    rx_tiles = []
    for n in RX_NAMES:
        im = render_rx(n)
        im.save(f"{outdir}/rx_{n}.png")
        rx_tiles.append((n, im))
    sheet(rx_tiles, 3, "#1A1822").save(f"{outdir}/reacoes.png")
    rx_dark = [(n, render_rx(n, dark=True)) for n in RX_NAMES]
    for n, im in rx_dark:
        im.save(f"{outdir}/rx_{n}_dark.png")
    sheet(rx_dark, 3, "#0B0A10").save(f"{outdir}/reacoes_dark.png")
    # watch face (swipe sideways)
    render_watch().save(f"{outdir}/watch_light.png")
    render_watch(dark=True).save(f"{outdir}/watch_dark.png")
    w_tiles = [
        ("watch_light", render_watch()),
        ("watch_dark", render_watch(dark=True)),
        ("watch_recado", render_watch(expr="happy", caption="Oi Leo! Seu DAS vence dia 20.")),
        ("watch_offline", render_watch(dark=True, accent=0x22C55E, expr="sleeping", wifi="offline",
                                       hh="23", mm="41", sec=12, date=(5, 21, 11))),
    ]
    w_tiles[2][1].save(f"{outdir}/watch_recado.png")
    w_tiles[3][1].save(f"{outdir}/watch_offline.png")
    sheet(w_tiles, 2, "#1A1822").save(f"{outdir}/watch.png")
    # weekly usage ring (0.5.0)
    u_light = render("idle", usage=8.2)
    u_dark = render("idle", usage=8.2, dark=True)
    u_light.save(f"{outdir}/usage_ring_light.png")
    u_dark.save(f"{outdir}/usage_ring_dark.png")
    u_tiles = [
        ("light 8%", u_light),
        ("dark 8%", u_dark),
        ("updating (double tap)", render("idle", usage=8.2, usage_busy=True, usage_note="atualizando uso...")),
        ("82% + clock", render("idle", usage=82, clock="19:05")),
        ("dark 93%", render("idle", usage=93.4, dark=True)),
        ("with caption", render("talking", usage=8.2, caption="Oi Leo! Seu DAS vence dia 20.", dark=True)),
    ]
    sheet(u_tiles, 3, "#1A1822").save(f"{outdir}/usage_ring.png")
    print("ok:", outdir)
