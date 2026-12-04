"""
FPG 랜드마크 모델 생성기 (Blender 5.x, 2026-12-03, docs/14 D-26).

실행:  Tools/blender/make_buildings.ps1 이 건물·나무와 함께 부릅니다 (blender -b -P 이 파일 -- <출력폴더>)
출력:  SourceArt/Landmarks/SM_FPG_LM_<데이터ID>.fbx + _preview.png

실제 사진(위키미디어 공용 자료)을 보고 실루엣과 비례를 맞춘 형태입니다. 세부 장식은 비행 게임 거리(수백 m)에서
읽히는 수준까지만. 치수는 실제 미터 (DT_MapLayout 의 Height 와 같은 값) — 언리얼에서 데이터 높이에 맞춰 배율을 정합니다.

좌표: 원점 = 바닥 가운데, +Z 위, +X = 북쪽(맵 위쪽), +Y = **서쪽**. 언리얼로 가져오면 Y 가 뒤집혀(오른손→왼손 좌표)
      언리얼 +Y = 동쪽이 됩니다 (2026-12-03 가져오기 바운드로 확인). 맵 블록아웃 액터가 모델 원점 기준으로 놓습니다.
재질 슬롯 (이름으로 찾음): Main(데이터 색) · Glass(유리) · Trim(짙은 금속·지붕) · Accent(데이터 색 + 야간 발광) · Stone(밝은 석재)
          · Gold(금박) · Red(단청 붉은색) · White(흰 칠·회벽) · Lead(납·철 지붕 회색) · Dark(개구부 그늘) · Green(단청 초록) — 2026-12-04

⚠️ 실존 건물의 외형은 나라·건물에 따라 상표·디자인권 대상일 수 있습니다 (예: 엠파이어 스테이트 빌딩).
    출시 전 외부 확인 사항 — docs/14 D-26 참고. 이 파일은 형태만 만들고 판단하지 않습니다.
"""
import math
import os
import sys

import bmesh
import bpy
from mathutils import Matrix, Vector

SLOTS = ["Main", "Glass", "Trim", "Accent", "Stone", "Gold", "Red", "White", "Lead", "Dark", "Green"]
MAIN, GLASS, TRIM, ACCENT, STONE, GOLD, RED, WHITE, LEAD, DARK, GREEN = range(11)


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


def face_xy(rot, d, u, cx=0.0, cy=0.0):
    """중심 (cx, cy) 에서 법선 rot 방향으로 d, 접선으로 u 만큼 간 점"""
    c, s = math.cos(rot), math.sin(rot)
    return (cx + d * c - u * s, cy + d * s + u * c)


def panel(bm, pts, rot, d, mat, depth=0.4, cx=0.0, cy=0.0):
    """벽면(법선 rot, 중심에서 d) 위에 붙인 납작한 판. pts = [(u, z), ...] 볼록 다각형 — 창·문·박공·아치"""
    c, s = math.cos(rot), math.sin(rot)

    def P(dd, u, z):
        return (cx + dd * c - u * s, cy + dd * s + u * c, z)
    fr = [bm.verts.new(P(d + depth, u, z)) for (u, z) in pts]
    bk = [bm.verts.new(P(d - 0.02, u, z)) for (u, z) in pts]
    faces = [bm.faces.new(fr), bm.faces.new(list(reversed(bk)))]
    n = len(pts)
    for i in range(n):
        j = (i + 1) % n
        faces.append(bm.faces.new((bk[i], bk[j], fr[j], fr[i])))
    _mark(faces, mat)


def arch(w, h, z0=0.0, u0=0.0, kind="pointed", n=5):
    """아치 개구부 외곽 (u, z) — 폭 w, 높이 h. pointed 고딕 뾰족 · round 반원 · flat 사각"""
    hw = w / 2
    if kind == "flat":
        return [(u0 - hw, z0), (u0 + hw, z0), (u0 + hw, z0 + h), (u0 - hw, z0 + h)]
    if kind == "round":
        rise = min(hw, h * 0.6)
        zs = z0 + h - rise
        right = [(u0 + hw * math.cos(math.pi / 2 * i / n), zs + rise * math.sin(math.pi / 2 * i / n)) for i in range(n + 1)]
    else:
        R = w * 0.9                                     # 뾰족 아치 — 두 원호가 꼭대기에서 만남
        amax = math.acos(1 - hw / R)
        rise = min(R * math.sin(amax), h * 0.6)
        f = rise / (R * math.sin(amax))
        zs = z0 + h - rise
        right = [(u0 + hw - R + R * math.cos(amax * i / n), zs + R * math.sin(amax * i / n) * f) for i in range(n + 1)]
    right[-1] = (u0, right[-1][1])
    return [(u0 - hw, z0), (u0 + hw, z0)] + right + [(2 * u0 - u, z) for (u, z) in reversed(right[:-1])]


def gable_roof(bm, cx, cy, z0, sx, sy, h, mat, rot=0.0):
    """맞배 지붕 — 용마루가 로컬 X(rot 방향), 폭 sy"""
    c, s = math.cos(rot), math.sin(rot)

    def P(x, y, z):
        return (cx + x * c - y * s, cy + x * s + y * c, z)
    hx, hy = sx / 2, sy / 2
    v = [bm.verts.new(P(-hx, -hy, z0)), bm.verts.new(P(hx, -hy, z0)), bm.verts.new(P(hx, hy, z0)), bm.verts.new(P(-hx, hy, z0)),
         bm.verts.new(P(-hx, 0, z0 + h)), bm.verts.new(P(hx, 0, z0 + h))]
    faces = [bm.faces.new((v[0], v[1], v[5], v[4])), bm.faces.new((v[2], v[3], v[4], v[5])),
             bm.faces.new((v[1], v[2], v[5])), bm.faces.new((v[3], v[0], v[4])), bm.faces.new((v[3], v[2], v[1], v[0]))]
    _mark(faces, mat)


def oct_turret(bm, x, y, z0, r, h, cap_h, mat=MAIN, cap=TRIM, tip=GOLD):
    """팔각 작은 탑 + 뾰족 지붕 + 금 꼭지 (고딕 모서리 탑)"""
    prism(bm, [(x + px, y + py) for (px, py) in ngon(r, 8, math.pi / 8)], z0, z0 + h, mat)
    loft(bm, [(z0 + h, [(x + px, y + py) for (px, py) in ngon(r * 1.12, 8, math.pi / 8)]),
              (z0 + h + cap_h, [(x + px, y + py) for (px, py) in ngon(r * 0.06, 8, math.pi / 8)])], cap)
    cyl(bm, x, y, z0 + h + cap_h, cap_h * 0.18, 0.12, 0.02, tip, seg=6)


def rail_ring(bm, cz, r, z, h, mat, posts=48):
    """원형 난간 — 띠 + 기둥"""
    cyl(bm, 0, 0, z + h - 0.3, 0.3, r, r, mat, seg=48)
    for i in range(posts):
        a = 2 * math.pi * i / posts
        box(bm, math.cos(a) * r, math.sin(a) * r, z, 0.35, 0.35, h, mat, a)


