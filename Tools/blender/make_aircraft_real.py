"""
FPG 전투기 실사화 패스 (Blender 5.x).

make_aircraft.py 로 만든 기본 형상에
  1) 작은 형상 디테일 (피토관, 캐노피 프레임, 안테나)
  2) UV 펼치기
  3) 절차 셰이더 (패널 라인·패널별 톤 차이·AO 오염·공기 흐름 얼룩)를 굽기
     → BaseColor / Roughness / Normal 2048 텍스처
를 더해 GLB(웹 미리보기)와 FBX+텍스처(언리얼)로 내보냅니다.

실행 (D-38):
  Tools/blender/make_aircraft.ps1 -Real                         ← 보통은 이것 (Blender 배경 실행 + 언리얼 임포트)
  blender -b --factory-startup -P make_aircraft_real.py -- <출력폴더> [ID,ID] [--glb] [--render]
  python make_aircraft_real.py <출력폴더> [ID,ID] [--glb] [--render]   (bpy 휠)
결과: <출력폴더>/SM_FPG_AC_<ID>.fbx (×0.7, make_aircraft.py 와 같은 축·단위) · <출력폴더>/Textures/T_FPG_AC_<ID>_*.png
      --glb 면 웹 3D 뷰어용 <출력폴더>/_web/<ID>.glb, --render 면 _web/_real_<ID>.png,
      --sheet 면 설계도풍 시트 _web/_sheet_<ID>.png (D-60)
노즐·날개 끝 값(FPGAircraftBody.cpp FModelFit)은 "FPG fit:" 줄로 출력합니다 — 형상을 바꾸면 그 표도 갱신하십시오.
게임 쪽 도장 밝기 기준(FPGAircraftBody::BakedColor)은 아래 STYLE_COLORS 와 같아야 합니다.
make_aircraft.py 를 모듈로 씁니다 (FPG_AIRCRAFT_NO_MAIN=1).
"""
import math
import os
import sys

os.environ["FPG_AIRCRAFT_NO_MAIN"] = "1"
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bpy
import bmesh
from mathutils import Vector, Matrix

import make_aircraft as A

TEX = 2048

# ─────────────── 참고 사진 반영 (2026-12-05 v2): 5세대 전투기 느낌 ───────────────
# 각진 차인(chine) 동체 · 낮고 긴 캐노피 · 기울어진 쌍수직꼬리 · 얇은 날개 · 회색 계열 저시인성 도장
STYLE_COLORS = {
    "AIRCRAFT_FALCON": ("9AA3AB", "8D969E", "2F96DA"), "AIRCRAFT_DART": ("A7ADB3", "989FA6", "E24A3B"),
    "AIRCRAFT_BASTION": ("6E7563", "646B59", "D9A441"), "AIRCRAFT_WHISPER": ("5D5F70", "545667", "B57BFF"),
    "AIRCRAFT_COMET": ("B4BCC2", "A5AEB5", "2EC4D6"), "AIRCRAFT_VEX": ("4A4E55", "41454C", "E5303D"),
    "AIRCRAFT_ZENITH": ("C3C7CC", "B5BABF", "C99A3A"), "AIRCRAFT_PHANTOM": ("2E3238", "33373D", "F2A93B"),
    "AIRCRAFT_ARSENAL": ("6B737B", "616970", "F2A93B"), "AIRCRAFT_RAPTOR": ("5E6B78", "56626E", "F2A93B"),
}
# ─── v4 마감 (D-60, 2026-12-09 대장 시안): 무광 건메탈 + 촘촘한 패널 라인 + 주황 정비 표식 ───
# 시안의 톤·마감만 가져옴 (실존 기체 형상·시안 속 문구는 쓰지 않음). 한 기체씩 확인받고 늘림 — V4 에 넣은 기체만 적용.
# (Body, Wing, Accent) sRGB — FPGAircraftBody.cpp BakedColor 표도 같이 바꿀 것.
V4 = {
    "AIRCRAFT_FALCON": ("4B525A", "434950", "2C3035"),   # Accent = 날개·꼬리 끝 짙은 차콜 (팀전엔 팀 색)
}
V4_MARK = (0.40, 0.12, 0.035)
V4_PICK = 0.965                   # 표식 칸 고르는 문턱 (높을수록 드묾)     # 주황 표식 (선형) — 건메탈 대비 밝기 비 q>1.9 라 게임 도장을 바꿔도 남음
STYLE_COLORS.update(V4)
FIN_CANT = {"AIRCRAFT_WHISPER": 24, "AIRCRAFT_VEX": 22, "AIRCRAFT_ARSENAL": 20, "AIRCRAFT_RAPTOR": 28}


def stealth_section(w, top, bot, seg=24, n=2.4, chine=False):
    """옆구리에 날카로운 차인, 위는 좁은 등뼈, 아래는 넓고 평평한 단면 (원점에서 방사형으로 샘플)."""
    poly = [(1.0, 0.0), (0.82, 0.38 * top / w), (0.42, 0.86 * top / w), (0.0, top / w),
            (-0.42, 0.86 * top / w), (-0.82, 0.38 * top / w), (-1.0, 0.0),
            (-0.86, -0.42 * bot / w), (-0.45, -0.92 * bot / w), (0.0, -bot / w),
            (0.45, -0.92 * bot / w), (0.86, -0.42 * bot / w)]
    pts = []
    for j in range(seg):
        a = 2 * math.pi * j / seg
        d = (math.cos(a), math.sin(a))
        best = None
        for i in range(len(poly)):
            (x0, y0), (x1, y1) = poly[i], poly[(i + 1) % len(poly)]
            ex, ey = x1 - x0, y1 - y0
            den = d[0] * ey - d[1] * ex
            if abs(den) < 1e-9:
                continue
            t = (x0 * ey - y0 * ex) / den
            u = (x0 * d[1] - y0 * d[0]) / den
            if t > 0 and -1e-6 <= u <= 1 + 1e-6 and (best is None or t < best):
                best = t
        r = best or 1.0
        # 각진 단면을 원래 둥근 단면과 80:20 으로 섞어 모서리만 살짝 부드럽게
        se = A.superellipse(w, top, bot, seg)[j]
        pts.append((0.8 * d[0] * r * w + 0.2 * se[0], 0.8 * d[1] * r * w + 0.2 * se[1]))
    return pts


GEN = {  # 세대별 느낌 (2026-12-05 사용자 확인): 실존 기체 복제가 아니라 특징만
    "AIRCRAFT_FALCON": "g4", "AIRCRAFT_VEX": "g4", "AIRCRAFT_ARSENAL": "g4",
    "AIRCRAFT_DART": "g45", "AIRCRAFT_WHISPER": "g45", "AIRCRAFT_COMET": "g45",
    "AIRCRAFT_RAPTOR": "g5", "AIRCRAFT_PHANTOM": "g5", "AIRCRAFT_ZENITH": "g5",
    "AIRCRAFT_BASTION": "atk",
}
GEN_STYLE = {   # 단면, 위·아래 높이 배율, 캐노피 (높이, 길이, 바닥), 날개 두께 배율
    "g4": dict(section="round", hT=0.9, hB=0.85, can=(1.15, 1.1, 0.78), tc=0.8),
    "g45": dict(section="mild", hT=0.85, hB=0.8, can=(1.0, 1.15, 0.8), tc=0.72),
    "g5": dict(section="stealth", hT=0.82, hB=0.72, can=(0.92, 1.2, 0.82), tc=0.7),
    "atk": dict(section="round", hT=0.92, hB=0.9, can=(1.2, 1.0, 0.75), tc=0.9),
}
# 형상 덧붙임 (캔버스 px 좌표)
EXTRA_SURF = {   # 날개 뿌리 앞 스트레이크(LERX)·카나드
    "AIRCRAFT_FALCON": [([(9, 64), (17, 94), (10, 98)], 0.03, -0.1, 1.0)],
    "AIRCRAFT_VEX": [([(14, 70), (22, 106), (18, 110)], 0.03, 0.05, 1.0)],
    "AIRCRAFT_RAPTOR": [([(12, 56), (24, 102), (22, 106)], 0.03, 0.05, 1.0)],
    "AIRCRAFT_COMET": [([(8, 58), (28, 72), (28, 78), (8, 78)], 0.05, 0.2, 1.0)],
}
SURF0 = {   # 주익 평면도 교체
    "AIRCRAFT_DART": [(10, 102), (58, 190), (58, 197), (10, 197)],     # 델타
}
FINS_OVERRIDE = {
    "AIRCRAFT_VEX": lambda f: [(dx, 0, *r) for dx, c, *r in f],         # 수직 쌍꼬리
    "AIRCRAFT_ARSENAL": lambda f: [(dx, 0, *r) for dx, c, *r in f],
    "AIRCRAFT_WHISPER": lambda f: [(dx, math.copysign(10, dx), *r) for dx, c, *r in f],
    "AIRCRAFT_RAPTOR": lambda f: [(dx, math.copysign(28, dx), *r) for dx, c, *r in f],
}
PODS_OVERRIDE = {
    "AIRCRAFT_COMET": [(44, 168, 6, 46, 0.0)],
    "AIRCRAFT_BASTION": [(22, 150, 7, 28, 0.95)],
}
STYLE_COLORS["AIRCRAFT_RAPTOR"] = ("4F5A66", "48525D", "F2A93B")


def mild_section(w, top, bot, seg=24, n=2.4, chine=False):
    a = stealth_section(w, top, bot, seg)
    b = A.superellipse(w, top, bot, seg)
    return [((x0 + x1) / 2, (y0 + y1) / 2) for (x0, y0), (x1, y1) in zip(a, b)]


SECTIONS = {"round": A.superellipse, "mild": mild_section, "stealth": stealth_section}


def apply_style():
    A.INTAKE_RAKE = 0.75
    A.COLORS.update(STYLE_COLORS)
    for sid, sp in A.SPEC.items():
        if sp.get("flying_wing"):
            continue
        g = GEN_STYLE[GEN[sid]]
        sp["hT"] *= g["hT"]
        sp["hB"] *= g["hB"]
        surf = list(sp["surf"])
        if sid in SURF0:
            pts, tc, zr, acc = surf[0]
            surf[0] = (SURF0[sid], tc, zr, acc)
        surf += EXTRA_SURF.get(sid, [])
        sp["surf"] = [(pts, tc * g["tc"], zr, acc) for pts, tc, zr, acc in surf]
        if sid in FINS_OVERRIDE:
            sp["fins"] = FINS_OVERRIDE[sid](sp["fins"])
        if sid in PODS_OVERRIDE:
            sp["pods"] = PODS_OVERRIDE[sid]


CAN_OVERRIDE = {"AIRCRAFT_SENTINEL": (1.05, 1.0, 0.74)}     # 낮고 긴, 몸에 녹아든 캐노피 (높이, 길이, 바닥)
ROUND_SECTION = {"AIRCRAFT_SENTINEL"}                        # 거의 타원 단면 (각 없음)


def set_gen(sid):
    g = GEN_STYLE[GEN[sid]]
    A.SECTION = SECTIONS[g["section"]]
    if sid in ROUND_SECTION:
        A.SECTION = lambda w, top, bot, seg=24, n=2.4, chine=False: A.superellipse(w, top, bot, seg, n=2.35)
    A.CANOPY_H, A.CANOPY_L, A.CANOPY_SEAT = CAN_OVERRIDE.get(sid, g["can"])


