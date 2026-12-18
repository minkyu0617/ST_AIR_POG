"""
조종사 비행복·제복을 메타휴먼 몸에 맞춰 블렌더에서 만들기 (2026-12-08, D-52)
사용자 요청: "이미지 참고해서 조종사 비행복 디자인해줘" · "조종사 제복 참고해서 디자인해줘" → 2D 시안 뒤 "3D로 해줘".
2D 시안: https://claude.ai/artifact/AGfztgYRMJ1ruAb5i5KcDZ

사용:
  blender -b -P Tools/metahuman/blender_outfit.py -- <body.fbx> <face.fbx> <out_dir> <set> [team] [render]
    set  = flight (비행 시: 비행복·조끼·하네스·G-슈트·헬멧·고글·산소마스크·장갑·부츠)
           ground (대기실: 비행복 + MA-1형 재킷)
           dress  (수여식 제복: 남색 정복·정모)
    team = HAWKS | EAGLES (부대 색: 스카프·헬멧 줄·부대 패치·정모 띠·바지 옆줄)
    render = 1 이면 블렌더로 미리보기 4장(정면·3/4·옆·뒤)도 찍음 (확인용, 피부는 단색)
출력: <out_dir>/<이름>_<set>.fbx (스태틱 메시, 재질 슬롯 이름 = 색 키)
      <out_dir>/<이름>_<set>_mats.json (슬롯 → 선형 색·거칠기·금속도 — 언리얼에서 M_FPG_Surface 인스턴스로 칠함)
좌표: export_body_mesh.py 가 뽑은 몸 FBX 를 가져온 블렌더 공간 (m, Z 위, 정면 -Y). 다시 FBX 로 내보내면
      언리얼에서 몸과 같은 자리에 놓임 (가져오기 기본 설정).
만드는 방식: 몸 메시를 뼈 가중치로 부위(몸통·팔·다리·손·발·머리)를 나눠 복사 → 법선 방향으로 부풀리고 다듬어
      옷 껍질을 만들고, 지퍼·주머니·끈·패치는 그 표면에 광선을 쏴 붙인 작은 메시로 얹음.
"""
import json
import math
import os
import sys

import bmesh
import bpy
from mathutils import Matrix, Vector
from mathutils.bvhtree import BVHTree

argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
BODY_FBX, FACE_FBX, OUT, SET = argv[0], argv[1], os.path.abspath(argv[2]), argv[3]
TEAM = argv[4] if len(argv) > 4 else "HAWKS"
RENDER = len(argv) > 5 and argv[5] == "1"
NAME = os.path.basename(BODY_FBX).split("_")[0]
os.makedirs(OUT, exist_ok=True)


def log(m):
    print(f"FPG OUTFIT: {m}", flush=True)


def lin(h):
    """'#RRGGBB' (sRGB) → 선형 (r, g, b)."""
    c = [int(h[i:i + 2], 16) / 255 for i in (1, 3, 5)]
    return tuple(((x + 0.055) / 1.055) ** 2.4 if x > 0.04045 else x / 12.92 for x in c)


# 2D 시안과 같은 색 (Main.dc.html · Dress.dc.html)
TEAM_HEX = {"HAWKS": "#2F7BE0", "EAGLES": "#D9473B"}[TEAM]
TEAM_DK_HEX = {"HAWKS": "#1A3558", "EAGLES": "#5E2320"}[TEAM]
# 디지털 위장 4색 (바탕·밝은 얼룩·어두운 얼룩·잔 얼룩) + 픽셀 크기·얼룩 크기(cm) — 언리얼 M_FPG_Camo
CAMO = {
    "suit": (["#2C302A", "#3C4136", "#191B18", "#4A4F42"], 1.1, 7.0),
    "gsuit": (["#262A24", "#363B31", "#161816", "#43483C"], 1.1, 7.0),
}

PAL = {
    # 키: (sRGB, 거칠기, 금속도)
    # 비행 시 세트 — 2차(2026-12-08 사용자 "촌스러워보여. 더 어두운 색감, 디지털복도 괜찮아"):
    # 세이지·올리브 → 어두운 차콜·올리브 계열, 비행복·G-슈트는 디지털 위장(CAMO), 조끼·띠는 무광 검정에 가깝게
    "suit": ("#30342E", 0.88, 0.0),       # 비행복 (언리얼에선 CAMO 무늬, 이 색은 블렌더 미리보기·바탕)
    "suitdk": ("#23261F", 0.88, 0.0),
    "vest": ("#1F2220", 0.82, 0.0),       # 서바이벌 조끼 — 무광 검정 계열
    "pouch": ("#272A25", 0.82, 0.0),
    "gsuit": ("#2A2E27", 0.85, 0.0),
    "strap": ("#141615", 0.75, 0.0),      # 하네스 띠
    "chrome": ("#B8C0C8", 0.25, 1.0),     # 버클·지퍼 손잡이
    "zip": ("#25271F", 0.6, 0.0),
    "glove": ("#2B2622", 0.6, 0.0),       # 짙은 가죽 (2차: 밝은 갈색 → 거의 검정)
    "boot": ("#1E1C1A", 0.45, 0.0),
    "sole": ("#111111", 0.9, 0.0),
    "helmet": ("#3A3E40", 0.5, 0.0),      # 헬멧 셸 — 2차: 은백 → 무광 건메탈
    "helmetdk": ("#1E2022", 0.6, 0.0),
    "leather": ("#2A2420", 0.6, 0.0),     # 고글 끈
    "lens": ("#1C2A33", 0.08, 0.6),
    "mask": ("#3C3F44", 0.5, 0.0),
    "hose": ("#2E3034", 0.6, 0.0),
    "team": (TEAM_HEX, 0.6, 0.0),
    # 3차: 부대 색을 그대로 쓰면 언리얼 조명에서 형광처럼 튐 → 스카프·헬멧 줄·바지 옆줄·모자 띠는 어둡게 누른 부대 색
    "teamdk": (TEAM_DK_HEX, 0.85, 0.0),
    "valve": ("#55595E", 0.4, 0.6),        # 산소마스크 밸브
    "tag": ("#1E201D", 0.7, 0.0),          # 명찰 — 2차: 어두운 바탕
    "tagtext": ("#B9C0B4", 0.6, 0.0),
    "navy": ("#16233F", 0.7, 0.0),         # LAF 기 바탕
    "white": ("#EAF1F8", 0.7, 0.0),
    "red": ("#B5302A", 0.7, 0.0),
    "gold": ("#E8C15A", 0.35, 1.0),
    "patchbk": ("#1C1E22", 0.8, 0.0),
    "jacket": ("#5A6650", 0.55, 0.0),      # 세이지 그린 나일론 재킷
    "rib": ("#1E2024", 0.9, 0.0),          # 니트 깃·소매·밑단
    "pocket": ("#22251F", 0.8, 0.0),
    "pen": ("#C8CCD0", 0.3, 1.0),
    # 수여식 제복
    "dress": ("#141C2E", 0.6, 0.0),
    "dresslp": ("#121A2B", 0.32, 0.0),     # 깃 — 같은 감청에 살짝 광택 (공단)
    "shirt": ("#F4F6F8", 0.6, 0.0),
    "tie": ("#0E0F12", 0.5, 0.0),
    "shoe": ("#08090B", 0.15, 0.0),
    "visor": ("#101215", 0.12, 0.0),
    "green": ("#5C8F4C", 0.7, 0.0),
    "blue": ("#2F4A8A", 0.7, 0.0),
    "skin": ("#C99A7A", 0.55, 0.0),        # 블렌더 미리보기 전용
}
MATS = {}


def mat(key):
    if key in MATS:
        return MATS[key]
    hx, rough, metal = PAL[key]
    m = bpy.data.materials.new(f"M_{key}")
    m.use_nodes = True
    b = m.node_tree.nodes.get("Principled BSDF")
    b.inputs["Base Color"].default_value = (*lin(hx), 1)
    b.inputs["Roughness"].default_value = rough
    b.inputs["Metallic"].default_value = metal
    MATS[key] = m
    return m


# ---------------------------------------------------------------- 몸·얼굴 가져오기
bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.ops.import_scene.fbx(filepath=BODY_FBX)
bpy.ops.import_scene.fbx(filepath=FACE_FBX)


def bake_world(o):
    # 리깅(클라우드)한 얼굴 메시는 셰이프 키가 수백 개 — 키를 두면 transform 이 기본 키에 안 먹어 얼굴이 cm 크기로 남음 (D-65)
    if o.data.shape_keys:
        o.shape_key_clear()
    o.data.transform(o.matrix_world)
    o.parent = None
    o.matrix_world = Matrix.Identity(4)
    for m in list(o.modifiers):
        o.modifiers.remove(m)


body = bpy.data.objects[[n for n in bpy.data.objects.keys() if n.startswith("BodyMesh") and n.endswith("LOD0")][0]]
face = bpy.data.objects[[n for n in bpy.data.objects.keys() if n.startswith("FaceMesh") and n.endswith("LOD0")][0]]
for o in (body, face):
    bake_world(o)
for o in list(bpy.data.objects):
    if o not in (body, face):
        bpy.data.objects.remove(o, do_unlink=True)
BME = body.data
FME = face.data
gname = {g.index: g.name.lower() for g in body.vertex_groups}


def category(n):
    if any(k in n for k in ("foot", "ball", "toe", "ankle", "heel")):   # indextoe·middletoe 가 손으로 잡히지 않게 발을 먼저
        return "foot"
    if any(k in n for k in ("head", "neck", "facial")):
        return "head"
    if any(k in n for k in ("hand", "thumb", "index", "middle", "ring", "pinky")):
        return "hand"
    if any(k in n for k in ("thigh", "calf", "knee")):
        return "leg"
    if any(k in n for k in ("upperarm", "lowerarm", "elbow", "clavicle", "shoulder", "wrist")):
        return "arm"
    return "torso"


CAT = []
for v in BME.vertices:
    best = max(v.groups, key=lambda g: g.weight, default=None)
    CAT.append(category(gname.get(best.group, "")) if best else "torso")
POS = [v.co.copy() for v in BME.vertices]


def centroid(group):
    """메타휴먼 몸 메시의 뼈 그룹은 upperarm_fwd_l 같은 보조 뼈로 나뉘어 있음 → 이름 앞·뒤로 묶어 평균."""
    if group[-2:] in ("_l", "_r"):
        pre, suf = group[:-2], group[-2:]
        ids = {g.index for g in body.vertex_groups if g.name.lower().startswith(pre) and g.name.lower().endswith(suf)}
    else:
        ids = {g.index for g in body.vertex_groups if g.name.lower().startswith(group.split("_")[0])}
    pts = [v.co for v in BME.vertices for g in v.groups if g.group in ids and g.weight > 0.3]
    return sum(pts, Vector()) / len(pts) if pts else None


L = {g: centroid(g) for g in ("hand_l", "hand_r", "lowerarm_l", "lowerarm_r", "upperarm_l", "upperarm_r",
                               "thigh_l", "thigh_r", "calf_l", "calf_r", "neck_01", "spine_05", "pelvis")}
LEFT = 1.0 if L["hand_l"].x > 0 else -1.0   # 인물의 왼쪽이 +X 인지
log(f"landmarks {({k: tuple(round(c, 3) for c in v) for k, v in L.items() if v})} left={LEFT}")

BODY_BVH = BVHTree.FromObject(body, bpy.context.evaluated_depsgraph_get())
FACE_BVH = BVHTree.FromObject(face, bpy.context.evaluated_depsgraph_get())


def nearest_skin(p):
    """몸·얼굴 중 가까운 피부 — 얼굴 메시의 목 자락이 어깨 위를 덮고 있어서 둘 다 봐야 옷이 피부 밖에 놓임."""
    a = BODY_BVH.find_nearest(p)
    b = FACE_BVH.find_nearest(p)
    if a[0] is None:
        return b
    if b[0] is None:
        return a
    return a if a[3] <= b[3] else b
HEAD_TOP = max(v.co.z for v in FME.vertices)
# 몸 메시에는 목 뼈 그룹이 없음(목은 얼굴 메시) → 얼굴 메시 아래쪽 고리에서 목 중심을 잡음
# 얼굴 메시는 어깨·윗가슴까지 덮는 흉상이라 맨 아래 높이는 목이 아님 → 언리얼에서 뽑은 neck_01 소켓 높이(cm) 사용,
# 없으면 머리 꼭대기에서 28 cm 아래. 목 앞뒤 중심은 그 높이의 얼굴 메시 목 둘레 점 평균.
_nz = None
_bj = os.path.join(os.path.dirname(BODY_FBX), os.path.basename(BODY_FBX).replace("_body.fbx", "_body.json"))
if os.path.exists(_bj):
    with open(_bj, encoding="utf-8") as _f:
        _s = json.load(_f).get("sockets", {}).get("neck_01")
    if _s:
        _nz = _s[2] / 100.0 - 0.01
if _nz is None:
    _nz = HEAD_TOP - 0.28
_ny = [v.co.y for v in FME.vertices if abs(v.co.z - _nz) < 0.006 and abs(v.co.x) < 0.09]
L["neck_01"] = Vector((0.0, sum(_ny) / len(_ny), _nz))
OUT_OBJS = []
SKIN_BVH = None


def new_obj(name, bm_or_me, keys):
    if isinstance(bm_or_me, bmesh.types.BMesh):
        me = bpy.data.meshes.new(name)
        bm_or_me.to_mesh(me)
        bm_or_me.free()
    else:
        me = bm_or_me
    o = bpy.data.objects.new(name, me)
    bpy.context.collection.objects.link(o)
    for k in keys:
        o.data.materials.append(mat(k))
    OUT_OBJS.append(o)
    return o


def _apply(o, mod):
    dg = bpy.context.evaluated_depsgraph_get()
    me = bpy.data.meshes.new_from_object(o.evaluated_get(dg))
    o.modifiers.clear()
    o.data = me


def conform(o, c):
    """피부(몸·얼굴) 안으로 들어간 점을 밖으로, 얼굴 목 자락 밑에 깔린 점은 그 위로."""
    bm = bmesh.new()
    bm.from_mesh(o.data)
    project_out(bm, c, only_inside=True)
    bm.to_mesh(o.data)
    bm.free()


def finish(o, thick=0.0, subdiv=1, smooth=True):
    """부드럽게(서브디비전) → 피부 밖으로 다시 맞춤 → 두께. 모디파이어를 적용해 메시로 굳힘."""
    if subdiv:
        d = o.modifiers.new("s", "SUBSURF")
        d.levels = subdiv
        d.render_levels = subdiv
        _apply(o, d)
    if "clear" in o.keys():
        conform(o, o["clear"])
    if thick:
        s = o.modifiers.new("t", "SOLIDIFY")
        s.thickness = thick
        s.offset = -1
        s.use_rim = True
        _apply(o, s)
    if smooth:
        for p in o.data.polygons:
            p.use_smooth = True
    return o


# ---------------------------------------------------------------- 옷 껍질
_NECK_R = None


def neck_r(a):
    """목 중심(neck_01)에서 각도 a 방향 목 피부까지 수평 거리 (얼굴 메시 기준, 72 방향 표)."""
    global _NECK_R
    nc = L["neck_01"]
    if _NECK_R is None:
        _NECK_R = []
        c0 = Vector((0, nc.y, nc.z + 0.025))   # 승모근 비탈보다 위, 목 기둥만 닿는 높이
        for i in range(72):
            t = 2 * math.pi * i / 72
            d = Vector((math.cos(t), math.sin(t), 0))
            loc, _ = hit(FACE_BVH, c0 + d * 0.3, -d)
            _NECK_R.append((loc - c0).length if loc else 0.065)
    k = (a % (2 * math.pi)) / (2 * math.pi) * 72
    i = int(k) % 72
    f = k - int(k)
    return _NECK_R[i] * (1 - f) + _NECK_R[(i + 1) % 72] * f


def _neck_polar(co):
    nc = L["neck_01"]
    dx, dy = co.x, co.y - nc.y
    return math.atan2(dy, dx), math.hypot(dx, dy)


def neck_skirt(extra):
    """얼굴 메시 중 목둘레(목 반지름+extra) 바깥·목 중심 높이 +3 cm 아래 = 몸 메시 어깨 위 구멍을 덮는 피부 자락.
    윗옷 껍질에 붙여 어깨 위까지 덮고, 목둘레 선은 원으로."""
    nc = L["neck_01"]
    bm = bmesh.new()
    bm.from_mesh(FME)
    kill = []
    for v in bm.verts:
        a, r = _neck_polar(v.co)
        if v.co.z > nc.z + 0.03 or r < neck_r(a) + extra:
            kill.append(v)
    bmesh.ops.delete(bm, geom=kill, context="VERTS")
    me = bpy.data.meshes.new("neckskirt")
    bm.to_mesh(me)
    bm.free()
    return me


def snap_neck(bm, extra):
    """목둘레 열린 가장자리를 원(목 반지름+extra)으로 다시 맞춤 — 다듬기에서 오그라든 것 펴기."""
    nc = L["neck_01"]
    for v in bm.verts:
        if not v.is_boundary or v.co.z < nc.z - 0.12:
            continue
        a, r = _neck_polar(v.co)
        if r < 0.2:
            R = neck_r(a) + extra
            v.co.x = math.cos(a) * R
            v.co.y = nc.y + math.sin(a) * R


def shell(name, keep, off, key, smooth=10, factor=0.5, clear=None, neck=None):
    bm = bmesh.new()
    bm.from_mesh(BME)
    bm.verts.ensure_lookup_table()
    bmesh.ops.delete(bm, geom=[v for v in bm.verts if not keep(v.index, POS[v.index], CAT[v.index])], context="VERTS")
    # 메타휴먼 몸 메시는 발목·목 등에서 이음매 점이 겹쳐 있음 → 붙여야 다듬을 때 틈이 안 벌어짐
    bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=0.0008)
    if neck is not None:
        bm.from_mesh(neck_skirt(neck))
        bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=0.003)
    c = clear if clear is not None else off * 0.8
    if neck is not None:
        # 막은 판이 목 쪽으로 몰리지 않게: 피부에 붙이고 → 고르게 펴기를 몇 번 되풀이
        for _ in range(5):
            project_out(bm, off)
            for _ in range(4):
                bmesh.ops.smooth_vert(bm, verts=bm.verts, factor=0.5, use_axis_x=True, use_axis_y=True, use_axis_z=True)
    project_out(bm, off)
    for _ in range(smooth):
        bmesh.ops.smooth_vert(bm, verts=bm.verts, factor=factor, use_axis_x=True, use_axis_y=True, use_axis_z=True)
    if neck is not None:
        snap_neck(bm, neck)
    project_out(bm, c, only_inside=True)
    for _ in range(2):
        bmesh.ops.smooth_vert(bm, verts=bm.verts, factor=0.3, use_axis_x=True, use_axis_y=True, use_axis_z=True)
    if neck is not None:
        snap_neck(bm, neck)
    project_out(bm, c * 0.8, only_inside=True)
    o = new_obj(name, bm, [key])
    o["clear"] = c
    return o


def skin_bvh():
    global SKIN_BVH
    if SKIN_BVH is None:
        SKIN_BVH = bvh_of(body, face)
    return SKIN_BVH


def project_out(bm, off, only_inside=False):
    """각 점을 바깥쪽 피부(몸+얼굴 중 가장 바깥 면) 위 off 거리로.
    가장 가까운 피부 점과 그 법선을 찾고, 법선 바깥 5 cm 에서 되쏴 처음 닿는 면 = 가장 바깥 면
    (얼굴 목 자락이 몸을 덮은 곳도 자락 위로). 옷 법선이 아니라 피부 법선을 쓰므로 목 둘레에서 뾰족해지지 않음."""
    sk = skin_bvh()
    for v in bm.verts:
        loc, nrm, _, d = sk.find_nearest(v.co, 0.1)
        if loc is None:
            continue
        o2, n2, _, _ = sk.ray_cast(loc + nrm * 0.05, -nrm, 0.06)
        if o2 is not None:
            loc = o2
            nrm = n2 if n2.dot(nrm) > 0 else nrm
        if only_inside and (v.co - loc).dot(nrm) >= off:
            continue
        v.co = loc + nrm * off


def near(p, q, r):
    return q is not None and (p - q).length < r


def bvh_of(*objs):
    dg = bpy.context.evaluated_depsgraph_get()
    bm = bmesh.new()
    for o in objs:
        b2 = bmesh.new()
        b2.from_mesh(o.evaluated_get(dg).to_mesh())
        b2.transform(o.matrix_world)
        me = bpy.data.meshes.new("tmp")
        b2.to_mesh(me)
        b2.free()
        bm.from_mesh(me)
        bpy.data.meshes.remove(me)
    t = BVHTree.FromBMesh(bm)
    bm.free()
    return t


def hit(bvh, origin, direction):
    loc, nrm, _, _ = bvh.ray_cast(Vector(origin), Vector(direction).normalized(), 5.0)
    if loc is None:
        return None, None
    if nrm.dot(Vector(direction)) > 0:
        nrm = -nrm
    return loc, nrm


def front_pt(bvh, x, z, off=0.004, back=False):
    y0, d = (2.0, (0, -1, 0)) if back else (-2.0, (0, 1, 0))
    loc, nrm = hit(bvh, (x, y0, z), d)
    return (loc + nrm * off, nrm) if loc else (None, None)


def smooth_strap(bvh, pts, nrms, lift=0.006, it=5):
    """3차 r8: 어깨 위 점 + 가슴 경로를 이은 하네스 끈이 이음매에서 되돌아가며 비틀려 찢어진 판처럼 보였음 →
    너무 가까운·되돌아가는 점 빼고, 위치·법선을 이웃 평균으로 고른 뒤 표면(bvh)에 다시 붙임."""
    P, N = [], []
    for p, n in zip(pts, nrms):
        if P and (p - P[-1]).length < 0.01:
            continue
        if len(P) >= 2 and (p - P[-1]).dot(P[-1] - P[-2]) < 0:
            continue
        P.append(p.copy())
        N.append(n.normalized())
    for _ in range(it):
        P = [P[0]] + [(P[i - 1] + P[i] * 2 + P[i + 1]) / 4 for i in range(1, len(P) - 1)] + [P[-1]] if len(P) > 2 else P
        N = [N[0]] + [(N[i - 1] + N[i] * 2 + N[i + 1]).normalized() for i in range(1, len(N) - 1)] + [N[-1]] if len(N) > 2 else N
    out_p, out_n = [], []
    for p, n in zip(P, N):
        loc, nr, _, _ = bvh.find_nearest(p)
        if loc is None:
            out_p.append(p); out_n.append(n)
            continue
        nn = (nr + n).normalized()
        out_p.append(loc + nn * lift)
        out_n.append(nn)
    return out_p, out_n


def ribbon(name, pts, nrms, width, thick, key, closed=False):
    """표면 위 점 목록을 따라 납작한 띠(끈·지퍼)를 만듦."""
    pts = [p for p in pts]
    n = len(pts)
    bm = bmesh.new()
    rows = []
    for i in range(n):
        p = pts[i]
        a = pts[(i - 1) % n] if (closed or i > 0) else pts[i]
        b = pts[(i + 1) % n] if (closed or i < n - 1) else pts[i]
        t = (b - a).normalized()
        nr = nrms[i].normalized()
        s = t.cross(nr).normalized() * (width / 2)
        rows.append([bm.verts.new(p - s), bm.verts.new(p + s), bm.verts.new(p + s + nr * thick), bm.verts.new(p - s + nr * thick)])
    segs = n if closed else n - 1
    for i in range(segs):
        r0, r1 = rows[i], rows[(i + 1) % n]
        for k in range(4):
            bm.faces.new((r0[k], r0[(k + 1) % 4], r1[(k + 1) % 4], r1[k]))
    if not closed:
        bm.faces.new(rows[0][::-1])
        bm.faces.new(rows[-1])
    return new_obj(name, bm, [key])


