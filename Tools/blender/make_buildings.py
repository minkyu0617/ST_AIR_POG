"""
FPG 건물 모델 생성기 (Blender 5.x, 2026-12-03, docs/14 D-24).

코드 상자 조합 대신, 창이 실제로 움푹 들어가고 발코니·멀리언·옥상 구조물이 있는 건물 메시를
Blender 에서 절차적으로 만들어 FBX 로 내보냅니다. 손으로 만든 에셋이 들어오면 이 파일은 버립니다.

실행:  Tools/blender/make_buildings.ps1   (blender -b -P 이 파일 -- <출력폴더>)
출력:  SourceArt/Buildings/SM_FPG_Bldg_<이름>.fbx  +  _preview.png (확인용 렌더)

재질 슬롯 (언리얼에서 AFPGMapBlockout 이 슬롯 번호로 칠합니다):
  0 Facade  외벽 — 맵 색으로 칠함
  1 Glass   유리창 — 반사 유리 + 밤에 칸별로 켜지는 창 불빛
  2 Trim    멀리언·난간·옥상 설비·지붕 — 어두운 금속

치수는 미터. 아트 값이라 코드에 둡니다 (P5 는 밸런스 수치 대상).
"""
import math
import os
import random
import sys

import bmesh
import bpy
from mathutils import Vector

FACADE, GLASS, TRIM = 0, 1, 2


# ───────────────────────── 기본 도구 ─────────────────────────

class Builder:
    """bmesh 하나에 상자·벽면·창을 쌓습니다. 면마다 재질 슬롯 번호를 붙입니다."""

    def __init__(self):
        self.bm = bmesh.new()

    def quad(self, a, b, c, d, mat):
        vs = [self.bm.verts.new(p) for p in (a, b, c, d)]
        f = self.bm.faces.new(vs)
        f.material_index = mat
        return f

    def box(self, cx, cy, z0, w, d, h, mat, top=True, bottom=False):
        """축 정렬 상자. 옆면 4개 + (선택) 윗면·밑면."""
        x0, x1, y0, y1, z1 = cx - w / 2, cx + w / 2, cy - d / 2, cy + d / 2, z0 + h
        P = lambda x, y, z: Vector((x, y, z))
        faces = [
            self.quad(P(x0, y0, z0), P(x1, y0, z0), P(x1, y0, z1), P(x0, y0, z1), mat),   # -Y
            self.quad(P(x1, y0, z0), P(x1, y1, z0), P(x1, y1, z1), P(x1, y0, z1), mat),   # +X
            self.quad(P(x1, y1, z0), P(x0, y1, z0), P(x0, y1, z1), P(x1, y1, z1), mat),   # +Y
            self.quad(P(x0, y1, z0), P(x0, y0, z0), P(x0, y0, z1), P(x0, y1, z1), mat),   # -X
        ]
        if top:
            faces.append(self.quad(P(x0, y0, z1), P(x1, y0, z1), P(x1, y1, z1), P(x0, y1, z1), TRIM if mat == FACADE else mat))
        if bottom:
            faces.append(self.quad(P(x0, y1, z0), P(x1, y1, z0), P(x1, y0, z0), P(x0, y0, z0), mat))
        return faces

    def facade(self, origin, along, length, z0, floors, floor_h, bays, frame, recess, mat_wall=FACADE,
               skip_floor0=False, sill=0.0, mat_sill=None):
        """벽 한 면을 층×칸 격자로 만들고 각 칸에 움푹 들어간 창을 냅니다.
        origin: 벽 왼쪽 아래 (Vector), along: 벽 진행 방향 단위벡터. 바깥 법선 = along × Z.
        sill(m): 층마다 아래쪽 막힌 띠(스팬드럴) 높이 — 커튼월의 가로 줄무늬."""
        bay_w = length / bays
        up = Vector((0, 0, 1))
        cells = []
        for f in range(floors):
            for b in range(bays):
                p = origin + along * (b * bay_w) + Vector((0, 0, z0 + f * floor_h))
                s0 = sill if sill > 0 else 0.0
                if s0 > 0:
                    self.quad(p, p + along * bay_w, p + along * bay_w + up * s0, p + up * s0,
                              mat_wall if mat_sill is None else mat_sill)
                q = p + up * s0
                c = self.quad(q, q + along * bay_w, q + along * bay_w + up * (floor_h - s0), q + up * (floor_h - s0), mat_wall)
                if not (skip_floor0 and f == 0):
                    cells.append(c)
        # 창: 칸마다 안쪽으로 오목하게 — 테두리 frame(m), 깊이 recess(m)
        bmesh.ops.inset_individual(self.bm, faces=cells, thickness=frame, depth=-recess, use_even_offset=True)
        for c in cells:
            c.material_index = GLASS
        return cells

    def ring_facade(self, cx, cy, w, d, z0, floors, floor_h, bay_target, frame, recess, **kw):
        """상자 둘레 4 면 전부 facade. 칸 폭은 bay_target 에 가장 가깝게."""
        corners = [Vector((cx - w / 2, cy - d / 2, 0)), Vector((cx + w / 2, cy - d / 2, 0)),
                   Vector((cx + w / 2, cy + d / 2, 0)), Vector((cx - w / 2, cy + d / 2, 0))]
        for i in range(4):
            a, b = corners[i], corners[(i + 1) % 4]
            L = (b - a).length
            self.facade(a, (b - a).normalized(), L, z0, floors, floor_h, max(1, round(L / bay_target)), frame, recess, **kw)

    def cap(self, cx, cy, w, d, z, mat=TRIM):
        x0, x1, y0, y1 = cx - w / 2, cx + w / 2, cy - d / 2, cy + d / 2
        return self.quad(Vector((x0, y0, z)), Vector((x1, y0, z)), Vector((x1, y1, z)), Vector((x0, y1, z)), mat)

    def slab(self, cx, cy, w, d, z, t, mat=TRIM):
        """얇은 판 (층 슬래브·발코니 바닥·처마)."""
        self.box(cx, cy, z, w, d, t, mat, top=True, bottom=True)

    def to_object(self, name):
        bmesh.ops.remove_doubles(self.bm, verts=self.bm.verts, dist=0.001)
        bmesh.ops.recalc_face_normals(self.bm, faces=self.bm.faces)
        uv = self.bm.loops.layers.uv.new("UVMap")
        for f in self.bm.faces:   # 박스 투영 UV (1 m = 1 UV) — 재질은 주로 월드 좌표를 쓰지만 라이트맵·텍스처용
            n = f.normal
            ax = max(range(3), key=lambda i: abs(n[i]))
            for l in f.loops:
                co = l.vert.co
                l[uv].uv = (co.y, co.z) if ax == 0 else ((co.x, co.z) if ax == 1 else (co.x, co.y))
        me = bpy.data.meshes.new(name)
        self.bm.to_mesh(me)
        self.bm.free()
        obj = bpy.data.objects.new(name, me)
        for slot in ("Facade", "Glass", "Trim"):
            obj.data.materials.append(material(slot))
        bpy.context.scene.collection.objects.link(obj)
        return obj