def rail_line(bm, a, b, z, h, mat, step=2.0):
    """직선 난간 — 윗대 + 기둥"""
    ax, ay = a
    bx, by = b
    L = math.hypot(bx - ax, by - ay)
    rot = math.atan2(by - ay, bx - ax)
    box(bm, (ax + bx) / 2, (ay + by) / 2, z + h - 0.25, L, 0.35, 0.25, mat, rot)
    n = max(1, int(L / step))
    for i in range(n + 1):
        t = i / n
        box(bm, ax + (bx - ax) * t, ay + (by - ay) * t, z, 0.3, 0.3, h, mat, rot)


# ─────────────────────────────────────────────────────────────
# 런던
# ─────────────────────────────────────────────────────────────

def ldn_big_ben(bm):
    """엘리자베스 타워 (96 m) — 실제 사진 기준: 꿀색 석회암 탑신(촘촘한 고딕 수직 패널), 금박 사각 틀 속 흰 시계면 4 개,
    시계 위 박공, 뾰족 아치 종루, 주철 첨탑(금 리브·도머), 에어턴 등, 금 꼭지"""
    W = 12.0
    box(bm, 0, 0, 0, 13.6, 13.6, 3, STONE)
    box(bm, 0, 0, 3, W, W, 52, MAIN)
    for side in range(4):
        rot = side * math.pi / 2
        x, y = face_xy(rot, W / 2, W / 2)
        box(bm, x, y, 3, 1.4, 1.4, 53, MAIN, rot)                                    # 모서리 버트레스
        for k in range(-3, 4):                                                       # 수직 리브
            x, y = face_xy(rot, W / 2 + 0.15, k * 1.55)
            box(bm, x, y, 3, 0.3, 0.32, 52, MAIN, rot)
        for i in range(15):                                                          # 가로 트레이서리 띠
            x, y = face_xy(rot, W / 2 + 0.08, 0)
            box(bm, x, y, 6 + i * 3.25, 0.16, W - 0.6, 0.3, STONE, rot)
        for z in (14.0, 27.0, 40.0):                                                 # 작은 창
            for u in (-2.3, 2.3):
                panel(bm, arch(0.9, 2.8, z, u), rot, W / 2, DARK, depth=0.05)
    box(bm, 0, 0, 55, 13.2, 13.2, 1.2, STONE)
    # 시계 단 — 금박 사각 틀 + 검은 테 + 흰 문자판 + 바늘
    box(bm, 0, 0, 56.2, 13.8, 13.8, 14.8, MAIN)
    for side in range(4):
        rot = side * math.pi / 2
        c, s = math.cos(rot), math.sin(rot)
        panel(bm, arch(9.6, 9.6, 58.8, 0, "flat"), rot, 6.9, GOLD, depth=0.25)
        for (r, d, mat) in ((3.75, 7.15, DARK), (3.45, 7.25, WHITE)):
            m = Matrix.Translation((d * c, d * s, 63.6)) @ Matrix.Rotation(rot, 4, "Z") @ Matrix.Rotation(math.pi / 2, 4, "Y")
            res = bmesh.ops.create_cone(bm, cap_ends=True, segments=32, radius1=r, radius2=r, depth=0.3, matrix=m)
            _mark(_new_faces(bm, res["verts"]), mat)
        x, y = face_xy(rot, 7.45, 0.6)
        box(bm, x, y, 63.4, 0.1, 1.6, 0.35, DARK, rot)                               # 시침
        x, y = face_xy(rot, 7.5, 0)
        box(bm, x, y, 63.6, 0.1, 0.3, 2.9, DARK, rot)                                # 분침
        panel(bm, [(-6.6, 71.0), (6.6, 71.0), (0, 76.2)], rot, 6.3, MAIN, depth=0.7)  # 시계 위 박공
        panel(bm, [(-5.6, 71.3), (5.6, 71.3), (0, 75.6)], rot, 7.0, GOLD, depth=0.1)
    for (x, y) in ((1, 1), (1, -1), (-1, 1), (-1, -1)):
        oct_turret(bm, x * 6.6, y * 6.6, 56.2, 0.8, 17.5, 3.5, MAIN, TRIM, GOLD)
    # 종루 — 면마다 뾰족 아치 3 개
    box(bm, 0, 0, 71, 11.8, 11.8, 8.4, MAIN)
    for side in range(4):
        rot = side * math.pi / 2
        for u in (-3.6, 0, 3.6):
            panel(bm, arch(2.7, 6.6, 71.6, u), rot, 5.9, DARK, depth=0.08)
            panel(bm, arch(3.2, 7.1, 71.4, u), rot, 5.9, GOLD, depth=0.04)
    box(bm, 0, 0, 79.4, 12.8, 12.8, 0.6, GOLD)
    box(bm, 0, 0, 80.0, 12.2, 12.2, 1.2, MAIN)
    # 첨탑 — 가파른 주철 사각뿔(대), 금 모서리 리브, 도머 박공
    z0, z1, hw0, k = 81.2, 91.4, 5.7, 0.22
    pyramid(bm, 0, 0, z0, hw0 * 2, hw0 * 2, z1 - z0, TRIM, top=k)
    for (x, y) in ((1, 1), (1, -1), (-1, 1), (-1, -1)):
        cyl_between(bm, (x * hw0, y * hw0, z0), (x * hw0 * k, y * hw0 * k, z1), 0.16, GOLD, seg=6)
        oct_turret(bm, x * 5.5, y * 5.5, z0, 0.55, 3.5, 4.0, TRIM, TRIM, GOLD)
    for side in range(4):
        rot = side * math.pi / 2
        for (z, us) in ((83.0, (-2.6, 0.0, 2.6)), (87.0, (0.0,))):
            hw = hw0 * (1 - (1 - k) * (z - z0) / (z1 - z0))
            for u in us:
                x, y = face_xy(rot, hw - 0.5, u)
                box(bm, x, y, z, 1.4, 1.3, 1.8, TRIM, rot)
                panel(bm, [(u - 0.75, z + 1.8), (u + 0.75, z + 1.8), (u, z + 3.0)], rot, hw + 0.1, GOLD, depth=0.15)
    prism(bm, ngon(1.5, 8, math.pi / 8), z1, z1 + 1.9, ACCENT)                     # 에어턴 등 (밤에 빛남)
    cyl(bm, 0, 0, z1 + 1.9, 0.4, 1.7, 1.7, GOLD, seg=8)
    pyramid(bm, 0, 0, z1 + 2.3, 1.8, 1.8, 1.8, TRIM)
    cyl(bm, 0, 0, z1 + 4.1, 0.5, 0.15, 0.04, GOLD, seg=6)


