#!/usr/bin/env python3
# Generates the Sigilo logo: light and dark variants (iOS 27 translucent glass)
# + the AppIcon.appiconset compiled into Assets.car by actool.
import json, os
from PIL import Image, ImageDraw, ImageFilter, ImageChops

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
IOS = os.path.join(ROOT, "ios")
XC = os.path.join(IOS, "Assets.xcassets")
S = 2048

def lerp(a, b, t):
    return tuple(int(round(a[i] + (b[i] - a[i]) * t)) for i in range(3 + (1 if len(a) > 3 else 0)))

def bez(p0, p1, p2, p3, n=80):
    out = []
    for i in range(n + 1):
        t = i / n; u = 1 - t
        out.append((u*u*u*p0[0] + 3*u*u*t*p1[0] + 3*u*t*t*p2[0] + t*t*t*p3[0],
                    u*u*u*p0[1] + 3*u*u*t*p1[1] + 3*u*t*t*p2[1] + t*t*t*p3[1]))
    return out

def make_icon(theme):
    light = (theme == "light")
    # --- background: diagonal gradient + halos ---
    img = Image.new("RGB", (S, S))
    pix = img.load()
    if light:
        c0, c1, c2 = (246, 249, 255), (214, 230, 255), (196, 242, 250)
    else:
        c0, c1, c2 = (8, 7, 24), (30, 18, 78), (8, 78, 108)
    for y in range(S):
        for x in range(S):
            t = (x + y) / (2 * S - 2)
            col = lerp(c0, c1, t / 0.55) if t < 0.55 else lerp(c1, c2, (t - 0.55) / 0.45)
            pix[x, y] = col
    halo = Image.new("RGB", (S, S), (0, 0, 0))
    hd = ImageDraw.Draw(halo)
    if light:
        hd.ellipse((S*0.00, S*0.00, S*0.62, S*0.60), fill=(255, 255, 255))
        hd.ellipse((S*0.50, S*0.45, S*1.05, S*1.05), fill=(130, 215, 255))
    else:
        hd.ellipse((S*0.05, S*0.00, S*0.70, S*0.62), fill=(70, 60, 230))
        hd.ellipse((S*0.50, S*0.45, S*1.05, S*1.05), fill=(0, 190, 210))
    halo = halo.filter(ImageFilter.GaussianBlur(360))
    img = ImageChops.screen(img, Image.eval(halo, lambda v: int(v * (0.5 if light else 0.38))))
    img = img.convert("RGBA")

    cx = S // 2
    mask = Image.new("L", (S, S), 0)

    # --- bouclier (bords arrondis via lignes epaisses) ---
    shield = []
    shield += bez((cx, 410), (cx + 120, 505), (cx + 260, 525), (cx + 420, 525), 50)
    shield += [(cx + 420, 800)]
    shield += bez((cx + 420, 800), (cx + 420, 1170), (cx + 250, 1435), (cx, 1570), 90)
    shield += bez((cx, 1570), (cx - 250, 1435), (cx - 420, 1170), (cx - 420, 800), 90)
    shield += [(cx - 420, 525)]
    shield += bez((cx - 420, 525), (cx - 260, 525), (cx - 120, 505), (cx, 410), 50)

    # lueur externe
    glow = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    ImageDraw.Draw(glow).polygon(shield, fill=(120, 235, 255, 150 if light else 120))
    glow = glow.filter(ImageFilter.GaussianBlur(90))
    img = Image.alpha_composite(img, glow)

    # ombre portee
    sh = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    ImageDraw.Draw(sh).polygon([(x, y + 44) for x, y in shield], fill=(10, 18, 60, 70 if light else 150))
    sh = sh.filter(ImageFilter.GaussianBlur(55))
    img = Image.alpha_composite(img, sh)

    # verre translucide : degrade semi-transparent
    ImageDraw.Draw(mask).polygon(shield, fill=255)
    glass = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    gp = glass.load()
    for y in range(400, 1600):
        ty = max(0.0, min(1.0, (y - 410) / 1160))
        if light:
            col = lerp((255, 255, 255, 150), (205, 238, 255, 105), ty)
        else:
            col = lerp((220, 240, 255, 95), (95, 170, 255, 60), ty)
        for x in range(cx - 430, cx + 430):
            gp[x, y] = col
    glass.putalpha(ImageChops.multiply(glass.getchannel("A"), mask))
    img = Image.alpha_composite(img, glass)

    # contour lumineux
    edge = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    ImageDraw.Draw(edge).line(shield + [shield[0]], fill=(255, 255, 255, 235 if light else 200), width=16, joint="curve")
    img = Image.alpha_composite(img, edge)

    # --- fleche d'installation ---
    arrow = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    ad = ImageDraw.Draw(arrow)
    sw = 124
    ad.rounded_rectangle((cx - sw//2, 690, cx + sw//2, 1150), radius=sw//2, fill=(255, 255, 255, 255))
    ad.polygon([(cx - 180, 1075), (cx + 180, 1075), (cx, 1295)], fill=(255, 255, 255, 255))
    amask = arrow.getchannel("A")
    afill = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    af = afill.load()
    for y in range(650, 1330):
        t = max(0.0, min(1.0, (y - 690) / 640))
        if light:
            col = lerp((64, 42, 170, 255), (96, 58, 220, 255), t)
        else:
            col = lerp((170, 235, 255, 255), (90, 120, 255, 255), t)
        for x in range(cx - 200, cx + 200):
            af[x, y] = col
    afill.putalpha(ImageChops.multiply(afill.getchannel("A"), amask))
    # arrow glow in dark mode
    if not light:
        ag = afill.filter(ImageFilter.GaussianBlur(45))
        img = Image.alpha_composite(img, ag)
    img = Image.alpha_composite(img, afill)

    # glass highlight at the top
    refl = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    ImageDraw.Draw(refl).ellipse((cx - 330, 470, cx + 300, 750), fill=(255, 255, 255, 95 if light else 55))
    refl = refl.filter(ImageFilter.GaussianBlur(36))
    refl.putalpha(ImageChops.multiply(refl.getchannel("A"), mask))
    img = Image.alpha_composite(img, refl)

    return img.convert("RGB").resize((1024, 1024), Image.LANCZOS)


def make_transparent_icon():
    # Clear / dark / tinted : symbole simple sur fond transparent (glyphe plein)
    img = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    cx = S // 2
    shield = []
    shield += bez((cx, 410), (cx + 120, 505), (cx + 260, 525), (cx + 420, 525), 50)
    shield += [(cx + 420, 800)]
    shield += bez((cx + 420, 800), (cx + 420, 1170), (cx + 250, 1435), (cx, 1570), 90)
    shield += bez((cx, 1570), (cx - 250, 1435), (cx - 420, 1170), (cx - 420, 800), 90)
    shield += [(cx - 420, 525)]
    shield += bez((cx - 420, 525), (cx - 260, 525), (cx - 120, 505), (cx, 410), 50)
    shmask = Image.new("L", (S, S), 0)
    ImageDraw.Draw(shmask).polygon(shield, fill=255)
    arrow = Image.new("L", (S, S), 0)
    ad = ImageDraw.Draw(arrow)
    sw = 150
    ad.rounded_rectangle((cx - sw//2, 680, cx + sw//2, 1140), radius=sw//2, fill=255)
    ad.polygon([(cx - 210, 1080), (cx, 1320), (cx + 210, 1080)], fill=255)
    alpha = ImageChops.subtract(shmask, arrow)
    # glyphe blanc plein, net, sans degrade
    fill = Image.new("RGBA", (S, S), (245, 250, 255, 255))
    fill.putalpha(alpha)
    img = Image.alpha_composite(img, fill)
    return img.resize((1024, 1024), Image.LANCZOS)

light = make_icon("light")
dark = make_icon("dark").convert("RGB")
tinted = make_transparent_icon()
dark_t = make_transparent_icon()
light.save(os.path.join(IOS, "AppIcon-1024.png"), optimize=True)
dark_t.save(os.path.join(IOS, "AppIcon-1024-dark.png"), optimize=True)
tinted.save(os.path.join(IOS, "AppIcon-1024-tinted.png"), optimize=True)

# --- AppIcon.appiconset (light + dark) ---
io = os.path.join(XC, "AppIcon.appiconset")
os.makedirs(io, exist_ok=True)
os.makedirs(XC, exist_ok=True)
json.dump({"info": {"author": "xcode", "version": 1}}, open(os.path.join(XC, "Contents.json"), "w"))

specs = [("20", "2x", "iphone", 40), ("20", "3x", "iphone", 60),
         ("29", "2x", "iphone", 58), ("29", "3x", "iphone", 87),
         ("40", "2x", "iphone", 80), ("40", "3x", "iphone", 120),
         ("60", "2x", "iphone", 120), ("60", "3x", "iphone", 180),
         ("20", "2x", "ipad", 40), ("20", "1x", "ipad", 20),
         ("29", "2x", "ipad", 58), ("29", "1x", "ipad", 29),
         ("40", "2x", "ipad", 80), ("40", "1x", "ipad", 40),
         ("76", "2x", "ipad", 152), ("76", "1x", "ipad", 76),
         ("83.5", "2x", "ipad", 167)]
entries = []
seen = {}
def save_sz(img, px, suffix):
    fn = f"AppIcon-{px}{suffix}.png"
    path = os.path.join(io, fn)
    if fn not in seen:
        img.resize((px, px), Image.LANCZOS).save(path, optimize=True)
        seen[fn] = 1
    return fn
for size, scale, idiom, px in specs:
    fn = save_sz(light, px, "")
    entries.append({"size": size, "scale": scale, "idiom": idiom, "filename": fn})
    dfn = save_sz(dark_t, px, "-dark")
    entries.append({"size": size, "scale": scale, "idiom": idiom, "filename": dfn,
                    "appearances": [{"appearance": "luminosity", "value": "dark"}]})
    tfn = save_sz(tinted, px, "-tinted")
    entries.append({"size": size, "scale": scale, "idiom": idiom, "filename": tfn,
                    "appearances": [{"appearance": "luminosity", "value": "tinted"}]})
for idiom in ("ios-marketing",):
    fn = save_sz(light, 1024, "")
    entries.append({"size": "1024x1024", "scale": "1x", "idiom": idiom, "filename": fn})
    dfn = save_sz(dark_t, 1024, "-dark")
    entries.append({"size": "1024x1024", "scale": "1x", "idiom": idiom, "filename": dfn,
                    "appearances": [{"appearance": "luminosity", "value": "dark"}]})
    tfn = save_sz(tinted, 1024, "-tinted")
    entries.append({"size": "1024x1024", "scale": "1x", "idiom": idiom, "filename": tfn,
                    "appearances": [{"appearance": "luminosity", "value": "tinted"}]})
json.dump({"images": entries, "info": {"author": "xcode", "version": 1}},
          open(os.path.join(io, "Contents.json"), "w"), indent=1)

# --- PNG a plat (fallback + iOS < 18) ---
flat = {
    "AppIcon60x60@2x.png": light.resize((120, 120), Image.LANCZOS),
    "AppIcon60x60@3x.png": light.resize((180, 180), Image.LANCZOS),
    "AppIcon76x76@2x~ipad.png": light.resize((152, 152), Image.LANCZOS),
    "AppIcon76x76~ipad.png": light.resize((76, 76), Image.LANCZOS),
    "AppIcon40x40@2x.png": light.resize((80, 80), Image.LANCZOS),
    "AppIcon40x40@3x.png": light.resize((120, 120), Image.LANCZOS),
    "AppIcon29x29@2x.png": light.resize((58, 58), Image.LANCZOS),
    "AppIcon29x29@3x.png": light.resize((87, 87), Image.LANCZOS),
}
for name, im in flat.items():
    im.save(os.path.join(IOS, name), optimize=True)
print("icones claire + sombre generees")