# ─── D-61 대장 시안 형상 (2026-12-10): 정찰기 SENTINEL 신규 · BULWARK 대형 폭격형 ───
# 대장 요청 "SENTINAL 전투기 이미지를 기준으로 똑같이", "BULWARK는 SKY-HAMMER 기준으로 똑같이".
# 시안 속 회사명·기체명 문구는 쓰지 않음. 절차 생성이라 비율·배치를 맞추는 수준.
# D-61 4차 (2026-12-10): 시안 측면도·상면도 윤곽을 재서 옮김 — 앞·가운데가 깊고 둥근 배, 뒤로 갈수록 얇아지는 꼬리,
# 뒤는 넓고 납작한 (렌즈형) 엔진부, 낮고 긴 캐노피. 시안 측면 1190px → 캔버스 216px (×0.18), 상면 540px → 216px (×0.4)
A.SPEC["AIRCRAFT_SENTINEL"] = dict(L=18.0, hT=1.0, hB=1.0, intake="none", nose_acc=0.0,
    # 5차 (대장 "전체적으로 검토", "위 날개 기준"): 시안 네 면을 다시 재서 전부 교체.
    # 윗선·아랫선은 측면도, 폭·날개·꼬리는 상면도, 단면(둥근 등 + 날개로 흘러내리는 어깨)은 정면·후면도 기준.
    fus=[(0, 8), (5.5, 24), (10, 40), (12.5, 56), (16, 72), (22, 88), (28, 108), (30, 135), (29, 165), (25, 190), (19, 212), (15, 226)],
    ztop=[(-4.6, 8), (1.0, 16), (6.0, 24), (14.0, 40), (19.4, 57), (23.0, 80), (24.2, 98), (22.6, 120), (17.0, 155), (13.5, 188), (11.5, 215), (10.5, 226)],
    zch=[(-5.0, 8), (-1.5, 30), (3.0, 60), (7.0, 95), (8.0, 130), (7.0, 175), (5.0, 226)],
    zbot=[(-5.4, 8), (-8.0, 16), (-9.6, 24), (-12.0, 45), (-16.5, 70), (-18.2, 90), (-15.8, 124), (-8.5, 151), (-4.0, 170), (-2.2, 188), (-1.2, 215), (-1.0, 226)],
    surf=[([(13, 81), (75, 171), (75, 184), (13, 200)], 0.05, 0.36, 0.92),        # 후퇴 주익
          ([(15, 197), (45, 213), (47, 229), (15, 223)], 0.05, 0.18, 1.0),         # 수평미익
          ([(13, 78), (39, 108), (39, 113), (13, 101)], 0.05, 0.12, 1.0)],         # 앞날개
    sharp_plan=True, droop=4.0, can=(42, 8, 19), can_up=1.2,
    fins=[(15, 0, 188, 216, 213, 226, 2.0, 0.22), (-15, 0, 188, 216, 213, 226, 2.0, 0.22)],
    pods=[],
    noz=[(7, 0.16, 0.45), (-7, 0.16, 0.45)], nozy=235)
A.COLORS["AIRCRAFT_SENTINEL"] = ("4B525A", "434950", "2C3035")
A.NAMES["AIRCRAFT_SENTINEL"] = "SENTINEL"
GEN["AIRCRAFT_SENTINEL"] = "g4"
FIN_CANT["AIRCRAFT_SENTINEL"] = 20
FINS_OVERRIDE["AIRCRAFT_SENTINEL"] = lambda f: [(dx, math.copysign(32, dx), *r) for dx, c, *r in f]

# D-61 6차 (2026-12-10, 대장 "HALCYON은 이 이미지대로"): 쌍발·쌍수직꼬리·각진 흡입구·앞날개·날개 아래 미사일 4발.
# 시안 측면 590px · 상면 540px → 캔버스 218px. 시안 속 회사명·기체명·국적 표식은 쓰지 않음.
A.SPEC["AIRCRAFT_FALCON"] = dict(L=15.0, hT=1.0, hB=1.0, intake="none", nose_acc=0.0,
    fus=[(0, 8), (4.5, 22), (8.5, 42), (11.5, 62), (14.5, 80), (18, 92), (24, 106), (29, 125), (30, 145), (30, 170), (27, 192), (21, 212), (18, 226)],
    ztop=[(-4.2, 8), (2.6, 26), (7.0, 41), (12.0, 52), (15.6, 63), (16.3, 76), (14.4, 97), (12.0, 119), (9.4, 156), (7.8, 185), (6.0, 211), (4.5, 226)],
    zch=[(-4.7, 8), (-2.5, 35), (0.0, 75), (0.6, 110), (0.2, 150), (-0.8, 190), (-1.2, 226)],
    zbot=[(-5.2, 8), (-9.6, 26), (-12.6, 45), (-14.4, 71), (-15.0, 100), (-15.4, 137), (-13.0, 172), (-9.5, 198), (-6.5, 226)],
    belly=0.4, keel=(76, 84, 118, 146, 8.5), sharp_plan=True, droop=4.6, can=(62, 7.7, 21), can_up=1.2,
    surf=[([(18, 111), (78, 176), (75, 190), (36, 207), (18, 207)], 0.05, 0.1, 0.9),       # 주익
          ([(14, 188), (50, 227), (47, 240), (25, 246), (14, 238)], 0.05, -0.04, 1.0),       # 수평꼬리
          ([(13, 76), (41, 116), (40, 120), (13, 103)], 0.05, 0.02, 1.0)],                   # 앞날개
    fins=[(20, 32, 186, 222, 212, 232, 2.4, 0.02), (-20, -32, 186, 222, 212, 232, 2.4, 0.02)],
    pods=[], noz=[(9.7, -0.04, 0.40), (-9.7, -0.04, 0.40)], nozy=238)
EXTRA_SURF.pop("AIRCRAFT_FALCON", None)
# D-61 8차 (2026-12-10, 대장 "STILETTO도 참고해서 디자인을 수정"): 따로 준 시안 없음 — 세 기체의 문법(어깨 단면·각진 배·흡입구·쌍수직꼬리)을
# 고속 요격기에 맞춰 새로 설계. 바늘처럼 긴 기수, 길게 뻗는 앞전 + 단검형 꺾인 삼각익, 붙어 있는 쌍발. 수평꼬리 없음.
A.SPEC["AIRCRAFT_DART"] = dict(L=17.0, hT=1.0, hB=1.0, intake="none", nose_acc=0.0,
    fus=[(0, 8), (3, 22), (5.5, 42), (8, 62), (10.5, 82), (13, 98), (17, 116), (20, 140), (20, 175), (17.5, 205), (14, 226)],
    ztop=[(-2.6, 8), (1.2, 28), (4.2, 46), (8.2, 58), (11.2, 71), (11.6, 84), (10.2, 108), (9.2, 140), (8.2, 175), (6.8, 205), (5.6, 226)],
    zch=[(-3.0, 8), (-1.6, 35), (0.0, 75), (0.4, 115), (0.2, 160), (-0.2, 200), (-0.4, 226)],
    zbot=[(-3.4, 8), (-6.2, 28), (-8.4, 50), (-10.0, 80), (-11.2, 110), (-11.4, 145), (-10.0, 180), (-7.6, 206), (-6.0, 226)],
    belly=0.42, bell=1.1, keel=(88, 96, 126, 152, 6.5), sharp_plan=True, droop=3.0, can=(66, 5.4, 20), can_up=1.0,
    surf=[([(8, 84), (19, 122), (30, 146), (62, 196), (60, 208), (34, 214), (8, 218)], 0.042, 0.06, 0.9),   # 단검형 꺾인 삼각익
          ([(8, 70), (30, 96), (30, 101), (8, 88)], 0.045, 0.14, 1.0)],                                      # 앞날개
    fins=[(13.5, 24, 178, 221, 214, 231, 2.35, 0.05), (-13.5, -24, 178, 221, 214, 231, 2.35, 0.05)],
    pods=[], noz=[(6.6, 0.0, 0.44), (-6.6, 0.0, 0.44)], nozy=237)
for _t in (EXTRA_SURF, SURF0, FINS_OVERRIDE, PODS_OVERRIDE):
    _t.pop("AIRCRAFT_DART", None)
V4["AIRCRAFT_DART"] = ("535A62", "474D55", "2C3035")
# D-61 7차 (2026-12-10, 대장 "BULWARK은 이걸로"): 정면·측면·후면 기준 (상면·하면 시안에는 SENTINEL 프롭이 섞여 있어 평면 윤곽만 참고).
A.SPEC["AIRCRAFT_BASTION"] = dict(L=19.0, hT=1.0, hB=1.0, intake="none", nose_acc=0.0,
    fus=[(0, 8), (6, 22), (10.5, 40), (15, 58), (21, 76), (29, 94), (36, 112), (40, 135), (40, 165), (35, 190), (28, 212), (23, 226)],
    ztop=[(-4.2, 8), (4.4, 25), (8.8, 35), (11.4, 46), (12.6, 62), (12.4, 95), (11.5, 130), (10.0, 172), (7.5, 196), (4.0, 226)],
    zch=[(-4.7, 8), (-2.0, 35), (0.0, 70), (0.6, 110), (0.2, 150), (-0.6, 190), (-1.0, 226)],
    zbot=[(-5.3, 8), (-10.5, 25), (-13.6, 38), (-15.2, 62), (-17.0, 82), (-19.2, 117), (-18.0, 147), (-13.0, 172), (-8.0, 196), (-5.0, 226)],
    belly=0.42, bell=0.9, glow=[(27, 172, 11.0, 0.46)], sharp_plan=True, droop=5.5, can=(39, 6.5, 15), can_up=0.8,
    surf=[([(22, 93), (92, 176), (92, 187), (60, 191), (22, 204)], 0.055, 0.04, 0.93),     # 주익
          ([(20, 196), (48, 214), (51, 230), (36, 234), (20, 224)], 0.05, -0.02, 1.0),       # 수평꼬리
          ([(14, 76), (44, 110), (44, 116), (14, 104)], 0.05, 0.0, 1.0)],                    # 앞날개
    fins=[(26, 0, 188, 224, 217, 235, 2.6, 0.0), (-26, 0, 188, 224, 217, 235, 2.6, 0.0)],
    pods=[], noz=[(17.5, -0.02, 0.33), (-17.5, -0.02, 0.33), (8, -0.02, 0.33), (-8, -0.02, 0.33)], nozy=235)   # 4발 노즐
