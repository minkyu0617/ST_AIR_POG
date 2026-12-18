"""
제인(HALO) 머리카락을 블렌더에서 직접 기르기 (2026-12-08, D-45 5차-3)
사용자 지시: "메타휴먼에서 적절한 걸 찾아 적용하려하지 말고, 이미지를 기준으로 직접 그려봐."
참고 사진에서 가져온 것은 머리 모양뿐 (얼굴은 손대지 않음):
  - 숱 많은 윗머리가 한쪽(캐릭터의 오른쪽)으로 넘어가며 볼륨이 있음, 가르마는 캐릭터 왼쪽
  - 앞머리가 이마를 사선으로 덮어 눈썹 근처까지
  - 옆머리는 짧고 귀 뒤로 넘김 (귀가 보임)
  - 뒷머리·목덜미는 아주 짧게
사용:
  blender -b -P Tools/metahuman/blender_hair_halo.py -- <head.fbx> <out_dir> [strands]
출력: <out_dir>/HALO_hair.abc (언리얼 그룸 가져오기용), HALO_hair.blend, HALO_hair_<view>.png (미리보기)
좌표: FBX 를 가져온 블렌더 공간 그대로 (언리얼 쪽 되돌림은 import 단계에서 처리)
"""
import math
import os
import random
import sys

import bpy
import bmesh
from mathutils import Vector, Matrix
from mathutils.bvhtree import BVHTree

argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
FBX = argv[0]
OUT = os.path.abspath(argv[1])   # 상대 경로면 렌더가 드라이브 루트로 감
N_STRANDS = int(argv[2]) if len(argv) > 2 else 30000
SEG = 18
RADIUS = float(os.environ.get("FPG_HAIR_RADIUS", "0.00011"))   # m — 언리얼에서 0.00007 은 숱이 적어 보였음 (b5)
STYLE = os.environ.get("FPG_HAIR_STYLE", "ponytail")
V2HAIR = os.environ.get("FPG_HAIR_V2") == "1"   # D-66 v2 시안 (굵고 느슨한 포니테일·윗머리 볼륨·잔머리)
HNAME = os.environ.get("FPG_HAIR_NAME", "HALO")   # 출력 파일 이름 앞부분 (D-66 v4: 잭 = LANCER)
os.makedirs(OUT, exist_ok=True)
rng = random.Random(7)


def log(m):
    print(f"FPG HAIR: {m}", flush=True)


# ---------------------------------------------------------------- 머리 가져오기
bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.ops.import_scene.fbx(filepath=FBX)
meshes = [o for o in bpy.context.scene.objects if o.type == "MESH"]
head = max(meshes, key=lambda o: len(o.data.vertices))
for o in bpy.context.scene.objects:
    if o is not head and o.type == "MESH" and "lod" in o.name.lower() and o.name != head.name:
        o.hide_render = True
# 뼈대 해제·변환 적용 — 월드 좌표로 고정
for m in list(head.modifiers):
    head.modifiers.remove(m)
mw = head.matrix_world.copy()
head.parent = None
head.matrix_world = mw
bpy.context.view_layer.objects.active = head
for o in bpy.context.scene.objects:
    o.select_set(o is head)
bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
for o in [o for o in bpy.context.scene.objects if o is not head]:
    bpy.data.objects.remove(o, do_unlink=True)

V = [v.co.copy() for v in head.data.vertices]
zs = [v.z for v in V]
span = max(zs) - min(zs)
if span > 5:  # cm 로 들어왔으면 m 로
    s = 0.01
    head.data.transform(Matrix.Scale(s, 4))
    V = [v * s for v in V]
    zs = [v.z for v in V]
    log("cm → m 변환")
top = max(zs)
log(f"verts {len(V)} span {max(zs)-min(zs):.3f} top {top:.3f}")

# 머리 중심·정면 찾기 — 정수리에서 10cm 아래를 중심 높이로, 코끝 방향을 정면으로
cr = [v for v in V if v.z > top - 0.10]
cx = (min(v.x for v in cr) + max(v.x for v in cr)) / 2
cy = (min(v.y for v in cr) + max(v.y for v in cr)) / 2
C = Vector((cx, cy, top - 0.10))
band = [v for v in V if top - 0.175 < v.z < top - 0.125]
nose = max(band, key=lambda v: (v.x - cx) ** 2 + (v.y - cy) ** 2)
F = Vector((nose.x - cx, nose.y - cy, 0)).normalized()
# 축에 맞춤 (MetaHuman 얼굴은 축 정렬)
F = Vector((round(F.x), round(F.y), 0)) if max(abs(F.x), abs(F.y)) > 0.9 else F
U = Vector((0, 0, 1))
R = F.cross(U).normalized()   # 캐릭터의 오른쪽
log(f"center {tuple(round(c, 3) for c in C)} forward {tuple(round(c, 2) for c in F)}")
# 머리 반지름 (좌우·앞뒤)
lv = [((v - C).dot(R), (v - C).dot(F)) for v in V if abs(v.z - C.z) < 0.01]
RAD_X = max(abs(a) for a, b in lv)
RAD_Y = max(abs(b) for a, b in lv)
log(f"radius side {RAD_X:.3f} front/back {RAD_Y:.3f}")

bm = bmesh.new()
bm.from_mesh(head.data)
bm.faces.ensure_lookup_table()
bvh = BVHTree.FromBMesh(bm)


def local(p):
    d = p - C
    return Vector((d.dot(R), d.dot(F), d.dot(U)))


def world(l):
    return C + R * l.x + F * l.y + U * l.z


def lerp(a, b, t):
    return a + (b - a) * t


def smooth(e0, e1, x):
    t = min(1.0, max(0.0, (x - e0) / (e1 - e0)))
    return t * t * (3 - 2 * t)


