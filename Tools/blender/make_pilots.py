"""
FPG 조종사 캐릭터 모델 생성기 (Blender 5.x, 2026-12-05).

조종사 8명(여 4 · 남 4)을 공용 몸체 + 파츠(헬멧·바이저·헤어·장비) 조합으로 절차 생성하고,
뼈대(스켈레톤)에 묶어 스켈레탈 메시 FBX 로 내보냅니다. 손으로 만든 캐릭터가 들어오면 이 파일은 버립니다.
설정 원본: 조종사 8인 시안 (콜사인 · 짝 기체 · 색) — docs/14 D-32

실행:  Tools/blender/make_pilots.ps1   (blender -b --factory-startup -P 이 파일 -- <출력폴더> [--glb] [--no-preview])
출력:  SourceArt/Pilots/SK_FPG_Pilot_<콜사인>.fbx  +  _preview.png (전신 라인업) + _preview_heads.png (얼굴)

좌표: 원점 = 두 발 사이 바닥, +Z 위, 캐릭터 정면 = -Y. 단위 미터 (FBX 는 cm 로 나감).
자세: A 포즈 (팔 아래로 약 40도) — 애니메이션 리타깃용 기본 자세.
뼈대: root · pelvis · spine · chest · neck · head · clavicle/upperarm/lowerarm/hand_l·r · thigh/calf/foot_l·r
      (_l = 캐릭터 왼쪽 = +X). 파츠마다 한 뼈에 100% 묶는 강체 스키닝 — 관절은 둥근 파츠로 가립니다.
재질 슬롯: Suit · SuitDark · Vest · Accent · Skin · Hair · Helmet · Stripe · Visor · Glove · Boot · Metal · Patch · Eye
           (재질 이름 = M_Pilot_<콜사인>_<슬롯>, 색은 FBX 기본색으로 들어갑니다)
"""
import math
import os
import sys

import bmesh
import bpy
from mathutils import Matrix, Vector

# ─────────────────────────── 조종사 데이터 ───────────────────────────
# 색은 시안 페이지와 같은 값. hair 스타일: bob · braids · bun · braid · curly · short · beard
PILOTS = [
    dict(cs="VEGA", f=True, skin="#f1cba8", hair="#1d1a1c", hs="bob", suit="#4a5a6e", vest="#2b3442", helm="#f4f6f9",
         stripe="#2f6fe0", pat="center", accent="#2f6fe0", visor="up", vc="#6fb3ff"),
    dict(cs="ANVIL", f=False, skin="#d6a27c", hair="#4a3022", hs="beard", suit="#5d6440", vest="#3d4230", helm="#cbb894",
         stripe="#e0782f", pat="band", accent="#e0782f", visor="down", vc="#2a3a2a"),
    dict(cs="KESTREL", f=True, skin="#7b4a2e", hair="#17110e", hs="braids", suit="#2e3138", vest="#1e2026", helm="#d8304a",
         stripe="#f4f6f9", pat="double", accent="#d8304a", visor="up", vc="#ffc04d"),
    dict(cs="MISTRAL", f=False, skin="#f3d2b8", hair="#c9a466", hs="short", must=True, suit="#e8edf2", vest="#b9c3cf",
         helm="#b9c3cf", stripe="#7fc4e8", pat="center", accent="#7fc4e8", visor="up", vc="#bfe6ff"),
    dict(cs="CIRCUIT", f=True, skin="#efc8a4", hair="#141216", hs="bun", suit="#1d2a2a", vest="#111618", helm="#1fae8a",
         stripe="#111618", pat="circuit", accent="#1fae8a", visor="up", vc="#7ae6c6"),
    dict(cs="BLAZE", f=False, skin="#b87a52", hair="#1f1510", hs="curly", suit="#1a1a20", vest="#2a2a32", helm="#ff5a36",
         stripe="#d23a9a", pat="flame", accent="#ff5a36", visor="down", vc="#ffb02e"),
    dict(cs="AURORA", f=True, skin="#f6dccb", hair="#e6cf9a", hs="braid", suit="#dfe7ec", vest="#aebfca", helm="#f4f7f9",
         stripe="#5ad1c9", pat="wave", accent="#5ad1c9", visor="up", vc="#a6f0ea"),
    dict(cs="RAVEN", f=False, skin="#e9bd9a", hair="#5a3b26", hs="short", mask=True, suit="#3a3d44", vest="#25272c",
         helm="#2b2e34", stripe="#c8283a", pat="diag", accent="#c8283a", visor="up", vc="#9aa7b8"),
]


def hex_rgba(h):
    h = h.lstrip("#")
    c = [int(h[i:i + 2], 16) / 255 for i in (0, 2, 4)]
    return tuple((x / 12.92) if x <= 0.04045 else ((x + 0.055) / 1.055) ** 2.4 for x in c) + (1.0,)


