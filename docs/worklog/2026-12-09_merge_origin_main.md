# 2026-12-09 로컬 main ↔ GitHub main 병합

## 무엇을 합쳤나

| 쪽 | 범위 | 내용 |
|---|---|---|
| 로컬 main | `4fb81a8..ff1a6b6` (40커밋, GitHub 에 없던 것) | 시나리오 모드 D-42~D-49 · 전체 지도·신호 D-50 · HUD D-51·D-53·D-55 · 배경음악 계획 D-52 · 무기 연출 D-54 · 타이틀 화면 D-56 |
| GitHub main | `4fb81a8..7a401c8` (1커밋) | 시점 모드 — 추적(3인칭) ↔ 조종석(1인칭), GitHub 에서는 **D-44** |

공통 조상 `4fb81a8`. rebase 없이 merge 커밋 하나로 합침.

## 충돌과 해결

| 파일 | 충돌 | 해결 |
|---|---|---|
| `Source/FPG/Core/Services/FPGProfileSave.h` | 세이브 버전 6(시나리오) vs 5(시점) | **7** 로 올림. 필드는 둘 다 유지 |
| `Source/FPG/Core/Services/FPGProfileSubsystem.cpp` | `Migrate` 주석 (v5·v6 시나리오 vs v5 시점) | 시나리오 v4→v5·v5→v6 그대로 + **v6→v7 시점 모드**(기본 false = 추적) |
| `Source/FPG/Flight/FPGAircraftPawn.h/.cpp` | Tick 의 `UpdateCameraFx`(D-54) vs `TickViewMode`(시점) · 멤버 선언 | 둘 다 호출 · 둘 다 선언 |
| `Source/FPG/Flight/FPGInputHandler.h` | 키 `M`·`G`·패드 View(D-50) vs `V`·패드 `R3`(시점) | 모두 유지. **패드 시점 전환은 왼쪽 스틱 누르기(L3)로 옮김** — 오른쪽 스틱 누르기(R3)는 이미 조준경(D-54)이 씀 |
| `Source/FPG/UI/FPGHUD.cpp` | 홈 복귀 시 전체 지도 위젯 정리 vs 조종석 틀 정리 | 둘 다 |
| `Source/FPG/UI/FPGHudWidget.cpp` | 파일 끝 — 팀 신호(D-50) 함수들 vs 조종석 틀 위젯 | 둘 다 (구분선 하나 추가) |
| `docs/03_controls_input_spec.md` | 키 표 (`M` 지도 vs `Tab` 지도 + `V`) | `M` 유지, `V` 줄 추가 · 패드 표에 L3 줄 추가 |
| `docs/14_open_questions.md` | 결정 색인 · 결정 본문 | 둘 다, 시점 결정은 D-57 로 |

자동으로 합쳐진 파일: `FPG.md` · `FPGHUD.h` · `FPGHudWidget.h` · `FPGMatchScreens.cpp` · `FPGMenuWidget.cpp`.

## 결정 번호 D-44 → D-57

로컬의 **D-44 = 시나리오 지원 부대(HAWKS/EAGLES)** 는 그대로 두고, GitHub 에서 들어온 **시점 모드를 D-57** 로 바꿈.
시점 커밋(`7a401c8`)이 넣은 줄 중 `D-44` 가 들어간 줄(코드 주석·LOCTEXT·FPG.md·docs/03·docs/14 결정 색인과 본문·앵커)만 골라 바꿨고, 시나리오 쪽 D-44 참조는 건드리지 않음. docs/14 D-57 본문에 "번호 변경" 줄을 남김.

## 세이브 v7

- 세이브는 이름 붙은 `UPROPERTY` 로 직렬화되므로 필드 이름이 같으면 어느 버전에서 왔든 값이 그대로 읽힘. 없는 필드는 기본값.
  - 로컬 v4/v5/v6 세이브 → `bCockpitView` 없음 → false(추적, 이전 모습)
  - GitHub v5 세이브 → 시점 값 유지, 시나리오 기록·소속 부대 없음 → 처음부터·첫 화면에서 부대 선택
- `Migrate` 가 `SaveVersion` 을 7 로 올림.
- 새 테스트 `FPG.Data.ProfileSave` (`Source/FPG/Core/Services/Tests/FPGProfileSaveTest.cpp`) — v7 왕복, GitHub v5·로컬 v6 모양 세이브 왕복.
  ⚠️ 이 테스트는 지금 코드의 클래스로 저장·복원하므로 "필드가 아예 없던 옛 클래스로 만든 파일"을 그대로 재현하지는 않음. 진짜 옛 세이브 파일로 확인한 것은 아님.

## 빌드·테스트

로컬 PC (`Tools/run_tests.ps1`, 병합 워크트리):

- ✅ 데이터 검사 전 규칙 통과 (V3·V4·V7 은 원래 보류)
- ✅ 빌드 FPGEditor Win64 Development — Succeeded (약 215초)
- ✅ 자동화 테스트 **43개 전부 통과** (새 `FPG.Data.ProfileSave` 포함)
- ⚠️ 게임을 띄워 조종석 시점·L3 전환·조준경과 함께 쓰는 화면은 **아직 직접 확인 안 함** (FPG.md §5 의 D-57 로컬 확인 항목 그대로)
- 알려진 한계: 조준경 줌·발사 흔들림(D-54 `UpdateCameraFx`)은 추적 카메라(`Camera`)에만 걸림 — 조종석 카메라에서는 줌이 안 될 수 있음. 확인 뒤 필요하면 조종석 카메라에도 적용