def hairline(az):
    """방위각(도, 0=정면, ±=좌우, 180=뒤)별 머리선 앙각(도) — 이마는 높게, 귀 위는 낮게, 목덜미는 아주 낮게"""
    a = abs(az)
    pts = [(0, 27), (35, 24), (60, 16), (80, 9), (100, 6), (120, -6), (150, -30), (180, -42)]
    if STYLE == "ponytail":   # 묶은 머리는 이마 머리선이 드러남 — 이마 위로 뿌리가 내려오면 가닥이 이마를 가로질렀음 (D-65 2차)
        pts = [(0, 31), (35, 28), (60, 19), (80, 10), (100, 6), (120, -6), (150, -30), (180, -42)]
    for (a0, e0), (a1, e1) in zip(pts, pts[1:]):
        if a <= a1:
            return lerp(e0, e1, (a - a0) / (a1 - a0))
    return pts[-1][1]


def hairline_jack(az):
    """D-66 v4 잭: 머리선 높이(머리 중심=눈 높이 기준, m).
    r17: 시안 정면 픽셀 — 머리선 가운데는 눈에서 26 px 위(이마 높이/눈~턱 = 0.55, r16 렌더는 0.7 이라 이마가 높았음) → 6.2 cm,
    관자놀이 모서리(가운데서 5.8 cm 옆)는 눈 위 5.6 cm, 귀 앞 구레나룻은 눈 높이까지.
    블렌더 미리보기에서 보이는 머리선이 뿌리보다 1.5 cm 가량 높아 보여(앞 가닥이 성기고 뒤로 서서) 가운데 4.5 cm 로 내림."""
    a = abs(az)
    pts = [(0, 0.050), (12, 0.051), (24, 0.055), (36, 0.054), (50, 0.038), (62, 0.017), (75, 0.002), (88, -0.012), (100, 0.0), (120, -0.03), (150, -0.07), (180, -0.088)]   # r21: 옅어지는 폭을 12 mm 로 넓혀 기준선 4 mm 올림
    for (a0, e0), (a1, e1) in zip(pts, pts[1:]):
        if a <= a1:
            return lerp(e0, e1, (a - a0) / (a1 - a0))
    return pts[-1][1]


def angles(l):
    az = math.degrees(math.atan2(l.x, l.y))
    el = math.degrees(math.asin(max(-1, min(1, l.z / max(l.length, 1e-6)))))
    return az, el


# ---------------------------------------------------------------- 뿌리 뿌리기
tris = []
for f in bm.faces:
    c = f.calc_center_median()
    l = local(c)
    az, el = angles(l)
    if STYLE == "jack":
        # r18: 머리선이 자로 그은 듯 곧게 잘려 보였음 → 면마다 ±4 mm 흔들기 + 아래 6 mm 는 듬성듬성(점점 옅어지게)
        hl = hairline_jack(az) + 0.004 * math.sin(az * 0.31 + l.x * 400.0) * math.cos(az * 0.17)
        # r21: 6 mm 로는 언리얼에서 머리선이 빗살처럼 보였음 → 12 mm 에 걸쳐 제곱으로 옅어지게
        if l.z < hl - 0.012 or (l.z < hl and rng.random() > ((l.z - hl + 0.012) / 0.012) ** 2):
            continue
    elif el < hairline(az) - 2:
        continue
    # 단발: 이마·관자놀이 머리선 바로 위 뿌리는 뺌 — 볼 옆으로 가는 가닥이 비쳐 보였음 (b4)
    # 귀 제외 — 옆쪽에서 머리 반지름보다 많이 튀어나온 곳
    if 70 < abs(az) < 125 and el < 25 and math.hypot(l.x, l.y) > RAD_X * 1.12:
        continue
    vs = [v.co for v in f.verts]
    # 잭: 머리선 바로 위 1.5 cm 는 3배 촘촘히 — 미리보기에서 앞 가닥이 성겨 머리선이 실제 뿌리보다 1.5 cm 높아 보였음
    dense = 1.5 if (STYLE == "jack" and 0.004 < l.z - hairline_jack(az) < 0.02 and abs(az) < 75) else 1.0   # r18: 3배는 띠처럼 진했음, r20: 2배도 머리선이 빗살처럼 보여 1.5
    if STYLE == "jack" and (abs(az) > 60 and el < 35):
        dense = max(dense, 1.8)   # r20: 옆·뒤 짧은 머리 사이로 두피가 반점처럼 비쳤음
    for i in range(1, len(vs) - 1):
        a, b, cc = vs[0], vs[i], vs[i + 1]
        area = (b - a).cross(cc - a).length / 2 * dense
        if area > 0:
            tris.append((a, b, cc, area, f.normal.copy()))
total = sum(t[3] for t in tris)
log(f"scalp tris {len(tris)} area {total*1e4:.0f} cm2")
cum = []
acc = 0
for t in tris:
    acc += t[3]
    cum.append(acc)


def sample_root():
    import bisect
    x = rng.random() * total
    t = tris[bisect.bisect_left(cum, x)]
    u, v = rng.random(), rng.random()
    if u + v > 1:
        u, v = 1 - u, 1 - v
    p = t[0] + (t[1] - t[0]) * u + (t[2] - t[0]) * v
    return p, t[4]


# ---------------------------------------------------------------- 흐름 (지역별 방향·길이)
PART_X = -0.022   # 가르마 — 캐릭터 왼쪽으로 2.2cm


