import numpy as np
from PIL import Image, ImageDraw, ImageFont, ImageFilter

A = "/home/claude/assets_pkg"
def L(n): return Image.open(f"{A}/{n}").convert("RGBA")

dark_sq  = {s: L(f"dark_square_{s}@3x.png")  for s in ("off","on","pressed")}
dark_wd  = {s: L(f"dark_wide_{s}@3x.png")    for s in ("off","on","pressed")}
frost_on = L("frosted_square_on@3x.png")
frost_mask = L("frosted_square_on_tint_mask@3x.png").convert("L")
chassis  = Image.open(f"{A}/chassis_matte_tile_768.png").convert("RGBA")
filmstrip = L("encoder_filmstrip_128@3x.png")

def font(px):
    for p in ("/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
              "/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf"):
        try: return ImageFont.truetype(p, px)
        except Exception: pass
    return ImageFont.load_default()

# ---- canvas: tiled chassis ----
W,H = 1320, 860
cv = Image.new("RGBA",(W,H))
for y in range(0,H,768):
    for x in range(0,W,768):
        cv.alpha_composite(chassis.resize((768,768)), (x,y))
# gentle vignette
vig = Image.new("L",(W,H),0); vd=ImageDraw.Draw(vig)
vd.ellipse([-W*0.2,-H*0.2,W*1.2,H*1.2], fill=40)
cv = Image.composite(cv, Image.new("RGBA",(W,H),(8,9,11,255)), vig.point(lambda v:v+150))

d = ImageDraw.Draw(cv)

def tint_frost(hue):
    base = np.asarray(frost_on).astype(float)
    mult = base.copy(); mult[...,:3] *= (np.array(hue)/255.0)
    w = (np.asarray(frost_mask).astype(float)/255.0)[...,None]
    out = base*(1-w)+mult*w; out[...,3]=base[...,3]
    return Image.fromarray(out.clip(0,255).astype("uint8"),"RGBA")

def halo(rect, hue, a=120, blur=9):
    g = Image.new("RGBA",(W,H),(0,0,0,0)); gg=ImageDraw.Draw(g)
    x0,y0,x1,y1 = rect
    gg.rounded_rectangle([x0-2,y0-2,x1+2,y1+2], radius=int((y1-y0)*0.22),
                         outline=hue+(a,), width=4)
    cv.alpha_composite(g.filter(ImageFilter.GaussianBlur(blur)))

def key(rect, fam="sq", state="off"):
    art = (dark_sq if fam=="sq" else dark_wd)[state]
    x0,y0,x1,y1 = rect
    cv.alpha_composite(art.resize((x1-x0,y1-y0)), (x0,y0))

def legend(rect, text, hue=(233,236,241), lit=False, px=None):
    x0,y0,x1,y1 = rect
    px = px or int((y1-y0)*0.34)
    f = font(px); cx,cy=(x0+x1)//2,(y0+y1)//2
    col = hue if lit else tuple(int(c*0.62) for c in hue)
    if lit:  # soft legend bloom
        bl = Image.new("RGBA",(W,H),(0,0,0,0)); ImageDraw.Draw(bl).text((cx,cy),text,font=f,fill=hue+(160,),anchor="mm")
        cv.alpha_composite(bl.filter(ImageFilter.GaussianBlur(2)))
    d.text((cx,cy), text, font=f, fill=col+(255,), anchor="mm")

def sym(rect, kind, hue, lit=False):
    x0,y0,x1,y1=rect; cx,cy=(x0+x1)//2,(y0+y1)//2; s=int(min(x1-x0,y1-y0)*0.22)
    col = hue+(255,) if lit else tuple(int(c*0.62) for c in hue)+(255,)
    if lit:
        bl=Image.new("RGBA",(W,H),(0,0,0,0)); b=ImageDraw.Draw(bl)
    if kind=="play":
        pts=[(cx-s*0.8,cy-s),(cx+s*1.0,cy),(cx-s*0.8,cy+s)]; d.polygon(pts,fill=col)
        if lit: b.polygon(pts,fill=hue+(150,))
    elif kind=="rec":
        d.ellipse([cx-s,cy-s,cx+s,cy+s],fill=col)
        if lit: b.ellipse([cx-s,cy-s,cx+s,cy+s],fill=hue+(150,))
    elif kind=="stop":
        d.rounded_rectangle([cx-s,cy-s,cx+s,cy+s],radius=int(s*0.2),fill=col)
    if lit: cv.alpha_composite(bl.filter(ImageFilter.GaussianBlur(3)))