def ldn_parliament(bm):
    """웨스트민스터 궁 — 강(동쪽 = Blender −Y) 쪽 긴 고딕 정면: 버트레스·첨탑 열, 2 층 뾰족 아치 창, 파빌리온,
    가파른 회청 철 지붕, 남쪽(−X) 빅토리아 타워(98 m, 팔각 모서리 탑·큰 아치 문), 가운데 팔각 첨탑(91 m)"""
    L, D, H = 250.0, 56.0, 22.0
    box(bm, 0, -D / 2 - 6, 0, L + 10, 12, 2.5, STONE)                              # 강변 테라스
    box(bm, 0, 0, 0, L, D, H, MAIN)
    box(bm, 0, 0, H, L + 0.6, D + 0.6, 1.5, MAIN)                                  # 흉벽
    gable_roof(bm, 0, 0, H + 1.5, L - 4, D - 6, 9, LEAD)
    for i in range(14):                                                            # 지붕 위 작은 환기 첨탑
        x = -L / 2 + 18 + i * (L - 36) / 13
        oct_turret(bm, x, 0, H + 8, 0.9, 3.5, 3.5, LEAD, LEAD, GOLD)
    for rot, d in ((-math.pi / 2, D / 2), (math.pi / 2, D / 2)):
        n = 34
        for i in range(n + 1):
            u = -L / 2 + i * L / n
            x, y = face_xy(rot, d + 0.5, u)
            box(bm, x, y, 0, 1.0, 1.2, H + 1.5, MAIN, rot)                           # 버트레스
            pinnacle(bm, x, y, H + 1.5, 0.9, 6, MAIN, TRIM)
            if i < n:
                uc = u + L / n / 2
                panel(bm, arch(3.2, 7.0, 3.5, uc), rot, d, GLASS, depth=0.1)
                panel(bm, arch(3.2, 6.0, 12.8, uc), rot, d, GLASS, depth=0.1)
        for z in (11.4, 19.8):
            x, y = face_xy(rot, d + 0.15, 0)
            box(bm, x, y, z, 0.3, L, 0.4, STONE, rot)
    # 파빌리온
    for x in (-L / 2 + 30, -50, 50, L / 2 - 9):
        box(bm, x, 0, 0, 18, D + 4, 28, MAIN)
        pyramid(bm, x, 0, 28, 17, D + 2, 9, LEAD, top=0.35)
        for (dx, dy) in ((1, 1), (1, -1), (-1, 1), (-1, -1)):
            oct_turret(bm, x + dx * 8.6, dy * (D / 2 + 1.6), 0, 1.3, 31, 5, MAIN, LEAD, GOLD)
        for rot in (-math.pi / 2, math.pi / 2):
            for z in (4, 13, 21):
                panel(bm, arch(4.5, 6.5, z, -x if rot > 0 else x), rot, D / 2 + 2, GLASS, depth=0.1)
    # 빅토리아 타워 (남쪽 끝)
    vx, V = -L / 2 + 13, 23.0
    box(bm, vx, 0, 0, V, V, 84, MAIN)
    for side in range(4):
        rot = side * math.pi / 2
        for z in (32, 58, 78):
            x, y = face_xy(rot, V / 2 + 0.1, 0, vx)
            box(bm, x, y, z, 0.3, V, 0.8, STONE, rot)
        for u in (-4.5, 0, 4.5):
            panel(bm, arch(2.6, 17, 36, u), rot, V / 2, GLASS, depth=0.08, cx=vx)
            panel(bm, arch(2.6, 14, 61, u), rot, V / 2, GLASS, depth=0.08, cx=vx)
        for k in range(-4, 5):                                                     # 블라인드 트레이서리 리브
            x, y = face_xy(rot, V / 2 + 0.12, k * 2.4, vx)
            box(bm, x, y, 18, 0.25, 0.3, 66, MAIN, rot)
    for rot in (math.pi, math.pi / 2):                                             # 왕의 출입 아치
        panel(bm, arch(11, 17, 0, 0), rot, V / 2, DARK, depth=0.05, cx=vx)
        panel(bm, arch(12.6, 18.4, 0, 0), rot, V / 2, STONE, depth=0.02, cx=vx)
    for (dx, dy) in ((1, 1), (1, -1), (-1, 1), (-1, -1)):
        oct_turret(bm, vx + dx * 10.4, dy * 10.4, 0, 2.3, 90, 6, MAIN, LEAD, GOLD)
    for i in range(8):                                                             # 흉벽 첨탑
        a = 2 * math.pi * i / 8
        pinnacle(bm, vx + math.cos(a) * 9, math.sin(a) * 9, 84, 0.9, 6, MAIN, GOLD)
    pyramid(bm, vx, 0, 84, 19, 19, 4, LEAD, top=0.4)
    cyl(bm, vx, 0, 88, 10, 0.3, 0.2, TRIM, seg=6)                                  # 깃대
    box(bm, vx, 1.6, 95.0, 0.1, 3.0, 2.0, RED)                                    # 깃발
    # 중앙 로비 팔각 첨탑
    prism(bm, ngon(9.5, 8, math.pi / 8), 0, 56, MAIN)
    for i in range(8):
        panel(bm, arch(3.6, 11, 40, 0), 2 * math.pi * i / 8, 9.5 * math.cos(math.pi / 8), GLASS, depth=0.1)
    for (px, py) in ngon(9.6, 8, math.pi / 8):
        pinnacle(bm, px, py, 56, 1.0, 7, MAIN, GOLD)
    loft(bm, [(56, ngon(8.6, 8, math.pi / 8)), (89, ngon(0.9, 8, math.pi / 8))], MAIN)
    for z in (64, 72, 80):                                                         # 크로켓 띠
        r = 8.6 - (8.6 - 0.9) * (z - 56) / 33
        prism(bm, ngon(r + 0.25, 8, math.pi / 8), z, z + 0.6, STONE)
    cyl(bm, 0, 0, 89, 2.5, 0.35, 0.05, GOLD, seg=6)