_MATS = {}


def material(slot):
    """미리보기 렌더용 색만 가진 재질. 언리얼에서는 슬롯 이름만 의미가 있습니다."""
    if slot in _MATS:
        return _MATS[slot]
    m = bpy.data.materials.new(slot)
    m.diffuse_color = {"Facade": (0.62, 0.6, 0.56, 1), "Glass": (0.12, 0.2, 0.27, 1), "Trim": (0.18, 0.19, 0.2, 1)}[slot]
    m.metallic = 0.6 if slot != "Facade" else 0.0
    m.roughness = 0.2 if slot == "Glass" else 0.6
    _MATS[slot] = m
    return m


def rooftop(B, rnd, cx, cy, w, d, z):
    """옥상: 난간(파라펫) + 계단실·엘리베이터 코어 + 냉각탑·배관 상자."""
    t = 0.25
    B.box(cx, cy - d / 2 + t / 2, z, w, t, 1.1, FACADE)
    B.box(cx, cy + d / 2 - t / 2, z, w, t, 1.1, FACADE)
    B.box(cx - w / 2 + t / 2, cy, z, t, d, 1.1, FACADE)
    B.box(cx + w / 2 - t / 2, cy, z, t, d, 1.1, FACADE)
    core_w, core_d = min(w * 0.35, 9), min(d * 0.45, 7)
    B.box(cx + rnd.uniform(-0.15, 0.15) * w, cy, z, core_w, core_d, 3.8, FACADE)
    for _ in range(rnd.randint(2, 4)):
        uw, ud = rnd.uniform(1.6, 3.4), rnd.uniform(1.6, 3.0)
        ux = cx + rnd.uniform(-0.38, 0.38) * (w - uw)
        uy = cy + rnd.uniform(-0.38, 0.38) * (d - ud)
        B.box(ux, uy, z, uw, ud, rnd.uniform(1.2, 2.4), TRIM)


