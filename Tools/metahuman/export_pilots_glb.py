"""빌드된 메타휴먼 조종사를 웹 뷰어용 GLB 로 내보냅니다 (에디터 안에서 실행).

export_pilots_glb.ps1 이 에디터를 띄워 -ExecCmds 로 실행하고, 이어서 Blender 로 glb_postprocess.py 를 돌립니다.
- /Game/FPG/Characters/Pilots/Built/<CS>/MHC_<CS>/BP_MHC_<CS> 를 빈 레벨에 놓고
- 스켈레탈 메시(몸·얼굴·옷)는 LOD0(빌드 결과는 LOD 0~2 뿐), 머리카락·눈썹·수염은 그룸 대신
  카드 메시(스태틱 메시) + 두피 덮개(Helmet) 메시로 바꿔
- glTF Exporter 로 Saved/PilotViewer/_raw/<CS>.glb 에 씁니다. 재질은 텍스처로 구워 JPEG 로 넣습니다.
- 카드 아틀라스 텍스처는 Saved/PilotViewer/_tex/<CS>/ 에 PNG 로, 메시→아틀라스 대응은 cards.json 에.
환경 변수: FPG_GLB_ONLY(쉼표 목록), FPG_GLB_LOD(기본 0), FPG_GLB_CARD_LOD(기본 2), FPG_GLB_BAKE(기본 1024)

알려진 엔진 문제(UE 5.8, 2026-12-05)와 우회:
- glTF Exporter 가 LOD 재질 맵(LODMaterialMap)을 무시 → 얼굴 피부에 치아 텍스처. 슬롯을 덮어써 맞춤
- MetaHuman LODSync 가 LOD 를 강제 → 끔
- 그룸 카드 재질(Hair 셰이딩 모델)은 흰색으로만 구워짐 → 후처리에서 아틀라스로 다시 만듦
"""
import json
import os
import re

import unreal

PILOTS = ["VEGA", "ANVIL", "KESTREL", "MISTRAL", "CIRCUIT", "BLAZE", "AURORA", "RAVEN"]
ROOT = "/Game/FPG/Characters/Pilots/Built"
OUT = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir()), "PilotViewer")
LOD = int(os.environ.get("FPG_GLB_LOD", "0") or 0)
CARD_LOD = int(os.environ.get("FPG_GLB_CARD_LOD", "2") or 2)
BAKE = int(os.environ.get("FPG_GLB_BAKE", "1024") or 1024)
SUFFIX = os.environ.get("FPG_GLB_SUFFIX", "")
EAL = unreal.EditorAssetLibrary
EAS = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
SKM = unreal.get_editor_subsystem(unreal.SkeletalMeshEditorSubsystem)


def log(msg):
    unreal.log("FPG GLB: " + msg)


def options():
    o = unreal.GLTFExportOptions()
    o.set_editor_property("default_level_of_detail", LOD)
    o.set_editor_property("export_vertex_skin_weights", False)
    o.set_editor_property("export_morph_targets", False)
    o.set_editor_property("export_animation_sequences", False)
    o.set_editor_property("export_level_sequences", False)
    o.set_editor_property("export_lights", False)
    o.set_editor_property("export_cameras", False)
    o.set_editor_property("export_hidden_in_game", False)
    o.set_editor_property("bake_material_inputs", unreal.GLTFMaterialBakeMode.SIMPLE)
    size = unreal.GLTFMaterialBakeSize()
    size.set_editor_property("x", BAKE)
    size.set_editor_property("y", BAKE)
    o.set_editor_property("default_material_bake_size", size)
    o.set_editor_property("texture_image_format", unreal.GLTFTextureImageFormat.JPEG)
    o.set_editor_property("texture_image_quality", 85)
    return o


def prop(obj, *names):
    for n in names:
        try:
            return obj.get_editor_property(n)
        except Exception:
            pass
    return None


def export_png(tex, path):
    task = unreal.AssetExportTask()
    task.object = tex
    task.filename = path
    task.automated = True
    task.replace_identical = True
    task.prompt = False
    os.makedirs(os.path.dirname(path), exist_ok=True)
    return unreal.Exporter.run_asset_export_task(task)


