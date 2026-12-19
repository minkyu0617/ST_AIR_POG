# Config/DataTables

밸런스 수치 원본입니다. **정본 스키마는 [`docs/17_data_schema.md`](../../docs/17_data_schema.md)** 이고, 이 폴더는 그것을 실제 파일로 배치한 것입니다.

> 🔴 **P5 — 밸런스 수치는 코드에 하드코딩하지 않습니다.** 새 수치가 필요하면 C++ 상수가 아니라 이 폴더에 열을 추가하십시오.
> 밸런싱은 출시 후 수백 번 반복되며, 매번 컴파일과 재패키징이 필요하면 밸런스 패치 주기가 주 단위가 되고 그동안 유저는 떠납니다.

## 파일 목록

| 파일 | 내용 | 근거 문서 |
|---|---|---|
| `DT_Aircraft.csv` | 기체 8종 | [07 §7.2](../../docs/07_progression_economy.md), [02 §2.2](../../docs/02_core_gameplay.md) |
| `DT_Flight.csv` | **기체 공통 비행 수치 20종** — `SimulateMove()`가 전부 참조 | [02 §2.2](../../docs/02_core_gameplay.md), [03 C-1](../../docs/03_controls_input_spec.md) |
| `DT_Health.csv` | **손상 상태 효과 7종** — HP 구간 임계값·비행 성능 배율 | [02 §2.5](../../docs/02_core_gameplay.md), [17 §17.4-c](../../docs/17_data_schema.md) |
| `DT_Item.csv` | 무기·아이템 16종 | [06](../../docs/06_combat_items.md) |
| `DT_Module.csv` | 부품 6종 | [07](../../docs/07_progression_economy.md) |
| `DT_Poi.csv` | 상점 POI 3종 | [05](../../docs/05_map_poi_minimap.md) |
| `DT_Map.csv` | 맵 8종 | [05](../../docs/05_map_poi_minimap.md) |
| `DT_Mode.csv` | 모드 규칙 5종 (출발 카운트다운 `CountdownSec` 포함, 5:5 팀전 열 `TeamSize·RoundsToWin·MaxRounds·SelectSec·IntermissionSec·StartItemCount` — D-37) | [04](../../docs/04_game_modes.md) |
| `DT_Economy.csv` | 세션 크레딧 획득량 | [07](../../docs/07_progression_economy.md) |
| `DT_Progression.csv` | XP 획득량 · 판당 Sky Coin (`SKYCOIN_MATCH_MIN/MAX`) | [07](../../docs/07_progression_economy.md) |
| `DT_LevelCurve.csv` | 레벨 곡선 30행 (총 88,340 XP) | [07](../../docs/07_progression_economy.md), [14 D-14](../../docs/14_open_questions.md) |
| `DT_ItemDropRate.csv` | 역전 보정 드롭률 | [06 §6.4](../../docs/06_combat_items.md) |
| `DT_Enemy.csv` | 싱글 적기 4종 | [04](../../docs/04_game_modes.md) |
| `DT_DifficultyScaling.csv` | 50km 이후 무한 스케일링 | [04](../../docs/04_game_modes.md) |
| `DT_Emblem.csv` | 부대 엠블럼 조각 — 틀 4 · 문양 6 · 색 14 (외형 전용) | [17 §17.16](../../docs/17_data_schema.md), [14 D-35](../../docs/14_open_questions.md) |
| `DT_Team.csv` | 팀전 팀 색 5팀 (행 순서 = 팀 번호) | [17 §17.16](../../docs/17_data_schema.md), [04](../../docs/04_game_modes.md) |
| `DT_Paint.csv` | 기체 도장 (첫 행 = 기본 도장, 모든 기체 공통, 외형 전용) | [17 §17.17](../../docs/17_data_schema.md), D-38 |
| `DT_Squadron.csv` | 시안 부대 4종 (매·독수리·번개·별) | [17 §17.16](../../docs/17_data_schema.md) |
| `DT_TeamRole.csv` | 팀전 역할 5종 — 탐지 반경·스텔스·골인 권한·역할 무기 (외형·스탯 무관) | [17 §17.18](../../docs/17_data_schema.md), [14 D-40](../../docs/14_open_questions.md) |