def design(root_l, az, el):
    """뿌리 위치 → (흐름 방향(로컬), 길이 m, 들뜸 m)"""
    front = smooth(-0.02, 0.07, root_l.y)          # 앞쪽일수록 1
    back = smooth(0.0, -0.08, root_l.y)            # 뒤쪽일수록 1
    topness = smooth(20, 60, el)                    # 정수리일수록 1
    side = smooth(50, 95, abs(az)) * (1 - smooth(130, 165, abs(az)))
    nape = smooth(120, 165, abs(az)) * (1 - topness)
    # 가르마는 앞·정수리에만 (2차: 뒤통수까지 세로 줄이 생겼음)
    part_w = smooth(-0.045, 0.0, root_l.y)
    right_of_part = lerp(1.0, smooth(PART_X - 0.006, PART_X + 0.006, root_l.x), part_w)

    # 오른쪽으로 넘기는 윗머리 + 앞쪽은 이마로 사선 낙하 (뒤로 갈수록 옆으로 덜 넘김)
    sweep = Vector((1.0 - 0.7 * back, 0.25 * front - 0.6 * back, 0.15))
    fringe = Vector((1.0, 0.3, -0.15))   # 이마를 가로질러 옆으로 (언리얼 첫 촬영: 이마에 가는 가닥이 커튼처럼 늘어짐)
    top_dir = sweep.lerp(fringe, front * 0.85)
    # 가르마 왼쪽: 왼쪽 아래 뒤로 (귀 뒤로)
    left_dir = Vector((-0.7, -0.35 * (1 - front) + 0.25 * front, -0.45))
    d = left_dir.lerp(top_dir, right_of_part)
    # 옆머리: 귀 뒤로 넘김 (뒤·아래)
    sgn = max(-1.0, min(1.0, root_l.x / (RAD_X * 0.6)))   # 가운데서 0 — 뒤통수 가운데 갈라짐 방지 (3차)
    side_dir = Vector((0.1 * sgn, -0.9, -0.35))
    d = d.lerp(side_dir, side * (1 - topness * 0.7))
    # 뒷머리: 아래로 짧게
    d = d.lerp(Vector((0.1 * sgn, -0.25, -1.0)), max(nape, back * (1 - topness) * 0.8))

    # 길이: 정수리 길게(볼륨), 앞머리는 눈썹 근처까지, 옆은 귀 위에서 끝나게 짧게, 목덜미 아주 짧게
    # (2차: 옆머리가 귀를 덮어 바가지 모양, 앞머리 한 다발이 볼까지 내려왔음)
    length = 0.07 + 0.04 * topness * (0.6 + 0.4 * right_of_part)
    length = lerp(length, 0.08, front * (1 - topness))
    length = lerp(length, 0.035, side * (1 - topness))
    length = lerp(length, 0.025, nape)
    # 들뜸(볼륨): 윗머리가 두피에서 떠 있게
    lift = 0.004 + 0.016 * topness * (0.5 + 0.5 * right_of_part) + 0.006 * front
    lift = lerp(lift, 0.003, max(side * (1 - topness), nape))
    return d.normalized(), length * (0.85 + 0.3 * rng.random()), lift


def design_bob(root_l, az, el):
    """턱선 단발 + 캐릭터 왼쪽 옆가르마 (2026-12-08 사용자 "헤어스타일이 안어울려. 다르게 해줘.")
    가르마 오른쪽 숱이 이마 가장자리를 사선으로 덮고 오른쪽으로 떨어짐, 왼쪽은 귀 뒤로 넘김, 끝선은 턱 (앞이 살짝 긴 A라인)."""
    front = smooth(-0.02, 0.07, root_l.y)
    back = smooth(0.0, -0.08, root_l.y)
    topness = smooth(20, 60, el)
    side = smooth(50, 95, abs(az)) * (1 - smooth(130, 165, abs(az)))
    part_w = smooth(-0.06, 0.0, root_l.y)
    rp = lerp(1.0 if root_l.x > PART_X else 0.0, smooth(PART_X - 0.005, PART_X + 0.005, root_l.x), part_w)
    s = rp * 2 - 1   # 가르마 기준 +1 오른쪽, -1 왼쪽
    # 뒤쪽은 가르마와 상관없이 자기 쪽으로 떨어짐
    s = lerp(s, max(-1.0, min(1.0, root_l.x / (RAD_X * 0.5))), back)
    d = Vector((0.9 * s, -0.25 * back + 0.25 * front * rp, -0.35))
    # 오른쪽 앞머리: 이마 가장자리를 사선으로
    d = d.lerp(Vector((1.0, -0.2, -0.05)), front * rp * (1 - topness * 0.5))
    # 왼쪽 앞머리: 얼굴로 내려오지 않고 옆으로 (b2: 얼굴을 덮었음)
    d = d.lerp(Vector((-1.0, -0.2, -0.05)), front * (1 - rp) * (1 - topness * 0.5))
    # 옆·뒤: 아래로
    d = d.lerp(Vector((0.15 * s, -0.15, -1.0)), max(side, back) * (1 - topness))
    # 왼쪽 옆머리는 귀 뒤로
    tuck = 0.0
    d = d.lerp(Vector((-0.15, -1.0, -0.45)), tuck)
    end_z = lerp(-0.095, -0.12, smooth(-0.06, 0.06, root_l.y))   # 머리 중심 기준 끝선 높이 (턱)
    end_z = lerp(end_z, -0.06, tuck)   # 귀 뒤로 넘긴 쪽은 귀 아래까지만
    length = max(0.05, (root_l.z - end_z) * 1.6 + 0.05 + 0.03 * topness)   # 넉넉히 기르고 끝선에서 자름
    lift = lerp(0.004, 0.007, topness)
    END_Z[0] = end_z * (0.98 + 0.04 * rng.random())
    return d.normalized(), length * (0.95 + 0.1 * rng.random()), lift