def ldn_st_pauls(bm):
    """세인트 폴 대성당 — 포틀랜드 석재(밝은 회백). 2 층 오더 벽 + 난간으로 지붕을 가림, 서쪽(+Y) 2 단 주랑 + 삼각 페디먼트,
    바로크 쌍탑(원형 주랑 단·오목 큐폴라·금 솔방울), 드럼 주랑 32 개 + 석조 갤러리 + 위 드럼 + 납 돔(갈비) + 랜턴 + 금 구·십자가(111 m)"""
    nw, nl, H1, H2 = 38.0, 150.0, 16.0, 30.0
    for (sx, sy) in ((nw, nl), (84, 34)):
        box(bm, 0, 0, 0, sx, sy, H2, STONE)
        box(bm, 0, 0, H1 - 1.0, sx + 0.8, sy + 0.8, 1.2, MAIN)                     # 1 층 엔타블러처
        box(bm, 0, 0, H2 - 1.6, sx + 0.8, sy + 0.8, 1.6, MAIN)                     # 2 층 코니스
        box(bm, 0, 0, H2, sx, sy, 1.8, STONE)                                        # 난간
    gable_roof(bm, 0, 0, H2, nl - 6, nw - 8, 5, LEAD, rot=math.pi / 2)
    gable_roof(bm, 0, 0, H2, 78, 28, 5, LEAD)
    # 벽 — 둥근 아치 창 2 단 + 벽기둥
    for rot in (0.0, math.pi):
        for i in range(-7, 8):
            u = i * 9.5
            if abs(u) < 20:
                continue
            for (z, h) in ((3.5, 8.5), (18.5, 7.5)):
                panel(bm, arch(3.0, h, z, u, "round"), rot, nw / 2, DARK, depth=0.05)
            x, y = face_xy(rot, nw / 2 + 0.2, u + 4.75)
            box(bm, x, y, 0, 0.5, 1.3, H2, MAIN, rot)
    for rot in (math.pi / 2, -math.pi / 2):
        for i in (-3.5, -2.5, 2.5, 3.5):
            for (z, h) in ((3.5, 8.5), (18.5, 7.5)):
                panel(bm, arch(3.0, h, z, i * 9.5, "round"), rot, 17, DARK, depth=0.05)
    # 동쪽(−Y) 애프스, 익랑 끝 반원 주랑
    cyl(bm, 0, -nl / 2, 0, H2 - 4, 12, 12, STONE, seg=32)
    sphere(bm, (0, -nl / 2, H2 - 4), 12, LEAD, sub=3, squash=0.4)
    for sx_ in (-1, 1):
        cx = sx_ * 42
        cyl(bm, cx, 0, 0, H1 + 2, 8.5, 8.5, STONE, seg=24)
        sphere(bm, (cx, 0, H1 + 2), 8.5, LEAD, sub=3, squash=0.45)
        for k in range(-3, 4):
            a = (0 if sx_ > 0 else math.pi) + k * 0.42
            cyl(bm, cx + math.cos(a) * 9.6, math.sin(a) * 9.6, 0, H1 + 1.5, 0.7, 0.7, STONE, seg=10)
    # 서쪽 정면 (+Y) — 2 단 주랑 + 페디먼트
    fy = nl / 2
    box(bm, 0, fy + 1, 0, 34, 6, 3, STONE)                                          # 계단
    for k in range(6):
        for dx in (-0.9, 0.9):
            x = -12.5 + k * 5.0 + dx
            cyl(bm, x, fy + 6.5, 3, 14, 0.75, 0.7, STONE, seg=12)
    box(bm, 0, fy + 4, 17, 32, 7, 2.2, MAIN)
    for k in range(4):
        for dx in (-0.8, 0.8):
            x = -7.5 + k * 5.0 + dx
            cyl(bm, x, fy + 6.0, 19.2, 11.5, 0.65, 0.6, STONE, seg=12)
    box(bm, 0, fy + 3.5, 30.7, 23, 6, 2.0, MAIN)
    panel(bm, [(-12, 32.7), (12, 32.7), (0, 39.5)], math.pi / 2, fy + 0.5, STONE, depth=6.0)
    for sx_ in (-1, 1):                                                              # 바로크 쌍탑
        x, y = sx_ * 16.5, fy - 3
        box(bm, x, y, 0, 12, 12, 33, STONE)
        cyl(bm, x, y, 33, 12, 4.6, 4.6, STONE, seg=24)
        for i in range(8):
            a = 2 * math.pi * i / 8
            cyl(bm, x + math.cos(a) * 5.6, y + math.sin(a) * 5.6, 33, 11, 0.45, 0.45, STONE, seg=8)
        cyl(bm, x, y, 44, 1.2, 6.2, 6.2, MAIN, seg=24)
        cyl(bm, x, y, 45.2, 6, 4.0, 3.6, STONE, seg=24)
        if sx_ < 0:
            panel(bm, arch(3.0, 3.0, 46.5, 0, "flat"), math.pi / 2, 4.1, WHITE, depth=0.1, cx=x, cy=y)   # 시계
        loft(bm, [(51.2, [(x + px, y + py) for (px, py) in ngon(3.8, 16)]),
                  (53.5, [(x + px, y + py) for (px, py) in ngon(2.4, 16)]),
                  (55.5, [(x + px, y + py) for (px, py) in ngon(1.3, 16)]),
                  (57.0, [(x + px, y + py) for (px, py) in ngon(0.8, 16)])], LEAD)
        cyl(bm, x, y, 57, 3, 0.8, 0.6, STONE, seg=8)
        sphere(bm, (x, y, 61), 0.75, GOLD, sub=2, squash=1.6)
    # 돔
    cyl(bm, 0, 0, H2, 4, 22.5, 22.5, STONE, seg=48)
    cyl(bm, 0, 0, 34, 14, 18.5, 18.5, STONE, seg=48)
    for i in range(32):
        a = 2 * math.pi * i / 32
        cyl(bm, math.cos(a) * 21.2, math.sin(a) * 21.2, 34, 13.5, 0.75, 0.7, STONE, seg=10)
    for i in range(8):
        panel(bm, arch(2.6, 7, 37, 0, "round"), 2 * math.pi * (i + 0.5) / 8, 18.4, DARK, depth=0.05)
    cyl(bm, 0, 0, 47.5, 2.2, 22.6, 22.6, MAIN, seg=48)
    rail_ring(bm, 0, 21.5, 49.7, 1.3, STONE, posts=64)                              # 석조 갤러리
    cyl(bm, 0, 0, 49.7, 10.5, 17.6, 17.6, STONE, seg=48)                           # 위 드럼
    for i in range(24):
        a = 2 * math.pi * i / 24
        box(bm, math.cos(a) * 17.8, math.sin(a) * 17.8, 49.7, 0.5, 1.2, 10, MAIN, a)
        if i % 2 == 0:
            panel(bm, arch(1.6, 3.6, 53.5, 0, "flat"), a + math.pi / 24, 17.5, DARK, depth=0.05)
    cyl(bm, 0, 0, 60.2, 1.0, 18.2, 18.2, MAIN, seg=48)
    sphere(bm, (0, 0, 61), 17.2, LEAD, sub=4, squash=1.12)                           # 납 돔 (꼭대기 ≈ 80 m)
    for i in range(24):                                                              # 돔 갈비
        a = 2 * math.pi * i / 24
        prev = None
        for j in range(9):
            t = j / 8 * math.radians(82)
            p = (math.cos(a) * math.cos(t) * 17.35, math.sin(a) * math.cos(t) * 17.35, 61 + math.sin(t) * 17.35 * 1.12)
            if prev:
                cyl_between(bm, prev, p, 0.18, STONE, seg=4)
            prev = p
    rail_ring(bm, 0, 4.8, 79.6, 1.0, GOLD, posts=16)                                 # 골든 갤러리
    cyl(bm, 0, 0, 79.6, 14, 3.6, 3.4, STONE, seg=16)                                 # 랜턴
    for i in range(8):
        a = 2 * math.pi * i / 8
        cyl(bm, math.cos(a) * 4.2, math.sin(a) * 4.2, 81, 9, 0.35, 0.35, STONE, seg=6)
    cyl(bm, 0, 0, 90, 1.0, 4.8, 4.8, MAIN, seg=16)
    sphere(bm, (0, 0, 91), 3.4, LEAD, sub=3, squash=1.1)
    cyl(bm, 0, 0, 94, 4, 1.2, 0.6, STONE, seg=12)
    sphere(bm, (0, 0, 99.5), 1.6, GOLD, sub=3)
    box(bm, 0, 0, 101, 0.6, 0.6, 10, GOLD)
    box(bm, 0, 0, 107.2, 0.5, 3.6, 0.6, GOLD)