## 파일 규약

| 항목 | 규칙 |
|---|---|
| 인코딩 | **UTF-8, BOM 없음** |
| 줄바꿈 | **LF** (`.gitattributes`가 강제) |
| 첫 행 | **반드시 헤더.** 주석 행을 앞에 두지 마십시오 — 아래 참조 |
| ID 형식 | 대문자 스네이크 (`AIRCRAFT_FALCON`) |
| 표시 문자열 | **넣지 않습니다.** `NameKey`만 두고 실제 문구는 문자열 테이블에서 |
| LFS | **넣지 않습니다.** diff를 읽어야 리뷰가 가능합니다 |

### ⚠️ 주석 행에 대하여

`docs/17 §17.1`은 "`#`으로 시작하는 행은 무시"를 규약으로 정하고 있지만, **이 폴더의 CSV에는 `#` 주석 행을 넣지 않았습니다.** 언리얼 내장 DataTable CSV 임포터는 첫 행을 무조건 헤더로 읽기 때문에, 선행 `#` 행이 있으면 임포트가 깨집니다.

`docs/17`의 코드 블록 첫 줄에 있는 `# DT_Aircraft.csv` 같은 표기는 **문서에서 파일 이름을 알려주는 라벨**이지 파일 내용이 아닙니다.

→ `#` 주석을 실제로 지원하려면 커스텀 로더가 필요합니다. `ValidateAll()` 구현 시 결정하십시오.

## ✅ 해결된 공백

### `DT_LevelCurve.csv` — 30행 완성 (2026-08-11, D-14)

배치 시점에는 8개 표본만 있었고 `RequiredXP`와 `CumulativeXP`가 **서로 모순**이었습니다. `RequiredXP` 앵커 7개를 고정하고 나머지를 보간한 뒤 누적을 전량 재계산했습니다. → [14 D-14](../../docs/14_open_questions.md)

| 구간 | 평균 XP/레벨 | 총량 대비 |
|---|---|---|
| 초반 L2~L10 | 941 | 9.6% |
| 중반 L11~L20 | 2,775 | 31.4% |
| 후반 L21~L30 | 5,212 | 59.0% |

총 **88,340 XP** ≈ 40~44시간(추정). **M1 텔레메트리로 교정 필요** — 교정 시 곡선이 아니라 `DT_Progression`의 획득량을 조정하십시오.

`UnlockLevel=0`은 "기본 제공"을 뜻하므로 곡선에 없는 것이 정상입니다 — **V8 구현 시 0을 예외 처리**하십시오.

## 🔴 채워야 할 공백 (M0 작업)

배치하면서 확인된 것입니다. **코드 작성 전에 메우십시오.**

### 1. `DT_Aircraft.csv` — 에셋 경로 열이 비어 있음

`docs/17 §17.3`의 열 정의에는 `DescKey` / `MeshPath` / `IconPath`가 있으나 예시 CSV에는 빠져 있었습니다. **열은 추가하고 값은 비워 뒀습니다** — 에셋이 아직 없기 때문입니다(M0 시점 코드 0줄).

→ **V4 검증은 "값이 비어 있지 않으면 존재해야 한다"로 구현하십시오.** "무조건 존재해야 한다"로 만들면 M1 내내 빌드가 실패합니다. 에셋이 들어오는 M2에 규칙을 강화하십시오.

### 2. `DT_Mode.csv` — `SingleEndurance`의 `RespawnDelay=0`

`Lives=1`이라 부활이 없어 무의미한 값입니다. D-06(레이스 격추 시 5초 후 체크포인트 부활)이 확정되면 `SpeedSolo`/`SpeedTeam`의 `RespawnDelay=5.0`과 정합성을 확인하십시오.

## 검증

**CSV를 고쳤으면 커밋 전에 이걸 돌리십시오.**

```bash
py Tools/validate_data.py
```

(Linux/macOS 및 CI에서는 `python Tools/validate_data.py`)