def design_jack(root_l, az, el):
    """D-66 v4 잭 (시안 jack_jane_v2_turnaround) — r17: 짧고 위로 선 결.
    캐릭터 오른쪽 옆가르마, 앞머리는 이마 위에서 위·왼쪽으로 솟는 볼륨(약 2.5 cm), 윗머리 짧게(3~4 cm) 뒤·왼쪽,
    옆·뒤는 아주 짧게(0.6~0.9 cm, 두피가 살짝 비치게). r16: 6~7 cm 를 뒤로 눕혀 붙인 덩어리였음."""
    PART = 0.032                                     # 가르마: 캐릭터 오른쪽 3.2 cm
    front = smooth(0.0, 0.075, root_l.y)
    topness = smooth(20, 55, el)
    # 짧게 친 곳: 옆은 관자놀이 능선(고도 35~55°) 아래, 뒤통수는 고도 30~55° 아래 (미리보기: 옆·뒤가 4 cm 로 길게 흘렀음)
    side = smooth(55, 90, abs(az)) * (1 - smooth(26, 46, el))   # r20: 관자놀이 위가 길게 흘렀음 (18~38°) · 미리보기 2: 35~55° 는 윗머리가 좁아 닭벼슬처럼 보였음
    nape = smooth(100, 150, abs(az)) * (1 - smooth(20, 45, el))
    part_w = smooth(-0.05, 0.0, root_l.y)
    rp = lerp(0.0, smooth(PART - 0.004, PART + 0.004, root_l.x), part_w)   # 1 = 가르마 오른쪽(작은 쪽)
    sgn = 1.0 if root_l.x >= 0 else -1.0
    short = max(side, nape)
    d_main = Vector((-0.25, -0.75, 0.35)).lerp(Vector((-0.35, -0.25, 0.90)), front)   # 앞은 위로, 정수리는 뒤로
    d_small = Vector((0.75, -0.35, -0.30))           # 가르마 오른쪽: 옆으로 눕힘
    d = d_main.lerp(d_small, rp)
    d = d.lerp(Vector((0.2 * sgn, -0.45, -0.85)), short)
    length = lerp(0.045, 0.065, front) * (1 - 0.3 * rp)   # r20: 시안 앞 6~7 cm·정수리 4~5 cm (뿌리를 위로 세워 출발하니 처지지 않음)
    length = lerp(length, lerp(0.010, 0.018, smooth(-0.05, 0.02, root_l.z)), short)   # 옆·뒤 1~2 cm 페이드(아래로 갈수록 짧게)
    lift = 0.005 + 0.006 * topness * (1 - rp) + 0.014 * front * (1 - rp)
    lift = lerp(lift, 0.0008, short)
    # 결: 윗머리는 다발마다 방향·높이를 흔들어 매끈한 껍데기(미리보기 1차)가 아니라 삐죽한 다발로
    mess = (1 - short) * (0.5 + 0.5 * front)
    d = d + Vector((rng.uniform(-1, 1), rng.uniform(-1, 1), rng.uniform(-0.3, 1))) * 0.2 * mess
    lift *= 1 + mess * rng.uniform(-0.3, 0.3)
    return d.normalized(), length * (0.85 + 0.3 * rng.random()), lift


STYLE = os.environ.get("FPG_HAIR_STYLE", "ponytail")   # ponytail(D-65) / bob(턱선 단발, 6차) / pixie(짧은 커트, 5차) / jack(D-66 v4)
if STYLE == "bob":
    design = design_bob   # noqa: F811
elif STYLE == "jack":
    design = design_jack   # noqa: F811
log(f"style {STYLE}")


def surface_push(p, off):
    hit = bvh.find_nearest(p)
    if hit[0] is None:
        return p
    q, n = hit[0], hit[1]
    # 머리 안쪽이면 밖으로
    if (p - q).dot(n) < off:
        p = q + n * off
    return p


