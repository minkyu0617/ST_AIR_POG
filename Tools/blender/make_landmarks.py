"""
FPG 랜드마크 모델 생성기 (Blender 5.x, 2026-12-03, docs/14 D-26).

실행:  Tools/blender/make_buildings.ps1 이 건물·나무와 함께 부릅니다 (blender -b -P 이 파일 -- <출력폴더>)
출력:  SourceArt/Landmarks/SM_FPG_LM_<데이터ID>.fbx + _preview.png

실제 사진(위키미디어 공용 자료)을 보고 실루엣과 비례를 맞춘 형태입니다. 세부 장식은 비행 게임 거리(수백 m)에서
읽히는 수준까지만. 치수는 실제 미터 (DT_MapLayout 의 Height 와 같은 값) — 언리얼에서 데이터 높이에 맞춰 배율을 정합니다.

좌표: 원점 = 바닥 가운데, +Z 위, +X = 북쪽(맵 위쪽), +Y = **서쪽**. 언리얼로 가져오면 Y 가 뒤집혀(오른손→왼손 좌표)
      언리얼 +Y = 동쪽이 됩니다 (2026-12-03 가져오기 바운드로 확인). 맵 블록아웃 액터가 모델 원점 기준으로 놓습니다.
재질 슬롯 (이름으로 찾음): Main(데이터 색) · Glass(유리) · Trim(짙은 금속·지붕) · Accent(데이터 색 + 야간 발광) · Stone(밝은 석재)

⚠️ 실존 건물의 외형은 나라·건물에 따라 상표·디자인권 대상일 수 있습니다 (예: 엠파이어 스테이트 빌딩).
    출시 전 외부 확인 사항 — docs/14 D-26 참고. 이 파일은 형태만 만들고 판단하지 않습니다.
"""
import math
import os
import sys

import bmesh
import bpy
from mathutils import Matrix, Vector

SLOTS = ["Main", "Glass", "Trim", "Accent", "Stone"]
MAIN, GLASS, TRIM, ACCENT, STONE = range(5)


# ─────────────────────────────────────────────────────────────
# 기본 도형
# ─────────────────────────────────────────────────────────────

def _mark(faces, mat):
    for f in faces:
        f.material_index = mat


def _new_faces(bm, verts):
    return {f for v in verts for f in v.link_faces}


def box(bm, cx, cy, z0, sx, sy, h, mat, rot=0.0):
    """바닥 가운데 (cx, cy, z0), 크기 sx × sy × h"""
    m = Matrix.Translation((cx, cy, z0 + h / 2)) @ Matrix.Rotation(rot, 4, "Z") @ Matrix.Diagonal((sx, sy, h, 1))
    res = bmesh.ops.create_cube(bm, size=1.0, matrix=m)
    _mark(_new_faces(bm, res["verts"]), mat)


def cyl(bm, cx, cy, z0, h, r0, r1, mat, seg=24, cap=True, rot=0.0):
    m = Matrix.Translation((cx, cy, z0 + h / 2)) @ Matrix.Rotation(rot, 4, "Z")
    res = bmesh.ops.create_cone(bm, cap_ends=cap, segments=seg, radius1=r0, radius2=max(r1, 0.001), depth=h, matrix=m)
    _mark(_new_faces(bm, res["verts"]), mat)


def cyl_between(bm, a, b, r, mat, seg=8):
    """두 점 사이 원기둥 (케이블·살·기둥)"""
    a, b = Vector(a), Vector(b)
    axis = b - a
    q = axis.normalized().to_track_quat("Z", "Y").to_matrix().to_4x4()
    res = bmesh.ops.create_cone(bm, cap_ends=True, segments=seg, radius1=r, radius2=r, depth=axis.length,
                                matrix=Matrix.Translation(a + axis * 0.5) @ q)
    _mark(_new_faces(bm, res["verts"]), mat)


def sphere(bm, c, r, mat, sub=3, squash=1.0):
    res = bmesh.ops.create_icosphere(bm, subdivisions=sub, radius=r)
    for v in res["verts"]:
        v.co = Vector((v.co.x, v.co.y, v.co.z * squash)) + Vector(c)
    faces = _new_faces(bm, res["verts"])
    _mark(faces, mat)
    for f in faces:
        f.smooth = True                      # 구는 매끈하게 (돔·둥팡밍주)


def loft(bm, rings, mat, cap_bottom=True, cap_top=True):
    """같은 점 개수의 단면 고리들 [(z, [(x, y), ...]), ...] 을 이어 옆면을 만듭니다 (반시계 단면)."""
    vr = [[bm.verts.new((x, y, z)) for (x, y) in pts] for (z, pts) in rings]
    n = len(vr[0])
    faces = []
    for a, b in zip(vr, vr[1:]):
        for i in range(n):
            j = (i + 1) % n
            faces.append(bm.faces.new((a[i], a[j], b[j], b[i])))
    if cap_bottom:
        faces.append(bm.faces.new(list(reversed(vr[0]))))
    if cap_top:
        faces.append(bm.faces.new(vr[-1]))
    _mark(faces, mat)
    return vr


def prism(bm, pts, z0, z1, mat):
    loft(bm, [(z0, pts), (z1, pts)], mat)


def pyramid(bm, cx, cy, z0, sx, sy, h, mat, top=0.0, rot=0.0):
    """사각뿔(대) — 첨탑·지붕. top = 꼭대기 폭 비율"""
    c, s = math.cos(rot), math.sin(rot)

    def ring(z, k):
        out = []
        for (x, y) in ((-1, -1), (1, -1), (1, 1), (-1, 1)):
            px, py = x * sx / 2 * k, y * sy / 2 * k
            out.append((cx + px * c - py * s, cy + px * s + py * c))
        return (z, out)
    if top <= 0.0:
        base = ring(z0, 1.0)[1]
        vb = [bm.verts.new((x, y, z0)) for (x, y) in base]
        apex = bm.verts.new((cx, cy, z0 + h))
        faces = [bm.faces.new((vb[i], vb[(i + 1) % 4], apex)) for i in range(4)]
        faces.append(bm.faces.new(list(reversed(vb))))
        _mark(faces, mat)
    else:
        loft(bm, [ring(z0, 1.0), ring(z0 + h, top)], mat)


def ngon(r, n, phase=0.0, sx=1.0, sy=1.0):
    return [(math.cos(phase + 2 * math.pi * i / n) * r * sx, math.sin(phase + 2 * math.pi * i / n) * r * sy) for i in range(n)]


def rounded_rect(hx, hy, r, per=4):
    """모서리가 둥근 사각 단면 (반시계)"""
    pts = []
    for (cx, cy, a0) in ((hx - r, hy - r, 0.0), (-hx + r, hy - r, 0.5 * math.pi), (-hx + r, -hy + r, math.pi), (hx - r, -hy + r, 1.5 * math.pi)):
        for i in range(per + 1):
            a = a0 + 0.5 * math.pi * i / per
            pts.append((cx + math.cos(a) * r, cy + math.sin(a) * r))
    return pts


