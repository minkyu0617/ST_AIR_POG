"""
메타휴먼 얼굴 기준점(landmark) 위치를 JSON 으로 저장 (2026-12-08, D-45 3차 — 스크립트로 얼굴 윤곽 깎기 준비).
사용: 에디터에서 py Tools/metahuman/probe_face_landmarks.py  (환경 변수 FPG_MH_PROBE=/Game/.../MHC_X, 기본 MHC_LANCER)
출력: Saved/FPG_FaceLandmarks.json
"""
import json
import os
import unreal

SUB = unreal.get_editor_subsystem(unreal.MetaHumanCharacterEditorSubsystem)
path = os.environ.get("FPG_MH_PROBE", "/Game/FPG/Characters/Scenario/MHC_LANCER")
ch = unreal.load_asset(path)
out = {}
if SUB.try_add_object_to_edit(ch):
    try:
        pts = SUB.get_face_landmarks(ch)
        out = {"asset": path, "landmarks": [[p.x, p.y, p.z] for p in pts]}
    finally:
        SUB.remove_object_to_edit(ch)
dst = os.path.join(unreal.Paths.project_saved_dir(), "FPG_FaceLandmarks.json")
with open(dst, "w", encoding="utf-8") as f:
    json.dump(out, f)
unreal.log(f"FPG MH: landmarks {len(out.get('landmarks', []))} -> {dst}")
if os.environ.get("FPG_MH_QUIT") == "1":
    unreal.SystemLibrary.quit_editor()
