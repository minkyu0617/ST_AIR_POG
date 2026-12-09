# 2026-12-09 · 속도·고도를 상단 수치로 (D-55)

## 요청
대장: "속도계랑 고도계를 상단에 비행거리 양옆으로 표현해줘. 예시로 보낸 이미지 처럼 수치만 표기하면 돼." (예시: 왼쪽 `SPD 648 km/h`, 오른쪽 `3,500 m ALT`)

## 한 일
- D-51 세로 속도·고도 테이프(눈금·현재값 상자)를 없앰
- 상단 가운데 판 양옆에 **수치만**
  - 왼쪽: `속도` + 큰 숫자, 아래 `km/h`
  - 오른쪽: 큰 숫자 + `m`, 아래 `고도`
  - 판 가장자리에서 30px, 큰 숫자 52px
- 가운데 판은 모드마다 폭이 달라서 반폭을 받게 함: 개인전 비행 거리 판 220 · 시나리오 미션 목표 230 · 팀전 점수판 370 (`SetDistancePanelVisible(false, 반폭)`)
- 부스트 줄은 속도 아래로 옮기고 폭을 170px 로 줄임. 키 이름(`Left Ctrl`)은 "부스트" 바로 뒤
- 승강률(수평 / ∧ N m/s)은 고도 아래
- 부스트 중 속도 숫자 파랑, 150 m 아래 고도 숫자 빨강 깜빡임은 그대로
- 라벨은 한국어(속도/고도) 유지 — 예시의 SPD/ALT 로 바꿀지는 미결정

## 바뀐 파일
| 파일 | 내용 |
|---|---|
| `Source/FPG/UI/FPGHudWidget.cpp` | `PaintGaugeTapes` 를 상단 수치로 다시 씀, `DrawTape`·테이프 상수 삭제, 아군 카드 폭 기준을 중앙 60% 경계로 |
| `Source/FPG/UI/FPGHudWidget.h` | `TopCenterHalfWidth`, `SetDistancePanelVisible(bVisible, 반폭)` |
| `Source/FPG/UI/FPGHUD.cpp` | 팀전 370 · 시나리오 230 |
| `docs/09` §9.4 · `docs/14` D-55 · `FPG.md` §1·§5 | 기록 |

## 확인
- 빌드 성공
- 자동 촬영: 아이템전 `run_match.ps1 -HudShot -Map MAP_KENYA`, 팀전 `run_match.ps1 -Team -Map MAP_SEOUL`, 시나리오 `run_scenario.ps1 -Missions SC_A1_M1 -God` — 세 모드 모두 숫자가 가운데 판 양옆에 붙고 다른 판과 안 겹침

## 겪은 문제
- 팀전 첫 촬영에서 부스트 줄 앞의 `Left Ctrl` 이 왼쪽 위 역할 판(정찰 · SENTINEL)과 겹침 → 부스트 줄을 170px 로 좁히고 키 이름을 "부스트" 뒤로 옮겨 해결

## 아직
- 사람이 직접 해 본 적 없음, 1600×900 창만
- 라벨 영어/한국어, 21:9·Steam Deck 배치