# ─────────────────────────── 재질 ───────────────────────────

def make_mat(name, color, rough=0.6, metal=0.0, coat=0.0):
    m = bpy.data.materials.get(name) or bpy.data.materials.new(name)
    m.use_nodes = True
    b = m.node_tree.nodes.get("Principled BSDF")
    b.inputs["Base Color"].default_value = hex_rgba(color)
    b.inputs["Roughness"].default_value = rough
    b.inputs["Metallic"].default_value = metal
    if coat and "Coat Weight" in b.inputs:
        b.inputs["Coat Weight"].default_value = coat
    m.diffuse_color = hex_rgba(color)
    return m


def pilot_mats(p):
    cs = p["cs"]
    spec = {
        "Suit": (p["suit"], 0.8, 0), "SuitDark": (shade(p["suit"], 0.7), 0.8, 0), "Vest": (p["vest"], 0.7, 0),
        "Accent": (p["accent"], 0.5, 0), "Skin": (p["skin"], 0.55, 0), "Hair": (p["hair"], 0.65, 0),
        "Helmet": (p["helm"], 0.3, 0.0), "Stripe": (p["stripe"], 0.3, 0.0), "Visor": (p["vc"], 0.08, 0.85),
        "Glove": ("#1c1d21", 0.7, 0), "Boot": ("#17181b", 0.45, 0), "Metal": ("#8a9099", 0.35, 0.9),
        "Patch": ("#eef2f6", 0.6, 0), "Eye": ("#141418", 0.2, 0),
        "Lip": (mix(p["skin"], "#b0504a", 0.45 if p["f"] else 0.25), 0.5, 0),
    }
    return {k: make_mat(f"M_Pilot_{cs}_{k}", c, r, mt, coat=0.6 if k in ("Helmet", "Stripe") else 0) for k, (c, r, mt) in spec.items()}


def mix(a, b, t):
    a, b = a.lstrip("#"), b.lstrip("#")
    return "#" + "".join(f"{int(int(a[i:i + 2], 16) * (1 - t) + int(b[i:i + 2], 16) * t):02x}" for i in (0, 2, 4))


def shade(h, k):
    h = h.lstrip("#")
    return "#" + "".join(f"{max(0, min(255, int(int(h[i:i + 2], 16) * k))):02x}" for i in (0, 2, 4))


# ─────────────────────────── 기본 도형 ───────────────────────────

class Part:
    """bmesh 하나 = 재질 하나 = (뼈 하나 또는 정점별 뼈 함수)."""

    def __init__(self, mat, bone):
        self.bm = bmesh.new()
        self.mat = mat
        self.bone = bone


PARTS = []


def part(mat, bone):
    p = Part(mat, bone)
    PARTS.append(p)
    return p


def ellipsoid(pt, c, r, segs=24, rings=14, keep=None, rot=None, thick=0.0):
    """타원체. keep(local_unit_vec, world_pos) 가 False 인 면은 지웁니다 (헬멧 개구부 등)."""
    tmp = bmesh.new()
    bmesh.ops.create_uvsphere(tmp, u_segments=segs, v_segments=rings, radius=1.0)
    M = Matrix.Translation(Vector(c)) @ (rot or Matrix.Identity(4)) @ Matrix.Diagonal((r[0], r[1], r[2], 1))
    if keep:
        dead = [f for f in tmp.faces if not keep(f.calc_center_median(), M @ f.calc_center_median())]
        bmesh.ops.delete(tmp, geom=dead, context="FACES")
    bmesh.ops.transform(tmp, matrix=M, verts=tmp.verts)
    if thick:
        bmesh.ops.solidify(tmp, geom=list(tmp.faces), thickness=thick)
    merge(pt, tmp)


def tube(pt, rings, segs=18, caps=True, side=None):
    """rings = [(pos, rx, ry)] 경로를 따라가는 타원 단면 관. rx 는 side 방향(기본: 경로와 수직인 수평축)."""
    tmp = bmesh.new()
    loops = []
    for i, (pos, rx, ry) in enumerate(rings):
        pos = Vector(pos)
        a = Vector(rings[max(0, i - 1)][0])
        b = Vector(rings[min(len(rings) - 1, i + 1)][0])
        t = (b - a).normalized()
        s = Vector(side) if side else t.cross(Vector((0, 1, 0)))
        if s.length < 1e-4:
            s = Vector((1, 0, 0))
        s = (s - t * s.dot(t)).normalized()
        u = t.cross(s).normalized()
        loop = [tmp.verts.new(pos + s * (rx * math.cos(2 * math.pi * k / segs)) + u * (ry * math.sin(2 * math.pi * k / segs)))
                for k in range(segs)]
        loops.append(loop)
    for l0, l1 in zip(loops, loops[1:]):
        for k in range(segs):
            tmp.faces.new((l0[k], l0[(k + 1) % segs], l1[(k + 1) % segs], l1[k]))
    if caps:
        for loop, rev in ((loops[0], True), (loops[-1], False)):
            c = tmp.verts.new(sum((v.co for v in loop), Vector()) / len(loop))
            for k in range(segs):
                f = (c, loop[(k + 1) % segs], loop[k]) if rev else (c, loop[k], loop[(k + 1) % segs])
                tmp.faces.new(f)
    bmesh.ops.recalc_face_normals(tmp, faces=tmp.faces)
    merge(pt, tmp)


