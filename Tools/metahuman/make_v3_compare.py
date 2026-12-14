"""D-66 3차: [시안 | 렌더] 나란히 비교 이미지 (잭). 시안 크롭 좌표는 jack_jane_v2_turnaround (1408x768) 기준.
py -3 Tools/metahuman/make_v3_compare.py <ref.png> <tag>"""
import sys
from PIL import Image, ImageDraw

ref = Image.open(sys.argv[1]).convert("RGB")
tag = sys.argv[2]
S = "Saved/Screenshots/FPG_Pilot_LANCER_studio_"
OUT = "SourceArt/Pilots/Scenario3D/v3/compare/"
H = 1000


def fit(im, h):
    return im.resize((int(im.width * h / im.height), h), Image.LANCZOS)


def autocrop(im, pad=0.04):
    """렌더 인물 둘레로 자름 — 가로는 가운데 기준 세로 비율 0.55."""
    w, h = im.size
    cw = int(h * 0.55)
    return im.crop(((w - cw) // 2, 0, (w + cw) // 2, h))


def pair(box, shot, name, crop=None):
    a = fit(ref.crop(box), H)
    import os
    src = S + shot + ".png"
    if shot == "back" and os.path.exists(S + "back_hips.png"):   # r13: 양손 허리 자세로 따로 찍은 후면
        src = S + "back_hips.png"
    r = Image.open(src).convert("RGB")
    r = r.crop(crop) if crop else autocrop(r)
    b = fit(r, H)
    o = Image.new("RGB", (a.width + b.width + 12, H + 40), "white")
    o.paste(a, (0, 40))
    o.paste(b, (a.width + 12, 40))
    d = ImageDraw.Draw(o)
    d.text((10, 12), "REF (v2 turnaround)", fill="black")
    d.text((a.width + 22, 12), f"UE render {tag}", fill="black")
    o.save(f"{OUT}{name}_{tag}.png")
    print("saved", f"{OUT}{name}_{tag}.png")


ONLY = sys.argv[3] if len(sys.argv) > 3 else ""   # "back": 후면만 (양손 허리 자세 촬영 뒤)
if ONLY != "back":
    pair((60, 40, 420, 735), "front", "jack_front")
    pair((830, 40, 1045, 385), "side_r", "jack_side", crop=(250, 0, 950, 1130))
pair((800, 400, 1070, 735), "back", "jack_back", crop=(230, 200, 970, 1400))
if ONLY != "back":
    pair((185, 40, 300, 155), "face", "jack_face", crop=(200, 0, 1400, 1200))
    # v4 (2026-12-14): 측면 얼굴 확대 — 머리 위치는 r16 측면 촬영 기준 (카메라·자세가 바뀌면 다시 잴 것)
    pair((860, 35, 990, 165), "side_l", "jack_sideface", crop=(440, 150, 760, 470))