GEN["AIRCRAFT_BASTION"] = "g5"
FIN_CANT["AIRCRAFT_BASTION"] = 40
FINS_OVERRIDE["AIRCRAFT_BASTION"] = lambda f: [(dx, math.copysign(40, dx), *r) for dx, c, *r in f]
PODS_OVERRIDE.pop("AIRCRAFT_BASTION", None)
# D-61 9차 (2026-12-10, 대장 "나머지들도 디자인 개선해줘"): 나머지 일곱 기체. 따로 준 시안 없음 — 같은 문법에 역할별 실루엣 하나씩.
_base = dict(hT=1.0, hB=1.0, intake="none", nose_acc=0.0, sharp_plan=True, pods=[])
# MANTIS (선회): 전진익 + 낫 같은 큰 앞날개, 굽은 등
A.SPEC["AIRCRAFT_WHISPER"] = dict(_base, L=15.0,
    fus=[(0, 8), (3.8, 22), (6.8, 42), (9, 62), (11.5, 80), (16, 98), (21, 118), (24, 145), (24, 175), (20, 205), (15, 226)],
    ztop=[(-5.0, 8), (0.5, 26), (6.0, 42), (12.6, 56), (16.0, 70), (16.6, 86), (14.6, 112), (11.0, 148), (8.6, 185), (5.4, 226)],
    zch=[(-5.4, 8), (-3.0, 32), (0.0, 72), (1.0, 110), (0.6, 160), (0.0, 226)],
    zbot=[(-5.8, 8), (-9.4, 26), (-11.6, 46), (-12.4, 78), (-12.8, 115), (-12.0, 150), (-9.6, 185), (-5.6, 226)],
    belly=0.42, bell=1.05, keel=(76, 84, 118, 146, 7.5), droop=-3.0, can=(63, 6.4, 18), can_up=1.2,
    surf=[([(12, 104), (27, 134), (84, 106), (86, 117), (34, 188), (12, 196)], 0.05, 0.06, 0.9),
          ([(9, 70), (44, 88), (52, 104), (43, 102), (9, 96)], 0.045, 0.16, 1.0),
          ([(14, 192), (36, 216), (35, 226), (14, 222)], 0.05, -0.02, 1.0)],
    fins=[(16, 28, 178, 216, 210, 226, 2.1, 0.04), (-16, -28, 178, 216, 210, 226, 2.1, 0.04)],
    noz=[(7.6, -0.02, 0.36), (-7.6, -0.02, 0.36)], nozy=236)
# NOVA (부스트): 화살촉 삼각익 + 날개 가운데 대형 부스터 2기 + 중앙 엔진
A.SPEC["AIRCRAFT_COMET"] = dict(_base, L=17.0,
    fus=[(0, 8), (3.4, 24), (6, 44), (8.4, 66), (11, 92), (13.5, 120), (14.5, 150), (14, 185), (11.5, 210), (9.5, 226)],
    ztop=[(-2.4, 8), (2.0, 26), (6.4, 42), (10.8, 56), (12.2, 70), (11.4, 92), (10.0, 130), (9.2, 175), (7.6, 226)],
    zch=[(-2.8, 8), (-1.0, 36), (0.0, 80), (0.0, 226)],
    zbot=[(-3.2, 8), (-6.0, 26), (-8.0, 50), (-9.2, 90), (-9.6, 140), (-8.8, 185), (-7.2, 226)],
    belly=0.45, bell=1.05, droop=2.0, can=(58, 5.4, 18), can_up=1.0, glow=[(33, 210, 0.4, 0.53)],
    surf=[([(5, 52), (13, 96), (33, 128), (70, 186), (70, 200), (48, 208), (40, 198), (5, 198)], 0.042, 0.0, 0.9)],
    fins=[(33, 14, 170, 206, 200, 216, 2.2, 0.55), (-33, -14, 170, 206, 200, 216, 2.2, 0.55)],
    noz=[(0, 0.0, 0.50)], nozy=236)
# BRAVADO (돌격): 두꺼운 어깨, 넓은 흡입구, 기수 양옆 기관포, 짧고 굵은 사다리꼴 날개
A.SPEC["AIRCRAFT_VEX"] = dict(_base, L=15.5,
    fus=[(0, 8), (6, 18), (10, 36), (13, 56), (16.5, 76), (24, 92), (31, 108), (33, 130), (32, 170), (28, 200), (21, 226)],
    ztop=[(-5.0, 8), (2.0, 20), (7.0, 36), (13.0, 50), (17.4, 64), (18.0, 80), (16.0, 108), (13.4, 145), (10.6, 185), (6.4, 226)],
    zch=[(-5.6, 8), (-3.0, 30), (0.0, 68), (1.2, 105), (0.8, 165), (0.0, 226)],
    zbot=[(-6.4, 8), (-11.6, 24), (-14.6, 44), (-16.0, 75), (-16.4, 115), (-15.4, 155), (-11.6, 195), (-7.0, 226)],
    belly=0.45, bell=1.0, keel=(74, 82, 116, 142, 9.0), droop=4.0, can=(61, 7.4, 18), can_up=1.3,
    surf=[([(14, 72), (24, 98), (72, 138), (74, 172), (34, 186), (14, 186)], 0.06, 0.08, 0.88),
          ([(16, 188), (47, 206), (48, 226), (16, 226)], 0.05, -0.02, 1.0)],
    fins=[(23, 16, 170, 214, 200, 222, 2.5, 0.06), (-23, -16, 170, 214, 200, 222, 2.5, 0.06)],
    noz=[(10.5, -0.02, 0.47), (-10.5, -0.02, 0.47)], nozy=237)
# SOLSTICE (고고도): 아주 길고 가는 날개 + 끝 윙렛, 나비꼬리, 단발
A.SPEC["AIRCRAFT_ZENITH"] = dict(_base, L=15.0,
    fus=[(0, 8), (4, 20), (7, 40), (9, 62), (11, 84), (14, 102), (16, 120), (16, 145), (13, 175), (10.5, 205), (9, 226)],
    ztop=[(-3.0, 8), (3.0, 24), (7.6, 38), (12.4, 50), (14.4, 64), (14.0, 84), (12.8, 115), (11.4, 150), (9.6, 190), (7.6, 226)],
    zch=[(-3.6, 8), (-1.0, 34), (1.0, 76), (2.0, 115), (1.4, 170), (0.4, 226)],
    zbot=[(-4.4, 8), (-8.6, 24), (-10.6, 44), (-11.4, 80), (-11.4, 120), (-9.8, 160), (-7.8, 195), (-6.8, 226)],
    belly=0.45, bell=1.05, keel=(84, 92, 116, 140, 6.5), droop=-3.0, can=(57, 6.2, 18), can_up=1.1,
    surf=[([(8, 92), (20, 108), (112, 146), (112, 154), (40, 141), (8, 148)], 0.06, 0.16, 0.93)],
    fins=[(8, 42, 184, 220, 214, 230, 2.7, 0.12), (-8, -42, 184, 220, 214, 230, 2.7, 0.12),
          (111.5, 18, 146, 154, 155, 160, 0.75, 0.52), (-111.5, -18, 146, 154, 155, 160, 0.75, 0.52)],
    noz=[(0, 0.0, 0.46)], nozy=236)
# NOCTURNE (전익 스텔스): 꼬리 없는 W 뒷전 박쥐 날개, 등 위 흡입구, 납작한 노즐
A.SPEC["AIRCRAFT_PHANTOM"] = dict(_base, L=11.0,
    fus=[(0, 8), (8, 20), (17, 38), (26, 60), (34, 84), (39, 108), (39, 130), (33, 155), (24, 180)],
    ztop=[(-0.6, 8), (3.4, 22), (8.4, 36), (12.4, 50), (13.8, 66), (12.8, 90), (10.8, 120), (6.6, 152), (2.0, 180)],
    zch=[(-0.8, 8), (0.0, 50), (0.0, 180)],
    zbot=[(-1.2, 8), (-4.2, 24), (-6.6, 50), (-7.6, 85), (-6.8, 120), (-4.0, 155), (-1.6, 180)],
    belly=0.5, bell=0.95, droop=1.5, can=(51, 7.0, 16), can_up=0.8, square_noz=True,
    surf=[([(10, 22), (38, 66), (116, 150), (110, 164), (84, 150), (58, 172), (36, 154), (10, 178)], 0.06, 0.0, 0.93)],
    fins=[], noz=[(10, 0.045, 0.30), (-10, 0.045, 0.30)], nozy=178)
# WARDEN (미사일 캐리어): 넓고 두꺼운 상자형 동체, 복좌, 날개·몸통에 미사일 10발
A.SPEC["AIRCRAFT_ARSENAL"] = dict(_base, L=17.5,
    fus=[(0, 8), (6, 20), (10, 40), (13, 62), (17, 80), (26, 94), (33, 108), (35, 130), (35, 175), (32, 205), (26, 226)],
    ztop=[(-3.6, 8), (3.0, 22), (8.0, 36), (13.4, 48), (16.4, 60), (16.8, 84), (15.0, 112), (13.4, 150), (11.0, 190), (7.4, 226)],
    zch=[(-4.2, 8), (-2.0, 32), (0.0, 72), (1.6, 108), (1.4, 175), (0.4, 226)],
    zbot=[(-5.0, 8), (-10.0, 24), (-12.8, 44), (-14.4, 75), (-15.4, 115), (-15.0, 160), (-11.4, 200), (-7.6, 226)],
    belly=0.6, bell=1.45, keel=(78, 86, 120, 146, 10.0), droop=4.0, can=(62, 6.8, 24), can_up=1.2,
    surf=[([(18, 84), (34, 112), (90, 158), (90, 176), (36, 190), (18, 190)], 0.06, 0.1, 0.9),
          ([(20, 194), (56, 214), (56, 232), (20, 228)], 0.05, -0.02, 1.0)],
    fins=[(28, 10, 174, 218, 206, 228, 2.6, 0.06), (-28, -10, 174, 218, 206, 228, 2.6, 0.06)],
    noz=[(15, -0.02, 0.52), (-15, -0.02, 0.52)], nozy=237)
# SERAPH (제공): 여섯 날개 — 앞날개·낫형 주익·크게 벌린 꼬리 + 배 아래 작은 핀, 납작한 노즐
A.SPEC["AIRCRAFT_RAPTOR"] = dict(_base, L=16.5,
    fus=[(0, 8), (5, 22), (9, 42), (12, 62), (15.5, 82), (21, 100), (26, 120), (28, 145), (27, 175), (23, 202), (17, 226)],
    ztop=[(-3.0, 8), (2.6, 24), (7.0, 40), (12.0, 54), (14.6, 68), (14.4, 86), (12.4, 115), (10.0, 155), (7.8, 190), (4.6, 226)],
    zch=[(-3.4, 8), (-1.2, 36), (0.4, 78), (0.8, 115), (0.4, 170), (0.0, 226)],
    zbot=[(-3.8, 8), (-7.6, 26), (-10.4, 48), (-12.4, 80), (-13.2, 118), (-12.2, 155), (-8.8, 192), (-5.0, 226)],
    belly=0.4, bell=0.95, keel=(80, 88, 120, 148, 8.0), droop=3.5, can=(62, 6.6, 20), can_up=1.1, square_noz=True,
    surf=[([(12, 78), (24, 112), (48, 138), (82, 190), (80, 198), (52, 182), (30, 200), (12, 200)], 0.045, 0.06, 0.9),
          ([(11, 70), (40, 102), (39, 107), (11, 94)], 0.045, 0.12, 1.0)],
    fins=[(19, 46, 182, 222, 222, 238, 3.0, 0.02), (-19, -46, 182, 222, 222, 238, 3.0, 0.02),
          (15, 152, 186, 212, 206, 216, 0.95, -0.2), (-15, -152, 186, 212, 206, 216, 0.95, -0.2)],
    noz=[(8.6, -0.02, 0.40), (-8.6, -0.02, 0.40)], nozy=235)
