"""
FPG 전투기 모델 생성기 (Blender 5.x, 2026-12-05).

실행:  Tools/blender/make_aircraft.ps1 (blender -b --factory-startup -P 이 파일 -- <출력폴더> [ID,ID,...] [--render])
출력:  SourceArt/Aircraft/SM_FPG_AC_<데이터ID>.fbx (+ --render 면 _preview_<ID>.png · _lineup.png)

디자인: 디자인 캔버스 "LAF 전투기 10종 디자인 시안"의 평면도(200×240 캔버스 좌표)를 그대로 옮겨 3D 로 세웁니다.
        영화 속 전투기는 실루엣·역할만 참고한 오리지널 기체입니다 (docs/14 "전투기 3D 모델" 결정).

좌표·단위: 원점 = 기체 중심, +X = 기수, +Z = 위. 단위는 "디자인 m" (FPGAircraftBody::FShape 와 같은 값)이고
           내보낼 때 0.7 배 해서 실제 m 로 저장합니다 (FPGAircraftBody::Scale = 70 cm 와 같은 크기).
           언리얼로 가져오면 Y 가 뒤집히지만 좌우 대칭이라 상관없습니다.
재질 슬롯 (이 순서, 이름으로도 찾음): Body · Wing · Accent · Canopy · Metal  — FPGAircraftBody::ESection 과 같은 순서.
           색은 언리얼에서 기체 데이터 색으로 칠합니다 (재질은 가져오지 않음).
노즐·날개 끝 위치는 FPGAircraftBody.cpp 의 FShape 표(분사광·항법등)와 맞춰야 합니다 — 아래 SPEC 을 바꾸면 그쪽도 갱신.
"""
import math
import os
import sys

import bmesh
import bpy
from mathutils import Matrix, Vector

SLOTS = ["Body", "Wing", "Accent", "Canopy", "Metal"]
BODY, WING, ACCENT, CANOPY, METAL = range(5)
EXPORT_SCALE = 0.7          # 디자인 m → 실제 m (언리얼 70 cm)
CANOPY_H = 1.35             # 캐노피 높이 (반폭 대비) — 실사화 패스에서 낮춤
CANOPY_L = 1.0              # 캐노피 길이 배율
CANOPY_SEAT = 0.7           # 캐노피 바닥 높이 (동체 윗면 대비)
INTAKE_RAKE = 0.5           # 측면 흡입구 앞면 기울기
FUS_TS = [0, 0.006, 0.02, 0.045, 0.08, 0.12, 0.17, 0.23, 0.3, 0.38, 0.46, 0.55, 0.64, 0.72, 0.8, 0.88, 0.94, 0.98, 1.0]   # 동체 단면 위치 (실사화 패스에서 곡선 기체는 촘촘히)

