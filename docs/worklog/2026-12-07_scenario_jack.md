# 작업 정리 — 시나리오 개편: 주인공 잭 (D-43)

> 2026-12-07 · 사용자 구상 → D-43 ([14](../14_open_questions.md)) · 기획 [19](../19_scenario_mode.md) · 대본 [20](../20_scenario_screenplay.md)
> 앞 작업: [시나리오 모드 뼈대 (D-42)](2026-12-07_scenario_mode.md)

## 무엇을 했나

사용자가 준 이야기를 그대로 시나리오 모드에 옮겼습니다. 코디네이터 전달대로 **모델은 나중에** 바꾸고, 이번에는 데이터·대사·문서 위주입니다.

| 사용자 구상 | 반영 |
|---|---|
| HAWKS·EAGLES 각각 1군·2군, 군마다 팀전 역할 5종 하나씩 | `DT_ScenarioCast` 에 `Role`(DT_TeamRole)·`Aircraft` 열 추가. HAWKS 1군·2군과 EAGLES 1군을 이름 있는 인물로 채움 (EAGLES 2군은 이름 없는 편대원) |
| 주인공 잭 — 미국인 남성 25세, 캡틴 아메리카 체격, 전사한 조종사 아버지, 가족 반대 속 자원 | `CAST_PLAYER` = 잭 (LANCER). 1막 1미션 브리핑의 해설 두 줄 |
| 2군 말단 → 미션마다 진급 또는 훈장 | `DT_Scenario` 에 `Rank`·`Medal` 열 추가. 13미션 전부 하나 이상. 홈 부제 "주인공 잭 · 현재 계급", 브리핑 정보판·결과 화면에 "진급 — X · 훈장 — Y" |
| 교관 제인 (1군 센티널 27세), 첫 미션 = 비행·정비 훈련 | 새 1막 1미션 "비행 훈련" (적 없는 돌파 8링, 윙맨 제인, PATCH 의 정비 점검표) |
| 1막 중반 제인 포로 → 잭이 구출 → 제인이 사랑, 잭 1군 콜업 | 1막 3미션 "런던 침투" 엔딩에서 제인 피격·포로, 4미션 "제인 구출"(케냐) 엔딩에서 IRONSIDE 가 1군 뱅가드로 콜업 |
| 1막 끝 1군 에이스 | 1막 5미션 "상하이 결투" — 대위 · 에이스 휘장 |
| 2막 끝 1군 부대장 전사 → 유언으로 잭이 부대장 | 2막 4미션 "궤도 결전" — 바르-카스 유언 뒤 기함 최후 사격을 IRONSIDE 가 대신 맞음. "이 시간부로 부대장은 잭이다" |
| 3막 제인 구출 vs 적 공격 — 제인이 무전을 끊고 희생, 잭은 공격 완수 | 3막 3미션 "제인의 선택" — 보스전 절반에서 제인이 견인 광선에 잡힘 → RAVEN 이 막고 → "…사랑해. 무전 끊을게." |
| 마지막 미션 — 우주 장례 → 심장부 돌입 → 초대형 폭탄 → 잭 전사, 세계의 영웅 | 3막 4미션 "마지막 비행" — 도입 = 장례, 성공 = 폭탄 발사와 잭의 마지막 무전, 엔딩 = 대령 추서·지구 명예 훈장·세계가 부르는 이름 |

## 바뀐 파일

| 파일 | 내용 |
|---|---|
| `Config/DataTables/DT_Scenario.csv` | 12 → **13미션** (1막 5 · 2막 4 · 3막 4), `Rank`·`Medal` 열 |
| `Config/DataTables/DT_ScenarioCast.csv` | 잭·제인·IRONSIDE·DUKE·BOULDER·PATCH·GRIMM 추가, `Role`·`Aircraft` 열 |
| `Config/DataTables/DT_ScenarioLine.csv` | 162 → **226줄** 전면 재작성 |
| `Source/FPG/Core/Types/FPGDataRowTypes.h` | `FFPGScenarioRow::Rank·Medal`, `FFPGScenarioCastRow::Role·Aircraft` |
| `Source/FPG/Gameplay/FPGScenarioDirector.cpp` | 윙맨 기체 = 미션 지정 → 인물 `Aircraft` → 조종사 짝 기체 → FALCON. 고른 조종사를 윙맨에서 빼던 규칙 제거(플레이어는 늘 잭). 무전 화자 = 인물 콜사인(잭은 LANCER) |
| `Source/FPG/UI/FPGScenarioScreens.cpp` | 홈 부제에 현재 계급, 브리핑 정보판·결과 화면에 진급·훈장 줄, 브리핑 화자 = 콜사인 |
| `Source/FPG/Gameplay/Tests/FPGScenarioTest.cpp` | 13미션(5·4·4), 미션마다 진급/훈장, 주인공 잭, 제인 = 센티널 |
| `Tools/validate_data.py` | E10 — 인물 `Role`·`Aircraft` 참조, 미션마다 `Rank`/`Medal`. `DT_TeamRole` 을 읽는 표에 추가 |
| `Tools/gen_scenario_screenplay.py` | **새 파일** — docs/20 대본을 CSV 에서 생성 (지문은 스크립트 안) |
| `docs/19` · `docs/20` · `docs/17 §17.19` · `docs/14 D-43` · `FPG.md` §1·§2·§5 | 문서 |

## 확인

RESULTS_PLACEHOLDER

## 남은 것

- 잭·제인 등 새 인물의 **외형(메타휴먼)·전용 기체** — 사용자: 모델은 나중에. 지금 플레이어는 고른 조종사·기체 외형으로 날고, 새 윙맨은 `Aircraft` 열의 기존 기체를 탐.
- 포로·구출·IRONSIDE 전사·견인 광선·장례·초대형 폭탄은 **대사로만** 있습니다. 전용 컷신·연출은 아트 단계.
- 주인공 사망 엔딩·포로·장례 장면의 등급 영향은 **외부 확인 사항**입니다 (문서로 단정하지 않음).
- 계급 체계(소위~대령)를 그대로 쓸지, 진급·훈장을 프로필에 따로 기록할지 (지금은 클리어 기록에서 계산).