[`Tools/validate_data.py`](../../Tools/validate_data.py)는 C++ `ValidateAll()`의 **선행 구현**입니다. 엔진 프로젝트가 없는 지금 단계에서 데이터 오류를 잡는 유일한 안전망이며, [GitHub Actions](../../.github/workflows/validate-data.yml)에서 `Config/DataTables/**` 변경 시 자동 실행됩니다. 실패하면 종료 코드 1을 반환합니다.

### 현재 검사 중인 규칙

| 규칙 | 내용 | 출처 |
|---|---|---|
| **V1** | 표 안에서 `Id` 유일 | docs/17 §17.14 |
| **V2** | 기체 스탯 5개 합 = 100 | 〃 (P8 — P2W 방지의 기계적 방어선) |
| **V5** | `DT_Map.SupportedModes` → `DT_Mode` 참조 | 〃 |
| **V6** | 드롭률 각 행 합 = 100 | 〃 |
| **V8** | `UnlockLevel` → `DT_LevelCurve` 참조 (`0`=기본 제공 예외) | 〃 |
| **V9** | `MinSpeed < MaxSpeed < BoostSpeed` | 〃 |
| **V10** | `Category=RaceOnly` ↔ `ModeMask=SpeedOnly` 정합 | 〃 (**대리 검사** — 아래 참조) |
| **T0** | 표 12종이 전부 존재 | 추가 |
| **F1** | UTF-8 BOM 없음 | 추가 |
| **C1** | `#` 주석 행 없음 (언리얼 임포터 호환) | 추가 |
| **E1** | 열거형 값이 §17.2 정의 안 | 추가 |
| **E2** | 레벨 곡선 정합성 (레벨 연속·단조 증가·누적 일치) | 추가 (D-14 재발 방지) |
| **E4** | `DT_Flight`의 키가 `SimulateMove()`가 읽는 것과 정확히 일치 | 추가 (아래 참조) |
| **E5** | `DT_Health`의 키 일치 + 손상/심각 임계값 순서 | 추가 |
| **E3** | 음수가 오면 안 되는 열의 부호 | 추가 |

### 아직 못 하는 것

| 규칙 | 필요한 것 |
|---|---|
| **V3** | `EffectClass`/`AbilityClass`/`BehaviorTree` 경로 — `Content/` (M2) |
| **V4** | `MeshPath`/`IconPath`/`PreviewPath` 에셋 — 에셋 (M2) |
| **V7** | `NameKey` 4개 언어 — `Localization/` (M2) |

스크립트는 이 셋을 `[보류]`로 명시 출력합니다. **조용히 건너뛰지 않습니다** — 잊고 넘어가는 것이 가장 위험하기 때문입니다.

### 설계 메모

- **V10은 대리 검사입니다.** 원 규칙은 "전투 드롭 테이블"을 대상으로 하지만, `DT_ItemDropRate`는 아이템별이 아니라 (Context × Grade) 확률표라 직접 검사할 대상이 없습니다. 드롭 로직이 구현되면 원 규칙으로 교체하십시오.
- **줄바꿈(CRLF)은 검사하지 않습니다.** `.gitattributes`의 `* text=auto eol=lf`가 커밋 시 정규화하므로, 작업 트리 상태로 실패시키면 거짓 양성이 됩니다. 반면 **BOM은 git이 정규화해 주지 않아** 검사합니다 — Excel에서 "CSV UTF-8"로 저장하면 실제로 붙습니다.
- **E4는 양방향으로 검사합니다.** 키가 빠지면 `FFPGFlightParams`의 하드코딩 기본값이 조용히 쓰여 *CSV를 고쳐도 비행이 안 변하는* 상황이 됩니다(P5 위반). 반대로 코드가 읽지 않는 키가 있으면 오타이거나 죽은 값이므로 그것도 실패시킵니다.
- **C1은 docs/17의 `#` 주석 규약과 의도적으로 충돌합니다.** 언리얼 내장 임포터가 첫 행을 무조건 헤더로 읽어, 주석이 있으면 *에디터에서만 깨지고 CI는 통과하는* 최악의 조합이 됩니다. 커스텀 로더를 도입하기로 결정하면 이 검사를 제거하십시오.