# ─────────────────────────────────────────────────────────────
# 기체 사양 — 평면도는 캔버스 좌표 (dx = 중심선에서 오른쪽 px, y = 위에서 아래 px)
# ─────────────────────────────────────────────────────────────
# fus      : 동체 오른쪽 외곽선 (기수 → 꼬리)
# surf     : 수평면(주익·수평미익·카나드) 평면도 [(점들), 두께비, z(×R), 끝 강조 시작 비율]
# can      : 캐노피 (중심 y, 반폭 px, 반길이 px)
# fins     : 수직미익 [(y 위치 px, 기울기°, 뿌리 앞 y, 뿌리 뒤 y, 끝 앞 y, 끝 뒤 y, 높이 du, 바닥 z ×R)]
# noz      : 노즐 [(dx px, z ×R, 반지름 du)] — 출구는 nozy(px) 위치
# hT, hB   : 동체 윗면·아랫면 높이 (반폭 대비)
# intake   : "side" | "chin" | "none"
# pods     : 엔진 포드·나셀 [(dx, 중심 y, 반폭 px, 반길이 px, z ×R)]
# missiles : [(dx px, y 앞 px, 길이 du, z ×R)]
SPEC = {
    "AIRCRAFT_FALCON": dict(L=15.0, hT=0.95, hB=0.85, intake="chin", nose_acc=0.0,
        fus=[(0, 14), (6, 40), (9, 70), (11, 110), (12, 180), (10, 214), (7, 222)],
        surf=[([(10, 92), (18, 112), (72, 150), (72, 164), (12, 168)], 0.05, -0.1, 0.88),
              ([(10, 196), (42, 212), (42, 220), (10, 218)], 0.06, 0.0, 1.0)],
        can=(55, 5, 15), fins=[(0, 0, 168, 212, 200, 222, 2.7, 0.55)],
        noz=[(0, 0.0, 0.52)], nozy=224, missiles=[(76, 140, 2.6, -0.1)]),
    "AIRCRAFT_DART": dict(L=17.0, hT=0.9, hB=0.8, intake="side", nose_acc=0.07,
        fus=[(0, 6), (4, 40), (8, 80), (10, 130), (13, 190), (13, 222), (10, 228)],
        surf=[([(10, 120), (54, 184), (54, 194), (12, 194)], 0.045, 0.0, 0.86),
              ([(7, 70), (24, 84), (24, 88), (8, 88)], 0.06, 0.25, 1.0)],
        can=(56, 4, 13), fins=[(0, 0, 160, 214, 206, 226, 3.2, 0.6)],
        noz=[(0, 0.0, 0.6)], nozy=230),
    "AIRCRAFT_BASTION": dict(L=16.0, hT=1.0, hB=1.0, intake="none", nose_acc=0.0,
        fus=[(0, 16), (8, 22), (12, 50), (13, 120), (10, 180), (8, 204)],
        surf=[([(12, 96), (92, 100), (92, 118), (12, 122)], 0.12, -0.45, 0.9),
              ([(8, 196), (52, 198), (52, 212), (8, 212)], 0.08, 0.1, 1.0)],
        can=(40, 6, 12), fins=[(50, 0, 184, 206, 196, 212, 1.9, -0.6), (-50, 0, 184, 206, 196, 212, 1.9, -0.6)],
        pods=[(22, 152, 9, 22, 0.95)], noz=[(22, 0.95, 0.5), (-22, 0.95, 0.5)], nozy=174),
    "AIRCRAFT_WHISPER": dict(L=15.0, hT=0.9, hB=0.8, intake="side", nose_acc=0.0,
        fus=[(0, 12), (6, 40), (10, 80), (12, 130), (12, 200), (9, 220)],
        surf=[([(12, 150), (80, 116), (86, 126), (12, 178)], 0.05, -0.05, 0.85),
              ([(10, 78), (38, 92), (38, 100), (10, 100)], 0.06, 0.3, 1.0),
              ([(8, 198), (30, 208), (30, 218), (8, 216)], 0.06, 0.0, 1.0)],
        can=(52, 5, 14), fins=[(8, 18, 176, 206, 198, 214, 2.3, 0.45), (-8, -18, 176, 206, 198, 214, 2.3, 0.45)],
        noz=[(5, 0.0, 0.38), (-5, 0.0, 0.38)], nozy=222),
    "AIRCRAFT_COMET": dict(L=17.0, hT=0.65, hB=0.5, intake="none", nose_acc=0.0, chine=True,
        fus=[(0, 8), (4, 30), (14, 70), (16, 120), (14, 190), (10, 218)],
        surf=[([(14, 90), (40, 140), (72, 190), (74, 206), (14, 206)], 0.04, -0.05, 0.9)],
        can=(48, 4, 13), fins=[(44, -12, 168, 196, 192, 204, 2.4, 0.3), (-44, 12, 168, 196, 192, 204, 2.4, 0.3)],
        pods=[(44, 166, 8, 38, 0.0)], noz=[(44, 0.0, 0.5), (-44, 0.0, 0.5)], nozy=206),
    "AIRCRAFT_VEX": dict(L=16.5, hT=0.75, hB=0.7, intake="side", nose_acc=0.05,
        fus=[(0, 12), (6, 36), (10, 64), (18, 96), (20, 170), (18, 214), (12, 222)],
        surf=[([(18, 108), (78, 154), (78, 168), (20, 170)], 0.05, 0.05, 0.88),
              ([(18, 194), (52, 210), (52, 222), (18, 220)], 0.06, 0.0, 1.0)],
        can=(52, 6, 17), fins=[(14, 4, 168, 206, 198, 216, 2.6, 0.5), (-14, -4, 168, 206, 198, 216, 2.6, 0.5)],
        noz=[(7, 0.0, 0.45), (-7, 0.0, 0.45)], nozy=224),
    "AIRCRAFT_ZENITH": dict(L=15.0, hT=1.0, hB=0.85, intake="side", nose_acc=0.0,
        fus=[(0, 14), (5, 40), (8, 80), (9, 170), (7, 220)],
        surf=[([(8, 104), (96, 122), (96, 130), (8, 134)], 0.07, 0.15, 0.9)],
        can=(46, 4, 12), fins=[(4, 40, 192, 220, 214, 230, 2.4, 0.4), (-4, -40, 192, 220, 214, 230, 2.4, 0.4)],
        noz=[(0, 0.0, 0.42)], nozy=222),
    "AIRCRAFT_PHANTOM": dict(L=12.0, hT=1.1, hB=0.7, intake="none", nose_acc=0.0, flying_wing=True,
        fus=[(0, 30), (10, 58), (14, 110), (10, 150)],
        surf=[([(0, 30), (30, 70), (96, 140), (90, 152), (66, 152), (52, 166), (36, 152), (18, 166), (0, 152)], 0.09, 0.0, 0.93)],
        can=(66, 5, 13), fins=[],
        noz=[(10, 0.45, 0.3), (-10, 0.45, 0.3)], nozy=150, facet=True),
    "AIRCRAFT_ARSENAL": dict(L=17.5, hT=0.6, hB=0.55, intake="side", nose_acc=0.0,
        fus=[(0, 12), (8, 40), (14, 70), (26, 100), (28, 180), (24, 216), (16, 224)],
        surf=[([(26, 96), (46, 120), (90, 170), (86, 180), (28, 162)], 0.05, 0.1, 0.88),
              ([(26, 192), (60, 206), (60, 220), (26, 218)], 0.06, 0.0, 1.0)],
        can=(50, 6, 21), fins=[(20, 6, 166, 208, 198, 218, 2.6, 0.45), (-20, -6, 166, 208, 198, 218, 2.6, 0.45)],
        noz=[(13, 0.0, 0.52), (-13, 0.0, 0.52)], nozy=226,
        missiles=[(8, 120, 3.0, -0.75), (48, 132, 2.8, -0.2)]),
    "AIRCRAFT_RAPTOR": dict(L=16.5, hT=0.65, hB=0.6, intake="side", nose_acc=0.0, chine=True,
        fus=[(0, 12), (8, 40), (14, 70), (22, 100), (22, 190), (16, 214), (10, 220)],
        surf=[([(22, 104), (80, 160), (80, 172), (22, 180)], 0.045, 0.05, 0.9),
              ([(20, 190), (52, 206), (50, 218), (20, 214)], 0.05, 0.0, 1.0)],
        can=(50, 6, 16), fins=[(16, 28, 164, 196, 186, 204, 2.5, 0.45), (-16, -28, 164, 196, 186, 204, 2.5, 0.45)],
        noz=[(7, 0.0, 0.42), (-7, 0.0, 0.42)], nozy=222, square_noz=True),
}

