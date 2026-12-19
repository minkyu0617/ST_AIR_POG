# 2026-12-19 드론 운용 전투기 HIVE — 드론 3기 · 기총 · 정찰 · 자폭 (D-76)

## 요청

> 전투기 하나를 추가하고 싶어. 드론을 3개 출격시킬 수 있고 각 드론을 통해 상대를 기총공격 및 정찰 할 수 있고,
> 자폭 기능이 있어서 강한 폭발을 일으킬 수 있어.

## 한 것

### 1. 새 기체 `AIRCRAFT_HIVE` (표시 이름 HIVE)

| 항목 | 값 |
|---|---|
| 스탯 (합 100, P8) | 속도 16 · 기동 18 · 내구 18 · 화력 26 · 탐지 22 |
| 등급 · 해금 · 가격 | Upper · 레벨 26 · 580 |
| 특성 | `DRONE_CARRIER` — 무기점·격납고 설명 "드론 3기 (기총 · 정찰 · 자폭)" |
| 외형 | 🟡 절차 생성 몸체(`FPGAircraftBody` ShapeFor, 쌍수직꼬리, 회청색 + 민트 포인트). Blender FBX 는 아직 없음 |

스탯은 기체 자체가 약한 대신(속도·기동 낮음) 드론이 화력·탐지를 보태는 구조입니다.

### 2. 드론 3기 (`AFPGWingDrone`, `UFPGDroneCarrierComponent`)

- HIVE 로 출격하면 **3기가 바로** 기체 아래·뒤에서 나와 따라붙음. 격추·자폭으로 잃은 드론은 **20초마다 1기씩** 다시 만들어짐.
- 모양: 작은 무미익(날개만 있는) 무인기 — 회색 몸통, 빨간 센서, 하늘색 항법등, 주황 엔진 불빛.
- **명령 3가지 — `X` 로 차례로 바꿈 (호위 → 공격 → 정찰)**

| 명령 | 위치 | 기총 | 정찰 |
|---|---|---|---|
| **호위** (기본) | 내 기체 뒤 70 m 고리 대형 | 600 m 안의 보이는 적을 알아서 쏨 | 드론 주변 1500 m |
| **공격** | 표적 주위 250 m 를 돌며 | 표적을 계속 쏨 | 1500 m |
| **정찰** | 내 앞 1600 m 에 부채꼴(폭 900 m, 150 m 위) | 안 쏨 | **2400 m** (×1.6) |

- 공격 표적: 내 록온 표적 → 록온 후보 → 기수 앞 35° 안 가장 가까운 적 → 3 km 안 가장 가까운 적 순. 0.5초마다 다시 고르고, 내 기체에서 4.5 km 넘게 떨어지면 돌아옴.
- **기총**: 1발 2 피해 · 0.25초 간격(드론 1기 초당 8, 3기 24) · 사거리 600 m · 탄 퍼짐 1.5° · 예측 사격.
  아군 오사 없음(기존 `DealDamage` 규칙). 킬 피드 무기 이름 "드론 기총".
- **정찰**: 드론 주변 적은 **우리 팀 레이더에 표시**(2초 유지) — 팀 지도·미니맵·화면 적 표지에 나오고,
  미니맵에는 빨간 마름모 + 깜빡이는 고리로 따로 표시. 반쯤 숨는 스텔스(뱅가드)는 드러나고,
  **완전 스텔스(레이스)는 드론으로도 안 보임**(D-40 규칙 유지). 드론이 본 스텔스 적은 록온 거리 절반 감소도 풀림.
- **자폭 — `Z`**: 준비된 드론 1기가 표적(공격 표적 → 록온 표적 → 앞쪽 2.5 km 안 적)으로 돌진.
  최고 600 m/s, 초당 100° 회전, 표적에게 록온 경고가 뜸. 30 m 안에 들어오거나 지형에 부딪치거나 8초가 지나면 폭발.
  **폭발 반경 120 m · 가운데 55 피해 → 가장자리 50%(27.5)**, 반경 안 적 드론도 함께 파괴. 킬 피드 무기 이름 "드론 자폭".
  표적이 플레어를 쓰면 유도를 잃고 앞으로 날아가다 8초 뒤 터짐.

### 3. 막는 방법 (카운터)

- 드론 체력 30 — **기총으로 쏘아 떨어뜨릴 수 있음**(탄 줄 위에서 기체보다 가까운 드론이 맞음).
- **EMP** 반경 안 드론은 바로 추락.
- 자폭 돌진은 **플레어**로 따돌림.
- 정찰은 완전 스텔스를 못 봄.

### 4. 봇

봇·자동 조종 HIVE 는 자기 적을 공격 명령으로 두고, 1.2 km 안에 들어오면 8초에 한 번 자폭. 팀전·챌린지 봇이 무작위 기체를 고르므로 HIVE 도 나옵니다.

### 5. 화면

