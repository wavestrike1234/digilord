import math, numpy as np
from PIL import Image, ImageDraw, ImageFont, ImageFilter

A = "/home/claude/assets_pkg"
def L(n): return Image.open(f"{A}/{n}").convert("RGBA")
dark = {"sq": L("dark_square_off@3x.png"), "wd": L("dark_wide_off@3x.png")}
frost_on = L("frosted_square_on@3x.png"); frost_mask = L("frosted_square_on_tint_mask@3x.png").convert("L")
chassis = Image.open(f"{A}/chassis_matte_tile_768.png").convert("RGBA")

def font(px):
    for p in ("/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",):
        try: return ImageFont.truetype(p, px)
        except Exception: pass
    return ImageFont.load_default()

W,H = 1320, 820
cv = Image.new("RGBA",(W,H))
for y in range(0,H,768):
    for x in range(0,W,768): cv.alpha_composite(chassis.resize((768,768)),(x,y))
d = ImageDraw.Draw(cv)

# ---- key: overscan + rounded clip removes the chamfer "surround"; soft lower-right drop shadow ----
def key_img(fam,w,h):
    art=dark[fam]; ov=1.17
    ow,oh=int(w*ov),int(h*ov); big=art.resize((ow,oh))
    l,t=(ow-w)//2,(oh-h)//2; crop=big.crop((l,t,l+w,t+h))
    mask=Image.new("L",(w,h),0); ImageDraw.Draw(mask).rounded_rectangle([0,0,w-1,h-1],radius=int(h*0.24),fill=255)
    out=Image.new("RGBA",(w,h),(0,0,0,0)); out.paste(crop,(0,0),mask); return out

def place_key(rect,fam):
    x0,y0,x1,y1=rect; w,h=x1-x0,y1-y0
    sh=Image.new("RGBA",(w+40,h+40),(0,0,0,0))
    ImageDraw.Draw(sh).rounded_rectangle([20,20,20+w-1,20+h-1],radius=int(h*0.24),fill=(0,0,0,150))
    sh=sh.filter(ImageFilter.GaussianBlur(6))
    cv.alpha_composite(sh,(x0-20+4,y0-20+6))          # shadow offset lower-right
    cv.alpha_composite(key_img(fam,w,h),(x0,y0))

def legend(rect,text,hue,lit=False,px=None):
    x0,y0,x1,y1=rect; px=px or int((y1-y0)*0.34); f=font(px); cx,cy=(x0+x1)//2,(y0+y1)//2
    col = hue if lit else tuple(int(c*0.60) for c in hue)
    d.text((cx,cy),text,font=f,fill=col+(255,),anchor="mm")       # ON = brighter legend ONLY, no glow

def sym(rect,kind,hue,lit=False):
    x0,y0,x1,y1=rect; cx,cy=(x0+x1)//2,(y0+y1)//2; s=int(min(x1-x0,y1-y0)*0.22)
    col=(hue if lit else tuple(int(c*0.60) for c in hue))+(255,)
    if kind=="play": d.polygon([(cx-s*0.8,cy-s),(cx+s,cy),(cx-s*0.8,cy+s)],fill=col)
    elif kind=="rec": d.ellipse([cx-s,cy-s,cx+s,cy+s],fill=col)
    elif kind=="stop": d.rounded_rectangle([cx-s,cy-s,cx+s,cy+s],radius=int(s*0.2),fill=col)

# ---- Octatrack-style knob: dark matte disc, big white dot, drop shadow lower-right ----
def knob(cx,cy,r,ang_deg,label):
    sh=Image.new("RGBA",(W,H),(0,0,0,0))
    ImageDraw.Draw(sh).ellipse([cx-r+5,cy-r+8,cx+r+5,cy+r+8],fill=(0,0,0,170))
    cv.alpha_composite(sh.filter(ImageFilter.GaussianBlur(8)))     # drop shadow lower-right
    n=2*r+2; yy,xx=np.mgrid[0:n,0:n]; nx=(xx-r)/r; ny=(yy-r)/r; rr=np.sqrt(nx*nx+ny*ny)
    tilt=-(nx+ny)*0.5                                              # upper-left brighter
    Lum=40+26*tilt
    rim=((rr>0.85)&(rr<0.99)&(tilt>0))*(58*tilt)                  # bright catch, upper-left edge
    Lum=np.clip(Lum+rim,8,235)
    aa=np.clip((1.0-(rr-0.97)/0.03),0,1); aa[rr<=0.97]=1; aa[rr>=1.0]=0
    img=np.zeros((n,n,4),np.uint8)
    for c in range(3): img[...,c]=Lum.astype(np.uint8)
    img[...,:3]=(img[...,:3]*np.array([0.97,1.0,1.06])).clip(0,255).astype(np.uint8)  # faint cool cast
    img[...,3]=(aa*255).astype(np.uint8)
    cv.alpha_composite(Image.fromarray(img,"RGBA"),(cx-r,cy-r))
    a=math.radians(ang_deg); dx=cx+math.cos(a)*r*0.60; dy=cy+math.sin(a)*r*0.60; dr=r*0.17
    d.ellipse([dx-dr,dy-dr,dx+dr,dy+dr],fill=(242,246,250,255))    # BIG white indicator
    d.text((cx,cy+r+16),label,font=font(20),fill=(150,156,164,255),anchor="mm")