# 미리보기 색 (DT 색과 같음: Body · Wing · Accent)
COLORS = {
    "AIRCRAFT_FALCON": ("E9EEF3", "C9D3DC", "2F96DA"), "AIRCRAFT_DART": ("F2F4F6", "D9DEE3", "E24A3B"),
    "AIRCRAFT_BASTION": ("7C8A6E", "6A775D", "D9A441"), "AIRCRAFT_WHISPER": ("3B2E5A", "4A3A70", "B57BFF"),
    "AIRCRAFT_COMET": ("E9F7FB", "BFE8F2", "2EC4D6"), "AIRCRAFT_VEX": ("2A2D33", "353940", "E5303D"),
    "AIRCRAFT_ZENITH": ("F7F8FA", "E7EAEE", "C99A3A"), "AIRCRAFT_PHANTOM": ("22262C", "2B3038", "F2A93B"),
    "AIRCRAFT_ARSENAL": ("4A535D", "566069", "F2A93B"), "AIRCRAFT_RAPTOR": ("1F3A5F", "27486F", "F2A93B"),
}
NAMES = {"AIRCRAFT_FALCON": "HALCYON", "AIRCRAFT_DART": "STILETTO", "AIRCRAFT_BASTION": "BULWARK",
         "AIRCRAFT_WHISPER": "MANTIS", "AIRCRAFT_COMET": "NOVA", "AIRCRAFT_VEX": "BRAVADO",
         "AIRCRAFT_ZENITH": "SOLSTICE", "AIRCRAFT_PHANTOM": "NOCTURNE", "AIRCRAFT_ARSENAL": "WARDEN",
         "AIRCRAFT_RAPTOR": "SERAPH"}


class Frame:
    """캔버스 px → 디자인 m. 동체 길이를 L 에 맞춥니다."""

    def __init__(self, s):
        ys = [y for _, y in s["fus"]]
        self.y0, self.y1 = min(ys), max(ys)
        self.k = s["L"] / (self.y1 - self.y0)
        self.L = s["L"]

    def x(self, y):
        return self.L / 2 - (y - self.y0) * self.k

    def d(self, px):
        return px * self.k


# ─────────────────────────────────────────────────────────────
# 기본 도형
# ─────────────────────────────────────────────────────────────

def ring_loft(bm, rings, mat, cap0=True, cap1=True, smooth=True):
    """같은 점 개수의 고리들을 이어 옆면을 만듭니다."""
    vr = [[bm.verts.new(p) for p in r] for r in rings]
    n = len(vr[0])
    faces = []
    for a, b in zip(vr, vr[1:]):
        for j in range(n):
            f = bm.faces.new((a[j], a[(j + 1) % n], b[(j + 1) % n], b[j]))
            faces.append(f)
    if cap0:
        faces.append(bm.faces.new(list(reversed(vr[0]))))
    if cap1:
        faces.append(bm.faces.new(vr[-1]))
    for f in faces:
        f.material_index = mat
        f.smooth = smooth
    return faces


