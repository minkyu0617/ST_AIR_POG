from PIL import Image, ImageDraw, ImageFont
import os,sys
sys.path.insert(0,'/tmp/work/scripts')
from patches import font
O='/tmp/work/out'
INFO={'jack':('잭 · LANCER','주인공 · 전술형 비행복'),'jane':('제인 · HALO','교관 · 전술형 비행복(하네스 간소화)'),
      'doyun':('박도윤 · BOULDER','전술형 비행복 + 가슴 방호판'),'isaac':('아이작 벨 · BELL','중장 · 기본형 비행복')}
def kfont(sz):
    for f in ['/usr/share/fonts/truetype/nanum/NanumGothicBold.ttf','/usr/share/fonts/opentype/noto/NotoSansCJK-Bold.ttc','/usr/share/fonts/truetype/noto/NotoSansCJK-Bold.ttc']:
        if os.path.exists(f): return ImageFont.truetype(f,sz)
    return font(sz)
def sheet(ch):
    ims=[Image.open(f'{O}/{ch}/{v}.png') for v in ('front','side','back')]
    face=Image.open(f'{O}/{ch}/face.png')
    w,h=ims[0].size; fw=int(h*0.6)
    W=w*3+fw+40; H=h+120
    c=Image.new('RGB',(W,H),(14,17,22)); d=ImageDraw.Draw(c)
    t,s=INFO[ch]; d.text((30,22),t,font=kfont(52),fill=(225,230,238)); d.text((30+d.textlength(t,font=kfont(52))+30,40),s,font=kfont(30),fill=(140,150,165))
    for i,(im,lab) in enumerate(zip(ims,('정면','측면','후면'))):
        c.paste(im,(i*w,110)); d.text((i*w+20,120),lab,font=kfont(30),fill=(170,180,195))
    fc=face.resize((fw,fw)); c.paste(fc,(w*3+40,110)); d.text((w*3+60,120),'얼굴',font=kfont(30),fill=(170,180,195))
    c.save(f'{O}/sheet_{ch}.png',optimize=True)
    c.resize((W//2,H//2)).save(f'{O}/sheet_{ch}_small.jpg',quality=88)
if __name__=='__main__':
    for ch in sys.argv[1:]: sheet(ch)
