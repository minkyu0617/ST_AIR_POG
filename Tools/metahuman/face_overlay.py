"""시안 얼굴과 직교 정면 렌더(face_fit.py)를 눈 위치로 맞춰 겹침 → 얼굴 윤곽·턱·눈썹 높이를 눈으로 비교 (D-66 3차).
시안 눈 = 추적기 눈꺼풀 곡선 중심, 렌더 눈 = 기준점 35/51 의 직교 투영. py -3 Tools/metahuman/face_overlay.py <out.png>"""
import json
import sys
from PIL import Image, ImageDraw

d = json.load(open("Saved/FPG_FaceFit.json"))
N, OW, CZ = d["n"], d["ortho"], d["cz"]
L = d["landmarks"]


def proj(p):
    return (N / 2 - p[0] * N / OW, N / 2 - (p[2] - CZ) * N / OW)


def eyec(side):
    pts = d["ref"][f"crv_eyelid_upper_{side}"] + d["ref"][f"crv_eyelid_lower_{side}"]
    return (sum(p[0] for p in pts) / len(pts), sum(p[1] for p in pts) / len(pts))


ra, rb = eyec("l"), eyec("r")
ea, eb = proj(L[35]), proj(L[51])
ref = Image.open("Saved/ref_face.png").convert("RGB")
ren = Image.open("Saved/FPG_FaceFit_render.png").convert("RGB")
# 시안을 렌더 눈 위치에 맞게 크기·이동
s = abs(ea[0] - eb[0]) / abs(ra[0] - rb[0])
rc = ((ra[0] + rb[0]) / 2, (ra[1] + rb[1]) / 2)
ec = ((ea[0] + eb[0]) / 2, (ea[1] + eb[1]) / 2)
big = ref.resize((int(N * s), int(N * s)), Image.LANCZOS)
al = Image.new("RGB", (N, N), "black")
al.paste(big, (int(ec[0] - rc[0] * s), int(ec[1] - rc[1] * s)))
K = 2
out = Image.new("RGB", (N * 3 * K, N * K), "white")
blend = Image.blend(al, ren, 0.5)
for i, im in enumerate((al, ren, blend)):
    out.paste(im.resize((N * K, N * K)), (i * N * K, 0))
dr = ImageDraw.Draw(out)
for y in range(0, N, 16):
    dr.line([(0, y * K), (N * 3 * K, y * K)], fill=(255, 255, 0) if y % 64 == 0 else (90, 90, 0), width=1)
dr.text((8, 8), f"REF aligned by eyes (scale {s:.2f})", fill="yellow")
dr.text((N * K + 8, 8), "render (ortho, no hair)", fill="yellow")
dr.text((2 * N * K + 8, 8), "50% blend", fill="yellow")
out.save(sys.argv[1])
print("ref eyes", ra, rb, "render eyes", ea, eb, "scale", s)
