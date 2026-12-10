# 2026-12-08 · 인게임 HUD 왼쪽 아군 현황 (D-53)

## 요청
대장: "롤처럼 왼쪽에 팀원들의 상태가 표기되게 해줘." (D-51 계기형 HUD 이어서)

## 한 일
- **아군 카드** — 화면 왼쪽 가장자리, 세로 목록. 카드 한 장 214×54px (1080p 기준)
  - 역할 칸: 팀전은 `DT_TeamRole` 의 `Short`·`Color` (암살·폭격·선봉·요격·정찰), 시나리오 윙맨은 이름 앞글자 + 아군 팀 색
  - 콜사인, 나와의 거리 (1 km 아래는 m)
  - HP 막대 — 체력 컴포넌트 손상 단계(정상/손상/심각)를 그대로 써서 내 HP 막대와 같은 색 기준
  - 격추: 칸 회색 + 빨간 X + "격추", 판 옅게
  - 관전 중인 아군은 금색 테두리, 심각 손상은 붉은 테두리 깜빡임
  - 머리글 "아군 3/4" (살아 있는 수 / 전체)
- **자리** — 속도 테이프 바깥(x 48~262), 세로 가운데보다 60px 위 (y 약 360~600). 아래 신호 알림(최대 4줄, 위 끝 약 617px)·미니맵, 위 역할 판·알림과 안 겹침. 좁은 화면이면 카드 폭을 150px 까지 줄임
- **데이터** — 팀전 `UFPGTeamHudWidget::FeedMinimap` 과 시나리오 `UFPGScenarioHudWidget::FeedMinimap` 이 매 틱 `UFPGHudWidget::SetTeamRoster` 로 넣음. 시나리오는 격추된 윙맨도 칸을 남기려고 `AFPGScenarioDirector::GetAllies` 를 새로 만듦 (기존 `GetMarks` 는 살아 있는 기체만)
- 아이템전(개인전)은 넣는 쪽이 없어 표시 안 됨

## 바뀐 파일
| 파일 | 내용 |
|---|---|
| `Source/FPG/UI/FPGHudWidget.h/.cpp` | `FFPGHudMate`, `SetTeamRoster`, `FillMateFromPawn`, `PaintRoster` |
| `Source/FPG/UI/FPGTeamScreens.cpp` | 팀원 4명 → 아군 카드 (역할 약칭·색, 관전 대상 강조) |
| `Source/FPG/UI/FPGScenarioScreens.cpp` | 윙맨 → 아군 카드 |
| `Source/FPG/Gameplay/FPGScenarioDirector.h/.cpp` | `GetAllies` (격추 포함 윙맨 목록) |
| `docs/09_ui_ux_flow.md` §9.4 · `docs/14` D-53 · `FPG.md` §1·§5 | 기록 |

## 겪은 문제
- **첫 촬영에 카드가 안 보임** — "0.5초 넘게 안 들어오면 숨김" 을 실제 시간으로 쟀는데, 촬영 직전 멈칫한 프레임(셰이더 컴파일 등)에서 0.5초를 넘겨 숨겨짐. 실제 시간 대신 **프레임 수(10프레임)** 로 바꿔 해결
- 머리글 "4 / 4" 를 카드 오른쪽 끝에 두니 속도 테이프 제목과 붙어 보임 → "아군 4/4" 로 왼쪽에 모음

## 확인
- 빌드 성공 (UE 5.8, FPGEditor Win64 Development)
- `Tools/run_match.ps1 -Team -Map MAP_SEOUL -RoundTime 30 -RoundsToWin 1` — 출격 화면(4명 · 역할 칸·거리·HP), 관전 화면(관전 대상 금색 테두리)
- `Tools/run_scenario.ps1 -Missions SC_A1_M1 -God` — 윙맨 HALO 1명, PASS
- ⚠️ **격추된 칸은 화면으로 아직 못 봄** (자동 촬영 시점에 죽은 아군이 없음) · 사람이 직접 해 본 적 없음 · 1600×900 창만

## 다음
- 직접 해 보고 카드 크기·위치·정보 조정
- 조종사 얼굴 초상화 (인물 시안 D-45 확정 뒤), 아군 무기·부활 대기 표시, 적 팀 현황 여부 (D-53 미결정)
