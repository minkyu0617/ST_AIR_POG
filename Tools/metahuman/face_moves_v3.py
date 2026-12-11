"""D-66 3차: 시안 얼굴 비율(눈 사이 거리 ED 기준)에 맞춘 얼굴 기준점 이동표를 만듦.
측정 (시안 ref_face.png / 직교 렌더 FPG_FaceFit_render.png, 같은 눈 기준):
  얼굴 폭(눈 높이)  1.85 / 2.31 ED,  턱 폭(입 높이) 1.68 / 2.05,  코 밑 0.56 / 0.71,  입 0.88 / 1.06,  턱끝 1.63 / 1.90
→ 눈·눈썹을 0.3 cm 바깥으로(ED 6.8→7.4), 얼굴 윤곽을 눈 높이 1.1 cm·입 높이 0.9 cm 안쪽으로, 아래 얼굴을 위로(코 0.8·입 0.85·턱끝 1.0 cm).
입력: Saved/FPG_FaceFit.json 의 landmarks(현재 얼굴), 출력: Tools/metahuman/data/LANCER_face_v3.json [[idx, dx, dy, dz], …] (cm)
py -3 Tools/metahuman/face_moves_v3.py"""
import json
import math

L = json.load(open("Saved/FPG_FaceFit.json"))["landmarks"]
EYE_Z = (L[35][2] + L[51][2]) / 2
moves = []
for i, (x, y, z) in enumerate(L):
    if y < -6 or abs(x) > 12:   # 뒤통수·목·귀 뒤
        continue
    sx = 1.0 if x > 0 else -1.0
    dx = dz = 0.0
    if 1.0 < abs(x) < 6.6 and EYE_Z - 1.8 < z < EYE_Z + 6.5 and y > 4:   # 눈·눈썹: 바깥으로
        dx += sx * 0.3 * min(1.0, (abs(x) - 1.0) / 2.0)
    if abs(x) > 6.6 and y < 3.5:   # 얼굴 윤곽(옆면): 안쪽으로 — 앞쪽(y>3.5)은 눈꼬리·눈썹 끝이라 뺌 (눈 높이 1.1, 입 높이 0.9, 턱 0.5)
        zz = z - EYE_Z
        w = 1.1 if zz > -2 else (0.9 + 0.2 * (zz + 7) / 5 if zz > -7 else max(0.3, 0.9 - 0.1 * (-7 - zz)))
        dx -= sx * w * min(1.0, (abs(x) - 6.6) / 1.5 + 0.4)
    elif abs(x) > 4.5 and z < EYE_Z - 6 and y < 6:   # 턱선 안쪽 점 (입꼬리 y≈7 은 뺌)
        dx -= sx * 0.5
    d = EYE_Z - 1.0 - z   # 눈 아래 거리
    if d > 0 and y > -6:
        dz = min(d, 5.0) * 0.16 + max(0.0, d - 7.0) * 0.03
    if abs(dx) > 1e-3 or abs(dz) > 1e-3:
        moves.append([i, round(dx, 3), 0.0, round(dz, 3)])
json.dump(moves, open("Tools/metahuman/data/LANCER_face_v3.json", "w"), indent=0)
print(len(moves), "moves; eye z", EYE_Z)
for m in moves:
    print(m, [round(c, 1) for c in L[m[0]]])
