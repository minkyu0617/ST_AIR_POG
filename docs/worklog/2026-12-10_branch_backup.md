# 2026-12-10 미병합 브랜치 점검 · 백업 준비

> 상태: **점검만 끝남. 아래 두 브랜치의 GitHub push 는 대장 승인 대기** (이 문서를 쓴 시점 기준).

## 이 PC 에만 있는 커밋

| 브랜치 | 커밋 | 내용 | main 미병합 이유 |
|---|---|---|---|
| `claude/project-thread-fckhon` | `81ab6f1` `8fde3c7` `edf6f31` | 조종사 비행복·수여식 제복 3D 시안 1~3차 | 3차 시안 대장 확인 대기 |
| `claude/project-thread-383y8w` | `1440d3d` `3461cf4` | 제인 머리카락 직접 제작 · 턱선 단발 (D-45 5·6차) | 인물 시안 대장 확인 대기 |
| `main` | `12ffd18..c7b24d4` (25커밋) | 타이틀 마무리 D-56 · 로딩 화면 D-58·D-59 · 전투기 v4 시안 D-60·D-61 | 로컬 main 에는 있음. GitHub main 에만 없음 |

`383y8w` 의 `3cee637`(5차 중단 기록)은 GitHub 브랜치에는 있고 main 에는 없음.

## 본 폴더의 추적 안 된 의상 파일 41개

git blob 해시로 비교한 결과 **전부 fckhon 이력에 이미 있음** — 새로 커밋할 것이 없음.

- 38개(`Outfits/` 36 · `M_FPG_Camo.uasset` · `export_body_mesh.py`): fckhon 최신(`edf6f31`)과 같음
- 3개(`blender_outfit.py` · `import_outfit.py` · `make_outfit.ps1`): **1차 커밋 `81ab6f1` 의 옛 버전**.
  ⚠️ fckhon 으로 복사하면 2·3차 수정이 되돌아가므로 복사 금지

파일은 본 폴더에 그대로 둠. 383y8w 에서 fckhon 을 병합하거나 체크아웃하면 이 파일들 때문에 git 이 거부하므로 그 전에 치워야 함.

## fckhon 을 main 에 합칠 때

의상 결정 번호가 **D-52** 인데 main 의 D-52 는 배경음악 계획이라 번호를 바꿔야 함.
D-58~D-61 은 이미 로컬 main 이 쓰고 있으므로 **D-62 이후의 빈 번호**를 쓸 것 (합치는 시점에 `docs/14_open_questions.md` 를 다시 확인).