for _s in ("AIRCRAFT_WHISPER", "AIRCRAFT_COMET", "AIRCRAFT_VEX", "AIRCRAFT_ZENITH", "AIRCRAFT_PHANTOM", "AIRCRAFT_ARSENAL", "AIRCRAFT_RAPTOR"):
    for _t in (EXTRA_SURF, SURF0, FINS_OVERRIDE, PODS_OVERRIDE):
        _t.pop(_s, None)
V4.update({"AIRCRAFT_WHISPER": ("474E55", "3F454C", "2C3035"), "AIRCRAFT_COMET": ("566069", "4A525A", "2C3035"),
           "AIRCRAFT_VEX": ("454A50", "3D4247", "2A2D31"), "AIRCRAFT_ZENITH": ("5C656D", "505860", "2C3035"),
           "AIRCRAFT_PHANTOM": ("363B41", "30353A", "24272B"), "AIRCRAFT_ARSENAL": ("50565A", "474D51", "2C3035"),
           "AIRCRAFT_RAPTOR": ("4A535D", "414A53", "2C3035")})
V4["AIRCRAFT_SENTINEL"] = ("4B525A", "434950", "2C3035")
V4["AIRCRAFT_BASTION"] = ("4E555C", "464C53", "2C3035")
STYLE_COLORS.update(V4)

# 형상 덧붙임 (캔버스 px): rotor (dx, y, 반지름 m, 날 수) · pod (dx, 앞 y, 뒤 y, 반지름 m, z×R) · bigm (dx, 앞 y, 길이 m, 반지름 m, z×R) · ball (y, z×R, 반지름 m)
EXTRA = {
    "AIRCRAFT_WHISPER": dict(duct=[((6.8, -2.4), (19.5, 0.4), (16.5, -9.6), (8.8, -11.0), 82, 156, 20)], hump=[(7.6, 156, 228, 5.6, -0.02)],
                             bigm=[(40, 124, 3.2, 0.12, -0.1)]),
    "AIRCRAFT_COMET": dict(pod=[(33, 112, 208, 0.80, -0.22)], hump=[(0, 165, 228, 7.4, 0.0)]),
    "AIRCRAFT_VEX": dict(duct=[((9.0, -2.4), (27.5, 0.8), (23.0, -12.6), (12.0, -14.4), 82, 158, 22)], hump=[(10.5, 154, 229, 7.2, -0.02)],
                         gun=[(10.6, 36, 66, 0.085, -3.2)], bigm=[(46, 128, 3.6, 0.17, -0.17)]),
    "AIRCRAFT_ZENITH": dict(duct=[((6.2, -1.2), (14.6, 1.4), (12.6, -7.6), (7.2, -9.0), 88, 150, 20)], hump=[(0, 170, 229, 7.0, 0.0)],
                            ball=[(30, -0.60, 0.26)]),
    "AIRCRAFT_PHANTOM": dict(duct=[((8.5, 12.0), (18.5, 8.8), (21.0, 2.5), (8.5, 3.0), 70, 138, 16)]),
    "AIRCRAFT_ARSENAL": dict(duct=[((10.0, -2.0), (30.0, 1.0), (26.5, -12.0), (12.5, -13.4), 84, 164, 22)], hump=[(15, 158, 229, 7.4, -0.02)],
                             bigm=[(46, 118, 4.4, 0.19, -0.19), (60, 128, 4.0, 0.17, -0.2), (75, 142, 3.4, 0.13, -0.2), (8, 104, 5.0, 0.2, -0.56), (19, 128, 4.4, 0.17, -0.52)]),
    "AIRCRAFT_RAPTOR": dict(duct=[((7.6, -2.2), (21.5, 0.6), (17.6, -10.0), (9.8, -11.4), 86, 160, 22)], hump=[(8.6, 158, 227, 6.0, -0.02)],
                            bigm=[(38, 134, 3.6, 0.14, -0.15)]),
    "AIRCRAFT_DART": dict(duct=[((6.4, -1.8), (15.8, 0.2), (13.6, -8.4), (7.4, -9.6), 96, 166, 20)],
                          hump=[(6.6, 160, 228, 5.6, 0.0)], bigm=[(27, 136, 3.4, 0.12, -0.16)]),
    "AIRCRAFT_FALCON": dict(duct=[((7.7, -2.6), (24.0, 0.6), (19.0, -11.2), (10.5, -12.6), 84, 160, 22)], hump=[(9.7, 152, 228, 6.4, -0.02), (0, 205, 240, 3.4, 0.0)],
                            bigm=[(50.5, 138, 4.0, 0.16, -0.20), (38, 130, 4.0, 0.16, -0.165)]),
    # D-61 5차: 시안 측면·후면·상면처럼 나셀을 세워(VTOL 자세) 로터가 위를 봄 — 나셀은 날개 중간, 바깥 날개가 그 너머로 이어짐
    "AIRCRAFT_SENTINEL": dict(tilt=[(48, 142, 2.75, 3)], ball=[(23, -0.33, 0.3)]),
    "AIRCRAFT_BASTION": dict(pod=[(27, 94, 172, 0.74, 0.2)],                             # 등 위 대형 엔진
                             duct=[((13.5, -4.5), (21.0, -3.0), (18.5, -12.5), (12.5, -14.5), 70, 112, 2)],   # 배 양옆 좁은 보조 흡입구
                             hump=[(17.5, 160, 226, 5.2, -0.02), (8, 160, 226, 5.2, -0.02)],
                             bigm=[(37, 88, 7.4, 0.36, -0.26), (55, 116, 5.6, 0.34, -0.28)]),
}

# ─── 검토안 (`--alt`, 2026-12-10 대장 "꼬리나 흡입구를 어떻게 다르게 할지 BEFORE & AFTER 로"): 실존 기체와 거리 벌리기 ───
# 확정 전이라 기본 형상은 그대로 두고 `--alt` 를 줄 때만 씀.
def apply_alt():
    # HALCYON (F-22 닮음): 동체 위 쌍꼬리·수평꼬리 → 날개 뒤 쌍꼬리(위아래로 뻗음), 옆구리 흡입구 → 어깨 위 흡입구, 사다리꼴 날개 → 꺾인 날개
    f = A.SPEC["AIRCRAFT_FALCON"]
    f.pop("keel")
    f["surf"] = [([(14, 92), (34, 134), (84, 172), (84, 184), (60, 190), (42, 208), (26, 198), (14, 208)], 0.05, 0.1, 0.93),
                 ([(11, 60), (43, 82), (45, 91), (11, 90)], 0.05, 0.06, 1.0)]
    f["fins"] = [(43, 16, 168, 206, 203, 220, 2.3, -0.06), (-43, -16, 168, 206, 203, 220, 2.3, -0.06),
                 (43, 164, 180, 206, 200, 212, 0.9, -0.06), (-43, -164, 180, 206, 200, 212, 0.9, -0.06)]
    EXTRA["AIRCRAFT_FALCON"] = dict(duct=[((8.0, 14.6), (19.5, 10.6), (22.5, 3.0), (8.0, 4.0), 92, 168, 18)],
                                    hump=[(9.7, 152, 228, 6.4, -0.02)],
                                    bigm=[(56, 142, 4.0, 0.16, -0.22), (31, 124, 4.0, 0.16, -0.16)])
    # NOVA (SR-71 닮음): 날개 가운데 원통 엔진 + 그 위 꼬리 → 동체에 붙인 쌍발 + 등 위 엔진(삼각 배치), 꼬리는 날개 끝으로
    n = A.SPEC["AIRCRAFT_COMET"]
    n["fus"] = [(0, 8), (3.4, 24), (6, 44), (8.4, 66), (12, 88), (18, 108), (22, 130), (22.5, 165), (20, 200), (17, 226)]
    n["keel"] = (80, 88, 120, 148, 7.0)
    n["bell"] = 0.95
    n["surf"] = [([(10, 84), (26, 118), (50, 140), (74, 190), (74, 206), (56, 198), (34, 214), (10, 206)], 0.042, 0.0, 0.92),
                 ([(8, 62), (30, 84), (30, 90), (8, 82)], 0.045, 0.14, 1.0)]
    n["fins"] = [(73, 20, 184, 208, 206, 220, 1.9, -0.06), (-73, -20, 184, 208, 206, 220, 1.9, -0.06),
                 (73, 160, 188, 208, 204, 213, 0.8, -0.06), (-73, -160, 188, 208, 204, 213, 0.8, -0.06)]
    n["noz"] = [(10.2, -0.02, 0.46), (-10.2, -0.02, 0.46)]
    n["glow"] = [(0, 218, 12.4, 0.44)]
    EXTRA["AIRCRAFT_COMET"] = dict(duct=[((7.4, -1.8), (21.0, 0.4), (17.6, -9.0), (9.0, -10.2), 88, 164, 22)],
                                   hump=[(10.2, 154, 228, 7.0, -0.02)], pod=[(0, 112, 216, 0.66, 0.42)])


if "--alt" in sys.argv:
    apply_alt()
apply_style()
OUT = "."


# ─────────────────────────────── 형상 디테일 ───────────────────────────────
def cyl(bm, p0, p1, r, mat, seg=10):
    d = (p1 - p0)
    t = d.orthogonal().normalized()
    b = d.cross(t).normalized()
    rings = []
    for p in (p0, p1):
        rings.append([p + (t * math.cos(2 * math.pi * j / seg) + b * math.sin(2 * math.pi * j / seg)) * r for j in range(seg)])
    A.ring_loft(bm, rings, mat)


def blade(bm, x, y, z, length, height, mat, down=False):
    """얇은 안테나 날 (사다리꼴)."""
    s = -1 if down else 1
    w = 0.025
    rings = []
    for dy in (-w, w):
        rings.append([Vector((x + length * 0.5, y + dy, z)), Vector((x - length * 0.5, y + dy, z)),
                      Vector((x - length * 0.5 + length * 0.15, y + dy, z + s * height)),
                      Vector((x + length * 0.5 - length * 0.55, y + dy, z + s * height))])
    A.ring_loft(bm, rings, mat, smooth=False)