def frosted(rect, hue):
    x0,y0,x1,y1=rect; halo(rect,hue,a=150,blur=11)
    cv.alpha_composite(tint_frost(hue).resize((x1-x0,y1-y0)),(x0,y0))

def knob(cx,cy,r,idx,label):
    fr = filmstrip.crop((0, idx*270, 270, idx*270+270)).resize((2*r,2*r))
    cv.alpha_composite(fr,(cx-r,cy-r))
    d.text((cx,cy+r+16), label, font=font(20), fill=(150,156,164,255), anchor="mm")

CY=(200,232,255)  # LCD/legend cyan-white (text light)
d.text((40,28),"DIGILORD — photoreal assets, real shapes + legends", font=font(26), fill=(230,232,236,255))
d.text((40,60),"off-state body everywhere; only the legend (and a soft rim) lights when on", font=font(16), fill=(150,156,164,255))

# ---- function wide keys ----
fy=92; fw,fh=150,86
for i,(t,lit,hue) in enumerate([("ARP",False,CY),("CHORD",False,CY),("SONG",False,CY),("FUNC",True,(95,210,106))]):
    r=(40+i*162, fy, 40+i*162+fw, fy+fh)
    if lit: halo(r,hue,a=130)
    key(r,"wd","off"); legend(r,t,hue,lit)

# ---- TRK/PTN/MUTE + transport ----
gy=196
for i,(t,lit) in enumerate([("TRK",False),("PTN",False),("MUTE",True)]):
    r=(40+i*162,gy,40+i*162+fw,gy+fh)
    if lit: halo(r,(233,236,241),a=90)
    key(r,"wd","off"); legend(r,t,(233,236,241),lit)
# transport square keys
tx=560
for i,(k,hue,lit) in enumerate([("play",(95,210,106),True),("stop",(233,236,241),False),("rec",(236,74,58),False)]):
    r=(tx+i*104,gy,tx+i*104+92,gy+92)
    if lit: halo(r,hue,a=130)
    key(r,"sq","off"); sym(r,k,hue,lit)
d.text((tx+46,gy+104),"PLAY  STOP  REC", font=font(16), fill=(150,156,164,255), anchor="mm")

# ---- encoders ----
for i,(lb,idx) in enumerate([("A",30),("B",64),("C",98)]):
    knob(960+i*120, gy+40, 44, idx, lb)

# ---- drum lanes: dark key + colour letters ----
dy=320; dw=150
lanes=[("BD",(255,90,74)),("SD",(255,154,58)),("MT",(58,214,192)),("RS",(184,108,255)),
       ("HC",(74,163,255)),("CH",(255,210,58)),("OH",(255,210,58)),("CB",(90,209,106))]
d.text((40,dy-20),"DRUM LANES — dark key, colour letters (my assumption)", font=font(15), fill=(150,156,164,255))
for i,(t,hue) in enumerate(lanes):
    r=(40+i*160, dy, 40+i*160+dw, dy+86)
    lit = (i==0)
    if lit: halo(r,hue,a=140)
    key(r,"wd","off"); legend(r,t,hue,lit,px=30)

# ---- number pads ----
ny=440
d.text((40,ny-20),"STEP PADS — colour digits", font=font(15), fill=(150,156,164,255))
digs=[("1",(236,90,74)),("2",CY),("3",CY),("4",CY),("5",CY),("6",CY),("7",CY),("8",CY),
      ("9",(255,210,58)),("13",(255,154,58)),("16",(184,108,255))]
for i,(t,hue) in enumerate(digs):
    r=(40+i*115, ny, 40+i*115+100, ny+100)
    key(r,"sq","off"); legend(r,t,hue,px=40)

# ---- frosted tinted pads (the OTHER option for drum pads) ----
py=576
d.text((40,py-20),"ALT: frosted tinted pads (colour glows across the whole face)", font=font(15), fill=(150,156,164,255))
for i,hue in enumerate([(90,209,106),(236,74,58),(58,214,192),(184,108,255),(255,210,58),(233,236,241)]):
    r=(40+i*115, py, 40+i*115+100, py+100)
    frosted(r,hue)

# pressed demo
d.text((760,py-20),"pressed state", font=font(15), fill=(150,156,164,255))
rp=(760,py,760+92,py+92); cv.alpha_composite(dark_sq["pressed"].resize((92,92)),(rp[0],rp[1]))
legend(rp,"HIT",(233,236,241))

cv.convert("RGB").save("/home/claude/digilord/design/asset_mockup.png")
print("ok")