def tint_frost(hue):
    base=np.asarray(frost_on).astype(float); mult=base.copy(); mult[...,:3]*= (np.array(hue)/255.0)
    w=(np.asarray(frost_mask).astype(float)/255.0)[...,None]; out=base*(1-w)+mult*w; out[...,3]=base[...,3]
    return Image.fromarray(out.clip(0,255).astype("uint8"),"RGBA")

CY=(200,232,255)
d.text((40,26),"DIGILORD — surround removed · ON lights the legend only · Octatrack knobs",font=font(23),fill=(230,232,236,255))

fy,fw,fh=72,150,86
for i,(t,lit,hue) in enumerate([("ARP",False,CY),("CHORD",False,CY),("SONG",False,CY),("FUNC",True,(95,210,106))]):
    r=(40+i*162,fy,40+i*162+fw,fy+fh); place_key(r,"wd"); legend(r,t,hue,lit)
gy=180
for i,(t,lit) in enumerate([("TRK",False),("PTN",False),("MUTE",True)]):
    r=(40+i*162,gy,40+i*162+fw,gy+fh); place_key(r,"wd"); legend(r,t,(233,236,241),lit)
tx=560
for i,(k,hue,lit) in enumerate([("play",(95,210,106),True),("stop",(233,236,241),False),("rec",(236,74,58),False)]):
    r=(tx+i*104,gy,tx+i*104+92,gy+92); place_key(r,"sq"); sym(r,k,hue,lit)
for i,(lb,ang) in enumerate([("A",-120),("B",-60),("C",20)]): knob(970+i*118,gy+42,46,ang,lb)

dy=308; dw=150
lanes=[("BD",(255,90,74)),("SD",(255,154,58)),("MT",(58,214,192)),("RS",(184,108,255)),
       ("HC",(74,163,255)),("CH",(255,210,58)),("OH",(255,210,58)),("CB",(90,209,106))]
d.text((40,dy-18),"DRUM LANES — dark key, colour letters",font=font(15),fill=(150,156,164,255))
for i,(t,hue) in enumerate(lanes):
    r=(40+i*160,dy,40+i*160+dw,dy+86); place_key(r,"wd"); legend(r,t,hue,i==0,px=30)

ny=426
d.text((40,ny-18),"STEP PADS — colour digits",font=font(15),fill=(150,156,164,255))
digs=[("1",(236,90,74)),("2",CY),("3",CY),("4",CY),("5",CY),("6",CY),("7",CY),("8",CY),("9",(255,210,58)),("13",(255,154,58)),("16",(184,108,255))]
for i,(t,hue) in enumerate(digs):
    r=(40+i*115,ny,40+i*115+100,ny+100); place_key(r,"sq"); legend(r,t,hue,px=40)

# before / after of the key edge
by=572
d.text((40,by-18),"key edge:  BEFORE (asset as-is)        AFTER (surround removed)",font=font(15),fill=(150,156,164,255))
cv.alpha_composite(dark["sq"].resize((110,110)),(60,by))
place_key((240,by,350,by+110),"sq")

# alt frosted pads
d.text((520,by-18),"ALT drum pads: frosted tinted",font=font(15),fill=(150,156,164,255))
for i,hue in enumerate([(90,209,106),(236,74,58),(58,214,192),(184,108,255)]):
    x0=520+i*118; cv.alpha_composite(tint_frost(hue).resize((100,100)),(x0,by))

cv.convert("RGB").save("/home/claude/digilord/design/asset_mockup2.png"); print("ok")
