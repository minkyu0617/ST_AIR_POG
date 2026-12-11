"""
블렌더에서 만든 비행복·제복(SM_<이름>_<세트>_<부대>.fbx)을 언리얼 스태틱 메시로 들여오고 재질을 입힘 (2026-12-08, D-52).
사용: 에디터에서 py Tools/metahuman/import_outfit.py  (capture_outfit.ps1 이 촬영 전에 돌림)
  환경 변수 FPG_OUTFIT_LIST="LANCER_flight_HAWKS;LANCER_dress_HAWKS" (Saved/OutfitWork 의 파일 이름 줄기)
출력: /Game/FPG/Characters/Scenario/Outfits/SM_<줄기> + 재질 인스턴스 MI_Outfit_<키> (M_FPG_Surface 의 Color·Roughness·Metallic)
색·거칠기 값은 블렌더 스크립트가 함께 쓴 <줄기>_mats.json 그대로 — 언리얼 쪽에서 따로 정하지 않음.
"""
import json
import os

import unreal

DEST = "/Game/FPG/Characters/Scenario/Outfits"
BASE = "/Game/FPG/Materials/M_FPG_Surface"
CAMO_BASE = "/Game/FPG/Materials/M_FPG_Camo"   # 디지털 위장 (mats.json 에 "camo" 가 있는 키)
WORK = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir()), "OutfitWork")
AT = unreal.AssetToolsHelpers.get_asset_tools()
MEL = unreal.MaterialEditingLibrary


def log(m):
    unreal.log(f"FPG OUTFIT: {m}")


def material(key, spec):
    """MI_Outfit_<키> — 세트끼리 같은 키(gold, team …)는 같은 인스턴스를 씀. team 은 부대마다 색이 달라 부대 이름을 붙임."""
    name = f"MI_Outfit_{key}"
    path = f"{DEST}/Materials/{name}"
    mi = unreal.load_asset(path) if unreal.EditorAssetLibrary.does_asset_exist(path) else \
        AT.create_asset(name, f"{DEST}/Materials", unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    camo = spec.get("camo")
    MEL.set_material_instance_parent(mi, unreal.load_asset(CAMO_BASE if camo else BASE))
    c = spec["color"]
    MEL.set_material_instance_vector_parameter_value(mi, "Color", unreal.LinearColor(c[0], c[1], c[2], 1.0))
    if camo:
        for k, cc in enumerate(camo):
            MEL.set_material_instance_vector_parameter_value(mi, "Color" if k == 0 else f"Color{k + 1}",
                                                             unreal.LinearColor(cc[0], cc[1], cc[2], 1.0))
        MEL.set_material_instance_scalar_parameter_value(mi, "CellSize", float(spec.get("cell", 1.4)))
        MEL.set_material_instance_scalar_parameter_value(mi, "BlobSize", float(spec.get("blob", 9.0)))
    MEL.set_material_instance_scalar_parameter_value(mi, "Roughness", float(spec["roughness"]))
    MEL.set_material_instance_scalar_parameter_value(mi, "Metallic", float(spec["metallic"]))
    MEL.set_material_instance_scalar_parameter_value(mi, "Specular", 0.4)
    em = float(spec.get("emissive", 0.0))   # 빛나는 패치 (D-65 잭 왼가슴 엠블럼) — 색 × 세기
    MEL.set_material_instance_vector_parameter_value(mi, "Emissive", unreal.LinearColor(c[0] * em, c[1] * em, c[2] * em, 1.0))
    MEL.update_material_instance(mi)
    unreal.EditorAssetLibrary.save_loaded_asset(mi)
    return mi


def import_one(stem):
    team = stem.rsplit("_", 1)[-1]
    fbx = os.path.join(WORK, f"SM_{stem}.fbx")
    task = unreal.AssetImportTask()
    task.filename = fbx
    task.destination_path = DEST
    task.destination_name = f"SM_{stem}"
    task.automated = True
    task.replace_existing = True
    task.save = True
    ui = unreal.FbxImportUI()
    ui.import_mesh = True
    ui.import_as_skeletal = False
    ui.import_materials = False
    ui.import_textures = False
    ui.mesh_type_to_import = unreal.FBXImportType.FBXIT_STATIC_MESH
    sd = ui.static_mesh_import_data
    sd.combine_meshes = True
    sd.generate_lightmap_u_vs = False
    sd.auto_generate_collision = False
    task.options = ui
    AT.import_asset_tasks([task])
    path = f"{DEST}/SM_{stem}"
    sm = unreal.load_asset(path)
    if sm is None:
        log(f"import failed {fbx} → {task.imported_object_paths}")
        return
    with open(os.path.join(WORK, f"{stem}_mats.json"), encoding="utf-8") as f:
        mats = json.load(f)
    slots = sm.get_editor_property("static_materials")
    # static_materials 목록의 원소를 고쳐 다시 넣는 방식은 저장되지 않았음(2026-12-08 첫 촬영이 회색) → 슬롯 번호로 set_material
    for i, s in enumerate(slots):
        sn = str(s.material_slot_name)
        key = sn[2:] if sn.startswith("M_") else sn
        spec = mats.get(f"M_{key}")
        if spec is None:
            log(f"{stem}: slot {sn} 색 정보 없음")
            continue
        sm.set_material(i, material(f"{key}_{team}" if key.startswith("team") else key, spec))
    unreal.EditorAssetLibrary.save_loaded_asset(sm)
    b = sm.get_bounding_box()
    log(f"imported {path} slots={len(slots)} bounds min={b.min} max={b.max}")


for stem in [s.strip() for s in os.environ.get("FPG_OUTFIT_LIST", "LANCER_flight_HAWKS;LANCER_dress_HAWKS").split(";") if s.strip()]:
    import_one(stem)

if os.environ.get("FPG_MH_QUIT") == "1":
    unreal.SystemLibrary.quit_editor()