def details(bm, sid, F, R):
    s = A.SPEC[sid]
    fus = s["fus"]
    # 피토관: 기수 끝에서 앞으로
    xn = F.x(F.y0)
    zn = (A.top_at(s, F, F.y0) - A.bot_at(s, F, F.y0)) / 2 if "ztop" in s else 0.0
    cyl(bm, Vector((xn + 0.05, 0, zn)), Vector((xn + 0.9, 0, zn)), 0.018, A.METAL, seg=8)
    cyl(bm, Vector((xn - 0.2, 0, zn)), Vector((xn + 0.1, 0, zn)), 0.045, A.METAL, seg=10)
    # 캐노피 프레임: 앞 유리와 뒤 캐노피 사이 아치 + 뒤끝 아치
    cy, cw, cl = s["can"]
    cx = F.x(cy)
    half = F.d(cl)
    base_z = A.top_at(s, F, cy) * (A.CANOPY_SEAT if "ztop" in s else 0.7)
    for u in (0.24, 0.93):
        sh = max(0.04, math.sin(math.pi * u ** 0.8) ** 0.75)
        x = cx + half - 2 * half * u
        w = F.d(cw) * sh * 1.04
        h = F.d(cw) * 1.35 * sh * 1.04
        if "ztop" in s:
            x, w, base_z, h = A.canopy_ring(s, F, u)
            w, h = w * 1.03, h * 1.03
        seg = 18
        outer = [Vector((x, w * math.cos(math.pi * j / (seg - 1)), base_z + h * math.sin(math.pi * j / (seg - 1)))) for j in range(seg)]
        rings = []
        for dx, k in ((0.06, 1.0), (-0.06, 1.0), (-0.06, 0.94), (0.06, 0.94)):
            rings.append([Vector((p.x + dx, p.y * k, base_z + (p.z - base_z) * k)) for p in outer])
        # 단면 사각형을 따라 휘어진 띠
        for a, b2 in zip(rings, rings[1:] + rings[:1]):
            for j in range(seg - 1):
                f = bm.faces.new((bm.verts.new(a[j]), bm.verts.new(a[j + 1]), bm.verts.new(b2[j + 1]), bm.verts.new(b2[j])))
                f.material_index = A.BODY
                f.smooth = True
    # 안테나: 등 위 1개, 배 아래 1개
    yb = cy + cl * 2.2
    top = A.top_at(s, F, yb)
    bot = A.bot_at(s, F, yb)
    blade(bm, F.x(yb), 0, top * 0.92, 0.55, 0.32, A.BODY)
    blade(bm, F.x(yb + 30), 0, -bot * 0.92, 0.45, 0.25, A.BODY, down=True)


def nozzle_v2(bm, x, y, z, r, square=False, seg=32):
    """꽃잎(톱니) 끝을 가진 노즐 + 안쪽 링과 터빈 면."""
    def ring(xx, rr, saw=0.0, jag=0.0):
        pts = []
        for j in range(seg):
            a = 2 * math.pi * j / seg
            odd = j % 2
            x2 = xx - saw * odd
            r2 = rr * (1 - jag * odd)
            if square:
                c, s_ = math.cos(a), math.sin(a)
                m = max(abs(c), abs(s_ * 1.6))
                pts.append(Vector((x2, y + r2 * c / m, z + r2 * 0.62 * s_ / m)))
            else:
                pts.append(Vector((x2, y + r2 * math.cos(a), z + r2 * math.sin(a))))
        return pts
    A.ring_loft(bm, [ring(x + 1.3, r * 1.0), ring(x + 0.45, r * 1.0), ring(x + 0.05, r * 0.95, 0.16, 0.05),
                     ring(x + 0.1, r * 0.9, 0.16, 0.05), ring(x + 0.5, r * 0.84), ring(x + 0.55, r * 0.7),
                     ring(x + 0.62, r * 0.68), ring(x + 0.66, r * 0.5), ring(x + 0.72, r * 0.48), ring(x + 0.75, r * 0.15)],
                A.METAL, cap0=False, cap1=True)


A.nozzle = nozzle_v2


def prop(bm, x, y, z, r, n=4):
    """앞을 보는 프롭로터: 스피너 + 비틀린 날 n 개 (YZ 평면)."""
    A.body_of_rev(bm, x - 0.3, y, z, 0.75, 0.42, A.METAL, seg=16, tail=0.9, nose=0.6)
    for k in range(n):
        a0 = math.pi / 4 + 2 * math.pi * k / n
        rings = []
        for t in (0.12, 0.35, 0.65, 1.0):
            a = a0
            d = Vector((0, math.cos(a), math.sin(a)))
            tg = Vector((0, -math.sin(a), math.cos(a)))
            ch = (0.42 - 0.22 * t) * (1.0 if t < 0.9 else 0.8)
            tw = math.radians(38 - 26 * t)                    # 뿌리 쪽이 더 비틀림
            ax = Vector((math.cos(tw), 0, 0)) * 0.0
            c = Vector((x + 0.1, y, z)) + d * (r * t) + tg * (r * 0.28 * t * t)     # 시미터(휘어진) 날
            f = tg * math.cos(tw) + Vector((-1, 0, 0)) * math.sin(tw)
            th = Vector((1, 0, 0)) * math.cos(tw) * 0.03 + tg * math.sin(tw) * 0.03
            rings.append([c + f * ch * 0.5 + th, c + f * ch * 0.5 - th, c - f * ch * 0.5 - th, c - f * ch * 0.5 + th])
        A.ring_loft(bm, rings, A.METAL, smooth=False)


def _rot_new(bm, n0, piv, M):
    """n0 이후 새로 생긴 정점을 piv 기준으로 회전."""
    bm.verts.ensure_lookup_table()
    for v in bm.verts[n0:]:
        v.co = piv + M @ (v.co - piv)


def cheek_duct(bm, F, quad, y0=84, y1=160, depth=22):
    """동체 옆 각진 흡입구 (시안 정면): quad = 안위·바깥위·바깥아래·안아래 (dx, z) px. 윗입술이 앞으로 나온 비스듬한 입구."""
    def ring(y, grow, shrink, side, rake=0.0):
        cx = sum(p[0] for p in quad) / 4
        cz = sum(p[1] for p in quad) / 4
        pts = []
        for i, (dx, z) in enumerate(quad):
            dx2, z2 = cx + (dx - cx) * shrink + (grow if i in (1, 2) else 0), cz + (z - cz) * shrink
            yy = y + rake * (0.6 - z) / 12.0 - (4 * rake / 8 if i in (1,) else 0)
            pts.append(Vector((F.x(yy), side * F.d(dx2), F.d(z2 - (7 if cz > 0 and y >= y1 else 2 if cz > 0 and y > y0 + 30 else 0)))))      # 등 위 흡입구는 뒤로 갈수록 몸에 묻힘
        return pts
    for side in (1, -1):
        for rings, mat, cap in (([ring(y0, 0, 1.0, side, 8), ring(y0 + 14, 1.6, 1.0, side, 4), ring(y0 + 36, 3.0, 0.98, side), ring(y1, 1.0, 0.85, side)], A.BODY, False),
                                ([ring(y0, 0, 1.0, side, 8), ring(y0 + 0.6, 0, 0.9, side, 8), ring(y0 + depth, 0, 0.82 if depth > 10 else 0.88, side, 8)], A.METAL, True)):
            fs = A.ring_loft(bm, rings, mat, cap0=False, cap1=cap, smooth=False)
            if side > 0:
                for f in fs:
                    f.normal_flip()


def tilt_nacelle(bm, x, y, r, n):
    """세운 틸트로터 나셀 (시안 측면·후면): 앞뒤로 넓고 좌우로 얇은 둥근 상자 + 위를 보는 로터."""
    up = Matrix.Rotation(-math.pi / 2, 3, 'Y')        # +X → +Z
    prof = [(-0.95, -0.20, 0.42, 0.26), (-0.86, -0.16, 0.58, 0.38), (-0.4, -0.06, 0.76, 0.50), (0.4, 0.0, 0.84, 0.56),
            (1.1, 0.0, 0.82, 0.56), (1.55, 0.02, 0.70, 0.53), (1.82, 0.04, 0.55, 0.49), (1.92, 0.05, 0.46, 0.45)]
    seg = 32
    rings = []
    for z, dx, hx, hy in prof:                          # 위에서 볼 때 둥근 사각형
        rings.append([Vector((x + dx + px, y + py, z)) for px, py in A.superellipse(hx, hy, hy, seg, n=3.4)])
    A.ring_loft(bm, rings, A.BODY)
    # 뒤쪽 세로 배기구
    sl = [[Vector((x + bx, y + by, z)) for bx, by in ((-0.5, 0.24), (-0.5, -0.24), (bk, -0.24), (bk, 0.24))]
          for z, bk in ((-0.55, -0.80), (0.95, -0.88))]
    A.ring_loft(bm, sl, A.METAL, smooth=False)
    n0 = len(bm.verts)
    prop(bm, x + 2.25, y, 0.0, r, n)
    _rot_new(bm, n0, Vector((x, y, 0.0)), up)


def engine_pod(bm, x0, x1, y, z, r):
    """등 위 대형 엔진: 앞 흡입구 립 + 팬 + 뒤 노즐, 동체와 잇는 받침."""
    L = x0 - x1
    prof = [(0.0, 0.86), (0.02, 1.0), (0.12, 1.04), (0.5, 1.0), (0.78, 0.9), (0.92, 0.72), (1.0, 0.66)]
    seg = 28
    rings = [[Vector((x0 - t * L, y + r * k * math.cos(2 * math.pi * j / seg), z + r * k * math.sin(2 * math.pi * j / seg)))
              for j in range(seg)] for t, k in prof]
    A.ring_loft(bm, rings, A.BODY, cap0=False, cap1=False)
    # 흡입구 안쪽 통 + 팬 원판
    inner = [[Vector((x0 - d, y + r * 0.84 * math.cos(2 * math.pi * j / seg), z + r * 0.84 * math.sin(2 * math.pi * j / seg)))
              for j in range(seg)] for d in (0.0, 1.0)]
    fs = A.ring_loft(bm, inner, A.METAL, cap0=False, cap1=True)
    for f in fs:
        f.normal_flip()
    A.body_of_rev(bm, x0 - 0.2, y, z, 0.25, r * 0.22, A.WING, seg=12, tail=1.0, nose=0.9)
    for k in range(14):
        a = 2 * math.pi * k / 14
        d = Vector((0, math.cos(a), math.sin(a)))
        tg = Vector((0, -math.sin(a), math.cos(a)))
        c0 = Vector((x0 - 0.25, y, z)) + d * r * 0.2
        c1 = Vector((x0 - 0.25, y, z)) + d * r * 0.8
        w = tg * 0.12 + Vector((0.08, 0, 0))
        A.ring_loft(bm, [[c0 + w, c0 - w, c0 - w + Vector((-0.04, 0, 0))], [c1 + w, c1 - w, c1 - w + Vector((-0.04, 0, 0))]],
                    A.WING, smooth=False)          # 정면에서 팬이 보이게 밝은 쪽 재질
    A.nozzle(bm, x1 - 0.05, y, z, r * 0.66)
    if abs(z) < r:       # 날개에 꿰인 엔진은 받침 없음
        return
    if z - r < 1.0:      # 동체에 묻힌 엔진은 받침 대신 아래로 흘러내리는 덮개
        A.body_of_rev(bm, (x0 + x1) / 2 - L * 0.03, y * 0.95, z - r * 0.85, L * 0.36, r * 1.15, A.BODY, seg=24, flat=0.6, tail=0.4, nose=0.35)
        return
    # 받침(파일런): 엔진 아래에서 동체 등으로
    py = [Vector((x0 - L * 0.15, y * 0.95, z - r * 0.6)), Vector((x1 + L * 0.1, y * 0.95, z - r * 0.6)),
          Vector((x1 + L * 0.1, y * 0.7, 0.0)), Vector((x0 - L * 0.15, y * 0.7, 0.0))]
    A.ring_loft(bm, [[p + Vector((0, -0.15, 0)) for p in py], [p + Vector((0, 0.15, 0)) for p in py]], A.BODY, smooth=False)


