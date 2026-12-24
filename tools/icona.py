#!/usr/bin/env python3
"""Disegna l'icona di Studify e ne scrive i formati in icone/: studify.png (Linux e Setup), studify.ico (Windows),
studify.icns (macOS). Vuole Pillow; si rilancia solo se si cambia il disegno, i file si tengono in git.
    python tools/icona.py"""
from pathlib import Path

from PIL import Image, ImageDraw, ImageFilter

S = 2048                                   # si disegna grande e si riduce: i bordi vengono lisci
OUT = Path(__file__).resolve().parent.parent / "icone"


def pts(*pairs):
    return [(x * S, y * S) for x, y in pairs]


def curve(a, b, c, n=40):
    """Un arco da a a c tirato verso b."""
    return [tuple((1 - t) ** 2 * p + 2 * t * (1 - t) * q + t * t * r for p, q, r in zip(a, b, c)) for t in (i / n for i in range(n + 1))]


def heart(d, cx, cy, w, fill):
    r = 0.27 * w
    for side in (-1, 1):
        d.ellipse(tuple(v * S for v in (cx + side * 0.23 * w - r, cy - r, cx + side * 0.23 * w + r, cy + r)), fill=fill)
    k = 0.19 * w                             # dove le rette toccano i due cerchi
    d.polygon(pts((cx - 0.23 * w - k, cy + k), (cx, cy + 0.62 * w), (cx + 0.23 * w + k, cy + k), (cx, cy - 0.1 * w)), fill=fill)


def draw(small=False):
    """Un libro aperto nel buio di un sotterraneo, con sopra un cuore; piccola: senza le righe, che sarebbero macchie."""
    top, bottom = (0x5A, 0x2A, 0x2E), (0x1C, 0x12, 0x15)
    column = Image.new("RGB", (1, S))
    for y in range(S):
        t = y / (S - 1)
        column.putpixel((0, y), tuple(round(a + (b - a) * t) for a, b in zip(top, bottom)))
    mask = Image.new("L", (S, S), 0)
    ImageDraw.Draw(mask).rounded_rectangle((0, 0, S - 1, S - 1), radius=int(0.225 * S), fill=255)
    icon = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    icon.paste(column.resize((S, S)), (0, 0), mask)

    # la luce del cuore sulle pagine
    glow = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    ImageDraw.Draw(glow).ellipse(tuple(v * S for v in (0.22, 0.08, 0.78, 0.64)), fill=(0xF4, 0x6A, 0x40, 120))
    glow = glow.filter(ImageFilter.GaussianBlur(0.09 * S))
    glow.putalpha(Image.composite(glow.getchannel("A"), Image.new("L", (S, S), 0), mask))
    icon.alpha_composite(glow)
    d = ImageDraw.Draw(icon)

    l, t, b = (0.09, 0.50, 0.84) if small else (0.13, 0.54, 0.82)
    sag = 0.085                              # quanto le pagine scendono verso il centro
    for side in (0, 1):
        def m(p):
            return (1 - p[0], p[1]) if side else p
        cover = [m(p) for p in [(l - 0.035, t + 0.03), (l - 0.035, b + 0.045), (0.5, b + 0.045 + 0.02), (0.5, t + 0.05)]]
        d.polygon(pts(*cover), fill=(0xB4, 0x2C, 0x30, 255))
        page = curve((l, t), (0.36, t - 0.07), (0.5, t + sag)) + curve((0.5, b + 0.02), (0.36, b - 0.075), (l, b))
        d.polygon(pts(*[m(p) for p in page]), fill=(0xF6, 0xEC, 0xD8, 255) if side else (0xFF, 0xF8, 0xE8, 255))
        if not small:
            for i in range(3):
                y = t + 0.075 + i * 0.062
                line = [m(p) for p in curve((l + 0.05, y), (0.36, y - 0.045), (0.455, y + 0.045))]
                d.line(pts(*line), fill=(0xC9, 0xB4, 0x98, 255), width=int(0.014 * S), joint="curve")
    d.line(pts((0.5, t + sag), (0.5, b + 0.02)), fill=(0xC4, 0xAA, 0x8C, 255), width=int(0.012 * S))

    cx, cy, w = (0.5, 0.25, 0.42) if small else (0.5, 0.265, 0.33)
    heart(d, cx, cy + 0.012, w + 0.045, (0x3A, 0x0C, 0x12, 255))
    heart(d, cx, cy, w, (0xE2, 0x3A, 0x3C, 255))
    if not small:                            # il riflesso
        d.ellipse(tuple(v * S for v in (cx - 0.12, cy - 0.055, cx - 0.06, cy - 0.005)), fill=(0xFF, 0xB0, 0xA4, 255))
    return icon


def sized(icon, side):
    return icon.resize((side, side), Image.LANCZOS)


def main():
    OUT.mkdir(exist_ok=True)
    big, small = draw(), draw(small=True)
    sized(big, 512).save(OUT / "studify.png", optimize=True)
    frames = [sized(small if n <= 32 else big, n) for n in (16, 20, 24, 32, 48, 64, 128, 256)]
    frames[-1].save(OUT / "studify.ico", sizes=[i.size for i in frames], append_images=frames[:-1])

    # sul Mac il disegno occupa 824 punti su 1024: intorno c'è il margine che hanno tutte le icone
    def mac(icon, side):
        page = Image.new("RGBA", (S, S), (0, 0, 0, 0))
        inner = round(S * 824 / 1024)
        page.alpha_composite(sized(icon, inner), ((S - inner) // 2,) * 2)
        return sized(page, side)
    pages = [mac(small if n <= 32 else big, n) for n in (32, 64, 128, 256, 512, 1024)]
    pages[-1].save(OUT / "studify.icns", append_images=pages[:-1])


main()
