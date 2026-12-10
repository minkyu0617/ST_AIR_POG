"""FPG 타이틀 배경 임포트 — Tools/import_title_art.ps1 이 언리얼 에디터 커맨드릿으로 실행합니다 (D-56).

SourceArt/UI/TitleArt/T_FPG_TitleArt_*.png → /Game/FPG/UI/Title/T_FPG_TitleArt_* (UTexture2D)
UI 텍스처 설정: 밉 없음 · 스트리밍 안 함 · UI 그룹. 이미 있으면 덮어씁니다 (PNG 가 정본).
C++ 쪽: Source/FPG/UI/FPGTitleWidget.cpp 가 스타일 이름(BATTLE·DAWN·SPACE)으로 경로를 만들어 읽습니다.
"""

import glob
import os

import unreal

SRC = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()), "SourceArt", "UI", "TitleArt")
DEST = "/Game/FPG/UI/Title"
EAL = unreal.EditorAssetLibrary


def main():
    files = sorted(glob.glob(os.path.join(SRC, "T_FPG_TitleArt_*.png")))
    if not files:
        unreal.log_error(f"FPG title art: no png under {SRC}")
        return
    tasks = []
    for f in files:
        t = unreal.AssetImportTask()
        t.set_editor_property("filename", f)
        t.set_editor_property("destination_path", DEST)
        t.set_editor_property("destination_name", os.path.splitext(os.path.basename(f))[0])
        t.set_editor_property("automated", True)
        t.set_editor_property("replace_existing", True)
        t.set_editor_property("save", False)
        tasks.append(t)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)

    ok = 0
    for t in tasks:
        path = f"{DEST}/{t.get_editor_property('destination_name')}"
        tex = EAL.load_asset(path)
        if not isinstance(tex, unreal.Texture2D):
            unreal.log_error(f"FPG title art: import failed {path}")
            continue
        tex.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_UI)
        tex.set_editor_property("mip_gen_settings", unreal.TextureMipGenSettings.TMGS_NO_MIPMAPS)
        tex.set_editor_property("never_stream", True)
        tex.set_editor_property("srgb", True)
        EAL.save_asset(path, only_if_is_dirty=False)
        ok += 1
        unreal.log(f"FPG title art imported: {path}")
    unreal.log(f"FPG title art done: {ok}/{len(tasks)}")


main()
