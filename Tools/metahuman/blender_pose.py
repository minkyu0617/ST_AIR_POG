"""
시나리오 인물 자세 만들기 (2026-12-11, D-65 2차) — A자세 → 자연스럽게 서기 + 헬멧을 옆구리에 끼고 손으로 받치기.
사용자: "이미지대로 똑같이" · 브리프: 팔은 몸 옆, 무게는 한쪽 다리, 잭은 오른팔·제인은 왼팔로 헬멧.

사용: blender -b -P Tools/metahuman/blender_pose.py -- <body.fbx> <out.json> <헬멧 팔 l|r> [render_prefix]
출력 JSON
  basis  : 뼈 이름 → pose_bone.matrix_basis (블렌더에서 같은 FBX 를 가져와 그대로 다시 걸 때 — blender_outfit.py)
  ue     : 뼈 이름 → [qx,qy,qz,qw, x,y,z]  언리얼 액터 공간의 '휴식 자세 대비 월드 회전 차이'와 자세 뒤 뼈 머리 위치(cm)
           (capture_pilots_mh.py 가 PoseableMesh 에 뼈마다 월드 변환으로 넣음)
  helmet : 머리 둘레로 만든 헬멧을 옮길 4x4 (블렌더 m, 정면 -Y)
좌표: 블렌더 (x, y, z) m = 언리얼 (x, -y, z) cm / 100. 회전은 y 반사로 켤레 (q → w, -x, y, -z).
방법: 팔·다리는 두 뼈 해석 IK (팔꿈치·무릎 경첩 평면 유지), 골반 이동·기울기, 허리 반대 기울기, 손가락 말기.
"""
import json
import math
import os
import sys

import bpy
from mathutils import Matrix, Quaternion, Vector

argv = sys.argv[sys.argv.index("--") + 1:]
BODY_FBX, OUT_JSON, HS = argv[0], argv[1], argv[2]
RENDER = argv[3] if len(argv) > 3 else ""
NAME = os.path.basename(BODY_FBX).split("_")[0]


def log(m):
    print(f"FPG POSE: {m}", flush=True)


bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.ops.import_scene.fbx(filepath=BODY_FBX)
ARM = bpy.data.objects["root"]
BODY = next(o for o in bpy.data.objects if o.type == "MESH" and o.name.endswith("LOD0"))
for o in list(bpy.data.objects):
    if o.type == "MESH" and o is not BODY:
        bpy.data.objects.remove(o, do_unlink=True)
P = ARM.pose.bones
AW = ARM.matrix_world
REST = {pb.name: (AW @ pb.matrix).copy() for pb in P}
LEFT = 1.0 if (AW @ P["hand_l"].head).x > 0 else -1.0
SGN = {"l": LEFT, "r": -LEFT}
FS = "l" if HS == "r" else "r"   # 빈 손


def upd():
    bpy.context.view_layer.update()


def W(n):
    return AW @ P[n].matrix


def head(n):
    return W(n).translation.copy()


def set_W(n, M):
    P[n].matrix = AW.inverted() @ M
    upd()


def rot_about(n, R3, pivot):
    R = Matrix.Translation(pivot) @ R3.to_4x4() @ Matrix.Translation(-pivot)
    set_W(n, R @ W(n))


def rot_axis(n, axis, deg, pivot=None):
    rot_about(n, Matrix.Rotation(math.radians(deg), 3, Vector(axis).normalized()), pivot if pivot is not None else head(n))


def frame(u, n):
    u = u.normalized()
    n = (n - u * n.dot(u)).normalized()
    return Matrix((u, n, u.cross(n))).transposed()


def two_bone(b1, b2, b3, target, pole, bend_min=8.0):
    """b1 머리(어깨·엉덩이) 고정, b3 머리(손목·발목)를 target 에. pole 쪽으로 b2(팔꿈치·무릎)가 나감.
    경첩: 휴식 자세의 굽힘 평면 법선을 그대로 데려가 팔꿈치가 반대로 꺾이지 않게."""
    S, E0, W0 = head(b1), head(b2), head(b3)
    a, b = (E0 - S).length, (W0 - E0).length
    d_vec = target - S
    d = min(d_vec.length, (a + b) * math.cos(math.radians(bend_min / 2)))
    u = d_vec.normalized()
    x = (a * a - b * b + d * d) / (2 * d)
    h = math.sqrt(max(a * a - x * x, 0.0))
    pp = (pole - u * pole.dot(u)).normalized()
    E = S + u * x + pp * h
    T = S + u * d
    n0 = (E0 - S).cross(W0 - E0).normalized()
    n1 = (E - S).cross(T - E).normalized()
    if n1.dot(n0) < 0 and False:
        n1 = -n1
    R1 = frame(E - S, n1) @ frame(E0 - S, n0).transposed()
    rot_about(b1, R1, S)
    E_now, W_now = head(b2), head(b3)
    q = (W_now - E_now).normalized().rotation_difference((T - E_now).normalized())
    rot_about(b2, q.to_matrix(), E_now)
    return head(b3)