- 미니맵 오른쪽 위 **DRONE 판**: 명령 이름(호위/공격/정찰), 드론 칸 3개(준비 민트 · 돌진 주황 · 빈 칸은 재생산 진행 막대), "[X] 명령 [Z] 자폭".
  명령을 바꾸면 2.5초 동안 위에 알림 문구.
- 미니맵에 내 드론(민트 네모, 돌진 중 주황), 드론이 찾은 적(빨간 마름모).
- 일시정지 조작 목록·설정 키 목록에 X·Z 줄.

### 6. 수치 — `DT_CombatTuning WING_DRONE_*` 33행 (P5, 재컴파일 없이 조정)

`COUNT 3 · HP 30 · REBUILD_SEC 20 · SPEED_MPS 500 · GUN_DAMAGE 2 · GUN_INTERVAL_SEC 0.25 · GUN_RANGE_M 600 ·
RECON_RANGE_M 1500 · SCOUT_RANGE_MULT 1.6 · SPOT_HOLD_SEC 2 · STRIKE_RANGE_M 2500 · STRIKE_SPEED_MPS 600 ·
STRIKE_MAX_SEC 8 · BLAST_DAMAGE 55 · BLAST_RADIUS_M 120 · BLAST_EDGE_RATIO 0.5 · BOT_STRIKE_RANGE_M 1200 · BOT_STRIKE_GAP_SEC 8` 외.

## 파일

- 새 파일: `Source/FPG/Gameplay/FPGDroneCarrier.h/.cpp`
- 기체: `DT_Aircraft.csv`(HIVE 행), `FPGAircraftBody.cpp`(모양), `FPGAircraftPawn`(컴포넌트·키·부활 초기화), `FPGInputHandler.h`(X·Z)
- 전투: `FPGLoadoutComponent.cpp`(기총·EMP 가 드론을 맞힘, 스텔스 록온), `FPGTeamMatchDirector.cpp`(팀 레이더), `FPGBotPilotComponent`(`GetEnemy`)
- 화면: `FPGHudWidget`(DRONE 판·미니맵), `FPGHudCombat.cpp`(적 표지), `FPGMatchScreens.cpp`·`FPGMenuWidget.cpp`(키 목록·특성 문구), `FPGItemVisuals.cpp`(드론 모양·무기 이름)
- 테스트: 실험실 항목 `25_DRONE_CARRIER`(`FPGMatchDirector.cpp`), `FPGItemRulesTest` 특성 목록, `run_match.ps1 -Aircraft`

## 확인 방법 (로컬 PC)

```powershell
.\Tools\run_tests.ps1
.\Tools\run_match.ps1                                  # 실험실 25_DRONE_CARRIER: 공격 기총 피해 > 0, 3기, 정찰 표시, 자폭 피해 ≥ 40, 남은 드론 2
.\Tools\run_match.ps1 -Aircraft AIRCRAFT_HIVE -NoLab   # HIVE 로 아이템전 한 판
```

직접 해 볼 때: 레벨 26 전에는 잠겨 있으니 콘솔 `FPGChangeAircraft AIRCRAFT_HIVE`. `-game` 실행에는 `-LiveCoding=false`.

## 한계 · 남은 것

- 패드 버튼 없음(남는 버튼이 없어 키보드 X·Z 만) — 배치 정해야 함
- 전용 3D 모델·드론 발사 소리·자폭 경고음 없음(기존 폭발음 사용)
- 온라인(M3) 복제 없음 — 지금은 이 PC 에서만 계산
- 관전·리플레이 화면에는 드론이 안 나옴(리플레이는 궤적만 기록)

## 로컬 확인 (12-19, 대장 PC)

- 빌드: 처음엔 실패 — `AFPGWingDrone::GetVelocity` 가 `AActor::GetVelocity`(virtual, `FVector` 반환)와 반환 형식이 달라 C2555. 나머지 오류(반복자 `!=`·`SpawnActor`·`MoveTemp`)는 모두 이 하나에서 이어진 것. `virtual FVector GetVelocity() const override` 로 바꿔 통과.
- `run_tests.ps1`: 데이터 검증 통과 · 자동화 테스트 56개 전부 통과.
- 실험실 25 첫 실행 실패 — 자폭 드론이 표적 둘레를 맴돌기만 함(자폭 피해 0·남은 드론 3). 원인: 공격 모드 궤도 반경 250 m 가 돌입 회전 반경(600 m/s ÷ 100°/s ≈ 340 m)보다 작아 표적이 회전 원 안에 들어감. **종말 유도** 추가 — 표적 400 m 안이면 회전 ×5, 기수에서 비낀 만큼 최저 40 % 까지 감속(`WING_DRONE_STRIKE_TERMINAL_M`·`_TURN_MULT`·`_MIN_SPEED_RATIO`, DT_CombatTuning).
- 고친 뒤 실험실 25/25 통과 — 25: 출격 3기 · 2초 기총 피해 28 · 정찰 됨 · 자폭 피해 49 · 남은 드론 2.
