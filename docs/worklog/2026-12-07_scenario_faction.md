# 작업 정리 — 시나리오 지원 부대 선택 HAWKS / EAGLES (D-44)

> 2026-12-07 · 사용자 요청 → D-44 ([14](../14_open_questions.md)) · 기획 [19](../19_scenario_mode.md) · 표 [17 §17.19](../17_data_schema.md)
> 앞 작업: [주인공 잭 개편 (D-43)](2026-12-07_scenario_jack.md)

## 요청

> 사용자가 시나리오 처음에 지원 부대를 선택하는게 나오고 HAWKS를 선택하면 적은 EAGLES, EAGLES를 선택하면 적은 HAWKS가 되게 해줘.

## 무엇을 했나

| 무엇 | 내용 |
|---|---|
| 선택 화면 | 홈 → 시나리오에 처음 들어가면 **지원 부대 선택** — HAWKS / EAGLES 카드 두 장 (부대 이름 · 진영 · 상징 새 · 설명 · "1막의 적 — 상대 부대"). 고르면 바로 미션 목록으로 |
| 다시 고르기 | 시나리오 페이지 제목 줄에 "소속 X · 라이벌 Y" 와 **[부대 변경]** 버튼 |
| 바뀌는 것 | 부대 이름(HAWKS ↔ EAGLES) · 무전 콜사인 앞부분(EAGLE 2 ↔ HAWK 2) · 진영(자유 연합 ↔ 북방 동맹) · 상징 새(매 ↔ 독수리) · 꼬리 엠블럼(SQ_HAWK ↔ SQ_EAGLE) · 이름 없는 적의 이름표 |
| 그대로인 것 | 인물·이야기 — 잭·제인·IRONSIDE 쪽이 늘 "우리 부대", RAVEN·GRIMM 쪽이 늘 "라이벌". 진행 기록·계급은 부대와 상관없이 하나 |
| 데이터 | 새 표 `DT_ScenarioFaction`(2행). 등장인물 `Faction` = `ALLY`·`RIVAL`·`ALLY_HQ`·`RIVAL_HQ`, ALLY·RIVAL 인물의 `Squadron` 은 비움. 대사·직함·요약의 부대 이름은 토큰(`{ALLY}` `{RIVAL}` `{ALLY_CS}` `{RIVAL_CS}` `{ALLY_NATION}` `{RIVAL_NATION}` `{ALLY_BIRD}` `{RIVAL_BIRD}`) |
| 규칙 | `FPGScenario::ResolveFactions` · `ApplyFactions` · `CastSquadron` — 진행자(무전 자막·적 이름표·엠블럼·카운트다운)와 홈 화면(요약·브리핑)이 같은 함수를 씀 |
| 세이브 | v6 `ScenarioFaction` — None 이면 선택 화면 |
| 검사 | 파이썬 E10 — 부대 표 2행·엠블럼·ASCII, 인물 Faction 값, **문구에 HAWK·EAGLE 을 직접 쓰면 실패**, 모르는 토큰. C++ `FPG.Scenario.Faction` — 고른 부대 ↔ 라이벌, 토큰 치환, 엠블럼, 대사에 부대 이름 하드코딩 없음 |
| 자동 실행 | `.\Tools\run_scenario.ps1 -Missions SC_A1_M3 -Faction EAGLES` (`-FPGScenarioFaction=EAGLES`) |
| 촬영 | `-FPGMenuShot` 16 `16_scenario_faction` · 17 `17_scenario_eagles` (세이브는 건드리지 않고 메모리에서만 바꿈) |
| 대본 | docs/20 은 HAWKS 를 고른 경우로 생성 (생성기가 토큰을 기본값으로 풂) |

## 확인

로컬 PC, 2026-12-07.

- ✅ **빌드** FPGEditor Win64 Development.
- ✅ **테스트** 데이터 검사 전 규칙 통과 (E10 부대 표·토큰 규칙 추가) · 자동화 **42개 전부 통과** (`FPG.Scenario.Faction` 추가).
- ✅ **EAGLES 로 자동 실행** `run_scenario.ps1 -Missions SC_A1_M3,SC_A2_M1 -Faction EAGLES -God` — 둘 다 성공. 보고서 "소속 EAGLES · 라이벌 HAWKS", 적 CIRCUIT 의 무전이 "HAWK 2, 침투 경로를 읽었다", 2막 "오늘부터 EAGLES 와 HAWKS 는 한 편대다", GRIMM 직함 "HAWKS 부대장" 으로 바뀌는 것 확인.
- ✅ **메뉴 촬영** `FPG_Home_16_scenario_faction`(선택 카드 두 장, 각각 "1막의 적") · `FPG_Home_17_scenario_eagles`(제목 줄 "소속 EAGLES · 라이벌 HAWKS", 제인 브리핑 "나는 EAGLES 1군 센티널"). 왼쪽 메뉴 설명이 "3막 12미션" 으로 남아 있던 것을 "주인공 잭 · 3막 13미션" 으로 고침.

## 남은 것

- 선택 카드에 부대 엠블럼 그림 넣기 (지금은 글자 카드).
- 부대마다 말투·브리핑을 다르게 할지, 진영 설정과 잭의 국적(미국인)을 맞출지 — D-44 미결정.
