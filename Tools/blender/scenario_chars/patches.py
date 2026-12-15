from PIL import Image, ImageDraw, ImageFont
import math, os
D='/tmp/work/tex'
def font(sz):
    for f in ['/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf','/usr/share/fonts/dejavu/DejaVuSans-Bold.ttf']:
        if os.path.exists(f): return ImageFont.truetype(f,sz)
    return ImageFont.load_default()
def flag_us():
    W,H=380,200; im=Image.new('RGB',(W,H),(178,34,52)); d=ImageDraw.Draw(im)
    for i in range(13):
        if i%2: d.rectangle([0,i*H/13,W,(i+1)*H/13],fill=(240,240,240))
    d.rectangle([0,0,W*0.4,H*7/13],fill=(40,50,110))
    for r in range(9):
        for c in range(6 if r%2==0 else 5):
            x=(c+ (0.5 if r%2 else 0))*W*0.4/6+10; y=r*H*7/13/9+6
            d.ellipse([x-3,y-3,x+3,y+3],fill=(240,240,240))
    return border(im)
def flag_kr():
    W,H=300,200; im=Image.new('RGB',(W,H),(245,245,245)); d=ImageDraw.Draw(im)
    cx,cy,R=W/2,H/2,50
    d.pieslice([cx-R,cy-R,cx+R,cy+R],180+33,33,fill=(205,46,58)); d.pieslice([cx-R,cy-R,cx+R,cy+R],33,180+33,fill=(0,71,160))
    a=math.radians(33)
    for s,col in ((1,(205,46,58)),(-1,(0,71,160))):
        px,py=cx-s*R/2*math.cos(a),cy-s*R/2*math.sin(a)
        d.ellipse([px-R/2,py-R/2,px+R/2,py+R/2],fill=col)
    for k,(ang) in enumerate([146,34,214,326]):
        ra=math.radians(ang); bx,by=cx+math.cos(ra)*85,cy-math.sin(ra)*72
        for j in range(3):
            off=(j-1)*9
            ox,oy=bx+math.cos(ra)*off,by-math.sin(ra)*off
            tx,ty=-math.sin(ra)*16,-math.cos(ra)*16
            d.line([ox-tx,oy-ty,ox+tx,oy+ty],fill=(10,10,10),width=6)
    return border(im)
def border(im,c=(30,30,30),w=8):
    d=ImageDraw.Draw(im); d.rectangle([0,0,im.width-1,im.height-1],outline=c,width=w); return im
def emblem(text='HAWKS',col=(150,170,200),bg=(25,30,40),glow=False):
    S=400; im=Image.new('RGBA',(S,S),(0,0,0,0)); d=ImageDraw.Draw(im)
    d.ellipse([8,8,S-8,S-8],fill=bg,outline=col,width=14)
    # wings
    for s in (1,-1):
        for k in range(4):
            y=170+k*24; x0=S/2+s*30; x1=S/2+s*(150-k*25)
            d.polygon([(x0,y),(x1,y-30+k*4),(x1-s*20,y+10),(x0,y+18)],fill=col)
    d.polygon([(S/2,110),(S/2+28,190),(S/2,290),(S/2-28,190)],fill=col)
    f=font(46); tw=d.textlength(text,font=f); d.text((S/2-tw/2,300),text,font=f,fill=col)
    return im
def nametag(call,col=(200,205,215)):
    W,H=420,140; im=Image.new('RGB',(W,H),(22,24,28)); d=ImageDraw.Draw(im)
    d.rectangle([4,4,W-5,H-5],outline=(70,72,78),width=6)
    # small wings
    for s in (1,-1):
        d.polygon([(W/2,30),(W/2+s*90,22),(W/2+s*70,36),(W/2,44)],fill=col)
    f=font(54); tw=d.textlength(call,font=f); d.text((W/2-tw/2,55),call,font=f,fill=col)
    return im
def make_all():
    flag_us().save(D+'/flag_us.png'); flag_kr().save(D+'/flag_kr.png')
    emblem().save(D+'/emb_hawks.png'); emblem(col=(90,170,255),bg=(10,25,45)).save(D+'/emb_glow.png')
    emblem('LAF',col=(200,180,110),bg=(25,28,35)).save(D+'/emb_laf.png')
    for c in ['LANCER','HALO','BOULDER','BELL']: nametag(c).save(D+f'/name_{c}.png')
if __name__=='__main__': make_all()