def big_missile(bm, x_front, y, z, ln, r):
    xc = x_front - ln / 2
    A.body_of_rev(bm, xc, y, z, ln / 2, r, A.WING, seg=14, tail=1.0, nose=0.22)
    hn = max(0.5, r * 2.6)
    A.body_of_rev(bm, xc + ln / 2 - hn, y, z, hn, r * 1.01, A.ACCENT, seg=14, tail=1.0, nose=0.95)
    xt = x_front - ln
    for k in range(4):
        a = math.pi / 4 + k * math.pi / 2
        d = Vector((0, math.cos(a), math.sin(a)))
        t = Vector((0, -math.sin(a), math.cos(a))) * 0.012
        c = Vector((0, y, z))
        p = [c + Vector((xt + 0.05, 0, 0)) + d * r, c + Vector((xt + 0.8, 0, 0)) + d * r,
             c + Vector((xt + 0.2, 0, 0)) + d * r * 2.6, c + Vector((xt + 0.02, 0, 0)) + d * r * 2.6]
        A.ring_loft(bm, [[q - t for q in p], [q + t for q in p]], A.WING, smooth=False)
    # 파일런
    pl = [Vector((x_front - ln * 0.3, y, z + r * 0.7)), Vector((x_front - ln * 0.7, y, z + r * 0.7)),
          Vector((x_front - ln * 0.65, y, z + r * 2.2)), Vector((x_front - ln * 0.3, y, z + r * 2.2))]
    A.ring_loft(bm, [[q + Vector((0, -0.05, 0)) for q in pl], [q + Vector((0, 0.05, 0)) for q in pl]], A.BODY, smooth=False)


def extras(bm, sid, F, R):
    e = EXTRA.get(sid)
    if not e:
        return
    for dx, py, r, n, *zr in e.get("rotor", []):
        for side in (1, -1):
            prop(bm, F.x(py) + 0.4, side * F.d(dx), (zr[0] if zr else 0.0) * R, r, n)
    for *quad, y0, y1, depth in e.get("duct", []):
        cheek_duct(bm, F, quad, y0, y1, depth)
    for dx, y0, y1, r, zr in e.get("hump", []):         # 등 위로 드러난 엔진 몸통
        for side in ((1, -1) if dx else (1,)):
            A.body_of_rev(bm, F.x((y0 + y1) / 2), side * F.d(dx), zr * R, F.d((y1 - y0) / 2), F.d(r), A.BODY, seg=28, tail=0.82, nose=0.12)
    for dx, py, r, n in e.get("tilt", []):
        for side in (1, -1):
            tilt_nacelle(bm, F.x(py), side * F.d(dx), r, n)
    for dx, y0, y1, r, zr in e.get("pod", []):
        for side in ((1, -1) if dx else (1,)):
            engine_pod(bm, F.x(y0), F.x(y1), side * F.d(dx), zr * R + r * 0.35, r)
    for dx, py, ln, r, zr in e.get("bigm", []):
        for side in (1, -1):
            big_missile(bm, F.x(py), side * F.d(dx), zr * R, ln, r)
    for dx, y0, y1, r, z in e.get("gun", []):           # 기수 옆 기관포 (포신 + 덮개), z px
        for side in (1, -1):
            cyl(bm, Vector((F.x(y0), side * F.d(dx), F.d(z))), Vector((F.x(y1), side * F.d(dx), F.d(z))), r, A.METAL, seg=14)
            A.body_of_rev(bm, F.x(y1 + 6), side * F.d(dx), F.d(z), F.d(20), r * 2.6, A.BODY, seg=18, tail=0.5, nose=0.4)
    for py, zr, r in e.get("ball", []):     # 기수 아래 정찰 센서 볼
        A.body_of_rev(bm, F.x(py), 0, zr * R, r * 1.1, r, A.METAL, seg=18, tail=0.7, nose=0.5)
        A.body_of_rev(bm, F.x(py) + r * 0.6, 0, zr * R, r * 0.35, r * 0.45, A.CANOPY, seg=14, tail=1.0, nose=0.9)


def missile_fins(bm, F, R, s):
    for dx, py, ln, zr in s.get("missiles", []):
        for side in ((1, -1) if dx > 0 else (1,)):
            y = side * F.d(dx)
            z = zr * R
            xt = F.x(py) - ln          # 꼬리
            for k in range(4):
                a = math.pi / 4 + k * math.pi / 2
                d = Vector((0, math.cos(a), math.sin(a)))
                t = Vector((0, -math.sin(a), math.cos(a))) * 0.008
                c = Vector((0, y, z))
                p = [c + Vector((xt + 0.05, 0, 0)) + d * 0.1, c + Vector((xt + 0.45, 0, 0)) + d * 0.1,
                     c + Vector((xt + 0.12, 0, 0)) + d * 0.3, c + Vector((xt + 0.02, 0, 0)) + d * 0.3]
                A.ring_loft(bm, [[q - t for q in p], [q + t for q in p]], A.WING, smooth=False)


# ─────────────────────────────── 마킹 데칼 ───────────────────────────────
def make_decal(sid, path):
    """꼬리날개 데칼 (기체 번호·부대 띠·경고 문구). 기체 이름·게임 제목은 넣지 않음."""
    try:
        from PIL import Image, ImageDraw, ImageFont
    except ImportError:
        # Blender 는 사용자 site-packages 를 끕니다. make_aircraft.ps1 이 pip --user 로 깐 Pillow 를 찾아 붙입니다.
        import site, sys
        sys.path.append(site.getusersitepackages())
        try:
            from PIL import Image, ImageDraw, ImageFont
        except ImportError:
            print("FPG real: Pillow 없음 — 꼬리 번호 데칼 생략")
            return None
    W, H = 1024, 512
    im = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    num = {k: i for i, k in enumerate(A.SPEC)}[sid]
    fonts = ["/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", "C:/Windows/Fonts/arialbd.ttf", "C:/Windows/Fonts/arial.ttf"]
    font = next((f for f in fonts if os.path.exists(f)), None)
    if not font:
        print("FPG real: 글꼴 없음 — 꼬리 번호 데칼 생략")
        return None
    f1 = ImageFont.truetype(font, 150)
    f2 = ImageFont.truetype(font, 40)
    ink = (168, 174, 180, 215) if sid in V4 else (30, 32, 36, 235)   # v4 건메탈 위에는 밝은 저시인성 회색
    d.text((70, 150), f"{num + 1:02d}-{311 + num * 7}", font=f1, fill=ink)
    d.text((76, 330), "SQN 07", font=f2, fill=ink)
    d.text((76, 390), "NO STEP", font=f2, fill=(214, 112, 46, 230) if sid in V4 else (150, 30, 30, 220))
    im.save(path)
    return path


