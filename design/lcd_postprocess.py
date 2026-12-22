from PIL import Image, ImageDraw
import numpy as np

# the ACTUAL cassette drawing from the current build (unchanged art/dimensions)
src = Image.open("/tmp/dl_editor.png").crop((683, 712, 918, 872)).convert("L")
W, H = src.size   # ~235 x 160 on-screen pixels

ON  = (200, 232, 255)   # pale cyan lit pixel
OFF = (9, 15, 22)       # dark blue-black

def lcd(target_w, thresh=48, S=5):
    # native LCD grid: target_w dots across, aspect-kept
    lw = target_w
    lh = max(1, round(H * lw / W))
    low = src.resize((lw, lh), Image.BOX)          # area-average down to the dot grid
    a = np.asarray(low).astype(np.float32)
    bits = (a >= thresh).astype(np.uint8)
    rgb = np.where(bits[..., None], np.array(ON, np.uint8), np.array(OFF, np.uint8))
    img = Image.fromarray(rgb, "RGB")
    big = img.resize((lw * S, lh * S), Image.NEAREST)   # zoom so dots are visible
    grid = Image.new("RGBA", big.size, (0, 0, 0, 0)); gd = ImageDraw.Draw(grid)
    for x in range(0, big.size[0], S): gd.line([x, 0, x, big.size[1]], fill=(0, 0, 0, 44))
    for y in range(0, big.size[1], S): gd.line([0, y, big.size[0], y], fill=(0, 0, 0, 44))
    big = Image.alpha_composite(big.convert("RGBA"), grid).convert("RGB")
    return big, lw, lh

def framed(big, label, name):
    pad, lab = 16, 22
    panel = Image.new("RGB", (big.size[0] + pad * 2, big.size[1] + pad * 2 + lab), (10, 11, 13))
    pd = ImageDraw.Draw(panel)
    pd.rounded_rectangle([6, 6, panel.size[0] - 6, panel.size[1] - 6], radius=10, fill=(6, 8, 11))
    panel.paste(big, (pad, pad))
    pd.rounded_rectangle([pad - 3, pad - 3, pad + big.size[0] + 2, pad + big.size[1] + 2],
                         radius=6, outline=(38, 42, 48), width=2)
    pd.text((pad, panel.size[1] - lab + 2), label, fill=(150, 156, 164))
    panel.save(name); print("wrote", name)

for tw in (96, 128, 160):
    big, lw, lh = lcd(tw)
    dot = W / lw
    framed(big, f"{lw}x{lh} dots  (~{dot:.1f} screen px per dot at real size)",
           f"/home/claude/digilord/design/cassette_lcd_{lw}.png")