def interp(pts, y):
    """외곽선 [(dx, y)] 에서 y 위치의 dx (선형)."""
    if y <= pts[0][1]:
        return pts[0][0]
    for (d0, y0), (d1, y1) in zip(pts, pts[1:]):
        if y0 <= y <= y1:
            return d0 + (d1 - d0) * (y - y0) / max(y1 - y0, 1e-6)
    return pts[-1][0]


def superellipse(w, top, bot, seg=24, n=2.4, chine=False):
    pts = []
    for j in range(seg):
        a = 2 * math.pi * j / seg
        c, s = math.cos(a), math.sin(a)
        e = 2.0 / (n if not chine else 3.2)
        y = w * math.copysign(abs(c) ** e, c)
        z = (top if s > 0 else bot) * math.copysign(abs(s) ** (e if not chine else 1.1), s)
        pts.append((y, z))
    return pts


AIRFOIL = None
SECTION = superellipse        # 동체 단면 함수 (실사화 패스에서 각진 단면으로 교체)


def airfoil():
    global AIRFOIL
    if AIRFOIL is None:
        yt = lambda x: 5 * (0.2969 * math.sqrt(x) - 0.126 * x - 0.3516 * x * x + 0.2843 * x ** 3 - 0.1036 * x ** 4)
        n = 10
        loop = []
        for k in range(n, -1, -1):
            x = 0.5 * (1 - math.cos(math.pi * k / n))
            loop.append((x, yt(x)))
        for k in range(1, n):
            x = 0.5 * (1 - math.cos(math.pi * k / n))
            loop.append((x, -yt(x)))
        AIRFOIL = loop
    return AIRFOIL


def planform_chord(poly, s):
    """평면도 다각형 [(s, x)] 를 폭 방향 s 에서 자른 앞전·뒷전 x."""
    xs = []
    n = len(poly)
    for i in range(n):
        (s0, x0), (s1, x1) = poly[i], poly[(i + 1) % n]
        if (s0 - s) * (s1 - s) <= 0 and s0 != s1:
            xs.append(x0 + (x1 - x0) * (s - s0) / (s1 - s0))
    if len(xs) < 2:
        return None
    return max(xs), min(xs)


def surface(bm, poly, tc, origin, span_dir, normal, accent_from=1.0, mat=WING, mirror=True, root_s=None, min_th=0.03):
    """평면도 poly [(s, x)] (s ≥ 0) 를 익형 단면으로 세운 날개. span_dir·normal 은 단위 벡터."""
    s_vals = sorted({p[0] for p in poly})
    s_min, s_max = s_vals[0], s_vals[-1]
    eps = (s_max - s_min) * 0.004
    stations = set()
    for v in s_vals:
        stations.update([v - eps, v + eps])
    for i in range(1, 12):
        stations.add(s_min + (s_max - s_min) * i / 12)
    if accent_from < 1.0:
        stations.add(s_min + (s_max - s_min) * accent_from)
    stations = sorted(s for s in stations if s_min + eps * 0.5 <= s <= s_max - eps * 0.5)
    rows = []
    for s in stations:
        c = planform_chord(poly, s)
        if c:
            rows.append((s, c[0], c[1]))
    if root_s is not None and rows:
        rows.insert(0, (root_s, rows[0][1], rows[0][2]))
    sides = [1, -1] if mirror else [1]
    for side in sides:
        sd = Vector((span_dir.x, span_dir.y * side, span_dir.z))
        nm = Vector((normal.x, normal.y * side, normal.z))
        rings = []
        mats = []
        for s, le, te in rows:
            chord = le - te
            ring = []
            for ax, ay in airfoil():
                x = le - ax * chord
                th = max(ay * tc * chord, min_th * ay * 2)
                p = origin + Vector((x, 0, 0)) + sd * s + nm * th
                ring.append(p)
            rings.append(ring)
            mats.append(ACCENT if (s - s_min) >= (s_max - s_min) * accent_from - 1e-6 else mat)
        # 구간마다 재질을 바꾸려고 쌍으로 잇습니다
        for i in range(len(rings) - 1):
            m = ACCENT if mats[i] == ACCENT and mats[i + 1] == ACCENT else mat
            if accent_from < 1.0 and mats[i + 1] == ACCENT and mats[i] != ACCENT:
                m = mat
            fs = ring_loft(bm, [rings[i], rings[i + 1]], m, cap0=(i == 0), cap1=(i == len(rings) - 2))
            if side < 0:
                for f in fs:
                    f.normal_flip()


def body_of_rev(bm, cx, cy, cz, half_len, rad, mat, seg=18, flat=1.0, tail=0.55, nose=0.25):
    """앞이 둥글고 뒤가 좁아지는 회전체 (나셀·포드·미사일)."""
    rings = []
    ts = [0, 0.02, 0.06, 0.12, 0.2, 0.3, 0.45, 0.6, 0.75, 0.88, 1.0]
    for t in ts:
        x = cx + half_len - t * 2 * half_len
        if t < nose:
            u = 1 - t / nose
            r = rad * max(0.06, math.sqrt(max(0.0, 1 - u * u)))
        elif t > 0.8:
            r = rad * (1 - (1 - tail) * (t - 0.8) / 0.2)
        else:
            r = rad
        rings.append([Vector((x, cy + r * math.cos(2 * math.pi * j / seg), cz + r * flat * math.sin(2 * math.pi * j / seg)))
                      for j in range(seg)])
    ring_loft(bm, rings, mat)
    return rings[-1]


