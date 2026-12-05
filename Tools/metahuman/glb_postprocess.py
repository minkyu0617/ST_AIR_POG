"""메타휴먼 GLB 후처리 (Blender 5.3, 배경 실행) — export_pilots_glb.ps1 이 부릅니다.

  blender -b --factory-startup -P glb_postprocess.py -- <raw.glb> <out.glb> <tex_dir> <melanin> <redness>

Unreal glTF Exporter 결과의 문제를 고칩니다.
- 머리카락·눈썹·수염 카드: 그룸 카드 재질은 흰색으로만 구워짐 → 카드 아틀라스(…_CardsAtlas_Attribute)의
  R 채널(가닥 커버리지)을 알파 마스크로, 색은 그룸 Melanin/Redness 에서 근사한 머리색으로 새 재질
- 눈 껍질(EyeShell)·눈물막(LacrimalFluid): 불투명 검정으로 나와 눈을 가림 → 삭제
- 스페큘러 텍스처(PNG, 큼): 웹 뷰어엔 불필요 → 연결 해제
"""
import json
import os
import re
import sys

import bpy
import numpy as np

argv = sys.argv[sys.argv.index("--") + 1:]
SRC, DST, TEX_DIR = (os.path.abspath(a) for a in argv[:3])
MEL, RED = float(argv[3]), float(argv[4])
CARD_TEX = 1024
DROP_MATS = ("EyeShell", "LacrimalFluid")
CARD_RE = re.compile(r"_Cards?Mesh_")
_cj = os.path.join(TEX_DIR, "cards.json")
ATLAS = json.load(open(_cj, encoding="utf-8")) if os.path.exists(_cj) else {}


def hair_rgb(mel, red):
    """그룸 Melanin(0 금발 ~ 1 흑발)·Redness 를 대략적인 머리색(선형 RGB)으로. 정확한 셰이더 재현 아님."""
    keys = [(0.0, (0.85, 0.75, 0.58)), (0.35, (0.52, 0.42, 0.28)), (0.7, (0.12, 0.065, 0.035)), (1.0, (0.018, 0.014, 0.012))]
    for (m0, c0), (m1, c1) in zip(keys, keys[1:]):
        if mel <= m1:
            t = (mel - m0) / (m1 - m0)
            c = [a + (b - a) * t for a, b in zip(c0, c1)]
            break
    else:
        c = list(keys[-1][1])
    c[0] *= 1 + red * 0.6
    c[2] *= 1 - red * 0.4
    return [min(1.0, x) for x in c]


def card_image(mesh_name, groom, rgb):
    # 메시 → 아틀라스 PNG 대응은 export_pilots_glb.py 가 cards.json 에 적어 둠
    src = ATLAS.get(mesh_name) or os.path.join(TEX_DIR, groom + "_CardsAtlas_Attribute.png")
    if not os.path.exists(src):
        print("PP: atlas 없음", src)
        return None
    im = bpy.data.images.load(src)
    im.scale(CARD_TEX, CARD_TEX)
    w, h = im.size
    px = np.empty(w * h * 4, np.float32)
    im.pixels.foreach_get(px)
    px = px.reshape(h, w, 4)
    cov = px[..., 0].copy()
    var = 0.8 + 0.4 * px[..., 1]  # 가닥마다 약간의 밝기 차
    out = np.empty_like(px)
    for i in range(3):
        out[..., i] = np.clip(rgb[i] * var, 0, 1)
    out[..., 3] = cov
    new = bpy.data.images.new(groom + "_Cards", w, h, alpha=True)
    new.colorspace_settings.name = "Linear Rec.709"
    new.pixels.foreach_set(out.ravel())
    new.file_format = "PNG"
    new.pack()
    bpy.data.images.remove(im)
    return new


def card_material(groom, img):
    facial = groom.startswith("Mustache")  # 카드 콧수염은 스트랜드보다 진해 보여 더 가늘게
    m = bpy.data.materials.new("M_" + groom + "_Cards")
    m.use_backface_culling = False
    nt = m.node_tree
    bsdf = nt.nodes["Principled BSDF"]
    tex = nt.nodes.new("ShaderNodeTexImage")
    tex.image = img
    gt = nt.nodes.new("ShaderNodeMath")
    gt.operation = "GREATER_THAN"
    gt.inputs[1].default_value = 0.6 if facial else (0.15 if groom.startswith("Beard") else 0.35)  # 턱수염 카드는 커버리지가 옅음
    nt.links.new(tex.outputs["Color"], bsdf.inputs["Base Color"])
    nt.links.new(tex.outputs["Alpha"], gt.inputs[0])
    nt.links.new(gt.outputs[0], bsdf.inputs["Alpha"])
    bsdf.inputs["Roughness"].default_value = 0.55
    return m


def solid_material(name, color):
    m = bpy.data.materials.new(name)
    b = m.node_tree.nodes["Principled BSDF"]
    b.inputs["Base Color"].default_value = (*color, 1)
    b.inputs["Roughness"].default_value = 0.6
    return m


bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.ops.import_scene.gltf(filepath=SRC)
rgb = hair_rgb(MEL, RED)
print("PP: hair rgb", [round(x, 3) for x in rgb])

for o in [o for o in bpy.context.scene.objects if o.type == "MESH"]:
    me = o.data
    if CARD_RE.search(me.name):
        groom = CARD_RE.split(me.name)[0]
        img = card_image(me.name, groom, rgb)
        mat = card_material(groom, img) if img else solid_material("M_" + groom + "_Cards", rgb)  # 아틀라스 없으면 단색
        if mat:
            me.materials.clear()
            me.materials.append(mat)
            for p in me.polygons:
                p.material_index = 0
            print("PP: cards", groom)
        continue
    if "_Helmet_" in me.name and me.name.startswith(("Mustache", "Beard")):  # 수염 덮개는 통짜 덩어리로 보여 삭제
        bpy.data.objects.remove(o)
        print("PP: removed", me.name)
        continue
    if "_Helmet_" in me.name:  # 두피 덮개: 머리색보다 약간 어두운 단색
        m = solid_material("M_" + me.name, [x * 0.85 for x in rgb])
        me.materials.clear()
        me.materials.append(m)
        for p in me.polygons:
            p.material_index = 0
        print("PP: helmet", me.name)
        continue
    # 눈 껍질·눈물막 면 삭제
    drop = [i for i, m in enumerate(me.materials) if m and any(k in m.name for k in DROP_MATS)]
    if drop:
        import bmesh
        bm = bmesh.new()
        bm.from_mesh(me)
        bmesh.ops.delete(bm, geom=[f for f in bm.faces if f.material_index in drop], context="FACES")
        bm.to_mesh(me)
        bm.free()
        print("PP: dropped", [me.materials[i].name for i in drop], "from", o.name)

# 스페큘러 텍스처 연결 해제
for m in bpy.data.materials:
    if not m.node_tree:
        continue
    for n in m.node_tree.nodes:
        if n.type == "BSDF_PRINCIPLED":
            for name in ("Specular IOR Level", "Specular Tint"):
                for l in list(n.inputs[name].links):
                    m.node_tree.links.remove(l)

bpy.ops.export_scene.gltf(
    filepath=DST, export_format="GLB", export_image_format="AUTO", export_jpeg_quality=85,
    export_animations=False, export_skins=False, export_morph=False, export_cameras=False, export_lights=False,
)
tris = sum(sum(len(p.vertices) - 2 for p in o.data.polygons) for o in bpy.context.scene.objects if o.type == "MESH")
print(f"PP: wrote {DST} {os.path.getsize(DST)} bytes, tris={tris}")