def box(pt, c, s, rot=None):
    tmp = bmesh.new()
    bmesh.ops.create_cube(tmp, size=1.0)
    M = Matrix.Translation(Vector(c)) @ (rot or Matrix.Identity(4)) @ Matrix.Diagonal((s[0], s[1], s[2], 1))
    bmesh.ops.transform(tmp, matrix=M, verts=tmp.verts)
    bmesh.ops.bevel(tmp, geom=list(tmp.edges), offset=min(s) * 0.25, segments=2, affect="EDGES")
    merge(pt, tmp)


def cylinder(pt, c, r, depth, axis="X", segs=20):
    tmp = bmesh.new()
    bmesh.ops.create_cone(tmp, cap_ends=True, segments=segs, radius1=r, radius2=r, depth=depth)
    rot = {"X": Matrix.Rotation(math.pi / 2, 4, "Y"), "Y": Matrix.Rotation(math.pi / 2, 4, "X"), "Z": Matrix.Identity(4)}[axis]
    bmesh.ops.transform(tmp, matrix=Matrix.Translation(Vector(c)) @ rot, verts=tmp.verts)
    bmesh.ops.bevel(tmp, geom=[e for e in tmp.edges if not e.is_manifold or len(e.link_faces) == 2 and
                               abs(e.link_faces[0].normal.dot(e.link_faces[1].normal)) < 0.3], offset=r * 0.15, segments=2)
    merge(pt, tmp)


def merge(pt, tmp):
    me = bpy.data.meshes.new("_t")
    tmp.to_mesh(me)
    tmp.free()
    pt.bm.from_mesh(me)
    bpy.data.meshes.remove(me)


# ─────────────────────────── 몸체 ───────────────────────────

def body_bone(v):
    z = v.z
    if z < 1.03:
        return "pelvis"
    if z < 1.22:
        return "spine"
    if z < 1.47:
        return "chest"
    return "neck"