def groom_cards(groom):
    """그룸 에셋의 카드 설명에서 CARD_LOD 에 가장 가까운 LOD 의 (그룹별) 카드 메시와 아틀라스 텍스처."""
    best = {}  # group -> (lod, mesh, textures)
    for d in prop(groom, "hair_groups_cards") or []:
        mesh = prop(d, "imported_mesh") or prop(d, "procedural_mesh")
        if not mesh:
            continue
        group = prop(d, "group_index") or 0
        m = re.search(r"LOD(\d+)$", mesh.get_name())  # 파일 이름의 LOD 번호가 그룸 LOD 번호와 다름 — 이름 기준
        lod = int(m.group(1)) if m else (prop(d, "lod_index") or 0)
        tx = prop(d, "textures")
        texs = [t for t in (prop(tx, "textures") or []) if t] if tx else []
        if group not in best or abs(lod - CARD_LOD) < abs(best[group][0] - CARD_LOD):
            best[group] = (lod, mesh, texs)
    return [best[g] for g in sorted(best)]


def groom_cards_by_name(cs, gname):
    """대비책: 파일 이름(<그룸>_Card(s)Mesh_Group<n>_LOD<m>)으로 찾기."""
    best = {}
    for path in EAL.list_assets(f"{ROOT}/{cs}/MHC_{cs}/Grooms", recursive=False):
        m = re.match(re.escape(gname) + r"_Cards?Mesh_Group(\d+)_LOD(\d+)$", path.split("/")[-1].split(".")[0])
        if m:
            g, lod = int(m.group(1)), int(m.group(2))
            if g not in best or abs(lod - CARD_LOD) < abs(best[g][0] - CARD_LOD):
                best[g] = (lod, path)
    return [(lod, unreal.load_asset(p), []) for lod, p in (best[g] for g in sorted(best))]


def spawn_static(mesh, xf, mat=None):
    a = EAS.spawn_actor_from_class(unreal.StaticMeshActor, xf.translation, xf.rotation.rotator())
    a.static_mesh_component.set_static_mesh(mesh)
    a.set_actor_scale3d(xf.scale3d)
    if mat:
        for i in range(a.static_mesh_component.get_num_materials()):
            a.static_mesh_component.set_material(i, mat)
    return a


def fix_skinned(comp):
    mesh = comp.get_editor_property("skinned_asset")
    comp.set_forced_lod(0)  # 0=자동 — LOD 는 내보내기 옵션이 정함
    if not mesh:
        return " mesh=None"
    n = SKM.get_lod_count(mesh)
    detail = f" mesh={mesh.get_name()} lods={n}"
    # glTF Exporter 는 LOD 재질 맵을 무시해 얼굴 재질이 밀림 → 섹션 k 가 써야 할 재질을 슬롯 k 에 덮어씀
    lmap = [SKM.get_lod_material_slot(mesh, LOD, k) for k in range(SKM.get_num_sections(mesh, LOD))] if LOD < n else []
    if lmap and any(i != m for i, m in enumerate(lmap) if m >= 0):
        mats = [comp.get_material(i) for i in range(comp.get_num_materials())]
        for k, m in enumerate(lmap):
            if 0 <= m < len(mats) and k < len(mats):
                comp.set_material(k, mats[m])
        detail += f" lodmap={lmap}"
    return detail