def half_width(z, y=None, groups=("pelvis", "spine", "thigh")):
    """몸통·엉덩이의 그 높이 최대 |x| (팔·손 정점 제외)."""
    gi = {g.index for g in BODY.vertex_groups if any(g.name.lower().startswith(k) for k in groups)}
    ev = BODY.evaluated_get(bpy.context.evaluated_depsgraph_get())
    me = ev.to_mesh()
    mw = BODY.matrix_world
    best = 0.0
    for v, ve in zip(BODY.data.vertices, me.vertices):
        if not v.groups:
            continue
        g = max(v.groups, key=lambda e: e.weight)
        if g.group not in gi:
            continue
        p = mw @ ve.co
        if abs(p.z - z) < 0.025 and (y is None or abs(p.y - y) < 0.05):
            best = max(best, abs(p.x))
    ev.to_mesh_clear()
    return best


V3 = os.environ.get("FPG_POSE_V3") == "1"   # D-66 3차 잭: 시안 정면 — 다리 어깨너비, 빈 손은 허리띠 위
HEIGHT = head("head").z / 0.910   # 머리 뼈 높이로 키 추정 (몸 메시는 목 아래뿐)
K = HEIGHT / 1.85   # 잭 키 기준 비율 (헬멧 크기는 거의 같으므로 몸 치수에만)
WS = HS   # 무게 실은 다리 = 헬멧 쪽 (엉덩이가 그쪽으로 나와 헬멧을 받침)
RS = FS
sw, sr = SGN[WS], SGN[RS]
foot_rest = {s: head(f"foot_{s}") for s in ("l", "r")}
foot_rot = {s: W(f"foot_{s}").to_3x3().normalized() for s in ("l", "r")}
leg_len = {s: (head(f"calf_{s}") - head(f"thigh_{s}")).length + (head(f"foot_{s}") - head(f"calf_{s}")).length for s in ("l", "r")}

# ---------------------------------------------------------------- 골반: 무게 다리 쪽으로 밀고, 그쪽 엉덩이를 올림
pel = head("pelvis")
shift = Vector((sw * (0.008 if V3 else 0.032) * K, 0.0, 0.0))
set_W("pelvis", Matrix.Translation(shift) @ W("pelvis"))
rot_axis("pelvis", (0, 1, 0), -sw * 3.2, head("pelvis"))     # 블렌더 정면 -Y — y축 회전 부호로 무게 쪽 엉덩이를 위로
# 엉덩이 높이를 무게 다리가 거의 펴지게 맞춤
hw = head(f"thigh_{WS}")
need = math.sqrt(max((leg_len[WS] * 0.992) ** 2 - ((foot_rest[WS] - hw) * Vector((1, 1, 0))).length_squared, 0)) + foot_rest[WS].z
dz = need - hw.z
set_W("pelvis", Matrix.Translation(Vector((0, 0, dz))) @ W("pelvis"))
log(f"pelvis shift {tuple(round(c, 3) for c in shift)} dz {dz:.3f} side {WS}")
# 허리·가슴은 반대로 기울여 어깨가 수평에 가깝게, 머리는 바로
rot_axis("spine_02", (0, 1, 0), sw * 1.6)
rot_axis("spine_04", (0, 1, 0), sw * 1.8)
rot_axis("neck_01", (0, 1, 0), sw * 0.6)
rot_axis("head", (1, 0, 0), -4.0)   # 턱을 살짝 듦 (v4 r17: 측면에서 고개가 숙어 보여 -1.5 → -4)

# v4 r21: 쇄골 8° 내리기를 시험했으나 어깨 높이는 거의 그대로이고 얼굴 메시 어깨 자락이 비행복 앞으로 뚫고 나와 되돌림

# ---------------------------------------------------------------- 다리: 발은 바닥에 그대로, 쉬는 다리는 살짝 앞·바깥
back = Vector((0, 1, 0))
for s in ("l", "r"):
    tgt = foot_rest[s].copy()
    if V3:   # 시안: 두 발을 어깨너비로 벌려 곧게 섬 (발 중심 ±0.19 m)
        tgt += Vector((SGN[s] * 0.085 * K, -0.01 * K, 0.0))
    elif s == RS:
        tgt += Vector((sr * 0.035 * K, -0.07 * K, 0.0))
    knee_pole = Vector((sr * 0.15 if s == RS else SGN[s] * 0.05, -1.0, 0.0))
    two_bone(f"thigh_{s}", f"calf_{s}", f"foot_{s}", tgt, knee_pole, bend_min=4.0)
    # 발바닥 평평하게 — 휴식 때의 월드 회전으로 되돌리고, 쉬는 발은 바깥으로 조금
    Mf = W(f"foot_{s}")
    R = foot_rot[s]
    if s == RS:
        R = Matrix.Rotation(math.radians(sr * 9), 3, "Z") @ R
    sc = Mf.to_scale()
    set_W(f"foot_{s}", Matrix.LocRotScale(Mf.translation, R.to_quaternion(), sc))