def nozzle(bm, x, y, z, r, square=False, seg=20):
    """노즐: 바깥 금속 통 + 안쪽 어두운 원판."""
    def ring(xx, rr, inset=0.0):
        pts = []
        for j in range(seg):
            a = 2 * math.pi * j / seg
            if square:
                c, s = math.cos(a), math.sin(a)
                m = max(abs(c), abs(s * 1.6))
                pts.append(Vector((xx, y + rr * c / m, z + rr * 0.62 * s / m)))
            else:
                pts.append(Vector((xx, y + rr * math.cos(a), z + rr * math.sin(a))))
        return pts
    ring_loft(bm, [ring(x + 1.2, r * 1.0), ring(x + 0.2, r * 1.02), ring(x, r * 0.94),
                   ring(x + 0.12, r * 0.78), ring(x + 0.5, r * 0.6)], METAL, cap0=False, cap1=True)


# ─────────────────────────────────────────────────────────────
# 기체 하나
# ─────────────────────────────────────────────────────────────

def top_at(s, F, y):
    """동체 윗면 높이 (m)."""
    if "ztop" in s:
        return F.d(interp(s["ztop"], y))
    return F.d(interp(s["fus"], y)) * s["hT"]


def bot_at(s, F, y):
    """동체 아랫면 깊이 (m, 양수)."""
    if "zbot" in s:
        return -F.d(interp(s["zbot"], y))
    return F.d(interp(s["fus"], y)) * s["hB"]


def shoulder_section(w, top, bot, k, seg=56, belly=None, keel=None, bexp=1.25):
    """등은 둥글고 어깨가 날개 쪽으로 오목하게 흘러내리는 단면 (k=0 타원 → 1 완전한 어깨). z=0 이 옆 모서리(차인)."""
    pts = []
    for j in range(seg):
        a = 2 * math.pi * j / seg
        u, v = math.cos(a), math.sin(a)
        bell = (1 + math.cos(math.pi * abs(u) ** bexp)) / 2
        z = top * ((1 - k) * v + k * bell) if v >= 0 else -bot * abs(v) ** (1 - 0.15 * k)
        if v < 0 and belly is not None:      # 각진 배: 가운데 belly 폭은 평평, 거기서 옆 모서리까지 비스듬한 면
            t = min(1.0, (1 - abs(u)) / (1 - belly))
            z = (1 - k) * z + k * (-bot * (1 - (1 - t) ** 1.25))
            if keel:                         # 흡입구 자리: 배 폭을 keel(비율)까지 좁혀 덕트가 들어갈 자리를 비움
                ub, m = keel
                z = (1 - m) * z + m * (-bot * min(1.0, max(0.04, (ub * 1.25 - abs(u)) / (ub * 0.45))))
        pts.append((w * u, z))
    return pts


def canopy_ring(s, F, u):
    """캐노피 길이 비율 u(0 앞 ~ 1 뒤)의 (x, 반폭, 바닥 z, 높이)."""
    cy, cw, cl = s["can"]
    sh = max(0.04, math.sin(math.pi * u ** 0.8) ** 0.75)
    if "ztop" in s:      # 등선을 따라가는 물방울 캐노피
        y = cy - cl + 2 * cl * u
        h = F.d(cw) * CANOPY_H * sh
        return F.x(y), F.d(cw) * sh, top_at(s, F, y) + F.d(s.get("can_up", 1.5)) * sh - h, h
    half = F.d(cl) * CANOPY_L
    return F.x(cy) + half - 2 * half * u, F.d(cw) * sh, top_at(s, F, cy) * CANOPY_SEAT, F.d(cw) * CANOPY_H * sh


