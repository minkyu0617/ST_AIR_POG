"""face_fit.py 결과(Saved/FPG_FaceFit.json) 분석: 두 얼굴 윤곽을 눈 중심·눈 사이 거리로 맞춰 겹쳐 그리고, 곡선별 차이를 표로.
py -3 Tools/metahuman/face_fit_analyze.py [out.png]"""
import json
import sys
from PIL import Image, ImageDraw

d = json.load(open("Saved/FPG_FaceFit.json"))
ref, ren = d["ref"], d["render"]


def eye_center(c, side):
    pts = [p for k, v in c.items() if k.startswith("crv_eyelid") and k.endswith(side) for p in v]
    if not pts:
        pts = [p for k, v in c.items() if "eye" in k and k.endswith(side) for p in v]
    return (sum(p[0] for p in pts) / len(pts), sum(p[1] for p in pts) / len(pts))


def norm(c):
    l, r = eye_center(c, "_l"), eye_center(c, "_r")
    cx, cy = (l[0] + r[0]) / 2, (l[1] + r[1]) / 2
    s = abs(l[0] - r[0])
    return {k: [((p[0] - cx) / s, (p[1] - cy) / s) for p in v] for k, v in c.items()}, (cx, cy, s)


A, ta = norm(ref)
B, tb = norm(ren)
print("keys", sorted(A.keys()))
W = 800
img = Image.new("RGB", (W, W), "white")
dr = ImageDraw.Draw(img)


def P(p):
    return (W / 2 + p[0] * 160, W * 0.38 + p[1] * 160)


for c, col in ((A, (200, 40, 40)), (B, (40, 90, 220))):
    for k, v in c.items():
        if len(v) > 1:
            dr.line([P(p) for p in v], fill=col, width=2)
dr.text((10, 10), "red = REF (design)   blue = render", fill="black")
img.save(sys.argv[1] if len(sys.argv) > 1 else "Saved/FPG_FaceFit_overlay.png")
for k in sorted(A):
    if k in B and A[k] and B[k]:
        ax = sum(p[0] for p in A[k]) / len(A[k]); ay = sum(p[1] for p in A[k]) / len(A[k])
        bx = sum(p[0] for p in B[k]) / len(B[k]); by = sum(p[1] for p in B[k]) / len(B[k])
        aw = max(p[0] for p in A[k]) - min(p[0] for p in A[k]); bw = max(p[0] for p in B[k]) - min(p[0] for p in B[k])
        ah = max(p[1] for p in A[k]) - min(p[1] for p in A[k]); bh = max(p[1] for p in B[k]) - min(p[1] for p in B[k])
        print(f"{k:32s} centre ref ({ax:+.2f},{ay:+.2f}) ren ({bx:+.2f},{by:+.2f})  w {aw:.2f}/{bw:.2f}  h {ah:.2f}/{bh:.2f}")
print("eye dist px ref", ta[2], "render", tb[2], "(render cm per eye-dist:", tb[2] / d["n"] * d["ortho"], ")")