def ldn_shard(bm):
    """더 샤드 (310 m) — 기울어진 유리 조각 8 장이 모인 피라미드, 꼭대기는 조각이 갈라져 열림"""
    H = 310.0
    loft(bm, [(0, rounded_rect(27, 22, 3)), (250, rounded_rect(6, 5, 1.5))], GLASS)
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
        # 조각 가장자리 흰 프레임 (사진에서 조각 사이 틈이 밝게 보임)
        cyl_between(bm, pts[0], pts[2], 0.3, WHITE, seg=4)
        cyl_between(bm, pts[1], pts[3], 0.3, WHITE, seg=4)
    for i in range(8):
        a = 2 * math.pi * i / 8
        cyl_between(bm, (math.cos(a) * 5, math.sin(a) * 4, 250), (math.cos(a) * 1.5, math.sin(a) * 1.2, H - 4), 0.35, WHITE, seg=6)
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
    """타워 브리지 주탑 (65 m) — 밝은 화강암·포틀랜드석 고딕 탑, 차도 큰 뾰족 아치, 층마다 고딕 창, 팔각 모서리 탑 4 개
    (뾰족 슬레이트 지붕 + 금 꼭지), 가파른 가운데 지붕과 도머. X = 다리 방향, Y = 폭. 위 보행 통로는 코드가 놓습니다."""
    box(bm, 0, 0, -12, 26, 36, 12, STONE)                                         # 교각
    box(bm, 0, 0, 0, 18, 24, 46, MAIN)
    for z in (13.5, 26, 36, 45):
        box(bm, 0, 0, z, 18.6, 24.6, 0.7, STONE)
    for rot in (0.0, math.pi):                                                     # 차도 아치 (다리 방향 양쪽)
        panel(bm, arch(12, 13, 0, 0), rot, 9, DARK, depth=0.05)
        panel(bm, arch(13.6, 14.2, 0, 0), rot, 9, STONE, depth=0.02)
        for z in (16, 28, 38):
            for u in (-6, 6):
                panel(bm, arch(1.8, 6.0 if z < 38 else 5.0, z, u), rot, 9, DARK, depth=0.05)
        panel(bm, arch(3.6, 8.5, 16, 0), rot, 9, DARK, depth=0.05)
    for rot in (math.pi / 2, -math.pi / 2):
        for z in (3, 16, 28, 38):
            for u in (-4.5, 0, 4.5):
                panel(bm, arch(1.8, 6.0 if z < 38 else 5.0, z, u), rot, 12, DARK, depth=0.05)
    for (x, y) in ((1, 1), (1, -1), (-1, 1), (-1, -1)):
        oct_turret(bm, x * 8.6, y * 11.6, 0, 2.6, 50, 10.5, MAIN, TRIM, GOLD)
        for z in (13.5, 26, 36, 45):
            prism(bm, [(x * 8.6 + px, y * 11.6 + py) for (px, py) in ngon(2.9, 8, math.pi / 8)], z, z + 0.7, STONE)
    box(bm, 0, 0, 46, 17.4, 23.4, 1.6, MAIN)                                       # 흉벽
    pyramid(bm, 0, 0, 47.6, 16, 22, 12.5, TRIM, top=0.1)
    for side in range(4):                                                          # 도머
        rot = side * math.pi / 2
        d = (8 if side % 2 == 0 else 11) * 0.62
        for u in ((-3, 3) if side % 2 == 0 else (-4.5, 0, 4.5)):
            x, y = face_xy(rot, d, u)
            box(bm, x, y, 50, 1.6, 1.6, 2.4, MAIN, rot)
            panel(bm, [(u - 0.9, 52.4), (u + 0.9, 52.4), (u, 53.8)], rot, d - 0.8, MAIN, depth=1.6)
    cyl(bm, 0, 0, 60, 5, 0.5, 0.05, GOLD, seg=6)


# ─────────────────────────────────────────────────────────────
# 뉴욕
# ─────────────────────────────────────────────────────────────

def _notched(hx, hy, n):
    """모서리가 들어간 사각 평면 (엠파이어 스테이트의 날개형 셋백)"""
    if n <= 0:
        return [(hx, -hy), (hx, hy), (-hx, hy), (-hx, -hy)]
    return [(hx, -hy + n), (hx, hy - n), (hx - n, hy - n), (hx - n, hy), (-hx + n, hy), (-hx + n, hy - n),
            (-hx, hy - n), (-hx, -hy + n), (-hx + n, -hy + n), (-hx + n, -hy), (hx - n, -hy), (hx - n, -hy + n)]




