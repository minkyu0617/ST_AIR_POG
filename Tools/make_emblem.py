"""FPG — 엠블럼(날개 달린 별) PNG 만들기 (D-59).

타이틀 화면은 엠블럼을 코드로 그리지만(UFPGTitleDecor, FPGTitleWidget.cpp), 부팅 화면(FPGStartup)과
Windows 스플래시는 엔진이 뜨기 전이라 같은 도안을 그림 파일로 씁니다. 좌표·색은 FPGTitleWidget.cpp 의
"2) 엠블럼" 과 똑같이 맞춥니다 — 도안을 바꾸면 둘 다 고치고 이 스크립트를 다시 돌리십시오.

    py Tools/make_emblem.py      → Content/Splash/Emblem.png (투명 배경, 400×290)
"""
import math
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / 'Content' / 'Splash' / 'Emblem.png'

W, H = 400, 290
CX, CY = 200, 150          # 엠블럼 중심 (타이틀의 EmblemY 자리)
S = 1.15                   # FPGTitleWidget.cpp 와 같은 배율
SS = 4                     # 슈퍼샘플링
LIGHT = np.array([0xA9, 0xB6, 0xC8], float)   # 새벽 판 금속색 (위)
DARK = np.array([0x4A, 0x5A, 0x70], float)    # (아래)
STAR = (0xF4, 0xF8, 0xFC, 255)


def at(x, y):
    return ((CX + x * S) * SS, (CY + y * S) * SS)


def main():
    wings = []
    for side in (-1, 1):
        for i in range(3):
            ln = 150 - 30 * i
            y0 = -14 + 17 * i
            wings.append([at(side * 30, y0), at(side * ln, y0 - 34 + 6 * i), at(side * (ln - 18), y0 - 20 + 8 * i), at(side * 34, y0 + 12)])
    spire = [at(0, -125), at(24, -8), at(0, 30), at(-24, -8)]

    # 금속 판 — 위아래 그라데이션을 다각형 모양으로 오려 냄
    mask = Image.new('L', (W * SS, H * SS), 0)
    md = ImageDraw.Draw(mask)
    for poly in wings + [spire]:
        md.polygon(poly, fill=255)
    ys = (np.arange(H * SS) / SS - (CY - 120 * S)) / (180 * S)
    t = np.clip(ys, 0, 1)[:, None]
    grad = LIGHT * (1 - t) + DARK * t                     # (H*SS, 3)
    rgb = np.repeat(grad[:, None, :], W * SS, axis=1).astype(np.uint8)
    img = Image.fromarray(rgb, 'RGB').convert('RGBA')
    img.putalpha(mask)
    d = ImageDraw.Draw(img)
    for poly in wings + [spire]:
        d.line(poly + [poly[0]], fill=(255, 255, 255, 140), width=int(1.2 * SS), joint='curve')

    # 별
    sx, sy = at(0, 34)
    ro, ri = 40 * S * SS, 16 * S * SS
    pts = []
    for k in range(10):
        a = math.radians(-90 + k * 36)
        r = ro if k % 2 == 0 else ri
        pts.append((sx + math.cos(a) * r, sy + math.sin(a) * r))
    d.polygon(pts, fill=STAR)

    img = img.resize((W, H), Image.LANCZOS)
    OUT.parent.mkdir(parents=True, exist_ok=True)
    img.save(OUT)
    print('wrote', OUT.relative_to(ROOT))


if __name__ == '__main__':
    main()