def build(bm, sid):
    s = SPEC[sid]
    F = Frame(s)
    fus = s["fus"]
    R = F.d(max(d for d, _ in fus))
    chine = s.get("chine", False)

    # ── 동체 ──
    ts = FUS_TS
    seg = 28
    rings = []
    for t in ts:
        y = F.y0 + t * (F.y1 - F.y0)
        w = max(F.d(interp(fus, y)), 0.02)
        if t == 0:
            w = 0.02
        # 기수 쪽은 둥글게, 꼬리는 노즐 쪽으로 좁게
        tail_k = 1.0 if t < 0.85 else 1.0 - 0.25 * (t - 0.85) / 0.15
        top = w * s["hT"] * (1.0 if t > 0.1 else (0.75 + 2.5 * t)) * tail_k
        bot = w * s["hB"] * tail_k
        zc = 0.0
        if "ztop" in s:      # 측면도 윗선·아랫선을 따로 줌 (px, 위 + / 아래 -) — 폭(fus)과 높이를 분리
            zt, zb = F.d(interp(s["ztop"], y)), F.d(interp(s["zbot"], y))
            top = bot = max((zt - zb) / 2, 0.02)
            zc = (zt + zb) / 2
        x = F.x(y)
        if "zch" in s:       # 옆 모서리(차인) 높이까지 주면 어깨 단면
            zc = F.d(interp(s["zch"], y))
            k = min(max((y - 30) / 60, 0.0), 1.0)
            keel = None
            if "keel" in s:
                ka, kb, kc, kd, kw = s["keel"]      # y: 시작 · 완전 · 완전 끝 · 끝, 반폭 px
                m = min(max((y - ka) / (kb - ka), 0.0), 1.0) * min(max((kd - y) / (kd - kc), 0.0), 1.0)
                keel = (F.d(kw) / w, m) if m > 0 else None
            rings.append([Vector((x, py, pz + zc)) for py, pz in
                          shoulder_section(w, max(zt - zc, 0.01), max(zc - zb, 0.01), k * k * (3 - 2 * k), belly=s.get("belly"), keel=keel, bexp=s.get("bell", 1.25))])
            continue
        rings.append([Vector((x, py, pz + zc)) for py, pz in SECTION(w, top, bot, seg, chine=chine)])
    nose_acc = s.get("nose_acc", 0.0)
    if nose_acc > 0:
        k = next(i for i, t in enumerate(ts) if t >= nose_acc)
        ring_loft(bm, rings[:k + 1], ACCENT, cap0=True, cap1=False)
        ring_loft(bm, rings[k:], BODY, cap0=False, cap1=True)
    else:
        ring_loft(bm, rings, BODY)

    def fus_top(y):
        return top_at(s, F, y)

    # ── 캐노피 ──
    cy, cw, cl = s["can"]
    cseg = 8 if s.get("facet") else 18
    crings = []
    for i in range(13):
        u = i / 12
        x, w, base_z, h = canopy_ring(s, F, u)
        crings.append([Vector((x, w * math.cos(math.pi * j / (cseg - 1)), base_z + h * math.sin(math.pi * j / (cseg - 1))))
                       for j in range(cseg)])
    ring_loft(bm, crings, CANOPY, smooth=not s.get("facet"))

    # ── 흡입구 ──
    intake = s.get("intake")
    if intake == "side":
        y_front = cy + cl * 0.7
        y_back = y_front + (F.y1 - F.y0) * 0.38
        x0, x1 = F.x(y_front), F.x(y_back)
        wf = F.d(interp(fus, y_front))
        hgt = R * 0.62
        wid = R * 0.4
        for side in (1, -1):
            yc = side * (wf * 0.8 + wid * 0.45)
            def rect(x, scale, zc=-R * 0.05, rake=0.0):
                # 위가 넓은 사다리꼴 · 앞면은 위가 앞으로 기울어짐
                return [Vector((x + rake * (dz + 0.5), yc + side * wid * scale * dy * (1.1 if dz > 0 else 0.8), zc + hgt * scale * dz))
                        for dy, dz in ((-0.5, -0.5), (0.5, -0.5), (0.5, 0.5), (-0.5, 0.5))]
            fs = ring_loft(bm, [rect(x0, 1.0, rake=INTAKE_RAKE), rect(x0 - 1.2, 0.98), rect((x0 + x1) / 2, 0.85), rect(x1, 0.35)], BODY, cap0=False, cap1=True, smooth=False)
            if side < 0:
                for f in fs:
                    f.normal_flip()
            fs = ring_loft(bm, [rect(x0, 1.0, rake=INTAKE_RAKE), rect(x0 - 0.06, 0.8, rake=INTAKE_RAKE)], METAL, cap0=False, cap1=True, smooth=False)
            if side < 0:
                for f in fs:
                    f.normal_flip()
    elif intake == "chin":
        y_front = cy + cl * 1.1
        x0, x1 = F.x(y_front), F.x(y_front + 60)
        wf = F.d(interp(fus, y_front))
        def rect(x, sc):
            return [Vector((x, wf * 0.75 * sc * dy, -wf * s["hB"] * 0.85 - R * 0.35 * sc * (dz + 0.5)))
                    for dy, dz in ((-1, -0.5), (1, -0.5), (1, 0.5), (-1, 0.5))]
        ring_loft(bm, [rect(x0, 1.0), rect((x0 + x1) / 2, 0.85), rect(x1, 0.2)], BODY, cap0=False, cap1=True, smooth=False)
        ring_loft(bm, [rect(x0, 1.0), rect(x0 - 0.05, 0.8)], METAL, cap0=False, cap1=True, smooth=False)

    # ── 수평면 (주익·수평미익·카나드) ──
    for i, (pts, tc, zr, acc) in enumerate(s["surf"]):
        poly = [(F.d(dx), F.x(y)) for dx, y in pts]
        z = zr * R
        root = 0.0 if s.get("flying_wing") and i == 0 else R * 0.3
        dr = math.radians(s.get("droop", 0.0)) if i == 0 else 0.0      # 주익 하반각
        surface(bm, poly, tc, Vector((0, 0, z)), Vector((0, math.cos(dr), -math.sin(dr))), Vector((0, math.sin(dr), math.cos(dr))), accent_from=acc,
                root_s=None if s.get("flying_wing") else root)

    # ── 엔진 포드·나셀 ──
    for dx, py, pw, pl, zr in s.get("pods", []):
        for side in (1, -1):
            body_of_rev(bm, F.x(py), side * F.d(dx), zr * R, F.d(pl), F.d(pw), BODY, tail=0.8)
            if zr > 0.5:   # 등 위 포드는 받침대
                ring_loft(bm, [[Vector((F.x(py) + a, side * F.d(dx) * b, zr * R * c)) for a, b, c in
                                ((1.2, 0.55, 0.0), (1.2, 0.75, 0.0), (1.2, 0.75, 0.8), (1.2, 0.55, 0.8))],
                               [Vector((F.x(py) - 1.4, side * F.d(dx) * b, zr * R * c)) for b, c in
                                ((0.55, 0.0), (0.75, 0.0), (0.75, 0.8), (0.55, 0.8))]], BODY, smooth=False)

    # ── 수직미익 ──
    for dx, cant, rle, rte, tle, tte, h, zb in s.get("fins", []):
        a = math.radians(cant)
        d = Vector((0, math.sin(a), math.cos(a)))
        n = Vector((0, math.cos(a), -math.sin(a)))
        poly = [(0.0, F.x(rle)), (h, F.x(tle)), (h, F.x(tte)), (0.0, F.x(rte))]
        surface(bm, poly, 0.07, Vector((0, F.d(dx), zb * R)), d, n, accent_from=0.72, mat=WING, mirror=False,
                root_s=-0.25)

    # ── 노즐 ──
    xn = F.x(s["nozy"])
    for dx, zr, r in s["noz"]:
        nozzle(bm, xn, F.d(dx), zr * R, r, square=s.get("square_noz", False))

    # ── 미사일 ──
    for dx, py, ln, zr in s.get("missiles", []):
        for side in ((1, -1) if dx > 0 else (1,)):
            y = side * F.d(dx)
            xc = F.x(py) - ln / 2
            body_of_rev(bm, xc, y, zr * R, ln / 2, 0.11, WING, seg=10, tail=1.0, nose=0.18)
            body_of_rev(bm, xc + ln / 2 - 0.25, y, zr * R, 0.25, 0.112, ACCENT, seg=10, tail=1.0, nose=0.9)
    return F, R