# ───────────────────────── 건물 유형 ─────────────────────────

def apartment(name, floors, length, rnd):
    """한국식 판상형 아파트 — 긴 직육면체, 전면 층마다 발코니(유리 난간), 측벽은 막힌 벽 + 세로 띠, 옥상 코어."""
    B = Builder()
    D, fh = 13.0, 2.9
    H = floors * fh
    # 앞(-Y): 발코니 층. 벽에 창, 바깥에 발코니 슬래브 + 유리 난간
    B.facade(Vector((-length / 2, -D / 2, 0)), Vector((1, 0, 0)), length, 0, floors, fh, round(length / 3.4), 0.45, 0.25, sill=0.9)
    for f in range(1, floors):
        z = f * fh
        B.slab(0, -D / 2 - 0.7, length, 1.4, z - 0.18, 0.18, FACADE)                   # 발코니 바닥
        B.box(0, -D / 2 - 1.38, z, length, 0.04, 1.05, GLASS, top=False)            # 유리 난간
    # 세대 경계 칸막이 (세로 리브) — 판상형 아파트 인상의 핵심
    units = max(2, round(length / 10.5))
    for u in range(units + 1):
        x = -length / 2 + u * length / units
        B.box(x, -D / 2 - 0.7, 0, 0.3, 1.4, H, FACADE)
    # 뒤(+Y): 복도식 창
    B.facade(Vector((length / 2, D / 2, 0)), Vector((-1, 0, 0)), length, 0, floors, fh, round(length / 2.6), 0.55, 0.18, sill=1.0)
    # 측벽: 막힌 벽 + 세로 띠 (동 번호 붙는 자리)
    for sx in (-1, 1):
        x = sx * length / 2
        B.quad(Vector((x, -D / 2 * sx, 0)), Vector((x, D / 2 * sx, 0)), Vector((x, D / 2 * sx, H)), Vector((x, -D / 2 * sx, H)), FACADE)
        B.box(x + sx * 0.15, 0, H * 0.55, 0.3, D * 0.35, H * 0.4, TRIM, top=False)
    B.cap(0, 0, length, D, H)
    # 1층 필로티 기둥 대신 기단 띠
    B.box(0, 0, 0, length + 0.4, D + 0.4, 1.0, TRIM)
    rooftop(B, rnd, 0, 0, length, D, H)
    # 옥상 지붕 장식 (아파트 특유의 경사 프레임)
    B.box(0, 0, H + 3.8, length * 0.3, D * 0.8, 0.6, FACADE)
    return B.to_object(name)


def office(name, floors, w, d, rnd, setbacks=1):
    """유리 커튼월 오피스 — 층 띠(스팬드럴) + 세로 멀리언 핀, 상부 셋백, 왕관."""
    B = Builder()
    fh = 3.9
    podium_f = 3
    # 기단부: 높은 로비 유리 + 석재 기둥
    PW, PD = w + 6, d + 6
    B.ring_facade(0, 0, PW, PD, 0, 1, podium_f * fh, 6.0, 0.6, 0.5)
    B.cap(0, 0, PW, PD, podium_f * fh)
    z = podium_f * fh
    remaining = floors - podium_f
    seg = [int(remaining * r) for r in ((0.62, 0.38) if setbacks == 1 else (0.5, 0.3, 0.2))]
    seg[-1] = remaining - sum(seg[:-1])
    cw, cd = w, d
    for i, n in enumerate(seg):
        B.ring_facade(0, 0, cw, cd, z, n, fh, 1.6, 0.05, 0.12, sill=1.1, mat_sill=TRIM if i % 2 else FACADE)
        # 세로 멀리언 핀 — 커튼월 질감
        for side in range(4):
            L = cw if side % 2 == 0 else cd
            fins = max(2, round(L / 3.2))
            for k in range(fins + 1):
                t = -L / 2 + k * L / fins
                if side % 2 == 0:
                    y = (-cd / 2 - 0.2) if side == 0 else (cd / 2 + 0.2)
                    B.box(t, y, z, 0.18, 0.4, n * fh, TRIM, top=False)
                else:
                    x = (cw / 2 + 0.2) if side == 1 else (-cw / 2 - 0.2)
                    B.box(x, t, z, 0.4, 0.18, n * fh, TRIM, top=False)
        z += n * fh
        B.cap(0, 0, cw, cd, z)
        if i < len(seg) - 1:
            B.slab(0, 0, cw + 0.6, cd + 0.6, z - 0.3, 0.6, FACADE)   # 셋백 처마
            cw, cd = cw * 0.78, cd * 0.78
    # 왕관: 조명 들어가는 프레임
    B.box(0, 0, z, cw * 0.9, cd * 0.9, 6.0, FACADE)
    B.cap(0, 0, cw * 0.9, cd * 0.9, z + 6.0)
    rooftop(B, rnd, 0, 0, cw * 0.9, cd * 0.9, z + 6.0)
    return B.to_object(name)