def pinnacle(bm, x, y, z0, w, h, mat=MAIN, tip=TRIM):
    """고딕 작은 첨탑 — 각기둥 + 뾰족 지붕"""
    box(bm, x, y, z0, w, w, h * 0.6, mat)
    pyramid(bm, x, y, z0 + h * 0.6, w * 1.1, w * 1.1, h * 0.4, tip)


def hip_roof(bm, cx, cy, z0, sx, sy, h, mat, upturn=0.0, rot=0.0, segs=4):
    """팔작/우진각 지붕 — 처마 네 귀가 들린(upturn) 곡면. 한옥 지붕용 (경복궁)."""
    c, s = math.cos(rot), math.sin(rot)
    ridge = max(sx - sy, 0.0) * 0.5   # 용마루 반길이 (긴 변 방향 X)
    rings = []
    for i in range(segs + 1):
        t = i / segs
        k = 1.0 - t                   # 처마(1) → 용마루(0)
        z = z0 + h * (1 - (1 - t) ** 1.6)   # 오목한 지붕 곡선
        hx = ridge + (sx / 2 - ridge) * k
        hy = (sy / 2) * k + 0.05
        pts = []
        for (px, py) in ((-hx, -hy), (hx, -hy), (hx, hy), (-hx, hy)):
            pts.append((cx + px * c - py * s, cy + px * s + py * c))
        rings.append((z, pts))
    vr = loft(bm, rings, mat)
    if upturn > 0.0:
        for v in vr[0]:
            v.co.z += upturn          # 처마 귀 들림
        for v in vr[1]:
            v.co.z += upturn * 0.35


# ─────────────────────────────────────────────────────────────
# 런던
# ─────────────────────────────────────────────────────────────

def ldn_big_ben(bm):
    """엘리자베스 타워 (96 m) — 석회암 탑신, 금박 시계면 4 개, 종루, 주철 첨탑"""
    box(bm, 0, 0, 0, 13.5, 13.5, 3, STONE)
    box(bm, 0, 0, 3, 12, 12, 52, MAIN)
    # 고딕 수직 패널 (탑신 리브)
    for side in range(4):
        rot = side * math.pi / 2
        c, s = math.cos(rot), math.sin(rot)
        for k in range(-2, 3):
            x, y = 6.15, k * 2.3
            box(bm, x * c - y * s, x * s + y * c, 3, 0.35, 0.5, 52, MAIN, rot)
    for z in (18, 36, 54):
        box(bm, 0, 0, z, 12.8, 12.8, 0.8, STONE)
    # 시계 단
    box(bm, 0, 0, 55, 14, 14, 15, MAIN)
    for side in range(4):
        rot = side * math.pi / 2
        c, s = math.cos(rot), math.sin(rot)
        box(bm, 7.05 * c, 7.05 * s, 57.2, 0.3, 9.4, 9.4, TRIM, rot)            # 금박 틀
        m = Matrix.Translation((7.3 * c, 7.3 * s, 61.9)) @ Matrix.Rotation(rot, 4, "Z") @ Matrix.Rotation(math.pi / 2, 4, "Y")
        res = bmesh.ops.create_cone(bm, cap_ends=True, segments=32, radius1=3.5, radius2=3.5, depth=0.3, matrix=m)
        _mark(_new_faces(bm, res["verts"]), STONE)                             # 시계 문자판 (흰 유백 유리)
    # 종루 — 네 귀 기둥 + 아치 개구부(어두운 안쪽)
    box(bm, 0, 0, 70, 10.5, 10.5, 8, TRIM)
    for (x, y) in ((1, 1), (1, -1), (-1, 1), (-1, -1)):
        box(bm, x * 5.6, y * 5.6, 70, 2.0, 2.0, 8, MAIN)
        pinnacle(bm, x * 6.4, y * 6.4, 70, 1.4, 9)
    for side in range(4):
        rot = side * math.pi / 2
        c, s = math.cos(rot), math.sin(rot)
        for k in (-2.4, 0, 2.4):
            box(bm, 5.6 * c - k * s, 5.6 * s + k * c, 70, 0.5, 0.45, 8, MAIN, rot)
    box(bm, 0, 0, 78, 12.6, 12.6, 1.2, STONE)
    # 첨탑 — 가파른 사각뿔 + 등불 + 꼭지
    pyramid(bm, 0, 0, 79.2, 11.6, 11.6, 13.5, TRIM, top=0.18)
    for (x, y) in ((1, 1), (1, -1), (-1, 1), (-1, -1)):
        pinnacle(bm, x * 5.4, y * 5.4, 79.2, 1.1, 8, TRIM, TRIM)
    box(bm, 0, 0, 92.7, 2.2, 2.2, 1.6, ACCENT)                                   # 에어턴 등
    pyramid(bm, 0, 0, 94.3, 1.6, 1.6, 2.0, TRIM)


def ldn_parliament(bm):
    """웨스트민스터 궁 — 강을 따라 긴 고딕 몸체(X), 남쪽 끝 빅토리아 타워(98 m), 가운데 첨탑(91 m)"""
    L, D = 250.0, 56.0
    box(bm, 0, 0, 0, L, D, 21, MAIN)
    box(bm, 0, 0, 21, L - 6, D - 8, 5, TRIM)                                     # 지붕 (청회색 슬레이트)
    pyramid(bm, 0, 0, 26, L - 10, D - 14, 4, TRIM, top=0.9)
    # 강 쪽(동쪽 +Y) 정면 — 창 띠와 버트레스 첨탑 열
    for side in (1, -1):
        y = side * (D / 2 + 0.2)
        box(bm, 0, y, 4, L - 8, 0.4, 14, GLASS)
        n = int(L / 7.5)
        for i in range(n + 1):
            x = -L / 2 + i * L / n
            box(bm, x, y + side * 0.4, 0, 1.4, 1.2, 21, MAIN)
            pinnacle(bm, x, y + side * 0.4, 21, 1.1, 7)
    # 끝 파빌리온 (조금 높고 튀어나온 블록)
    for x in (-L / 2 + 10, -40, 40, L / 2 - 10):
        box(bm, x, 0, 0, 16, D + 4, 26, MAIN)
        pyramid(bm, x, 0, 26, 15, D + 2, 6, TRIM, top=0.6)
        for (dx, dy) in ((1, 1), (1, -1), (-1, 1), (-1, -1)):
            pinnacle(bm, x + dx * 7.5, dy * (D / 2 + 1.5), 26, 1.4, 9)
    # 빅토리아 타워 (남쪽 = -X)
    vx = -L / 2 + 14
    box(bm, vx, 0, 0, 23, 23, 82, MAIN)
    for z in (30, 55, 75):
        box(bm, vx, 0, z, 23.6, 23.6, 1.0, STONE)
    for side in range(4):
        rot = side * math.pi / 2
        c, s = math.cos(rot), math.sin(rot)
        box(bm, vx + 11.7 * c, 11.7 * s, 40, 0.3, 8, 30, GLASS, rot)
    for (dx, dy) in ((1, 1), (1, -1), (-1, 1), (-1, -1)):
        box(bm, vx + dx * 10.5, dy * 10.5, 0, 3.4, 3.4, 88, MAIN)
        pyramid(bm, vx + dx * 10.5, dy * 10.5, 88, 3.4, 3.4, 8, TRIM)
    pyramid(bm, vx, 0, 82, 21, 21, 6, TRIM, top=0.5)
    cyl(bm, vx, 0, 88, 10, 0.3, 0.3, TRIM, seg=6)                                # 깃대
    # 중앙 로비 첨탑 (팔각)
    prism(bm, ngon(9, 8, math.pi / 8), 0, 52, MAIN)
    loft(bm, [(52, ngon(9, 8, math.pi / 8)), (88, ngon(1.2, 8, math.pi / 8))], TRIM)
    cyl(bm, 0, 0, 88, 3, 0.4, 0.05, TRIM, seg=6)


