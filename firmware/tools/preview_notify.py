#!/usr/bin/env python3
"""Preview of the notification screen (0.6.0). MIRRORS src/notify_view.cpp
(same measurements and colors; DejaVu font instead of the board's efont).
Usage: python3 tools/preview_notify.py [output_dir]"""
import math, os, sys
from PIL import Image, ImageDraw, ImageFont

sys.path.insert(0, os.path.dirname(__file__))
from preview import palette, lerp_color, hexcol, ACCENT_DEFAULT  # noqa: E402

S = 4
CX = 120
SAFE_R = 106.0
RING_R0, RING_R1 = 112, 118
BADGE_Y, BADGE_R = 58, 25.0
COL = {"email": 0x2563EB, "teams": 0x5B5FC7, "generic": 0x0D9488}
COL_HIGH = 0xEF4444
LABEL = {"email": "E-mail", "teams": "Teams", "grokbot": "Grok Bot", "generic": "Aviso"}
FD = "/usr/share/fonts/truetype/dejavu/"

def F(size, bold=False):
    return ImageFont.truetype(FD + ("DejaVuSans-Bold.ttf" if bold else "DejaVuSans.ttf"), size * S)

def s(v): return int(round(v * S))

def chord(y0, y1):
    d = max(abs(y0 - CX), abs(y1 - CX))
    return 0 if d >= SAFE_R else int(2 * math.sqrt(SAFE_R ** 2 - d ** 2)) - 8

def tw(font, t):
    return font.getlength(t) / S

def wrap(font, text, y0, lh, max_lines):
    words, out, i = " ".join(text.split()).split(" ") if text.strip() else [], [], 0
    while i < len(words) and len(out) < max_lines:
        mw = chord(y0 + len(out) * lh, y0 + len(out) * lh + lh - 4)
        cur = ""
        while i < len(words):
            trial = (cur + " " + words[i]) if cur else words[i]
            if tw(font, trial) <= mw:
                cur, i = trial, i + 1
            elif not cur:
                w = words[i]; c = len(w)
                while c > 1 and tw(font, w[:c]) > mw: c -= 1
                cur, words[i] = w[:c], w[c:]
                break
            else:
                break
        out.append(cur)
    if i < len(words) and out:
        mw = chord(y0 + (len(out) - 1) * lh, y0 + len(out) * lh - 4)
        l = out[-1]
        while l and tw(font, l + "...") > mw: l = l[:-1]
        out[-1] = l.rstrip() + "..."
    return out

def arc(img, r0, r1, a0, a1, col, cx=CX, cy=CX):
    m = Image.new("L", img.size, 0)
    md = ImageDraw.Draw(m)
    md.pieslice([s(cx - r1), s(cy - r1), s(cx + r1), s(cy + r1)], a0, a1, fill=255)
    md.ellipse([s(cx - r0), s(cy - r0), s(cx + r0), s(cy + r0)], fill=0)
    img.paste(Image.new("RGB", img.size, hexcol(col)), (0, 0), m)

def circ(d, x, y, r, col): d.ellipse([s(x - r), s(y - r), s(x + r), s(y + r)], fill=hexcol(col))

def icon(d, img, src, cx, cy, r, col):
    W = 0xFFFFFF
    circ(d, cx, cy, r, col)
    if src == "email":
        ew, eh = r * 1.12, r * 0.78
        x0, y0 = cx - ew / 2, cy - eh / 2
        d.rounded_rectangle([s(x0), s(y0), s(x0 + ew), s(y0 + eh)], radius=s(r * 0.12 + 1), fill=hexcol(W))
        lw = max(1, r * 0.07) * 2
        d.line([(s(x0 + 2), s(y0 + 2)), (s(cx), s(cy + r * 0.06)), (s(x0 + ew - 3), s(y0 + 2))],
               fill=hexcol(col), width=s(lw / 2) * 2, joint="curve")
    elif src == "teams":
        q = r * 0.92
        x0, y0 = cx - q / 2 - r * 0.12, cy - q / 2 + r * 0.04
        circ(d, cx + r * 0.48, cy - r * 0.40, max(2, r * 0.2), W)
        d.rounded_rectangle([s(x0), s(y0), s(x0 + q), s(y0 + q)], radius=s(r * 0.14 + 1), fill=hexcol(W))
        bw, bh = q * 0.66, max(2, q * 0.16)
        d.rectangle([s(x0 + (q - bw) / 2), s(y0 + q * 0.2), s(x0 + (q + bw) / 2), s(y0 + q * 0.2 + bh)], fill=hexcol(col))
        sw = max(2, q * 0.18)
        d.rectangle([s(x0 + (q - sw) / 2), s(y0 + q * 0.2), s(x0 + (q + sw) / 2), s(y0 + q * 0.82)], fill=hexcol(col))
    elif src == "grokbot":
        ew, eh, gap = max(3, r * 0.30), max(4, r * 0.52), r * 0.30
        for sx in (-1, 1):
            x = cx + sx * gap
            d.rounded_rectangle([s(x - ew / 2), s(cy - r * 0.42), s(x + ew / 2), s(cy - r * 0.42 + eh)],
                                radius=s(ew / 2), fill=hexcol(W))
        rr = r * 0.30; th = max(2, r * 0.1)
        arc(img, rr, rr + th, 30, 150, W, cx, cy + r * 0.18)
    else:
        bw = r * 0.9
        circ(d, cx, cy - r * 0.1, bw / 2, W)
        d.rectangle([s(cx - bw / 2), s(cy - r * 0.1), s(cx + bw / 2), s(cy + r * 0.28)], fill=hexcol(W))
        d.rounded_rectangle([s(cx - r * 0.62), s(cy + r * 0.22), s(cx + r * 0.62), s(cy + r * 0.36)], radius=s(2), fill=hexcol(W))
        circ(d, cx, cy + r * 0.5, max(2, r * 0.13), W)
        circ(d, cx, cy - r * 0.58, max(1, r * 0.1), W)

