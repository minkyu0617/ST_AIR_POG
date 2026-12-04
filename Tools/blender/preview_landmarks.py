"""
랜드마크 하나씩 자세히 보기 (사진과 비교용, 2026-12-04 D-26).

실행: blender -b --factory-startup -P Tools/blender/preview_landmarks.py -- <출력폴더> [이름,이름]
make_landmarks.py 의 형태 함수를 그대로 써서 모델마다 3/4 원근 렌더 _detail_<이름>.png 를 만듭니다 (FBX 는 안 씀).
"""
import math
import os
import sys

import bmesh
import bpy

sys.argv = [a for a in sys.argv]   # make_landmarks 가 main() 을 부르지 않게
_here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, _here)
os.environ["FPG_LANDMARKS_NO_MAIN"] = "1"
import make_landmarks as L  # noqa: E402


def render(o, path):
    scene = bpy.context.scene
    for other in scene.objects:
        other.hide_render = other is not o
    d = o.dimensions
    size = max(d.x, d.y, d.z)
    cx, cy = o.location.x, o.location.y
    cam = scene.camera
    dist = size * 1.9
    yaw = math.radians(-35)
    cam.location = (cx + dist * math.sin(yaw), cy - dist * math.cos(yaw), d.z * 0.45 + size * 0.35)
    look = (cx, cy, d.z * 0.45)
    dx, dy, dz = look[0] - cam.location[0], look[1] - cam.location[1], look[2] - cam.location[2]
    cam.rotation_euler = (math.atan2(math.hypot(dx, dy), -dz), 0, math.atan2(dy, dx) - math.pi / 2)
    cam.data.lens = 50
    cam.data.clip_end = dist * 6
    scene.render.filepath = path
    bpy.ops.render.render(write_still=True)


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    out = argv[0]
    only = argv[1].split(",") if len(argv) > 1 else None
    os.makedirs(out, exist_ok=True)
    for o in list(bpy.data.objects):
        bpy.data.objects.remove(o, do_unlink=True)
    scene = bpy.context.scene
    cam = bpy.data.objects.new("Cam", bpy.data.cameras.new("Cam"))
    scene.collection.objects.link(cam)
    scene.camera = cam
    sun = bpy.data.objects.new("Sun", bpy.data.lights.new("Sun", "SUN"))
    sun.rotation_euler = (math.radians(50), 0, math.radians(30))
    scene.collection.objects.link(sun)
    world = bpy.data.worlds.new("W")
    world.color = (0.55, 0.62, 0.72)
    scene.world = world
    scene.render.engine = "BLENDER_WORKBENCH"
    scene.display.shading.light = "STUDIO"
    scene.display.shading.color_type = "MATERIAL"
    scene.display.shading.show_shadows = True
    scene.display.shading.show_cavity = True
    scene.render.resolution_x, scene.render.resolution_y = 900, 900
    for name, fn in L.VARIANTS:
        if only and name not in only:
            continue
        bm = bmesh.new()
        fn(bm)
        o = L.to_object("SM_FPG_LM_" + name, bm)
        render(o, os.path.join(out, "_detail_" + name + ".png"))
        print("FPG detail:", name)


main()
