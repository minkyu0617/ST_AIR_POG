# 2026-12-08 제인(HALO)·박도윤(BOULDER) 인물 시안 5차: 중단 인수인계

사용자 요청으로 작업을 중간에 멈췄습니다. 다음 세션은 이 문서만 보고 이어서 하면 됩니다.
**아직 main 에 병합하지 않았습니다.** 사용자가 제인·도윤 결과를 확인한 뒤에 병합합니다.

- 브랜치: `claude/project-thread-383y8w` (이 문서와 함께 커밋, 워크트리 없이 저장소 본 폴더에서 작업)
- 3D 시안 페이지(사용자 소유 아티팩트): https://claude.ai/artifact/9oYh3ewk5fCjbLUhR66AwW
  - slug `4748da45-f656-42cb-8161-a9f419f92a35`
  - 갱신: `Saved/CastViewer` 의 파일을 publish_files 로 올림 (base_version 은 get_artifact 로 확인)

## 1. 사용자 요청 흐름 (원문)

1. "제인 캐릭터를 이미지처럼 구현해줘. 그리고 다른 캐릭터들도 다 수정해서 하지 말고 제인만 먼저 작업해서 렌더링 하고 보여줘."
   - 참고: 실존 배우 사진. 짧고 옆으로 넘긴 흑발 픽시컷, 흰 피부, 검정 크루넥, 차분하고 진지한 인상.
2. "박도윤은 이 이미지를 기준으로 해줘. 기본은 표정이 좋게 해줘."
   - 참고: 실존 배우 사진 2장. 짧고 약간 뜬 흑발, 넓은 얼굴, 다부진 체격, 콧수염·턱 잔수염, 밝은 미소.
3. "도윤의 윗머리를 좀 더 길게 해줘. … 3D로 볼 수 있게 해줘. 체형도 이미지대로 보정해줘." → 완료 (아래 2절)
4. "제인도 헤어스타일과 얼굴, 체형 모두 이미지처럼 변경해줘." + 제인 옆모습 사진 2장
   - 옆모습: 윗머리는 숱 많고 볼륨 있게, 옆은 귀 뒤로 넘김, 목덜미는 짧음.
5. **"메타휴먼에서 적절한 걸 찾아 적용하려하지 말고, 이미지를 기준으로 직접 그려봐."** ← 지금 하던 일
6. "작업 중단하고 다른 세션에서 이어서 작업할 수 있도록 md파일 남겨놔줘." ← 이 문서

**지켜야 할 것: 얼굴은 실존 인물을 닮게 만들지 않습니다.** 사진에서는 머리 모양, 옷, 체형, 분위기 같은 일반 특징만 가져옵니다
(코디네이터 지시, 기존 D-45 원칙 "배우 닮게 안 함").

## 2. 끝난 것

| 대상 | 내용 | 위치 |
|---|---|---|
| 피부 톤 단계 | `skin=(U, V)` 를 `skin_settings.skin` 에 넣고 `commit_skin_settings`. U 가 낮을수록 밝음 (프리셋 참고값: Aera 0.203, Vivian 0.207, Jelena 0.213, Orlando 0.387, Zuri 0.953) | `make_pilots_mh.py` `skin()` |
| 도윤 (BOULDER) | 윗머리 긴 `Hair_S_Messy`, `Beard_S_Stubble` + `Mustache_S_Stubble`, 장사형 체형 (어깨 54, 가슴 126, 허리 106, 목 46, 근육 0.8, 살 0.3), 넓고 둥근 얼굴, 검정 옷 | `make_pilots_mh.py` BOULDER 항목, `MHC_BOULDER.uasset` |
| 제인 (HALO) 수치 | 키 170, 어깨 35·가슴 84·허리 61·엉덩이 88 (마른 체형), 갸름한 얼굴 (jaw_width -0.4 등), 피부 U 0.12·V 0.40, 눈 Asha(짙은 갈색), 검정 옷, 임시 머리 `Hair_S_Pixie` | `make_pilots_mh.py` HALO 항목 |
| 3D 시안 페이지 | 새 아티팩트로 발행 (옛 아티팩트는 조직 밖으로 표시되어 수정 불가) | 위 링크 |
| 스크립트 오타 | HALO 항목 `dict(...` 줄이 두 번 들어가 SyntaxError → 에디터가 스크립트를 못 돌리고 1시간 넘게 대기. 중복 줄 삭제함 | `make_pilots_mh.py` |

## 3. 안 된 것·알려진 한계

- **제인 최신 수치는 아직 렌더 안 됨.** 마지막 정상 렌더는 14:47 (`Saved/Screenshots/FPG_Pilot_HALO_face.png`, `_body.png`).
  그 뒤 수치(마른 체형·갸름한 얼굴·Pixie)는 오타 때문에 반영되지 않았습니다. 15:52 의 turn 프레임도 옛 수치입니다.
- `Hair_S_Pixie` 는 한 번 대머리로 찍힘 (머리 로딩 시간 문제로 추정, `-Wait 240` 으로 재시도 예정이었음).
  어차피 사용자 지시(5번)로 프리셋 머리는 대체할 예정.