## DT_MapLayout — 맵 블록아웃 배치 (docs/05 §5.6, D-17)

밸런스 표가 아니라 **레벨 배치 데이터**입니다. `AFPGMapBlockout`이 읽어 엔진 기본 도형으로 맵을 세웁니다.
`Points`는 Claude Design 캔버스 맵 시안의 **픽셀 좌표 그대로**(`x:y;x:y`), 길이·높이 열은 **미터**입니다.
시안 위 = 북 = 월드 +X, 시안 오른쪽 = 동 = 월드 +Y (HUD 미니맵과 같은 규약).

| Kind | Shape | 쓰는 열 |
|---|---|---|
| `Meta` (맵당 1개) | — | `Points`=원점 px(월드 0,0)와 둘째 점 캔버스 크기 px(생략 가능), `Width`=m/px 배율, `Height`=면 격자(m), `Count`=시드, `Color`=바닥색 |
| `Area` | `Polygon` / `Ellipse`(`중심;반지름` px) / `River` | `Width`=강폭(m), `Color`. `Count>0`이면 **건물 금지 구역**(공원·호수) |
| `Cluster` | `Box` / `Sphere` / `Cylinder` | 점 1개=원(`Width`=반경 m), 점 3개 이상=다각형. `Count`=개수, `Altitude`~`Height`=높이 범위(m) |
| `Cluster` | `Asteroid` (우주, D-36) | 점 3개 이상 다각형 띠. `Width`=최대 지름(m), `Altitude`~`Height`=고도 범위(m), `Count`=개수. **충돌 있음**(보이지 않는 구) |
| `Landmark` | `Box` / `Cylinder` / `Cone` / `Sphere` / `Bridge`(점 2개) / `Ring` | `Width`=폭·지름, `Height`, `Altitude`=바닥 고도. Box의 `Count`=깊이(m) |
| `Landmark` | `Station` (우주정거장, D-36) | `Width`=지름, `Height`, `Altitude`=바닥 고도, `Count` 0=링형 전진 기지 · 1=요새, `Color`=팀 색 발광 |
| `Mountain` | `Cone` | `Width`=밑면 지름, `Height`=표고 |
| `Wall` | — | 폴리라인, `Width`=두께, `Height` |
| `Gate` | `Start`(맵당 1개) / `Checkpoint` / `Finish` | `Points`=위치;향할 점, `Width`, `Altitude`=중심 고도 |
| `Route` | — | 경로 안내 구슬. `Altitude`, `Count`=간격(m), `Width`>0이면 그 폭만큼 건물을 비움 |
| `Poi` | `RepairBay` / `WeaponShop` / `AircraftStore` | `Altitude`는 **L2(5,000~9,000 m)** 안 — 테스트가 검사 |
| `Zone` | `Boundary`(전투 공역) / `Fog` / `Dust` / `Thermal` 등 | `Width`=지름 |
| `Zone` | `Space` (맵당 1개면 **우주 맵**, D-36) | 대기·구름·안개 끔, 지면 대신 Z=0 보이지 않는 충돌판. `Width`=별 껍질 거리(m, 최소 50 km), `Count`=별 수(>0), `Height`=항성 원반 지름(m), `Color`=별빛 |
| `Zone` | `Nebula` / `Planet` / `Wreck` (우주) | Nebula: `Width`=크기, `Altitude`=중심 고도, `Count`=덩어리 수 · Planet: `Width`=지름, `Height`>0이면 고리 바깥 지름, `Altitude`=중심 고도, `Count`=고리 기울기(°) · Wreck: `Width`=지름, `Altitude` (충돌 없음) |
| `Label` (D-69) | `District` / `Town` / `Water` / `Peak` / `Sight` / `Park` / `Road`(점 2개) / `Bridge` | 전체 지도 지명(한글 가능). `Count`=중요도 0~3. 이 행이 있는 맵만 실제 지도 모양 배경을 씀 |

> 2026-12-15 (D-69): 6개 맵의 행은 `py Tools/gen_city_layouts.py` 가 다시 씁니다. 손으로 고치면 다음 실행 때 사라지므로 스크립트를 고치십시오. `Boundary` 의 `Height` 가 0 이면 경계 기둥을 세우지 않습니다.

