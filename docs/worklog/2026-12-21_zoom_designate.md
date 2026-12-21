# 2026-12-21 우클릭 줌 지정 사격 (D-78) · HIVE 포함 5:5 시험 · 발견→격추 UI 검토

## 요청

- "오른쪽 마우스 클릭으로 줌으로 확대해 보는 기능도 넣어줘. 줌 상태에서 타겟을 지정해 미사일 발사할 수 있도록 하고 싶어."
- "작업이 끝나면 HIVE까지 포함해서 5:5 봇 대전으로 테스트 해줘."
- "사용자 입장에서 상대 전투기를 발견하고 격추하기에 편한 UI인지 검토가 필요해."

## 먼저 확인한 것

- 우클릭 조준경은 D-54 에 이미 있음 (`AFPGAircraftPawn` 에서 우클릭/R3 누르고 있으면 `UFPGLoadoutComponent::SetAiming`). 우클릭은 이 조준경과 지도(M) 열린 때의 핑에만 쓰여 바꿀 충돌 없음.
- 줌은 시야 60°(기본 95° 대비 ×1.6)로 약했고, 록온은 줌과 상관없이 기수 30° 원뿔·0.8초·무기 사거리만.

## 바꾼 것

| 파일 | 내용 |
|---|---|
| `Config/DataTables/DT_CombatTuning.csv` | `AIM_FOV_DEG` 60→40 (×3.0). 새 행 `AIM_LOCK_CONE_DEG 14` · `AIM_LOCK_RANGE_MULT 1.3` · `AIM_LOCK_ACQUIRE_SEC 0.5` · `AIM_DESIGNATE_CONE_DEG 70` |
| `Source/FPG/Gameplay/FPGLoadoutComponent.*` | `TickLock` — 줌이면 좁은 원뿔·긴 거리·짧은 록온 시간, 조준점 가까운 적 우선(`FindLockTargetIn`), 조여드는 대상 유지. 줌으로 LOCK 하면 `bZoomDesignated` — 줌을 풀어도 70° 안이면 유지. 공통 조건을 `CanLock` 으로 뺌(팀 탐지·스텔스 거리·드론 정찰·플레어·연막). 미사일 비행 거리 = max(사거리, 록온 거리) |
| `Source/FPG/UI/FPGHudCombat.cpp`, `FPGHudWidget.h` | 조준경 문구 "조준 ×3.0 · 줌 록온 2.0 km까지", 조준경 안 아래 안내 판, LOCK 옆 "지정" 꼬리표·바깥 원. WARNING 판이 떠 있으면 "탐색 · 남은 탄" 숨김 |
| `Source/FPG/Gameplay/FPGMatchDirector.cpp` | `-HudShot` 에 6B~6E 촬영 추가 (1.8 km 표적: 줌 추적 → 지정 → 줌 풀고 유지 → 발사) |
| `Source/FPG/Gameplay/FPGTeamMatchDirector.cpp`, `Tools/run_match.ps1` | 시험용 `-FPGTeamHive` / `-Hive` — 팀마다 봇 1기를 HIVE 로 |

## 조작

1. 유도 미사일 칸 선택 (Q 또는 숫자)
2. 우클릭 누르고 있기 → ×3.0 줌, 조준경 안에 적을 조준점 가까이
3. 0.5초 붙잡으면 LOCK + "지정"
4. 좌클릭 발사. 줌을 풀어도 기수 70° 안이면 LOCK 유지 — 시야를 넓혀 회피 기동하면서 쏠 수 있음

## 확인

- PC 빌드 통과, 데이터 검사 통과, 자동화 테스트 56개 통과
- `Tools/run_match.ps1 -HudShot -Map MAP_KENYA` — 사진 `SourceArt/ZoomLock/06B~06E`
- `Tools/run_match.ps1 -Team -Hive -Map MAP_KENYA -RoundTime 120 -RoundsToWin 1`

```
결과: RED 0 : 1 BLUE (치른 판 2 · 무승부 1)
PILOT   RED  FALCON  딜 234 처치 2 격추당함 2  ← 나(자동 조종)
BOT-101 BLUE HIVE    딜 305 처치 3 격추당함 1
BOT-102 RED  HIVE    딜  93 처치 1 격추당함 0
```

  HIVE 두 기 모두 끝까지 참가·교전, 오류 없이 결과 화면·스탯까지 진행. 사진 `SourceArt/ZoomLock/TEAM_HIVE_KILLFEED.png`

## 적기 발견 → 격추 UI 검토 (5:5 촬영 기준)

잘 되는 것
- 적 표지(빨간 꺾쇠 + 거리)가 3 km 까지 나오고, 기총 사선이 맞으면 금색으로 바뀌어 "지금 쏘면 맞는다"가 바로 보임
- 단계 록온(탐색 원 → 추적 % → LOCK → 명중까지 n초)과 소리로 쏠 때가 분명함. 이번 줌 지정으로 먼 적도 고를 수 있게 됨
- 미니맵 4 km 에 탐지된 적이 보임

불편한 것 (우선순위 순)
1. **화면 밖 적을 찾기 어려움** — 가장자리 화살표가 록온 대상에게만 나옴. 미니맵을 봐야 방향을 앎. → 가장 가까운 적 1~3기의 화면 가장자리 화살표(거리 포함) 추천
2. **먼 적 표지가 작음** — 2~3 km 적 꺾쇠가 최소 18 px 라 사막·노을 배경에서 잘 안 보임. → 최소 크기 키우기 또는 먼 적에 작은 점 + 거리
3. **격추 순간 가운데가 겹침** — FIRST SPLASH 판, 격추 띠, 피해 숫자, 폭발, WARNING 판이 한꺼번에 떠 조준점 주변이 가려짐. → 연속 격추 판을 위로 올리거나 짧게
4. (고침) WARNING 판이 "탐색 · 남은 탄" 글자를 덮음 → 경보 중 숨김

## 남은 것

- 대장 직접 플레이: 줌 배율·×1.3·0.5초 세기, 패드 R3 누르고 있기 편한지
- 위 검토 1~3 진행 여부
- 줌 중 마우스 휠 배율 단계 (요청 없음, 필요하면)