def notify_frame(src, title, text, *, prio="normal", pending=1, left=0.72, t_ms=2000, dark=False,
                 accent=ACCENT_DEFAULT):
    pal = palette(dark, accent)
    bg, ink, muted = pal["bg"], pal["ink"], pal["muted"]
    col = accent if src == "grokbot" else COL.get(src, COL["generic"])
    ring = COL_HIGH if prio == "high" else col
    img = Image.new("RGB", (240 * S, 240 * S), hexcol(bg))
    d = ImageDraw.Draw(img)
    arc(img, RING_R0 + 2, RING_R1 - 1, 0, 360, lerp_color(bg, muted, 0.14))
    deg = left * 360
    if deg >= 1:
        arc(img, RING_R0, RING_R1, 270, 270 + deg, ring)
        rm = (RING_R0 + RING_R1) / 2
        circ(d, CX, CX - rm, 3, ring)
        a = math.radians(deg - 90)
        circ(d, CX + math.cos(a) * rm, CX + math.sin(a) * rm, 3, ring)
    if prio != "low" and t_ms > 420:
        period = 900 if prio == "high" else 1600
        ph = ((t_ms - 420) % period) / period
        rr = BADGE_R + 3 + ph * 16
        arc(img, rr, rr + 2, 0, 360, lerp_color(bg, ring, 0.55 * (1 - ph)), CX, BADGE_Y)
    d = ImageDraw.Draw(img)
    k = 1.0 if t_ms >= 420 else max(0.05, 1 + 2.70158 * (t_ms / 420 - 1) ** 3 + 1.70158 * (t_ms / 420 - 1) ** 2)
    icon(d, img, src, CX, BADGE_Y, BADGE_R * k, col)
    d = ImageDraw.Draw(img)
    if pending > 1:
        bx, by = CX + 19, BADGE_Y - 19
        circ(d, bx, by, 9, bg); circ(d, bx, by, 8, COL_HIGH)
        d.text((s(bx), s(by + 1)), str(min(9, pending)), font=F(10, True), fill="#FFFFFF", anchor="mm")
    d.text((s(CX), s(94)), LABEL[src], font=F(12), fill=hexcol(col), anchor="mm")
    ft, fb = F(15, True), F(13)
    t_lines = wrap(ft, title or text, 104, 20, 2)
    body = text if title else ""
    y0 = 104 + len(t_lines) * 20 + 6
    b_lines = wrap(fb, body, y0, 18, 3 if y0 <= 132 else 2)
    y = 104
    for l in t_lines:
        d.text((s(CX), s(y)), l, font=ft, fill=hexcol(ink), anchor="mt"); y += 20
    y = y0
    for l in b_lines:
        d.text((s(CX), s(y)), l, font=fb, fill=hexcol(lerp_color(ink, muted, 0.45)), anchor="mt"); y += 18
    d.text((s(CX), s(207)), "toque para fechar", font=F(9), fill=hexcol(lerp_color(bg, muted, 0.8)), anchor="mm")
    img = img.resize((240, 240), Image.LANCZOS)
    # round frame (whatever shows outside the circle does not exist on the screen)
    m = Image.new("L", (240 * S, 240 * S), 0)
    ImageDraw.Draw(m).ellipse([0, 0, 240 * S - 1, 240 * S - 1], fill=255)
    m = m.resize((240, 240), Image.LANCZOS)
    out = Image.new("RGB", (260, 260), "#1A1626")
    out.paste(img, (10, 10), m)
    return out

def sheet(tiles, cols, bg="#1A1626"):
    rows = (len(tiles) + cols - 1) // cols
    img = Image.new("RGB", (cols * 280, rows * 300), bg)
    f = ImageFont.truetype(FD + "DejaVuSans.ttf", 15)
    d = ImageDraw.Draw(img)
    for i, (n, im) in enumerate(tiles):
        x, y = (i % cols) * 280 + 10, (i // cols) * 300 + 6
        img.paste(im, (x, y))
        d.text((x + 130, y + 276), n, font=f, fill="#EDE9FE", anchor="mm")
    return img

if __name__ == "__main__":
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(__file__), "..", "..", "preview")
    os.makedirs(out, exist_ok=True)
    cases = [
        ("notify_email", dict(src="email", title="Carleone Peças", text="Pedido 23872 confirmado: alma do para-choque sai amanhã")),
        ("notify_teams", dict(src="teams", title="Valantis Avramopoulos", text="Can we move the sync to 3pm today?", pending=2)),
        ("notify_grokbot", dict(src="grokbot", title="Sunny", text="DAS vence amanhã (20/11). Quer que eu prepare?")),
        ("notify_urgente", dict(src="teams", title="Christoph Hirt", text="Role assignments done, please check", prio="high", t_ms=700)),
        ("notify_generic", dict(src="generic", title="Lembrete", text="Regar as plantas")),
        ("notify_dark", dict(src="email", title="Nova mensagem", text="Fatura Inter disponível", dark=True)),
    ]
    tiles = []
    for name, kw in cases:
        im = notify_frame(**kw)
        im.save(os.path.join(out, name + ".png"))
        tiles.append((name.replace("notify_", ""), im))
    # arrival: animation frames
    anim = [("%d ms" % t, notify_frame("email", "Carleone Peças", "Pedido confirmado", t_ms=t, left=1 - t / 20000))
            for t in (60, 180, 300, 600)]
    sheet(tiles, 3).save(os.path.join(out, "notificacoes.png"))
    sheet(anim, 4).save(os.path.join(out, "notify_chegada.png"))
    print("ok", out)