def ny_empire_state(bm):
    """엠파이어 스테이트 빌딩 (443 m) — 밝은 석회암 + 은색 수직 띠, 5 층 기단 위 단계 셋백(모서리 들어간 날개형),
    72·81·85 층 셋백, 아르데코 계류탑(지느러미 4 개), 102 층 전망대, 안테나. 상층부는 밤에 조명(Accent)."""
    tiers = [(0, 25, 34, 29, 0), (25, 82, 30, 25, 4), (82, 124, 27, 22, 5), (124, 290, 22.5, 18, 4.5),
             (290, 320, 17, 13.5, 3.5), (320, 335, 12.5, 10, 2.5), (335, 343, 9, 8, 0)]
    for (z0, z1, hx, hy, n) in tiers:
        prism(bm, _notched(hx, hy, n), z0, z1, MAIN)
        prism(bm, [(x * 1.02, y * 1.02) for (x, y) in _notched(hx, hy, n)], z1 - 0.8, z1, STONE)
        if z1 - z0 > 12:
            for (rot, d, half) in ((0.0, hx, hy - n), (math.pi, hx, hy - n), (math.pi / 2, hy, hx - n), (-math.pi / 2, hy, hx - n)):
                cnt = max(3, int(2 * half / 3.1))
                for i in range(cnt):
                    u = -half + (i + 0.5) * 2 * half / cnt
                    panel(bm, arch(1.25, z1 - z0 - 3, z0 + 1.5, u, "flat"), rot, d, GLASS, depth=0.08)
                    x, y = face_xy(rot, d + 0.1, u + half / cnt)
                    if i < cnt - 1:
                        box(bm, x, y, z0 + 1, 0.3, 0.35, z1 - z0 - 2, STONE, rot)   # 은색 멀리언
    # 계류탑 — 원통 + 지느러미 4 개 + 위로 좁아짐
    cyl(bm, 0, 0, 343, 26, 6.8, 5.2, MAIN, seg=24)
    for i in range(24):
        a = 2 * math.pi * i / 24
        if i % 2 == 0:
            cyl_between(bm, (math.cos(a) * 6.9, math.sin(a) * 6.9, 344), (math.cos(a) * 5.3, math.sin(a) * 5.3, 368), 0.3, STONE, seg=4)
    for k in range(4):
        a = math.pi / 4 + k * math.pi / 2
        panel(bm, [(-5.5, 343), (-12, 343), (-5.5, 366)], a + math.pi / 2, -0.8, MAIN, depth=1.6)
    cyl(bm, 0, 0, 369, 4, 5.2, 4.4, ACCENT, seg=24)                                # 조명 띠
    cyl(bm, 0, 0, 373, 8, 3.6, 2.6, MAIN, seg=16)                                  # 102 층 전망대
    cyl(bm, 0, 0, 375, 4, 3.7, 3.0, GLASS, seg=16)
    cyl(bm, 0, 0, 381, 62, 1.1, 0.22, TRIM, seg=8)                                 # 안테나
    for z in (392, 404, 418):
        cyl(bm, 0, 0, z, 0.8, 1.6, 1.6, TRIM, seg=8)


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
    """자유의 여신상 (93 m) — 별 모양 요새(11 꼭짓점), 화강암 받침대(로지아·코니스·발코니), 구리 녹색 여신
    (주름진 드레이프, 오른팔을 높이 든 금빛 불꽃 횃불, 왼팔 서판, 7 개 살 왕관). 얼굴은 +X."""
    star = []
    for i in range(22):
        a = 2 * math.pi * i / 22
        r = 38 if i % 2 == 0 else 26
        star.append((math.cos(a) * r, math.sin(a) * r))
    prism(bm, star, 0, 7, STONE)
    box(bm, 0, 0, 7, 30, 30, 4, STONE)
    pyramid(bm, 0, 0, 11, 28, 28, 8, STONE, top=0.8)
    box(bm, 0, 0, 19, 21, 21, 3, STONE)
    box(bm, 0, 0, 22, 18, 18, 16, STONE)
    for side in range(4):
        rot = side * math.pi / 2
        panel(bm, arch(9, 8, 27, 0, "flat"), rot, 9, DARK, depth=0.05)
        for u in (-2.2, 2.2):
            x, y = face_xy(rot, 9.3, u)
            cyl(bm, x, y, 27, 8, 0.6, 0.6, STONE, seg=10)
        panel(bm, arch(13, 1.2, 25, 0, "flat"), rot, 9, STONE, depth=0.5)
    box(bm, 0, 0, 38, 20.5, 20.5, 2, STONE)
    box(bm, 0, 0, 40, 16.5, 16.5, 5, STONE)
    pyramid(bm, 0, 0, 45, 17.5, 17.5, 2, STONE, top=0.86)
    z = 47.0
    spec = [(0, 6.4, 5.4), (5, 6.0, 5.0), (12, 5.4, 4.5), (19, 4.9, 4.1), (24, 4.8, 3.9), (28, 5.4, 3.9),
            (30.5, 5.4, 3.5), (31.8, 2.4, 2.2), (33.0, 1.3, 1.3)]
    rings = []
    for (dz, rx, ry) in spec:
        pts = []
        for k in range(32):
            a = 2 * math.pi * k / 32
            fold = 1 + (0.06 * math.sin(9 * a) if dz < 26 else 0.02 * math.sin(5 * a))    # 드레이프 주름
            pts.append((0.04 * dz + math.cos(a) * rx * fold, math.sin(a) * ry * fold))
        rings.append((z + dz, pts))
    loft(bm, rings, MAIN)
    sphere(bm, (1.5, 0, z + 35.0), 2.6, MAIN, sub=3, squash=1.15)                  # 머리
    sphere(bm, (1.0, 0, z + 36.4), 2.5, MAIN, sub=2, squash=0.45)                 # 머리칼·왕관 띠
    for i in range(7):                                                              # 왕관 살
        a = math.radians(-78 + i * 26)
        cyl_between(bm, (1.2 + math.cos(a) * 2.3, math.sin(a) * 2.3, z + 36.8), (1.2 + math.cos(a) * 5.4, math.sin(a) * 5.4, z + 38.0),
                    0.32, MAIN, seg=4)
    # 오른팔 (−Y) — 횃불을 높이
    sh, el, ha = (0.6, -4.4, z + 30.2), (1.0, -7.0, z + 35.6), (1.3, -7.6, z + 41.0)
    cyl_between(bm, sh, el, 1.4, MAIN, seg=10)
    cyl_between(bm, el, ha, 1.15, MAIN, seg=10)
    sphere(bm, sh, 1.5, MAIN, sub=2)
    sphere(bm, el, 1.2, MAIN, sub=2)
    cyl(bm, ha[0], ha[1], ha[2], 1.6, 0.55, 0.55, MAIN, seg=8)                    # 횃불 손잡이
    cyl(bm, ha[0], ha[1], ha[2] + 1.6, 1.3, 0.7, 1.2, MAIN, seg=12)                # 횃불 컵
    cyl(bm, ha[0], ha[1], ha[2] + 2.5, 0.25, 1.6, 1.6, MAIN, seg=12)               # 발코니
    sphere(bm, (ha[0], ha[1], ha[2] + 3.6), 0.95, GOLD, sub=2, squash=1.5)          # 금박 불꽃 (꼭대기 ≈ 93 m)
    # 왼팔 (+Y) — 서판을 몸에 붙여 안음
    ls, le, lh = (0.4, 4.2, z + 29.8), (1.9, 5.0, z + 25.2), (3.0, 3.6, z + 26.4)
    cyl_between(bm, ls, le, 1.1, MAIN, seg=10)
    cyl_between(bm, le, lh, 0.9, MAIN, seg=10)
    box(bm, 3.1, 4.2, z + 20.5, 1.0, 3.2, 7.0, MAIN, rot=0.25)
    # 내민 오른발 (뒤꿈치가 들린 걸음)
    box(bm, 4.8, -1.8, z, 3.0, 2.0, 1.0, MAIN)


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
    """N 서울타워 (237 m, 남산 꼭대기) — 흰 원통 기둥, 아래가 퍼지는 원반형 전망대(유리 2 층), 위 작은 드럼,
    붉은·흰 띠 안테나와 안테나 받침대, 아래 타워 플라자 건물"""
    cyl(bm, 0, 0, 0, 9, 22, 20, WHITE, seg=32)
    cyl(bm, 0, 0, 2.5, 5, 22.1, 20.6, GLASS, seg=32)
    cyl(bm, 0, 0, 0, 112, 6.4, 4.4, WHITE, seg=24)
    for i in range(6):                                                              # 기둥의 세로 홈
        a = 2 * math.pi * i / 6
        cyl_between(bm, (math.cos(a) * 6.3, math.sin(a) * 6.3, 9), (math.cos(a) * 4.45, math.sin(a) * 4.45, 108), 0.35, STONE, seg=4)
    for (z0, h, r0, r1, mat) in ((104, 8, 4.5, 10.5, WHITE), (112, 2, 10.5, 12.2, WHITE), (114, 4.2, 12.4, 12.4, GLASS),
                                 (118.2, 1.4, 12.7, 12.7, WHITE), (119.6, 3.8, 12.4, 12.4, GLASS), (123.4, 1.6, 12.6, 11.2, WHITE),
                                 (125, 3, 11.2, 7.2, WHITE), (128, 5, 5.2, 5.2, WHITE), (128.5, 3, 5.3, 5.3, GLASS),
                                 (133, 2, 5.2, 3.6, WHITE)):
        cyl(bm, 0, 0, z0, h, r0, r1, mat, seg=40)
    cyl(bm, 0, 0, 135, 18, 3.3, 2.6, WHITE, seg=16)
    for z in (150, 172, 196):
        cyl(bm, 0, 0, z, 0.8, 3.4, 3.4, WHITE, seg=16)                            # 안테나 받침대
    seg_h = (237 - 153) / 8
    for i in range(8):
        r0 = 2.2 - i * 0.22
        cyl(bm, 0, 0, 153 + i * seg_h, seg_h, r0, r0 - 0.2, RED if i % 2 == 0 else WHITE, seg=12)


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


