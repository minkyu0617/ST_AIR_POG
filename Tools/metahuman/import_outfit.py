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


FABRIC_BASE = "/Game/FPG/Materials/M_FPG_Fabric"   # 면 직물 (D-66 2차) — 능직 결 노멀·솔기 박음질·주름 그늘, 텍스처·UV 없이
FABRIC_VER = 4

NORMAL_HLSL = r"""
float3 n = normalize(N);
float3 w = pow(abs(n), 4.0); w /= (w.x + w.y + w.z);
float3 pert = 0;
float2 dir = normalize(float2(1.0, 1.7));
for (int i = 0; i < 3; i++) {
  float2 uv = (i == 0) ? P.yz : ((i == 1) ? P.xz : P.xy);
  float ph = dot(uv, dir) / Period * 6.2831853;
  float aa = saturate(1.2 - length(float2(ddx(ph), ddy(ph))) * 1.0);
  float wob = sin(dot(uv, float2(-dir.y, dir.x)) / (Period * 2.3) * 6.2831853) * 0.35;
  float g = (cos(ph) + 0.25 * cos(ph * 2.0 + wob)) * Strength * aa;
  float2 gd = dir * g;
  float3 g3 = (i == 0) ? float3(0, gd.x, gd.y) : ((i == 1) ? float3(gd.x, 0, gd.y) : float3(gd.x, gd.y, 0));
  pert += g3 * w[i];
}
pert -= n * dot(pert, n);
return normalize(n - pert);
"""

COLOR_HLSL = r"""
float3 q = P / 11.0;
float3 i0 = floor(q); float3 f = frac(q); f = f * f * (3.0 - 2.0 * f);
float m = 0;
for (int k = 0; k < 8; k++) {
  float3 o = float3(k & 1, (k >> 1) & 1, (k >> 2) & 1);
  float h = frac(sin(dot(i0 + o, float3(127.1, 311.7, 74.7))) * 43758.5453);
  float3 wt = lerp(1.0 - f, f, o);
  m += h * wt.x * wt.y * wt.z;
}
float3 c = Color * (1.0 + Mottle * (m * 2.0 - 1.0));
c *= lerp(0.62, 1.0, saturate(AO));
float d = Seam * 3.0;
float px = max(length(float2(ddx(d), ddy(d))), 1e-4);
float crease = 1.0 - saturate(d / max(0.12, px * 1.5));
float rows = 1.0 - saturate((abs(d - 0.45) - 0.06) / max(px, 0.02));
float dash = step(0.42, frac(dot(P, float3(0.577, 0.577, 0.577)) * 2.4));
float pfade = saturate(1.5 - px * 6.0);
c *= 1.0 - 0.35 * crease * pfade;
c = lerp(c, Color * 1.4, rows * dash * 0.55 * pfade);
return c;
"""