def tube(name, pts, radius, key):
    cu = bpy.data.curves.new(name, "CURVE")
    cu.dimensions = "3D"
    cu.bevel_depth = radius
    cu.bevel_resolution = 4
    sp = cu.splines.new("NURBS")
    sp.points.add(len(pts) - 1)
    for i, p in enumerate(pts):
        sp.points[i].co = (p.x, p.y, p.z, 1)
    sp.use_endpoint_u = True
    sp.order_u = 3
    o = bpy.data.objects.new(name, cu)
    bpy.context.collection.objects.link(o)
    dg = bpy.context.evaluated_depsgraph_get()
    me = bpy.data.meshes.new_from_object(o.evaluated_get(dg))
    bpy.data.objects.remove(o, do_unlink=True)
    return new_obj(name, me, [key])


def frame(p, n, up=Vector((0, 0, 1))):
    """표면 점 p·법선 n 기준 좌표계 (x=옆, y=위, z=법선)."""
    z = n.normalized()
    x = up.cross(z)
    if x.length < 1e-4:
        x = Vector((1, 0, 0))
    x.normalize()
    y = z.cross(x).normalized()
    m = Matrix((x, y, z)).transposed().to_4x4()
    m.translation = p
    return m


def patch_conform(name, bvh, m, sx, sy, lift, thick, key, n=10):
    """3차 r8: 표면에 붙은 덧댐(포켓·무릎 패드) — 평평한 상자는 허벅지·무릎 곡면에서 떠 보였음.
    m(frame) 의 x·y 격자를 법선 반대로 쏴서 bvh 표면에 놓고 lift 만큼 띄운 뒤 두께 thick, 모서리 둥글게."""
    ax, ay, az = m.col[0].xyz, m.col[1].xyz, m.col[2].xyz
    c = m.col[3].xyz
    bm = bmesh.new()
    grid = []
    for j in range(n + 1):
        row = []
        for i in range(n + 1):
            q = c + ax * sx * (i / n - 0.5) + ay * sy * (j / n - 0.5)
            loc, nrm, _, _ = bvh.ray_cast(q + az * 0.05, -az, 0.12)
            if loc is None:
                loc, nrm = q, az
            row.append(bm.verts.new(loc + nrm * lift))
        grid.append(row)
    for j in range(n):
        for i in range(n):
            bm.faces.new((grid[j][i], grid[j][i + 1], grid[j + 1][i + 1], grid[j + 1][i]))
    # r13: 주름진 비행복 면에 그대로 붙이면 격자마다 꺾여 UE 에서 모자이크처럼 보였음 → 안쪽 점을 고르게
    for _ in range(6):
        bmesh.ops.smooth_vert(bm, verts=[v for v in bm.verts if not v.is_boundary], factor=0.6,
                              use_axis_x=True, use_axis_y=True, use_axis_z=True)
    o = new_obj(name, bm, [key])
    for f in o.data.polygons:
        f.use_smooth = True
    so = o.modifiers.new("so", "SOLIDIFY")
    so.thickness = thick
    so.offset = 1.0
    _apply(o, so)
    bv = o.modifiers.new("bv", "BEVEL")
    bv.width = min(0.003, thick * 0.45)
    bv.segments = 2
    _apply(o, bv)
    return o


def box(name, m, sx, sy, sz, key, bevel=0.004):
    bm = bmesh.new()
    bmesh.ops.create_cube(bm, size=1.0)
    bmesh.ops.scale(bm, vec=(sx, sy, sz), verts=bm.verts)
    bmesh.ops.translate(bm, vec=(0, 0, sz / 2), verts=bm.verts)
    if bevel:
        bmesh.ops.bevel(bm, geom=list(bm.edges), offset=min(bevel, sz / 2.2), segments=2, affect="EDGES")
    bm.transform(m)
    o = new_obj(name, bm, [key])
    return o


def flat(name, m, polys, key, lift=0.0, thick=0.002):
    """2D 다각형들(로컬 cm 아님, m)을 m 좌표계 평면에 두께를 줘서."""
    bm = bmesh.new()
    for poly in polys:
        vs = [bm.verts.new((x, y, lift)) for x, y in poly]
        f = bm.faces.new(vs)
        r = bmesh.ops.extrude_face_region(bm, geom=[f])
        top = [e for e in r["geom"] if isinstance(e, bmesh.types.BMVert)]
        bmesh.ops.translate(bm, vec=(0, 0, thick), verts=top)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bm.transform(m)
    o = new_obj(name, bm, [key])
    return o


def rect(w, h, cx=0.0, cy=0.0):
    return [(cx - w / 2, cy - h / 2), (cx + w / 2, cy - h / 2), (cx + w / 2, cy + h / 2), (cx - w / 2, cy + h / 2)]


def star(r, cx=0.0, cy=0.0):
    pts = []
    for i in range(10):
        a = math.pi / 2 + i * math.pi / 5
        rr = r if i % 2 == 0 else r * 0.42
        pts.append((cx + rr * math.cos(a), cy + rr * math.sin(a)))
    return pts


def disc(r, n=32, cx=0.0, cy=0.0):
    return [(cx + r * math.cos(2 * math.pi * i / n), cy + r * math.sin(2 * math.pi * i / n)) for i in range(n)]


def text_obj(name, s, m, size, key, depth=0.0015):
    cu = bpy.data.curves.new(name, "FONT")
    cu.body = s
    cu.size = size
    cu.extrude = depth
    cu.align_x = "CENTER"
    cu.align_y = "CENTER"
    o = bpy.data.objects.new(name, cu)
    bpy.context.collection.objects.link(o)
    o.matrix_world = m @ Matrix.Translation((0, 0, depth))
    dg = bpy.context.evaluated_depsgraph_get()
    me = bpy.data.meshes.new_from_object(o.evaluated_get(dg))
    me.transform(o.matrix_world)
    bpy.data.objects.remove(o, do_unlink=True)
    return new_obj(name, me, [key])


def ring_pts(bvh, center, z_of, n=48, off=0.004, radius=0.6):
    """중심 둘레로 수평 광선을 쏴 표면을 한 바퀴 따라가는 점."""
    pts, nrms = [], []
    for i in range(n):
        a = 2 * math.pi * i / n
        d = Vector((math.cos(a), math.sin(a), 0))
        z = z_of(a)
        o = Vector((center.x, center.y, z)) + d * radius
        loc, nrm = hit(bvh, o, -d)
        if loc:
            pts.append(loc + nrm * off)
            nrms.append(nrm)
    return pts, nrms


def slice_center(cat, z, side=0.0):
    pts = [POS[i] for i in range(len(POS)) if CAT[i] == cat and abs(POS[i].z - z) < 0.012
           and (side == 0 or POS[i].x * side > 0)]
    return sum(pts, Vector()) / len(pts)


def arm_patch_frame(side, t=0.32, lift=0.006):
    """위팔 바깥쪽 패치 자리 (side=+1 인물 왼쪽)."""
    s = "l" if side * LEFT > 0 else "r"
    ua, la = L[f"upperarm_{s}"], L[f"lowerarm_{s}"]
    c = ua.lerp(la, t)
    ad = (la - ua).normalized()
    out = Vector((-ad.z, 0, ad.x)) if ad.x * side > 0 else Vector((ad.z, 0, -ad.x))
    if out.z < 0:
        out = -out
    out = (out + Vector((0, -0.35, 0))).normalized()
    return c, out, ad


def patch_on(bvh, side, kind, t=0.32):
    c, out, ad = arm_patch_frame(side, t)
    loc, nrm = hit(bvh, c + out * 0.4, -out)
    if not loc:
        log(f"patch miss {side}")
        return
    m = frame(loc + nrm * 0.004, nrm, up=-ad)
    make_patch(kind, m, 1.0)


def make_patch(kind, m, scale):
    s = scale
    if kind == "flag":   # LAF 기 — 남색 바탕, 흰·빨간 줄, 금색 별 (게임 고유, 실존 국기 아님)
        flat("flag_bg", m, [rect(0.075 * s, 0.048 * s)], "navy", 0, 0.002)
        flat("flag_w", m, [rect(0.075 * s, 0.006 * s, 0, -0.012 * s)], "white", 0.002, 0.0008)
        flat("flag_r", m, [rect(0.075 * s, 0.006 * s, 0, -0.019 * s)], "red", 0.002, 0.0008)
        flat("flag_star", m, [star(0.011 * s, -0.022 * s, 0.009 * s)], "gold", 0.002, 0.0008)
    else:                # 부대 패치 — 검정 원판, 부대 색 테두리, 날개 문양
        flat("sq_bg", m, [disc(0.04 * s)], "patchbk", 0, 0.002)
        ring = disc(0.04 * s)
        inner = disc(0.033 * s)
        for i in range(len(ring)):
            j = (i + 1) % len(ring)
            flat("sq_rim", m, [[ring[i], ring[j], inner[j], inner[i]]], "team", 0.002, 0.0008)
        if TEAM == "HAWKS":   # 매 — 날개를 위로 접은 V
            wing = [(-0.028, 0.012), (0, -0.006), (0.028, 0.012), (0.018, 0.016), (0, 0.004), (-0.018, 0.016)]
            body_ = [(-0.004, 0.006), (0.004, 0.006), (0.006, -0.02), (0, -0.026), (-0.006, -0.02)]
        else:                 # 독수리 — 수평으로 편 넓은 날개
            wing = [(-0.03, 0.004), (-0.004, 0.0), (0, 0.006), (0.004, 0.0), (0.03, 0.004), (0.026, -0.006), (0, -0.008), (-0.026, -0.006)]
            body_ = [(-0.005, 0.016), (0.005, 0.016), (0.006, -0.02), (0, -0.026), (-0.006, -0.02)]
        flat("sq_wing", m, [[(x * s, y * s) for x, y in wing]], "team", 0.002, 0.0008)
        flat("sq_body", m, [[(x * s, y * s) for x, y in body_]], "gold", 0.0028, 0.0008)


def name_tag(bvh, side, z, w=0.1, h=0.032):
    x = 0.095 * side * LEFT
    p, n = front_pt(bvh, x, z, 0.003)
    if not p:
        return
    m = frame(p, n)
    box("tag", m, w, h, 0.004, "tag", 0.0015)
    text_obj("tagtext", NAME, m @ Matrix.Translation((0, 0, 0.004)), 0.018, "tagtext")


def wings_badge(m, s=1.0):
    """금 날개 휘장 (게임 고유 모양)."""
    pts = [(-0.045, 0.004), (-0.012, -0.004), (0, 0.006), (0.012, -0.004), (0.045, 0.004), (0.04, 0.010), (0.01, 0.004), (0, 0.014), (-0.01, 0.004), (-0.04, 0.010)]
    flat("wings", m, [[(x * s, y * s) for x, y in pts]], "gold", 0, 0.0015)
    flat("wings_c", m, [disc(0.007 * s, 16, 0, 0.005 * s)], "gold", 0.0015, 0.001)


# ---------------------------------------------------------------- 공통 부위
def is_suit(i, p, c):
    return c in ("torso", "arm", "leg")


def make_suit(off=0.014):
    return shell("suit", is_suit, off, "suit", smooth=12, clear=0.009, neck=0.008)


def collar(bvh, key, h=0.045, z=None, off=0.008, back_only=None):
    """목에 붙어 서는 깃. back_only=y 이면 목 중심보다 y 가 큰(뒤·옆) 쪽만 열린 띠로 (앞 V 열림을 가리지 않게)."""
    nc = L["neck_01"]
    z = z if z is not None else nc.z - 0.012
    pts, nrms = ring_pts(FACE_BVH, nc, lambda a: z + (0.012 if math.sin(a) > 0 else 0), off=off + 0.004, radius=0.25)
    closed = back_only is None
    if not closed:
        keep = [i for i, p in enumerate(pts) if (p - nc).normalized().y > back_only]
        # 링 순서를 이어지게: 앞쪽 빈 곳에서 시작
        k0 = next(i for i in range(len(pts)) if i in keep and (i - 1) % len(pts) not in keep)
        order = [(k0 + t) % len(pts) for t in range(len(pts))]
        order = [i for i in order if i in keep]
        pts, nrms = [pts[i] for i in order], [nrms[i] for i in order]
    bm = bmesh.new()
    lo = [bm.verts.new(p) for p in pts]
    hi = [bm.verts.new(p + Vector((0, 0, h)) + nrms[i] * 0.003) for i, p in enumerate(pts)]   # 목에 붙어 서는 깃
    n = len(pts)
    for i in range(n if closed else n - 1):
        j = (i + 1) % n
        bm.faces.new((lo[i], lo[j], hi[j], hi[i]))
    o = new_obj("collar", bm, [key])
    return finish(o, 0.004, 1)


BOOT_TOE = 0.45


def boots(off=0.026, top=0.30, key="boot"):   # 3차: 0.03 → 0.026 (오리발처럼 앞으로 길었음, 더 줄이면 발가락이 뚫림)
    """발가락 모양이 드러나지 않게: 발·종아리 아래 점(피부 + off)의 볼록 껍질 → 복셀로 고르게 → 다듬기 → 위 열기, 밑창 평평."""
    for side in (1, -1):
        bm = bmesh.new()
        for i, p in enumerate(POS):
            if p.z < top + 0.02 and p.x * side > 0.02 and CAT[i] != "hand":
                bm.verts.new(p)
        bm.verts.ensure_lookup_table()
        # 피부 법선 대신 같은 높이 단면의 중심에서 바깥으로 off (전체 중심을 쓰면 발 쪽으로 쏠려 정강이 앞이 안으로 들어감)
        pts = [v.co.copy() for v in bm.verts]
        fp = [p for p in pts if p.z < 0.12]
        fc = sum(fp, Vector()) / len(fp)
        for v in bm.verts:
            if v.co.z < 0.12:   # 발끝·뒤꿈치도 덮이게 발 중심에서 앞뒤로 조금 더
                dy = v.co.y - fc.y
                v.co.y += math.copysign(off * BOOT_TOE, dy) * min(1.0, abs(dy) / 0.06)
        for v in bm.verts:
            sl = [p for p in pts if abs(p.z - v.co.z) < 0.02] if v.co.z > 0.12 else \
                 [p for p in pts if abs(p.z - v.co.z) < 0.02 and abs(p.y - v.co.y) < 0.04]
            cx = sum(p.x for p in sl) / len(sl)
            cy = sum(p.y for p in sl) / len(sl) if v.co.z > 0.12 else v.co.y
            d = Vector((v.co.x - cx, v.co.y - cy, 0))
            if d.length > 1e-4:
                v.co += d.normalized() * off
            if v.co.z < 0.02:
                v.co.z -= 0.012
        # 발(발목 아래)과 목(발목 위)을 따로 볼록 껍질 → 합쳐 복셀로 녹임 (하나로 감싸면 스키 부츠처럼 정강이~발끝이 일직선)
        foot = [v for v in bm.verts if v.co.z < 0.115]
        shaft = [v.co.copy() for v in bm.verts if v.co.z > 0.075]
        bmesh.ops.delete(bm, geom=[v for v in bm.verts if v.co.z >= 0.115], context="VERTS")
        bmesh.ops.convex_hull(bm, input=bm.verts)
        b2 = bmesh.new()
        for c in shaft:
            b2.verts.new(c)
        bmesh.ops.convex_hull(b2, input=b2.verts)
        me2 = bpy.data.meshes.new("shaft")
        b2.to_mesh(me2)
        b2.free()
        bm.from_mesh(me2)
        bpy.data.meshes.remove(me2)
        o = new_obj(f"boot_{side}", bm, [key])
        r = o.modifiers.new("r", "REMESH")
        r.mode = "VOXEL"
        r.voxel_size = 0.006
        _apply(o, r)
        s = o.modifiers.new("sm", "SMOOTH")
        s.iterations = 12
        s.factor = 0.6
        _apply(o, s)
        bm = bmesh.new()
        bm.from_mesh(o.data)
        bmesh.ops.delete(bm, geom=[v for v in bm.verts if v.co.z > top], context="VERTS")
        zmin = min(v.co.z for v in bm.verts)
        for v in bm.verts:   # 밑창: 바닥 1 cm 평평
            if v.co.z < zmin + 0.01:
                v.co.z = zmin
        bm.to_mesh(o.data)
        bm.free()
        for p in o.data.polygons:
            p.use_smooth = True
        finish(o, 0.004, 1)
        # 밑창 테두리
    return None


def zipper(bvh, z0, z1, key="zip", x=0.0):
    pts, nrms = [], []
    for k in range(30):
        z = z0 + (z1 - z0) * k / 29
        p, n = front_pt(bvh, x, z, 0.002)
        if p:
            pts.append(p)
            nrms.append(n)
    ribbon("zipper", pts, nrms, 0.012, 0.002, key)
    box("zip_pull", frame(pts[0] + nrms[0] * 0.002, nrms[0]), 0.01, 0.022, 0.004, "chrome", 0.001)


def scarf(off=0.016):
    """3차: 둥근 관(튜브) 고리 → 목에 감긴 납작한 천 띠 + 앞에서 V 로 여민 끝자락, 어둡게 누른 부대 색."""
    nc = L["neck_01"]
    pts, nrms = ring_pts(FACE_BVH, nc, lambda a: nc.z - 0.004 + (0.008 if math.sin(a) > 0 else 0), off=off, radius=0.25)
    nrms = [Vector((n.x, n.y, 0)).normalized() for n in nrms]   # 띠가 목에 세워지게 (수평 법선)
    ribbon("scarf", pts, nrms, 0.034, 0.006, "teamdk", closed=True)
    # 앞에서 겹쳐 여민 끝자락 두 장 — 조끼 안으로 들어가는 V
    for side in (1, -1):
        p, n = front_pt(BODY_BVH, 0.012 * side, nc.z - 0.035, off + 0.004)
        if not p:
            continue
        m = frame(p, n, up=Vector((0.25 * side, 0, 1)))
        flat("scarf_end", m, [[(-0.022, 0.0), (0.022, 0.0), (0.006, -0.07), (-0.006, -0.07)]], "teamdk", 0.002 if side > 0 else 0.0, 0.004)


# ---------------------------------------------------------------- 비행 시 (flight)
def build_flight():
    suit = finish(make_suit(), 0.003, 1)

    # 목깃 대신 스카프가 목둘레를 덮음
    vest = shell("vest", lambda i, p, c: (c == "torso" and 0.93 < p.z)
                 or (c == "arm" and abs(p.x) < 0.15 and p.z > 1.38), 0.034, "vest", smooth=14, clear=0.026, neck=0.04)
    finish(vest, 0.005, 1)
    gs = shell("gsuit", lambda i, p, c: (c == "leg" and 0.40 < p.z) or (c == "torso" and p.z < 0.99), 0.03, "gsuit",
               smooth=12, clear=0.024)
    finish(gs, 0.004, 1)
    gl = shell("gloves", lambda i, p, c: c == "hand" or (c == "arm" and (near(p, L["hand_l"], 0.12) or near(p, L["hand_r"], 0.12))),
               0.006, "glove", smooth=3, clear=0.004)
    finish(gl, 0.002, 1)
    boots()
    scarf()
    vb = bvh_of(vest)
    gb = bvh_of(gs)
    # 하네스 — 어깨에서 내려와 허리 고리로, 가슴 띠
    for side in (1, -1):
        pts, nrms = [], []
        for k in range(9):   # 어깨 위 (뒤 → 앞)
            y = 0.06 - 0.12 * k / 8
            loc, nrm = hit(vb, (0.105 * side, y, 2.2), (0, 0, -1))
            if loc:
                pts.append(loc + nrm * 0.004)
                nrms.append(nrm)
        for k in range(18):  # 앞쪽 아래로
            z = 1.40 - (1.40 - 0.98) * k / 17
            x = (0.105 - 0.03 * k / 17) * side
            p, n = front_pt(vb, x, z)
            if p:
                pts.append(p)
                nrms.append(n)
        ribbon(f"harness_{side}", pts, nrms, 0.042, 0.006, "strap")
        for k in range(18):  # 뒤쪽 아래로
            pass
        # 다리 고리
        tc = slice_center("leg", 0.74, side)
        lp, ln = ring_pts(gb, tc, lambda a: 0.74 + 0.03 * math.sin(a), n=40, off=0.004, radius=0.4)
        ribbon(f"legloop_{side}", lp, ln, 0.042, 0.006, "strap", closed=True)
        p, n = front_pt(vb, 0.08 * side, 1.0)
        if p:
            box("buckle", frame(p + n * 0.006, n), 0.05, 0.04, 0.008, "chrome", 0.002)
    # 뒤쪽 X 띠
    for side in (1, -1):
        pts, nrms = [], []
        for k in range(16):
            z = 1.44 - 0.42 * k / 15
            x = side * (0.105 - 0.2 * k / 15)
            p, n = front_pt(vb, x, z, back=True)
            if p:
                pts.append(p)
                nrms.append(n)
        ribbon(f"harness_back_{side}", pts, nrms, 0.042, 0.006, "strap")
    # 가슴 띠·허리띠
    pts, nrms = [], []
    for k in range(14):
        x = -0.12 + 0.24 * k / 13
        p, n = front_pt(vb, x, 1.30, 0.011)
        if p:
            pts.append(p)
            nrms.append(n)
    ribbon("chest_strap", pts, nrms, 0.032, 0.005, "strap")
    p, n = front_pt(vb, 0.0, 1.30, 0.016)
    box("chest_buckle", frame(p, n), 0.055, 0.045, 0.01, "chrome", 0.002)
    wc = slice_center("torso", 0.99)
    wp, wn = ring_pts(vb, wc, lambda a: 0.985, n=48, off=0.004, radius=0.5)
    ribbon("belt", wp, wn, 0.045, 0.006, "strap", closed=True)
    # 조끼 주머니
    for side in (1, -1):
        for z in (1.14, 1.04):
            p, n = front_pt(vb, 0.1 * side, z, 0.0)
            if p:
                box("pouch", frame(p, n), 0.085, 0.085, 0.03, "pouch", 0.006)
        p, n = front_pt(gb, 0.12 * side, 0.62, 0.0)
        if p:
            box("gs_pocket", frame(p, n), 0.10, 0.12, 0.018, "pocket", 0.005)
    # 3차: 조끼가 밋밋함 → 등판 웨빙(가로 띠 여러 줄)·생존 키트 주머니, 가슴 무전기 주머니·덮개
    for z in (1.34, 1.29, 1.24, 1.19):
        pts, nrms = [], []
        for k in range(12):
            p, n = front_pt(vb, -0.12 + 0.24 * k / 11, z, 0.002, back=True)
            if p:
                pts.append(p)
                nrms.append(n)
        if len(pts) > 3:
            ribbon("vest_webbing", pts, nrms, 0.014, 0.003, "strap")
    p, n = front_pt(vb, 0.0, 1.07, 0.0, back=True)
    if p:
        m = frame(p, n)
        box("survival_kit", m, 0.20, 0.11, 0.045, "pouch", 0.01)
        box("survival_flap", m @ Matrix.Translation((0, 0.035, 0.045)), 0.205, 0.045, 0.006, "vest", 0.003)
    p, n = front_pt(vb, -0.075 * LEFT, 1.24, 0.0)
    if p:
        m = frame(p, n)
        box("radio_pouch", m, 0.055, 0.10, 0.035, "pouch", 0.006)
        box("radio_antenna", m @ Matrix.Translation((0.016, 0.07, 0.018)), 0.008, 0.05, 0.008, "strap", 0.002)
    for side in (1, -1):   # 앞 주머니 덮개
        for z in (1.14, 1.04):
            p, n = front_pt(vb, 0.1 * side, z, 0.0)
            if p:
                box("pouch_flap", frame(p, n) @ Matrix.Translation((0, 0.03, 0.03)), 0.089, 0.03, 0.005, "vest", 0.002)
    # G-슈트 옆 지퍼, 공기 호스
    for side in (1, -1):
        tc = slice_center("leg", 0.7, side)
        pts, nrms = [], []
        for k in range(16):
            z = 0.96 - 0.5 * k / 15
            c = slice_center("leg", max(z, 0.47), side) if z < 0.93 else tc
            loc, nrm = hit(gb, (c.x + 0.4 * side, c.y, z), (-side, 0, 0))
            if loc:
                pts.append(loc + nrm * 0.002)
                nrms.append(nrm)
        if len(pts) > 2:
            ribbon(f"gs_zip_{side}", pts, nrms, 0.01, 0.002, "zip")
    p, n = front_pt(gb, -0.14 * LEFT, 0.93, 0.01)
    if p:
        tube("gs_hose", [p, p + Vector((-0.05 * LEFT, -0.03, 0.04)), p + Vector((-0.08 * LEFT, 0.02, 0.10))], 0.012, "hose")
    name_tag(vb, 1, 1.36)
    patch_on(bvh_of(suit), 1, "flag")
    patch_on(bvh_of(suit), -1, "squadron")
    build_helmet(goggles=True, mask=True)