# ─── 절차 셰이더 ───
def proc_material(name, col, rough, metal, panel=True, nose_x=None, decal=None, v4=False):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    nt = m.node_tree
    N = nt.nodes
    L = nt.links
    bsdf = N["Principled BSDF"]
    tc = N.new("ShaderNodeTexCoord")
    geo = N.new("ShaderNodeNewGeometry")

    def node(t, **kw):
        n = N.new(t)
        for k, v in kw.items():
            if k.startswith("op"):
                n.operation = v
            elif isinstance(k, str) and k in n.inputs:
                n.inputs[k].default_value = v
        return n

    def math_(op, a, b=None, clamp=False):
        n = N.new("ShaderNodeMath")
        n.operation = op
        n.use_clamp = clamp
        for i, v in enumerate((a, b)):
            if v is None:
                continue
            if isinstance(v, (int, float)):
                n.inputs[i].default_value = v
            else:
                L.new(v, n.inputs[i])
        return n.outputs[0]

    # 좌표 (m 단위 오브젝트 좌표) 분리
    sep = N.new("ShaderNodeSeparateXYZ")
    L.new(tc.outputs["Object"], sep.inputs[0])
    nsep = N.new("ShaderNodeSeparateXYZ")
    L.new(geo.outputs["Normal"], nsep.inputs[0])

    def comb(a, b):
        c = N.new("ShaderNodeCombineXYZ")
        L.new(a, c.inputs[0])
        L.new(b, c.inputs[1])
        return c.outputs[0]

    def brick(vec, w, h, mortar, seed_off):
        br = N.new("ShaderNodeTexBrick")
        br.offset = 0.5
        br.offset_frequency = 2
        br.squash = 1.0
        br.inputs["Scale"].default_value = 1.0
        br.inputs["Brick Width"].default_value = w
        br.inputs["Row Height"].default_value = h
        br.inputs["Mortar Size"].default_value = mortar
        br.inputs["Mortar Smooth"].default_value = 0.4
        br.inputs["Color1"].default_value = (0.5 - seed_off, 0.5 - seed_off, 0.5 - seed_off, 1)
        br.inputs["Color2"].default_value = (0.5 + seed_off, 0.5 + seed_off, 0.5 + seed_off, 1)
        br.inputs["Mortar"].default_value = (0, 0, 0, 1)
        br.inputs["Bias"].default_value = 0.0
        L.new(vec, br.inputs["Vector"])
        return br

    # 위·아래를 보는 면은 (x, y), 옆을 보는 면은 (x, z) 로 패널 무늬
    xy = comb(sep.outputs[0], sep.outputs[1])
    xz = comb(sep.outputs[0], sep.outputs[2])
    if v4:   # 더 잘게 나눈 패널 + 패널마다 톤 차이를 키움
        b1 = brick(xy, 1.35, 0.68, 0.0045, 0.045)
        b2 = brick(xz, 1.25, 0.42, 0.0045, 0.045)
    else:
        b1 = brick(xy, 2.1, 1.05, 0.0055, 0.025)
        b2 = brick(xz, 1.9, 0.62, 0.0055, 0.025)
    nz = math_("ABSOLUTE", nsep.outputs[2])
    wgt = math_("SMOOTH_MIN", math_("MULTIPLY", math_("SUBTRACT", nz, 0.45), 4.0), 1.0, )
    wgt = math_("MAXIMUM", wgt, 0.0)
    mix_f = N.new("ShaderNodeMix")
    mix_f.data_type = "FLOAT"
    L.new(wgt, mix_f.inputs["Factor"])
    L.new(b2.outputs["Factor"], mix_f.inputs[2])
    L.new(b1.outputs["Factor"], mix_f.inputs[3])
    mortar = mix_f.outputs[0]                     # 1 = 패널 틈
    mix_c = N.new("ShaderNodeMix")
    mix_c.data_type = "RGBA"
    L.new(wgt, mix_c.inputs["Factor"])
    L.new(b2.outputs["Color"], mix_c.inputs[6])
    L.new(b1.outputs["Color"], mix_c.inputs[7])
    tone = mix_c.outputs[2]                       # 패널별 0.47~0.53

    # 큰 정비 패널 (굵은 선) — 더 큰 벽돌
    b3 = brick(xy, 4.3, 2.3, 0.009, 0.0)
    b4 = brick(xz, 4.0, 1.25, 0.009, 0.0)
    mix_f2 = N.new("ShaderNodeMix")
    mix_f2.data_type = "FLOAT"
    L.new(wgt, mix_f2.inputs["Factor"])
    L.new(b4.outputs["Factor"], mix_f2.inputs[2])
    L.new(b3.outputs["Factor"], mix_f2.inputs[3])
    seams = math_("MAXIMUM", math_("MULTIPLY", mortar, 0.6), mix_f2.outputs[0])
    if not panel:
        seams = math_("MULTIPLY", seams, 0.0)

    # AO 오염 + 공기 흐름 방향 얼룩
    ao = N.new("ShaderNodeAmbientOcclusion")
    ao.samples = 16
    ao.inputs["Distance"].default_value = 1.2
    mapping = N.new("ShaderNodeMapping")
    mapping.inputs["Scale"].default_value = (0.25, 6.0, 6.0)
    L.new(tc.outputs["Object"], mapping.inputs[0])
    noise = N.new("ShaderNodeTexNoise")
    noise.inputs["Scale"].default_value = 1.6
    noise.inputs["Detail"].default_value = 6.0
    L.new(mapping.outputs[0], noise.inputs[0])
    streak = math_("MULTIPLY", math_("SUBTRACT", noise.outputs["Fac"], 0.45, clamp=True), 1.6, clamp=True)
    grime = math_("ADD", math_("MULTIPLY", math_("SUBTRACT", 1.0, ao.outputs["AO"]), 0.75), math_("MULTIPLY", streak, 0.28), clamp=True)

    # 기본색 = 색 × 패널 톤 × (1 - 틈) × (1 - 오염)
    base = N.new("ShaderNodeRGB")
    base.outputs[0].default_value = col
    bw = N.new("ShaderNodeRGBToBW")
    L.new(tone, bw.inputs[0])
    tonek = math_("ADD", math_("MULTIPLY", math_("SUBTRACT", bw.outputs[0], 0.5), 2.6 if v4 else 1.6), 1.0)
    dark = math_("MULTIPLY", math_("SUBTRACT", 1.0, math_("MULTIPLY", seams, 0.8 if v4 else 0.55)), math_("SUBTRACT", 1.0, grime))
    mot = N.new("ShaderNodeTexNoise")
    mot.inputs["Scale"].default_value = 0.35
    mot.inputs["Detail"].default_value = 4.0
    L.new(tc.outputs["Object"], mot.inputs[0])
    motk = math_("ADD", math_("MULTIPLY", math_("SUBTRACT", mot.outputs["Fac"], 0.5), 0.16), 1.0)
    k = math_("MULTIPLY", math_("MULTIPLY", dark, tonek), motk)
    if nose_x is not None:
        rad = math_("GREATER_THAN", sep.outputs[0], nose_x - 1.75)
        k = math_("MULTIPLY", k, math_("SUBTRACT", 1.0, math_("MULTIPLY", rad, 0.09)))
    mul = N.new("ShaderNodeMix")
    mul.data_type = "RGBA"
    mul.blend_type = "MULTIPLY"
    mul.inputs["Factor"].default_value = 1.0
    L.new(base.outputs[0], mul.inputs[6])
    kc = N.new("ShaderNodeCombineColor")
    for i in range(3):
        L.new(k, kc.inputs[i])
    L.new(kc.outputs[0], mul.inputs[7])
    final = mul.outputs[2]
    if v4 and panel:
        # 주황 정비 표식: 작은 벽돌 격자에서 무작위 칸만 골라 짧은 띠로 칠하고, 노이즈로 벗겨진 자국
        def marks(vec, w, h):
            br = brick(vec, w, h, 0.0, 0.0)
            br.inputs["Color1"].default_value = (0, 0, 0, 1)
            br.inputs["Color2"].default_value = (1, 1, 1, 1)
            gap = brick(vec, w, h, min(w, h) * 0.3, 0.0)     # 칸 가장자리를 비워 작은 띠만 남김
            gap.inputs["Mortar Smooth"].default_value = 0.0
            bwm = N.new("ShaderNodeRGBToBW")
            L.new(br.outputs["Color"], bwm.inputs[0])
            pick = math_("GREATER_THAN", bwm.outputs[0], V4_PICK)
            return math_("MULTIPLY", pick, math_("SUBTRACT", 1.0, gap.outputs["Factor"]))
        mk = N.new("ShaderNodeMix")
        mk.data_type = "FLOAT"
        L.new(wgt, mk.inputs["Factor"])
        L.new(marks(xz, 0.38, 0.11), mk.inputs[2])
        L.new(marks(xy, 0.42, 0.13), mk.inputs[3])
        wear = N.new("ShaderNodeTexNoise")
        wear.inputs["Scale"].default_value = 9.0
        wear.inputs["Detail"].default_value = 8.0
        L.new(tc.outputs["Object"], wear.inputs[0])
        ma = math_("MULTIPLY", mk.outputs[0], math_("GREATER_THAN", wear.outputs["Fac"], 0.36))
        ma = math_("MULTIPLY", ma, math_("SUBTRACT", 1.0, seams))
        orng = N.new("ShaderNodeRGB")
        orng.outputs[0].default_value = (*V4_MARK, 1.0)
        mixm = N.new("ShaderNodeMix")
        mixm.data_type = "RGBA"
        L.new(math_("MULTIPLY", ma, 0.8), mixm.inputs["Factor"])
        L.new(final, mixm.inputs[6])
        L.new(orng.outputs[0], mixm.inputs[7])
        final = mixm.outputs[2]
    if decal:
        # 꼬리날개 면에 투영: u = 기축 방향, v = 날개 높이 방향 (|y|·sin + z·cos)
        sa, ca = math.sin(decal["cant"]), math.cos(decal["cant"])
        ay = math_("ABSOLUTE", sep.outputs[1])
        sv = math_("ADD", math_("MULTIPLY", ay, sa), math_("MULTIPLY", sep.outputs[2], ca))
        u = math_("DIVIDE", math_("SUBTRACT", sep.outputs[0], decal["x0"]), decal["w"])
        v = math_("DIVIDE", math_("SUBTRACT", sv, decal["s0"]), decal["h"])
        uv = N.new("ShaderNodeCombineXYZ")
        L.new(u, uv.inputs[0]); L.new(v, uv.inputs[1])
        it = N.new("ShaderNodeTexImage")
        it.image = bpy.data.images.load(decal["path"], check_existing=True)
        it.extension = "CLIP"
        it.interpolation = "Cubic"
        L.new(uv.outputs[0], it.inputs[0])
        side = math_("GREATER_THAN", math_("ABSOLUTE", math_("ADD", math_("MULTIPLY", math_("ABSOLUTE", nsep.outputs[1]), ca),
                                                                     math_("MULTIPLY", math_("ABSOLUTE", nsep.outputs[2]), sa))), 0.9)
        a = math_("MULTIPLY", it.outputs["Alpha"], side)
        mixd = N.new("ShaderNodeMix")
        mixd.data_type = "RGBA"
        L.new(a, mixd.inputs["Factor"])
        L.new(final, mixd.inputs[6])
        L.new(it.outputs["Color"], mixd.inputs[7])
        final = mixd.outputs[2]
    L.new(final, bsdf.inputs["Base Color"])

    r = math_("ADD", rough, math_("ADD", math_("MULTIPLY", grime, 0.25), math_("MULTIPLY", math_("SUBTRACT", bw.outputs[0], 0.5), 0.6)), clamp=True)
    L.new(r, bsdf.inputs["Roughness"])
    bsdf.inputs["Metallic"].default_value = metal

    # 노멀: 틈은 파인 홈
    bump = N.new("ShaderNodeBump")
    bump.inputs["Strength"].default_value = 0.8 if v4 else 0.6
    bump.inputs["Distance"].default_value = 0.004
    L.new(math_("SUBTRACT", 1.0, seams), bump.inputs["Height"])
    L.new(bump.outputs[0], bsdf.inputs["Normal"])
    return m


def paint(c):
    """실제 도장처럼: 너무 밝은 색은 회색 쪽으로 낮춤 (선형 값)."""
    lum = 0.2126 * c[0] + 0.7152 * c[1] + 0.0722 * c[2]
    k = min(1.0, 0.30 / lum) if lum > 0 else 1.0
    g = [x * k for x in c[:3]]
    return [x * 0.85 + lum * k * 0.15 for x in g] + [1.0]


def make_real_materials(sid, nose_x=None, decal=None):
    for m in list(bpy.data.materials):
        bpy.data.materials.remove(m)
    base, wing, acc = A.COLORS[sid]
    v4 = sid in V4
    spec = {"Body": (paint(A.hexrgb(base)), 0.42, 0.05, True), "Wing": (paint(A.hexrgb(wing)), 0.46, 0.05, True),
            "Accent": (paint(A.hexrgb(acc)), 0.4, 0.05, True), "Metal": ([0.32, 0.24, 0.16, 1], 0.32, 0.9, False)}
    if v4:   # 무광 건메탈: 살짝 금속 느낌(반광), 노즐은 그을린 티타늄
        spec = {"Body": (paint(A.hexrgb(base)), 0.5, 0.3, True), "Wing": (paint(A.hexrgb(wing)), 0.54, 0.3, True),
                "Accent": (paint(A.hexrgb(acc)), 0.45, 0.1, True), "Metal": ([0.14, 0.12, 0.11, 1], 0.36, 0.9, False)}
    mats = []
    for name in A.SLOTS:
        if name == "Canopy":
            m = bpy.data.materials.new(name)
            m.use_nodes = True
            b = m.node_tree.nodes["Principled BSDF"]
            b.inputs["Base Color"].default_value = (0.05, 0.045, 0.02, 1)
            b.inputs["Metallic"].default_value = 0.7
            b.inputs["Roughness"].default_value = 0.06
            b.inputs["Coat Weight"].default_value = 1.0
        else:
            c, r, mt, panel = spec[name]
            m = proc_material(name, c, r, mt, panel, nose_x if name == "Body" else None, decal if panel else None,
                              v4=v4 and name in ("Body", "Wing"))
        mats.append(m)
    return mats


