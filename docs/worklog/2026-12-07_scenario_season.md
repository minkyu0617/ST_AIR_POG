# 작업 정리 — 시나리오 표기 "막 · 미션" → Season · Episode (D-47)

> 2026-12-07 · 사용자 요청 → D-47 ([14](../14_open_questions.md)) · 기획 [19](../19_scenario_mode.md) · 대본 [20](../20_scenario_screenplay.md)
> 앞 작업: [영화식 연출 (D-46)](2026-12-07_scenario_cinema.md)

## 요청

> 1막이라고 하지말고 영어로 Season 1, Episode 1 이런 식으로 표현해줘.

## 무엇을 바꿨나

| 어디 | 전 | 후 |
|---|---|---|
| 홈 시나리오 페이지 머리말 | 3막 13미션 · 클리어 0 / 13 | Season 1~3 · 13 Episodes · 클리어 0 / 13 — 앞 에피소드를 깨면 다음 에피소드가 열립니다 |
| 미션 목록 묶음 제목 | 1막 · 두 날개 | Season 1 · 두 날개 |
| 브리핑 · 도입 제목 카드 | 1막 · 1 · 서울 | Season 1, Episode 1 · 서울 |
| 카운트다운 부제 | 1막 · 비행 훈련 — … | Season 1, Episode 1 · 비행 훈련 — … |
| 결과 화면 | 1막 완료 — 다음: 2막 「침공」 / 다음 미션 | Season 1 완료 — 다음: Season 2 「침공」 / 다음 에피소드 |
| 지원 부대 선택 카드 | 1막의 적 | Season 1 의 적 |
| 왼쪽 메뉴 설명 | 주인공 잭 · 3막 13미션 | 주인공 잭 · 13 Episodes (칸이 좁아 Season 수는 뺌) |
| 해설 자막 (`DT_ScenarioLine` 3줄) | 1막 — 두 날개 | Season 1 — 두 날개 |
| 부대 설명 (`DT_ScenarioFaction`) | 고르면 1막의 적은 … | 고르면 Season 1 의 적은 … |
| 대본 docs/20 (생성기) | # 1막 — … / ## 미션 1. … | # Season 1 — … / ## Season 1, Episode 1. … |
| 문서 19 · 21 · FPG.md | N막 M미션 | Season N, Episode M |

바꾸지 않은 것: 데이터 열 이름(`Act`·`Order`), 미션 ID(`SC_A1_M1`), 코드 이름, 지난 결정 기록(D-42~D-46)의 "막" 표기.

## 확인

로컬 PC, 2026-12-07.

- ✅ **빌드** · **데이터 검사** 전 규칙 통과 · **자동화 테스트 42개** 통과.
- ✅ **홈 화면 촬영** `-FPGMenuShot` — 시나리오 페이지 머리말·Season 묶음 제목·"Season 1, Episode 1 · 서울 · 돌파" 확인 (`SourceArt/Scenario/Cinema/FPG_Home_15_scenario_season.png`).
- ✅ **자동 실행** `run_scenario.ps1 -Missions SC_A1_M1 -God -RealTime` — 제목 카드 "Season 1, Episode 1 · 서울", 해설 자막 "Season 1 — 두 날개" 확인.
- 왼쪽 메뉴 설명 "Season 3 · 13 Episodes" 가 칸을 넘쳐 "13 Episodes" 로 줄임 (다시 빌드만 하고 촬영은 안 함).
