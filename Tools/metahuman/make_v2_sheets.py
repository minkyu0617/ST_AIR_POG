"""
시나리오 인물 v2 새 시안 (D-66, 2026-12-11) 촬영 결과를 SourceArt/Pilots/Scenario3D/v2/ 로 옮기고 시트를 만듦.
사용: py -3 Tools/metahuman/make_v2_sheets.py
입력: Saved/Screenshots/FPG_Pilot_<이름>_studio_*.png, FPG_Pilot_LANCER_HALO_carrier_*.png
출력: v2/<이름>_{face,face_q34,front,q34,side_r,side_l,back}.png, v2/<이름>_sheet.png (정면·측면·후면 + 얼굴),
      v2/turnaround.png (두 사람 정면·측면·후면 — 시안 turnaround 와 같은 배치), v2/carrier_{wide,mid}.png
"""
import os
import shutil

from PIL import Image, ImageDraw, ImageFont

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SRC = os.path.join(ROOT, "Saved", "Screenshots")
DST = os.path.join(ROOT, "SourceArt", "Pilots", "Scenario3D", "v2")
os.makedirs(DST, exist_ok=True)
SHOTS = ("face", "face_q34", "front", "q34", "side_r", "side_l", "back")
SIDE = {"LANCER": "side_r", "HALO": "side_l"}   # 헬멧을 낀 쪽이 보이게 (잭 오른팔, 제인 왼팔)


def font(sz):
    for f in ("C:/Windows/Fonts/malgunbd.ttf", "C:/Windows/Fonts/arialbd.ttf"):
        if os.path.exists(f):
            return ImageFont.truetype(f, sz)
    return ImageFont.load_default()


def load(name, shot):
    p = os.path.join(SRC, f"FPG_Pilot_{name}_studio_{shot}.png")
    return Image.open(p).convert("RGB") if os.path.exists(p) else None


def label(im, text):
    d = ImageDraw.Draw(im)
    d.text((24, 16), text, fill=(240, 240, 240), font=font(44), stroke_width=3, stroke_fill=(20, 20, 20))
    return im


have = []
for name in ("LANCER", "HALO"):
    ims = {s: load(name, s) for s in SHOTS}
    if not ims["front"]:
        continue
    have.append(name)
    for s, im in ims.items():
        if im:
            im.save(os.path.join(DST, f"{name}_{s}.png"))
    body = [ims[k] for k in ("front", SIDE[name], "back") if ims[k]]
    H = 1200
    body = [b.resize((int(b.width * H / b.height), H)) for b in body]
    faces = [ims[k] for k in ("face", "face_q34") if ims[k]]
    faces = [f.resize((H // 2, H // 2)) for f in faces]
    W = sum(b.width for b in body) + (H // 2 if faces else 0)
    sheet = Image.new("RGB", (W, H), (30, 31, 33))
    x = 0
    for b, t in zip(body, ("정면", "측면", "후면")):
        sheet.paste(label(b, t), (x, 0))
        x += b.width
    for k, f in enumerate(faces):
        sheet.paste(f, (x, k * (H // 2)))
    sheet.save(os.path.join(DST, f"{name}_sheet.png"))
    print("sheet", name, sheet.size)

if len(have) == 2:   # 시안 turnaround 와 같은 배치: 왼쪽 두 사람 정면, 오른쪽 위 측면, 아래 후면
    H = 1100
    def get(n, s):
        im = load(n, s)
        return im.resize((int(im.width * H / im.height), H)) if im else Image.new("RGB", (int(1200 * H / 2000), H))
    fr = [get(n, "front") for n in have]
    sd = [get(n, SIDE[n]) for n in have]
    bk = [get(n, "back") for n in have]
    w1 = sum(i.width for i in fr)
    half = H // 2
    sd = [i.resize((i.width // 2, half)) for i in sd]
    bk = [i.resize((i.width // 2, half)) for i in bk]
    w2 = max(sum(i.width for i in sd), sum(i.width for i in bk))
    t = Image.new("RGB", (w1 + w2, H), (30, 31, 33))
    x = 0
    for i in fr:
        t.paste(i, (x, 0))
        x += i.width
    x = w1
    for i in sd:
        t.paste(i, (x, 0))
        x += i.width
    x = w1
    for i in bk:
        t.paste(i, (x, half))
        x += i.width
    d = ImageDraw.Draw(t)
    for txt, pos in (("정면", (20, 14)), ("측면", (w1 + 16, 10)), ("후면", (w1 + 16, half + 10))):
        d.text(pos, txt, fill=(245, 245, 245), font=font(40), stroke_width=3, stroke_fill=(15, 15, 15))
    t.save(os.path.join(DST, "turnaround.png"))
    print("turnaround", t.size)

for k in ("wide", "mid"):
    p = os.path.join(SRC, f"FPG_Pilot_LANCER_HALO_carrier_{k}.png")
    if os.path.exists(p):
        shutil.copy(p, os.path.join(DST, f"carrier_{k}.png"))
        print("carrier", k)