# ─────────────────────────────── 굽기 ───────────────────────────────
def bake_all(o, out, sid):
    sc = bpy.context.scene
    sc.render.engine = "CYCLES"
    sc.cycles.device = "CPU"
    sc.cycles.samples = 16
    bpy.ops.object.select_all(action="DESELECT")
    o.select_set(True)
    bpy.context.view_layer.objects.active = o
    bpy.ops.object.mode_set(mode="EDIT")
    bpy.ops.mesh.select_all(action="SELECT")
    bpy.ops.uv.smart_project(angle_limit=math.radians(60), island_margin=0.004, scale_to_bounds=False)
    bpy.ops.uv.pack_islands(margin=0.004, rotate=True)
    bpy.ops.object.mode_set(mode="OBJECT")

    imgs = {}
    for kind, non_color in (("BaseColor", False), ("Roughness", True), ("Normal", True)):
        img = bpy.data.images.new(f"T_FPG_AC_{sid}_{kind}", TEX, TEX, alpha=False, float_buffer=False)
        img.colorspace_settings.name = "Non-Color" if non_color else "sRGB"
        imgs[kind] = img
    painted = [m for m in o.data.materials if m.name != "Canopy"]
    for kind in ("BaseColor", "Roughness", "Normal"):
        for m in o.data.materials:
            nt = m.node_tree
            n = nt.nodes.get("BakeTarget") or nt.nodes.new("ShaderNodeTexImage")
            n.name = "BakeTarget"
            n.image = imgs[kind]
            nt.nodes.active = n
        bs = sc.render.bake
        bs.margin = 8
        if kind == "BaseColor":
            bs.use_pass_direct = False
            bs.use_pass_indirect = False
            bs.use_pass_color = True
            bpy.ops.object.bake(type="DIFFUSE", pass_filter={"COLOR"})
        elif kind == "Roughness":
            bpy.ops.object.bake(type="ROUGHNESS")
        else:
            bs.normal_space = "TANGENT"
            bpy.ops.object.bake(type="NORMAL")
        imgs[kind].filepath_raw = os.path.join(out, imgs[kind].name + ".png")
        imgs[kind].file_format = "PNG"
        imgs[kind].save()
        print("baked", kind)
    # 구운 텍스처로 재질 교체 (캐노피 제외) — 슬롯 이름은 유지
    for m in painted:
        metal = m.node_tree.nodes["Principled BSDF"].inputs["Metallic"].default_value
        nt = m.node_tree
        nt.nodes.clear()
        outn = nt.nodes.new("ShaderNodeOutputMaterial")
        b = nt.nodes.new("ShaderNodeBsdfPrincipled")
        nt.links.new(b.outputs[0], outn.inputs[0])
        tb = nt.nodes.new("ShaderNodeTexImage"); tb.image = imgs["BaseColor"]
        tr = nt.nodes.new("ShaderNodeTexImage"); tr.image = imgs["Roughness"]
        tn = nt.nodes.new("ShaderNodeTexImage"); tn.image = imgs["Normal"]
        nm = nt.nodes.new("ShaderNodeNormalMap")
        nt.links.new(tb.outputs[0], b.inputs["Base Color"])
        nt.links.new(tr.outputs[0], b.inputs["Roughness"])
        nt.links.new(tn.outputs[0], nm.inputs["Color"])
        nt.links.new(nm.outputs[0], b.inputs["Normal"])
        b.inputs["Metallic"].default_value = metal
    return imgs


SMOOTH = {"AIRCRAFT_SENTINEL", "AIRCRAFT_BASTION", "AIRCRAFT_FALCON", "AIRCRAFT_DART",
          "AIRCRAFT_WHISPER", "AIRCRAFT_COMET", "AIRCRAFT_VEX", "AIRCRAFT_ZENITH", "AIRCRAFT_PHANTOM", "AIRCRAFT_ARSENAL", "AIRCRAFT_RAPTOR"}     # 곡선 기체 (D-61 2차): 동체 윤곽 3차 보간·촘촘한 단면 · 날개 평면도 모서리 둥글게


def pchip(pts, y):
    """외곽선 [(dx, y)] 를 부드러운 3차(단조) 곡선으로 보간."""
    ys = [p[1] for p in pts]
    ds = [p[0] for p in pts]
    if y <= ys[0]:
        return ds[0]
    if y >= ys[-1]:
        return ds[-1]
    n = len(pts)
    h = [ys[i + 1] - ys[i] for i in range(n - 1)]
    m = [(ds[i + 1] - ds[i]) / h[i] for i in range(n - 1)]
    t = [m[0]] + [0.0 if m[i - 1] * m[i] <= 0 else 2 / (1 / m[i - 1] + 1 / m[i]) for i in range(1, n - 1)] + [m[-1]]
    i = max(k for k in range(n - 1) if ys[k] <= y)
    u = (y - ys[i]) / h[i]
    h00, h10, h01, h11 = 2*u**3 - 3*u**2 + 1, u**3 - 2*u**2 + u, -2*u**3 + 3*u**2, u**3 - u**2
    return h00 * ds[i] + h10 * h[i] * t[i] + h01 * ds[i + 1] + h11 * h[i] * t[i + 1]


def chaikin(poly, it=3):
    """닫힌 평면도 다각형 모서리를 둥글게 (뿌리 쪽 직선은 유지)."""
    root = min(p[0] for p in poly)
    for _ in range(it):
        out = []
        n = len(poly)
        for i in range(n):
            p, q = poly[i], poly[(i + 1) % n]
            if p[0] == root and q[0] == root:
                out += [p]
                continue
            out += [(0.75 * p[0] + 0.25 * q[0], 0.75 * p[1] + 0.25 * q[1]), (0.25 * p[0] + 0.75 * q[0], 0.25 * p[1] + 0.75 * q[1])]
        poly = out
    return [(max(root, d), y) for d, y in poly]


def build_real(sid):
    if sid in SMOOTH:
        sp = A.SPEC[sid]
        keep = (A.interp, A.FUS_TS, sp["surf"])
        A.FUS_TS = [i / 48 for i in range(49)]
        A.FUS_TS[1:1] = [0.004, 0.01]
        _interp = A.interp
        A.interp = lambda pts, y: pchip(pts, y) if any(pts is sp.get(k) for k in ("fus", "ztop", "zbot", "zch")) else _interp(pts, y)
        sp["surf"] = [(pts if sp.get("sharp_plan") else chaikin(pts), tc, zr, acc) for pts, tc, zr, acc in sp["surf"]]
        try:
            return _build_real(sid)
        finally:
            A.interp, A.FUS_TS, sp["surf"] = keep
    return _build_real(sid)


def _build_real(sid):
    A.clear()
    for im in list(bpy.data.images):
        bpy.data.images.remove(im)
    set_gen(sid)
    F0 = A.Frame(A.SPEC[sid])
    sp = A.SPEC[sid]
    fus = sp["fus"]
    R0 = F0.d(max(d for d, _ in fus))
    decal = None
    if sp.get("fins"):
        dx, cant, rle, rte, tle, tte, h, zb = sp["fins"][0]
        xf, xr = F0.x(rle), F0.x(rte)
        chord = xf - xr
        w = chord * 0.62
        decal = dict(cant=math.radians(abs(cant)), x0=xr + chord * 0.12, w=w, h=w * 0.5,
                     s0=abs(F0.d(dx)) * math.sin(math.radians(abs(cant))) + zb * R0 * math.cos(math.radians(cant)) + h * 0.12,
                     path=make_decal(sid, os.path.join(OUT, f"T_FPG_AC_{sid}_Decal.png")))
        if not decal["path"]:
            decal = None  # Pillow 없음 → 데칼 없이 계속
    mats = make_real_materials(sid, F0.x(F0.y0), decal)
    bm = bmesh.new()
    F, R = A.build(bm, sid)
    details(bm, sid, F, R)
    extras(bm, sid, F, R)
    missile_fins(bm, F, R, A.SPEC[sid])
    o = A.to_object("SM_FPG_AC_" + sid, bm, mats)
    o.data.set_sharp_from_angle(angle=math.radians(50))
    return o


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else sys.argv[1:]
    flags = [a for a in argv if a.startswith("--")]
    argv = [a for a in argv if not a.startswith("--")]
    out = os.path.abspath(argv[0] if argv else os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "SourceArt", "Aircraft"))
    only = argv[1].split(",") if len(argv) > 1 and argv[1] else list(A.SPEC)
    tex = os.path.join(out, "Textures")
    web = os.path.join(out, "_web")
    os.makedirs(tex, exist_ok=True)
    global OUT
    OUT = tex
    for sid in only:
        o = build_real(sid)
        if "--shape" in flags:       # 굽지 않고 네 면 형상만 빠르게 확인 (_web/_shape_<ID>_*.png)
            import aircraft_sheet
            os.makedirs(web, exist_ok=True)
            aircraft_sheet.render_shape(o, sid, web)
            continue
        bake_all(o, tex, sid)
        bpy.ops.object.select_all(action="DESELECT")
        o.select_set(True)
        bpy.context.view_layer.objects.active = o
        if "--glb" in flags or "--render" in flags:
            os.makedirs(web, exist_ok=True)
            bpy.ops.export_scene.gltf(filepath=os.path.join(web, sid + ".glb"), use_selection=True, export_format="GLB",
                                      export_image_format="JPEG", export_jpeg_quality=88)
        # 게임 값 (FModelFit) — 노즐 출구 · 오른쪽 주익 끝(평면도 끝 + 항법등 여유 5 cm), 디자인 m
        sp = A.SPEC[sid]
        F = A.Frame(sp)
        R = F.d(max(d for d, _ in sp["fus"]))
        noz = sp["noz"]
        dxn = max(abs(F.d(dx)) for dx, _, _ in noz)
        pts, _, zr, _ = sp["surf"][0]
        m = max(dx for dx, _ in pts)
        tips = [F.x(y) for dx, y in pts if dx == m]
        print("FPG fit: { TEXT(\"%s\"), { %.2ff, %.2ff, %.2ff, %.2ff, %d, %.2ff, %.2ff, %.2ff } }," % (
            sid, F.x(sp["nozy"]), dxn, noz[0][1] * R, noz[0][2], len(noz), sum(tips) / len(tips), F.d(m) + 0.05, zr * R - F.d(m) * math.sin(math.radians(sp.get("droop", 0.0)))))
        if "--sheet" in flags:       # D-60 설계도풍 시안 시트 (_web/_sheet_<ID>.png)
            import aircraft_sheet
            ob = o.copy()
            ob.data = o.data.copy()
            bpy.context.scene.collection.objects.link(ob)
            A.export(o, out)
            aircraft_sheet.render_sheet(ob, sid, web)
        elif "--render" in flags:
            ob = o.copy()
            ob.data = o.data.copy()
            bpy.context.scene.collection.objects.link(ob)
            A.export(o, out)
            render(ob, web, sid)
        else:
            A.export(o, out)
        print("FPG real:", sid)
    print("FPG real: all done")


def render(o, out, sid):
    for ob in list(bpy.data.objects):
        if ob is not o:
            bpy.data.objects.remove(ob, do_unlink=True)
    sc = bpy.context.scene
    sc.render.engine = "CYCLES"
    sc.cycles.samples = 48
    sc.cycles.use_denoising = True
    sc.render.resolution_x, sc.render.resolution_y = 1600, 1000
    sc.view_settings.view_transform = "AgX"
    sc.view_settings.exposure = -0.1
    sc.view_settings.look = "AgX - Medium High Contrast"
    w = bpy.data.worlds.new("Sky")
    w.use_nodes = True
    nt = w.node_tree
    sky = nt.nodes.new("ShaderNodeTexSky")
    sky.sky_type = "MULTIPLE_SCATTERING" if "MULTIPLE_SCATTERING" in sky.bl_rna.properties["sky_type"].enum_items.keys() else "HOSEK_WILKIE"
    try:
        sky.sun_disc = False
        sky.sun_elevation = math.radians(35)
        sky.sun_rotation = math.radians(140)
    except Exception:
        pass
    nt.links.new(sky.outputs[0], nt.nodes["Background"].inputs[0])
    nt.nodes["Background"].inputs[1].default_value = 0.2
    sc.world = w
    ld = bpy.data.lights.new("Sun", "SUN")
    ld.energy = 4.0
    ld.angle = math.radians(1.5)
    lo = bpy.data.objects.new("Sun", ld)
    lo.rotation_euler = (math.radians(50), 0, math.radians(35))
    sc.collection.objects.link(lo)
    Lm = max(o.dimensions.x, o.dimensions.y * 1.2)
    A.camera((Lm * 0.9, -Lm * 1.0, Lm * 0.42), (0.3, 0, -0.2), lens=50)
    sc.render.filepath = os.path.join(out, f"_real_{sid}.png")
    bpy.ops.render.render(write_still=True)


if __name__ == "__main__":
    main()