def hanok_hall(bm, cx, cy, z0, sx, sy, h, roofs=1, rot=0.0, base=1.5, step=0.0):
    """한옥 전각 — 장대석 기단, 붉은 기둥 열, 흰 회벽과 붉은 창호, 초록 단청 공포 띠, 기와 우진각 지붕(처마 들림)과 용마루.
    sx = 깊이(로컬 X), sy = 정면 폭(로컬 Y). roofs = 2 면 중층."""
    box(bm, cx, cy, z0, sx + 4, sy + 4, base, STONE, rot)
    if step > 0.0:
        box(bm, cx, cy, z0 + base, sx + 2.6, sy + 2.6, step, STONE, rot)
    z = z0 + base + step
    c, s = math.cos(rot), math.sin(rot)

    def W(lx, ly):
        return (cx + lx * c - ly * s, cy + lx * s + ly * c)
    for r in range(roofs):
        k = 1.0 - r * 0.24
        bx, by = sx * k, sy * k
        body = h * (0.42 if roofs == 1 else (0.3 if r == 0 else 0.16))
        rh = h * (0.46 if roofs == 1 else (0.2 if r == 0 else 0.32))                 # 한옥 지붕은 몸체만큼 높고 무겁게
        box(bm, cx, cy, z, bx - 1.0, by - 1.0, body, WHITE, rot)
        for side in (1, -1):                                                         # 정면 창호
            px, py = W(side * (bx / 2 - 0.45), 0)
            box(bm, px, py, z + 0.4, 0.1, by - 3.0, body * 0.8, RED, rot)
        nX, nY = max(2, round(bx / 3.6)), max(2, round(by / 3.6))
        cols = [(sgn * bx / 2, -by / 2 + i * by / nY) for sgn in (1, -1) for i in range(nY + 1)]
        cols += [(-bx / 2 + i * bx / nX, sgn * by / 2) for sgn in (1, -1) for i in range(1, nX)]
        for (lx, ly) in cols:
            px, py = W(lx, ly)
            cyl(bm, px, py, z, body, 0.32, 0.3, MAIN, seg=8)
        zb = z + body
        box(bm, cx, cy, zb, bx + 0.8, by + 0.8, h * 0.07, GREEN, rot)               # 단청 공포
        box(bm, cx, cy, zb + h * 0.07 - 0.25, bx + 1.6, by + 1.6, 0.25, MAIN, rot)
        zr = zb + h * 0.07
        if by >= bx:
            hip_roof(bm, cx, cy, zr, by + 5.5, bx + 5.5, rh, TRIM, upturn=0.9 + 0.06 * h, rot=rot + math.pi / 2)
            ridge = (by - bx) + 2.0
            box(bm, cx, cy, zr + rh - 0.2, 0.9, ridge, 0.9, TRIM, rot)
            for e in (-1, 1):                                                        # 취두 (용마루 끝)
                px, py = W(0, e * ridge / 2)
                box(bm, px, py, zr + rh - 0.2, 1.1, 0.8, 1.8, TRIM, rot)
        else:
            hip_roof(bm, cx, cy, zr, bx + 5.5, by + 5.5, rh, TRIM, upturn=0.9 + 0.06 * h, rot=rot)
            box(bm, cx, cy, zr + rh - 0.2, (bx - by) + 2.0, 0.9, 0.9, TRIM, rot)
        z = zr + rh * 0.55


def haenggak(bm, ax, ay, bx_, by_, mat_roof=TRIM):
    """행각 (회랑) — 폭 5 m 긴 맞배 건물: 흰 벽 + 붉은 기둥 + 기와 지붕"""
    L = math.hypot(bx_ - ax, by_ - ay)
    rot = math.atan2(by_ - ay, bx_ - ax)
    cx, cy = (ax + bx_) / 2, (ay + by_) / 2
    box(bm, cx, cy, 0, L + 1, 6.5, 0.8, STONE, rot)
    box(bm, cx, cy, 0.8, L, 3.2, 3.4, WHITE, rot)
    n = max(1, int(L / 3.6))
    c, s = math.cos(rot), math.sin(rot)
    for i in range(n + 1):
        t = -L / 2 + i * L / n
        for side in (-2.3, 2.3):
            cyl(bm, cx + t * c - side * s, cy + t * s + side * c, 0.8, 3.4, 0.25, 0.25, MAIN, seg=6)
    box(bm, cx, cy, 4.2, L + 0.6, 5.4, 0.35, GREEN, rot)
    gable_roof(bm, cx, cy, 4.55, L + 1.6, 7.4, 2.6, mat_roof, rot)




def cloister(bm, x0, x1, y0, y1, gate_s=True, gate_n=True, gw=14.0):
    """행각으로 둘러싼 마당 (남 −X · 북 +X 가운데 문 자리 비움) + 박석 마당"""
    yc = (y0 + y1) / 2
    box(bm, (x0 + x1) / 2, yc, 0.25, x1 - x0 - 6, y1 - y0 - 6, 0.12, WHITE)
    for y in (y0, y1):
        haenggak(bm, x0, y, x1, y)
    for (x, gate) in ((x0, gate_s), (x1, gate_n)):
        if gate:
            haenggak(bm, x, y0 + 3, x, yc - gw / 2)
            haenggak(bm, x, yc + gw / 2, x, y1 - 3)
        else:
            haenggak(bm, x, y0 + 3, x, y1 - 3)




def gate_on_wall(bm, x, y, rot, roofs=1, w=30.0):
    """궁궐 문 — 석축(홍예 1~3 개) 위 문루"""
    box(bm, x, y, 0, 13, w, 7.5, STONE, rot)
    arches = (-9.0, 0.0, 9.0) if w >= 40 else (0.0,)
    for side in (0.0, math.pi):
        for u in arches:
            panel(bm, arch(4.6, 5.6, 0, u, "round"), rot + side, 6.5, DARK, depth=0.05, cx=x, cy=y)
    hanok_hall(bm, x, y, 7.5, 10, w - 8, 13 if roofs == 2 else 9, roofs=roofs, rot=rot, base=0.6)