# ---------------------------------------------------------------- 빈 팔: 몸 옆으로 내림, 팔꿈치 살짝
S = head(f"upperarm_{FS}")
ua = (head(f"lowerarm_{FS}") - S).length
fa = (head(f"hand_{FS}") - head(f"lowerarm_{FS}")).length
hip_w = half_width(head("pelvis").z - 0.08 * K)
wrist = Vector((SGN[FS] * max(abs(S.x) + 0.035 * K, hip_w + 0.055), S.y + 0.03 * K, S.z - (ua + fa) * 0.965))
if V3:   # 시안: 왼손을 배꼽 앞 허리띠 위에 얹음 (손가락이 허리띠에 걸침)
    zb = head("pelvis").z + 0.09 * K
    belly = half_width(zb, groups=("pelvis", "spine"))
    wrist = Vector((SGN[FS] * 0.11 * K, head("pelvis").y - 0.165 * K, zb + 0.02))
two_bone(f"upperarm_{FS}", f"lowerarm_{FS}", f"hand_{FS}", wrist,
         Vector((SGN[FS] * 1.0, 0.6, -0.1)) if V3 else Vector((SGN[FS] * 0.25, 1.0, 0.0)))
if V3:
    rot_axis(f"hand_{FS}", Vector((0, 0, 1)), SGN[FS] * 55)   # 손바닥이 배를 향하게
log(f"free arm {FS} wrist {tuple(round(c, 3) for c in head('hand_' + FS))} hip_w {hip_w:.3f}")

# ---------------------------------------------------------------- 헬멧 팔: 헬멧을 엉덩이 옆에 세우고 팔뚝으로 감싸 손은 앞(바이저 쪽)
HR = 0.135          # 헬멧 반폭(옆) — blender_outfit.tactical_helmet 은 머리 둘레 + 2.4 cm
HF = 0.150          # 헬멧 반길이(앞뒤)
zc = head("pelvis").z + 0.14 * K
waist_w = half_width(zc, y=-0.02)
C = Vector((SGN[HS] * (waist_w + HR + 0.012), -0.035 * K, zc))
S = head(f"upperarm_{HS}")
ua = (head(f"lowerarm_{HS}") - S).length
fa = (head(f"hand_{HS}") - head(f"lowerarm_{HS}")).length
wrist = C + Vector((SGN[HS] * (HR * 0.5), -(HF * 0.8), -0.03))
two_bone(f"upperarm_{HS}", f"lowerarm_{HS}", f"hand_{HS}", wrist, Vector((SGN[HS] * 0.75, 1.0, 0.25)))
E = head(f"lowerarm_{HS}")
# 손: 손가락이 헬멧 앞면을 안쪽으로 감싸게 — 팔뚝 축 둘레로 손바닥을 안쪽, 손목을 안쪽으로 꺾음
fdir = (head(f"hand_{HS}") - E).normalized()
rot_axis(f"hand_{HS}", Vector((0, 0, 1)), -SGN[HS] * 38)
log(f"helmet center {tuple(round(c, 3) for c in C)} waist_w {waist_w:.3f} elbow {tuple(round(c, 3) for c in E)} "
    f"wrist {tuple(round(c, 3) for c in head('hand_' + HS))}")

HIPS = os.environ.get("FPG_POSE_HIPS") == "1"   # D-66 3차 r13: 시안 후면 — 양손 허리, 헬멧 없음
if HIPS:
    zh = head("pelvis").z + 0.10 * K
    hw = half_width(zh, groups=("pelvis", "spine"))
    for s in ("l", "r"):
        wrist = Vector((SGN[s] * (hw + 0.025), head("pelvis").y + 0.015 * K, zh))
        two_bone(f"upperarm_{s}", f"lowerarm_{s}", f"hand_{s}", wrist, Vector((SGN[s] * 1.0, 0.45, 0.05)))
        rot_axis(f"hand_{s}", Vector((0, 0, 1)), -SGN[s] * 20)   # 손바닥이 허리 옆을 짚게
    C = Vector((0.0, 0.0, -5.0))   # 헬멧을 바닥 아래로 (후면 시안엔 헬멧 없음)
    log(f"hips pose: wrists at z {zh:.3f} hw {hw:.3f}")