def build_helmet(goggles=True, mask=True):
    hc = Vector((0.0, 0.012, HEAD_TOP - 0.135))
    bm = bmesh.new()
    bmesh.ops.create_uvsphere(bm, u_segments=64, v_segments=40, radius=1.0)
    keep = []
    for v in bm.verts:
        d = v.co.normalized()
        loc, nrm = hit(FACE_BVH, hc + d * 0.5, -d)
        r = (loc - hc).length if loc else 0.12
        v.co = hc + d * (r + 0.02)
    for _ in range(25):
        bmesh.ops.smooth_vert(bm, verts=bm.verts, factor=0.5, use_axis_x=True, use_axis_y=True, use_axis_z=True)
    for v in bm.verts:   # 부드럽게 다듬은 뒤에도 머리에서 1.6 cm 이상
        loc, nrm, _, dd = FACE_BVH.find_nearest(v.co)
        if loc and dd < 0.016:
            v.co = loc + (v.co - loc).normalized() * 0.016
    dele = []
    for v in bm.verts:
        d = (v.co - hc).normalized()
        z = v.co.z
        if z < hc.z - 0.105:
            dele.append(v)
        elif d.y < -0.2 and z < hc.z + 0.05 and abs(d.x) < 0.75:   # 얼굴 창
            dele.append(v)
        elif d.y < 0.35 and abs(d.x) < 0.75 and z < hc.z - 0.03:  # 턱 아래 열림
            dele.append(v)
    bmesh.ops.delete(bm, geom=dele, context="VERTS")
    h = new_obj("helmet", bm, ["helmet"])
    finish(h, 0.007, 1)
    hb = bvh_of(h)
    # 가운데 부대 색 줄
    pts, nrms = [], []
    for k in range(30):
        a = math.radians(-60 + 200 * k / 29)
        d = Vector((0, -math.cos(a), math.sin(a)))
        loc, nrm = hit(hb, hc + d * 0.5, -d)
        if loc:
            pts.append(loc + nrm * 0.001)
            nrms.append(nrm)
    ribbon("helmet_stripe", pts, nrms, 0.022, 0.0015, "teamdk")
    # 귀 덮개
    for side in (1, -1):
        loc, nrm = hit(hb, hc + Vector((0.5 * side, 0.0, -0.06)), (-side, 0, 0))
        if loc:
            m = frame(loc, nrm, up=Vector((0, 0, 1)))
            flat("earcup", m, [disc(0.04, 24)], "helmetdk", 0, 0.012)
    if goggles:
        gz = hc.z + 0.085
        sp, sn = [], []
        for k in range(48):
            a = 2 * math.pi * k / 48
            d = Vector((math.cos(a), math.sin(a), 0))
            z = gz - 0.03 * max(0.0, math.sin(a))   # 뒤로 갈수록 살짝 낮게
            loc, nrm = hit(hb, Vector((hc.x, hc.y, z)) + d * 0.5, -d)
            if loc:
                sp.append(loc + nrm * 0.002)
                sn.append(nrm)
        ribbon("goggle_strap", sp, sn, 0.028, 0.003, "leather", closed=True)
        for side in (1, -1):
            loc, nrm = hit(hb, (0.042 * side, -0.5, gz), (0, 1, 0))
            if not loc:
                continue
            m = frame(loc + nrm * 0.004, nrm)
            flat("goggle_frame", m, [disc(0.033, 32)], "chrome", 0, 0.016)
            flat("goggle_lens", m, [disc(0.026, 32)], "lens", 0.016, 0.003)
        loc, nrm = hit(hb, (0.0, -0.5, gz - 0.002), (0, 1, 0))
        if loc:
            box("goggle_bridge", frame(loc + nrm * 0.006, nrm), 0.03, 0.012, 0.01, "chrome", 0.002)
    if mask:
        # 한쪽(인물 오른쪽)에 걸어 둔 산소마스크 + 호스
        side = -LEFT
        mc = Vector((0.075 * side, -0.085, hc.z - 0.135))
        # 3차: 반구 덩어리 → 코 쪽이 좁은 물방울 단면의 컵(뒤 열림) + 앞 밸브
        bm = bmesh.new()
        rings = []
        nseg = 28
        for r in range(7):
            t = r / 6
            rx, ry, dz = 0.040 * (1 - 0.42 * t * t), 0.052 * (1 - 0.48 * t * t), 0.062 * math.sin(t * math.pi / 2)
            ring = []
            for k in range(nseg):
                th = 2 * math.pi * k / nseg
                x = rx * math.cos(th) * (1 - 0.38 * max(0.0, math.sin(th)))   # 위(코)가 좁게
                y = ry * math.sin(th) + 0.008 * t
                ring.append(bm.verts.new((x, -(dz - 0.01), y)))   # 앞 = -y
            rings.append(ring)
        for r in range(6):
            for k in range(nseg):
                j = (k + 1) % nseg
                bm.faces.new((rings[r][k], rings[r][j], rings[r + 1][j], rings[r + 1][k]))
        bm.faces.new(rings[-1][::-1])
        rot = Matrix.Rotation(math.radians(-35 * side), 4, "Z") @ Matrix.Rotation(math.radians(20), 4, "X")
        bm.transform(rot)
        bmesh.ops.translate(bm, vec=mc, verts=bm.verts)
        mo = new_obj("mask", bm, ["mask"])
        finish(mo, 0.004, 1)
        fwd = (rot @ Vector((0, -1, 0, 0))).to_3d().normalized()
        vm = frame(mc + fwd * 0.052 + (rot @ Vector((0, 0, -0.006, 0))).to_3d(), fwd)
        flat("mask_valve", vm, [disc(0.014, 20)], "valve", 0, 0.012)
        flat("mask_valve_cap", vm, [disc(0.009, 20)], "strap", 0.012, 0.004)
        hose = [mc + Vector((0.0, -0.03, -0.05)), mc + Vector((0.01 * side, -0.07, -0.12)),
                mc + Vector((0.03 * side, -0.06, -0.22)), Vector((0.11 * side, -0.17, 1.22))]
        tube("mask_hose", hose, 0.011, "hose")
        tube("mask_strap", [mc + Vector((0.02 * side, 0.03, 0.02)), hc + Vector((0.11 * side, 0.02, -0.06))], 0.005, "leather")


# ---------------------------------------------------------------- 대기실 (ground) — 비행복 + MA-1형 재킷
def build_ground():
    finish(make_suit(), 0.003, 1)

    boots()
    hl, hr = L["hand_l"], L["hand_r"]
    jk = shell("jacket", lambda i, p, c: (c == "torso" and p.z > 0.9) or (c == "arm" and not near(p, hl, 0.1) and not near(p, hr, 0.1)),
               0.036, "jacket", smooth=16, clear=0.028, neck=0.012)
    # 니트 밑단·소매 (경계에서 7 cm 안쪽 면) → rib 재질
    jk.data.materials.append(mat("rib"))
    zmin = min(v.co.z for v in jk.data.vertices if abs(v.co.x) < 0.2)
    for p in jk.data.polygons:
        c = p.center
        if (abs(c.x) < 0.25 and c.z < zmin + 0.065) or near(c, hl, 0.17) or near(c, hr, 0.17):
            p.material_index = 1
    finish(jk, 0.005, 1)
    collar(BODY_BVH, "rib", h=0.05, off=0.03)
    jb = bvh_of(jk)
    zipper(jb, L["neck_01"].z - 0.06, zmin + 0.01, "zip")
    scarf(0.03)
    # 소매 펜 포켓 (인물 왼팔)
    c, out, ad = arm_patch_frame(1, 0.55)
    loc, nrm = hit(jb, c + out * 0.4, -out)
    if loc:
        m = frame(loc, nrm, up=-ad)
        box("sleeve_pocket", m, 0.06, 0.12, 0.012, "pocket", 0.003)
        for k in range(3):
            box("pen", m @ Matrix.Translation((-0.018 + 0.018 * k, 0.065, 0.012)), 0.008, 0.03, 0.008, "pen", 0.002)
    # 옆 주머니
    for side in (1, -1):
        p, n = front_pt(jb, 0.12 * side, 1.07, 0.0)
        if p:
            flat("jk_pocket", frame(p, n, up=Vector((0.35 * side, 0, 1))), [rect(0.02, 0.15)], "pocket", 0.0, 0.003)
    patch_on(jb, 1, "flag")
    p, n = front_pt(jb, -0.1 * LEFT, 1.33, 0.004)
    if p:
        make_patch("squadron", frame(p, n), 1.25)
    name_tag(jb, 1, 1.33)


# ---------------------------------------------------------------- 수여식 제복 (dress)
def straight_legs(o):
    """정복 바지: 무릎 아래를 곧게 — 다리 단면 중심에서 반지름을 아래로 갈수록 덜 줄게 (몸에 붙는 쫄바지 모양 방지)."""
    cache = {}
    for v in o.data.vertices:
        if v.co.z > 0.84 or abs(v.co.x) < 0.015:
            continue
        side = 1 if v.co.x > 0 else -1
        zk = round(max(v.co.z, 0.1), 2)
        if (zk, side) not in cache:
            cache[(zk, side)] = slice_center("leg", zk, side)
        c = cache[(zk, side)]
        d = Vector((v.co.x - c.x, v.co.y - c.y, 0))
        r = d.length
        # 3차: 허벅지까지 여유 (쫄바지·엉덩이 윤곽 방지) — 위로 갈수록 넓게, 0.66~0.84 는 서서히 약하게
        want = 0.074 + (v.co.z - 0.06) * 0.03
        fade = max(0.0, min(1.0, (0.84 - v.co.z) / 0.18))
        if 1e-4 < r < want:
            v.co += d.normalized() * (want - r) * 0.85 * fade
    bm = bmesh.new()
    bm.from_mesh(o.data)
    low = [v for v in bm.verts if v.co.z < 0.84 and not v.is_boundary]
    for _ in range(10):
        bmesh.ops.smooth_vert(bm, verts=low, factor=0.5, use_axis_x=True, use_axis_y=True, use_axis_z=False)
    crotch = [v for v in bm.verts if abs(v.co.x) < 0.09 and 0.74 < v.co.z < 1.0 and not v.is_boundary]
    for _ in range(25):   # 앞섶 가운데 불룩한 모양을 펴기
        bmesh.ops.smooth_vert(bm, verts=crotch, factor=0.5, use_axis_x=True, use_axis_y=True, use_axis_z=True)
    project_out(bm, 0.012, only_inside=True)
    bm.to_mesh(o.data)
    bm.free()


