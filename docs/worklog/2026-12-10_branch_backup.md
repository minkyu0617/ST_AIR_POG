# 2026-12-10 미병합 브랜치 백업 · main 합치기

## GitHub 에 백업한 브랜치 (main 에는 합치지 않음)

| 브랜치 | 새로 올린 커밋 | 내용 | main 미병합 이유 |
|---|---|---|---|
| `claude/project-thread-fckhon` (새 브랜치) | `81ab6f1` `8fde3c7` `edf6f31` | 조종사 비행복·수여식 제복 3D 시안 1~3차 | 3차 시안 대장 확인 대기 |
| `claude/project-thread-383y8w` | `1440d3d` `3461cf4` | 제인 머리카락 직접 제작 · 턱선 단발 (D-45 5·6차) | 인물 시안 대장 확인 대기 |

`383y8w` 의 `3cee637`(5차 중단 기록)은 전부터 GitHub 브랜치에 있었고 main 에는 없음.

## main 합치기

- 로컬 main `c7b24d4` (GitHub 에 없던 25커밋: 타이틀 D-56 · 로딩 화면 D-58·D-59 · 전투기 v4 시안 D-60·D-61)
- GitHub main `a1114d3` (로컬에 없던 1커밋: 조종석 시점 조준경 줌·니트로 시야·발사 흔들림 D-57) — 12-11 에 `b2fb785`(시나리오 인물·비행복 3D 시안 스크립트)도 올라와 함께 합침
- rebase 없이 merge 커밋으로 합침. 텍스트 충돌 없음.

### 빌드·테스트

2026-12-11 로컬 PC, 병합 워크트리 (`35b94ad`):

- ✅ 빌드 FPGEditor Win64 Development — Succeeded (약 106초)
- ✅ 데이터 검사 전 규칙 통과
- ✅ 자동화 테스트 43개 전부 통과
- 12-10 의 첫 실행은 세션이 끊겨 결과가 남지 않아 다시 돌림. 다른 작업 폴더의 게임 시험 실행이 떠 있어 `Build.bat` 직접 실행 + `run_tests.ps1 -SkipBuild` 로 나눠 돌림

## 본 폴더의 추적 안 된 의상 파일 41개

git blob 해시로 비교한 결과 **전부 fckhon 이력에 이미 있음** — 새로 커밋할 것이 없음.

- 38개(`Outfits/` 36 · `M_FPG_Camo.uasset` · `export_body_mesh.py`): fckhon 최신(`edf6f31`)과 같음
- 3개(`blender_outfit.py` · `import_outfit.py` · `make_outfit.ps1`): **1차 커밋 `81ab6f1` 의 옛 버전**.
  ⚠️ fckhon 으로 복사하면 이후 수정이 되돌아가므로 복사 금지

파일은 본 폴더에 그대로 둠. 본 폴더에서 fckhon 을 병합하거나 체크아웃하면 이 파일들 때문에 git 이 거부하므로 그 전에 치워야 함.

## fckhon 을 main 에 합칠 때

fckhon 의 의상 결정은 **D-52** 로 적혀 있는데 main 의 D-52 는 배경음악 계획이므로 **D-64** 로 바꿀 것.
번호 배정: 관전자 D-62 · 아군 시점 D-63 · 비행복·제복 D-64 · 다음 새 결정은 D-65 부터.
