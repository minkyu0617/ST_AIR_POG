"""FPG 효과음 임포트 — Tools/import_sfx.ps1 이 언리얼 에디터 커맨드릿으로 실행합니다.

SourceArt/Audio/SFX/{Cockpit,World,UI,Voice,_Provisional}/S_FPG_*.wav (docs/18)
  → /Game/FPG/Audio/SFX/<같은 폴더>/S_FPG_* (USoundWave)

- 이름에 _Loop 가 있으면 (예: Cannon_Fire_Loop_World) 반복 재생(looping)을 켭니다.
- 이미 있으면 다시 임포트해 덮어씁니다 (원본 WAV 가 정본, 손으로 고친 설정은 사라짐).
- 공간 처리(거리 감쇠·로우패스)는 에셋이 아니라 C++(Core/Audio/FPGSounds.cpp)이 겁니다.
C++ 쪽 목록: Source/FPG/Core/Audio/FPGSounds.h (FPG_SFX_LIST) — 파일을 추가하면 거기도 추가하십시오 (FPG.Audio.SfxCatalog 테스트가 잡습니다).
"""

import glob
import os

import unreal

SRC = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()), "SourceArt", "Audio", "SFX")
DEST = "/Game/FPG/Audio/SFX"
EAL = unreal.EditorAssetLibrary


def main():
    files = sorted(glob.glob(os.path.join(SRC, "*", "S_FPG_*.wav")))
    if not files:
        unreal.log_error(f"FPG sfx: no wav under {SRC}")
        return
    tasks = []
    for f in files:
        folder = os.path.basename(os.path.dirname(f))
        t = unreal.AssetImportTask()
        t.set_editor_property("filename", f)
        t.set_editor_property("destination_path", f"{DEST}/{folder}")
        t.set_editor_property("destination_name", os.path.splitext(os.path.basename(f))[0])
        t.set_editor_property("automated", True)
        t.set_editor_property("replace_existing", True)
        t.set_editor_property("save", False)
        tasks.append(t)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)

    ok = 0
    for t in tasks:
        name = t.get_editor_property("destination_name")
        path = f"{t.get_editor_property('destination_path')}/{name}"
        wave = EAL.load_asset(path)
        if not isinstance(wave, unreal.SoundWave):
            unreal.log_error(f"FPG sfx: import failed {path}")
            continue
        wave.set_editor_property("looping", "_Loop" in name)
        EAL.save_asset(path, only_if_is_dirty=False)
        ok += 1
        unreal.log(f"FPG sfx imported: {path} ch={wave.get_editor_property('num_channels')} "
                   f"dur={wave.get_editor_property('duration'):.2f} loop={'_Loop' in name}")
    unreal.log(f"FPG sfx done: {ok}/{len(tasks)}")


main()
