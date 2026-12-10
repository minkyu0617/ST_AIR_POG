# 작업 정리 — 전체 지도(M) · 팀 신호(핑 + 신호 휠) (D-50)

| 항목 | 내용 |
|---|---|
| 날짜 | 2026-12-08 |
| 요청 | M키 전체 지도(레이더로 잡히는 것 전부) → 핑 → LoL 처럼 팀원 신호 |
| 결정 기록 | [14 D-50](../14_open_questions.md) |
| 브랜치 | `claude/fullmap-m-key` (워크트리 `.claude/worktrees/fullmap`) |

## 한 일
- `UI/FPGFullMapWidget.*` — M 토글 전체 지도: 미니맵 레이더 표식 재사용, 공역 경계·경로·POI(고도)·랜드마크, 팀 레이더 범위, 아군 목록, 신호 범례, 휠 확대·드래그 이동, 중앙 30% 옅게, 피격 시 자동 닫힘
- `Gameplay/FPGSignals.*` — 신호 서브시스템 (핑·공격·위험·이동 중·지원 요청, 도배 제한, 팀 공유, 아군 봇 2명 반응)
- `FPGBotPilotComponent` — `SetSignalOrder`, 목표 "신호 대응"
- `FPGHudWidget` — 화면 마커·화면 밖 화살표·미니맵 신호·알림 줄·비행 중 G 휠
- `FPGHUD` / `FPGPlayerController` — M · G · D-패드 · ESC, 개발용 `-FPGMapShot` 촬영
- `UI/FPGHudPaint.h` · `UI/FPGSignalPaint.h` — 공용 그리기
- `DT_CombatTuning.csv` `SIGNAL_*` 14행, 문서 03·05·09·14·FPG.md, `run_match.ps1`/`run_scenario.ps1 -MapShot`

## 확인 상태
- 데이터 검사 통과 (`Tools/validate_data.py`)
- C++ 빌드 성공 (FPGEditor Win64 Development)
- 자동 경기 `-MapShot` 3종 통과: 신호 공격·핑·지원 → 지도 열기 → 위험·이동 → 휠 → 닫기, 단계마다 화면 캡처(FPG_MAP_1~5)

  | 시험 | 보이는 신호 | 레이더 표식 | 신호 대응 봇 | 끝 |
  |---|---|---|---|---|
  | 팀전 서울 (`run_match.ps1 -Team -MapShot -Map MAP_SEOUL`) | 3 (1인 3개 제한) | 10 | 9명 중 3 → 4초 뒤 1 | 지도 닫힘 |
  | 팀전 우주 (`-Map MAP_SPACE`) | 3 | 10 | 9명 중 3 → 4초 뒤 1 | 지도 닫힘 |
  | 시나리오 SC_A1_M1 (`run_scenario.ps1 -MapShot -God`) | 3 | 3 | 1명 중 1 | 임무 PASS (64.4초) |

- 캡처를 보고 고친 것: 지도 좌우 패널·도움말 띠가 반투명이라 아래 비행 HUD(고도 상자·부스트 막대)가 비쳐 겹쳐 보임 → 불투명(0.94)으로
- ⚠️ 사람이 직접 키보드·마우스로 해 본 적은 없음 (자동 시험은 코드로 신호를 보냄)
- 병합: `claude/fullmap-m-key` → `main`, 워크트리 삭제

## 남은 과제
- [ ] 직접 해 보고 지도 크기·휠 감도·봇 반응(2명·15초) 조정
- [ ] Auto-level 보조, 게임패드 지도 커서, 지도 배경 그림, 개인전 레이더 표식