def ldn_st_pauls(bm):
    """세인트 폴 대성당 — 십자형 몸체(동서 Y), 원통 드럼 + 주랑, 돔(111 m 꼭대기), 서쪽(+Y) 쌍탑"""
    # 신랑(동서) · 익랑(남북)
    box(bm, 0, 0, 0, 36, 150, 30, MAIN)
    box(bm, 0, 0, 0, 82, 32, 30, MAIN)
    pyramid(bm, 0, 0, 30, 30, 146, 6, TRIM, top=0.3)
    pyramid(bm, 0, 0, 30, 78, 26, 6, TRIM, top=0.3)
    cyl(bm, 0, -74, 0, 28, 15, 15, MAIN, seg=24)                                 # 동쪽 애프스
    # 서쪽 정면 (+Y) 주랑과 쌍탑
    box(bm, 0, 76, 0, 40, 6, 26, STONE)
    for k in range(-3, 4):
        cyl(bm, k * 4.6, 80, 0, 22, 1.0, 1.0, STONE, seg=12)
    pyramid(bm, 0, 79, 26, 26, 6, 7, MAIN)
    for side in (-1, 1):
        x = side * 15
        box(bm, x, 74, 0, 10, 10, 44, MAIN)
        cyl(bm, x, 74, 44, 10, 4.2, 4.2, MAIN, seg=16)
        cyl(bm, x, 74, 54, 6, 4.2, 0.8, TRIM, seg=16)
        cyl(bm, x, 74, 60, 4, 0.5, 0.1, ACCENT, seg=8)
    # 드럼 · 주랑 · 돔 · 랜턴 · 십자가
    cyl(bm, 0, 0, 30, 10, 21, 21, MAIN, seg=40)
    for i in range(32):
        a = 2 * math.pi * i / 32
        cyl(bm, math.cos(a) * 20.5, math.sin(a) * 20.5, 40, 14, 0.8, 0.8, STONE, seg=8)
    cyl(bm, 0, 0, 40, 14, 17.5, 17.5, MAIN, seg=40)
    cyl(bm, 0, 0, 54, 2, 21.5, 21.5, STONE, seg=40)
    cyl(bm, 0, 0, 56, 9, 16.5, 16.5, MAIN, seg=40)                               # 위 드럼
    sphere(bm, (0, 0, 64), 17.0, TRIM, sub=4, squash=1.3)                         # 납 돔 (짙은 회색)
    cyl(bm, 0, 0, 84, 12, 3.4, 2.4, STONE, seg=16)                               # 랜턴
    cyl(bm, 0, 0, 96, 5, 2.4, 0.5, TRIM, seg=16)
    sphere(bm, (0, 0, 102), 1.4, ACCENT, sub=2)                                   # 금 구
    box(bm, 0, 0, 103, 0.6, 0.6, 8, ACCENT)
    box(bm, 0, 0, 108, 0.5, 3.4, 0.6, ACCENT)


def ldn_shard(bm):
    """더 샤드 (310 m) — 기울어진 유리 조각 8 장이 모인 피라미드, 꼭대기는 조각이 갈라져 열림"""
    H = 310.0
    # 몸체 코어 (조각 뒤)
    loft(bm, [(0, rounded_rect(27, 22, 3)), (250, rounded_rect(6, 5, 1.5))], GLASS)
    # 조각(샤드) — 면마다 2 장씩, 높이와 기울기를 다르게
    shards = [(0, 0.0, 300, -0.25), (0, 0.5, 285, 0.25), (1, 0.0, 306, -0.2), (1, 0.5, 290, 0.2),
              (2, 0.0, 295, -0.25), (2, 0.5, 310, 0.2), (3, 0.0, 288, -0.2), (3, 0.5, 302, 0.25)]
    for (face, part, top, sh) in shards:
        rot = face * math.pi / 2
        c, s = math.cos(rot), math.sin(rot)
        hw0 = (28 if face % 2 == 0 else 23)
        w0a, w0b = -hw0 + part * hw0 * 2 - (0.05 * hw0 if part else 0), -hw0 + (part + 0.5) * hw0 * 2 + (0.05 * hw0 if not part else 0)
        d0 = (23 if face % 2 == 0 else 28) + 0.8 + part * 1.2
        pts = []
        for (z, k) in ((0, 1.0), (top, 0.04)):
            for w in (w0a, w0b):
                x, y = d0 * k + 0.4, w * k + sh * k
                pts.append((x * c - y * s, x * s + y * c, z))
        v = [bm.verts.new(p) for p in pts]
        th = 0.6
        v2 = [bm.verts.new((p[0] - c * th, p[1] - s * th, p[2])) for p in pts]
        f = [bm.faces.new((v[0], v[1], v[3], v[2])), bm.faces.new((v2[2], v2[3], v2[1], v2[0]))]
        _mark(f, GLASS)
    # 꼭대기 열린 조각 틀 (흰 철골)
    for i in range(8):
        a = 2 * math.pi * i / 8
        cyl_between(bm, (math.cos(a) * 5, math.sin(a) * 4, 250), (math.cos(a) * 1.5, math.sin(a) * 1.2, H - 4), 0.35, STONE, seg=6)
    for z in (0, 40, 80):
        box(bm, 0, 0, z, 56 - z * 0.15, 46 - z * 0.12, 0.5, STONE)


def ldn_london_eye(bm):
    """런던 아이 — 지름 120 m 바퀴(로컬 XZ 평면, 축은 Y), 살 64 개, 캡슐 32 개, 한쪽 A자 지지대.
    원점 = 바퀴 가장 아래 (데이터 Altitude 높이에 놓임)."""
    R = 60.0
    cz = R
    seg = 64
    def rim_pt(a, r, y=0.0):
        return (math.cos(a) * r, y, cz + math.sin(a) * r)
    for i in range(seg):
        a0, a1 = 2 * math.pi * i / seg, 2 * math.pi * (i + 1) / seg
        for (r, y) in ((R, -1.2), (R, 1.2), (R - 3.5, 0.0)):
            cyl_between(bm, rim_pt(a0, r, y), rim_pt(a1, r, y), 0.35, STONE, seg=6)
        if i % 2 == 0:
            cyl_between(bm, rim_pt(a0, R, -1.2), rim_pt(a0, R - 3.5, 0), 0.15, STONE, seg=4)
            cyl_between(bm, rim_pt(a0, R, 1.2), rim_pt(a0, R - 3.5, 0), 0.15, STONE, seg=4)
    for i in range(32):
        a = 2 * math.pi * i / 32
        cyl_between(bm, (0, -3, cz), rim_pt(a, R - 3.5, 0), 0.12, STONE, seg=4)  # 살(케이블)
        cyl_between(bm, (0, 3, cz), rim_pt(a, R - 3.5, 0), 0.12, STONE, seg=4)
        cx, _, cz2 = rim_pt(a, R + 2.0)
        sphere(bm, (cx, 0, cz2), 2.4, GLASS, sub=2, squash=0.7)                   # 캡슐 (달걀형)
    m = Matrix.Translation((0, 0, cz)) @ Matrix.Rotation(math.pi / 2, 4, "X")
    res = bmesh.ops.create_cone(bm, cap_ends=True, segments=16, radius1=2.5, radius2=2.5, depth=10, matrix=m)
    _mark(_new_faces(bm, res["verts"]), TRIM)                                     # 허브
    # A 자 지지대 — 한쪽(+Y)에서 비스듬히
    for x in (-22, 22):
        cyl_between(bm, (x, 48, -15), (0, 5, cz), 1.4, STONE, seg=10)
    cyl_between(bm, (-22, 48, -15), (22, 48, -15), 1.0, STONE, seg=8)