def sel_gyeongbokgung(bm):
    """경복궁 — 남(−X)이 정면. 궁궐 담(장대석 + 회벽 + 기와), 광화문(석축 홍예 3 개 + 중층 문루), 동·서·북 문,
    동십자각, 흥례문·근정문과 행각 마당, 2 단 월대(난간) 위 중층 근정전, 사정전·강녕전·교태전 영역,
    서쪽(+Y) 연못 위 경회루(돌기둥 48 개), 북쪽 향원정(육각 정자), 동쪽(−Y) 동궁"""
    S = 500.0
    box(bm, 0, 0, 0, S, S, 0.25, STONE)                                               # 마사토 마당 (도로를 덮음)
    for (ax, ay, bx_, by_) in ((-S / 2, -S / 2, -S / 2, S / 2), (S / 2, -S / 2, S / 2, S / 2), (-S / 2, -S / 2, S / 2, -S / 2), (-S / 2, S / 2, S / 2, S / 2)):
        L = math.hypot(bx_ - ax, by_ - ay)
        rot = math.atan2(by_ - ay, bx_ - ax)
        cx, cy = (ax + bx_) / 2, (ay + by_) / 2
        box(bm, cx, cy, 0, L, 2.2, 2.4, STONE, rot)
        box(bm, cx, cy, 2.4, L, 1.8, 2.2, WHITE, rot)
        gable_roof(bm, cx, cy, 4.6, L, 3.2, 1.1, TRIM, rot)
    gate_on_wall(bm, -S / 2, 0, 0.0, roofs=2, w=52)                                 # 광화문
    gate_on_wall(bm, 0, -S / 2, math.pi / 2)                                        # 건춘문 (동)
    gate_on_wall(bm, 0, S / 2, math.pi / 2)                                         # 영추문 (서)
    gate_on_wall(bm, S / 2, 0, 0.0)                                                 # 신무문 (북)
    box(bm, -S / 2, -S / 2, 0, 16, 16, 6, STONE)                                    # 동십자각
    hanok_hall(bm, -S / 2, -S / 2, 6, 9, 9, 8, roofs=1, base=0.4)
    # 흥례문 마당 → 근정문 → 근정전 마당
    cloister(bm, -205, -130, -75, 75)
    hanok_hall(bm, -205, 0, 0, 11, 30, 12, roofs=2)                                 # 흥례문
    box(bm, -168, 0, 0, 6, 150, 0.4, GLASS)                                         # 금천 (영제교 물길)
    box(bm, -168, 0, 0.4, 14, 10, 1.2, STONE)                                       # 영제교
    cloister(bm, -130, 10, -58, 58)
    hanok_hall(bm, -130, 0, 0, 10, 26, 11, roofs=1)                                 # 근정문
    box(bm, -85, 0, 0, 70, 6, 0.35, STONE)                                          # 어도
    box(bm, -30, 0, 0, 56, 64, 2.0, STONE)                                          # 월대 2 단
    box(bm, -28, 0, 2.0, 46, 54, 2.0, STONE)
    for (hx, hy, z) in ((28, 32, 2.0), (23, 27, 4.0)):
        for (a, b) in (((-30 - hx, -hy), (-30 + hx, -hy)), ((-30 - hx, hy), (-30 + hx, hy)), ((-30 - hx, -hy), (-30 - hx, -5)),
                       ((-30 - hx, 5), (-30 - hx, hy)), ((-30 + hx, -hy), (-30 + hx, hy))):
            rail_line(bm, a, b, z, 0.9, STONE, step=2.5)
    hanok_hall(bm, -24, 0, 4.0, 20, 30, 20, roofs=2, base=0.8)                     # 근정전
    # 사정전 · 강녕전 · 교태전
    cloister(bm, 10, 70, -40, 40)
    hanok_hall(bm, 40, 0, 0, 13, 22, 11, roofs=1, base=1.8)                         # 사정전
    for y in (-28, 28):
        hanok_hall(bm, 40, y, 0, 9, 14, 8, roofs=1, base=0.8)
    cloister(bm, 70, 140, -55, 55)
    hanok_hall(bm, 105, 0, 0, 14, 32, 10, roofs=1, base=2.0)                        # 강녕전
    for y in (-36, 36):
        hanok_hall(bm, 105, y, 0, 9, 18, 8, roofs=1, base=0.8, rot=math.pi / 2)
    cloister(bm, 140, 195, -45, 45)
    hanok_hall(bm, 168, 0, 0, 12, 28, 10, roofs=1, base=1.6)                        # 교태전
    # 경회루 (서쪽 연못)
    px, py = -40.0, 150.0
    box(bm, px, py, 0, 112, 100, 0.5, GLASS)
    box(bm, px, py, 0, 40, 32, 1.8, STONE)
    for i in range(8):
        for j in range(6):
            box(bm, px - 15.75 + i * 4.5, py - 11.25 + j * 4.5, 1.8, 1.0, 1.0, 5.6, STONE)
    rail_line(bm, (px - 19, py - 15), (px + 19, py - 15), 1.8, 0.8, STONE)
    hanok_hall(bm, px, py, 7.4, 32, 24, 11, roofs=1, base=0.5)
    for k in (-8, 0, 8):                                                            # 동쪽 돌다리 3 개
        box(bm, px + k, py - 33, 0, 4, 34, 1.2, STONE)
    # 수정전 (경회루 남쪽)
    hanok_hall(bm, -120, 150, 0, 12, 34, 9, roofs=1, base=1.4, rot=0.0)
    # 향원정 (북쪽 둥근 연못 위 육각 2 층 정자)
    hx_, hy_ = 215.0, 60.0
    cyl(bm, hx_, hy_, 0, 0.5, 32, 32, GLASS, seg=40)
    cyl(bm, hx_, hy_, 0, 1.5, 9, 9, STONE, seg=24)
    hexa = [(hx_ + px_, hy_ + py_) for (px_, py_) in ngon(4.0, 6)]
    for (x, y) in hexa:
        cyl(bm, x, y, 1.5, 6.5, 0.3, 0.3, MAIN, seg=8)
    prism(bm, [(hx_ + px_, hy_ + py_) for (px_, py_) in ngon(3.2, 6)], 1.5, 3.2, WHITE)
    prism(bm, [(hx_ + px_, hy_ + py_) for (px_, py_) in ngon(4.6, 6)], 3.6, 3.9, MAIN)
    prism(bm, [(hx_ + px_, hy_ + py_) for (px_, py_) in ngon(4.0, 6)], 4.4, 7.6, WHITE)
    prism(bm, [(hx_ + px_, hy_ + py_) for (px_, py_) in ngon(4.3, 6)], 7.6, 8.1, GREEN)
    loft(bm, [(8.1, [(hx_ + px_, hy_ + py_) for (px_, py_) in ngon(6.4, 6)]), (9.6, [(hx_ + px_, hy_ + py_) for (px_, py_) in ngon(3.0, 6)]),
              (11.4, [(hx_ + px_, hy_ + py_) for (px_, py_) in ngon(0.3, 6)])], TRIM)
    box(bm, hx_ - 18, hy_, 0, 24, 2.5, 1.2, STONE)                                  # 취향교
    # 동궁 (동쪽 −Y) · 자경전 · 그 밖의 전각
    cloister(bm, -110, -50, -175, -105, gate_n=False)
    hanok_hall(bm, -80, -140, 0, 12, 26, 9, roofs=1)
    cloister(bm, -40, 10, -175, -110, gate_n=False)
    hanok_hall(bm, -15, -142, 0, 11, 22, 8, roofs=1)
    cloister(bm, 95, 150, -170, -100, gate_n=False)
    hanok_hall(bm, 122, -135, 0, 12, 28, 9, roofs=1)                                # 자경전
    for (x, y, r) in ((-190, -160, 0.0), (-190, 160, 0.0), (220, -150, 0.0), (240, 160, math.pi / 2), (80, 180, math.pi / 2),
                      (170, 120, 0.0), (-80, 215, 0.0), (190, -200, math.pi / 2), (40, -205, 0.0), (-150, -215, 0.0)):
        hanok_hall(bm, x, y, 0, 9, 22, 7.5, roofs=1, rot=r)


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
            "Accent": (0.95, 0.5, 0.35, 1), "Stone": (0.85, 0.83, 0.78, 1),
            "Gold": (0.85, 0.65, 0.25, 1), "Red": (0.6, 0.12, 0.08, 1), "White": (0.92, 0.92, 0.9, 1),
            "Lead": (0.45, 0.47, 0.48, 1), "Dark": (0.06, 0.06, 0.07, 1), "Green": (0.2, 0.5, 0.42, 1)}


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


if not os.environ.get("FPG_LANDMARKS_NO_MAIN"):
    main()