def build_dress():
    hl, hr = L["hand_l"], L["hand_r"]
    # 바지 (다리 + 엉덩이)
    tr = shell("trousers", lambda i, p, c: (c == "leg" and p.z > 0.06) or (c == "torso" and p.z < 1.04), 0.022, "dress", smooth=14, clear=0.016)
    straight_legs(tr)
    finish(tr, 0.004, 1)
    trb = bvh_of(tr)
    # 바지 옆줄 (부대 색)
    for side in (1, -1):
        pts, nrms = [], []
        for k in range(30):
            z = 0.98 - 0.9 * k / 29
            c = slice_center("leg", max(min(z, 0.88), 0.1), side)
            loc, nrm = hit(trb, (c.x + 0.4 * side, c.y, z), (-side, 0, 0))
            if loc:
                pts.append(loc + nrm * 0.0015)
                nrms.append(nrm)
        ribbon(f"trouser_stripe_{side}", pts, nrms, 0.02, 0.0015, "teamdk")
    # 구두
    boots(off=0.012, top=0.10, key="shoe")
    # 셔츠 (재킷 V 열림 안쪽) + 흰 깃
    shirt = shell("shirt", lambda i, p, c: c == "torso" and p.z > 1.12, 0.008, "shirt", smooth=10, clear=0.006, neck=0.004)
    finish(shirt, 0.002, 1)
    sb = bvh_of(shirt)
    collar(BODY_BVH, "shirt", h=0.028, off=0.004)   # 3차: 낮고 목에 붙게 — 재킷 깃 위로 살짝만
    # 재킷 — 엉덩이까지 내려오는 정복
    jk = shell("jacket", lambda i, p, c: (c in ("torso", "leg") and p.z > 0.84 and not (abs(p.x) < 0.07 and p.z < 0.97 and -0.03 < p.y < 0.03)) or (c == "arm" and not near(p, hl, 0.085) and not near(p, hr, 0.085)),
               0.03, "dress", smooth=16, clear=0.024, neck=0.01)
    # 앞자락을 곧게 내려뜨림 — 몸에 붙인 껍질이라 사타구니 윤곽이 드러나는 것을 앞판으로 가림
    ys = [v.co.y for v in jk.data.vertices if v.co.z < 0.98 and abs(v.co.x) < 0.1]
    if ys:
        yf = min(ys) - 0.006
        for v in jk.data.vertices:
            if v.co.y < -0.02 and v.co.z < 1.08:
                wx = max(0.0, 1.0 - max(0.0, abs(v.co.x) - 0.06) / 0.08)
                wz = max(0.0, min(1.0, (1.08 - v.co.z) / 0.1))
                w = wx * wz
                if w > 0 and v.co.y > yf:
                    v.co.y += (yf - v.co.y) * w
    # 3차: 뒷자락도 곧게 — 엉덩이 가장 튀어나온 곳에서 수직으로 떨어지게 (엉덩이 윤곽·골이 드러났음)
    yb = [v.co.y for v in jk.data.vertices if 0.86 < v.co.z < 1.0 and abs(v.co.x) < 0.1]
    if yb:
        yb = max(yb) + 0.006
        for v in jk.data.vertices:
            if v.co.y > 0.0 and v.co.z < 1.14:
                wx = max(0.0, 1.0 - max(0.0, abs(v.co.x) - 0.10) / 0.08)
                wz = max(0.0, min(1.0, (1.14 - v.co.z) / 0.12))
                w = wx * wz
                if w > 0 and v.co.y < yb:
                    v.co.y += (yb - v.co.y) * w
    # 앞 V 자 열림 (셔츠·넥타이가 보이게)
    nc = L["neck_01"]
    vz = 1.27
    bm = bmesh.new()
    bm.from_mesh(jk.data)
    dele = [f for f in bm.faces if f.calc_center_median().y < -0.02 and f.calc_center_median().z > vz
            and abs(f.calc_center_median().x) < 0.075 * (f.calc_center_median().z - vz) / (nc.z - vz) + 0.002]
    bmesh.ops.delete(bm, geom=dele, context="FACES")
    # 3차: 면을 지운 V 가장자리가 톱니 → 가장자리 점을 곧은 V 선 위로 옮기고 그 둘레를 다듬음
    edge_vs = [v for v in bm.verts if v.is_boundary and v.co.y < -0.0 and v.co.z > vz - 0.01 and v.co.z < nc.z - 0.005]
    for v in edge_vs:
        t = max(0.0, (v.co.z - vz) / (nc.z - vz))
        v.co.x = math.copysign(0.075 * t + 0.002, v.co.x if abs(v.co.x) > 1e-4 else 1.0)
    ring = set(edge_vs)
    for v in edge_vs:
        for e in v.link_edges:
            ring.add(e.other_vert(v))
    inner = [v for v in ring if v not in edge_vs]
    for _ in range(4):
        bmesh.ops.smooth_vert(bm, verts=inner, factor=0.5, use_axis_x=True, use_axis_y=True, use_axis_z=True)
    bm.to_mesh(jk.data)
    bm.free()
    # 3차: 깃(라펠)을 따로 띠로 얹으면 계단·얼룩이 생김 → 재킷 면 자체에서 열림 가장자리 띠를 깃 재질로
    jk.data.materials.append(mat("dresslp"))
    for f in jk.data.polygons:
        c = f.center
        if c.y > -0.0 or c.z < vz - 0.03:
            continue
        t = max(0.0, min(1.0, (c.z - vz) / (nc.z - vz)))
        edge = 0.075 * t + 0.002
        if abs(c.x) < edge + 0.035 + 0.025 * t:
            f.material_index = 1
    finish(jk, 0.006, 1)
    # 3차: 재킷 뒷깃 — 셔츠 깃이 흰 고리처럼 보이지 않게 뒤·옆을 감청 깃으로 덮음 (앞 V 는 열어 둠)
    collar(BODY_BVH, "dress", h=0.04, off=0.012, back_only=-0.2)
    jb = bvh_of(jk)
    # 넥타이 — 셔츠 앞을 따라
    pts = []
    for k in range(14):
        z = nc.z - 0.035 - (nc.z - 0.035 - vz + 0.03) * k / 13
        p, n = front_pt(sb, 0.0, z, 0.002)
        if p:
            pts.append((p, n))
    if pts:
        # 3차: 셔츠 곡면을 따르는 띠는 마디마다 음영이 달라 회색 계단처럼 보였음 → 곧게 늘어진 한 장(넓어지다 끝이 뾰족)
        top, bot = pts[0][0], pts[-1][0]
        nn = sum((n for p, n in pts), Vector()).normalized()
        mid = (top + bot) / 2
        L_ = (top - bot).length
        lift = max(0.0, max(((p - mid).dot(nn)) for p, n in pts)) + 0.003
        m = frame(mid + nn * lift, nn, up=(top - bot).normalized())
        h = L_ / 2
        flat("tie", m, [[(-0.016, h), (0.016, h), (0.026, -h + 0.03), (0.0, -h), (-0.026, -h + 0.03)]], "tie", 0, 0.004)
        box("tie_knot", m @ Matrix.Translation((0, h + 0.008, 0.0)), 0.032, 0.026, 0.012, "tie", 0.005)
    # 금단추 — 더블 6개
    for side in (1, -1):
        for z in (1.2, 1.1, 1.0):
            p, n = front_pt(jb, 0.06 * side, z, 0.0)
            if p:
                flat("button", frame(p, n), [disc(0.0085, 20)], "gold", 0, 0.004)
    # 어깨 견장 (금)
    for side in (1, -1):
        loc, nrm = hit(jb, (0.17 * side, 0.0, 2.2), (0, 0, -1))
        if loc:
            m = frame(loc + nrm * 0.003, nrm, up=Vector((side, 0, 0)))
            box("epaulette", m, 0.05, 0.13, 0.006, "dresslp", 0.003)
            for k in range(3):
                flat("ep_bar", m @ Matrix.Translation((0, -0.03 + 0.025 * k, 0.006)), [rect(0.046, 0.006)], "gold", 0, 0.001)
    # 소매 금줄 — 계급 (대위 = 2줄, 2D 시안 기본값)
    for s, hnd in (("l", hl), ("r", hr)):
        la = L[f"lowerarm_{s}"]
        ad = (hnd - la).normalized()
        for k in range(2):
            c = hnd - ad * (0.13 + 0.018 * k)
            pts, nrms = [], []
            up = Vector((0, 0, 1))
            u = ad.cross(up).normalized()
            w = ad.cross(u).normalized()
            for i in range(36):
                a = 2 * math.pi * i / 36
                d = u * math.cos(a) + w * math.sin(a)
                loc, nrm = hit(jb, c + d * 0.3, -d)
                if loc:
                    pts.append(loc + nrm * 0.0015)
                    nrms.append(nrm)
            if len(pts) > 8:
                ribbon("sleeve_stripe", pts, nrms, 0.01, 0.0015, "gold", closed=True)
    # 날개 휘장·약장 (인물 왼가슴), 금 명찰 (오른가슴)
    p, n = front_pt(jb, 0.1 * LEFT, 1.34, 0.002)
    if p:
        wings_badge(frame(p, n), 1.0)
    p, n = front_pt(jb, 0.1 * LEFT, 1.30, 0.002)
    if p:
        m = frame(p, n)
        cols = ["team", "gold", "green", "red", "white", "blue"]
        for k, ck in enumerate(cols):
            flat("ribbon", m, [rect(0.022, 0.008, -0.022 + 0.022 * (k % 3), 0.004 - 0.009 * (k // 3))], ck, 0, 0.003)
    p, n = front_pt(jb, -0.1 * LEFT, 1.31, 0.002)
    if p:
        m = frame(p, n)
        box("nameplate", m, 0.075, 0.018, 0.003, "gold", 0.001)
        text_obj("nameplate_text", NAME, m @ Matrix.Translation((0, 0, 0.003)), 0.013, "dress", 0.0008)
    build_cap()


def build_cap():
    """정모 — 남색 몸통, 부대 색 띠, 검정 챙, 금 턱끈·모표."""
    hc = Vector((0.0, 0.012, HEAD_TOP - 0.135))
    z0 = HEAD_TOP - 0.075
    bm = bmesh.new()
    rows = []
    prof = [(z0, 0.0), (z0 + 0.045, 0.004), (z0 + 0.075, 0.03), (z0 + 0.082, 0.022), (z0 + 0.085, -0.04)]
    for zz, grow in prof:
        row = []
        for i in range(48):
            a = 2 * math.pi * i / 48
            d = Vector((math.cos(a), math.sin(a), 0))
            loc, nrm = hit(FACE_BVH, Vector((hc.x, hc.y, z0)) + d * 0.5, -d)
            r = ((loc - Vector((hc.x, hc.y, z0))).length if loc else 0.1) + 0.012
            # 앞이 위로 솟는 정모 윤곽
            rise = 0.025 * max(0.0, -math.sin(a)) if zz > z0 + 0.06 else 0.0
            row.append(bm.verts.new(Vector((hc.x, hc.y, zz + rise)) + d * (r + grow)))
        rows.append(row)
    for r0, r1 in zip(rows, rows[1:]):
        for i in range(48):
            j = (i + 1) % 48
            bm.faces.new((r0[i], r0[j], r1[j], r1[i]))
    bm.faces.new(rows[-1])
    cap = new_obj("cap", bm, ["dress"])
    finish(cap, 0.004, 1)
    cb = bvh_of(cap)
    bp, bn = ring_pts(cb, hc, lambda a: z0 + 0.022, n=48, off=0.0015, radius=0.5)
    ribbon("cap_band", bp, bn, 0.03, 0.0015, "teamdk", closed=True)
    # 챙
    bm = bmesh.new()
    vs = []
    for i in range(17):
        a = math.radians(200 + 140 * i / 16)
        d = Vector((math.cos(a), math.sin(a), 0))
        loc, nrm = hit(cb, Vector((hc.x, hc.y, z0 + 0.006)) + d * 0.5, -d)
        p = loc if loc else Vector((hc.x, hc.y, z0)) + d * 0.11
        vs.append((bm.verts.new(p), bm.verts.new(p + d * 0.06 * math.sin(math.pi * i / 16) + Vector((0, 0, -0.022 * math.sin(math.pi * i / 16))))))
    for (a0, b0), (a1, b1) in zip(vs, vs[1:]):
        bm.faces.new((a0, a1, b1, b0))
    v = new_obj("visor", bm, ["visor"])
    finish(v, 0.004, 1)
    # 턱끈·모표
    loc, nrm = hit(cb, (0, -0.5, z0 + 0.012), (0, 1, 0))
    if loc:
        cord = []
        for i in range(13):
            x = -0.09 + 0.18 * i / 12
            l2, n2 = hit(cb, (x, -0.5, z0 + 0.012), (0, 1, 0))
            if l2:
                cord.append(l2 + n2 * 0.004)
        if len(cord) > 3:
            tube("chin_cord", cord, 0.003, "gold")
    loc, nrm = hit(cb, (0, -0.5, z0 + 0.06), (0, 1, 0))
    if loc:
        m = frame(loc + nrm * 0.002, nrm)
        wings_badge(m, 0.7)
        flat("cap_star", m @ Matrix.Translation((0, 0.004, 0.0015)), [star(0.009)], "gold", 0, 0.0015)


# ---------------------------------------------------------------- 전술 비행복 (tactical) — D-65, 2026-12-11 사용자 시안
# 짙은 청회색·차콜 가죽풍 원피스. 스탠드 칼라·중앙 지퍼·가슴 패널 솔기와 퀼팅 패드·왼가슴 엠블럼·오른가슴 명찰·왼팔 국기·오른팔 엠블럼,
# 허리 벨트·분절 팔 패드·허벅지 G슈트 패드·큰 무릎 보호대·정강이 패드·검은 롱부츠·검은 가죽 장갑, 등에 세로 리브 등 패드와 하네스.
# 잭(LANCER)은 앞 Y 하네스·가슴 가로끈·허벅지 끈까지, 제인(HALO)은 앞이 깔끔(앞 하네스 없음). 헬멧(짙은 쉘·검은 바이저)은 손 옆에 듦.
# 몸은 메타휴먼 A 자세 그대로 (헬멧을 옆구리에 끼는 자세는 리깅·포즈 단계 몫).
PAL.update({
    "txsuit": ("#2A3038", 0.62, 0.0),     # 짙은 청회색 가죽
    "txpad": ("#343B44", 0.6, 0.0),       # 퀼팅·리브 패드 (조금 밝게)
    "txseam": ("#121519", 0.8, 0.0),      # 솔기 홈
    "txstrap": ("#15171A", 0.75, 0.0),    # 하네스·벨트 웨빙
    "txhard": ("#23272C", 0.38, 0.0),     # 무릎·정강이 보호대 (단단한 쉘)
    "txboot": ("#0E0F11", 0.5, 0.0),
    "txsole": ("#070708", 0.9, 0.0),
    "txglove": ("#101113", 0.42, 0.0),
    "txhelmet": ("#2B3038", 0.42, 0.0),
    "txvisor": ("#040506", 0.04, 0.4),
    "txglow": ("#3A8DFF", 0.3, 0.0),      # 잭 왼가슴 엠블럼 파란빛 (언리얼에서 Emissive)
    "txbuckle": ("#5C636B", 0.3, 0.9),
})
EMISSIVE = {"txglow": 6.0}


def J(name):
    """언리얼 소켓 위치(cm, 정면 +Y) → 블렌더 몸 좌표(m, 정면 -Y)."""
    with open(_bj, encoding="utf-8") as f:
        s = json.load(f)["sockets"].get(name)
    return Vector((s[0] / 100, -s[1] / 100, s[2] / 100)) if s else None


def seg_t(p, a, b):
    ab = b - a
    t = (p - a).dot(ab) / max(ab.length_squared, 1e-9)
    q = a + ab * max(0.0, min(1.0, t))
    return t, (p - q)


def sstep(e0, e1, x):
    t = max(0.0, min(1.0, (x - e0) / (e1 - e0)))
    return t * t * (3 - 2 * t)


def band_(d, w, soft=0.003):
    return 1 - sstep(w / 2 - soft, w / 2, abs(d))


def build_tactical():
    jack = NAME == "LANCER"
    sideL = "l" if LEFT > 0 else "r"
    pel, sp3, sp5, nk = J("pelvis"), J("spine_03"), J("spine_05"), L["neck_01"]
    arms = {}
    for s in ("l", "r"):
        arms[s] = (J(f"upperarm_{s}"), J(f"lowerarm_{s}"), J(f"hand_{s}"), J(f"thigh_{s}"), J(f"calf_{s}"), J(f"foot_{s}"))
    belt_z = pel.z + 0.075
    chest_z = sp5.z
    knee_z = sum(arms[s][4].z for s in arms) / 2
    log(f"tactical belt {belt_z:.3f} chest {chest_z:.3f} knee {knee_z:.3f}")

    suit = make_suit(0.011)
    suit.data.materials.clear()
    for k in ("txsuit", "txpad", "txseam"):
        suit.data.materials.append(mat(k))
    finish(suit, 0.0, 1)
    me = suit.data
    n = len(me.vertices)
    disp = [0.0] * n
    cls = [0] * n   # 0 suit 1 pad 2 seam
    for i, v in enumerate(me.vertices):
        p, nr = v.co, v.normal
        d = 0.0
        pad = 0.0
        seam = 0.0
        front = -nr.y
        back = nr.y
        ax = abs(p.x)
        torso = CAT_NEAR(p) == "torso"
        # 가슴 패드 (가로 퀼팅) + 테두리 솔기
        if torso and front > 0.2:
            z0, z1 = chest_z - 0.16, chest_z + 0.035
            for s in (1, -1):
                cx = 0.085 * s
                m = (1 - sstep(0.055, 0.07, abs(p.x - cx))) * sstep(z0, z0 + 0.012, p.z) * (1 - sstep(z1 - 0.012, z1, p.z))
                if m > 0:
                    q = 0.5 + 0.5 * math.cos((p.z - z0) / 0.03 * 2 * math.pi)
                    d += m * (0.005 + 0.005 * q)
                    pad = max(pad, m)
                    seam = max(seam, m * (1 - q) * 0.0)
            # 패드 둘레 솔기 (네모 테두리)
            for s in (1, -1):
                cx = 0.085 * s
                inx = abs(p.x - cx) < 0.075
                inz = z0 - 0.006 < p.z < z1 + 0.006
                if inz and abs(abs(p.x - cx) - 0.072) < 0.005:
                    seam = 1.0
                if inx and (abs(p.z - (z0 - 0.004)) < 0.005 or abs(p.z - (z1 + 0.004)) < 0.005):
                    seam = 1.0
            # 어깨 요크 솔기, 배 패널 가로 솔기 두 줄
            if abs(p.z - (chest_z + 0.07)) < 0.005:
                seam = 1.0
            if belt_z + 0.03 < p.z < chest_z - 0.17:
                for zz in (belt_z + 0.07, belt_z + 0.14):
                    if abs(p.z - zz) < 0.005 and ax < 0.13:
                        seam = 1.0
                if ax < 0.11:
                    d += 0.0025
            # 중앙 지퍼 홈
            if ax < 0.006 and belt_z - 0.12 < p.z < nk.z:
                d -= 0.002
        # 등 패드 — 세로 리브
        if torso and back > 0.25:
            m = (1 - sstep(0.12, 0.14, ax)) * sstep(belt_z + 0.06, belt_z + 0.1, p.z) * (1 - sstep(chest_z + 0.0, chest_z + 0.04, p.z))
            if m > 0:
                rib = 0.5 + 0.5 * math.cos(p.x / 0.05 * 2 * math.pi)
                d += m * (0.010 + 0.012 * rib)
                pad = max(pad, m)
        # 옆 솔기
        # 팔: 어깨 캡 + 분절 패드, 아래팔 패드
        for s in ("l", "r"):
            ua, la, hd = arms[s][0], arms[s][1], arms[s][2]
            if (p.x > 0) != (ua.x > 0) or ax < 0.12:
                continue
            t, r = seg_t(p, ua, la)
            out = Vector((r.x, 0, r.z)).normalized() if r.length > 1e-5 else Vector()
            outer = out.dot(Vector((math.copysign(1, ua.x), 0, 0.6)).normalized())
            if -0.05 < t < 0.62 and outer > -0.1:
                m = sstep(-0.1, 0.25, outer) * (1 - sstep(0.55, 0.62, t))
                segp = (t + 0.05) / 0.2
                q = abs((segp % 1.0) - 0.5) * 2   # 0 가운데, 1 경계
                d += m * (0.008 * (1 - q ** 4))
                pad = max(pad, m)
            t2, r2 = seg_t(p, la, hd)
            out2 = Vector((r2.x, 0, r2.z)).normalized() if r2.length > 1e-5 else Vector()
            outer2 = out2.dot(Vector((math.copysign(1, ua.x), 0, 0.6)).normalized())
            if 0.12 < t2 < 0.72 and outer2 > -0.2:
                m = sstep(-0.2, 0.2, outer2) * sstep(0.12, 0.18, t2) * (1 - sstep(0.66, 0.72, t2))
                q = abs((((t2 - 0.12) / 0.15) % 1.0) - 0.5) * 2
                d += m * 0.0055 * (1 - q ** 4)
                pad = max(pad, m)
            # 팔꿈치 덧댐
            if (p - la).length < 0.055 and r2.y > -0.01:
                d += 0.004 * (1 - (p - la).length / 0.055)
        # 다리: 허벅지 G슈트 리브 (앞·바깥)
        for s in ("l", "r"):
            th, cf = arms[s][3], arms[s][4]
            if (p.x > 0) != (th.x > 0) or torso:
                continue
            t, r = seg_t(p, th, cf)
            if 0.22 < t < 0.84:
                out = Vector((r.x * math.copysign(1, th.x), -r.y, 0)).normalized() if r.length > 1e-5 else Vector()
                fo = out.dot(Vector((0.55, 0.85, 0)).normalized())
                m = sstep(-0.35, 0.1, fo) * sstep(0.22, 0.3, t) * (1 - sstep(0.78, 0.84, t))
                if m > 0:
                    q = 0.5 + 0.5 * math.cos(t * (th - cf).length / 0.032 * 2 * math.pi)
                    d += m * (0.006 + 0.004 * q)
                    pad = max(pad, m)
        disp[i] = d
        cls[i] = 1 if pad > 0.45 else 0   # 솔기 재질은 계단처럼 끊겨 보여 뺌 — 패드 높낮이로 경계가 보임
    # 변위·방향을 이웃끼리 고르게 (1차 시험: 껍질 법선이 들쭉날쭉해 등 패드·팔 패드가 구겨진 종이처럼 됐음)
    nb = [[] for _ in range(n)]
    for e in me.edges:
        a, b = e.vertices
        nb[a].append(b)
        nb[b].append(a)
    nrm = [v.normal.copy() for v in me.vertices]
    for _ in range(6):
        nrm = [(nrm[i] * 2 + sum((nrm[j] for j in nb[i]), Vector())).normalized() if nb[i] else nrm[i] for i in range(n)]
    for _ in range(1):
        disp = [(disp[i] * 2 + sum(disp[j] for j in nb[i])) / (2 + len(nb[i])) for i in range(n)]
    for i, v in enumerate(me.vertices):
        v.co = v.co + nrm[i] * disp[i]
    for poly in me.polygons:
        c = [cls[k] for k in poly.vertices]
        poly.material_index = 2 if c.count(2) >= 2 else (1 if c.count(1) * 2 >= len(c) else 0)
    me.update()
    suit_collar(suit, nk, h=0.038)   # 두께를 주기 전 (열린 목둘레 가장자리가 있어야 함)
    finish(suit, 0.003, 0)
    sb = bvh_of(suit)

    zipper(sb, nk.z - 0.04, belt_z - 0.13, "txstrap")

    # 장갑 (손목까지, 소매 끝 커프)
    gl = shell("gloves", lambda i, p, c: c == "hand" or (c == "arm" and (near(p, L["hand_l"], 0.11) or near(p, L["hand_r"], 0.11))),
               0.005, "txglove", smooth=3, clear=0.0035)
    finish(gl, 0.002, 1)
    # 롱부츠 (무릎 아래까지)
    boots(off=0.02, top=knee_z - 0.075, key="txboot")

    # 무릎 보호대 — 큰 단단한 쉘 (앞쪽)
    for s in ("l", "r"):
        K = arms[s][4]
        kp = shell(f"knee_{s}", lambda i, p, c, K=K: c == "leg" and (p - K).length < 0.085 and p.y < K.y + 0.01,
                   0.034, "txhard", smooth=6, clear=0.03)
        finish(kp, 0.008, 1)
        # 정강이 보호대 (부츠 위 앞쪽 판)
        F_ = arms[s][5]
        sh = shell(f"shin_{s}", lambda i, p, c, K=K, F_=F_: c in ("leg", "foot") and F_.z + 0.09 < p.z < K.z - 0.09
                   and p.y < seg_point(K, F_, p.z).y - 0.02, 0.036, "txhard", smooth=6, clear=0.032)
        finish(sh, 0.006, 1)

    # 벨트 + 버클
    wc = slice_center("torso", belt_z)
    wp, wn = ring_pts(sb, wc, lambda a: belt_z, n=56, off=0.003, radius=0.27)   # 0.5 면 A 자세 손에 걸림
    ribbon("belt", wp, wn, 0.048, 0.006, "txstrap", closed=True)
    p, nrm_ = front_pt(sb, 0.0, belt_z, 0.009)
    if p:
        box("belt_buckle", frame(p, nrm_), 0.065, 0.05, 0.008, "txbuckle", 0.002)

    # 하네스 — 등: 어깨에서 내려와 허리 가운데로 모이는 V, 앞(잭만): 어깨 → 가슴 → 벨트 Y 와 가슴 가로끈, 허벅지 끈
    sh_z = J(f"clavicle_{sideL}").z + 0.04
    for side in (1, -1):
        pts, nrms = [], []
        for k in range(20):
            t = k / 19
            z = (sh_z - 0.02) + (belt_z + 0.02 - (sh_z - 0.02)) * t
            x = side * (0.10 - 0.07 * t)
            pp, nn = front_pt(sb, x, z, 0.004, back=True)
            if pp:
                pts.append(pp)
                nrms.append(nn)
        ribbon(f"harness_back_{side}", pts, nrms, 0.04, 0.006, "txstrap")
        if jack:
            pts, nrms = [], []
            for k in range(9):   # 어깨 위 (뒤 → 앞)
                y = 0.07 - 0.14 * k / 8
                loc, nr = hit(sb, (0.115 * side, y, 2.3), (0, 0, -1))
                if loc:
                    pts.append(loc + nr * 0.004)
                    nrms.append(nr)
            for k in range(20):
                t = k / 19
                z = (sh_z - 0.03) + (belt_z + 0.01 - (sh_z - 0.03)) * t
                x = side * (0.12 - 0.015 * math.sin(t * math.pi) + 0.005 * t)
                pp, nn = front_pt(sb, x, z, 0.005)
                if pp:
                    pts.append(pp)
                    nrms.append(nn)
            ribbon(f"harness_front_{side}", pts, nrms, 0.042, 0.006, "txstrap")
            # 허벅지 끈
            sk = "l" if (arms["l"][3].x > 0) == (side > 0) else "r"
            th, cf = arms[sk][3], arms[sk][4]
            lz = th.z - (th.z - cf.z) * 0.22
            tc = slice_center("leg", lz, side)
            lp, ln = ring_pts(sb, tc, lambda a, lz=lz: lz + 0.025 * math.sin(a), n=44, off=0.004, radius=0.13)
            ribbon(f"legloop_{side}", lp, ln, 0.04, 0.006, "txstrap", closed=True)
            pp, nn = front_pt(sb, 0.085 * side, belt_z - 0.02, 0.012)
            if pp:
                box("harness_buckle", frame(pp, nn), 0.045, 0.04, 0.008, "txbuckle", 0.002)
    if jack:
        cz = chest_z - 0.11
        pts, nrms = [], []
        for k in range(16):
            pp, nn = front_pt(sb, -0.12 + 0.24 * k / 15, cz, 0.012)
            if pp:
                pts.append(pp)
                nrms.append(nn)
        ribbon("chest_strap", pts, nrms, 0.032, 0.005, "txstrap")
        pp, nn = front_pt(sb, 0.0, cz, 0.017)
        if pp:
            box("chest_buckle", frame(pp, nn), 0.05, 0.042, 0.008, "txbuckle", 0.002)

    # 패치: 왼가슴 엠블럼(잭은 파란빛 테두리), 오른가슴 명찰, 왼팔 국기, 오른팔 엠블럼
    px = 0.058 if jack else 0.085   # 잭은 앞 하네스(x 0.12) 안쪽으로
    pp, nn = front_pt(sb, px * LEFT, chest_z - 0.02, 0.006)
    if pp:
        m = frame(pp, nn)
        make_patch("squadron", m, 0.75 if jack else 0.85)
        if jack:
            ring = disc(0.033)
            inner = disc(0.027)
            for k in range(len(ring)):
                j = (k + 1) % len(ring)
                flat("glow_rim", m, [[ring[k], ring[j], inner[j], inner[k]]], "txglow", 0.0028, 0.0008)
    if jack:
        p2, n2 = front_pt(sb, -0.058 * LEFT, chest_z - 0.02, 0.003)
        if p2:
            m2 = frame(p2, n2)
            box("tag", m2, 0.075, 0.026, 0.004, "tag", 0.0015)
            text_obj("tagtext", NAME, m2 @ Matrix.Translation((0, 0, 0.004)), 0.0135, "tagtext")
    else:
        name_tag(sb, -1, chest_z - 0.02, w=0.095, h=0.03)
    patch_on(sb, 1, "flag")
    patch_on(sb, -1, "squadron")
    tactical_helmet(-LEFT if jack else LEFT)


def suit_collar(suit, nk, h=0.038):
    """스탠드 칼라 — 비행복 목둘레 가장자리를 그대로 따라 위로 세움 (얼굴 메시로 고리를 잡으면 턱·가슴 쪽에 걸려 앞이 넓은 판이 됐음)."""
    me = suit.data
    edge_count = {}
    for poly in me.polygons:
        vs = list(poly.vertices)
        for a, b in zip(vs, vs[1:] + vs[:1]):
            k = (min(a, b), max(a, b))
            edge_count[k] = edge_count.get(k, 0) + 1
    bverts = {v for k, c in edge_count.items() if c == 1 for v in k}
    pts = [me.vertices[i].co.copy() for i in bverts
           if me.vertices[i].co.z > nk.z - 0.09 and math.hypot(me.vertices[i].co.x, me.vertices[i].co.y - nk.y) < 0.13]
    if len(pts) < 12:
        log(f"collar: 목둘레 가장자리 점 부족 {len(pts)}")
        return
    N = 64
    ring = []
    for k in range(N):
        a = 2 * math.pi * k / N
        sel = [p for p in pts if abs(((math.atan2(p.y - nk.y, p.x) - a + math.pi) % (2 * math.pi)) - math.pi) < math.pi / N * 1.5]
        if sel:
            ring.append(max(sel, key=lambda p: p.z))   # 같은 방향에서 가장 위 (안쪽 겹 대신 바깥 가장자리)
    # 고르게
    for _ in range(3):
        ring = [(ring[i - 1] + ring[i] * 2 + ring[(i + 1) % len(ring)]) / 4 for i in range(len(ring))]
    bm = bmesh.new()
    lo, hi = [], []
    for p in ring:
        inward = Vector((nk.x - p.x, nk.y - p.y, 0))
        inward = inward.normalized() if inward.length > 1e-5 else Vector()
        lo.append(bm.verts.new(p - Vector((0, 0, 0.006))))
        hi.append(bm.verts.new(p + Vector((0, 0, h)) + inward * 0.008))
    n = len(ring)
    for i in range(n):
        j = (i + 1) % n
        bm.faces.new((lo[i], lo[j], hi[j], hi[i]))
    o = new_obj("collar", bm, ["txsuit"])
    finish(o, 0.005, 1)


def seg_point(a, b, z):
    t = (z - a.z) / ((b.z - a.z) or 1e-6)
    return a.lerp(b, max(0.0, min(1.0, t)))


_CAT_KD = None


def CAT_NEAR(p):
    """옷 껍질 점 → 가장 가까운 몸 점의 부위."""
    global _CAT_KD
    if _CAT_KD is None:
        from mathutils.kdtree import KDTree
        _CAT_KD = KDTree(len(POS))
        for i, q in enumerate(POS):
            _CAT_KD.insert(q, i)
        _CAT_KD.balance()
    return CAT[_CAT_KD.find(p)[1]]


def tactical_helmet(hold_x):
    """짙은 쉘 + 검은 바이저 헬멧을 머리 둘레로 만든 뒤 손(hold_x 쪽) 옆으로 옮김."""
    hc = Vector((0.0, 0.012, HEAD_TOP - 0.135))
    bm = bmesh.new()
    bmesh.ops.create_uvsphere(bm, u_segments=72, v_segments=44, radius=1.0)
    for v in bm.verts:
        d = v.co.normalized()
        loc, nrm = hit(FACE_BVH, hc + d * 0.5, -d)
        r = (loc - hc).length if loc else 0.12
        v.co = hc + d * (r + 0.024)
    for _ in range(30):
        bmesh.ops.smooth_vert(bm, verts=bm.verts, factor=0.5, use_axis_x=True, use_axis_y=True, use_axis_z=True)
    dele = []
    for v in bm.verts:
        d = (v.co - hc).normalized()
        fr = sstep(0.35, -0.2, d.y)   # 앞쪽일수록 1 (턱 아래 열림)
        if v.co.z < hc.z - 0.125 + 0.05 * fr:
            dele.append(v)
    bmesh.ops.delete(bm, geom=dele, context="VERTS")
    h = new_obj("helmet", bm, ["txhelmet", "txvisor"])
    for poly in h.data.polygons:
        c = poly.center
        d = (c - hc).normalized()
        if d.y < -0.45 and hc.z - 0.07 < c.z < hc.z + 0.045 and abs(d.x) < 0.72:
            poly.material_index = 1
    # 바이저 면을 조금 앞으로
    vis = {k for poly in h.data.polygons if poly.material_index == 1 for k in poly.vertices}
    for k in vis:
        v = h.data.vertices[k]
        v.co = v.co + (v.co - hc).normalized() * 0.006
    finish(h, 0.006, 1)
    # 손 옆으로: 바이저가 앞(약간 바깥)을 보게, 손이 헬멧 윗면에 얹히게
    hand = L["hand_l"] if hold_x * LEFT > 0 else L["hand_r"]
    tgt = hand + Vector((0.035 * math.copysign(1, hand.x), -0.01, -0.135))
    rot = Matrix.Rotation(math.radians(18 * math.copysign(1, hand.x)), 4, "Z")
    h.data.transform(Matrix.Translation(tgt) @ rot @ Matrix.Translation(-hc))
    log(f"helmet at {tuple(round(c, 3) for c in tgt)}")


# ---------------------------------------------------------------- 해군식 세이지 그린 비행복 (navy) — D-66, 2026-12-11 사용자 v2 시안
# 시안: SourceArt/Pilots/Ref (origin/claude/scenario-ref) jack_jane_v2_turnaround.webp · jack_jane_v2_carrier.webp
# 세이지·올리브 면 원피스(헐렁, 주름) + 목 안 남색 티셔츠 + 접은 깃·V 열림 + 걷은 소매, 가슴 사선 지퍼 주머니·종아리 주머니,
# 회녹색 토르소 하네스(어깨 끈·가슴 금속 버클·등 Y 끈이 만나는 버클·허벅지 고리), 왼쪽 작은 파우치, G-슈트(허리 아래, 허벅지·종아리,
# 무릎 열림, 허벅지 주머니), 검은 전투화, 왼손목 시계, 패치(왼가슴 독수리 엠블럼·오른가슴 금색 윙 명찰·양 어깨 부대 패치 — HAWKS·콜사인).
# 헬멧(은회색 쉘·검은 바이저·산소 마스크·호스)은 머리 둘레로 만든 뒤 FPG_POSE_JSON 자세 단계에서 옆구리로 옮김.
from mathutils import noise as _noise

CHEST_Z = 1.4

PAL.update({
    "nvsuit": ("#666A5A", 0.92, 0.0),      # 세이지·올리브 면 (3차: 시안 색을 재어 채도↓·밝기↑)
    "nvgsuit": ("#45493A", 0.9, 0.0),    # G-슈트 (조금 짙게)
    "nvharness": ("#666C62", 0.85, 0.0),   # r8: #737A70 은 UE 에서 희게 떠 보였음   # 회녹색 웨빙
    "nvtee": ("#1A2031", 0.9, 0.0),       # 남색 티셔츠
    "nvzip": ("#2C3026", 0.55, 0.0),
    "nvmetal": ("#A3A8AD", 0.28, 1.0),
    "nvboot": ("#141516", 0.88, 0.0),   # 3차: 무광 전투화 (시안 — r6 UE 에서 아직 번들거림)
    "nvlace": ("#0E0F10", 0.92, 0.0),   # 3차 r7: 끈은 부츠와 거의 같은 검정 (시안에선 끈이 거의 안 보임)
    "nvhelmet": ("#62676C", 0.5, 0.1),   # 은회색 쉘
    "nvvisor": ("#050607", 0.04, 0.5),
    "nvrubber": ("#2E3133", 0.6, 0.0),    # 마스크·호스
    "nvsole": ("#1A1B1C", 0.85, 0.0),     # 전투화 밑창 (D-66 2차)
    "nvwatch": ("#1A1B1D", 0.35, 0.3),
    "nvdial": ("#0C0D0E", 0.15, 0.0),
    "pnavy": ("#1B2650", 0.8, 0.0),       # 패치 바탕
    "pgold": ("#D4A845", 0.4, 0.8),       # 패치 금색 (수)
    "pwhite": ("#E6E8EA", 0.7, 0.0),
})


def _ring_tube(name, center, axis, radius, tube_r, key, n=40, ref=None):
    """axis 둘레 고리 관 (걷은 소매 끝·시계줄)."""
    axis = axis.normalized()
    u = (ref if ref is not None else Vector((0, 0, 1))).cross(axis)
    if u.length < 1e-4:
        u = Vector((1, 0, 0)).cross(axis)
    u.normalize()
    w = axis.cross(u).normalized()
    bm = bmesh.new()
    rings = []
    m = 10
    for i in range(n):
        a = 2 * math.pi * i / n
        rd = u * math.cos(a) + w * math.sin(a)
        r_i = radius(rd) if callable(radius) else radius
        c = center + rd * r_i
        ring = []
        for k in range(m):
            b = 2 * math.pi * k / m
            ring.append(bm.verts.new(c + rd * tube_r * math.cos(b) + axis * tube_r * 1.3 * math.sin(b)))
        rings.append(ring)
    for i in range(n):
        for k in range(m):
            a0, a1 = rings[i][k], rings[i][(k + 1) % m]
            b0, b1 = rings[(i + 1) % n][k], rings[(i + 1) % n][(k + 1) % m]
            bm.faces.new((a0, a1, b1, b0))
    o = new_obj(name, bm, [key])
    for p in o.data.polygons:
        p.use_smooth = True
    return o


def _limb_radius(bvh, center, axis, pad):
    def f(rd):
        loc, _ = hit(bvh, center + rd * 0.3, -rd)
        return ((loc - center).length if loc else 0.05) + pad
    return f


def _eagle(m, s, key, lift):
    """독수리 (게임 고유 실루엣 — 날개 편 정면, 실존 부대 문장 아님)."""
    wing = [(-0.030, 0.010), (-0.022, 0.002), (-0.026, -0.002), (-0.016, -0.004), (-0.018, -0.009), (-0.006, -0.006),
            (0.0, -0.014), (0.006, -0.006), (0.018, -0.009), (0.016, -0.004), (0.026, -0.002), (0.022, 0.002),
            (0.030, 0.010), (0.012, 0.006), (0.004, 0.012), (0.0, 0.016), (-0.004, 0.012), (-0.012, 0.006)]
    flat("eagle", m, [[(x * s, y * s) for x, y in wing]], key, lift, 0.0008)


def nav_emblem(m, s=1.0):
    """왼가슴 부대 엠블럼 — 남색 원판, 금색 테두리·독수리, 아래 HAWKS."""
    flat("em_bg", m, [disc(0.036 * s, 40)], "pnavy", 0, 0.0025)
    ring, inner = disc(0.036 * s, 40), disc(0.031 * s, 40)
    for k in range(len(ring)):
        j = (k + 1) % len(ring)
        flat("em_rim", m, [[ring[k], ring[j], inner[j], inner[k]]], "pgold", 0.0025, 0.0008)
    _eagle(m @ Matrix.Translation((0, 0.004 * s, 0)), 0.95 * s, "pgold", 0.0025)
    text_obj("em_text", TEAM, m @ Matrix.Translation((0, -0.021 * s, 0.0025)), 0.0075 * s, "pgold", 0.0006)


def nav_nametag(m, w=0.088, h=0.034):
    """오른가슴 명찰 — 남색 바탕, 금색 윙(위), 콜사인(아래)."""
    box("nt_bg", m, w, h, 0.003, "pnavy", 0.001)
    wings_badge(m @ Matrix.Translation((0, 0.006, 0.003)), 0.62)
    MATS_W = OUT_OBJS[-2:]
    for o in MATS_W:   # wings_badge 는 "gold" — 패치 금색으로
        o.data.materials.clear()
        o.data.materials.append(mat("pgold"))
    text_obj("nt_text", NAME, m @ Matrix.Translation((0, -0.009, 0.003)), 0.0085, "pgold", 0.0006)


def nav_shoulder(m, s=1.0):
    """어깨 부대 패치 — 방패꼴 남색, 금색 테두리, 독수리."""
    shield = [(-0.034, 0.03), (0.034, 0.03), (0.034, -0.006), (0.0, -0.04), (-0.034, -0.006)]
    inner = [(-0.029, 0.025), (0.029, 0.025), (0.029, -0.004), (0.0, -0.034), (-0.029, -0.004)]
    flat("sh_rim", m, [[(x * s, y * s) for x, y in shield]], "pgold", 0, 0.0022)
    flat("sh_bg", m, [[(x * s, y * s) for x, y in inner]], "pnavy", 0.0022, 0.0008)
    _eagle(m @ Matrix.Translation((0, 0.002 * s, 0)), 0.85 * s, "pgold", 0.003)


def _fold_disp(me, arms, belt_z, loose_leg, loose_arm, amp):
    """천 주름: 팔·다리는 축을 따라 물결(관절 근처에서 더 몰림), 몸통은 허리 주름·겨드랑이 아래 사선 주름. 이웃끼리 고르게."""
    n = len(me.vertices)
    disp = [0.0] * n
    for i, v in enumerate(me.vertices):
        p = v.co
        c = CAT_NEAR(p)
        d = 0.0
        nz = _noise.noise(p * 7.0)
        nz2 = _noise.noise(p * 3.0 + Vector((5.2, 1.3, 7.7)))
        if c == "arm":
            s_ = "l" if (p.x > 0) == (arms["l"][0].x > 0) else "r"
            ua, la, hd = arms[s_][0], arms[s_][1], arms[s_][2]
            t1, _ = seg_t(p, ua, la)
            t2, _ = seg_t(p, la, hd)
            sarc = t1 * (la - ua).length if t1 < 1 else (la - ua).length + t2 * (hd - la).length
            j = math.exp(-((t1 - 1.0) / 0.25) ** 2) if t1 < 1.2 else math.exp(-(t2 / 0.25) ** 2)   # 팔꿈치 몰림
            fold = math.sin(2 * math.pi * sarc / 0.05 + 2.6 * nz2)
            d = loose_arm + amp * (0.55 + 0.45 * nz) * fold * (0.5 + 0.9 * j)
        elif c in ("leg", "foot"):
            s_ = "l" if (p.x > 0) == (arms["l"][3].x > 0) else "r"
            th, cf, ft = arms[s_][3], arms[s_][4], arms[s_][5]
            t1, _ = seg_t(p, th, cf)
            sarc = p.z
            j = math.exp(-((p.z - cf.z) / 0.08) ** 2) + 1.4 * math.exp(-((p.z - 0.22) / 0.06) ** 2)   # 무릎·부츠 위 몰림
            fold = math.sin(2 * math.pi * sarc / 0.06 + 2.4 * nz2)
            d = loose_leg + amp * 1.1 * (0.55 + 0.45 * nz) * fold * (0.5 + 0.8 * j)
            if loose_leg > 0 and p.z < 0.25:   # 바짓단이 부츠 목 밖에 놓이게
                d = max(d, 0.016 + 0.01 * sstep(0.25, 0.15, p.z))
        elif c == "torso":
            wz = math.exp(-((p.z - belt_z) / 0.06) ** 2)
            fold = math.sin(2 * math.pi * p.z / 0.035 + 2.0 * nz2) * wz
            diag = math.sin(2 * math.pi * (p.z * 0.8 + abs(p.x) * 0.9) / 0.07 + 2.0 * nz) * 0.35 * (1 - wz)
            d = 0.003 + amp * 0.7 * (fold + diag) * (0.6 + 0.4 * nz)
            d += 0.007 * sstep(CHEST_Z - 0.06, CHEST_Z + 0.04, p.z)   # 어깨·윗가슴: 얼굴 메시 흉상 자락이 자세에서 뚫고 나오지 않게
            if p.z < belt_z - 0.05:   # 엉덩이 아래 헐렁
                d += loose_leg * 0.6
        disp[i] = d
    nb = [[] for _ in range(n)]
    for e in me.edges:
        a, b = e.vertices
        nb[a].append(b)
        nb[b].append(a)
    nrm = [v.normal.copy() for v in me.vertices]
    for _ in range(4):
        nrm = [(nrm[i] * 2 + sum((nrm[j] for j in nb[i]), Vector())).normalized() if nb[i] else nrm[i] for i in range(n)]
    for _ in range(1):
        disp = [(disp[i] * 2 + sum(disp[j] for j in nb[i])) / (2 + len(nb[i])) for i in range(n)]
    for i, v in enumerate(me.vertices):
        v.co = v.co + nrm[i] * disp[i]
    me.update()


def _drop_islands(bm, min_faces):
    """면을 지운 뒤 남은 작은 조각(점처럼 보이던 파편, D-66 첫 촬영)을 지움."""
    bm.faces.ensure_lookup_table()
    seen = set()   # 면 객체로 셈 — 앞서 지운 뒤 f.index 가 낡아 멀쩡한 면까지 지웠음(다리 뒤 구멍, D-66 3차)
    drop = []
    for f in bm.faces:
        if f in seen:
            continue
        comp, stack = [], [f]
        seen.add(f)
        while stack:
            g = stack.pop()
            comp.append(g)
            for e in g.edges:
                for h in e.link_faces:
                    if h not in seen:
                        seen.add(h)
                        stack.append(h)
        if len(comp) < min_faces:
            drop += comp
    if drop:
        bmesh.ops.delete(bm, geom=drop, context="FACES")
    return len(drop)


def _strap_path(bvh, pts_xz, off, back=False):
    pts, nrms = [], []
    for x, z in pts_xz:
        pp, nn = front_pt(bvh, x, z, off, back=back)
        if pp:
            pts.append(pp)
            nrms.append(nn)
    return pts, nrms


def combat_boots(top=0.2, key="nvboot", sole_key="nvsole", lace_key="nvrubber"):
    """발목을 덮는 검은 전투화 (D-66 2차 — 볼록 껍질 부츠가 오리발처럼 납작·넓었음).
    발 길이 방향 단면(둥근 사각)을 이어 붙인 발 + 발목 단면 고리로 만든 목 → 복셀로 녹여 하나로,
    둥근 앞코·뒤꿈치, 두꺼운 밑창(3 cm, 바닥 아래 4 mm 묻힘), 발등·발목 앞 X 자 끈과 고리."""
    for s_ in ("l", "r"):
        F, B = J(f"foot_{s_}"), J(f"ball_{s_}")
        side = 1 if F.x > 0 else -1
        d = Vector((B.x - F.x, B.y - F.y, 0)).normalized()
        lat = Vector((-d.y, d.x, 0))
        pts = [p for i, p in enumerate(POS) if p.z < top + 0.03 and p.x * side > 0.02 and CAT[i] != "hand"]
        footp = [p for p in pts if p.z < 0.12]
        U = [(p - F).dot(d) for p in footp]
        u0, u1 = min(U) - 0.012, max(U) + 0.012   # 3차: 앞코 짧게 (시안 전투화) / r13: 발가락 끝이 앞코를 뚫어 0.006→0.012
        SOLE_TOP = 0.024
        NS = 28
        st = []
        for k in range(NS):
            u = u0 + (u1 - u0) * k / (NS - 1)
            sl = [p for p, uu in zip(footp, U) if abs(uu - u) < 0.014]
            if sl:
                la = [(p - F).dot(lat) for p in sl]
                st.append([u, min(la), max(la), max(p.z for p in sl)])
            else:
                st.append([u, None, None, None])
        for k in range(NS):   # 빈 칸은 이웃 값
            if st[k][1] is None:
                j = min((j for j in range(NS) if st[j][1] is not None), key=lambda j: abs(j - k))
                st[k][1:] = st[j][1:]
        for _ in range(3):   # 고르게
            st = [[st[k][0]] + [sum(st[j][c] for j in (max(0, k - 1), k, min(NS - 1, k + 1))) / 3 for c in (1, 2, 3)]
                  for k in range(NS)]
        bm = bmesh.new()
        rings = []
        NR = 24
        for k, (u, lmin, lmax, zt) in enumerate(st):
            hw = (lmax - lmin) / 2 + (0.005 if V3 else 0.008)
            lc = (lmin + lmax) / 2
            ztop = min(zt + (0.008 if V3 else 0.012), 0.115 if V3 else 0.125)   # r8: 장화처럼 높고 뭉툭하던 발등 낮춤
            toe = sstep(u1 - (0.05 if V3 else 0.065), u1, u)   # 둥근 앞코: 폭·높이를 원 모양으로 줄임 (3차: 뭉툭·높게)
            heel = sstep(u0 + 0.04, u0, u)
            r = math.sqrt(max(0.0, 1 - toe * toe)) * math.sqrt(max(0.0, 1 - heel * heel))
            # r13: 앞코가 오리발처럼 납작(높이 40%) → 둥글고 높은 토박스 (시안 전투화)
            hw *= max(0.6 if V3 else 0.25, r) if toe > 0 else max(0.55, r)
            ztop = SOLE_TOP + (ztop - SOLE_TOP) * (max(0.72 if V3 else 0.3, r) if toe > 0 else 1.0)
            ztop = max(ztop, SOLE_TOP + 0.03 * (1 - toe) + 0.012)
            zc, hz = (SOLE_TOP - 0.004 + ztop) / 2, (ztop - SOLE_TOP + 0.004) / 2
            ring = []
            for a in range(NR):
                th = 2 * math.pi * a / NR
                c, sn = math.cos(th), math.sin(th)
                x = hw * math.copysign(abs(c) ** (2 / 3.2), c)
                z = hz * math.copysign(abs(sn) ** (2 / 3.2), sn)
                if sn < 0:   # 아래는 평평 (밑창 위)
                    z = -hz * min(1.0, abs(sn) ** 0.25)
                q = F + d * u + lat * (lc + x)
                ring.append(bm.verts.new(Vector((q.x, q.y, zc + z))))
            rings.append(ring)
        for k in range(NS - 1):
            for a in range(NR):
                bm.faces.new((rings[k][a], rings[k][(a + 1) % NR], rings[k + 1][(a + 1) % NR], rings[k + 1][a]))
        bm.faces.new(rings[0][::-1])
        bm.faces.new(rings[-1])
        # 목: 발목~top 단면 타원 고리
        zs = [0.07 + (top + 0.01 - 0.07) * k / 9 for k in range(10)]
        srings = []
        for z in zs:
            sl = [p for p in pts if abs(p.z - z) < 0.012 and p.z > 0.06]
            if len(sl) < 6:
                continue
            cx = sum(p.x for p in sl) / len(sl)
            cy = sum(p.y for p in sl) / len(sl)
            rx = max(abs(p.x - cx) for p in sl) + (0.005 if V3 else 0.013)   # r8·r13: 목이 넓어 장화 같았음
            ry = max(abs(p.y - cy) for p in sl) + (0.006 if V3 else 0.013)
            srings.append([bm.verts.new(Vector((cx + rx * math.cos(2 * math.pi * a / NR), cy + ry * math.sin(2 * math.pi * a / NR), z)))
                           for a in range(NR)])
        for k in range(len(srings) - 1):
            for a in range(NR):
                bm.faces.new((srings[k][a], srings[k][(a + 1) % NR], srings[k + 1][(a + 1) % NR], srings[k + 1][a]))
        if srings:
            bm.faces.new(srings[0][::-1])
            bm.faces.new(srings[-1])
        o = new_obj(f"boot_{s_}", bm, [key])
        rm = o.modifiers.new("r", "REMESH")
        rm.mode = "VOXEL"
        rm.voxel_size = 0.005
        _apply(o, rm)
        sm = o.modifiers.new("sm", "SMOOTH")
        sm.iterations = 6
        sm.factor = 0.5
        _apply(o, sm)
        bm = bmesh.new()
        bm.from_mesh(o.data)
        bmesh.ops.delete(bm, geom=[v for v in bm.verts if v.co.z > top], context="VERTS")
        bm.to_mesh(o.data)
        bm.free()
        finish(o, 0.003, 0)
        # 밑창: 발 단면 폭 + 5 mm, 바닥 4 mm 아래 ~ SOLE_TOP+4 mm, 모서리 둥글게
        outline_l, outline_r = [], []
        for (u, lmin, lmax, zt) in st:
            toe = sstep(u1 - 0.065, u1 + 0.004, u)
            heel = sstep(u0 + 0.04, u0 - 0.004, u)
            r = math.sqrt(max(0.0, 1 - toe * toe)) * math.sqrt(max(0.0, 1 - heel * heel))
            hw = ((lmax - lmin) / 2 + (0.010 if V3 else 0.016)) * max(0.2, r)   # r13: 밑창이 넓게 튀어나와 장화 같았음
            lc = (lmin + lmax) / 2
            outline_l.append(F + d * u + lat * (lc - hw))
            outline_r.append(F + d * u + lat * (lc + hw))
        poly = outline_l + outline_r[::-1]
        bm = bmesh.new()
        lo = [bm.verts.new(Vector((q.x, q.y, -0.004))) for q in poly]
        hi = [bm.verts.new(Vector((q.x, q.y, SOLE_TOP + 0.004))) for q in poly]
        n = len(poly)
        for i in range(n):
            j = (i + 1) % n
            bm.faces.new((lo[i], lo[j], hi[j], hi[i]))
        bm.faces.new(lo[::-1])
        bm.faces.new(hi)
        bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
        so = new_obj(f"sole_{s_}", bm, [sole_key])
        bv = so.modifiers.new("bv", "BEVEL")
        bv.width = 0.004
        bv.segments = 3
        bv.limit_method = "ANGLE"
        _apply(so, bv)
        # 끈: 발등(위에서 아래로 쏜 광선) + 발목 앞(앞에서 쏜 광선) 고리 자리, 엇갈려 X 자
        bb = bvh_of(o)
        u_ball = (B - F).dot(d)
        eyes = []
        for k in range(5):   # 발등: 발목 앞 ~ 볼 뒤
            u = 0.035 + (u_ball - 0.045 - 0.035) * (4 - k) / 4
            kk = min(NS - 1, max(0, int(round((u - u0) / (u1 - u0) * (NS - 1)))))
            lc = (st[kk][1] + st[kk][2]) / 2
            row = []
            for sg in (-1, 1):
                q = F + d * u + lat * (lc + sg * 0.014)
                loc, nrm = hit(bb, Vector((q.x, q.y, 0.3)), (0, 0, -1))
                row.append((loc, nrm))
            eyes.append(row)
        for z in (0.11, 0.135, 0.16, 0.185):   # 발목 앞
            sl = [p for p in pts if abs(p.z - z) < 0.012]
            if not sl:
                continue
            cx = sum(p.x for p in sl) / len(sl)
            cy = sum(p.y for p in sl) / len(sl)
            row = []
            for sg in (-1, 1):
                q = Vector((cx, cy, z)) + lat * (sg * 0.016)
                loc, nrm = hit(bb, q + d * 0.3, -d)
                row.append((loc, nrm))
            eyes.append(row)
        for k, row in enumerate(eyes):
            for loc, nrm in row:
                if loc:
                    box(f"eyelet_{s_}", frame(loc + nrm * 0.001, nrm), 0.006, 0.006, 0.002, "nvboot" if V3 else "nvmetal", 0.001)
            if k + 1 < len(eyes):
                for a, b in ((0, 1), (1, 0)):
                    p0, n0 = eyes[k][a]
                    p1, n1 = eyes[k + 1][b]
                    if p0 and p1:
                        m = (p0 + p1) / 2 + (n0 + n1).normalized() * 0.004
                        tube(f"lace_{s_}", [p0 + n0 * 0.0015, m, p1 + n1 * 0.0015], 0.0012 if V3 else 0.0018, "nvlace" if V3 else lace_key)
    log("전투화 (단면 + 밑창 + 끈)")


def covered_by(cb, q, reach=0.09):
    """q 를 몸 바깥 방향으로 쏜 광선이 cb(겉옷)에 맞으면 True — 겉옷 밑에 가려진 안옷 면 (D-66 2차)."""
    loc, nrm = BODY_BVH.find_nearest(q)[:2]
    if loc is None:
        return False
    d = (q - loc)
    d = d.normalized() if d.length > 1e-5 else nrm
    h = cb.ray_cast(q + d * 0.001, d, reach)
    return h[0] is not None


def boundary_loops(bm, pick):
    """경계 변(edge) 중 pick(v) 인 점들로 이어진 고리(점 목록)들."""
    seen = set()
    loops = []
    for v0 in bm.verts:
        if not v0.is_boundary or v0 in seen or not pick(v0):
            continue
        loop = [v0]
        seen.add(v0)
        cur = v0
        while True:
            nxt = None
            for e in cur.link_edges:
                if e.is_boundary:
                    w = e.other_vert(cur)
                    if w not in seen and pick(w):
                        nxt = w
                        break
            if nxt is None:
                break
            loop.append(nxt)
            seen.add(nxt)
            cur = nxt
        loops.append(loop)
    return loops


def fold_collar(name, loop_pts, key, width_fn, lift=0.019):
    """열린 목둘레·V 가장자리를 따라 바깥으로 눕는 접힌 깃 (셔츠 깃처럼). loop_pts 는 순서 있는 가장자리 점.
    단면: 가장자리에서 서서 둥글게 접히고 → 바깥으로 width 만큼 천 위에 누움.
    법선·바깥 방향은 몸 표면에서 잼 — 두께 준 비행복 껍질에서 재면 안쪽 면 법선이 섞여 조각처럼 깨졌음 (D-66 2차 첫 촬영).
    lift = 몸 표면에서 비행복 겉면까지 높이."""
    pts = resample_pts(loop_pts, 120, True)
    for _ in range(8):   # 계단 없애기
        n = len(pts)
        pts = [(pts[i - 1] + pts[i] * 2 + pts[(i + 1) % n]) / 4 for i in range(n)]
    C = sum(pts, Vector()) / len(pts)
    bm = bmesh.new()
    rows = []
    n = len(pts)
    prof = [(0.0, -0.002), (0.0, 0.004), (0.12, 0.0085), (0.4, 0.0075), (0.75, 0.0062), (1.0, 0.0045)]
    for i, p in enumerate(pts):
        loc, nrm = BODY_BVH.find_nearest(p)[:2]
        if loc is None:
            loc, nrm = p, Vector((0, 0, 1))
        o = (p - C)
        o = (o - nrm * o.dot(nrm))
        o = o.normalized() if o.length > 1e-5 else Vector((0, 0, -1))
        w = width_fn(p)
        row = []
        for f_, h in prof:
            q = p + o * (f_ * w)
            l2, n2 = BODY_BVH.find_nearest(q)[:2]
            if l2 is not None:
                q = l2 + n2 * (lift + h)
            row.append(bm.verts.new(q))
        rows.append(row)
    for i in range(n):
        r0, r1 = rows[i], rows[(i + 1) % n]
        for k in range(len(r0) - 1):
            bm.faces.new((r0[k], r0[k + 1], r1[k + 1], r1[k]))
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    o = new_obj(name, bm, [key])
    sm = o.modifiers.new("sm", "SMOOTH")
    sm.iterations = 4
    sm.factor = 0.5
    _apply(o, sm)
    return finish(o, 0.0025, 1)


def resample_pts(pts, n, closed=True):
    P = list(pts) + ([pts[0]] if closed else [])
    seg = [(P[i + 1] - P[i]).length for i in range(len(P) - 1)]
    tot = sum(seg)
    out = []
    acc, i = 0.0, 0
    for k in range(n):
        s = tot * k / (n if closed else n - 1)
        while i < len(seg) - 1 and acc + seg[i] < s:
            acc += seg[i]
            i += 1
        t = (s - acc) / seg[i] if seg[i] > 0 else 0
        out.append(P[i].lerp(P[i + 1], min(1.0, t)))
    return out


V3 = os.environ.get("FPG_OUTFIT_V3") == "1"   # D-66 3차 (2026-12-11 사용자 "너무 이상하게 생겼어 … 이미지 기준대로 하나씩")


def _hull2(pts):
    """2D 볼록 껍질 (모노톤 체인)."""
    P = sorted(set((round(x, 5), round(y, 5)) for x, y in pts))
    if len(P) < 3:
        return P

    def cr(o, a, b):
        return (a[0] - o[0]) * (b[1] - o[1]) - (a[1] - o[1]) * (b[0] - o[0])
    lo, up = [], []
    for q in P:
        while len(lo) >= 2 and cr(lo[-2], lo[-1], q) <= 0:
            lo.pop()
        lo.append(q)
    for q in reversed(P):
        while len(up) >= 2 and cr(up[-2], up[-1], q) <= 0:
            up.pop()
        up.append(q)
    return lo[:-1] + up[:-1]


def _hull_radii(hull, c, na):
    """중심 c 에서 각도 na 개 방향으로 껍질까지 거리."""
    out = []
    n = len(hull)
    for k in range(na):
        a = 2 * math.pi * k / na
        dx, dy = math.cos(a), math.sin(a)
        best = 0.0
        for i in range(n):
            x1, y1 = hull[i][0] - c[0], hull[i][1] - c[1]
            x2, y2 = hull[(i + 1) % n][0] - c[0], hull[(i + 1) % n][1] - c[1]
            ex, ey = x2 - x1, y2 - y1
            den = dx * ey - dy * ex
            if abs(den) < 1e-9:
                continue
            t = (x1 * ey - y1 * ex) / den
            u = (x1 * dy - y1 * dx) / den
            if t > 0 and -1e-6 <= u <= 1 + 1e-6:
                best = max(best, t)
        out.append(best)
    return out


def _smooth_ring(r, it=2):
    n = len(r)
    for _ in range(it):
        r = [(r[k - 1] + 2 * r[k] + r[(k + 1) % n]) / 4 for k in range(n)]
    return r


def _loft(bm, rings, cap=True):
    vs = [[bm.verts.new(q) for q in ring] for ring in rings]
    n = len(vs[0])
    for k in range(len(vs) - 1):
        for a in range(n):
            bm.faces.new((vs[k][a], vs[k][(a + 1) % n], vs[k + 1][(a + 1) % n], vs[k + 1][a]))
    if cap:
        bm.faces.new(vs[0][::-1])
        bm.faces.new(vs[-1])


def coverall_v3(arms, belt_z, chest_z, roll_end):
    """헐렁한 면 커버올 (D-66 3차). 몸 메시를 부풀리지 않고, 높이·팔 축마다 몸 단면의 볼록 껍질 + 여유로 단면을 만들어 이음 →
    천이 오목한 곳(가슴 사이·허리)을 건너 곧게 떨어짐. 바지는 무릎 아래를 일자로, 소매는 헐렁하게. 몸통·다리·소매를 복셀로 합침.
    시안 기준표: SourceArt/Pilots/Scenario3D/v3/REF_jack.md §3."""
    NA = 48
    nk = L["neck_01"]
    pel = J("pelvis")
    arm_pts = {s: [p for i, p in enumerate(POS) if CAT[i] == "arm" and (p.x > 0) == (arms[s][0].x > 0)] for s in ("l", "r")}
    armpit_z = min(arms["l"][0].z, arms["r"][0].z) - 0.06
    sh_x = min(abs(arms["l"][0].x), abs(arms["r"][0].x)) + 0.05   # 몸통 단면엔 어깨 관절 바깥 팔 점을 넣지 않음 (어깨가 혹처럼 부풀던 것)
    fpos = [face.matrix_world @ v.co for v in face.data.vertices]
    fpos = [p for p in fpos if p.z < nk.z + 0.045]
    bm = bmesh.new()
    # 몸통: 가랑이 ~ 목
    crotch_z = pel.z - 0.1   # 엉덩이까지 한 단면으로 감싸 엉덩이 골이 드러나지 않게 (UE 2회차 후면)
    top_z = nk.z + (-0.012 if V3 else 0.04)   # r22: -3 cm 는 얼굴 메시 어깨 자락이 드러났음 · r20: neck_01 뼈가 턱 높이(1.508 m, 턱 약 1.50)라 +2 cm 도 깃이 턱 위까지 올라왔음 → 뼈 3 cm 아래
    rings = []
    tprof = []
    zs = []
    z = crotch_z
    while z <= top_z:
        zs.append(z)
        z += 0.02
    for z in zs:
        sl = [(p.x, p.y) for i, p in enumerate(POS) if abs(p.z - z) < 0.013 and
              (CAT[i] == "torso" or (CAT[i] == "arm" and p.z > armpit_z + 0.03 and abs(p.x) < sh_x) or (CAT[i] == "leg" and z > crotch_z - 0.01))]
        sl += [(p.x, p.y) for p in fpos if abs(p.z - z) < 0.013]   # 얼굴 메시 흉상 자락 (어깨 위로 비치던 것)
        if len(sl) < 8:
            continue
        h = _hull2(sl)
        cx = sum(q[0] for q in h) / len(h)
        cy = sum(q[1] for q in h) / len(h)
        rr = _smooth_ring(_hull_radii(h, (cx, cy), NA), 1)
        tprof.append((z, cx, cy, rr))
    # 높이 방향으로도 고르게 (단면마다 껍질이 달라 생기던 가로 줄무늬)
    raw_prof = list(tprof)
    for _ in range(3):
        tprof = [(tprof[k][0],) + tuple((tprof[max(0, k - 1)][j] + 2 * tprof[k][j] + tprof[min(len(tprof) - 1, k + 1)][j]) / 4 for j in (1, 2)) +
                 ([(tprof[max(0, k - 1)][3][i] + 2 * tprof[k][3][i] + tprof[min(len(tprof) - 1, k + 1)][3][i]) / 4 for i in range(NA)],)
                 for k in range(len(tprof))]
    if V3:   # r20: 고르기가 어깨 폭을 목 높이로 끌어올려 어깨·등이 턱까지 솟았음 → 목 근처는 원래 단면보다 커지지 않게
        tprof = [(z, cx, cy, [min(a, b) for a, b in zip(rr, raw[3])]) if z > nk.z - 0.06 else (z, cx, cy, rr)
                 for (z, cx, cy, rr), raw in zip(tprof, raw_prof)]
    for z, cx, cy, rr in tprof:
        ring = []
        for k in range(NA):
            a = 2 * math.pi * k / NA
            fy = math.sin(a)   # 블렌더 정면 -Y
            ease = 0.022 + 0.008 * max(0.0, fy) + 0.02 * sstep(belt_z, belt_z - 0.12, z)   # 등·엉덩이 여유 (4회차: 엉덩이가 드러나 0.012→0.02)
            ease += (0.006 if V3 else 0.016) * sstep(nk.z - 0.13, nk.z - 0.07, z) * (1 - sstep(nk.z - 0.015, nk.z + 0.015, z))   # 어깨선: 얼굴 메시 흉상 자락을 덮음 (r20 V3: 0.016 은 어깨가 부풀었음)
            ease *= 1 - 0.45 * sstep(nk.z - 0.01, nk.z + 0.03, z)   # 목둘레는 붙음
            ring.append(Vector((cx + (rr[k] + ease) * math.cos(a), cy + (rr[k] + ease) * fy, z)))
        rings.append(ring)
    _loft(bm, rings)
    # 다리: 엉덩이 ~ 발목, 무릎 아래 일자
    leg_end = 0.12   # r13: 바짓단이 부츠 목(13.5 cm) 위를 덮게 (0.165 는 부츠 위에서 끝나 장화처럼 보였음)
    for s in ("l", "r"):
        th, cf = arms[s][3], arms[s][4]
        side = 1 if th.x > 0 else -1
        lp = [p for i, p in enumerate(POS) if CAT[i] in ("leg", "foot") and p.x * side > 0.0]
        rings, zz = [], pel.z - 0.02
        prof = []
        while zz >= leg_end:
            sl = [(p.x, p.y) for p in lp if abs(p.z - zz) < 0.013]
            if len(sl) >= 6:
                h = _hull2(sl)
                cx = sum(q[0] for q in h) / len(h)
                cy = sum(q[1] for q in h) / len(h)
                prof.append((zz, cx, cy, _hull_radii(h, (cx, cy), NA)))
            zz -= 0.02
        # 중심선·반지름 고르게
        for _ in range(3):
            prof = [prof[k][:3] + ([(prof[max(0, k - 1)][3][i] + 2 * prof[k][3][i] + prof[min(len(prof) - 1, k + 1)][3][i]) / 4
                                    for i in range(NA)],) for k in range(len(prof))]
        for _ in range(4):
            prof = [(prof[k][0], (prof[max(0, k - 1)][1] + 2 * prof[k][1] + prof[min(len(prof) - 1, k + 1)][1]) / 4,
                     (prof[max(0, k - 1)][2] + 2 * prof[k][2] + prof[min(len(prof) - 1, k + 1)][2]) / 4, prof[k][3]) for k in range(len(prof))]
        knee_r = None
        for (zz, cx, cy, rr) in prof:
            if abs(zz - cf.z) < 0.02:
                knee_r = rr
        for (zz, cx, cy, rr) in prof:
            ring = []
            for k in range(NA):
                a = 2 * math.pi * k / NA
                base = rr[k] + 0.022 - 0.004 * sstep(pel.z - 0.06, pel.z - 0.02, zz)   # r8: 0.032 는 허벅지가 풍선처럼 부풀었음   # 엉덩이 쪽은 몸통 여유에 맞춰 턱이 지지 않게
                base += 0.014 * max(0.0, math.sin(a)) * sstep(pel.z - 0.3, pel.z - 0.12, zz)   # 뒤(+Y) 엉덩이 아래 헐렁 — 엉덩이 골이 드러나지 않게 (5회차)
                if knee_r is not None and zz < cf.z + 0.08:   # 무릎 아래 일자: 무릎 단면 + 여유 이상
                    base = max(base, (knee_r[k] + 0.024) * (0.96 + 0.04 * sstep(0.2, cf.z, zz)))
                if zz < 0.26:   # 바짓단: 부츠 목 위에 모임
                    base = lerp(base, rr[k] + 0.024, sstep(0.26, 0.2, zz))
                ca = math.cos(a) * side
                if ca < -0.05 and zz < pel.z - 0.1:   # 안쪽: 두 다리 사이를 넘지 않게 (쉬는 자세에서 붙으면 벌릴 때 천막처럼 늘어남)
                    lim = (abs(cx) - 0.012) / -ca
                    base = min(base, max(lim, rr[k] + 0.004))
                ring.append(Vector((cx + base * math.cos(a), cy + base * math.sin(a), zz)))
            rings.append(_smooth_ring_v(ring))
        _loft(bm, rings)
    # 소매: 어깨 ~ 걷은 소맷단 (팔 축 직각 단면)
    for s in ("l", "r"):
        ua, la, hd = arms[s][0], arms[s][1], arms[s][2]
        rings = []
        segs = [(ua, la, k / 10) for k in range(0, 10)] + [(la, hd, roll_end * k / 8) for k in range(0, 9)]
        for a0, a1, t in segs:
            c = a0.lerp(a1, t)
            ax = (a1 - a0).normalized()
            x = ax.orthogonal().normalized()
            y = ax.cross(x).normalized()
            sl = []
            for p in arm_pts[s]:
                d = p - c
                if abs(d.dot(ax)) < 0.014:
                    sl.append((d.dot(x), d.dot(y)))
            if len(sl) < 6:
                continue
            h = _hull2(sl)
            rr = _smooth_ring(_hull_radii(h, (0.0, 0.0), NA), 2)
            ring = []
            for k in range(NA):
                ang = 2 * math.pi * k / NA
                r = max(rr[k] + 0.018, 0.042)   # 위팔은 몸통 여유와 겹쳐 어깨가 혹처럼 부풀었음
                ring.append(c + x * (r * math.cos(ang)) + y * (r * math.sin(ang)))
            rings.append(ring)
        if len(rings) > 2:
            _loft(bm, rings)
    o = new_obj("suit", bm, ["nvsuit"])
    rm = o.modifiers.new("r", "REMESH")
    rm.mode = "VOXEL"
    rm.voxel_size = 0.006
    _apply(o, rm)
    sm = o.modifiers.new("sm", "SMOOTH")
    sm.iterations = 8
    sm.factor = 0.5
    _apply(o, sm)
    # 끝 열기: 목·소맷단·바짓단의 막힌 면 (목은 목 둘레 + 1.4 cm 안쪽을 뚫음)
    nsl = [math.hypot(p.x - nk.x, p.y - nk.y) for i, p in enumerate(POS) if abs(p.z - nk.z) < 0.01 and CAT[i] == "torso"]
    neck_r = sorted(nsl)[int(len(nsl) * 0.6)] if nsl else 0.065
    bm = bmesh.new()
    bm.from_mesh(o.data)
    kill = []
    for f in bm.faces:
        q = f.calc_center_median()
        nrm = f.normal
        if q.z > nk.z - 0.03 and math.hypot(q.x - nk.x, q.y - nk.y) < neck_r + 0.014:
            kill.append(f)
            continue
        if q.z < leg_end + 0.012 and nrm.z < -0.5:
            kill.append(f)
            continue
        for s in ("l", "r"):
            la, hd = arms[s][1], arms[s][2]
            end = la.lerp(hd, roll_end)
            ax = (hd - la).normalized()
            if (q - end).dot(ax) > -0.012 and (q - end).length < 0.09 and nrm.dot(ax) > 0.5:
                kill.append(f)
                break
    bmesh.ops.delete(bm, geom=list(set(kill)), context="FACES")
    _drop_islands(bm, 200)
    bm.to_mesh(o.data)
    bm.free()
    log(f"커버올 v3 점 {len(o.data.vertices)}")
    return o


def _folds_v3(o, arms, belt_z):
    """시안 주름 (3차 r7): 팔꿈치 둘레 몰림, 무릎 앞뒤 가로 주름, 발목 위 쌓임, 허리 밴드 아래 세로 잔주름, 가랑이에서 허벅지로 사선 주름.
    정점 법선 방향으로 밀고 이웃 평균 2번. 크기는 시안 사진에서 주름 간격 3~5 cm, 깊이 수 mm 로 봄."""
    me = o.data
    me.update()
    n = len(me.vertices)
    disp = [0.0] * n
    for i, v in enumerate(me.vertices):
        p = v.co
        c = CAT_NEAR(p)
        nz = _noise.noise(p * 9.0)
        nz2 = _noise.noise(p * 4.0 + Vector((3.1, 7.2, 1.7)))
        d = 0.0
        if c == "arm":
            s_ = "l" if (p.x > 0) == (arms["l"][0].x > 0) else "r"
            ua, la, hd = arms[s_][0], arms[s_][1], arms[s_][2]
            t1, _ = seg_t(p, ua, la)
            t2, _ = seg_t(p, la, hd)
            sarc = (la - ua).length * min(t1, 1.0) + (hd - la).length * max(0.0, t2)
            j = math.exp(-((sarc - (la - ua).length) / 0.07) ** 2)   # 팔꿈치
            d = 0.0045 * j * math.sin(2 * math.pi * sarc / 0.032 + 2.5 * nz2) * (0.6 + 0.4 * nz)
            d += 0.0015 * math.sin(2 * math.pi * sarc / 0.06 + 3.0 * nz2)
        elif c in ("leg", "foot"):
            s_ = "l" if (p.x > 0) == (arms["l"][3].x > 0) else "r"
            th, cf = arms[s_][3], arms[s_][4]
            kz = cf.z
            jk = math.exp(-((p.z - kz) / 0.07) ** 2)          # 무릎
            ja = sstep(0.32, 0.2, p.z)                         # 발목 위 쌓임
            # r13: 사인 띠(가로 줄무늬처럼 반복) → 능선 잡음. 시안처럼 무릎 뒤·앞과 발목 위에 큰 주름이 쌓이고, 방향은 대체로 가로지만 비뚤게
            q = Vector((p.x * 7.0, p.y * 7.0, p.z * 16.0)) + Vector((3.3, 1.1, 0.0)) * (1 if p.x > 0 else -1)
            ridge = (1.0 - abs(_noise.noise(q + Vector((0, 0, 1.7 * nz2))))) ** 3
            d = (0.006 * jk + 0.0075 * ja + 0.0015) * max(ridge - 0.25, -0.06)   # 안쪽으로 파고들면 다리 피부가 점점이 비침
            jt = sstep(th.z - 0.02, th.z - 0.12, p.z) * sstep(kz + 0.05, kz + 0.15, p.z)   # 허벅지 사선
            d += 0.0022 * jt * ((1.0 - abs(_noise.noise(Vector((p.x * 5, p.y * 5, (p.z + 0.6 * abs(p.x - th.x)) * 11))))) ** 3 - 0.25)
        elif c == "torso" and belt_z - 0.14 < p.z < belt_z - 0.04:   # 허리 밴드 아래 세로 잔주름
            a = math.atan2(p.x, p.y)
            d = 0.0025 * math.sin(a * 22 + 2.0 * nz2) * sstep(belt_z - 0.14, belt_z - 0.07, p.z)
        disp[i] = d
    nb = [[] for _ in range(n)]
    for e in me.edges:
        a, b = e.vertices
        nb[a].append(b)
        nb[b].append(a)
    for _ in range(2):
        disp = [(disp[i] * 2 + sum(disp[j] for j in nb[i]) / max(1, len(nb[i])) * 2) / 4 for i in range(n)]
    for i, v in enumerate(me.vertices):
        v.co += v.normal * disp[i]
    me.update()


def _clear_skin(o, zlo, zhi, gap, nk=None):
    """3차 r8: 어깨 위에서 피부(몸+얼굴 메시 목 자락)가 비행복을 뚫고 나오던 것 — zlo~zhi 높이의 정점을
    가까운 피부에서 바깥 방향으로 최소 gap 만큼 떨어지게 밀고, 이웃 평균으로 매끈하게."""
    me = o.data
    n = len(me.vertices)
    off = [Vector() for _ in range(n)]
    hit_n = 0
    for i, v in enumerate(me.vertices):
        p = v.co
        if not (zlo < p.z < zhi):
            continue
        if nk is not None and math.hypot(p.x - nk.x, p.y - nk.y) < 0.11:   # r11: 목둘레는 건드리지 않음(목깃 가장자리가 바깥으로 뒤집혀 조각처럼 보였음)
            continue
        # r12: 몸 + (목에서 11 cm 넘게 떨어진) 얼굴 메시 어깨 자락 둘 다 봄 — 왼어깨(손 허리) 쪽 구멍이 얼굴 자락이었음
        best = None
        for bvh in (BODY_BVH, FACE_BVH):
            loc, nrm, _, dist = bvh.find_nearest(p)
            if loc is None or dist > 0.06:
                continue
            d = (p - loc).dot(nrm)
            if d < gap and (best is None or gap - d > best[0]):
                best = (gap - d, nrm)
        if best is not None:
            off[i] = best[1] * min(best[0], 0.03)
            hit_n += 1
    nb = [[] for _ in range(n)]
    for e in me.edges:
        a, b = e.vertices
        nb[a].append(b)
        nb[b].append(a)
    for _ in range(3):
        off = [(off[i] + sum((off[j] for j in nb[i]), Vector()) / max(1, len(nb[i]))) / 2 if True else off[i] for i in range(n)]
    for i, v in enumerate(me.vertices):
        v.co += off[i]
    me.update()
    log(f"피부 비침 밀어냄 {hit_n}")


def _smooth_ring_v(ring, it=2):
    n = len(ring)
    for _ in range(it):
        ring = [(ring[k - 1] + ring[k] * 2 + ring[(k + 1) % n]) / 4 for k in range(n)]
    return ring


def lerp(a, b, t):
    return a + (b - a) * t


def build_navy():
    jack = NAME == "LANCER"
    pel, sp5, nk = J("pelvis"), J("spine_05"), L["neck_01"]
    arms = {}
    for s in ("l", "r"):
        arms[s] = (J(f"upperarm_{s}"), J(f"lowerarm_{s}"), J(f"hand_{s}"), J(f"thigh_{s}"), J(f"calf_{s}"), J(f"foot_{s}"))
    belt_z = pel.z + 0.07
    chest_z = sp5.z
    global CHEST_Z
    CHEST_Z = chest_z
    knee_z = sum(arms[s][4].z for s in arms) / 2
    sL = "l" if LEFT > 0 else "r"       # 인물 왼쪽 접미사
    log(f"navy belt {belt_z:.3f} chest {chest_z:.3f} knee {knee_z:.3f}")
    roll_t = 0.46   # 걷은 소매 끝 (아래팔 길이 비율)

    # 남색 티셔츠 — 목둘레·윗가슴만 (V 열림 안으로 보임)
    tee = shell("tee", lambda i, p, c: c == "torso" and p.z > chest_z - 0.2, 0.008, "nvtee", smooth=6, clear=0.007, neck=0.006)
    finish(tee, 0.002, 1)

    # 비행복 껍질 — 손·발 빼고, 아래팔은 걷은 곳까지
    def keep(i, p, c):
        if c not in ("torso", "arm", "leg"):
            return False
        if c == "leg" and p.z < 0.12:   # 바짓단은 부츠 목을 덮고 발목 위에서 끝남
            return False
        if c == "arm":
            for s in ("l", "r"):
                ua, la, hd = arms[s][0], arms[s][1], arms[s][2]
                if (p.x > 0) == (ua.x > 0):
                    t2, _ = seg_t(p, la, hd)
                    if t2 > roll_t:
                        return False
        return True
    if V3:   # 헐렁한 면 커버올 — 몸 단면 볼록 껍질 + 여유 (기준표 §3)
        suit = coverall_v3(arms, belt_z, chest_z, roll_t + 0.04)
        finish(suit, 0.0, 1)
        _fold_disp(suit.data, arms, belt_z, loose_leg=0.0, loose_arm=0.0, amp=0.0012)
        _folds_v3(suit, arms, belt_z)
        _clear_skin(suit, nk.z - 0.19, nk.z + 0.03, 0.022, nk)   # r11: 2.8 cm 는 어깨가 패드처럼 부풀고 앞 하네스가 묻혔음
    else:
        suit = shell("suit", keep, 0.016, "nvsuit", smooth=12, clear=0.011, neck=0.022)
        finish(suit, 0.0, 1)
        _fold_disp(suit.data, arms, belt_z, loose_leg=0.012, loose_arm=0.007, amp=0.0045)
    # V 열림 — 목 앞에서 가슴뼈까지. 면 중심으로 지우면 가장자리가 계단(찢어진 천)처럼 됐음 → 두 V 선·세로 선으로 먼저 자른 뒤 지움 (D-66 2차)
    vz = chest_z + (0.035 if V3 else -0.02)   # 3차 시안: 지퍼를 가슴 위까지만 열어 좁고 얕은 V
    VS, VW = (0.36, 0.05) if V3 else (0.42, 0.068)

    def in_v(c):
        return c.y < nk.y - 0.02 and c.z > vz and abs(c.x) < min(VW, (c.z - vz) * VS + 0.004)
    bm = bmesh.new()
    bm.from_mesh(suit.data)
    for co, no in (((0.004, 0, vz), (1, 0, -VS)), ((-0.004, 0, vz), (1, 0, VS)), ((VW, 0, 0), (1, 0, 0)), ((-VW, 0, 0), (1, 0, 0))):
        region = [f for f in bm.faces if f.calc_center_median().y < nk.y and f.calc_center_median().z > vz - 0.03]
        geom = list({e for f in region for e in f.edges}) + region + list({v for f in region for v in f.verts})
        bmesh.ops.bisect_plane(bm, geom=geom, plane_co=Vector(co), plane_no=Vector(no).normalized())
    kill = [f for f in bm.faces if in_v(f.calc_center_median())]
    bmesh.ops.delete(bm, geom=kill, context="FACES")
    _drop_islands(bm, 60)
    # 목둘레·V 가장자리 점 고르게 (경계 따라 평균)
    for _ in range(4):
        newc = {}
        for v in bm.verts:
            if v.is_boundary and v.co.z > chest_z - 0.12 and abs(v.co.x) < 0.2:
                nb = [e.other_vert(v) for e in v.link_edges if e.is_boundary]
                if len(nb) == 2:
                    newc[v] = (v.co * 2 + nb[0].co + nb[1].co) / 4
        for v, c in newc.items():
            v.co = c
    bm.to_mesh(suit.data)
    loops = boundary_loops(bm, lambda v: v.co.z > chest_z - 0.12 and abs(v.co.x) < 0.2)
    cpts = [v.co.copy() for v in max(loops, key=len)] if loops else []
    bm.free()
    log(f"깃 가장자리 고리 {[len(l) for l in loops]}")
    finish(suit, 0.003, 0)
    if len(cpts) > 20 and not V3:   # 3차는 아래 깃 스탠드 + 접힌 깃 한 메시로 (따로 만든 판이 UE 에서 찢어진 조각처럼 보였음)
        # 깃 폭: 목 뒤·옆 4 cm, V 아래로 갈수록 좁아짐(앞섶이 겹쳐 닫히는 곳)
        fold_collar("collar", cpts, "nvsuit",
                    lambda p: 0.042 if p.y > nk.y - 0.03 else 0.042 * (0.25 + 0.75 * sstep(vz, vz + 0.09, p.z)), lift=0.019)
    if V3 and len(cpts) > 20:   # 깃 스탠드: 목 뒤·옆에서 목을 감싸 4 cm 서는 셔츠 깃 (시안 정면·측면)
        ring = [q for q in cpts if q.z > vz + 0.06]
        ring.sort(key=lambda q: math.atan2(q.x - nk.x, q.y - nk.y))
        ring = resample_pts(ring, 48, closed=False) if len(ring) > 8 else ring
        bm = bmesh.new()
        rows = [[], [], [], []]
        nr = len(ring)
        for k, q in enumerate(ring):
            out = Vector((q.x - nk.x, q.y - nk.y, 0)).normalized()
            fr = sstep(nk.y - 0.01, nk.y - 0.05, q.y)   # 앞쪽 끝은 낮게 (깃끝이 앞으로 눕는 곳)
            h = 0.018 * (1 - 0.55 * fr)   # v4 r18: 3.4 cm 는 측면에서 턱까지 덮어 목이 안 보였음(시안은 목이 드러남)
            top = q + out * (0.010 + 0.006 * fr) + Vector((0, 0, h))
            # 접힌 깃: 스탠드 위에서 바깥·아래로 접혀 내려옴 (앞 끝은 길고 뾰족하게 — 셔츠 깃끝)
            flen = 0.028 + 0.022 * fr   # r8: 4~7 cm 는 UE 에서 들뜬 판처럼 보였음
            rows[0].append(bm.verts.new(q + out * 0.004 - Vector((0, 0, 0.006))))
            rows[1].append(bm.verts.new(top))
            rows[2].append(bm.verts.new(top + out * 0.010 + Vector((0, 0, 0.004))))
            rows[3].append(bm.verts.new(top + out * (0.012 + 0.006 * fr) - Vector((0, 0, flen)) + Vector((0, -0.008 * fr, 0))))
        for r in range(2):   # r12: 접힌 깃(2·3줄)은 UE 에서 목 뒤로 솟은 조각처럼 보였음 → 매끈한 스탠드 깃만
            for k in range(nr - 1):
                bm.faces.new((rows[r][k], rows[r][k + 1], rows[r + 1][k + 1], rows[r + 1][k]))
        st = new_obj("collar_stand", bm, ["nvsuit"])
        for _ in range(2):
            bmesh_smooth = st.modifiers.new("sm", "SMOOTH")
            bmesh_smooth.iterations = 3
            bmesh_smooth.factor = 0.4
            _apply(st, bmesh_smooth)
        finish(st, 0.003, 1)
    sb = bvh_of(suit, *[o for o in OUT_OBJS if o.name.startswith("collar")])   # 하네스 끈이 깃 위에 얹히게

    # 걷은 소매 끝 (두 겹 말린 단)
    for s in ("l", "r"):
        ua, la, hd = arms[s][0], arms[s][1], arms[s][2]
        c = la.lerp(hd, roll_t - 0.02)
        ax = (hd - la).normalized()
        _ring_tube(f"cuff_{s}", c, ax, _limb_radius(BODY_BVH, c, ax, 0.016), 0.011, "nvsuit")
        c2 = la.lerp(hd, roll_t - 0.075)
        _ring_tube(f"cuff2_{s}", c2, ax, _limb_radius(BODY_BVH, c2, ax, 0.019), 0.009, "nvsuit")

    # 앞 지퍼, 가슴 사선 지퍼 주머니
    zipper(sb, vz - 0.005, pel.z - 0.06, "nvzip")
    for side in (1, -1):
        pts, nrms = _strap_path(sb, [(side * (0.045 + 0.075 * k / 11), chest_z - 0.115 + 0.06 * k / 11) for k in range(12)], 0.002)
        if len(pts) > 3:
            ribbon("chest_zip", pts, nrms, 0.008, 0.0018, "nvzip")
            box("zip_pull", frame(pts[-1] + nrms[-1] * 0.002, nrms[-1]), 0.008, 0.018, 0.003, "nvmetal", 0.001)
    # 종아리 주머니 (부츠 위, 정강이 바깥 앞)
    for s in ("l", "r"):
        cf, ft = arms[s][4], arms[s][5]
        side = 1 if cf.x > 0 else -1
        z = 0.38
        c0 = seg_point(cf, ft, z)
        loc, nr = hit(sb, c0 + Vector((side * 0.25, -0.25, 0)), Vector((-side, 1, 0)))
        if loc:
            m = frame(loc, nr)
            box("calf_pocket", m, 0.09, 0.11, 0.012, "nvsuit", 0.004)
            ribbon("calf_zip", [m @ Vector((-0.04, 0.045, 0.013)), m @ Vector((0.04, 0.045, 0.013))], [nr, nr], 0.007, 0.0015, "nvzip")

    if V3:   # 시안 §3: 넓은 허리 밴드, 허벅지 바깥 앞 카고 포켓(덮개), 무릎 패드, 왼허벅지 앞 세로 칼집
        wc0 = slice_center("torso", belt_z - 0.01)
        wp, wn = ring_pts(sb, wc0, lambda a: belt_z - 0.015, n=64, off=0.003, radius=0.3)
        if len(wp) > 20:
            ribbon("waistband", wp, wn, 0.10, 0.006, "nvsuit", closed=True)
        for s in ("l", "r"):
            th, cf = arms[s][3], arms[s][4]
            side = 1 if th.x > 0 else -1
            z = th.z - (th.z - cf.z) * 0.5
            c0 = seg_point(th, cf, z)
            loc, nr = hit(sb, c0 + Vector((side * 0.35, -0.3, 0)), Vector((-side, 1, 0)))
            if loc:
                m = frame(loc, nr)
                patch_conform("cargo", sb, m, 0.14, 0.17, 0.0005, 0.009, "nvsuit")   # r8: 표면에 붙인 포켓
                patch_conform("cargo_flap", sb, m @ Matrix.Translation((0, 0.065, 0)), 0.15, 0.045, 0.009, 0.004, "nvsuit")
            loc, nr = hit(sb, Vector((cf.x, cf.y - 0.4, cf.z - 0.01)), Vector((0, 1, 0)))
            if loc:
                patch_conform("kneepad", sb, frame(loc, nr), 0.11, 0.12, 0.0005, 0.005, "nvsuit")   # r8: 떠 있던 판 → 무릎에 붙은 포켓
            if side * LEFT > 0:   # 왼허리에서 허벅지 옆으로 늘어진 G-슈트 호스 (시안 정면 오른쪽)
                hp0, hn0 = front_pt(sb, side * 0.17, belt_z - 0.02, 0.01)
                if hp0:
                    o_ = Vector((side, -0.2, 0)).normalized()
                    tube("gs_hose", [hp0, hp0 + o_ * 0.04 + Vector((0, 0, -0.06)), hp0 + o_ * 0.06 + Vector((0, 0, -0.18)),
                                     hp0 + o_ * 0.055 + Vector((0, -0.01, -0.30))], 0.014, "nvrubber")
                z = th.z - (th.z - cf.z) * 0.42
                c0 = seg_point(th, cf, z)
                loc, nr = hit(sb, c0 + Vector((-side * 0.05, -0.4, 0)), Vector((0, 1, 0)))
                if loc:
                    box("knife", frame(loc + nr * 0.004, nr), 0.035, 0.20, 0.012, "nvboot", 0.004)

    # 패치 — 왼가슴 엠블럼, 오른가슴 윙 명찰, 양 어깨 부대 패치
    strap_x = 0.125 if jack else 0.108
    pz = chest_z + 0.005
    pp, nn = front_pt(sb, 0.066 * LEFT * (1 if jack else 0.92), pz, 0.004)
    if pp:
        nav_emblem(frame(pp, nn), 1.0 if jack else 0.85)
    pp, nn = front_pt(sb, -0.064 * LEFT * (1 if jack else 0.92), pz + 0.006, 0.004)
    if pp:
        nav_nametag(frame(pp, nn), 0.082 if jack else 0.07, 0.032 if jack else 0.028)
    for side in (1, -1):
        c, out, ad = arm_patch_frame(side, 0.16)
        loc, nrm = hit(sb, c + out * 0.4, -out)
        if loc:
            nav_shoulder(frame(loc + nrm * 0.003, nrm, up=-ad), 1.0 if jack else 0.88)

    gb = sb
    wc = slice_center("torso", belt_z)
    if not V3:   # 3차: G-슈트는 5단계(장비)에서 시안대로 다시
        # G-슈트 — 허리 아래 배·허벅지·종아리, 무릎 앞 열림, 엉덩이 뒤 열림
        def gkeep(i, p, c):
            if c == "leg":
                return p.z > 0.29
            if c == "torso":
                return p.z < belt_z + 0.03
            return False
        gs = shell("gsuit", gkeep, 0.03, "nvgsuit", smooth=24, clear=0.027)   # 5→3 cm: 제인이 통바지처럼 보였음 (D-66)
        finish(gs, 0.0, 1)
        bm = bmesh.new()
        bm.from_mesh(gs.data)
        kill = []
        for f in bm.faces:
            q = f.calc_center_median()
            if q.y > pel.y + 0.02 and q.z < pel.z + 0.02 and q.z > pel.z - 0.2 and abs(q.x) < 0.11:
                kill.append(f)   # 엉덩이 뒤 (CSU 식 열린 시트)
        bmesh.ops.delete(bm, geom=list(set(kill)), context="FACES")
        _drop_islands(bm, 400)
        bm.to_mesh(gs.data)
        bm.free()
        finish(gs, 0.004, 0)
        gb = bvh_of(gs)
        # G-슈트 밑 비행복은 지움 — 몸 바깥으로 쏜 광선이 G-슈트에 맞는 면 (엉덩이 열린 곳은 광선이 빠져나가 남음). 자세에서 주름이 뚫고 나오던 것 (D-66)
        bm = bmesh.new()
        bm.from_mesh(suit.data)
        kill = [f for f in bm.faces if f.calc_center_median().z < belt_z + 0.02 and covered_by(gb, f.calc_center_median())]
        bmesh.ops.delete(bm, geom=kill, context="FACES")
        _drop_islands(bm, 60)
        bm.to_mesh(suit.data)
        bm.free()
        log(f"G-슈트 밑 비행복 면 {len(kill)} 지움")
        # G-슈트 허리띠, 옆 지퍼, 허벅지 주머니, 끈 조임(바깥 옆 가로 띠), 공기 호스
        wc = slice_center("torso", belt_z)
        wp, wn = ring_pts(gb, wc, lambda a: belt_z - 0.005, n=56, off=0.002, radius=0.27)
        if len(wp) > 20:
            ribbon("gs_belt", wp, wn, 0.04, 0.004, "nvgsuit", closed=True)
        for s in ("l", "r"):
            th, cf = arms[s][3], arms[s][4]
            side = 1 if th.x > 0 else -1
            pts, nrms = [], []
            for k in range(22):
                z = belt_z - 0.04 - (belt_z - 0.04 - 0.31) * k / 21
                c0 = seg_point(th, cf, z) if z > cf.z else seg_point(cf, arms[s][5], z)
                loc, nr = hit(gb, Vector((c0.x + side * 0.4, c0.y, z)), Vector((-side, 0, 0)))
                if loc:
                    pts.append(loc + nr * 0.002)
                    nrms.append(nr)
            if len(pts) > 3:
                ribbon("gs_zip", pts, nrms, 0.01, 0.002, "nvzip")
                for k in range(2, len(pts) - 1, 3):   # 조임 끈
                    q, nq = pts[k], nrms[k]
                    fwd = Vector((0, -1, 0))
                    ribbon("gs_lace", [q + fwd * 0.03 + nq * 0.002, q + nq * 0.004, q - fwd * 0.03 + nq * 0.002],
                           [nq, nq, nq], 0.012, 0.002, "nvharness")
            z = th.z - (th.z - cf.z) * 0.45
            c0 = seg_point(th, cf, z)
            loc, nr = hit(gb, c0 + Vector((side * 0.3, -0.3, 0)), Vector((-side, 1, 0)))
            if loc:
                m = frame(loc, nr)
                box("gs_pocket", m, 0.13, 0.15, 0.018, "nvgsuit", 0.005)
                box("gs_flap", m @ Matrix.Translation((0, 0.055, 0.018)), 0.135, 0.045, 0.005, "nvgsuit", 0.002)
                box("gs_snap", m @ Matrix.Translation((0, 0.045, 0.023)), 0.014, 0.014, 0.003, "nvmetal", 0.001)
        p, n_ = front_pt(gb, -0.13 * LEFT, belt_z - 0.06, 0.006)
        if p:
            tube("gs_hose", [p, p + Vector((-0.035 * LEFT, -0.02, -0.06)), p + Vector((-0.05 * LEFT, -0.01, -0.16))], 0.012, "nvrubber")

    # 전투화
    combat_boots(top=0.135 if V3 else 0.2, key="nvboot", sole_key="nvsole", lace_key="nvrubber")   # D-66 2차: 오리발 부츠 → 발목 덮는 전투화

    # 하네스 — 앞: 어깨 넘어 내려와 가슴 금속 버클 → 허리, 등: 두 어깨 끈이 날개뼈 사이 버클로 모여 한 줄로 허리까지
    sh_top = J(f"clavicle_{sL}").z + 0.05
    meet_z = chest_z + (0.03 if V3 else -0.07)   # 3차 시안: 버클이 날개뼈 사이 높이
    for side in (1, -1):
        pts, nrms = [], []
        for k in range(9):   # 어깨 위 (뒤 → 앞)
            y = 0.07 - 0.14 * k / 8
            loc, nr = hit(sb, (strap_x * 0.95 * side, y, 2.3), (0, 0, -1))
            if loc:
                pts.append(loc + nr * 0.005)
                nrms.append(nr)
        p2, n2 = _strap_path(sb, [(side * (strap_x - 0.01 * k / 21), sh_top - 0.03 - (sh_top - 0.03 - (belt_z - 0.03)) * k / 21)
                                  for k in range(22)], 0.007)
        pts += p2
        nrms += n2
        if V3:
            pts, nrms = smooth_strap(sb, pts, nrms)
        ribbon(f"harness_front_{side}", pts, nrms, 0.05 if V3 else 0.044, 0.009 if V3 else 0.006, "nvharness")   # r13: 시안 웨빙은 두꺼움
        if V3 and len(pts) > 6:
            # r13: 어깨 위 패드 — 끈 위 어깨 꼭대기~앞 쇄골 구간에 두툼한 덧댐 (시안 정면 어깨 끈의 넓은 패드)
            k0 = min(range(len(pts)), key=lambda k: -pts[k].z)
            seg_p = pts[max(0, k0 - 2):k0 + 6]
            seg_n = nrms[max(0, k0 - 2):k0 + 6]
            if len(seg_p) >= 3:
                ribbon(f"harness_pad_{side}", [q + n * 0.009 for q, n in zip(seg_p, seg_n)], seg_n, 0.062, 0.012, "nvharness")
        # 가슴 금속 버클 (코크 고리풍) + 어깨 조절 고리
        bp, bn = front_pt(sb, side * strap_x, chest_z - 0.035, 0.014)
        if bp:
            m = frame(bp, bn)
            box("h_buckle", m, 0.05, 0.034, 0.008, "nvmetal", 0.003)
            box("h_buckle_bar", m @ Matrix.Translation((0, -0.026, 0)), 0.04, 0.012, 0.006, "nvmetal", 0.002)
        bp, bn = front_pt(sb, side * strap_x, sh_top - 0.07, 0.013)
        if bp:
            box("h_adj", frame(bp, bn), 0.048, 0.014, 0.005, "nvmetal", 0.002)
        # 등 사선 끈 (어깨 → 가운데 버클)
        bpts, bnrms = _strap_path(sb, [(side * (strap_x * 0.95 - (strap_x * 0.95) * k / 13), sh_top - 0.03 - (sh_top - 0.03 - meet_z) * k / 13)
                                       for k in range(14)], 0.007, back=True)
        if V3:
            bpts, bnrms = smooth_strap(sb, bpts, bnrms)
        ribbon(f"harness_back_{side}", bpts, bnrms, 0.05 if V3 else 0.044, 0.009 if V3 else 0.006, "nvharness")
        # 허벅지 고리 (G-슈트 위)
        sk = "l" if (arms["l"][3].x > 0) == (side > 0) else "r"
        th, cf = arms[sk][3], arms[sk][4]
        lz = th.z - (th.z - cf.z) * 0.16
        tc = slice_center("leg", lz, side)
        lp, ln = ring_pts(gb, tc, lambda a, lz=lz: lz + 0.03 * math.sin(a), n=44, off=0.004, radius=0.14)
        if len(lp) > 20:
            ribbon(f"legloop_{side}", lp, ln, 0.042, 0.006, "nvharness", closed=True)
        # 허리 끈에서 허벅지 고리로 내려가는 앞 끈
        dp, dn = _strap_path(gb, [(side * (strap_x - 0.01 - 0.02 * k / 7), belt_z - 0.03 - (belt_z - 0.03 - lz - 0.02) * k / 7) for k in range(8)], 0.006)
        if len(dp) > 2:
            ribbon(f"harness_leg_{side}", dp, dn, 0.04, 0.006, "nvharness")
    # 등 가운데 버클 + 세로 끈 + 무전기
    bp, bn = front_pt(sb, 0.0, meet_z, 0.013, back=True)
    if bp:
        m = frame(bp, bn)
        box("h_back_plate", m, 0.06, 0.07, 0.008, "nvharness", 0.004)
        box("h_back_buckle", m @ Matrix.Translation((0, 0, 0.008)), 0.04, 0.045, 0.005, "nvmetal", 0.002)
    if V3:   # 시안 후면: 버클 아래 짧은 탭, 버클에서 두 끈이 엉덩이 옆으로 사선으로 벌어짐
        vp, vn = _strap_path(sb, [(0.0, meet_z - 0.03 - 0.07 * k / 4) for k in range(5)], 0.008, back=True)
        ribbon("harness_back_v", vp, vn, 0.04, 0.006, "nvharness")
        for side in (1, -1):
            dp, dn = _strap_path(sb, [(side * (0.02 + 0.13 * k / 13), meet_z - 0.02 - (meet_z - 0.02 - belt_z - 0.01) * k / 13) for k in range(14)],
                                 0.008, back=True)
            ribbon(f"harness_back_low_{side}", dp, dn, 0.044, 0.006, "nvharness")
            bp2, bn2 = front_pt(sb, side * 0.09, (meet_z + belt_z) / 2 - 0.02, 0.016, back=True)
            if bp2:
                box("h_adj_back", frame(bp2, bn2), 0.05, 0.014, 0.005, "nvmetal", 0.002)
    else:
        vp, vn = _strap_path(sb, [(0.0, meet_z - 0.03 - (meet_z - 0.03 - (belt_z - 0.02)) * k / 11) for k in range(12)], 0.007, back=True)
        ribbon("harness_back_v", vp, vn, 0.046, 0.006, "nvharness")
    rp, rn = front_pt(sb, 0.0, (belt_z - 0.005) if V3 else ((meet_z + belt_z) / 2 - 0.04), 0.02 if V3 else 0.012, back=True)
    if rp:
        m = frame(rp, rn)
        box("radio", m, 0.05, 0.085, 0.03, "nvboot", 0.004)
        box("radio_ant", m @ Matrix.Translation((0.014, 0.06, 0.015)), 0.008, 0.045, 0.008, "nvboot", 0.002)
    # 허리 가로 끈 (하네스)
    hp, hn = ring_pts(sb, wc, lambda a: belt_z + 0.015, n=56, off=0.006, radius=0.27)
    if len(hp) > 20:
        ribbon("harness_belt", hp, hn, 0.04, 0.005, "nvharness", closed=True)
    # 왼쪽 작은 파우치 (하네스 끈 위, 갈비뼈 높이)
    pp, pn = front_pt(sb, strap_x * LEFT, chest_z - 0.17, 0.016)
    if pp:
        m = frame(pp, pn)
        box("pouch", m, 0.065, 0.085, 0.032, "nvharness", 0.008)
        box("pouch_flap", m @ Matrix.Translation((0, 0.03, 0.032)), 0.068, 0.03, 0.006, "nvharness", 0.003)

    # 손목시계 (왼손목)
    la, hd = arms[sL][1], arms[sL][2]
    ax = (hd - la).normalized()
    c = la.lerp(hd, 0.9)
    _ring_tube("watch_band", c, ax, _limb_radius(BODY_BVH, c, ax, 0.003), 0.006, "nvwatch", ref=Vector((0, 1, 0)))
    out = Vector((LEFT, 0, 0))
    out = (out - ax * out.dot(ax)).normalized()
    loc, nr = hit(BODY_BVH, c + out * 0.2, -out)
    if loc:
        m = frame(loc + nr * 0.006, nr, up=ax)
        flat("watch_case", m, [disc(0.019, 28)], "nvwatch", 0, 0.008)
        flat("watch_dial", m, [disc(0.015, 28)], "nvdial", 0.008, 0.001)

    navy_helmet()


def navy_helmet():
    """은회색 쉘 + 검은 바이저 + 산소 마스크·호스. 머리 둘레 자리에 만들고 이름은 helm_ (자세 단계에서 통째로 옆구리로)."""
    hc = Vector((0.0, 0.012, HEAD_TOP - 0.135))
    bm = bmesh.new()
    bmesh.ops.create_uvsphere(bm, u_segments=72, v_segments=44, radius=1.0)
    for v in bm.verts:
        d = v.co.normalized()
        loc, nrm = hit(FACE_BVH, hc + d * 0.5, -d)
        r = (loc - hc).length if loc else 0.12
        v.co = hc + d * (r + 0.026)
    for _ in range(30):
        bmesh.ops.smooth_vert(bm, verts=bm.verts, factor=0.5, use_axis_x=True, use_axis_y=True, use_axis_z=True)
    dele = []
    for v in bm.verts:
        d = (v.co - hc).normalized()
        fr = sstep(0.35, -0.2, d.y)
        if v.co.z < hc.z - 0.125 + 0.055 * fr:
            dele.append(v)
        elif d.y < -0.25 and abs(d.x) < 0.62 and v.co.z < hc.z + 0.01:   # 얼굴 창
            dele.append(v)
    bmesh.ops.delete(bm, geom=dele, context="VERTS")
    h = new_obj("helm_shell", bm, ["nvhelmet"])
    finish(h, 0.007, 1)
    hb = bvh_of(h)
    # 바이저 — 얼굴 창 위를 덮는 검은 판 (쉘보다 1 cm 밖)
    bm = bmesh.new()
    rows = []
    for r in range(9):
        z = hc.z + 0.065 - 0.12 * r / 8
        row = []
        for k in range(25):
            a = math.radians(-90 - 75 + 150 * k / 24)
            d = Vector((math.cos(a), math.sin(a), 0))
            loc, nrm = hit(hb, Vector((hc.x, hc.y, z)) + d * 0.5, -d)
            p = (loc + nrm * 0.01) if loc else Vector((hc.x, hc.y, z)) + d * 0.15
            if not loc or (loc - Vector((hc.x, hc.y, z))).length < 0.09:
                p = Vector((hc.x, hc.y, z)) + d * 0.142
            row.append(bm.verts.new(p))
        rows.append(row)
    for r in range(8):
        for k in range(24):
            bm.faces.new((rows[r][k], rows[r][k + 1], rows[r + 1][k + 1], rows[r + 1][k]))
    vo = new_obj("helm_visor", bm, ["nvvisor"])
    finish(vo, 0.004, 1)
    # 바이저 덮개 테두리 (쉘 색 띠), 옆 고정 나사
    for side in (1, -1):
        loc, nrm = hit(hb, hc + Vector((0.5 * side, -0.05, 0.02)), (-side, 0, 0))
        if loc:
            flat("helm_knob", frame(loc, nrm), [disc(0.016, 20)], "nvmetal", 0, 0.008)
    # 산소 마스크 (얼굴 창 앞 아래, 한쪽에 걸림) + 호스
    side = -LEFT
    mc = Vector((0.06 * side, -0.115, hc.z - 0.10))
    bm = bmesh.new()
    rings = []
    nseg = 28
    for r in range(7):
        t = r / 6
        rx, ry, dz = 0.040 * (1 - 0.42 * t * t), 0.052 * (1 - 0.48 * t * t), 0.062 * math.sin(t * math.pi / 2)
        ring = []
        for k in range(nseg):
            th = 2 * math.pi * k / nseg
            x = rx * math.cos(th) * (1 - 0.38 * max(0.0, math.sin(th)))
            y = ry * math.sin(th) + 0.008 * t
            ring.append(bm.verts.new((x, -(dz - 0.01), y)))
        rings.append(ring)
    for r in range(6):
        for k in range(nseg):
            j = (k + 1) % nseg
            bm.faces.new((rings[r][k], rings[r][j], rings[r + 1][j], rings[r + 1][k]))
    bm.faces.new(rings[-1][::-1])
    rot = Matrix.Rotation(math.radians(-30 * side), 4, "Z") @ Matrix.Rotation(math.radians(25), 4, "X")
    bm.transform(rot)
    bmesh.ops.translate(bm, vec=mc, verts=bm.verts)
    mo = new_obj("helm_mask", bm, ["nvrubber"])
    finish(mo, 0.004, 1)
    fwd = (rot @ Vector((0, -1, 0, 0))).to_3d().normalized()
    vm = frame(mc + fwd * 0.052, fwd)
    flat("helm_valve", vm, [disc(0.014, 20)], "nvmetal", 0, 0.012)
    # 호스: 마스크 아래에서 늘어져 내려감 (주름 고리 관)
    hp = [mc + Vector((0.0, -0.035, -0.05)), mc + Vector((0.02 * side, -0.06, -0.14)), mc + Vector((0.03 * side, -0.04, -0.26)),
          mc + Vector((0.02 * side, -0.02, -0.36))]
    tube("helm_hose", hp, 0.011, "nvrubber")
    from mathutils import geometry as _g
    pts = [_g.interpolate_bezier(hp[0], hp[1], hp[2], hp[3], 24)][0]
    for k in range(1, len(pts) - 1, 2):
        ax = (pts[k + 1] - pts[k - 1]).normalized()
        _ring_tube("helm_hose_rib", pts[k], ax, 0.0115, 0.0025, "nvrubber", n=14)
    tube("helm_strap", [mc + Vector((0.025 * side, 0.03, 0.02)), hc + Vector((0.12 * side, 0.02, -0.06))], 0.005, "nvrubber")


{"flight": build_flight, "ground": build_ground, "dress": build_dress, "tactical": build_tactical, "navy": build_navy}[SET]()

# ---------------------------------------------------------------- 자세 (D-66): 옷을 몸 뼈 가중치로 스키닝 → blender_pose.py 자세를 걸어 굳힘
# FPG_POSE_JSON 이 있으면: 몸 FBX 를 다시 가져와 뼈대(root)를 얻고, 옷 조각마다 몸(가장 가까운 면 보간) 가중치를 옮긴 뒤
# 아마추어 모디파이어로 자세를 적용. helm_ 조각(헬멧·마스크·호스)은 통째로 옆구리 자리(JSON helmet_center·회전)로 옮김.
# 언리얼은 같은 JSON 으로 몸을 같은 자세로 세움(capture_pilots_mh.py FPG_CAP_POSEJSON) → 굳힌 옷(스태틱 메시)이 몸에 맞음.
POSE_JSON = os.environ.get("FPG_POSE_JSON", "").strip()
POSED_FACE = None
if POSE_JSON:
    with open(POSE_JSON, encoding="utf-8") as f:
        PJ = json.load(f)
    before = set(bpy.data.objects)
    bpy.ops.import_scene.fbx(filepath=BODY_FBX)
    new = [o for o in bpy.data.objects if o not in before]
    ARM = next(o for o in new if o.type == "ARMATURE")
    for o in new:   # 뼈대의 부모 빈 객체(BodyMesh_1)는 남김 — 지우면 뼈대의 월드 변환(축 회전·0.01 배)이 바뀌어 옷이 흩어짐
        if o.type == "MESH":
            bpy.data.objects.remove(o, do_unlink=True)
    bpy.context.view_layer.update()
    AWm = ARM.matrix_world.copy()
    rest_head = (AWm @ ARM.pose.bones["head"].matrix).copy()
    for o in OUT_OBJS:
        if o.name.startswith("helm"):
            continue
        bpy.context.view_layer.objects.active = o
        for g in body.vertex_groups:
            o.vertex_groups.new(name=g.name)
        dt = o.modifiers.new("dt", "DATA_TRANSFER")
        dt.object = body
        dt.use_vert_data = True
        dt.data_types_verts = {"VGROUP_WEIGHTS"}
        dt.vert_mapping = "POLYINTERP_NEAREST"
        dt.layers_vgroup_select_src = "ALL"
        dt.layers_vgroup_select_dst = "NAME"
        with bpy.context.temp_override(object=o, active_object=o, selected_objects=[o]):
            bpy.ops.object.modifier_apply(modifier="dt")
        am = o.modifiers.new("arm", "ARMATURE")
        am.object = ARM
    # 몸(미리보기용)도 같은 뼈대로
    am = body.modifiers.new("arm", "ARMATURE")
    am.object = ARM
    for pb in ARM.pose.bones:
        b = PJ["basis"].get(pb.name)
        if b:
            pb.matrix_basis = Matrix(b)
    bpy.context.view_layer.update()
    head_delta = (AWm @ ARM.pose.bones["head"].matrix) @ rest_head.inverted()
    for o in OUT_OBJS + [body]:
        if o.name.startswith("helm"):
            continue
        with bpy.context.temp_override(object=o, active_object=o, selected_objects=[o]):
            bpy.ops.object.modifier_apply(modifier="arm")
        for g in list(o.vertex_groups):
            o.vertex_groups.remove(g)
    face.data.transform(head_delta)   # 얼굴은 머리 뼈를 따라 통째로 (미리보기용)
    # 헬멧: 머리 둘레 중심 hc → 옆구리 중심 C, 회전은 blender_pose 의 Rh
    hc = Vector((0.0, 0.012, HEAD_TOP - 0.135))
    Hm = Matrix(PJ["helmet"])
    C = Vector(PJ["helmet_center"])
    Rh = Hm.to_3x3().to_4x4()
    HT = Matrix.Translation(C) @ Rh @ Matrix.Translation(-hc)
    for o in OUT_OBJS:
        if o.name.startswith("helm"):
            o.data.transform(HT)
    bpy.data.objects.remove(ARM, do_unlink=True)
    log(f"posed with {POSE_JSON} helmet → {tuple(round(c, 3) for c in C)}")

    # 자세에서 피부가 옷을 뚫던 것(잭 오른어깨, D-66) → 굳힌 몸에서 옷 점을 최소 간격 밖으로 밀어냄
    PBVH = bvh_of(body)
    MINOFF = {"tee": 0.003, "suit": 0.008, "collar": 0.011, "gsuit": 0.012}
    for o in OUT_OBJS:
        mo = next((v for k, v in MINOFF.items() if o.name == k or o.name.startswith(k + ".")), None)
        if mo is None:
            continue
        moved = 0
        for v in o.data.vertices:
            loc, nrm, _, dist = PBVH.find_nearest(v.co)
            if loc is None or dist > 0.06:
                continue
            dd = (v.co - loc).dot(nrm)
            if dd < mo:
                v.co = v.co + nrm * (mo - dd)
                moved += 1
        log(f"밀어냄 {o.name} {moved}")

# ---------------------------------------------------------------- 정점 색 (D-66 2차): R = 주름 그늘(가림 정도), G = 솔기까지 거리(0~3 cm)
# 면 직물 재질(M_FPG_Fabric, import_outfit.py)이 R 로 주름 골을 어둡게, G 로 솔기 선·두 줄 박음질을 그림. 텍스처·UV 없이.
FABRIC = {"nvsuit", "nvgsuit", "nvharness", "nvtee"}
FABRIC_SPEC = {"nvsuit": 1.0, "nvgsuit": 1.15, "nvharness": 1.6, "nvtee": 0.4}   # 능직 결 세기 (하네스 웨빙은 굵게)


def seam_dist(p):
    """비행복 솔기까지 거리(m): 몸통·다리 옆선, 다리 안쪽 선, 팔 아래 선, 진동(어깨) 둘레, 허리 이음."""
    c = CAT_NEAR(p)
    best = 0.03
    if c == "torso":
        cy = PEL_Y
        a = math.atan2(p.x, -(p.y - cy))
        r = math.hypot(p.x, p.y - cy)
        best = min(best, r * abs(abs(a) - math.pi / 2), abs(p.z - BELT_Z))
    elif c == "leg":
        sg = "l" if (p.x > 0) == (LEFT > 0) else "r"
        th, ca = J(f"thigh_{sg}"), J(f"calf_{sg}")
        ax = (ca - th).normalized() if p.z > ca.z else (J(f"foot_{sg}") - ca).normalized()
        o = th if p.z > ca.z else ca
        rad = (p - o) - ax * (p - o).dot(ax)
        r = rad.length
        if r > 1e-4:
            a = math.atan2(rad.x, -rad.y)
            best = min(best, r * abs(abs(a) - math.pi / 2))
    elif c == "arm":
        sg = "l" if (p.x > 0) == (LEFT > 0) else "r"
        ua, la = J(f"upperarm_{sg}"), J(f"lowerarm_{sg}")
        ax = (la - ua).normalized()
        t = (p - ua).dot(ax)
        rad = (p - ua) - ax * t
        r = rad.length
        if r > 1e-4:
            down = Vector((0, 0, -1)) - ax * (-ax.z)
            if down.length > 1e-4:
                cosv = max(-1.0, min(1.0, rad.normalized().dot(down.normalized())))
                best = min(best, r * math.acos(cosv))
        best = min(best, abs(t - 0.015))
    return max(0.0, min(0.03, best))


def bake_vc():
    dg = bpy.context.evaluated_depsgraph_get()
    allv, allf = [], []
    for o in OUT_OBJS + [body]:
        if o.name.startswith("helm"):
            continue
        me = o.evaluated_get(dg).to_mesh()
        b0 = len(allv)
        allv += [o.matrix_world @ v.co for v in me.vertices]
        allf += [[b0 + i for i in pl.vertices] for pl in me.polygons]
    occ_bvh = BVHTree.FromPolygons(allv, allf)
    # 반구 방향 12개 (피보나치)
    dirs = []
    for k in range(12):
        z = 1 - (k + 0.5) / 12
        r = math.sqrt(max(0.0, 1 - z * z))
        ph = k * 2.39996
        dirs.append(Vector((r * math.cos(ph), r * math.sin(ph), z)))
    import time as _t
    t0 = _t.time()
    for o in OUT_OBJS:
        keys = {m.name[2:] for m in o.data.materials if m}
        me = o.data
        if "Col" not in me.color_attributes:
            me.color_attributes.new("Col", "FLOAT_COLOR", "POINT")
        ca = me.color_attributes["Col"]
        me.color_attributes.active_color = ca
        if not keys & FABRIC:
            for i in range(len(me.vertices)):
                ca.data[i].color = (1, 0.0, 0, 1)
            continue
        me.update()
        ao = []
        for v in me.vertices:
            n = v.normal
            tx = n.orthogonal().normalized()
            ty = n.cross(tx)
            occ = 0.0
            for d in dirs:
                w = tx * d.x + ty * d.y + n * d.z
                h = occ_bvh.ray_cast(v.co + n * 0.0015, w, 0.06)
                if h[0] is not None:
                    occ += (1 - h[3] / 0.06) * d.z
            ao.append(occ)
        norm = sum(d.z for d in dirs)
        ao = [1 - min(1.0, a / norm * 1.1) for a in ao]
        # 이웃 평균 두 번 (얼룩 줄이기)
        nb = [[] for _ in me.vertices]
        for e in me.edges:
            a_, b_ = e.vertices
            nb[a_].append(b_)
            nb[b_].append(a_)
        for _ in range(2):
            ao = [(ao[i] * 2 + sum(ao[j] for j in nb[i])) / (2 + len(nb[i])) for i in range(len(ao))]
        for i, v in enumerate(me.vertices):
            ca.data[i].color = (ao[i], seam_dist(v.co) / 0.03, 0, 1)
        log(f"정점 색 {o.name} {len(me.vertices)} 점 ({_t.time() - t0:.0f}s)")


if SET == "navy":
    PEL_Y = J("pelvis").y
    BELT_Z = J("pelvis").z + 0.07
    bake_vc()

# ---------------------------------------------------------------- 내보내기
for o in OUT_OBJS:
    o.select_set(True)
fbx = os.path.join(OUT, f"{NAME}_{SET}_{TEAM}.fbx")
bpy.ops.object.select_all(action="DESELECT")
for o in OUT_OBJS:
    o.select_set(True)
bpy.context.view_layer.objects.active = OUT_OBJS[0]
bpy.ops.export_scene.fbx(filepath=fbx, use_selection=True, object_types={"MESH"}, apply_unit_scale=True,
                         mesh_smooth_type="FACE", add_leaf_bones=False, bake_anim=False)
used = sorted({s.material.name[2:] for o in OUT_OBJS for s in o.material_slots if s.material})
with open(os.path.join(OUT, f"{NAME}_{SET}_{TEAM}_mats.json"), "w", encoding="utf-8") as f:
    json.dump({f"M_{k}": dict({"color": lin(PAL[k][0]), "roughness": PAL[k][1], "metallic": PAL[k][2]},
                             **({"camo": [lin(h) for h in CAMO[k][0]], "cell": CAMO[k][1], "blob": CAMO[k][2]} if k in CAMO else {}),
                             **({"emissive": globals().get("EMISSIVE", {})[k]} if k in globals().get("EMISSIVE", {}) else {}),
                             **({"fabric": FABRIC_SPEC.get(k, 1.0)} if k in globals().get("FABRIC", ()) else {}))
               for k in used}, f, indent=1)
log(f"wrote {fbx} objects={len(OUT_OBJS)} mats={used}")
# 언리얼용: 한 메시로 합쳐 내보냄 (조각마다 스태틱 메시 에셋이 생기지 않게). 재질 슬롯 이름 M_<키> 는 그대로.
bpy.ops.object.join()
OUT_OBJS[0].name = f"SM_{NAME}_{SET}_{TEAM}"
fbx_ue = os.path.join(OUT, f"SM_{NAME}_{SET}_{TEAM}.fbx")
bpy.ops.export_scene.fbx(filepath=fbx_ue, use_selection=True, object_types={"MESH"}, apply_unit_scale=True,
                         mesh_smooth_type="FACE", add_leaf_bones=False, bake_anim=False, colors_type="LINEAR")
log(f"wrote {fbx_ue}")

# ---------------------------------------------------------------- 미리보기 (확인용)
if RENDER:
    for o in (body, face):
        o.data.materials.clear()
        o.data.materials.append(mat("skin"))
    sc = bpy.context.scene
    sc.render.engine = "BLENDER_EEVEE"
    sc.render.resolution_x, sc.render.resolution_y = 900, 1300
    sc.render.film_transparent = False
    w = bpy.data.worlds.new("w")
    w.use_nodes = True
    w.node_tree.nodes["Background"].inputs[0].default_value = (0.42, 0.42, 0.42, 1) if V3 else (0.05, 0.07, 0.1, 1)
    w.node_tree.nodes["Background"].inputs[1].default_value = 0.6
    sc.world = w
    for rot, en in (((50, 0, -30), 4.0), ((60, 0, 150), 2.0), ((80, 0, 90), 1.5)):
        ld = bpy.data.lights.new("sun", "SUN")
        ld.energy = en
        lo = bpy.data.objects.new("sun", ld)
        lo.rotation_euler = [math.radians(a) for a in rot]
        sc.collection.objects.link(lo)
    cam = bpy.data.objects.new("cam", bpy.data.cameras.new("cam"))
    cam.data.lens = 85
    sc.collection.objects.link(cam)
    sc.camera = cam
    tgt = Vector((0, 0, 0.98))
    for nm, yaw in (("front", 0), ("q34", 35), ("side", 90), ("back", 180)):
        a = math.radians(yaw)
        cam.location = tgt + Vector((math.sin(a) * 6.2, -math.cos(a) * 6.2, 0.15))
        cam.rotation_euler = (tgt - cam.location).to_track_quat("-Z", "Y").to_euler()
        sc.render.filepath = os.path.join(OUT, f"{NAME}_{SET}_{TEAM}_{nm}.png")
        bpy.ops.render.render(write_still=True)
    log("rendered")