def tower_bridge_tower(bm):
    """타워 브리지 주탑 (65 m) — 석재 피복 고딕 탑, 네 귀 작은 탑, 뾰족 지붕. X = 다리 방향, Y = 폭.
    위쪽 보행 통로는 코드가 두 탑 사이에 놓습니다."""
    box(bm, 0, 0, -12, 26, 34, 12, STONE)                                        # 교각
    box(bm, 0, 0, 0, 20, 28, 46, MAIN)
    box(bm, 0, 0, 0, 20.4, 12, 14, TRIM)                                         # 차도 아치 (어두운 개구부)
    for z in (14, 30, 46):
        box(bm, 0, 0, z, 21, 29, 1.0, STONE)
    for (x, y) in ((1, 1), (1, -1), (-1, 1), (-1, -1)):
        box(bm, x * 9, y * 13, 0, 4.5, 4.5, 52, MAIN)
        pyramid(bm, x * 9, y * 13, 52, 5, 5, 9, TRIM)
        cyl(bm, x * 9, y * 13, 61, 3, 0.2, 0.05, ACCENT, seg=6)
    for side in (1, -1):
        box(bm, side * 10.3, 0, 18, 0.3, 8, 10, GLASS)
        box(bm, 0, side * 14.3, 18, 8, 0.3, 10, GLASS)
    pyramid(bm, 0, 0, 46, 15, 20, 13, TRIM, top=0.15)
    cyl(bm, 0, 0, 59, 6, 0.4, 0.05, ACCENT, seg=6)


# ─────────────────────────────────────────────────────────────
# 뉴욕
# ─────────────────────────────────────────────────────────────

def ny_empire_state(bm):
    """엠파이어 스테이트 빌딩 (443 m) — 아르데코 셋백, 석회암 + 수직 창 띠, 왕관 + 첨탑"""
    tiers = [(0, 25, 60, 56), (25, 85, 50, 44), (85, 300, 42, 36), (300, 320, 34, 28), (320, 345, 26, 22), (345, 362, 20, 18), (362, 373, 14, 14)]
    for (z0, z1, sx, sy) in tiers:
        box(bm, 0, 0, z0, sx, sy, z1 - z0, MAIN)
        box(bm, 0, 0, z1 - 0.8, sx + 0.6, sy + 0.6, 0.8, STONE)
        if z1 - z0 > 20:
            n = max(3, int(sx / 4.2))
            for i in range(n):
                t = -sx / 2 + (i + 0.5) * sx / n
                box(bm, t, sy / 2 + 0.05, z0 + 2, sx / n * 0.42, 0.2, z1 - z0 - 4, GLASS)
                box(bm, t, -sy / 2 - 0.05, z0 + 2, sx / n * 0.42, 0.2, z1 - z0 - 4, GLASS)
            n = max(3, int(sy / 4.2))
            for i in range(n):
                t = -sy / 2 + (i + 0.5) * sy / n
                box(bm, sx / 2 + 0.05, t, z0 + 2, 0.2, sy / n * 0.42, z1 - z0 - 4, GLASS)
                box(bm, -sx / 2 - 0.05, t, z0 + 2, 0.2, sy / n * 0.42, z1 - z0 - 4, GLASS)
    # 왕관 (밤에 빛나는 상층부) + 첨탑
    box(bm, 0, 0, 373, 12, 12, 8, ACCENT)
    cyl(bm, 0, 0, 381, 12, 5.5, 3.0, STONE, seg=16)
    cyl(bm, 0, 0, 393, 6, 3.0, 1.2, STONE, seg=16)
    cyl(bm, 0, 0, 399, 44, 1.0, 0.25, TRIM, seg=8)


def ny_one_wtc(bm):
    """원 월드 트레이드 센터 (541 m) — 정사각 바닥이 꼭대기에서 45° 돈 정사각으로 바뀌는 8 개 삼각 유리면 + 첨탑"""
    s0 = 30.0
    box(bm, 0, 0, 0, 2 * s0, 2 * s0, 57, STONE)                                  # 포디엄
    # 아래 사각(모서리 ±s0) → 위 사각(45° 회전, 꼭짓점이 축 위). 8 개 삼각면.
    zb, zt = 57.0, 417.0
    st = 21.0 * math.sqrt(2)   # 위 사각의 꼭짓점 거리
    low = [(s0, s0), (-s0, s0), (-s0, -s0), (s0, -s0)]
    top = [(0, st), (-st, 0), (0, -st), (st, 0)]
    vl = [bm.verts.new((x, y, zb)) for (x, y) in low]
    vt = [bm.verts.new((x, y, zt)) for (x, y) in top]
    faces = []
    for i in range(4):
        faces.append(bm.faces.new((vl[i], vl[(i + 1) % 4], vt[i])))              # 아래 모서리-모서리 + 위 꼭짓점
        faces.append(bm.faces.new((vt[i], vl[(i + 1) % 4], vt[(i + 1) % 4])))    # 위 변 + 아래 꼭짓점
    faces.append(bm.faces.new(list(reversed(vl))))
    faces.append(bm.faces.new(vt))
    _mark(faces, GLASS)
    # 모서리 금속선
    for i in range(4):
        cyl_between(bm, (low[i][0], low[i][1], zb), (top[i][0], top[i][1], zt), 0.35, STONE, seg=6)
        cyl_between(bm, (low[(i + 1) % 4][0], low[(i + 1) % 4][1], zb), (top[i][0], top[i][1], zt), 0.35, STONE, seg=6)
    box(bm, 0, 0, zt, 2 * 21, 2 * 21, 4, STONE, rot=math.pi / 4)                # 파라펫
    prism(bm, ngon(9, 8), zt + 4, zt + 10, TRIM)
    cyl(bm, 0, 0, zt + 10, 541 - zt - 10, 1.3, 0.4, STONE, seg=8)              # 첨탑
    for z in (440, 470, 500):
        cyl(bm, 0, 0, z, 1.0, 4.0, 4.0, STONE, seg=12)
    cyl(bm, 0, 0, 538, 3, 0.6, 0.6, ACCENT, seg=8)