def ensure_fabric():
    """M_FPG_Fabric 를 만듦 (없거나 FABRIC_VER 가 바뀌면). 매개변수 이름은 M_FPG_Surface 와 같게 (Color·Roughness·Metallic·Specular·Emissive)."""
    tag = f"/Game/FPG/Materials/M_FPG_Fabric_v{FABRIC_VER}"
    if unreal.EditorAssetLibrary.does_asset_exist(FABRIC_BASE) and unreal.EditorAssetLibrary.does_asset_exist(tag + "_tag"):
        return
    if unreal.EditorAssetLibrary.does_asset_exist(FABRIC_BASE):
        m = unreal.load_asset(FABRIC_BASE)
        MEL.delete_all_material_expressions(m)
    else:
        m = AT.create_asset("M_FPG_Fabric", "/Game/FPG/Materials", unreal.Material, unreal.MaterialFactoryNew())
    m.set_editor_property("tangent_space_normal", False)
    X = unreal

    def node(cls, x, y):
        return MEL.create_material_expression(m, cls, x, y)

    def sparam(name, v, x, y):
        e = node(X.MaterialExpressionScalarParameter, x, y)
        e.set_editor_property("parameter_name", name)
        e.set_editor_property("default_value", v)
        return e

    def vparam(name, v, x, y):
        e = node(X.MaterialExpressionVectorParameter, x, y)
        e.set_editor_property("parameter_name", name)
        e.set_editor_property("default_value", X.LinearColor(*v))
        return e

    wp = node(X.MaterialExpressionWorldPosition, -1200, 0)
    try:
        wp.set_editor_property("world_position_shader_offset", X.WorldPositionIncludedOffsets.WPT_EXCLUDE_ALL_SHADER_OFFSETS)
    except Exception:
        pass
    vn = node(X.MaterialExpressionVertexNormalWS, -1200, 150)
    vc = node(X.MaterialExpressionVertexColor, -1200, 300)
    col = vparam("Color", (0.3, 0.32, 0.25, 1), -1200, -200)
    period = sparam("TwillPeriod", 0.32, -1200, 450)
    strength = sparam("TwillStrength", 0.22, -1200, 520)
    mottle = sparam("Mottle", 0.07, -1200, 590)
    def cin(input_name):
        c = X.CustomInput()
        c.set_editor_property("input_name", input_name)
        return c
    nrm = node(X.MaterialExpressionCustom, -700, 300)
    nrm.set_editor_property("code", NORMAL_HLSL)
    nrm.set_editor_property("output_type", X.CustomMaterialOutputType.CMOT_FLOAT3)
    nrm.set_editor_property("inputs", [cin(input_name="P"), cin(input_name="N"), cin(input_name="Period"), cin(input_name="Strength")])
    clr = node(X.MaterialExpressionCustom, -700, -100)
    clr.set_editor_property("code", COLOR_HLSL)
    clr.set_editor_property("output_type", X.CustomMaterialOutputType.CMOT_FLOAT3)
    clr.set_editor_property("inputs", [cin(input_name="P"), cin(input_name="Color"), cin(input_name="AO"),
                                       cin(input_name="Seam"), cin(input_name="Mottle")])
    MEL.connect_material_expressions(wp, "", nrm, "P")
    MEL.connect_material_expressions(vn, "", nrm, "N")
    MEL.connect_material_expressions(period, "", nrm, "Period")
    MEL.connect_material_expressions(strength, "", nrm, "Strength")
    MEL.connect_material_expressions(wp, "", clr, "P")
    MEL.connect_material_expressions(col, "", clr, "Color")
    MEL.connect_material_expressions(vc, "R", clr, "AO")
    MEL.connect_material_expressions(vc, "G", clr, "Seam")
    MEL.connect_material_expressions(mottle, "", clr, "Mottle")
    MEL.connect_material_property(clr, "", X.MaterialProperty.MP_BASE_COLOR)
    MEL.connect_material_property(nrm, "", X.MaterialProperty.MP_NORMAL)
    MEL.connect_material_property(sparam("Roughness", 0.85, -400, 500), "", X.MaterialProperty.MP_ROUGHNESS)
    MEL.connect_material_property(sparam("Metallic", 0.0, -400, 570), "", X.MaterialProperty.MP_METALLIC)
    MEL.connect_material_property(sparam("Specular", 0.4, -400, 640), "", X.MaterialProperty.MP_SPECULAR)
    MEL.connect_material_property(vparam("Emissive", (0, 0, 0, 1), -400, 710), "", X.MaterialProperty.MP_EMISSIVE_COLOR)
    MEL.recompile_material(m)
    unreal.EditorAssetLibrary.save_loaded_asset(m)
    # 버전 표시용 빈 데이터 에셋 대신: 같은 폴더에 표식 재질 인스턴스
    t = AT.create_asset(f"M_FPG_Fabric_v{FABRIC_VER}_tag", "/Game/FPG/Materials", unreal.MaterialInstanceConstant,
                        unreal.MaterialInstanceConstantFactoryNew())
    if t:
        MEL.set_material_instance_parent(t, m)
        unreal.EditorAssetLibrary.save_loaded_asset(t)
    log(f"M_FPG_Fabric 만듦 v{FABRIC_VER}")


def material(key, spec):
    """MI_Outfit_<키> — 세트끼리 같은 키(gold, team …)는 같은 인스턴스를 씀. team 은 부대마다 색이 달라 부대 이름을 붙임."""
    name = f"MI_Outfit_{key}"
    path = f"{DEST}/Materials/{name}"
    mi = unreal.load_asset(path) if unreal.EditorAssetLibrary.does_asset_exist(path) else \
        AT.create_asset(name, f"{DEST}/Materials", unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    camo = spec.get("camo")
    fabric = spec.get("fabric")
    if fabric:
        ensure_fabric()
    MEL.set_material_instance_parent(mi, unreal.load_asset(FABRIC_BASE if fabric else (CAMO_BASE if camo else BASE)))
    if fabric:
        MEL.set_material_instance_scalar_parameter_value(mi, "TwillStrength", 0.07 * float(fabric))
        MEL.set_material_instance_scalar_parameter_value(mi, "TwillPeriod", 0.2 * (1.6 if float(fabric) > 1.4 else 1.0))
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


try:
    for stem in [s.strip() for s in os.environ.get("FPG_OUTFIT_LIST", "LANCER_flight_HAWKS;LANCER_dress_HAWKS").split(";") if s.strip()]:
        import_one(stem)
except Exception:
    import traceback
    log("Error: " + traceback.format_exc())
finally:   # 오류가 나도 에디터를 닫음 — 안 닫혀 다음 단계가 30분 멈췄음 (D-66 2차)
    if os.environ.get("FPG_MH_QUIT") == "1":
        unreal.SystemLibrary.quit_editor()