# ─────────────────────────────────────────────────────────────
# 장면·내보내기·미리보기
# ─────────────────────────────────────────────────────────────

def hexrgb(h):
    c = [int(h[i:i + 2], 16) / 255 for i in (0, 2, 4)]
    return [x / 12.92 if x <= 0.04045 else ((x + 0.055) / 1.055) ** 2.4 for x in c] + [1.0]


def make_materials(sid):
    for m in list(bpy.data.materials):
        bpy.data.materials.remove(m)
    base, wing, acc = COLORS[sid]
    spec = {"Body": (hexrgb(base), 0.42, 0.15), "Wing": (hexrgb(wing), 0.45, 0.15), "Accent": (hexrgb(acc), 0.38, 0.1),
            "Canopy": ([0.03, 0.05, 0.08, 1], 0.05, 0.6), "Metal": ([0.05, 0.05, 0.055, 1], 0.35, 0.9)}
    mats = []
    for name in SLOTS:
        m = bpy.data.materials.new(name)
        m.use_nodes = True
        col, rough, metal = spec[name]
        m.diffuse_color = col
        bsdf = m.node_tree.nodes.get("Principled BSDF")
        if bsdf:
            bsdf.inputs["Base Color"].default_value = col
            bsdf.inputs["Roughness"].default_value = rough
            bsdf.inputs["Metallic"].default_value = metal
            if name == "Canopy":
                bsdf.inputs["Coat Weight"].default_value = 1.0
        mats.append(m)
    return mats


def to_object(name, bm, mats):
    bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=0.0005)
    bmesh.ops.triangulate(bm, faces=[f for f in bm.faces if len(f.verts) > 4])
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    uv = bm.loops.layers.uv.new("UVMap")
    for f in bm.faces:
        for l in f.loops:
            co = l.vert.co
            l[uv].uv = (co.x * 0.1, co.y * 0.1 + co.z * 0.1)
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me)
    bm.free()
    obj = bpy.data.objects.new(name, me)
    for m in mats:
        obj.data.materials.append(m)
    bpy.context.scene.collection.objects.link(obj)
    return obj