def ny_statue(bm):
    """자유의 여신상 (93 m) — 별 모양 요새, 화강암 받침대, 구리 녹색 여신(오른팔 횃불, 왼팔 서판)"""
    # 별 요새 (11 꼭짓점)
    star = []
    for i in range(22):
        a = 2 * math.pi * i / 22
        r = 38 if i % 2 == 0 else 26
        star.append((math.cos(a) * r, math.sin(a) * r))
    prism(bm, star, 0, 7, STONE)
    # 받침대
    box(bm, 0, 0, 7, 28, 28, 5, STONE)
    pyramid(bm, 0, 0, 12, 22, 22, 15, STONE, top=0.78)
    box(bm, 0, 0, 27, 18, 18, 15, STONE)
    pyramid(bm, 0, 0, 42, 18, 18, 5, STONE, top=0.7)
    # 여신 — 드레이프 치마(원뿔대), 몸통, 머리, 왕관 살 7 개
    z = 47.0
    loft(bm, [(z, ngon(6.5, 16, sx=1.0, sy=0.85)), (z + 16, ngon(4.8, 16, sx=1.0, sy=0.8)), (z + 26, ngon(3.6, 16, sx=1.0, sy=0.75)),
              (z + 31, ngon(2.0, 16))], MAIN)
    sphere(bm, (0.4, 0, z + 34), 2.6, MAIN, sub=2, squash=1.15)
    for i in range(7):
        a = math.radians(-70 + i * 140 / 6)
        cyl_between(bm, (0.4 + math.cos(a) * 2.2, math.sin(a) * 2.2, z + 35.5), (0.4 + math.cos(a) * 6.0, math.sin(a) * 6.0, z + 37.5), 0.35, MAIN, seg=4)
    # 오른팔 (−Y 쪽) 횃불 — 높이 들어 올림
    cyl_between(bm, (0, -2.8, z + 29), (-0.5, -4.2, z + 40), 1.0, MAIN, seg=8)
    cyl(bm, -0.5, -4.2, z + 40, 2.5, 0.6, 1.1, MAIN, seg=8)
    sphere(bm, (-0.5, -4.2, z + 43.5), 1.5, ACCENT, sub=2, squash=1.4)          # 금박 불꽃
    # 왼팔 서판
    cyl_between(bm, (0.5, 2.8, z + 28), (1.5, 3.6, z + 22), 0.8, MAIN, seg=8)
    box(bm, 2.0, 3.6, z + 19, 1.0, 3.6, 7, MAIN, rot=0.25)


def brooklyn_tower(bm):
    """브루클린 브리지 주탑 (84 m) — 석재 탑에 뾰족 고딕 아치 2 개. X = 다리 방향, Y = 폭(약 30 m)"""
    W, D = 42.0, 20.0
    box(bm, 0, 0, -14, D + 6, W + 6, 14, STONE)
    # 기둥 3 개 (가운데·양옆) + 아치 위 몸체
    for y in (-W / 2 + 4.5, 0.0, W / 2 - 4.5):
        box(bm, 0, y, 0, D, 9, 52, MAIN)
    box(bm, 0, 0, 52, D, W, 26, MAIN)
    # 뾰족 아치 머리 (두 개구부 위 삼각 채움)
    for yc in (-W / 4 + 0.5, W / 4 - 0.5):
        for side in (-1, 1):
            v = [bm.verts.new((side * D / 2, yc - 6.5, 40)), bm.verts.new((side * D / 2, yc + 6.5, 40)), bm.verts.new((side * D / 2, yc, 52))]
            f = bm.faces.new(v if side > 0 else list(reversed(v)))
            f.material_index = MAIN
        box(bm, 0, yc, 40, D - 0.4, 13, 0.6, MAIN)
    box(bm, 0, 0, 78, D + 1.5, W + 1.5, 2.5, STONE)                              # 처마 돌림
    box(bm, 0, 0, 80.5, D, W, 3.5, MAIN)
    for side in (-1, 1):
        for yc in (-W / 4 + 0.5, W / 4 - 0.5):
            box(bm, side * (D / 2 + 0.1), yc, 58, 0.2, 4, 14, TRIM)             # 위쪽 막힌 아치 장식


def gw_tower(bm):
    """조지 워싱턴 브리지 주탑 (184 m) — 노출 강철 격자 탑 (회색)"""
    W = 36.0
    for y in (-W / 2, W / 2):
        loft(bm, [(0, [(x, yy + y) for (x, yy) in rounded_rect(6, 4, 0.5, 1)]), (184, [(x, yy + y) for (x, yy) in rounded_rect(4.5, 3, 0.5, 1)])], MAIN)
    for z in (2, 46, 90, 134, 178):
        box(bm, 0, 0, z, 6, W, 4, MAIN)
    for (z0, z1) in ((6, 46), (50, 90), (94, 134), (138, 178)):
        cyl_between(bm, (0, -W / 2, z0), (0, W / 2, z1), 0.7, TRIM, seg=6)
        cyl_between(bm, (0, W / 2, z0), (0, -W / 2, z1), 0.7, TRIM, seg=6)


# ─────────────────────────────────────────────────────────────
# 상하이
# ─────────────────────────────────────────────────────────────

def sh_pearl(bm):
    """둥팡밍주 (468 m) — 지름 9 m 기둥 3 개, 경사 다리 3 개, 큰 구(지름 50 m @ 90 m, 45 m @ 262 m), 작은 구 5 개, 꼭대기 구, 안테나.
    구는 Accent(데이터의 구 색 — 분홍)."""
    for i in range(3):
        a = 2 * math.pi * i / 3 + math.pi / 2
        x, y = math.cos(a) * 7.5, math.sin(a) * 7.5
        cyl(bm, x, y, 0, 287, 4.5, 4.5, MAIN, seg=16)
        cyl_between(bm, (math.cos(a) * 42, math.sin(a) * 42, 0), (x * 1.3, y * 1.3, 95), 3.5, MAIN, seg=12)
    cyl(bm, 0, 0, 0, 350, 3.0, 3.0, MAIN, seg=12)
    sphere(bm, (0, 0, 90), 25, ACCENT, sub=4)
    for z in (113, 115.5):
        cyl(bm, 0, 0, z, 1.2, 27, 27, STONE, seg=40)                             # 구 사이 띠
    for (z, r) in ((135, 6), (160, 6), (185, 6), (210, 6), (235, 6)):
        for i in range(3):
            a = 2 * math.pi * i / 3 + math.pi / 6
            sphere(bm, (math.cos(a) * 9.5, math.sin(a) * 9.5, z), r * 0.75, ACCENT, sub=2)
    sphere(bm, (0, 0, 262), 22.5, ACCENT, sub=4)
    cyl(bm, 0, 0, 284, 50, 4.5, 3.5, MAIN, seg=16)
    sphere(bm, (0, 0, 350), 7.5, ACCENT, sub=3)
    cyl(bm, 0, 0, 357, 111, 2.2, 0.4, STONE, seg=10)
    for z in (380, 410, 440):
        cyl(bm, 0, 0, z, 1.5, 3.0, 3.0, STONE, seg=12)