def tower(name, floors, size, rnd):
    """초고층 — 모서리를 깎은 팔각 평면, 4 층마다 기계층 띠, 첨탑."""
    B = Builder()
    fh = 4.0
    H = floors * fh
    s, c = size / 2, size * 0.16   # 반폭, 모서리 깎기
    pts = [Vector(p) for p in ((-s + c, -s, 0), (s - c, -s, 0), (s, -s + c, 0), (s, s - c, 0),
                               (s - c, s, 0), (-s + c, s, 0), (-s, s - c, 0), (-s, -s + c, 0))]
    taper_start = int(floors * 0.7)
    z = 0.0
    band = 0
    f = 0
    while f < floors:
        n = min(8, floors - f)
        k = 1.0 if f < taper_start else 1.0 - 0.25 * (f - taper_start) / max(1, floors - taper_start)
        ring = [Vector((p.x * k, p.y * k, 0)) for p in pts]
        for i in range(8):
            a, b = ring[i], ring[(i + 1) % 8]
            L = (b - a).length
            B.facade(a, (b - a).normalized(), L, z, n, fh, max(1, round(L / 1.5)), 0.06, 0.14, sill=0.9, mat_sill=TRIM)
        z += n * fh
        f += n
        # 기계층 띠 (8 층마다) — 실루엣에 리듬
        verts = [B.bm.verts.new(Vector((p.x * 1.03, p.y * 1.03, z))) for p in ring]
        top = [B.bm.verts.new(Vector((p.x * 1.03, p.y * 1.03, z + 1.2))) for p in ring]
        for i in range(8):
            q = B.bm.faces.new((verts[i], verts[(i + 1) % 8], top[(i + 1) % 8], top[i]))
            q.material_index = TRIM
        band += 1
    capf = B.bm.faces.new([B.bm.verts.new(Vector((p.x * k, p.y * k, z + 1.2))) for p in pts])
    capf.material_index = TRIM
    # 왕관 + 첨탑
    B.box(0, 0, z + 1.2, size * 0.42 * k, size * 0.42 * k, 10.0, FACADE)
    B.box(0, 0, z + 11.2, size * 0.2, size * 0.2, 6.0, TRIM)
    B.box(0, 0, z + 17.2, 1.2, 1.2, H * 0.12, TRIM)
    return B.to_object(name)


def shophouse(name, floors, w, d, rnd):
    """저층 상가 — 1층 통유리 상점, 간판 띠, 위층 창, 옥상 설비."""
    B = Builder()
    fh0, fh = 4.5, 3.3
    B.ring_facade(0, 0, w, d, 0, 1, fh0, 4.0, 0.25, 0.35)
    B.slab(0, 0, w + 1.6, d + 1.6, fh0 - 0.1, 0.35, TRIM)                       # 차양
    B.box(0, -d / 2 - 0.35, fh0 + 0.25, w * 0.86, 0.3, 1.3, GLASS, top=False)  # 간판 띠 (밤에 빛남)
    B.ring_facade(0, 0, w, d, fh0, floors - 1, fh, 2.8, 0.45, 0.2, sill=0.9)
    H = fh0 + (floors - 1) * fh
    B.cap(0, 0, w, d, H)
    rooftop(B, rnd, 0, 0, w, d, H)
    return B.to_object(name)


