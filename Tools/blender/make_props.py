"""
FPG 지형 소품 생성기 (Blender 5.x, 2026-12-03, docs/14 D-25) — 나무·관목.

실행:  Tools/blender/make_buildings.ps1 이 건물과 함께 부릅니다 (blender -b -P 이 파일 -- <출력폴더>)
출력:  SourceArt/Props/SM_FPG_Tree_<이름>.fbx + _preview.png

재질 슬롯: 0 Foliage (잎 — 맵 색으로 칠하고 나무마다 톤 차이) · 1 Trunk (줄기)
비행 게임이라 수백 m 밖에서 보는 것이 기본 — 실루엣과 덩어리감 위주, 삼각형은 수백 개.
치수는 미터. 아트 값이라 코드에 둡니다.
"""
import math
import os
import random
import sys

import bmesh
import bpy
from mathutils import Matrix, Vector

FOLIAGE, TRUNK = 0, 1


def blob(bm, center, radius, squash, rnd, subdiv=2, jitter=0.18):
    """찌그러진 이코스피어 — 잎 덩어리 하나."""
    res = bmesh.ops.create_icosphere(bm, subdivisions=subdiv, radius=radius)
    verts = res["verts"]
    for v in verts:
        d = v.co.normalized()
        k = 1.0 + rnd.uniform(-jitter, jitter)
        v.co = Vector((v.co.x * k, v.co.y * k, v.co.z * k * squash)) + center
    faces = {f for v in verts for f in v.link_faces}
    for f in faces:
        f.material_index = FOLIAGE
    return faces


def trunk(bm, base, top, r0, r1, sides=6):
    """원뿔대 줄기 (뚜껑 없음 — 잎 속에 묻힙니다)."""
    axis = (top - base)
    h = axis.length
    rot = axis.normalized().to_track_quat("Z", "Y").to_matrix().to_4x4()
    res = bmesh.ops.create_cone(bm, cap_ends=False, segments=sides, radius1=r0, radius2=r1, depth=h,
                                matrix=Matrix.Translation(base + axis * 0.5) @ rot)
    for f in {f for v in res["verts"] for f in v.link_faces}:
        f.material_index = TRUNK


def broadleaf(rnd):
    """가로수·공원 활엽수 — 줄기 + 잎 덩어리 4~5개. 높이 약 12 m."""
    bm = bmesh.new()
    trunk(bm, Vector((0, 0, 0)), Vector((0, 0, 6.5)), 0.35, 0.22)
    for (x, y, z, r) in ((0, 0, 8.0, 3.6), (1.8, 0.6, 7.0, 2.6), (-1.6, -0.9, 7.2, 2.7), (0.4, -1.8, 9.2, 2.4), (-0.6, 1.6, 9.6, 2.2)):
        blob(bm, Vector((x, y, z)), r, 0.85, rnd)
    return bm


def conifer(rnd):
    """침엽수 (산림) — 층층이 좁아지는 원뿔 3단. 높이 약 16 m."""
    bm = bmesh.new()
    trunk(bm, Vector((0, 0, 0)), Vector((0, 0, 4)), 0.35, 0.25)
    for i, (z, r, h) in enumerate(((3.0, 3.4, 6.0), (6.5, 2.7, 5.5), (10.0, 1.8, 6.0))):
        res = bmesh.ops.create_cone(bm, cap_ends=True, segments=7, radius1=r, radius2=0.05, depth=h,
                                    matrix=Matrix.Translation(Vector((0, 0, z + h / 2))))
        for v in res["verts"]:
            if v.co.z < z + h * 0.6:
                v.co.x += rnd.uniform(-0.25, 0.25)
                v.co.y += rnd.uniform(-0.25, 0.25)
        for f in {f for v in res["verts"] for f in v.link_faces}:
            f.material_index = FOLIAGE
    return bm