def sh_tower(bm):
    """상하이 타워 (632 m) — 둥근 삼각 단면이 올라가며 120° 비틀리고 좁아짐, 한쪽 V 홈, 꼭대기 비스듬한 왕관"""
    rings = []
    N = 36
    for i in range(N + 1):
        t = i / N
        z = 580 * t
        r = 42 * (1 - t) + 23 * t - 4 * math.sin(math.pi * t)
        twist = math.radians(120) * t
        pts = []
        M_ = 30
        for k in range(M_):
            a = 2 * math.pi * k / M_ + twist
            rr = r * (1 + 0.1 * math.cos(3 * (a - twist)))       # 둥근 삼각
            # V 홈 (strake) — 한 꼭짓점에서 안쪽으로
            notch = max(0.0, 1 - abs(((a - twist + math.pi) % (2 * math.pi)) - math.pi) / 0.12)
            rr *= 1 - 0.12 * notch
            pts.append((math.cos(a) * rr, math.sin(a) * rr))
        rings.append((z, pts))
    loft(bm, rings, GLASS)
    # 층 띠 (구역마다 흰 띠)
    for zone in range(1, 9):
        t = zone * 65 / 580
        z, pts = rings[int(t * N)]
        prism(bm, [(x * 1.02, y * 1.02) for (x, y) in pts], z, z + 2.0, STONE)
    # 왕관 — 비스듬히 잘린 링
    z, pts = rings[-1]
    top = [(x, y, z + 52 * (0.5 + 0.5 * math.cos(math.atan2(y, x)))) for (x, y) in pts]
    vb = [bm.verts.new((x, y, z)) for (x, y) in pts]
    vt = [bm.verts.new(p) for p in top]
    for i in range(len(pts)):
        j = (i + 1) % len(pts)
        f = bm.faces.new((vb[i], vb[j], vt[j], vt[i]))
        f.material_index = STONE


def sh_swfc(bm):
    """상하이 세계금융센터 (492 m) — 정사각 바닥, 두 모서리가 깎여 꼭대기에서 칼날, 꼭대기 사다리꼴 구멍"""
    s = 29.0
    rings = []
    N = 24
    ztop = 470.0
    for i in range(N + 1):
        t = i / N
        z = ztop * t
        c = 2 * s * min(1.0, t ** 1.15) * 0.97          # 대각 모서리 깎임
        pts = [(s, -s), (s, s - c), (s - c, s), (-s, s), (-s, -s + c), (-s + c, -s)]
        rings.append((z, pts))
    loft(bm, rings, GLASS)
    # 사다리꼴 구멍 — 위 칼날의 양 끝 다리 + 윗보 (가운데는 비움)
    blade = rings[-1][1]
    zA = ztop
    for k in (0, 3):
        x, y = blade[k]
        box(bm, x * 0.82, y * 0.82, zA, 10, 10, 22, GLASS, rot=math.pi / 4)
    loft(bm, [(zA + 22, [(s * 0.95 + 2, -s * 0.95 + 2), (-s * 0.95 + 2, s * 0.95 + 2), (-s * 0.95 - 2, s * 0.95 - 2), (s * 0.95 - 2, -s * 0.95 - 2)]),
              (492, [(s * 0.95 + 2, -s * 0.95 + 2), (-s * 0.95 + 2, s * 0.95 + 2), (-s * 0.95 - 2, s * 0.95 - 2), (s * 0.95 - 2, -s * 0.95 - 2)])], STONE)
    # 수직 멀리언 느낌의 모서리선
    cyl_between(bm, (s, -s, 0), (s, -s, ztop), 0.5, STONE, seg=6)
    cyl_between(bm, (-s, s, 0), (-s, s, ztop), 0.5, STONE, seg=6)


def sh_jin_mao(bm):
    """진마오 타워 (421 m) — 탑(파고다) 같은 계단식 셋백 16 단, 모서리 깎인 정사각, 금속 장식 + 첨탑"""
    z = 0.0
    w = 54.0
    h = 50.0
    box(bm, 0, 0, 0, 64, 64, 10, STONE)
    for i in range(16):
        pts = [(w / 2, -w / 2 + w * 0.18), (w / 2, w / 2 - w * 0.18), (w / 2 - w * 0.18, w / 2), (-w / 2 + w * 0.18, w / 2),
               (-w / 2, w / 2 - w * 0.18), (-w / 2, -w / 2 + w * 0.18), (-w / 2 + w * 0.18, -w / 2), (w / 2 - w * 0.18, -w / 2)]
        prism(bm, pts, z, z + h, GLASS)
        prism(bm, [(x * 1.06, y * 1.06) for (x, y) in pts], z + h - 1.6, z + h, MAIN)     # 단마다 금속 처마
        for (x, y) in pts[::2]:
            cyl(bm, x * 1.01, y * 1.01, z, h, 0.6, 0.6, MAIN, seg=6)
        z += h
        h *= 0.86 if i < 12 else 0.8
        w *= 0.94 if i < 12 else 0.88
    loft(bm, [(z, ngon(w * 0.55, 8, math.pi / 8)), (z + 14, ngon(w * 0.35, 8, math.pi / 8))], MAIN)
    cyl(bm, 0, 0, z + 14, 421 - z - 14, 2.2, 0.3, MAIN, seg=8)


# ─────────────────────────────────────────────────────────────
# 서울
# ─────────────────────────────────────────────────────────────

def sel_namsan_tower(bm):
    """N 서울타워 (237 m, 남산 꼭대기) — 콘크리트 원통 기둥, 전망대(겹친 원반), 붉은·흰 안테나"""
    cyl(bm, 0, 0, 0, 8, 14, 12, STONE, seg=24)
    cyl(bm, 0, 0, 0, 118, 6.2, 4.6, MAIN, seg=24)
    for (z, h, r0, r1) in ((112, 4, 6, 11), (116, 6, 12, 12.5), (122, 4, 12.5, 12.5), (126, 3, 12, 9.5), (129, 2, 9.5, 8)):
        cyl(bm, 0, 0, z, h, r0, r1, MAIN, seg=32)
    cyl(bm, 0, 0, 117, 4.5, 12.6, 12.6, GLASS, seg=32)                           # 전망 유리 띠
    cyl(bm, 0, 0, 131, 30, 3.6, 3.0, MAIN, seg=16)
    seg_h = 76.0 / 6
    for i in range(6):
        cyl(bm, 0, 0, 161 + i * seg_h, seg_h, 2.0 - i * 0.22, 1.8 - i * 0.22, ACCENT if i % 2 == 0 else STONE, seg=12)


def sel_63(bm):
    """63 빌딩 (249 m) — 금빛 반사 유리, 뒤가 좁은 사다리꼴 평면, 꼭대기가 비스듬히 줄어듦"""
    def plan(k, d):
        return [(d / 2, -25 * k), (d / 2, 25 * k), (-d / 2, 15 * k), (-d / 2, -15 * k)]
    loft(bm, [(0, plan(1.0, 30)), (215, plan(1.0, 30)), (240, plan(0.82, 24))], GLASS)
    box(bm, -1, 0, 240, 18, 28, 6, TRIM)
    cyl(bm, 0, 0, 246, 3, 0.4, 0.4, TRIM, seg=6)
    # 수직 금색 멀리언
    for y in (-25, -12.5, 0, 12.5, 25):
        box(bm, 15.2, y, 0, 0.4, 0.5, 215, MAIN)