def build_pilot(p, M):
    """M = 재질 dict. 반환: 뼈 위치 dict."""
    PARTS.clear()
    fem = p["f"]
    k = 0.955 if fem else 1.0          # 키 배율 (여 약 1.70m, 남 약 1.78m)
    sh = 0.175 if fem else 0.198       # 어깨 반폭
    hip = 0.168 if fem else 0.16

    def P(x, y, z):
        return (x, y, z * k)

    H = Vector(P(0, 0.005, 1.675))      # 머리 중심
    hr = (0.092, 0.102, 0.118)          # 머리 반지름

    # 다리 (비행복 바지는 넉넉하게) · 부츠
    for sx, side in ((1, "l"), (-1, "r")):
        x = 0.1 * sx
        leg = part(M["Suit"], f"thigh_{side}")
        tube(leg, [(P(x, 0, 0.97), 0.088, 0.09), (P(x * 1.05, -0.005, 0.80), 0.086, 0.088), (P(x * 1.08, -0.01, 0.54), 0.068, 0.07)])
        ellipsoid(leg, P(x * 1.08, -0.012, 0.52), (0.07, 0.072, 0.07))
        pocket = part(M["SuitDark"], f"thigh_{side}")
        box(pocket, P(x * 1.1 + 0.07 * sx, -0.01, 0.76), (0.03, 0.11, 0.13))
        calf = part(M["Suit"], f"calf_{side}")
        tube(calf, [(P(x * 1.08, -0.012, 0.52), 0.066, 0.068), (P(x * 1.08, 0.0, 0.36), 0.064, 0.066), (P(x * 1.08, 0.0, 0.24), 0.055, 0.058)])
        boot = part(M["Boot"], f"foot_{side}")
        tube(boot, [(P(x * 1.08, 0.0, 0.27), 0.058, 0.06), (P(x * 1.08, 0.0, 0.10), 0.055, 0.06)])
        ellipsoid(boot, (x * 1.08, -0.045, 0.05), (0.058, 0.13, 0.055),
                  keep=lambda u, w: True)
        box(boot, (x * 1.08, -0.04, 0.012), (0.12, 0.27, 0.024))

    # 골반 · 몸통 (한 관을 높이별로 뼈에 나눔)
    torso = part(M["Suit"], body_bone)
    chest_ry = 0.132 if fem else 0.128
    waist = 0.138 if fem else 0.15
    tube(torso, [
        (P(0, 0.0, 0.90), hip * 0.8, 0.10), (P(0, 0.0, 0.96), hip, 0.12), (P(0, 0, 1.04), hip * 0.98, 0.118),
        (P(0, 0, 1.13), waist, 0.11), (P(0, -0.004, 1.24), waist + 0.012, 0.115), (P(0, -0.006, 1.33), sh - 0.02, chest_ry),
        (P(0, 0, 1.42), sh - 0.02, 0.118), (P(0, 0, 1.47), sh * 0.6, 0.09), (P(0, 0, 1.49), 0.07, 0.06),
    ], segs=28)
    # 벨트
    belt = part(M["SuitDark"], "pelvis")
    tube(belt, [(P(0, 0, 1.0), hip + 0.006, 0.124), (P(0, 0, 1.045), hip * 0.98 + 0.006, 0.122)], segs=28)
    buckle = part(M["Metal"], "pelvis")
    box(buckle, P(0, -0.128, 1.022), (0.05, 0.012, 0.036))

    # 조끼(하네스 · 구명조끼) — 가슴을 감싸는 껍데기
    vest = part(M["Vest"], body_bone)
    tube(vest, [
        (P(0, -0.002, 1.12), waist + 0.012, 0.118), (P(0, -0.005, 1.24), waist + 0.024, 0.126),
        (P(0, -0.007, 1.33), sh - 0.008, chest_ry + 0.012), (P(0, 0, 1.42), sh - 0.012, 0.128), (P(0, 0, 1.465), sh * 0.62, 0.1),
    ], segs=28)
    # 앞 V 스트랩 (악센트색) — 시안의 두 줄
    straps = part(M["Accent"], "chest")
    for sx in (1, -1):
        tube(straps, [(P(0.12 * sx, -0.116, 1.45), 0.014, 0.008), (P(0.105 * sx, -0.141, 1.36), 0.014, 0.008),
                      (P(0.09 * sx, -0.143, 1.26), 0.014, 0.008), (P(0.065 * sx, -0.134, 1.13), 0.014, 0.008)], segs=8)
    # 가슴 패치 · 이름표
    patch = part(M["Accent"], "chest")
    box(patch, P(-0.075, -0.142, 1.30), (0.055, 0.01, 0.036))
    tag = part(M["Patch"], "chest")
    box(tag, P(0.075, -0.142, 1.30), (0.06, 0.01, 0.022))
    # 깃 (목둘레)
    collar = part(M["SuitDark"], "neck")
    tube(collar, [(P(0, 0.0, 1.46), 0.082, 0.072), (P(0, 0.0, 1.505), 0.07, 0.064)], segs=24)

    # 어깨 · 팔 (A 포즈)
    bones = {}
    for sx, side in ((1, "l"), (-1, "r")):
        s0 = Vector(P(sh * sx, 0.0, 1.425))
        el = Vector(P((sh + 0.12) * sx, 0.01, 1.18))
        wr = Vector(P((sh + 0.21) * sx, -0.01, 0.96))
        bones[side] = (s0, el, wr)
        sp = part(M["Suit"], f"upperarm_{side}")
        ellipsoid(sp, s0 + Vector((-0.01 * sx, 0, -0.005)), (0.064, 0.066, 0.062))
        tube(sp, [(s0, 0.056, 0.058), ((s0 + el) / 2, 0.05, 0.052), (el, 0.044, 0.046)])
        flag = part(M["Accent"], f"upperarm_{side}")
        if sx > 0:
            mid = s0.lerp(el, 0.32)
            rot = Matrix.Rotation(math.atan2(el.x - s0.x, s0.z - el.z) * 1.0, 4, "Y")
            box(flag, mid + Vector((0.058, 0, 0)), (0.008, 0.05, 0.034), rot=rot)
        fa = part(M["Suit"], f"lowerarm_{side}")
        ellipsoid(fa, el, (0.046, 0.048, 0.046))
        tube(fa, [(el, 0.044, 0.046), (el.lerp(wr, 0.5), 0.042, 0.044), (wr, 0.036, 0.038)])
        gl = part(M["Glove"], f"hand_{side}")
        tube(gl, [(wr + (wr - el).normalized() * -0.02, 0.045, 0.046), (wr + (wr - el).normalized() * 0.03, 0.043, 0.044)], segs=16)
        hand_c = wr + (wr - el).normalized() * 0.085
        ellipsoid(gl, hand_c, (0.032, 0.05, 0.07), rot=Matrix.Rotation(-0.35 * sx, 4, "Y"))
        ellipsoid(gl, hand_c + Vector((-0.012 * sx, -0.032, 0.025)), (0.015, 0.018, 0.032), rot=Matrix.Rotation(0.3 * sx, 4, "Y"))

    # 목 · 머리
    neck = part(M["Skin"], "neck")
    tube(neck, [(P(0, 0.008, 1.47), 0.05, 0.05), (P(0, 0.008, 1.6), 0.048, 0.05)], segs=16)
    head = part(M["Skin"], "head")
    ellipsoid(head, H, hr, segs=32, rings=20)
    # 턱선 — 아래가 살짝 좁은 계란형
    ellipsoid(head, H + Vector((0, -0.012, -0.055)), (hr[0] * 0.78, hr[1] * 0.82, hr[2] * 0.62), segs=28, rings=16)

    def on_face(x, z, dy=0.0):
        u = (x / hr[0]) ** 2 + ((z - H.z) / hr[2]) ** 2
        return Vector((x, H.y - hr[1] * math.sqrt(max(0.0, 1 - u)) - dy, z))

    nose = part(M["Skin"], "head")
    ellipsoid(nose, on_face(0, H.z - 0.012, -0.004), (0.013, 0.016, 0.022))
    ears = part(M["Skin"], "head")  # 헬멧에 가려지지만 실루엣용
    eye = part(M["Eye"], "head")
    lips = part(M["Lip"], "head")
    ellipsoid(lips, on_face(0, H.z - 0.06, -0.001), (0.022, 0.008, 0.006))
    if p["visor"] == "up":
        for sx in (1, -1):
            ellipsoid(eye, on_face(0.036 * sx, H.z + 0.012, 0.001), (0.011, 0.006, 0.014 if p["hs"] != "braid" else 0.006))
            brow = part(M["Hair"], "head")
            bp = on_face(0.037 * sx, H.z + 0.04, -0.001)
            box(brow, bp, (0.03, 0.008, 0.007), rot=Matrix.Rotation(-0.12 * sx, 4, "Y"))
    del ears

    # 헤어 (헬멧 아래로 보이는 부분만)
    hair = part(M["Hair"], "head")
    hs = p["hs"]
    if hs == "bob":
        ellipsoid(hair, H + Vector((0, 0.018, -0.045)), (0.108, 0.104, 0.1),
                  keep=lambda u, w: u.y > -0.25 or u.z > 0.2)
    elif hs == "braids":
        for i, dx in enumerate((-0.03, 0.0, 0.03)):
            tube(hair, [(H + Vector((dx, 0.1, -0.06)), 0.02, 0.02), (H + Vector((dx * 1.3, 0.14, -0.16)), 0.017, 0.017),
                        (H + Vector((dx * 1.5, 0.15, -0.28)), 0.013, 0.013)], segs=10)
        part_neck = part(M["Hair"], "neck")
        del part_neck
    elif hs == "bun":
        ellipsoid(hair, H + Vector((0, 0.125, -0.085)), (0.05, 0.045, 0.045))
        tube(hair, [(H + Vector((0, 0.13, -0.085)), 0.058, 0.02), (H + Vector((0, 0.15, -0.085)), 0.05, 0.016)], segs=16,
             side=(1, 0, 0))
    elif hs == "braid":
        pts = [H + Vector((-0.07, 0.05, -0.08)), H + Vector((-0.1, 0.0, -0.17)), Vector((-0.13, -0.07, 1.42 * k)),
               Vector((-0.13, -0.12, 1.32 * k)), Vector((-0.115, -0.135, 1.22 * k))]
        n = 14
        for i in range(n):
            t = i / (n - 1) * (len(pts) - 1)
            a, b = pts[int(min(t, len(pts) - 2))], pts[int(min(t, len(pts) - 2)) + 1]
            c = a.lerp(b, t - int(min(t, len(pts) - 2)))
            r = 0.026 * (1 - 0.4 * i / n)
            ellipsoid(hair, c, (r, r, r * 1.2), segs=12, rings=8)
    elif hs == "curly":
        for sx in (1, -1):
            for j, (yy, zz) in enumerate(((0.0, -0.06), (0.03, -0.09), (0.06, -0.07), (0.09, -0.1), (0.05, -0.12))):
                ellipsoid(hair, H + Vector((0.098 * sx, yy, zz)), (0.022, 0.022, 0.022), segs=10, rings=7)
        for xx in (-0.06, -0.02, 0.02, 0.06):
            ellipsoid(hair, H + Vector((xx, 0.12, -0.1)), (0.026, 0.022, 0.024), segs=10, rings=7)
    elif hs in ("short", "beard"):
        for sx in (1, -1):
            box(hair, on_face(0.085 * sx, H.z - 0.025, -0.018), (0.012, 0.03, 0.045))
        ellipsoid(hair, H + Vector((0, 0.07, -0.085)), (0.085, 0.06, 0.045), keep=lambda u, w: u.y > -0.2)
    if hs == "beard":
        ellipsoid(hair, H + Vector((0, -0.006, -0.05)), (hr[0] * 0.93, hr[1] * 1.0, hr[2] * 0.72), segs=28, rings=16,
                  keep=lambda u, w: u.z < -0.15 and u.y < 0.35)
        ellipsoid(hair, on_face(0, H.z - 0.045, -0.006), (0.034, 0.012, 0.01))
    if p.get("must"):
        ellipsoid(hair, on_face(0, H.z - 0.045, -0.004), (0.026, 0.008, 0.006))

    # 헬멧 — 얼굴 개구부가 뚫린 셸 + 두께
    hc = H + Vector((0, 0.008, 0.02))
    hR = (0.122, 0.13, 0.138)
    brow_z = 0.33   # 개구부 위쪽 (단위구 z)

    def shell_keep(u, w):
        if u.z < -0.62:
            return False
        if u.y < -0.25 and u.z < brow_z:
            return False
        if u.y < 0.15 and u.z < -0.25 and abs(u.x) < 0.75:
            return False
        return True
    helm = part(M["Helmet"], "head")
    ellipsoid(helm, hc, hR, segs=40, rings=24, keep=shell_keep, thick=0.012)
    # 귀덮개
    for sx in (1, -1):
        ellipsoid(helm, hc + Vector((0.112 * sx, 0.0, -0.055)), (0.03, 0.05, 0.056), segs=24, rings=14)
        bolt = part(M["Metal"], "head")
        ellipsoid(bolt, hc + Vector((0.128 * sx, -0.035, 0.035)), (0.008, 0.014, 0.014), segs=12, rings=8)

    # 줄무늬 — 셸 바깥에 얇게
    pat = p["pat"]
    import random
    rnd = random.Random(7)

    def stripe_keep(u, w):
        if not shell_keep(u, w):
            return False
        x, y, z = u
        ang = math.atan2(x, y)
        if pat == "center":
            return abs(x) < 0.12 and z > -0.1
        if pat == "double":
            return 0.1 < abs(x) < 0.22 and z > -0.1
        if pat == "band":
            return -0.05 < z < 0.12 or (0.25 < z < 0.33 and math.sin(ang * 18) > 0)
        if pat == "diag":
            return abs(x - (z * 0.9 - 0.1)) < 0.16 and y > -0.5
        if pat == "wave":
            return abs(z - 0.05 - 0.18 * math.sin(ang * 2.0)) < 0.13
        if pat == "flame":
            return z < 0.05 + 0.22 * max(0.0, math.sin(ang * 5.0)) ** 2
        if pat == "circuit":
            return (abs(x - 0.25) < 0.05 and z > 0.1) or (abs(z - 0.45) < 0.05 and 0.25 > x > -0.35) or \
                   (abs(x + 0.35) < 0.05 and 0.45 > z > 0.0) or (abs(z - 0.75) < 0.04 and abs(x) < 0.3)
        return False
    st = part(M["Stripe"], "head")
    ellipsoid(st, hc, (hR[0] + 0.0025, hR[1] + 0.0025, hR[2] + 0.0025), segs=64, rings=36, keep=stripe_keep)
    del rnd

    # 바이저 — 내림(눈 가림) 또는 올림(헬멧 위)
    vis = part(M["Visor"], "head")
    vR = (hR[0] + 0.012, hR[1] + 0.016, hR[2] + 0.01)
    if p["visor"] == "down":
        ellipsoid(vis, hc + Vector((0, -0.004, 0)), vR, segs=48, rings=30,
                  keep=lambda u, w: u.y < -0.2 and -0.45 < u.z < brow_z + 0.12, thick=-0.004)
    else:
        vU = (hR[0] + 0.004, hR[1] + 0.004, hR[2] + 0.004)
        ellipsoid(vis, hc, vU, segs=48, rings=30, keep=lambda u, w: u.y < -0.12 and brow_z + 0.12 < u.z < 0.7, thick=-0.004)

    # 산소마스크 (RAVEN) — 오른뺨에 걸침 + 호스
    if p.get("mask"):
        mk = part(M["SuitDark"], "head")
        mc = H + Vector((-0.095, -0.075, -0.06))
        ellipsoid(mk, mc, (0.03, 0.036, 0.046), rot=Matrix.Rotation(0.5, 4, "Z"))
        hose = part(M["Metal"], "chest")
        tube(hose, [(mc + Vector((0, 0, -0.04)), 0.012, 0.012), (Vector((-0.1, -0.12, 1.5 * k)), 0.012, 0.012),
                    (Vector((-0.08, -0.15, 1.38 * k)), 0.012, 0.012)], segs=10)

    bones.update(dict(H=H, k=k, sh=sh))
    return bones


