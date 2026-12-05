"""
SourceArt/Pilots/SK_FPG_Pilot_*.fbx 를 /Game/FPG/Meshes/Pilots 로 가져옵니다 (2026-12-05, docs/14 D-32).
언리얼 에디터 커맨드릿에서 실행: Tools/blender/make_pilots.ps1 이 부릅니다.

- 스켈레탈 메시. 뼈 구조가 8명 모두 같으므로 스켈레톤 하나(SKEL_FPG_Pilot)를 공유합니다 — 애니메이션 하나로 전원 재생.
- 재질은 FBX 기본색으로 가져옵니다 (M_Pilot_<콜사인>_<슬롯>). 손으로 만든 재질이 생기면 슬롯 이름으로 교체.
- 물리 에셋은 만들지 않습니다 (이젝션 래그돌이 필요해지면 그때).
"""
import os

import unreal

SRC = os.path.normpath(os.path.join(os.path.dirname(__file__), "..", "..", "SourceArt", "Pilots"))
DST = "/Game/FPG/Meshes/Pilots"
SKEL = f"{DST}/SKEL_FPG_Pilot"
FIRST = "SK_FPG_Pilot_ANVIL"   # 가장 큰 체형으로 스켈레톤 기준 자세를 만듦
EAL = unreal.EditorAssetLibrary


def task(fbx, skeleton):
    t = unreal.AssetImportTask()
    t.filename = os.path.join(SRC, fbx)
    t.destination_path = DST
    t.destination_name = os.path.splitext(fbx)[0]
    t.automated = True
    t.replace_existing = True
    t.save = True
    ui = unreal.FbxImportUI()
    ui.import_mesh = True
    ui.import_as_skeletal = True
    ui.mesh_type_to_import = unreal.FBXImportType.FBXIT_SKELETAL_MESH
    ui.import_materials = True
    ui.import_textures = False
    ui.import_animations = False
    ui.create_physics_asset = False
    if skeleton:
        ui.skeleton = skeleton
    ui.skeletal_mesh_import_data.import_morph_targets = False
    ui.skeletal_mesh_import_data.normal_import_method = unreal.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS
    t.options = ui
    return t


def main():
    files = sorted(f for f in os.listdir(SRC) if f.lower().endswith(".fbx"))
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    first = FIRST + ".fbx"
    skeleton = EAL.load_asset(SKEL) if EAL.does_asset_exist(SKEL) else None
    if skeleton is None and first in files:
        tools.import_asset_tasks([task(first, None)])
        made = EAL.load_asset(f"{DST}/{FIRST}")
        sk = made.get_editor_property("skeleton") if made else None
        if sk:
            old = sk.get_path_name().split(".")[0]
            if old != SKEL:
                EAL.rename_asset(old, SKEL)
            skeleton = EAL.load_asset(SKEL)
    tools.import_asset_tasks([task(f, skeleton) for f in files])
    for f in files:
        name = os.path.splitext(f)[0]
        mesh = EAL.load_asset(f"{DST}/{name}")
        if not isinstance(mesh, unreal.SkeletalMesh):
            unreal.log_error(f"FPG pilot import: {name} 가 SkeletalMesh 가 아닙니다 ({mesh})")
            continue
        mats = [str(m.material_slot_name) for m in mesh.get_editor_property("materials")]
        b = mesh.get_bounds()
        unreal.log(f"FPG pilot import: {name} skel={mesh.get_editor_property('skeleton').get_name()} "
                   f"slots={len(mats)} extent={b.box_extent}")
        EAL.save_asset(f"{DST}/{name}", only_if_is_dirty=False)
    unreal.log("FPG pilot import: all done")


main()