def sel_lotte(bm):
    """롯데월드타워 (555 m) — 둥근 모서리 정사각이 볼록한 곡선으로 가늘어짐, 정면 수직 이음선, 꼭대기 갈라진 왕관(투각)"""
    N = 30
    rings = []
    for i in range(N + 1):
        t = i / N
        z = 500 * t
        k = 1 - t ** 1.7 * 0.78                           # 볼록한 테이퍼
        hx = 36 * k
        rings.append((z, rounded_rect(hx, hx, hx * 0.45, 4)))
    loft(bm, rings, GLASS)
    # 이음선 (북서쪽 모서리를 따라 — 옛 도심을 향함)
    for i in range(N):
        z0, z1 = rings[i][0], rings[i + 1][0]
        k0, k1 = 1 - (i / N) ** 1.7 * 0.78, 1 - ((i + 1) / N) ** 1.7 * 0.78
        cyl_between(bm, (36 * k0 * 0.86, -36 * k0 * 0.86, z0), (36 * k1 * 0.86, -36 * k1 * 0.86, z1), 0.9, STONE, seg=6)
    # 왕관 — 위로 갈라지는 네 조각의 격자 틀
    k = 1 - 0.78
    hx = 36 * k
    for q in range(4):
        a = q * math.pi / 2 + math.pi / 4
        cx, cy = math.cos(a) * hx * 0.55, math.sin(a) * hx * 0.55
        for j in range(5):
            o = (j - 2) * 1.8
            px, py = -math.sin(a) * o, math.cos(a) * o
            cyl_between(bm, (cx + px, cy + py, 500), (cx * 0.5 + px * 0.6, cy * 0.5 + py * 0.6, 555), 0.4, STONE, seg=4)
        for zz in (515, 530, 545):
            t = (zz - 500) / 55
            ox, oy = cx * (1 - 0.5 * t), cy * (1 - 0.5 * t)
            cyl_between(bm, (ox - math.sin(a) * 4, oy + math.cos(a) * 4, zz), (ox + math.sin(a) * 4, oy - math.cos(a) * 4, zz), 0.35, STONE, seg=4)
    cyl(bm, 0, 0, 500, 1.5, hx * 0.9, hx * 0.9, ACCENT, seg=24)


def hanok_hall(bm, cx, cy, z0, sx, sy, h, roofs=1, rot=0.0):
    """한옥 전각 — 기단(석재), 붉은 기둥 열, 지붕(1·2 층, 처마 들림)"""
    box(bm, cx, cy, z0, sx + 4, sy + 4, 1.5, STONE, rot)
    z = z0 + 1.5
    for r in range(roofs):
        k = 1.0 - r * 0.25
        box(bm, cx, cy, z, sx * k - 2, sy * k - 2, h * 0.55, MAIN, rot)        # 붉은 기둥·창호 (데이터 색)
        hip_roof(bm, cx, cy, z + h * 0.55, sx * k + 4, sy * k + 4, h * 0.45, TRIM, upturn=0.9, rot=rot)
        z += h * 0.55 + h * 0.2


def sel_gyeongbokgung(bm):
    """경복궁 — 궁궐 담(500 m), 남쪽(−X) 광화문(석축 3 홍예 + 2 층 지붕), 흥례문, 근정전(2 단 월대 + 2 층 지붕), 경회루(연못)"""
    S = 500.0
    # 담장 (흰 회벽 + 검은 기와 지붕)
    for (cx, cy, sx, sy) in ((0, S / 2, S, 1.2), (0, -S / 2, S, 1.2), (S / 2, 0, 1.2, S), (-S / 2, 0, 1.2, S)):
        box(bm, cx, cy, 0, sx, sy, 4.2, STONE)
        box(bm, cx, cy, 4.2, sx + (1.5 if sx < 5 else 0), sy + (1.5 if sy < 5 else 0), 0.8, TRIM)
    # 광화문 (남쪽 담 가운데, −X)
    gx = -S / 2
    box(bm, gx, 0, 0, 16, 46, 9, STONE)
    for y in (-10, 0, 10):
        box(bm, gx, y, 0, 16.4, 5.5, 5.5, TRIM)                                  # 홍예(어두운 개구부)
    hanok_hall(bm, gx, 0, 9, 12, 36, 10, roofs=2)
    # 흥례문 · 근정문
    hanok_hall(bm, gx + 70, 0, 0, 12, 34, 11, roofs=1)
    hanok_hall(bm, gx + 120, 0, 0, 10, 30, 10, roofs=1)
    # 행각(회랑)으로 둘러싼 근정전 마당
    for (cx, cy, sx, sy) in ((gx + 205, 52, 160, 7), (gx + 205, -52, 160, 7), (gx + 285, 0, 7, 110)):
        box(bm, cx, cy, 0, sx, sy, 4.5, MAIN)
        hip_roof(bm, cx, cy, 4.5, sx + 2, sy + 3, 3.0, TRIM, upturn=0.3)
    box(bm, gx + 205, 0, 0, 150, 97, 0.3, STONE)                                 # 박석 마당
    box(bm, gx + 215, 0, 0, 50, 62, 1.8, STONE)                                  # 월대 2 단
    box(bm, gx + 215, 0, 1.8, 40, 52, 1.8, STONE)
    hanok_hall(bm, gx + 215, 0, 3.6, 22, 32, 20, roofs=2)                        # 근정전
    # 사정전 · 강녕전 · 교태전
    for (dx, sx, sy, h) in ((300, 14, 26, 11), (345, 14, 34, 10), (385, 14, 30, 10)):
        hanok_hall(bm, gx + dx, 0, 0, sx, sy, h, roofs=1)
    # 경회루 (서쪽 = +Y, 연못 위 누각) — 연못은 Glass(물빛)
    px, py = gx + 280, 150
    box(bm, px, py, 0, 120, 110, 0.4, GLASS)
    box(bm, px, py, 0, 40, 30, 1.5, STONE)
    for i in range(6):
        for j in range(4):
            cyl(bm, px - 15 + i * 6, py - 10.5 + j * 7, 1.5, 6, 0.6, 0.6, STONE, seg=8)
    hanok_hall(bm, px, py, 7.5, 34, 26, 9, roofs=1)
    # 동·서 전각들
    for (dx, dy) in ((120, -150), (200, -160), (330, -160), (380, 100), (420, -130)):
        hanok_hall(bm, gx + dx, dy, 0, 12, 22, 8, roofs=1, rot=math.pi / 2)


# ─────────────────────────────────────────────────────────────
# 케냐 — 대지구대 단층애 (헬스게이트의 평평한 꼭대기 + 수직 암벽 + 초록 너덜 사면)
# ─────────────────────────────────────────────────────────────