# ─────────────────────────── 뼈대 · 합치기 ───────────────────────────

def build_object(p, bones):
    k = bones["k"]
    objs = []
    for i, pt in enumerate(PARTS):
        if len(pt.bm.verts) == 0:
            continue
        me = bpy.data.meshes.new(f"_{p['cs']}_{i}")
        pt.bm.to_mesh(me)
        pt.bm.free()
        ob = bpy.data.objects.new(me.name, me)
        bpy.context.collection.objects.link(ob)
        me.materials.append(pt.mat)
        for poly in me.polygons:
            poly.use_smooth = True
        groups = {}
        for v in me.vertices:
            bn = pt.bone(v.co) if callable(pt.bone) else pt.bone
            if bn not in groups:
                groups[bn] = ob.vertex_groups.new(name=bn)
            groups[bn].add([v.index], 1.0, "REPLACE")
        objs.append(ob)
    bpy.ops.object.select_all(action="DESELECT")
    for ob in objs:
        ob.select_set(True)
    bpy.context.view_layer.objects.active = objs[0]
    bpy.ops.object.join()
    mesh_ob = bpy.context.view_layer.objects.active
    mesh_ob.name = f"SK_FPG_Pilot_{p['cs']}"
    mesh_ob.data.name = mesh_ob.name

    arm = bpy.data.armatures.new(f"SKEL_{p['cs']}")
    arm_ob = bpy.data.objects.new("Armature", arm)
    bpy.context.collection.objects.link(arm_ob)
    bpy.context.view_layer.objects.active = arm_ob
    bpy.ops.object.mode_set(mode="EDIT")
    H = bones["H"]

    def bone(name, head, tail, parent=None):
        b = arm.edit_bones.new(name)
        b.head, b.tail = Vector(head), Vector(tail)
        if parent:
            b.parent = arm.edit_bones[parent]
        return b
    z = lambda v: v * k
    bone("root", (0, 0, 0), (0, 0.15, 0))
    bone("pelvis", (0, 0, z(0.97)), (0, 0, z(1.06)), "root")
    bone("spine", (0, 0, z(1.06)), (0, 0, z(1.24)), "pelvis")
    bone("chest", (0, 0, z(1.24)), (0, 0, z(1.45)), "spine")
    bone("neck", (0, 0.008, z(1.47)), (0, 0.008, H.z - 0.07), "chest")
    bone("head", (0, 0.008, H.z - 0.07), (0, 0.008, H.z + 0.12), "neck")
    for side, sx in (("l", 1), ("r", -1)):
        s0, el, wr = bones[side]
        bone(f"clavicle_{side}", (0.03 * sx, -0.01, z(1.43)), s0, "chest")
        bone(f"upperarm_{side}", s0, el, f"clavicle_{side}")
        bone(f"lowerarm_{side}", el, wr, f"upperarm_{side}")
        bone(f"hand_{side}", wr, wr + (wr - el).normalized() * 0.15, f"lowerarm_{side}")
        x = 0.1 * sx
        bone(f"thigh_{side}", (x, 0, z(0.95)), (x * 1.08, -0.012, z(0.52)), "pelvis")
        bone(f"calf_{side}", (x * 1.08, -0.012, z(0.52)), (x * 1.08, 0, z(0.1)), f"thigh_{side}")
        bone(f"foot_{side}", (x * 1.08, 0, z(0.1)), (x * 1.08, -0.15, 0.02), f"calf_{side}")
    bpy.ops.object.mode_set(mode="OBJECT")
    mesh_ob.parent = arm_ob
    mod = mesh_ob.modifiers.new("Armature", "ARMATURE")
    mod.object = arm_ob
    return arm_ob, mesh_ob