- 도윤 미소: 리깅(클라우드, Epic 로그인)이 있어야 표정 가능. 지금은 무표정.
- 긴팔 크루넥 없음: 의상이 `WI_DefaultGarment`(반팔+반바지)뿐이라 색만 검정.
- 도윤 가슴 부분에서 피부가 셔츠를 뚫고 나옴 (가슴 둘레가 커서). 비행복 작업 때 같이 해결.
- `make_pilots_mh.ps1` 는 파이썬 오류가 나도 에디터를 안 닫음 → 오류 시 최대 TimeoutSec 동안 대기. 로그 `Saved/Logs/FPGPilotMake.log` 에서 `LogPython: Error` 를 먼저 볼 것.

## 4. 하던 일: 제인 머리카락 직접 만들기 (5번 지시)

계획:
1. **두피 메시 뽑기**: `Tools/metahuman/export_head_mesh.py`
   - 예전 LANCER 시도에서 스켈레탈 메시 컴포넌트가 0개로 잡혀 FBX 가 안 나왔음 (`Saved/HairWork/LANCER_head.json`).
   - 이번에 대기 20→60초로 늘리고, 붙은 컴포넌트 전체 목록을 `all_comps` 로 남기게 고침. **아직 실행 결과 없음.**
     0개가 또 나오면 `all_comps` 를 보고 얼굴 메시를 찾는 방식을 바꿀 것
     (예: 캐릭터 에셋에서 직접 얼굴 스켈레탈 메시를 얻거나, 미리보기 액터의 자식 액터까지 뒤지기).
2. **블렌더에서 머리카락 기르기**: `Tools/metahuman/blender_hair_halo.py` (새로 씀, **아직 한 번도 실행 안 함**)
   - 실행: `"C:\Program Files\Blender Foundation\Blender 5.3\blender.exe" -b -P Tools/metahuman/blender_hair_halo.py -- Saved/HairWork/HALO_head.fbx Saved/HairWork 30000`
   - 하는 일: 머리 중심·정면(코끝) 자동 검출 → 방위각별 머리선으로 두피 범위 정함 → 지역별 흐름으로 가닥 생성
     (가르마 캐릭터 왼쪽, 윗머리는 오른쪽으로 넘기며 볼륨, 앞머리는 이마를 사선으로, 옆은 귀 뒤로, 목덜미 2.5cm)
     → 가이드 쪽으로 뭉침 → Curves 객체 → `HALO_hair.abc`, `.blend`, 미리보기 6장 (`HALO_hair_front/q34/side/side_l/back/top.png`).
   - 처음 실행이니 오류가 날 수 있음 (Blender 5.3 API: `hair_curves`, `alembic_export` 인자, 헤어 BSDF 이름 등).
     렌더를 보고 `hairline()` 표와 `design()` 의 길이·들뜸 값을 사진에 맞게 조정.
3. **언리얼로 가져오기**: `HALO_hair.abc` 를 Groom 으로 가져오기
   - 블렌더 m 단위·Y-up 이므로 변환 설정 필요(스케일 100, 회전). 두피 FBX 를 뽑을 때의 축 변환을 거꾸로 맞출 것.
   - 촬영은 미리보기 액터의 얼굴 컴포넌트(또는 head 소켓)에 GroomComponent 를 붙여서 (바인딩 없이 정지 촬영용).
   - 제인 항목의 `grooms` 는 `Hair=None` 으로 바꿔 프리셋 머리를 뺄 것.
4. 제인 얼굴·전신·회전 촬영 → `make_cast_viewer.py` → 3D 페이지 갱신 → 사용자에게 보여주기.

한 번에 돌리는 묶음 스크립트: `Tools/metahuman/halo_hair_chain.ps1`
(제인 재생성 → 촬영(-Wait 240) → 두피 FBX 뽑기. 블렌더 단계는 아직 안 들어 있음.)

## 5. 사용자 확인 뒤 마무리 (상시 규칙)

1. `docs/21_character_design.md` HALO·BOULDER 행 갱신 (HALO 28행은 아직 "긴 갈색 머리"로 되어 있음).
2. `docs/14_open_questions.md` 에 D-45 5차 결정 기록, `FPG.md` §1·§5 갱신.
3. main 병합 → 에디터 닫고 `Tools/run_tests.ps1` → 푸시 → **로컬 main `git pull`** (사용자 규칙) → 워크트리를 썼으면 삭제.
4. 에디터·게임 실행 시 `-LiveCoding=false`.

## 6. 참고: 이번 브랜치 커밋에 함께 들어간 이전 스레드 변경

`MHC_LANCER.uasset`, `make_pilots_mh.py` 의 LANCER 부분, `capture_pilots_mh.*`, `cast_viewer/index.html`, `make_cast_viewer.py`,
`export_head_mesh.py` 는 이전 스레드(D-45 4차 이후)에서 남은 미커밋 변경을 그대로 같이 커밋했습니다. 병합 전 diff 를 한 번 볼 것.
