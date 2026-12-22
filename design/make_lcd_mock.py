import math
from PIL import Image, ImageDraw, ImageFont

# ---- native LCD resolution (the "cheap screen" pixel grid) ----
W, H = 232, 100
g = Image.new("L", (W, H), 0)          # grayscale scratch; 0=off, 255=on
d = ImageDraw.Draw(g)

try:
    font = ImageFont.load_default()     # tiny bitmap font = authentic LCD text
except Exception:
    font = None

def txt(x, y, s, fill=255):
    d.text((x, y), s, fill=fill, font=font)

# ---- top status bar: inverted (lit) box with dark label, a position bar, tempo ----
d.rectangle([2, 2, 30, 12], fill=255)          # lit box
txt(5, 3, "TAP", fill=0)                        # dark text on lit box
for i in range(14):                            # playhead dot bar
    d.point((40 + i * 6, 7), fill=255)
d.rectangle([150 + 12, 2, 150 + 12, 12], fill=255)
txt(196, 3, "120.0")
# little transport / mode glyphs
d.polygon([(120, 3), (120, 11), (127, 7)], fill=255)   # play tri
d.rectangle([132, 3, 139, 11], outline=255)            # stop sq

# ---- left: cassette with two reels + dithered tape packs ----
def reel(cx, cy, r):
    # outer ring
    d.ellipse([cx - r, cy - r, cx + r, cy + r], outline=255)
    # hub
    d.ellipse([cx - 3, cy - 3, cx + 3, cy + 3], outline=255)
    # spokes
    for a in range(0, 360, 60):
        x = cx + int((r - 2) * math.cos(math.radians(a)))
        y = cy + int((r - 2) * math.sin(math.radians(a)))
        d.line([cx, cy, x, y], fill=160)

d.rounded_rectangle([8, 26, 104, 86], radius=4, outline=255)   # cassette shell
reel(34, 56, 15)
reel(78, 56, 15)
# tape pack between reels (mid-grey -> will dither to a hatch)
d.rectangle([49, 48, 63, 64], fill=110)
txt(14, 90 - 8, "SPEED")

# ---- right: a chunky VU / waveform, Tonverk-style ----
base = 70
for i, x in enumerate(range(118, 224, 3)):
    amp = (math.sin(i * 0.5) * 0.5 + 0.5) * (18 + 8 * math.sin(i * 0.17))
    d.line([x, base - amp, x, base + amp], fill=255)
# a dithered selection band (mid grey -> hatched)
d.rectangle([150, base - 26, 172, base + 26], fill=90)
# bottom labels
for lx, s in [(116, "LEV"), (150, "STRT"), (190, "END")]:
    txt(lx, 90 - 8, s)
d.line([2, 86, W - 2, 86], fill=120)   # separator rule

# ---- 1) ordered (Bayer 4x4) dither to pure 1-bit ----
bayer = [[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]]
px = g.load()
bits = Image.new("L", (W, H), 0)
bp = bits.load()
for y in range(H):
    for x in range(W):
        thr = (bayer[y & 3][x & 3] + 0.5) / 16.0 * 255.0
        bp[x, y] = 255 if px[x, y] > thr else 0

# ---- 2) map to the blue LCD palette ----
ON = (200, 232, 255)
OFF = (9, 15, 22)
lcd = Image.new("RGB", (W, H))
lp = lcd.load()
bb = bits.load()
for y in range(H):
    for x in range(W):
        lp[x, y] = ON if bb[x, y] else OFF

# ---- 3) scale up NEAREST so pixels become hard blocks ----
S = 6
big = lcd.resize((W * S, H * S), Image.NEAREST)

# ---- 4) faint pixel grid (dark cell gaps) ----
grid = Image.new("RGBA", big.size, (0, 0, 0, 0))
gd = ImageDraw.Draw(grid)
for x in range(0, big.size[0], S):
    gd.line([x, 0, x, big.size[1]], fill=(0, 0, 0, 40))
for y in range(0, big.size[1], S):
    gd.line([0, y, big.size[0], y], fill=(0, 0, 0, 40))
big = Image.alpha_composite(big.convert("RGBA"), grid).convert("RGB")

# ---- 5) subtle backlight glow (brighter centre) ----
glow = Image.new("L", big.size, 0)
gg = ImageDraw.Draw(glow)
cx, cy = big.size[0] * 0.5, big.size[1] * 0.42
maxd = math.hypot(cx, cy)
# cheap radial: a few concentric ellipses
for k in range(10):
    f = k / 10.0
    a = int(18 * (1 - f))
    gg.ellipse([cx - big.size[0] * 0.6 * (1 - f * 0.5), cy - big.size[1] * 0.7 * (1 - f * 0.5),
                cx + big.size[0] * 0.6 * (1 - f * 0.5), cy + big.size[1] * 0.7 * (1 - f * 0.5)],
               fill=a)
blue = Image.new("RGB", big.size, (40, 90, 140))
big = Image.composite(Image.blend(big, Image.new("RGB", big.size, (235, 245, 255)), 0.0), big, glow).convert("RGB")

# ---- bezel: dark glass border ----
pad = 26
panel = Image.new("RGB", (big.size[0] + pad * 2, big.size[1] + pad * 2), (14, 15, 17))
pd = ImageDraw.Draw(panel)
pd.rounded_rectangle([10, 10, panel.size[0] - 10, panel.size[1] - 10], radius=14, fill=(6, 7, 9))
pd.rounded_rectangle([pad - 4, pad - 4, pad + big.size[0] + 3, pad + big.size[1] + 3],
                     radius=8, outline=(40, 44, 50), width=2)
panel.paste(big, (pad, pad))
pd.text((pad + 4, panel.size[1] - 22), "Digiphex", fill=(120, 126, 134), font=font)

panel.save("/home/claude/digilord/design/cassette_lcd_mock.png")
print("wrote", panel.size)