def clear():
    for o in list(bpy.data.objects):
        bpy.data.objects.remove(o, do_unlink=True)
    for me in list(bpy.data.meshes):
        bpy.data.meshes.remove(me)


def setup_render(res=(1600, 1000), samples=32):
    sc = bpy.context.scene
    sc.render.engine = "CYCLES"
    sc.cycles.device = "CPU"
    sc.cycles.samples = samples
    try:
        sc.cycles.use_denoising = True
    except Exception:
        pass
    sc.render.resolution_x, sc.render.resolution_y = res
    sc.render.film_transparent = False
    sc.view_settings.view_transform = "AgX"
    w = bpy.data.worlds.new("Sky")
    w.use_nodes = True
    bg = w.node_tree.nodes["Background"]
    bg.inputs[0].default_value = (0.32, 0.4, 0.5, 1)
    bg.inputs[1].default_value = 0.55
    sc.world = w
    for (rx, rz, e) in ((50, 35, 3.2), (65, 200, 1.1)):
        ld = bpy.data.lights.new("Sun", "SUN")
        ld.energy = e
        ld.angle = math.radians(8)
        lo = bpy.data.objects.new("Sun", ld)
        lo.rotation_euler = (math.radians(rx), 0, math.radians(rz))
        sc.collection.objects.link(lo)
    # 바닥 (그림자 받이)
    bm = bmesh.new()
    bmesh.ops.create_grid(bm, x_segments=1, y_segments=1, size=400)
    me = bpy.data.meshes.new("Ground")
    bm.to_mesh(me)
    g = bpy.data.objects.new("Ground", me)
    g.location.z = -3.2
    gm = bpy.data.materials.new("GroundMat")
    gm.use_nodes = True
    gm.node_tree.nodes["Principled BSDF"].inputs["Base Color"].default_value = (0.09, 0.11, 0.14, 1)
    gm.node_tree.nodes["Principled BSDF"].inputs["Roughness"].default_value = 0.9
    g.data.materials.append(gm)
    sc.collection.objects.link(g)


def camera(loc, target, lens=50):
    sc = bpy.context.scene
    cam = bpy.data.objects.new("Cam", bpy.data.cameras.new("Cam"))
    sc.collection.objects.link(cam)
    cam.location = loc
    d = Vector(target) - Vector(loc)
    cam.rotation_euler = d.to_track_quat("-Z", "Y").to_euler()
    cam.data.lens = lens
    cam.data.clip_end = 2000
    sc.camera = cam
    return cam


def export(o, out):
    bpy.ops.object.select_all(action="DESELECT")
    o.select_set(True)
    bpy.context.view_layer.objects.active = o
    o.scale = (EXPORT_SCALE,) * 3
    bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
    bpy.ops.export_scene.fbx(filepath=os.path.join(out, o.name + ".fbx"), use_selection=True, apply_unit_scale=True,
                             apply_scale_options="FBX_SCALE_UNITS", axis_forward="-Y", axis_up="Z",
                             mesh_smooth_type="FACE", add_leaf_bones=False, bake_space_transform=True,
                             use_mesh_modifiers=True)


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    flags = [a for a in argv if a.startswith("--")]
    argv = [a for a in argv if not a.startswith("--")]
    out = argv[0] if argv else os.path.join(os.path.dirname(__file__), "..", "..", "SourceArt", "Aircraft")
    only = argv[1].split(",") if len(argv) > 1 and argv[1] else None
    render = "--render" in flags
    os.makedirs(out, exist_ok=True)
    clear()
    for sid in SPEC:
        if only and sid not in only:
            continue
        clear()
        mats = make_materials(sid)
        bm = bmesh.new()
        build(bm, sid)
        o = to_object("SM_FPG_AC_" + sid, bm, mats)
        # 날카로운 모서리(익형 뒷전·흡입구)는 각지게
        o.data.set_sharp_from_angle(angle=math.radians(50))
        export(o, out)
        print("FPG aircraft:", o.name, "tris", sum(len(p.vertices) - 2 for p in o.data.polygons),
              "size(m)", tuple(round(v, 2) for v in o.dimensions))
        if render:
            for ob in list(bpy.data.objects):
                if ob is not o:
                    bpy.data.objects.remove(ob, do_unlink=True)
            setup_render()
            Lm = max(o.dimensions.x, o.dimensions.y * 1.2)
            camera((Lm * 0.95, -Lm * 1.05, Lm * 0.55), (0, 0, -0.2), lens=50)
            bpy.context.scene.render.filepath = os.path.join(out, f"_preview_{sid}.png")
            bpy.ops.render.render(write_still=True)
    print("FPG aircraft: all done")


if not os.environ.get("FPG_AIRCRAFT_NO_MAIN"):
    main()
