# 2026-12-22 적기 발견→격추 UI 고치기 (D-79)

## 요청

D-78 검토([2026-12-21 작업 정리](2026-12-21_zoom_designate.md))에서 나온 불편 세 가지 → 대장 "고쳐줘".

1. 화면 밖 적 방향을 미니맵으로만 알 수 있음
2. 2~3 km 적 표지가 작아 사막·노을 배경에 묻힘
3. 격추 순간 가운데에 알림이 한꺼번에 겹침

## 바꾼 것

| 파일 | 내용 |
|---|---|
| `Source/FPG/UI/FPGHudCombat.cpp`, `FPGHudWidget.h` | ① 화면 밖 적 가까운 3기 가장자리 빨간 화살표 + 거리 (`FCombatView::OffEnemies`). 팀 레이더에 잡힌 적만, 6 km 안(드론 정찰 중이면 거리 무관), 록온 대상 제외 ② 적 꺾쇠 최소 26 px · 어두운 테두리 · 1.2 km 넘으면 가운데 점 · 거리 글자 밑 판 ③ 격추 뒤 2.6초 "적기 접근" 경보 판만 접기 |
| `Source/FPG/UI/FPGCombatFeed.cpp` | ③ 연속 격추 판 높이 112→90, 제목 54→44(5연속 이상 64→52), 부제 22→19, 격추·도움 띠 간격 30→12 |
| `Config/DataTables/DT_CombatTuning.csv` | `HUD_ENEMY_ARROW_RANGE_M 6000` · `HUD_ENEMY_ARROW_COUNT 3` |
| `Source/FPG/Gameplay/FPGMatchDirector.cpp` | `-HudShot` 에 `HUD_06F_OFFSCREEN_ARROW` (오른쪽 뒤 0.9 km 표적) |

화살표 고리: 위협(가장자리에서 70 px) · 록온 대상(110) · 일반 적(160) — 서로 안 겹침.

## 확인

- PC 빌드 통과, 데이터 검사 통과, 자동화 테스트 56개 통과
- `Tools/run_match.ps1 -HudShot -Map MAP_KENYA` → `SourceArt/HudUi79/OFFSCREEN_ARROW.png` (오른쪽 가장자리 "903 m")
- `Tools/run_match.ps1 -Team -Hive -Map MAP_KENYA -RoundTime 120 -RoundsToWin 1` 완주(HIVE 팀마다 1기, BLUE 1:0)
- 격추 순간 전후: `SourceArt/HudUi79/KILL_MOMENT_BEFORE.png` → `KILL_MOMENT_AFTER.png` — 방위 숫자 칸 가림 없어짐, 격추 띠가 판 밑에 붙어 조준점 둘레가 비고, "적기 접근" 판이 안 뜸. 2.9 km 적 표지에 가운데 점·거리 판

## 남은 것

- 대장 직접 플레이: 화살표 3기·6 km, 크기, 격추 띠까지 판에 합칠지