def export_fbx(arm_ob, mesh_ob, path):
    bpy.ops.object.select_all(action="DESELECT")
    arm_ob.select_set(True)
    mesh_ob.select_set(True)
    bpy.context.view_layer.objects.active = arm_ob
    bpy.ops.export_scene.fbx(filepath=path, use_selection=True, apply_unit_scale=True, apply_scale_options="FBX_SCALE_UNITS",
                             axis_forward="-Y", axis_up="Z", object_types={"ARMATURE", "MESH"}, mesh_smooth_type="FACE",
                             add_leaf_bones=False, use_armature_deform_only=True, bake_anim=False, primary_bone_axis="Y",
                             secondary_bone_axis="X", armature_nodetype="NULL")


# ─────────────────────────── 미리보기 렌더 ───────────────────────────

def preview(rigs, out_full, out_heads):
    sc = bpy.context.scene
    sc.render.engine = "CYCLES"
    sc.cycles.device = "CPU"
    sc.cycles.samples = 48
    sc.cycles.use_denoising = True
    sc.view_settings.view_transform = "AgX"
    sc.view_settings.look = "AgX - Medium High Contrast"
    world = bpy.data.worlds.new("Sky")
    sc.world = world
    world.use_nodes = True
    nt = world.node_tree
    bg = nt.nodes["Background"]
    bg.inputs["Color"].default_value = hex_rgba("#a9c4dc")
    bg.inputs["Strength"].default_value = 0.9
    # 바닥 (그림자 받이)
    bpy.ops.mesh.primitive_plane_add(size=40, location=(0, 0, 0))
    fl = bpy.context.active_object
    fl.data.materials.append(make_mat("Floor", "#1b2b40", 0.55))
    sun = bpy.data.objects.new("Sun", bpy.data.lights.new("Sun", "SUN"))
    sun.data.energy = 3.2
    sun.data.angle = math.radians(6)
    sun.rotation_euler = (math.radians(52), 0, math.radians(-35))
    bpy.context.collection.objects.link(sun)
    rimL = bpy.data.objects.new("Rim", bpy.data.lights.new("Rim", "AREA"))
    rimL.data.energy = 600
    rimL.data.size = 6
    rimL.data.color = (0.75, 0.85, 1.0)
    rimL.location = (0, 6, 4)
    rimL.rotation_euler = (math.radians(-60), 0, 0)
    bpy.context.collection.objects.link(rimL)
    n = len(rigs)
    gap = 0.95
    for i, (a, m) in enumerate(rigs):
        a.location.x = (i - (n - 1) / 2) * gap
    cam = bpy.data.objects.new("Cam", bpy.data.cameras.new("Cam"))
    bpy.context.collection.objects.link(cam)
    sc.camera = cam
    # 전신 라인업
    cam.data.type = "ORTHO"
    cam.data.ortho_scale = n * gap + 0.3
    cam.location = (0, -12, 0.98)
    cam.rotation_euler = (math.radians(90), 0, 0)
    sc.render.resolution_x, sc.render.resolution_y = 2400, 820
    sc.render.filepath = out_full
    bpy.ops.render.render(write_still=True)
    # 얼굴 클로즈업 — 4명씩 두 장 (3/4 각도)
    sc.render.resolution_x, sc.render.resolution_y = 2400, 1000
    cam.data.type = "PERSP"
    cam.data.lens = 85
    fl.hide_render = True
    for half in (0, 1):
        for i, (a, m) in enumerate(rigs):
            show = i // 4 == half
            a.hide_render = m.hide_render = not show
            col = i % 4
            a.location = ((col - 1.5) * 0.5, 0, 0)
            a.rotation_euler = (0, 0, math.radians(-18))
        cam.location = (1.1, -4.6, 1.42)
        cam.rotation_euler = (math.radians(90), 0, math.radians(13))
        sc.render.filepath = out_heads.replace(".png", f"_{half + 1}.png")
        bpy.ops.render.render(write_still=True)


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    out = os.path.abspath(argv[0] if argv else "SourceArt/Pilots")
    os.makedirs(out, exist_ok=True)
    glb = "--glb" in argv
    bpy.ops.wm.read_factory_settings(use_empty=True)
    rigs = []
    for p in PILOTS:
        M = pilot_mats(p)
        bones = build_pilot(p, M)
        arm_ob, mesh_ob = build_object(p, bones)
        export_fbx(arm_ob, mesh_ob, os.path.join(out, mesh_ob.name + ".fbx"))
        arm_ob.name = f"ARM_{p['cs']}"   # 다음 조종사의 뼈대가 다시 "Armature" 이름을 쓰도록 (언리얼이 이 이름을 루트로 건너뜀)
        tris = sum(len(poly.vertices) - 2 for poly in mesh_ob.data.polygons)
        print("FPG pilot:", mesh_ob.name, "tris", tris, "height", round(mesh_ob.dimensions.z, 3))
        rigs.append((arm_ob, mesh_ob))
    if glb:
        bpy.ops.object.select_all(action="SELECT")
        bpy.ops.export_scene.gltf(filepath=os.path.join(out, "_pilots.glb"), export_format="GLB", use_selection=True,
                                  export_skins=False, export_animations=False, export_apply=True)
    if "--no-preview" not in argv:
        preview(rigs, os.path.join(out, "_preview.png"), os.path.join(out, "_preview_heads.png"))
    print("FPG pilots: all done")


main()