**맵 성립 규칙** (`FPG.World.MapLayout.Data` 테스트): Meta 1개 · Start 1개 · Finish(레이스) 또는 Boundary(전투) 필수 · POI는 L2.

**눈으로 확인**: `.\Tools\capture_maps.ps1` — 맵마다 게임을 띄워 조종석·사선·수직 전경 스크린샷 3장을 `Saved/Screenshots/WindowsEditor/`에 남깁니다.
플레이 중에는 콘솔 `FPGLoadMap MAP_SEOUL`.

## DT_CombatTuning.csv — 아이템 효과·봇 세부 수치 (docs/06 §6.9)

`Id,Value` 형식. **DT_Item 에 열이 없는 값만** 둡니다 (락온 원뿔, 로켓 연발 수, 니트로 배율, 근접 신관 반경, 봇 교전 거리 등).
아이템별 피해·탄수·쿨다운·사거리는 계속 DT_Item 이 기준입니다. 같은 값을 두 표에 두지 마십시오.

DT_Economy 에 추가된 행: `CREDIT_PER_COIN`, `COIN_*`, `BOX_*` — 코인·랜덤박스 (docs/06 §6.9).

`CHL_*` — 챌린지 모드 (D-74, docs/23 §2): 위협 곡선(동시 적 `CHL_START_ALIVE`→`CHL_MAX_ALIVE`, `CHL_RAMP_SEC` 마다 +1 ·
적 체력 `CHL_START_HP_PCT`+`CHL_HP_PCT_PER_MIN`/분, 상한 `CHL_MAX_HP_PCT` · 생성 간격 `CHL_START_GAP_SEC`−`CHL_GAP_CUT_PER_MIN`/분, 하한 `CHL_MIN_GAP_SEC`)
· 에이스 `CHL_ACE_EVERY_SEC`·`CHL_ACE_HP_MULT` · 보급 `CHL_ITEM_EVERY_KILLS` · 리플레이 표본 `CHL_REPLAY_HZ` · 순위 기간 기준 시간대 `CHL_PERIOD_UTC_OFFSET_H`(9 = 한국 시간).

`THREAT_*` — 긴급 경보 (D-75, docs/18 §18.7): 음성 순서("Warning" `THREAT_WARNING_COUNT`번, 간격 `THREAT_WARNING_GAP_SEC` → `THREAT_CALLOUT_GAP_SEC` 뒤 종류 한 마디, 화면 펄스 `THREAT_CALLOUT_HOLD_SEC`)
· 위협이 `THREAT_ABORT_GRACE_SEC` 넘게 사라지면 남은 말 취소 · `THREAT_REARM_SEC` 사라졌다 돌아와야 다시 외침 · 종류별 최소 간격 `THREAT_COOLDOWN_{MISSILE,LOCK,APPROACH}_SEC`
· 가장자리 빨간 필터 최대 불투명도 `THREAT_EDGE_MAX_ALPHA` · 적기 접근 판정 `THREAT_APPROACH_RANGE_M`·`THREAT_APPROACH_CLOSING_MPS`·`THREAT_APPROACH_CONE_DEG`(적 기수가 나를 향하는 각도).

`WING_DRONE_*` — 드론 운용 전투기 HIVE (D-76, `DRONE_CARRIER` 특성): 드론 수·체력·재생산 `COUNT`·`HP`·`REBUILD_SEC` · 비행 `SPEED_MPS`·`ACCEL_MPS2`·`FOLLOW_GAIN` · 기총 `GUN_*`·`HIT_RADIUS_M`
· 공격 `ATTACK_RANGE_M`·`LEASH_M`·`ORBIT_*` · 정찰 `SCOUT_*`·`RECON_RANGE_M`·`SPOT_HOLD_SEC` · 자폭 `STRIKE_*`(가까우면 종말 유도 `STRIKE_TERMINAL_*` — 회전 ×배수·비낀 만큼 감속)·`BLAST_DAMAGE`·`BLAST_RADIUS_M`·`BLAST_EDGE_RATIO` · 봇 `BOT_STRIKE_*`.