def acacia(rnd):
    """아카시아 (사바나) — 갈라진 줄기 + 납작한 우산형 수관. 높이 약 9 m, 폭 12 m."""
    bm = bmesh.new()
    trunk(bm, Vector((0, 0, 0)), Vector((0, 0, 3.2)), 0.4, 0.3)
    for ang in (0.3, 2.4, 4.4):
        tip = Vector((math.cos(ang) * 2.8, math.sin(ang) * 2.8, 7.2))
        trunk(bm, Vector((0, 0, 3.0)), tip, 0.28, 0.14, sides=5)
    for (x, y, r) in ((0, 0, 4.2), (2.6, 1.0, 3.0), (-2.4, 1.4, 3.0), (0.6, -2.6, 3.0)):
        blob(bm, Vector((x, y, 8.0)), r, 0.28, rnd, jitter=0.1)
    return bm


def bush(rnd):
    """관목·덤불 — 낮은 덩어리 3개. 높이 약 2.5 m."""
    bm = bmesh.new()
    for (x, y, r) in ((0, 0, 1.6), (1.3, 0.4, 1.2), (-1.0, 0.8, 1.1)):
        blob(bm, Vector((x, y, r * 0.7)), r, 0.75, rnd, subdiv=1)
    return bm


VARIANTS = [("Broad", broadleaf), ("Conifer", conifer), ("Acacia", acacia), ("Bush", bush)]

_MATS = {}


def material(slot):
    if slot not in _MATS:
        m = bpy.data.materials.new(slot)
        m.diffuse_color = {"Foliage": (0.2, 0.36, 0.14, 1), "Trunk": (0.25, 0.18, 0.12, 1)}[slot]
        _MATS[slot] = m
    return _MATS[slot]


def to_object(name, bm):
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    uv = bm.loops.layers.uv.new("UVMap")
    for f in bm.faces:
        for l in f.loops:
            l[uv].uv = (l.vert.co.x * 0.2, l.vert.co.z * 0.2)
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me)
    bm.free()
    for p in me.polygons:
        p.use_smooth = True
    obj = bpy.data.objects.new(name, me)
    obj.data.materials.append(material("Foliage"))
    obj.data.materials.append(material("Trunk"))
    bpy.context.scene.collection.objects.link(obj)
    return obj


def preview(objs, path):
    x = 0.0
    for o in objs:
        o.location.x = x + o.dimensions.x / 2
        x += o.dimensions.x + 4
    scene = bpy.context.scene
    cam = bpy.data.objects.new("Cam", bpy.data.cameras.new("Cam"))
    scene.collection.objects.link(cam)
    cam.data.type = "ORTHO"
    cam.data.ortho_scale = x * 1.1
    cam.location = (x / 2, -x, x * 0.35)
    cam.rotation_euler = (math.radians(75), 0, 0)
    scene.camera = cam
    world = bpy.data.worlds.new("W")
    world.color = (0.55, 0.62, 0.72)
    scene.world = world
    scene.render.engine = "BLENDER_WORKBENCH"
    scene.display.shading.color_type = "MATERIAL"
    scene.display.shading.show_shadows = True
    scene.render.resolution_x, scene.render.resolution_y = 1600, 600
    scene.render.filepath = path
    bpy.ops.render.render(write_still=True)


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    out = argv[0] if argv else os.path.join(os.path.dirname(__file__), "..", "..", "SourceArt", "Props")
    os.makedirs(out, exist_ok=True)
    for o in list(bpy.data.objects):
        bpy.data.objects.remove(o, do_unlink=True)
    objs = []
    for name, fn in VARIANTS:
        rnd = random.Random(sum(map(ord, name)))
        o = to_object("SM_FPG_Tree_" + name, fn(rnd))
        bpy.ops.object.select_all(action="DESELECT")
        o.select_set(True)
        bpy.context.view_layer.objects.active = o
        bpy.ops.export_scene.fbx(filepath=os.path.join(out, o.name + ".fbx"), use_selection=True, apply_unit_scale=True,
                                 apply_scale_options="FBX_SCALE_UNITS", axis_forward="-Y", axis_up="Z",
                                 mesh_smooth_type="FACE", add_leaf_bones=False, bake_space_transform=True)
        print("FPG prop:", o.name, "tris", sum(len(p.vertices) - 2 for p in o.data.polygons),
              "size", tuple(round(v, 1) for v in o.dimensions))
        objs.append(o)
    preview(objs, os.path.join(out, "_preview.png"))
    print("FPG props: all done")


main()