def escarpment(bm):
    """길이 100 m 반복 조각. X = 벽 방향, +Y = 절벽 면(골짜기 쪽 — 언리얼에서는 −Y), 높이 100 m 기준.
    위는 평평한 대지(초원), 앞은 거의 수직 암벽(주상절리 줄), 아래는 풀 덮인 너덜 사면, 뒤는 완만한 비탈."""
    import random
    rnd = random.Random(7)
    L, NX = 100.0, 25
    # 단면 (Y, Z) — 뒤(−Y) 완만 → 평평한 꼭대기 → 암벽 → 너덜 사면 → 바닥
    prof = [(-160, 0), (-90, 55), (-40, 92), (0, 100), (8, 99), (14, 70), (18, 42), (34, 26), (60, 10), (85, 0)]
    mats = [MAIN, MAIN, MAIN, MAIN, ACCENT, ACCENT, MAIN, MAIN, MAIN]   # 암벽 면(Accent = 붉은 바위)
    cols = []
    for i in range(NX + 1):
        x = -L / 2 + L * i / NX
        jitter = []
        for (y, z) in prof:
            dy = rnd.uniform(-2.5, 2.5) if 0 <= y <= 20 else rnd.uniform(-6, 6)
            dz = rnd.uniform(-2, 2) if z > 90 else rnd.uniform(-3, 3)
            if i in (0, NX):
                dy = dz = 0.0                         # 이음매는 정확히 (조각끼리 맞물림)
            jitter.append((x, y + dy, max(0.0, z + dz) if z > 0 else 0.0))
        cols.append([bm.verts.new(p) for p in jitter])
    for i in range(NX):
        for k in range(len(prof) - 1):
            f = bm.faces.new((cols[i][k], cols[i][k + 1], cols[i + 1][k + 1], cols[i + 1][k]))
            f.material_index = mats[k]
    # 암벽의 주상절리 — 세로 홈 기둥
    for i in range(NX * 2):
        x = -L / 2 + (i + 0.5) * L / (NX * 2)
        h = rnd.uniform(20, 48)
        box(bm, x, 15 + rnd.uniform(-1, 1.5), 99 - h - rnd.uniform(0, 8), rnd.uniform(1.2, 2.4), rnd.uniform(2, 4), h, ACCENT)


# ─────────────────────────────────────────────────────────────
# 내보내기
# ─────────────────────────────────────────────────────────────

# (데이터 ID, 함수) — 다리 주탑은 <다리 ID>_Tower, 절벽 조각은 KE_Escarpment
VARIANTS = [
    ("LDN_BIG_BEN", ldn_big_ben), ("LDN_PARLIAMENT", ldn_parliament), ("LDN_ST_PAULS", ldn_st_pauls),
    ("LDN_SHARD", ldn_shard), ("LDN_LONDON_EYE", ldn_london_eye), ("LDN_TOWER_BRIDGE_Tower", tower_bridge_tower),
    ("NY_EMPIRE_STATE", ny_empire_state), ("NY_ONE_WTC", ny_one_wtc), ("NY_STATUE", ny_statue),
    ("NY_BROOKLYN_BRIDGE_Tower", brooklyn_tower), ("NY_GW_BRIDGE_Tower", gw_tower),
    ("SH_PEARL_SHAFT", sh_pearl), ("SH_TOWER", sh_tower), ("SH_SWFC", sh_swfc), ("SH_JIN_MAO", sh_jin_mao),
    ("SEL_NAMSAN_TOWER", sel_namsan_tower), ("SEL_63_BUILDING", sel_63), ("SEL_LOTTE_TOWER", sel_lotte),
    ("SEL_GYEONGBOKGUNG", sel_gyeongbokgung),
    ("KE_Escarpment", escarpment),
]

_MATS = {}
_PREVIEW = {"Main": (0.78, 0.7, 0.55, 1), "Glass": (0.35, 0.45, 0.55, 1), "Trim": (0.2, 0.21, 0.23, 1),
            "Accent": (0.95, 0.5, 0.35, 1), "Stone": (0.85, 0.83, 0.78, 1)}


def material(slot):
    if slot not in _MATS:
        m = bpy.data.materials.new(slot)
        m.diffuse_color = _PREVIEW[slot]
        _MATS[slot] = m
    return _MATS[slot]


def to_object(name, bm):
    bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=0.001)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    uv = bm.loops.layers.uv.new("UVMap")
    for f in bm.faces:
        n = f.normal
        for l in f.loops:
            co = l.vert.co
            l[uv].uv = (co.x * 0.1, co.z * 0.1) if abs(n.y) > abs(n.x) else (co.y * 0.1, co.z * 0.1)
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me)
    bm.free()
    obj = bpy.data.objects.new(name, me)
    for s in SLOTS:
        obj.data.materials.append(material(s))
    bpy.context.scene.collection.objects.link(obj)
    return obj


def preview(objs, path):
    x = 0.0
    for o in objs:
        s = 120.0 / max(o.dimensions.z, 1.0) if o.dimensions.z > 120 else 1.0
        o.scale = (s, s, s)
        bpy.context.view_layer.update()
        o.location.x = x + o.dimensions.x / 2
        x += o.dimensions.x + 20
    scene = bpy.context.scene
    cam = bpy.data.objects.new("Cam", bpy.data.cameras.new("Cam"))
    scene.collection.objects.link(cam)
    cam.data.type = "ORTHO"
    cam.data.ortho_scale = x * 1.02
    cam.location = (x / 2, -x, 60 + x * 0.06)
    cam.rotation_euler = (math.radians(86.5), 0, 0)
    cam.data.clip_end = x * 4
    scene.camera = cam
    world = bpy.data.worlds.new("W")
    world.color = (0.55, 0.62, 0.72)
    scene.world = world
    scene.render.engine = "BLENDER_WORKBENCH"
    scene.display.shading.color_type = "MATERIAL"
    scene.display.shading.show_shadows = True
    scene.render.resolution_x, scene.render.resolution_y = 2400, 500
    scene.render.filepath = path
    bpy.ops.render.render(write_still=True)


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    out = argv[0] if argv else os.path.join(os.path.dirname(__file__), "..", "..", "SourceArt", "Landmarks")
    only = argv[1].split(",") if len(argv) > 1 else None
    os.makedirs(out, exist_ok=True)
    for o in list(bpy.data.objects):
        bpy.data.objects.remove(o, do_unlink=True)
    objs = []
    for name, fn in VARIANTS:
        if only and name not in only:
            continue
        bm = bmesh.new()
        fn(bm)
        o = to_object("SM_FPG_LM_" + name, bm)
        bpy.ops.object.select_all(action="DESELECT")
        o.select_set(True)
        bpy.context.view_layer.objects.active = o
        bpy.ops.export_scene.fbx(filepath=os.path.join(out, o.name + ".fbx"), use_selection=True, apply_unit_scale=True,
                                 apply_scale_options="FBX_SCALE_UNITS", axis_forward="-Y", axis_up="Z",
                                 mesh_smooth_type="FACE", add_leaf_bones=False, bake_space_transform=True)
        print("FPG landmark:", o.name, "tris", sum(len(p.vertices) - 2 for p in o.data.polygons),
              "size", tuple(round(v, 1) for v in o.dimensions))
        objs.append(o)
    preview(objs, os.path.join(out, "_preview.png"))
    print("FPG landmarks: all done")


main()