def fix_groom(cs, comp, extra, atlas):
    groom = comp.get_editor_property("groom_asset")
    if not groom:
        return " groom=None"
    gname = groom.get_name()
    comp.set_visibility(False)
    cards = groom_cards(groom) or groom_cards_by_name(cs, gname)
    if not cards:  # 그룸 에셋 이름이 GroomAsset_0 처럼 바뀐 경우: 재질 이름(MI_WI_<그룸>_Hair…)에서 그룸 이름을 찾음
        for m in comp.get_materials():
            mm = re.match(r"MI_WI_(.+?)_(Facial_)?Hair", m.get_name()) if m else None
            if mm:
                cards = groom_cards_by_name(cs, mm.group(1))
                if cards:
                    gname = f"{gname}({mm.group(1)})"
                    break
    if not cards:
        return f" groom={gname} -> 카드 없음"
    xf = comp.get_world_transform()
    # 카드 메시엔 재질이 없어 그룸의 카드 재질을 씌움 (어차피 흰색으로 구워져 후처리에서 바꿈)
    gm = [m for m in comp.get_materials() if m]
    card_mat = ([m for m in gm if m.get_name().endswith(("_Cards", "_Facial_Hair"))] or gm[:1] or [None])[0]
    detail = f" groom={gname}"
    for lod, mesh, texs in cards:
        extra.append(spawn_static(mesh, xf, card_mat))
        # 아틀라스: 이름에 Attribute(R=커버리지)가 있는 것, 없으면 Coverage, 없으면 Textures 폴더에서 이름으로
        pick = [t for t in texs if "Attribute" in t.get_name()] or [t for t in texs if "Coverage" in t.get_name()]
        if not pick:
            prefix = mesh.get_name().split("_Card")[0]
            for tp in EAL.list_assets(f"{ROOT}/{cs}/MHC_{cs}/Grooms/Textures", recursive=False):
                if tp.split("/")[-1].startswith(prefix + "_CardsAtlas_Attribute"):
                    pick = [unreal.load_asset(tp)]
        if pick:
            png = os.path.join(OUT, "_tex", cs, pick[0].get_name() + ".png")
            if export_png(pick[0], png):
                atlas[mesh.get_name()] = png
        detail += f" -> cards {mesh.get_name()} (LOD{lod}, atlas={pick[0].get_name() if pick else None})"
    # 카드 사이로 두피가 비쳐 보여 원거리 LOD 용 두피 덮개(Helmet)도 함께 (후처리에서 머리색 단색)
    prefix = cards[0][1].get_name().split("_Card")[0]
    helmets = sorted(p for p in EAL.list_assets(f"{ROOT}/{cs}/MHC_{cs}/Grooms", recursive=False)
                     if p.split("/")[-1].startswith(prefix + "_Helmet_LOD"))
    if helmets:
        hm = unreal.load_asset(helmets[0])
        extra.append(spawn_static(hm, xf))
        detail += f" + helmet {hm.get_name()}"
    return detail


def export_one(cs):
    bp_path = f"{ROOT}/{cs}/MHC_{cs}/BP_MHC_{cs}"
    bp = unreal.load_asset(bp_path)
    if bp is None:
        log(f"{cs}: 블루프린트 없음 {bp_path}")
        return
    actor = EAS.spawn_actor_from_object(bp, unreal.Vector(0, 0, 0), unreal.Rotator(0, 0, 0))
    extra, atlas = [], {}
    try:
        for comp in actor.get_components_by_class(unreal.ActorComponent):
            cls = comp.get_class().get_name()
            detail = ""
            if isinstance(comp, unreal.SkinnedMeshComponent):
                detail = fix_skinned(comp)
            elif cls == "LODSyncComponent":
                comp.set_editor_property("forced_lod", -1)
                comp.set_component_tick_enabled(False)
            elif cls == "GroomComponent":
                detail = fix_groom(cs, comp, extra, atlas)
            log(f"{cs}:   {comp.get_name()} [{cls}]{detail}")
        os.makedirs(os.path.join(OUT, "_raw"), exist_ok=True)
        os.makedirs(os.path.join(OUT, "_tex", cs), exist_ok=True)
        with open(os.path.join(OUT, "_tex", cs, "cards.json"), "w", encoding="utf-8") as f:
            json.dump(atlas, f, indent=1)
        fn = os.path.join(OUT, "_raw", f"{cs}{SUFFIX}.glb")
        world = unreal.EditorLevelLibrary.get_editor_world()
        ok = unreal.GLTFExporter.export_to_gltf(world, fn, options(), set([actor] + extra))
        log(f"{cs}: export {'OK' if ok else 'FAIL'} -> {fn} ({os.path.getsize(fn) if os.path.exists(fn) else 0} bytes)")
    finally:
        for a in [actor] + extra:
            EAS.destroy_actor(a)


def main():
    only = [s for s in os.environ.get("FPG_GLB_ONLY", "").split(",") if s]
    for cs in (only or PILOTS):
        try:
            export_one(cs)
        except Exception as e:  # 한 명 실패해도 나머지는 계속
            log(f"{cs}: Error {e}")
    if os.environ.get("FPG_GLB_QUIT") == "1":
        unreal.SystemLibrary.quit_editor()


main()