# ---------------------------------------------------------------- 가닥 기르기 (가이드 + 뭉침)
N_GUIDE = max(400, N_STRANDS // 40)


def grow(p0, n0, flow_l, length, lift, jitter):
    flow = (R * flow_l.x + F * flow_l.y + U * flow_l.z).normalized()
    pts = [p0.copy()]
    p = p0.copy()
    if STYLE == "jack":
        # r20: 이마 쪽 뿌리는 법선이 앞을 보고 있어 가닥이 앞으로 나갔다가 처져 이마를 덮었음(r18·r19) → 위로 세워 출발
        n0 = (n0 * 0.35 + U * 0.65 + flow * 0.2).normalized()
    d = n0.normalized()
    step = length / (SEG - 1)
    for i in range(1, SEG):
        t = i / (SEG - 1)
        # 처음엔 두피 수직으로 섰다가 흐름 방향으로, 끝으로 갈수록 중력
        w = smooth(0.0, 0.35, t)
        target = (n0 * (1 - w) + flow * w).normalized()
        target = (target + Vector((0, 0, -1)) * ((0.04 if STYLE == "jack" else 0.15) * t * t)).normalized()
        # 단발: 머리 가장 넓은 곳 아래로는 두피를 떠나 아래로 늘어뜨림 (목·턱에 달라붙지 않게)
        pl = local(p)
        hw = smooth(0.07, -0.03, pl.z) if STYLE == "bob" else 0.0   # 단발: 늘어뜨리는 정도 (갑자기 바꾸면 귀 높이에 턱이 생겼음)
        hang = hw > 0.5
        if hw > 0:
            down = Vector((0, 0, -1))
            # 얼굴 앞으로는 늘어지지 않게 옆으로 비킴 (b1: 앞머리가 얼굴을 커튼처럼 덮었음)
            if pl.y > 0.02 and abs(pl.x) < RAD_X * 0.8:
                down = (down + R * (0.8 if pl.x >= 0 else -0.8)).normalized()
            target = target.lerp(down, hw).normalized()   # b3: 옆으로 퍼지는 성분이 남아 A자로 벌어졌음
        d = (d * 0.45 + target * 0.55 + jitter * (0.15 * math.sin(t * 6.0 + jitter.x * 9))).normalized()
        if hw > 0:
            # 관성 없이 곧게 내림 (b2: 관성 때문에 종 모양으로 퍼졌음)
            d = d.lerp(target, hw).normalized()
        if STYLE == "bob":
            # 얼굴 앞(이마 중간 아래)으로 들어오면 옆으로 비킴 (b5: 이마에 가닥이 거미줄처럼 깔렸음)
            if pl.y > 0.025 and abs(pl.x) < RAD_X * 0.75 and pl.z < 0.055:
                sx = 1.0 if pl.x >= PART_X else -1.0
                d = (R * sx + F * -0.5 + U * -0.2).normalized()
        # 두피를 따라 눕힘 — 뿌리 근처 말고는 표면 접선 방향으로만 나아감 (1차 실행에서 날개처럼 뻗었음)
        q, n = bvh.find_nearest(p)[:2]
        if q is not None and t > 0.12 and not hang:
            d = (d - n * (d.dot(n) * 0.92)).normalized()
        p = p + d * step
        # 뿌리 쪽은 두피에 붙고 중간부터 들뜸(볼륨), 끝은 다시 조금 내려앉음
        if STYLE == "jack":
            # r20: 이마 위에서 들뜸을 주면 이마 법선(앞) 쪽으로 밀려 챙처럼 이마를 덮었음 → 정수리 쪽에 올라선 뒤부터 들뜸
            off = 0.0015 + lift * smooth(0.2, 0.6, t) * (1 - 0.25 * smooth(0.8, 1.0, t)) * (0.35 + 0.65 * smooth(-0.3, 0.6, n.z if q is not None else 1.0))
        else:
            off = 0.0015 + lift * smooth(0.05, 0.4, t) * (1 - 0.35 * smooth(0.7, 1.0, t))
        if hang:
            p = surface_push(p, off)   # 늘어진 부분은 안으로만 못 들어가게
        else:
            q, n = bvh.find_nearest(p)[:2]
            if q is not None:
                p = q + n * off   # 안쪽이든 바깥쪽이든 정해진 높이로 붙임
        pts.append(p.copy())
    if END_Z[0] is not None:
        pts = cut_below(pts, END_Z[0])
    return pts


END_Z = [None]   # 단발 끝선 높이(머리 중심 기준) — design_bob 이 가닥마다 정함


def cut_below(pts, end_z):
    """끝선 아래를 잘라내고 같은 점 개수로 다시 나눔 (b1: 길이 추정이 길어 어깨까지 내려왔음)"""
    keep = [pts[0]]
    for a, b in zip(pts, pts[1:]):
        za, zb = local(a).z, local(b).z
        if zb >= end_z:
            keep.append(b)
            continue
        if za > end_z:
            keep.append(a.lerp(b, (za - end_z) / max(za - zb, 1e-6)))
        break
    if len(keep) < 2:
        keep = [pts[0], pts[0] + (pts[1] - pts[0]) * 0.3]
    seg = [(b - a).length for a, b in zip(keep, keep[1:])]
    total = sum(seg) or 1e-6
    out = []
    for i in range(SEG):
        s = total * i / (SEG - 1)
        k = 0
        while k < len(seg) - 1 and s > seg[k]:
            s -= seg[k]
            k += 1
        out.append(keep[k].lerp(keep[k + 1], min(1.0, s / max(seg[k], 1e-9))))
    return out


# ---------------------------------------------------------------- 포니테일 (D-65, 2026-12-11 사용자 시안)
# 가운데 가르마 → 옆을 부풀려 귀 위로 넘김 → 뒤통수 중간 높이에서 묶음 → 굵은 웨이브 꼬리가 어깨뼈 사이까지 + 얼굴 옆 잔머리
BODY_BVH = None
if STYLE == "ponytail" and os.environ.get("FPG_HAIR_BODY"):
    # 몸 메시(같은 액터 좌표) — 꼬리가 목·등을 뚫지 않게 (비행복 두께만큼 띄움)
    _before = set(bpy.data.objects)
    bpy.ops.import_scene.fbx(filepath=os.environ["FPG_HAIR_BODY"])
    _new = [o for o in bpy.data.objects if o not in _before and o.type == "MESH"]
    _bo = max(_new, key=lambda o: len(o.data.vertices))
    _bme = bpy.data.meshes.new_from_object(_bo)
    _bme.transform(_bo.matrix_world)
    if max(v.co.z for v in _bme.vertices) - min(v.co.z for v in _bme.vertices) > 5:
        _bme.transform(Matrix.Scale(0.01, 4))
    _bb = bmesh.new()
    _bb.from_mesh(_bme)
    BODY_BVH = BVHTree.FromBMesh(_bb)
    for o in [o for o in bpy.data.objects if o not in _before]:
        bpy.data.objects.remove(o, do_unlink=True)
    log("몸 메시 충돌 사용")


def body_clear(p, off):
    """몸(어깨·등) 피부에서 off 만큼 밖으로."""
    if BODY_BVH is None:
        return p
    q, n, _, d = BODY_BVH.find_nearest(p, 0.3)
    if q is None:
        return p
    if (p - q).dot(n) < off:
        p = q + n * off
    return p


def resample(pts, n):
    seg = [(b - a).length for a, b in zip(pts, pts[1:])]
    tot = sum(seg) or 1e-6
    out, k, acc = [], 0, 0.0
    for i in range(n):
        s = tot * i / (n - 1)
        while k < len(seg) - 1 and acc + seg[k] < s:
            acc += seg[k]
            k += 1
        t = (s - acc) / max(seg[k], 1e-9)
        out.append(pts[k].lerp(pts[k + 1], min(1.0, max(0.0, t))))
    return out


def ponytail():
    PSEG = 56
    # 묶는 자리: 뒤통수 중간 높이 (머리 중심보다 3 cm 아래), 두피 바로 뒤
    tz = float(os.environ.get("FPG_PONY_TZ", "-0.03"))   # D-66 2차: v2 시안은 조금 높게 묶음 (-0.005)
    o = world(Vector((0, -0.4, tz)))
    hit_ = bvh.ray_cast(o, F, 1.0)
    back_y = local(hit_[0]).y if hit_[0] else -RAD_Y
    T = world(Vector((0, back_y - 0.012, tz)))
    TIE_R = 0.016 if V2HAIR else 0.013
    log(f"tie at local y {back_y:.3f}")
    # 꼬리 중심선: 묶은 자리에서 뒤·아래로 살짝 나왔다가 등을 따라 내려감 (어깨뼈 사이까지)
    TAIL_L = float(os.environ.get("FPG_PONY_LEN", "0.36"))
    cl = [T.copy()]
    d = (-F * 0.85 - U * 0.5).normalized()
    p = T.copy()
    for i in range(1, 60):
        s = TAIL_L * i / 59
        tgt = (-U * 1.0 - F * 0.12).normalized()
        d = d.lerp(tgt, 0.12).normalized()
        p = p + d * (TAIL_L / 59)
        p = body_clear(p, 0.045)   # 비행복·깃 두께 + 꼬리 반지름
        cl.append(p.copy())
    cl = resample(cl, 60)

    def tail_at(s):
        f = max(0.0, min(1.0, s / TAIL_L)) * 59
        i = min(58, int(f))
        a, b = cl[i], cl[i + 1]
        t = (b - a).normalized()
        return a.lerp(b, f - i), t

    def tail_frame(t):
        x = R - t * R.dot(t)
        x.normalize()
        y = t.cross(x).normalized()
        return x, y

    NCL = 90
    clumps = []
    for k in range(NCL):
        r = math.sqrt(rng.random())
        a = rng.random() * 2 * math.pi
        clumps.append((r * math.cos(a), r * math.sin(a), rng.random() * 6.28, 0.85 + 0.3 * rng.random()))

    def tail_radius(s):
        # 묶은 곳 1.3 cm → 7 cm 아래 3.2 cm 로 퍼졌다가 끝으로 갈수록 조금 모임
        return lerp(TIE_R, 0.043 if V2HAIR else 0.032, smooth(0.0, 0.07, s)) * (1 - 0.25 * smooth(0.18, TAIL_L, s))

    def tail_strand(ci, ox, oy, length):
        cx, cy, ph, per = clumps[ci]
        pts = []
        n = 34
        for i in range(n):
            s = length * i / (n - 1)
            c, t = tail_at(s)
            x, y = tail_frame(t)
            rr = tail_radius(s)
            # 다발 중심 + 다발 안 흩어짐, 웨이브(다발마다 위상), 끝으로 갈수록 다발이 또렷
            w = smooth(0.04, 0.12, s)
            # v2(D-66 2차): 다발 웨이브가 짧고 세면 땋은 머리처럼 마디져 보였음 → 길고 약한 웨이브, 다발을 느슨하게
            wl, wa = (0.17, 0.0045) if V2HAIR else (0.075, 0.008)
            wave = wa * w * math.sin(s / (wl * per) * 2 * math.pi + ph)
            wave2 = wa * 0.75 * w * math.cos(s / (wl * per) * 2 * math.pi + ph)
            tight = lerp(0.9, 0.62 if V2HAIR else 0.35, smooth(0.05, 0.25, s))   # 묶은 곳은 고르게, 아래는 다발로
            px = (cx * (1 - tight) + ox * tight) * rr + wave
            py = (cy * (1 - tight) + oy * tight) * rr + wave2
            q = c + x * px + y * py
            q = body_clear(q, 0.026)
            pts.append(q)
        return pts

    def scalp_path(p0, n0, l0):
        """뿌리 → 두피를 따라 묶은 자리까지."""
        pts = [p0.copy()]
        p = p0.copy()
        front = smooth(-0.02, 0.06, l0.y)
        sidek = smooth(0.03, 0.07, abs(l0.x))
        sgn = 1.0 if l0.x >= 0 else -1.0
        # 들뜸: 옆(관자놀이~귀 위)을 부풀리고 정수리는 매끈하게, 묶은 곳 가까이는 두피에 붙음
        puff = 0.006 + 0.028 * sidek * smooth(-0.09, 0.02, l0.z) * (1 - 0.5 * smooth(-0.02, -0.07, l0.y)) + 0.007 * front
        if V2HAIR:   # 윗머리 볼륨 — 정수리가 두피에 붙어 헬멧처럼 보였음 (D-66 2차). 가닥마다 들뜸을 조금씩 다르게
            puff += 0.011 * smooth(0.0, 0.08, l0.z) * smooth(-0.08, 0.02, l0.y) + rng.uniform(0.0, 0.004)
        d = n0.normalized()
        step = 0.004
        dist0 = (p0 - T).length
        for i in range(200):
            to = T - p
            if to.length < TIE_R * 0.9:
                break
            q, n = bvh.find_nearest(p)[:2]
            tdir = to.normalized()
            if q is not None:
                tdir = (tdir - n * tdir.dot(n)).normalized()
            # 가르마: 앞·정수리 뿌리는 처음에 자기 쪽 옆으로 비켜 감
            lp = local(p)
            if front > 0 and abs(lp.x) < 0.05 and lp.y > -0.02:
                tdir = (tdir + R * sgn * 0.05 * front * (1 - smooth(0.0, 0.03, abs(lp.x)))).normalized()
            w = smooth(0, 3, i)
            d = (d * (1 - w) + tdir * w).normalized() if i < 3 else (d * 0.5 + tdir * 0.5).normalized()
            p = p + d * step
            prog = 1 - min(1.0, (p - T).length / max(dist0, 1e-4))
            off = 0.0012 + puff * smooth(0.0, 0.25, prog) * (1 - smooth(0.6, 1.0, prog)) * 1.0
            q, n = bvh.find_nearest(p)[:2]
            if q is not None and (p - T).length > TIE_R * 1.5:
                p = q + n * off
            pts.append(p.copy())
        return pts

    strands = []
    log("포니테일 기르는 중")
    for k in range(N_STRANDS):
        p, n = sample_root()
        l = local(p)
        sp = scalp_path(p, n, l)
        # 묶은 자리 단면에서 뿌리 방향에 맞는 자리로 (위 뿌리는 위쪽, 왼쪽 뿌리는 왼쪽)
        ang = math.atan2(l.z + 0.5 * l.y, l.x)
        rr = math.sqrt(rng.random())
        ox, oy = rr * math.cos(ang + rng.uniform(-0.6, 0.6)), rr * math.sin(ang + rng.uniform(-0.6, 0.6))
        ci = min(range(NCL), key=lambda c: (clumps[c][0] - ox) ** 2 + (clumps[c][1] - oy) ** 2) \
            if rng.random() < 0.85 else rng.randrange(NCL)
        length = TAIL_L * (0.55 + 0.45 * math.sqrt(rng.random())) * clumps[ci][3]
        tp = tail_strand(ci, ox, oy, length)
        full = sp + tp
        strands.append(resample(full, PSEG))
        if k % 5000 == 0:
            log(f"  {k}/{N_STRANDS}")
    # 고무줄을 감싼 머리 한 줌
    for k in range(400):
        pts = []
        a0 = rng.random() * 6.28
        zoff = rng.uniform(-0.004, 0.004)
        for i in range(30):
            t = i / 29
            c, tt = tail_at(0.006 + 0.012 * t + zoff * 0.3)
            x, y = tail_frame(tt)
            a = a0 + t * 4 * math.pi
            pts.append(c + (x * math.cos(a) + y * math.sin(a)) * (TIE_R * 1.08))
        strands.append(resample(pts, PSEG))
    # 얼굴 옆 잔머리 (관자놀이·귀 앞에서 늘어진 몇 가닥)
    for k in range(int(os.environ.get("FPG_PONY_WISPS", "150" if V2HAIR else "60"))):
        side = 1 if k % 2 else -1
        az = side * rng.uniform(52, 72)
        el = hairline(az) + rng.uniform(0.5, 4)
        a, e = math.radians(az), math.radians(el)
        dirl = Vector((math.sin(a) * math.cos(e), math.cos(a) * math.cos(e), math.sin(e)))
        hit2 = bvh.ray_cast(world(dirl * 0.3), -(R * dirl.x + F * dirl.y + U * dirl.z), 1.0)
        if hit2[0] is None:
            continue
        p = hit2[0]
        n = hit2[1]
        L_ = rng.uniform(0.05, 0.13 if V2HAIR else 0.10)
        pts = [p.copy()]
        d = (n * 0.5 + R * side * 0.2 - U * 0.8 + F * 0.15).normalized()
        ph = rng.random() * 6.28
        for i in range(1, 24):
            t = i / 23
            d = (d + (-U * 1.0 + R * side * 0.15) * 0.15).normalized()
            p = p + d * (L_ / 23) + (R * side * 0.003 + F * 0.002) * math.sin(t * 9 + ph)
            q, nn = bvh.find_nearest(p)[:2]
            if q is not None and (p - q).dot(nn) < 0.003:
                p = q + nn * 0.003
            pts.append(p.copy())
        strands.append(resample(pts, PSEG))
    if V2HAIR:   # 정수리·가르마 둘레 잔머리 (위로 조금 뜨는 몇 가닥)
        for k in range(140):
            p, n = sample_root()
            l = local(p)
            if l.z < 0.02:
                continue
            sp = scalp_path(p, n, l)
            m = min(len(sp) - 1, int(len(sp) * rng.uniform(0.25, 0.6)))
            pts = sp[:m]
            if len(pts) < 4:
                continue
            lift = rng.uniform(0.006, 0.016)
            pts = [q + n * lift * math.sin(math.pi * i / (len(pts) - 1)) for i, q in enumerate(pts)]
            strands.append(resample(pts, PSEG))
    log(f"포니테일 strands {len(strands)}")
    return strands


if STYLE == "ponytail":
    STRANDS_PONY = ponytail()


if STYLE != "ponytail":
    log("가이드 기르는 중")
    guides = []
    for _ in range(N_GUIDE):
        p, n = sample_root()
        l = local(p)
        az, el = angles(l)
        flow, length, lift = design(l, az, el)
        j = Vector((rng.uniform(-1, 1), rng.uniform(-1, 1), rng.uniform(-1, 1))) * 0.6
        guides.append((p, grow(p, n, flow, length, lift, j)))
    gkd = __import__("mathutils").kdtree.KDTree(len(guides))
    for i, (p, _) in enumerate(guides):
        gkd.insert(p, i)
    gkd.balance()

    log("가닥 기르는 중")
    strands = []
    for k in range(N_STRANDS):
        p, n = sample_root()
        l = local(p)
        az, el = angles(l)
        flow, length, lift = design(l, az, el)
        j = Vector((rng.uniform(-1, 1), rng.uniform(-1, 1), rng.uniform(-1, 1))) * 0.35
        pts = grow(p, n, flow, length, lift, j)
        # 가까운 가이드 쪽으로 끝을 모음 (뭉침 — 머리 다발 느낌)
        gp, gi, gd = gkd.find(p)
        g = guides[gi][1]
        if gd < 0.02:
            clump = (0.6 + 0.25 * rng.random()) if STYLE == "jack" else (0.35 + 0.25 * rng.random())   # r20 잭: 끝을 다발로 뭉쳐 부드럽게
            for i in range(1, SEG):
                t = i / (SEG - 1)
                gpt = g[i] + (p - guides[gi][0])
                pts[i] = pts[i].lerp((gpt if STYLE == "jack" else g[i]) + (pts[i] - (gpt if STYLE == "jack" else g[i])) * 0.4, clump * t * t)   # r20 잭: 가이드 뿌리 차이만큼 옮긴 점으로 뭉침(먼 가이드로 끝이 끌려가 지저분했음)
                pts[i] = surface_push(pts[i], 0.0015)
        strands.append(pts)
        if k % 5000 == 0:
            log(f"  {k}/{N_STRANDS}")
else:
    strands = STRANDS_PONY

# ---------------------------------------------------------------- 커브 객체 (Curves)
cd = bpy.data.hair_curves.new("HALO_Hair")
cd.add_curves([len(st) for st in strands])
flat = [c for s in strands for v in s for c in v]
cd.attributes["position"].data.foreach_set("vector", flat)
# 기본(Catmull-Rom)으로 내보내면 언리얼 그룸 가져오기가 "knots 수 초과"로 가닥을 버림 → 꺾은선(POLY)으로
try:
    ct = cd.attributes.get("curve_type") or cd.attributes.new("curve_type", "INT8", "CURVE")
    ct.data.foreach_set("value", [1] * len(strands))   # 1 = POLY
except Exception as e:
    log(f"curve_type skip {e}")
try:
    rad = cd.attributes.new("radius", "FLOAT", "POINT")
    rv = []
    for s in strands:
        for i in range(len(s)):
            t = i / (len(s) - 1)
            rv.append(RADIUS * (1 - (0.88 if STYLE == "jack" else 0.6) * t))   # r20 잭: 끝을 가늘게 (뾰족한 술처럼 보였음)
    rad.data.foreach_set("value", rv)
except Exception as e:
    log(f"radius skip {e}")
hair = bpy.data.objects.new("HALO_Hair", cd)
bpy.context.scene.collection.objects.link(hair)
log(f"strands {len(strands)}")

# ---------------------------------------------------------------- 재질
hm = bpy.data.materials.new("HairMat")
hm.use_nodes = True
nt = hm.node_tree
for nd in list(nt.nodes):
    nt.nodes.remove(nd)
out = nt.nodes.new("ShaderNodeOutputMaterial")
try:
    hb = nt.nodes.new("ShaderNodeBsdfHairPrincipled")
    hb.parametrization = "MELANIN"
    hb.inputs["Melanin"].default_value = 0.85
    try:
        hb.inputs["Melanin Redness"].default_value = 0.3
    except Exception:
        pass
    hb.inputs["Roughness"].default_value = 0.32
    hb.inputs["Random Color"].default_value = 0.08
    nt.links.new(hb.outputs[0], out.inputs["Surface"])
except Exception as e:
    log(f"hair bsdf fallback {e}")
    pb = nt.nodes.new("ShaderNodeBsdfPrincipled")
    pb.inputs["Base Color"].default_value = (0.012, 0.009, 0.008, 1)
    pb.inputs["Roughness"].default_value = 0.35
    nt.links.new(pb.outputs[0], out.inputs["Surface"])
cd.materials.append(hm)

sm = bpy.data.materials.new("Skin")
sm.use_nodes = True
pb = sm.node_tree.nodes.get("Principled BSDF")
pb.inputs["Base Color"].default_value = (0.78, 0.62, 0.55, 1)
pb.inputs["Roughness"].default_value = 0.5
try:
    pb.inputs["Subsurface Weight"].default_value = 0.15
except Exception:
    pass
head.data.materials.clear()
head.data.materials.append(sm)
bpy.ops.object.shade_smooth() if False else None
for poly in head.data.polygons:
    poly.use_smooth = True

# ---------------------------------------------------------------- 저장·내보내기
bpy.ops.wm.save_as_mainfile(filepath=os.path.join(OUT, f"{HNAME}_hair.blend"))
for o in bpy.context.scene.objects:
    o.select_set(o is hair)
bpy.context.view_layer.objects.active = hair
try:
    bpy.ops.wm.alembic_export(filepath=os.path.join(OUT, f"{HNAME}_hair.abc"), selected=True,
                              start=1, end=1, export_hair=True, export_particles=False)
    log("abc ok")
except Exception as e:
    log(f"abc 실패 {e}")

# ---------------------------------------------------------------- 미리보기 렌더
if os.environ.get("FPG_HAIR_NORENDER") == "1":   # D-66 2차: 5.5만 가닥 Cycles 미리보기에서 블렌더가 죽고 멈춤 → 건너뜀
    log("done (미리보기 건너뜀)")
    import sys as _sys
    bpy.ops.wm.quit_blender()
    _sys.exit(0)
sc = bpy.context.scene
sc.render.engine = "CYCLES"
sc.cycles.samples = 48
sc.cycles.use_denoising = True
try:
    prefs = bpy.context.preferences.addons["cycles"].preferences
    for typ in ("OPTIX", "CUDA", "HIP"):
        try:
            prefs.compute_device_type = typ
            prefs.get_devices()
            if any(d.type == typ for d in prefs.devices):
                for d in prefs.devices:
                    d.use = d.type == typ
                sc.cycles.device = "GPU"
                log(f"GPU {typ}")
                break
        except Exception:
            continue
except Exception:
    pass
sc.render.resolution_x = 900
sc.render.resolution_y = 1100
sc.render.film_transparent = False
w = bpy.data.worlds.new("W")
w.use_nodes = True
w.node_tree.nodes["Background"].inputs[0].default_value = (0.55, 0.57, 0.6, 1)
w.node_tree.nodes["Background"].inputs[1].default_value = 0.6
sc.world = w


def add_light(name, loc, energy, size):
    ld = bpy.data.lights.new(name, "AREA")
    ld.energy = energy
    ld.size = size
    lo = bpy.data.objects.new(name, ld)
    sc.collection.objects.link(lo)
    lo.location = loc
    direction = C - lo.location
    lo.rotation_euler = direction.to_track_quat("-Z", "Y").to_euler()


add_light("Key", world(Vector((0.5, 0.9, 0.5))), 60, 0.6)
add_light("Fill", world(Vector((-0.8, 0.6, 0.1))), 25, 0.8)
add_light("Rim", world(Vector((0.0, -0.9, 0.6))), 50, 0.5)

cam_d = bpy.data.cameras.new("Cam")
cam_d.lens = 85
cam = bpy.data.objects.new("Cam", cam_d)
sc.collection.objects.link(cam)
sc.camera = cam
aim = world(Vector((0, 0.01, -0.01))) if STYLE != "ponytail" else world(Vector((0, -0.03, -0.12)))
views = {"front": (0, 5), "q34": (35, 8), "side": (90, 5), "side_l": (-90, 5), "back": (180, 10), "top": (20, 55)}
_only = os.environ.get("FPG_HAIR_VIEWS")   # 예: front,q34,side_l — 미리보기 시간 줄이기 (r20: top 렌더에서 멈춘 적 있음)
if _only:
    views = {k: v for k, v in views.items() if k in _only.split(",")}
for name, (az, el) in views.items():
    a, e = math.radians(az), math.radians(el)
    dist = 0.75 if STYLE != "ponytail" else 1.15
    l = Vector((math.sin(a) * math.cos(e), math.cos(a) * math.cos(e), math.sin(e))) * dist
    cam.location = aim + R * l.x + F * l.y + U * l.z
    cam.rotation_euler = (aim - cam.location).to_track_quat("-Z", "Y").to_euler()
    sc.render.filepath = os.path.join(OUT, f"{HNAME}_hair_{name}.png")
    bpy.ops.render.render(write_still=True)
    log(f"render {name}")
log("done")
