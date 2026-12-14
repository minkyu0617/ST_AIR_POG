"""D-66 v4: face_v4_fit.py 결과(머리 꼭짓점)를 블렌더로 정면·3/4·측면 렌더해 언리얼 빌드 전에 확인.
blender -b -P face_v4_preview.py -- <probe_verts.json> <face_v4.bin> <out_prefix>  (원본과 변형본 나란히)"""
import bpy, sys, json, math, array
from mathutils import Vector
a = sys.argv[sys.argv.index("--") + 1:]
d = json.load(open(a[0]))
V0 = d["verts"][:24049]
T = [t for t in zip(*[iter(d["tris"])] * 3) if max(t) < 24049]
b = array.array("f"); b.frombytes(open(a[1], "rb").read())
V1 = [(b[i], b[i + 1], b[i + 2]) for i in range(0, 24049 * 3, 3)]
bpy.ops.wm.read_factory_settings(use_empty=True)
sc = bpy.context.scene
mat = bpy.data.materials.new("skin"); mat.use_nodes = True
mat.node_tree.nodes["Principled BSDF"].inputs["Base Color"].default_value = (0.75, 0.6, 0.52, 1)
for k, (V, dx) in enumerate(((V0, -30.0), (V1, 30.0))):
    me = bpy.data.meshes.new(f"h{k}"); me.from_pydata([(x + dx, y, z) for x, y, z in V], [], T); me.update()
    for p in me.polygons: p.use_smooth = True
    o = bpy.data.objects.new(f"h{k}", me); sc.collection.objects.link(o); o.data.materials.append(mat)
sc.render.engine = "BLENDER_EEVEE" if "BLENDER_EEVEE" in [e.identifier for e in bpy.types.RenderSettings.bl_rna.properties["engine"].enum_items] else "BLENDER_EEVEE_NEXT"
sc.render.resolution_x, sc.render.resolution_y = 1200, 700
w = bpy.data.worlds.new("w"); sc.world = w; w.use_nodes = True
w.node_tree.nodes["Background"].inputs[0].default_value = (0.5, 0.5, 0.52, 1)
sun = bpy.data.objects.new("s", bpy.data.lights.new("s", "SUN")); sc.collection.objects.link(sun); sun.data.energy = 4
cam = bpy.data.objects.new("c", bpy.data.cameras.new("c")); sc.collection.objects.link(cam); sc.camera = cam
cam.data.type = "ORTHO"; cam.data.ortho_scale = 100
for name, ang in (("front", 90), ("q34", 50), ("side", 0)):
    t = math.radians(ang); dvec = Vector((math.cos(t), math.sin(t), 0))
    for k, dx in ((0, -30.0), (1, 30.0)):
        pass
    cam.location = Vector((0, 0, 168)) + dvec * 300
    cam.rotation_euler = (-dvec).to_track_quat("-Z", "Y").to_euler()
    sun.rotation_euler = (-(dvec + Vector((0.4, 0.2, 0.7)))).to_track_quat("-Z", "Y").to_euler()
    if name != "front":   # 측면·3/4 는 두 머리가 겹치므로 따로
        for k, dx in ((0, -30.0), (1, 30.0)):
            for o in sc.objects:
                if o.name.startswith("h"): o.hide_render = (o.name != f"h{k}")
            obj = sc.objects[f"h{k}"]; cam.location = Vector((dx, 0, 168)) + dvec * 300; cam.data.ortho_scale = 45
            sc.render.resolution_x = 600; sc.render.filepath = f"{a[2]}_{name}_{k}.png"; bpy.ops.render.render(write_still=True)
        for o in sc.objects:
            if o.name.startswith("h"): o.hide_render = False
        cam.data.ortho_scale = 100; sc.render.resolution_x = 1200
    else:
        sc.render.filepath = f"{a[2]}_{name}.png"; bpy.ops.render.render(write_still=True)
print("FPG PREVIEW done")
