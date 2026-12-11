"""직교 정면 렌더(검은 배경)에서 얼굴 윤곽 폭을 눈 사이 거리(ED) 단위로 잼. 눈 = 기준점 35/51 투영. (D-66 3차)
py -3 Tools/metahuman/face_measure.py [render.png]"""
import json
import sys
from PIL import Image

d = json.load(open("Saved/FPG_FaceFit.json"))
N, OW, CZ = d["n"], d["ortho"], d["cz"]
L = d["landmarks"]
im = Image.open(sys.argv[1] if len(sys.argv) > 1 else "Saved/FPG_FaceFit_render.png").convert("RGB")
px = im.load()


def proj(p):
    return (N / 2 - p[0] * N / OW, N / 2 - (p[2] - CZ) * N / OW)


ea, eb = proj(L[35]), proj(L[51])
ed = abs(ea[0] - eb[0])
ey = (ea[1] + eb[1]) / 2


def width(y):
    y = int(round(y))
    xs = [x for x in range(N) if sum(px[x, y]) > 120 and px[x, y][0] > px[x, y][2] + 10]   # 피부(붉은기) 화소
    return (max(xs) - min(xs)) / ed if xs else 0


# 턱끝: 가운데 세로줄에서 피부 → 목 그늘 경계 대신, 기준점 11 (턱끝) 투영
chin = (proj(L[11])[1] - ey) / ed
nose = (proj(L[62])[1] - ey) / ed
print(f"ED {ed:.1f}px = {ed * OW / N:.2f} cm | 턱끝 {chin:.2f} (시안 1.63) | 코끝 {nose:.2f}")
for name, r, ref in (("코 밑", 0.56, None), ("입", 0.88, 1.68), ("입-턱 중간", 1.25, 1.40), ("턱 위", 1.45, 1.16)):
    print(f"{name:8s} {r:.2f}ED 아래: 폭 {width(ey + r * ed):.2f} ED" + (f" (시안 {ref})" if ref else ""))
