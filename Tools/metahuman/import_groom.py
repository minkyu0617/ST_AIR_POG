"""
블렌더에서 직접 기른 머리카락(.abc)을 언리얼 그룸 에셋으로 가져오기 (2026-12-08, D-45 5차)
사용: 에디터에서 py Tools/metahuman/import_groom.py
  FPG_GROOM_ABC  = Saved/HairWork/HALO_hair.abc
  FPG_GROOM_DEST = /Game/FPG/Characters/Scenario/Hair   (에셋 이름은 파일 이름 그대로, 예: HALO_hair)
  FPG_MH_QUIT=1 이면 끝나고 닫음
좌표: 블렌더 Alembic 은 m 단위·Y 위. 두피 FBX 를 블렌더로 가져올 때 언리얼 (x, y, z)cm → 블렌더 (x, -y, z)m 였으므로
언리얼 기본 Y-up 변환(X 축 90도 회전 + Y 뒤집기)에 100배를 곱하면 원래 얼굴 메시 자리로 돌아옴.
"""
import os
import unreal

abc = os.path.abspath(os.environ.get("FPG_GROOM_ABC", os.path.join(unreal.Paths.project_saved_dir(), "HairWork", "HALO_hair.abc")))
dest = os.environ.get("FPG_GROOM_DEST", "/Game/FPG/Characters/Scenario/Hair")


def log(m):
    unreal.log(f"FPG GROOM: {m}")


opts = unreal.GroomImportOptions()
conv = unreal.GroomConversionSettings()
conv.set_editor_property("rotation", unreal.Vector(90.0, 0.0, 0.0))
conv.set_editor_property("scale", unreal.Vector(100.0, -100.0, 100.0))
opts.set_editor_property("conversion_settings", conv)

task = unreal.AssetImportTask()
task.filename = abc
task.destination_path = dest
task.automated = True
task.replace_existing = True
task.save = True
task.options = opts
# 지정하지 않으면 .abc 를 스태틱 메시(AlembicImportFactory)로 가져가려다 실패함 (5차 첫 시도)
for fname in ("HairStrandsFactory", "GroomFactory"):
    if hasattr(unreal, fname):
        task.factory = getattr(unreal, fname)()
        log(f"factory {fname}")
        break
unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
log(f"imported {list(task.imported_object_paths)} from {abc}")
WIDTH = float(os.environ.get("FPG_GROOM_WIDTH", "0.012"))   # 가닥 굵기 cm — 기본값은 너무 가늘어 두피가 비쳤음
for p in task.imported_object_paths:
    a = unreal.load_asset(p)
    log(f"  {p}: {a.get_class().get_name() if a else None}")
    if isinstance(a, unreal.GroomAsset):
        try:
            groups = a.get_editor_property("hair_groups_rendering")
            for g in groups:
                gs = g.get_editor_property("geometry_settings")
                log(f"  width before {gs.get_editor_property('hair_width')}")
                if WIDTH > 0:   # 0 이면 블렌더에서 넣은 굵기 그대로
                    for k in ("hair_width_override",):
                        try:
                            gs.set_editor_property(k, True)
                        except Exception as e:
                            log(f"  {k} 없음 {e}")
                    gs.set_editor_property("hair_width", WIDTH)
                # 끝 가늘기 — 굵기를 덮어쓰면 블렌더 쪽 굵기 변화가 사라져 끝이 바늘처럼 뭉툭했음 (D-66 v4 r20, 잭)
                tip = os.environ.get("FPG_GROOM_TIP")
                if tip:
                    for k, v in (("hair_tip_scale", float(tip)), ("hair_root_scale", float(os.environ.get("FPG_GROOM_ROOT", "1.0")))):
                        try:
                            gs.set_editor_property(k, v)
                            log(f"  {k} {v}")
                        except Exception as e:
                            log(f"  {k} 없음 {e}")
                g.set_editor_property("geometry_settings", gs)
            a.set_editor_property("hair_groups_rendering", groups)
            # 물리 시뮬레이션 끔 — 바인딩 없이 켜져 있으면 긴 머리가 뒤로 처짐 (단발 첫 촬영)
            try:
                phys = a.get_editor_property("hair_groups_physics")
                for g in phys:
                    ss = g.get_editor_property("solver_settings")
                    log(f"  simulation before {ss.get_editor_property('enable_simulation')}")
                    ss.set_editor_property("enable_simulation", False)
                    g.set_editor_property("solver_settings", ss)
                a.set_editor_property("hair_groups_physics", phys)
            except Exception as e:
                log(f"  physics 설정 실패 {e}")
            unreal.EditorAssetLibrary.save_loaded_asset(a)
            log(f"  width {WIDTH}")
        except Exception as e:
            log(f"  width 설정 실패 {e}")

if os.environ.get("FPG_MH_QUIT") == "1":
    unreal.SystemLibrary.quit_editor()
