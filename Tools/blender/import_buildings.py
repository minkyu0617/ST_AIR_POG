"""
SourceArt/Buildings/*.fbx 를 /Game/FPG/Meshes/Buildings 로 가져옵니다 (2026-12-03, docs/14 D-24).
언리얼 에디터 커맨드릿에서 실행: Tools/blender/make_buildings.ps1 이 부릅니다.

- 재질은 가져오지 않습니다 — AFPGMapBlockout 이 슬롯 번호(0 외벽 / 1 유리 / 2 금속)로 칠합니다.
- Nanite 를 켭니다 (창 하나하나가 실제 면이라 초고층은 4 만 삼각형).
"""
import os

import unreal

ROOT = os.path.normpath(os.path.join(os.path.dirname(__file__), "..", "..", "SourceArt"))
# 원본 폴더 → 에셋 폴더 (나무·관목은 D-25, 랜드마크는 D-26)
FOLDERS = [("Buildings", "/Game/FPG/Meshes/Buildings"), ("Props", "/Game/FPG/Meshes/Props"),
           ("Landmarks", "/Game/FPG/Meshes/Landmarks"),   # 랜드마크·다리 주탑·절벽 (D-26)
           ("Aircraft", "/Game/FPG/Meshes/Aircraft")]     # 전투기 10종 (make_aircraft.py)
EAL = unreal.EditorAssetLibrary


def main():
    for sub, dst in FOLDERS:
        src = os.path.join(ROOT, sub)
        if os.path.isdir(src):
            import_folder(src, dst)
    tex = os.path.join(ROOT, "Aircraft", "Textures")
    if os.path.isdir(tex):
        import_aircraft_textures(tex, "/Game/FPG/Textures/Aircraft")
    unreal.log("FPG import: all done")


def import_aircraft_textures(SRC, DST):
    """실사화 기체 텍스처 (D-37, Tools/blender/make_aircraft_real.py) — T_FPG_AC_<ID>_BaseColor·Roughness·Normal.
    Blender 노멀맵은 OpenGL(+Y) 이라 초록 채널을 뒤집습니다 (언리얼은 DirectX)."""
    files = sorted(f for f in os.listdir(SRC) if f.lower().endswith(".png") and f.startswith("T_FPG_AC_")
                   and f.rsplit("_", 1)[-1][:-4] in ("BaseColor", "Roughness", "Normal"))
    tasks = []
    for f in files:
        t = unreal.AssetImportTask()
        t.filename = os.path.join(SRC, f)
        t.destination_path = DST
        t.destination_name = os.path.splitext(f)[0]
        t.automated = True
        t.replace_existing = True
        t.save = False
        tasks.append(t)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)
    for f in files:
        name = os.path.splitext(f)[0]
        path = f"{DST}/{name}"
        tx = EAL.load_asset(path)
        if not isinstance(tx, unreal.Texture2D):
            unreal.log_error(f"FPG import: {path} 가 텍스처가 아닙니다 ({tx})")
            continue
        kind = name.rsplit("_", 1)[-1]
        if kind == "Normal":
            tx.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_NORMALMAP)
            tx.set_editor_property("srgb", False)
            tx.set_editor_property("flip_green_channel", True)
        elif kind == "Roughness":
            tx.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_GRAYSCALE)
            tx.set_editor_property("srgb", False)
        else:
            tx.set_editor_property("srgb", True)
        tx.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_VEHICLE)
        EAL.save_asset(path, only_if_is_dirty=False)
        unreal.log(f"FPG import: texture {name}")


def import_folder(SRC, DST):
    files = sorted(f for f in os.listdir(SRC) if f.lower().endswith(".fbx"))
    tasks = []
    for f in files:
        t = unreal.AssetImportTask()
        t.filename = os.path.join(SRC, f)
        t.destination_path = DST
        t.destination_name = os.path.splitext(f)[0]
        t.automated = True
        t.replace_existing = True
        t.save = False
        ui = unreal.FbxImportUI()
        ui.import_mesh = True
        ui.import_materials = False
        ui.import_textures = False
        ui.import_as_skeletal = False
        ui.static_mesh_import_data.combine_meshes = True
        ui.static_mesh_import_data.generate_lightmap_u_vs = False
        ui.static_mesh_import_data.auto_generate_collision = False
        t.options = ui
        tasks.append(t)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)

    for f in files:
        name = os.path.splitext(f)[0]
        path = f"{DST}/{name}"
        mesh = EAL.load_asset(path)
        if not isinstance(mesh, unreal.StaticMesh):
            unreal.log_error(f"FPG import: {path} 가 StaticMesh 가 아닙니다 ({mesh})")
            continue
        nanite = mesh.get_editor_property("nanite_settings")
        # 전투기는 수천 삼각형이고 캐노피 재질이 따로라 Nanite 를 쓰지 않습니다
        nanite.set_editor_property("enabled", not DST.endswith("Aircraft"))
        mesh.set_editor_property("nanite_settings", nanite)
        if DST.endswith("Buildings"):
            # 장애물 충돌(bObstacleCollision)용 단순 상자 충돌 — 나무는 충돌 없음
            try:
                sub = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem) or unreal.EditorStaticMeshLibrary
                sub.remove_collisions(mesh)
                sub.add_simple_collisions(mesh, unreal.ScriptCollisionShapeType.BOX)
            except Exception as e:
                unreal.log_warning(f"FPG import: {name} 충돌 추가 실패 ({e})")
        mats = mesh.get_editor_property("static_materials")
        unreal.log(f"FPG import: {name} slots={[str(m.material_slot_name) for m in mats]} bounds={mesh.get_bounds().box_extent} origin={mesh.get_bounds().origin}")
        EAL.save_asset(path, only_if_is_dirty=False)

    # Interchange 가 재질을 만들었다면 지웁니다 (슬롯 이름만 필요)
    for a in EAL.list_assets(DST, recursive=True):
        obj = EAL.load_asset(a)
        if isinstance(obj, (unreal.MaterialInterface, unreal.Texture)):
            EAL.delete_asset(a)


main()