# ---------------------------------------------------------------- 손가락
def curl(s, amounts, thumb):
    """손가락 마디마다 손바닥 쪽으로 굽힘. 손바닥 법선 = 엄지 쪽으로 향하게 고른 손등면 법선."""
    H = head(f"hand_{s}")
    I, Pk = head(f"index_01_{s}"), head(f"pinky_01_{s}")
    n = (I - H).cross(Pk - H).normalized()
    if n.dot(head(f"thumb_01_{s}") - (I + Pk) / 2) < 0:
        n = -n
    for f, amt in (("index", amounts), ("middle", amounts), ("ring", amounts), ("pinky", amounts), ("thumb", thumb)):
        for k, deg in enumerate(amt, 1):
            b = f"{f}_{k:02d}_{s}"
            if b not in P:
                continue
            nxt = f"{f}_{k + 1:02d}_{s}"
            if nxt in P:
                d = (head(nxt) - head(b)).normalized()
            else:
                d = (head(b) - head(f"{f}_{k - 1:02d}_{s}")).normalized()
            ax = d.cross(n).normalized()
            if (Matrix.Rotation(math.radians(deg), 3, ax) @ d).dot(n) < 0:
                ax = -ax
            rot_axis(b, ax, deg)


curl(FS, (22, 30, 18) if V3 else (14, 22, 14), (6, 8, 8))
curl(HS, (24, 30, 18) if HIPS else (38, 48, 30), (14, 16, 14))

# ---------------------------------------------------------------- 헬멧 변환 (머리 둘레 기준 헬멧 → C)
# tactical_helmet 은 머리 중심 hc=(0, 0.012, HEAD_TOP-0.135) 둘레로 만듦. 세운 채로 바이저가 앞·약간 바깥을 보게
HEAD_TOP = HEIGHT
hc = Vector((0.0, 0.012, HEAD_TOP - 0.135))
Rh = Matrix.Rotation(math.radians(SGN[HS] * 14), 4, "Z") @ Matrix.Rotation(math.radians(SGN[HS] * 8), 4, "Y")
HELMET = Matrix.Translation(C) @ Rh @ Matrix.Translation(-hc)

# ---------------------------------------------------------------- 내보내기
def ue_q(q):
    return [-q.x, q.y, -q.z, q.w]   # unreal.Quat(x, y, z, w) — y 반사 켤레


out = {"basis": {}, "ue": {}, "parent": {pb.name: (pb.parent.name if pb.parent else "root") for pb in P},
       "order": [pb.name for pb in P], "helmet": [list(r) for r in HELMET], "helmet_center": list(C), "hand": HS}
for pb in P:
    out["basis"][pb.name] = [list(r) for r in pb.matrix_basis]
    Mp = AW @ pb.matrix
    d = (Mp.to_3x3().normalized() @ REST[pb.name].to_3x3().normalized().inverted()).to_quaternion()
    t = Mp.translation
    out["ue"][pb.name] = ue_q(d) + [t.x * 100, -t.y * 100, t.z * 100]
    r0 = REST[pb.name].translation
    out.setdefault("ue_rest", {})[pb.name] = [r0.x * 100, -r0.y * 100, r0.z * 100]
with open(OUT_JSON, "w", encoding="utf-8") as f:
    json.dump(out, f)
log(f"wrote {OUT_JSON} bones={len(P)}")

# ---------------------------------------------------------------- 확인 렌더 (몸 + 헬멧 자리 공)
if RENDER:
    bpy.ops.mesh.primitive_uv_sphere_add(radius=1.0, location=C)
    sph = bpy.context.active_object
    sph.scale = (HR, HF, 0.13)
    sc = bpy.context.scene
    sc.render.engine = "BLENDER_WORKBENCH"
    sc.render.resolution_x, sc.render.resolution_y = 700, 1100
    cam = bpy.data.objects.new("cam", bpy.data.cameras.new("cam"))
    cam.data.lens = 70
    sc.collection.objects.link(cam)
    sc.camera = cam
    tgt = Vector((0, 0, HEIGHT * 0.53))
    for nm, yaw in (("front", 0), ("q34", 35), ("side", 90 * SGN[HS]), ("back", 180)):
        a = math.radians(yaw)
        cam.location = tgt + Vector((math.sin(a) * 5.6, -math.cos(a) * 5.6, 0.1))
        cam.rotation_euler = (tgt - cam.location).to_track_quat("-Z", "Y").to_euler()
        sc.render.filepath = f"{RENDER}_{nm}.png"
        bpy.ops.render.render(write_still=True)
    log("rendered")