# ───────────────────────── 실행 ─────────────────────────

VARIANTS = [
    # 이름, 생성 함수, 인자  — 높이 등급은 언리얼 쪽에서 바운드로 읽습니다
    ("Shop_A", shophouse, dict(floors=4, w=18, d=14)),
    ("Shop_B", shophouse, dict(floors=6, w=24, d=18)),
    ("Apt_A", apartment, dict(floors=15, length=52)),
    ("Apt_B", apartment, dict(floors=25, length=64)),
    ("Office_A", office, dict(floors=18, w=30, d=26, setbacks=1)),
    ("Office_B", office, dict(floors=32, w=36, d=32, setbacks=2)),
    ("Tower_A", tower, dict(floors=56, size=42)),
    ("Tower_B", tower, dict(floors=88, size=50)),
]


def clear():
    for o in list(bpy.data.objects):
        bpy.data.objects.remove(o, do_unlink=True)
    for m in list(bpy.data.meshes):
        bpy.data.meshes.remove(m)


def preview(objs, path):
    """모든 건물을 한 줄로 세워 사선 렌더 — 확인용."""
    x = 0.0
    for o in objs:
        dims = o.dimensions
        o.location.x = x + dims.x / 2
        x += dims.x + 18
    scene = bpy.context.scene
    cam = bpy.data.objects.new("Cam", bpy.data.cameras.new("Cam"))
    scene.collection.objects.link(cam)
    cam.data.type = "ORTHO"
    span = x
    tallest = max(o.dimensions.z for o in objs)
    cam.data.ortho_scale = max(span, tallest * 2.4) * 1.04
    cam.location = (span * 0.5 - span * 0.25, -span * 0.9, tallest * 0.5 + span * 0.3)
    cam.rotation_euler = (math.radians(72), 0, math.radians(-16))
    scene.camera = cam
    sun = bpy.data.objects.new("Sun", bpy.data.lights.new("Sun", "SUN"))
    sun.data.energy = 4.0
    sun.rotation_euler = (math.radians(50), math.radians(10), math.radians(35))
    scene.collection.objects.link(sun)
    ground = bpy.data.meshes.new("G")
    bm = bmesh.new()
    bmesh.ops.create_grid(bm, x_segments=1, y_segments=1, size=span)
    bm.to_mesh(ground)
    bm.free()
    g = bpy.data.objects.new("Ground", ground)
    g.location = (span / 2, 0, 0)
    scene.collection.objects.link(g)
    world = bpy.data.worlds.new("W")
    world.color = (0.55, 0.62, 0.72)
    scene.world = world
    scene.render.engine = "BLENDER_WORKBENCH"
    scene.display.shading.light = "STUDIO"
    scene.display.shading.color_type = "MATERIAL"
    scene.display.shading.show_shadows = True
    scene.display.shading.show_cavity = True
    scene.display.shading.cavity_type = "BOTH"
    scene.render.resolution_x, scene.render.resolution_y = 1920, 820
    scene.render.filepath = path
    bpy.ops.render.render(write_still=True)


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    out = argv[0] if argv else os.path.join(os.path.dirname(__file__), "..", "..", "SourceArt", "Buildings")
    os.makedirs(out, exist_ok=True)
    clear()
    objs = []
    for name, fn, args in VARIANTS:
        rnd = random.Random(sum(map(ord, name)))
        o = fn("SM_FPG_Bldg_" + name, rnd=rnd, **args)
        bpy.ops.object.select_all(action="DESELECT")
        o.select_set(True)
        bpy.context.view_layer.objects.active = o
        path = os.path.join(out, o.name + ".fbx")
        bpy.ops.export_scene.fbx(filepath=path, use_selection=True, apply_unit_scale=True, apply_scale_options="FBX_SCALE_UNITS",
                                 axis_forward="-Y", axis_up="Z", mesh_smooth_type="FACE", add_leaf_bones=False,
                                 bake_space_transform=True)
        print("FPG building:", o.name, "tris", sum(len(p.vertices) - 2 for p in o.data.polygons),
              "size", tuple(round(v, 1) for v in o.dimensions))
        objs.append(o)
    preview(objs, os.path.join(out, "_preview.png"))
    print("FPG buildings: all done")


main()
