# 17. 데이터 스키마

> [16번 문서](16_architecture.md)가 **"코드를 어떻게 나눌 것인가"** 라면, 이 문서는 **"데이터를 어떤 모양으로 담을 것인가"** 입니다.
> 여기 정의된 CSV는 그대로 `Config/DataTables/`에 넣어 개발을 시작할 수 있습니다.

> ✅ **2026-08-10 — 실제 배치 완료.** 아래 12개 표가 [`Config/DataTables/`](../Config/DataTables/)에 파일로 존재합니다.
> 배치 과정에서 확인된 **미해결 공백 3건**과 파일 규약은 [`Config/DataTables/README.md`](../Config/DataTables/README.md)에 정리돼 있습니다.
> 이 문서와 실제 파일이 어긋나면 **파일이 아니라 이 문서를 먼저 고치십시오** — 스키마의 정본은 여기입니다.

---

## 17.1 공통 규약

| 항목 | 규칙 |
|---|---|
| 파일 위치 | `Config/DataTables/*.csv` |
| 인코딩 | UTF-8 (BOM 없음) |
| ID 형식 | `대문자_스네이크` (예: `AIRCRAFT_FALCON`, `ITEM_GUIDED_MISSILE`) |
| 참조 무결성 | 다른 표의 ID를 참조하는 열은 `ValidateAll()`이 검사 → [16 §16.10](16_architecture.md) |
| 표시 문자열 | **CSV에 넣지 않는다.** ID만 두고 실제 문구는 문자열 테이블에서 (다국어 대응) |
| 주석 | `#`으로 시작하는 행은 무시 — ⚠️ **커스텀 로더 필요.** 아래 참조 |
| 시간 단위 | 초(sec), 거리 단위 | 언리얼 유닛(1 UU = 1 cm) |

> **표시 문자열 분리가 중요합니다.** `Name` 열에 "유도 미사일"을 직접 쓰면 영어판을 만들 때 표를 통째로 복제해야 합니다. `NameKey=ITEM_GUIDED_MISSILE_NAME`만 두고 번역은 별도 관리합니다.

> ⚠️ **`#` 주석 규약은 아직 구현 근거가 없습니다.** 언리얼 **내장** DataTable CSV 임포터는 첫 행을 무조건 헤더로 읽으므로, 선행 `#` 행이 있으면 임포트가 깨집니다.
> 그래서 `Config/DataTables/`의 실제 파일에는 **주석 행을 넣지 않았습니다.** 이 문서 코드 블록 첫 줄의 `# DT_Aircraft.csv`는 파일 이름 라벨이지 파일 내용이 아닙니다.
> 주석을 실제로 지원하려면 커스텀 로더가 필요합니다. `ValidateAll()` 구현 시점에 "커스텀 로더를 만들 것인가 / 주석 규약을 폐기할 것인가"를 결정하고 [14번 문서](14_open_questions.md)에 기록하십시오.

---

## 17.2 열거형 (Enum)

C++와 CSV가 공유하는 값입니다. **문자열로 저장**하고 파싱 시 변환합니다(숫자는 나중에 순서가 바뀌면 데이터가 전부 어긋납니다).

```cpp
enum class EItemGrade   : uint8 { Common, Rare, Epic, Legendary };
enum class EItemCategory: uint8 { Gun, Attack, Defense, Utility, RaceOnly, Role };
enum class EModeMask    : uint8 { All, BattleOnly, SpeedOnly, SingleOnly };
enum class EPoiType     : uint8 { AircraftStore, WeaponShop, RepairBay };
enum class EGameMode    : uint8 { SingleEndurance, SingleTimeAttack,
                                  SpeedSolo, SpeedTeam, BattleFFA, BattleTeam };
enum class EMatchPhase  : uint8 { WaitingForPlayers, Boarding, Countdown,
                                  InProgress, SuddenDeath, PostMatch };
enum class ERoomLockState:uint8 { Open, Locked, Starting, InGame };
enum class EFlightState : uint8 { Normal, Vector, Stall, Destroyed };
enum class EDamageState : uint8 { Healthy, Damaged, Critical, Dead };
enum class EAltitudeLayer:uint8 { Canyon, CloudSea, Skyport, Stratos };
```

---

## 17.3 DT_Aircraft — 기체

스탯 총합은 **100 고정**입니다([07 §7.2](07_progression_economy.md)). 상위호환 기체를 만들지 않기 위한 규칙이며, `ValidateAll()`이 합계를 검사해 어기면 빌드를 실패시킵니다.

| 열 | 타입 | 설명 |
|---|---|---|
| `Id` | Name | 기본 키 |
| `NameKey` / `DescKey` | Name | 문자열 테이블 키 |
| `Speed` / `Accel` / `Turn` / `Durability` / `BoostPower` | int | **합계 = 100** |
| `BaseHP` | float | 60~140. `Durability`에서 파생되지만 명시적으로 둠 |
| `MaxSpeed` / `MinSpeed` / `BoostSpeed` | float | u/s → [02 §2.2](02_core_gameplay.md) |
| `RollRate` / `PitchRate` / `YawRate` | float | °/s |
| `BoostDuration` / `BoostCooldown` | float | 초 |
| `ExtraItemSlots` | int | Hauler = 1, 나머지 0 |
| `AbilityClass` | SoftClassPath | 고유기. 없으면 비움 |
| `MeshPath` / `IconPath` | SoftObjectPath | |
| `UnlockLevel` | int | 0 = 기본 제공 |
| `StorePrice_Same` / `StorePrice_Upgrade` | int | 경기 중 교체 비용 |

> ⚠️ 아래 예시는 가독성을 위해 `DescKey` / `MeshPath` / `IconPath`를 생략했었습니다.
> **실제 파일에는 세 열이 포함되어 있고 값은 비어 있습니다**(에셋 미존재). 위 열 정의가 정본입니다.
> → V4 검증은 **"비어 있지 않으면 존재해야 한다"**로 구현하십시오. 무조건 존재로 만들면 M1 내내 빌드가 실패합니다.

> ⚠️ **속도 계열 열(`MaxSpeed`/`MinSpeed`/`BoostSpeed`)은 2026-08-12에 ×100 정정되었습니다.** 아래 예시는 정정 반영본입니다. 근거는 [D-16](14_open_questions.md)을 참조하십시오.

```csv
# DT_Aircraft.csv (열 3개 생략된 축약형 — 실제 파일은 Config/DataTables/ 참조)
Id,NameKey,Speed,Accel,Turn,Durability,BoostPower,BaseHP,MaxSpeed,MinSpeed,BoostSpeed,RollRate,PitchRate,YawRate,BoostDuration,BoostCooldown,ExtraItemSlots,AbilityClass,UnlockLevel,StorePrice_Same,StorePrice_Upgrade
AIRCRAFT_FALCON,AIRCRAFT_FALCON_NAME,20,20,20,20,20,100,26000,7000,38000,140,50,65,3.0,8.0,0,,0,150,300
AIRCRAFT_DART,AIRCRAFT_DART_NAME,32,24,14,12,18,70,31000,8500,43000,120,44,52,3.0,8.5,0,/Game/Abilities/BP_AfterburnerDash.BP_AfterburnerDash_C,0,150,300
AIRCRAFT_BASTION,AIRCRAFT_BASTION_NAME,14,14,16,38,18,140,22000,6000,33000,110,42,55,3.0,8.0,0,/Game/Abilities/BP_TempArmor.BP_TempArmor_C,5,150,350
AIRCRAFT_WHISPER,AIRCRAFT_WHISPER_NAME,18,18,36,14,14,75,24500,6200,35500,190,72,95,2.5,9.0,0,/Game/Abilities/BP_SnapTurn.BP_SnapTurn_C,8,150,400
AIRCRAFT_HAULER,AIRCRAFT_HAULER_NAME,16,16,18,28,22,120,23000,6500,34500,115,46,58,3.5,7.5,1,,12,150,450
AIRCRAFT_COMET,AIRCRAFT_COMET_NAME,24,18,16,12,30,70,27500,7200,41000,125,46,60,4.0,4.0,0,,16,150,500
AIRCRAFT_VEX,AIRCRAFT_VEX_NAME,20,20,22,16,22,85,260,70,385,145,52,68,3.0,8.0,0,/Game/Abilities/BP_GunBoost.BP_GunBoost_C,22,150,550
AIRCRAFT_ZENITH,AIRCRAFT_ZENITH_NAME,26,16,20,16,22,85,285,68,395,130,48,62,3.0,8.0,0,/Game/Abilities/BP_HighAltitude.BP_HighAltitude_C,30,150,600
```

---

## 17.4 DT_Item — 무기 · 아이템

수치 근거는 [06번 문서](06_combat_items.md)입니다.

| 열 | 타입 | 설명 |
|---|---|---|
| `Id` | Name | |
| `Category` | Enum | Gun / Attack / Defense / Utility / RaceOnly / **Role**(팀전 역할 무기 — 상점·선택 풀·박스 제외, D-40) |
| `Grade` | Enum | Common / Rare / Epic / Legendary |
| `EffectClass` | SoftClassPath | **필수.** 실제 동작 → [16 §16.8](16_architecture.md) |
| `Damage` | float | 없으면 0 |
| `Ammo` | int | −1 = 무한 |
| `Cooldown` | float | 연사 간격 |
| `Range` / `ProjectileSpeed` | float | 사거리 / 탄속. 0 = 히트스캔 |
| `RequiresLockOn` | bool | |
| `Duration` | float | 지속형 효과 |
| `Radius` | float | 범위형 효과 |
| `ModeMask` | Enum | 등장 모드 제한 |
| `ShopPrice` | int | 무기점 가격 |
| `WarnBeforeFire` | float | 상대에게 경고가 뜨는 선행 시간 (밸런싱 원칙 1) |

```csv
# DT_Item.csv
Id,Category,Grade,EffectClass,Damage,Ammo,Cooldown,Range,ProjectileSpeed,RequiresLockOn,Duration,Radius,ModeMask,ShopPrice,WarnBeforeFire
ITEM_VULCAN,Gun,Common,/Game/Effects/BP_HitscanGun.BP_HitscanGun_C,8,-1,0.083,90000,220000,false,0,0,All,0,0
ITEM_GUIDED_MISSILE,Attack,Common,/Game/Effects/BP_Projectile.BP_Projectile_C,30,3,2.0,150000,45000,true,0,0,All,40,0.3
ITEM_ROCKET_POD,Attack,Common,/Game/Effects/BP_Projectile.BP_Projectile_C,9,2,3.0,60000,60000,false,0,0,All,40,0
ITEM_LASER_LANCE,Attack,Rare,/Game/Effects/BP_ChargeBeam.BP_ChargeBeam_C,55,2,6.0,200000,0,false,1.5,0,All,90,1.5
ITEM_SKY_MINE,Attack,Rare,/Game/Effects/BP_DeployMine.BP_DeployMine_C,45,3,2.0,0,0,false,15.0,3000,All,90,0
ITEM_EMP_BURST,Attack,Epic,/Game/Effects/BP_EmpBurst.BP_EmpBurst_C,0,1,0,40000,0,false,3.0,40000,All,180,0.4
ITEM_DRONE_SWARM,Attack,Epic,/Game/Effects/BP_DroneSwarm.BP_DroneSwarm_C,60,1,0,80000,30000,false,12.0,0,All,180,0.4
ITEM_RAILGUN,Attack,Legendary,/Game/Effects/BP_Hitscan.BP_Hitscan_C,85,1,0,300000,0,false,0,0,All,400,0.4
ITEM_FLARE,Defense,Common,/Game/Effects/BP_Flare.BP_Flare_C,0,3,1.0,0,0,false,4.0,0,All,40,0
ITEM_REPAIR_PACK,Defense,Common,/Game/Effects/BP_HealOverTime.BP_HealOverTime_C,-35,2,0,0,0,false,3.0,0,All,40,0
ITEM_SHIELD_FIELD,Defense,Rare,/Game/Effects/BP_Invuln.BP_Invuln_C,0,1,0,0,0,false,2.5,0,All,90,0
ITEM_NITRO,Utility,Rare,/Game/Effects/BP_SpeedBuff.BP_SpeedBuff_C,0,1,0,0,0,false,8.0,0,All,90,0
ITEM_SMOKE_TRAIL,Utility,Common,/Game/Effects/BP_SmokeTrail.BP_SmokeTrail_C,0,2,1.0,0,0,false,15.0,5000,All,40,0
ITEM_WIND_DRAFT,RaceOnly,Rare,/Game/Effects/BP_SpeedBuff.BP_SpeedBuff_C,0,1,0,0,0,false,8.0,0,SpeedOnly,90,0
ITEM_TELEPORT_MARK,RaceOnly,Rare,/Game/Effects/BP_Rewind.BP_Rewind_C,0,1,0,0,0,false,4.0,0,SpeedOnly,90,0
ITEM_RANK_STEAL,RaceOnly,Epic,/Game/Effects/BP_RankSwap.BP_RankSwap_C,0,1,0,0,0,false,0,0,SpeedOnly,180,1.0
```

> `ITEM_REPAIR_PACK`의 `Damage=-35`는 **음수 = 회복** 규약입니다. 회복 전용 열을 따로 두지 않아 `ItemEffect`가 하나로 처리됩니다.

---

## 17.4-b DT_Flight — 기체 공통 비행 수치 (2026-08-12 신설)

`DT_Aircraft`는 **기체별** 값이고, 이 표는 **모든 기체가 공유하는** 비행 상수입니다.
`SimulateMove()`가 참조하는 값이 전부 여기 있으며, 검증 규칙 **E4**가 코드와 표의 키가 정확히 일치하는지 양방향으로 검사합니다.

> ⚠️ **속도 계열 값은 2026-08-12에 ×100 정정되었습니다** (실기 테스트로 발견 — 순항 속도가 도보 속도로 나옴). 각도(°/s)·시간(s)·퍼센트 값은 스케일과 무관해 그대로입니다. → [14 D-16](14_open_questions.md)

| 키 | 값 | 출처 |
|---|---|---|
| `CRUISE_SPEED` | **18,000** | [02 §2.2](02_core_gameplay.md) |
| `ACCEL_THRUST` / `DECEL_BRAKE` | **5,500** / **7,500** | 〃 |
| `THROTTLE_RATE` | 0.55 | 신규 — 스로틀 0→1 소요 시간 |
| `ROLL_MAX_ANGLE` | 75 | [02 §2.2](02_core_gameplay.md) |
| `BANK_TURN_RATE_AT_30DEG` / `_AT_75DEG` | 12 / 34 | [03 C-1](03_controls_input_spec.md) (D-03) |
| `ATTITUDE_INERTIA_SEC` | 0.3 | [02 §2.2](02_core_gameplay.md) 원칙2 (0.2~0.4) |
| `SPEED_LOSS_ROLL_PCT` / `_VECTOR_PCT` / `_MAX_PCT` | 3 / 12 / 18 | [03 C-1](03_controls_input_spec.md), [02 §2.2](02_core_gameplay.md) |
| `DIVE_ACCEL_BONUS` / `_REF_PITCH` | **2,500** / 45 | [02 §2.2](02_core_gameplay.md) |
| `STALL_*` 5종 | **7,000** / 1.5 / **10,000** / 0.4 / 25 | 〃 ⚠️ **D-15 참조** |
| `ALTITUDE_CEILING_M` / `_POWER_MULT` | 12000 / 0.6 | 〃 (이미 m 단위 — 정정 대상 아님) |

> ⚠️ **`STALL_*` 수치로는 스톨에 도달할 수 없습니다.** 감속 하한(7,000)이 스톨 임계와 같고, 상승 페널티 최대치가 추력 가속을 이기지 못합니다. 단위 정정과 무관하게 두 값이 같은 비율로 커졌을 뿐이라 이 결론은 그대로입니다. → [14 D-15](14_open_questions.md)

> `DIVE_ACCEL_BONUS`는 문서상 **강하 보너스**로만 정의돼 있으나, [02 §2.2](02_core_gameplay.md) 원칙3("급기동하면 속도를 잃고, 강하하면 속도를 얻는다")이 교환을 전제하므로 구현에서는 **상승에도 대칭으로** 적용합니다.

---

## 17.4-c DT_Health — 손상 상태 효과 (2026-08-12 신설)

[02 §2.5](02_core_gameplay.md)의 HP 구간별 효과를 데이터로 뺀 것입니다 (P5).
기체별 최대 HP는 `DT_Aircraft.BaseHP`이고, **구간 임계값과 효과 배율은 전 기체 공통**이라 이 표에 둡니다.
검증 규칙 **E5**가 코드(`FFPGHealthTuning`)와 키가 일치하는지 양방향으로 검사합니다.

| 키 | 값 | 근거 |
|---|---|---|
| `DAMAGED_THRESHOLD_PCT` | 60 | [02 §2.5](02_core_gameplay.md) — HP 60~31 손상 |
| `CRITICAL_THRESHOLD_PCT` | 30 | 〃 — HP 30~1 심각 |
| `DAMAGED_MAX_SPEED_MULT` | 0.90 | 〃 — 손상 시 최고 속도 −10% |
| `DAMAGED_TURN_RATE_MULT` | 1.00 | 〃 — 손상 단계에는 선회 페널티 없음 |
| `CRITICAL_MAX_SPEED_MULT` | 0.75 | 〃 — 심각 시 최고 속도 −25% |
| `CRITICAL_TURN_RATE_MULT` | 0.85 | 〃 — 심각 시 선회율 −15% |
| `TERRAIN_COLLISION_DAMAGE` | 60 | [02 §2.4](02_core_gameplay.md) — 정적 지형 충돌 |
| `DAMAGE_COOLDOWN_SEC` | 1.0 | 연속 피격 최소 간격 — 아래 참조 |
| `SPAWN_INVULNERABILITY_SEC` | 3.0 | 스폰 직후 무적 — 아래 참조 |

> **배율은 곱셈입니다.** [§17.5](#175-dt_module--부품)의 부품과 같은 이유 — 기체가 무엇이든 비례해서 적용되어야 밸런스가 유지됩니다.
> 손상 효과·부품·속도 버프 아이템이 **모두 `FFPGFlightModifiers` 하나의 통로**를 지나므로, 원본 CSV 값이 훼손되지 않고 회복 시 정확히 되돌아갑니다.

> ⚠️ **`TERRAIN_COLLISION_DAMAGE`는 [02 §2.4](02_core_gameplay.md)의 "충돌 시 즉사 또는 HP −60" 중 후자를 택한 값입니다.** 어느 쪽인지 문서가 확정하지 않았고, [02 §2.2](02_core_gameplay.md) 원칙1("추락하지 않는다 · 하드코어 시뮬의 좌절을 제거")에 비춰 즉사보다 −60이 맞다고 판단했습니다. M1 플레이테스트에서 재검토하십시오.

> ✅ **무적 시간 추가됨 (2026-08-28).** 실제 사고를 겪고 넣었습니다 — `PlayerStart`가 지면 높이(ALT 1m)라 스폰 즉시 지형에 닿았고, 무적 개념이 없어 **매 프레임 60 데미지**가 들어가 60fps에서 **0.03초 만에 격추**됐습니다. 화면에는 `STATE DOWN`만 떠서 원인이 입력인지 충돌인지 구분되지 않았습니다.
>
> - `DAMAGE_COOLDOWN_SEC` — 같은 원인으로 연속 피격되는 최소 간격. **0이면 매 프레임 피격됩니다.**
> - `SPAWN_INVULNERABILITY_SEC` — [02 §2.6](02_core_gameplay.md)의 시작 시퀀스(T-8s 탑승 → T-0 입력 활성화)가 아직 없어 기체가 스폰과 동시에 지형에 놓입니다. 시작 연출이 들어오면 값을 재검토하십시오.
>
> **넉백은 여전히 없습니다.** 도시 충돌(`FPGCityBlockGenerator.bEnableCollision`)을 켜는 시점에 넉백과 [02 §2.4](02_core_gameplay.md)의 인지 거리 규칙(1.2초 = 약 21,600u)에 맞춘 간격 재조정이 함께 필요합니다.


> **지도 추적 비행 (2026-12-18, D-72)** — `DT_CombatTuning`: `GUIDE_MIN_ALTITUDE_M` 300(지점 목표 최저 고도) · `GUIDE_ARRIVE_RADIUS_M` 300(도착 판정 가로 거리) · `GUIDE_ORBIT_RADIUS_M` 700(도착 뒤 선회 반경) · `GUIDE_ORBIT_SPEED_RATIO` 0.6(선회 속도 = 최고 속도 ×) · `GUIDE_BOOST_DIST_M` 1500(이보다 멀면 부스트) · `GUIDE_FOLLOW_DIST_M` 220 · `GUIDE_FOLLOW_UP_M` 20(따라갈 때 대상 뒤·위 거리) · `GUIDE_CATCHUP_M` 900(이보다 멀면 따라잡기) · `GUIDE_FOLLOW_GAIN` 0.8(자리와 어긋난 거리 m 당 속도 보정 m/s) · `GUIDE_LOST_SEC` 3(적이 레이더에서 사라진 뒤 마지막 위치로 바꾸기까지) · `GUIDE_INTERCEPT_MAX_SEC` 20(따라잡을 때 가로채기 지점을 최대 몇 초 앞까지) · `GUIDE_ALLY_WAIT_SPEED_RATIO` 0.7(따라오는 사람을 기다리는 아군 봇 속도 = 최고 속도 ×). 모두 감으로 정한 첫 값 — 플레이테스트로 재검토. 상세 [작업 정리](worklog/2026-12-18_map_guided_flight.md).

> **록온 · 조준경 (2026-12-09, D-54)** — `DT_CombatTuning`: `LOCK_ACQUIRE_SEC` 0.8(같은 대상을 시커 원 안에 이만큼 두면 록온 완료) · `LOCK_GRACE_SEC` 0.3(대상이 원 밖으로 잠깐 나가도 진행 유지) · `GUN_AIM_SPREAD_MULT` 0.6(조준경 중 기총 탄퍼짐 배수) · `AIM_FOV_DEG` 60(조준경 시야각) · `HUD_ENEMY_MARKER_RANGE_M` 3000(적 표지를 그리는 거리). 모두 감으로 정한 첫 값 — 플레이테스트로 재검토. 상세 [06 §6.10](06_combat_items.md).

> **도움 · 연속 격추 (2026-12-18, D-73)** — `DT_CombatTuning`: `ASSIST_WINDOW_SEC` 10(옛 `TEAM_ASSIST_WINDOW_SEC` 을 모든 모드 공통으로 바꿈 — 격추 전 이 초 안의 피해만 봄) · `ASSIST_MIN_SHARE` 0.25(그 안의 피해 중 이 비율 이상 준 상대만 도움, 0 이면 조금이라도) · `MULTIKILL_WINDOW_SEC` 15(직전 격추에서 이 초 안에 또 격추하면 연속). `DT_Economy CREDIT_PER_ASSIST` 16 은 이제 아이템전에서 실제로 지급. 상세 [06 §6.6](06_combat_items.md).
---

## 17.5 DT_Module — 부품

```csv
# DT_Module.csv — StatModifiers는 "스탯:배율" 세미콜론 구분
Id,NameKey,UnlockLevel,CoinPrice,InGamePrice,StatModifiers
MOD_LIGHT_FRAME,MOD_LIGHT_FRAME_NAME,3,800,200,Accel:1.08;Durability:0.88
MOD_ARMOR_PLATE,MOD_ARMOR_PLATE_NAME,3,800,200,Durability:1.15;Turn:0.92
MOD_WIDE_INTAKE,MOD_WIDE_INTAKE_NAME,6,1400,200,MaxSpeed:1.07;BoostDuration:0.80
MOD_PRECISION_SIGHT,MOD_PRECISION_SIGHT_NAME,9,1800,200,GunSpread:0.75;ItemDamage:0.90
MOD_FIRE_SUPPRESSOR,MOD_FIRE_SUPPRESSOR_NAME,12,2200,200,ImmuneBurning:1;MaxSpeed:0.95
MOD_EXT_MAGAZINE,MOD_EXT_MAGAZINE_NAME,15,2500,200,ItemAmmo:1;Accel:0.94
```

> 배율 방식(곱셈)을 쓰면 기체가 무엇이든 **비례해서** 적용됩니다. 덧셈 방식은 약한 기체에 과도하게 유리해져 밸런스가 깨집니다.

---

## 17.6 DT_Poi / DT_Map / DT_Mode

```csv
# DT_Poi.csv
Id,Type,NameKey,IconPath,DockSpeedLimit,DockTimeSec,BaseRepairCost,RepairCostMultiplier,BoostRefillCost,AmmoRefillCost
POI_AIRCRAFT_STORE,AircraftStore,POI_STORE_NAME,/Game/UI/Icons/T_Poi_Store,20000,3.0,0,1.0,0,0
POI_WEAPON_SHOP,WeaponShop,POI_WEAPON_NAME,/Game/UI/Icons/T_Poi_Weapon,20000,3.0,0,1.0,30,25
POI_REPAIR_BAY,RepairBay,POI_REPAIR_NAME,/Game/UI/Icons/T_Poi_Repair,20000,3.0,60,1.6,30,0
```

```csv
# DT_Map.csv
Id,NameKey,LevelPath,SupportedModes,LengthMeters,PoiCount,MinPlayers,MaxPlayers,PreviewPath,MusicId
MAP_CANYON_CORRIDOR,MAP_CANYON_NAME,/Game/Maps/M1_Canyon,SpeedSolo|SpeedTeam,14200,4,2,10,/Game/UI/Preview/T_M1,MUSIC_RACE_A
MAP_FLOATING_CITY,MAP_CITY_NAME,/Game/Maps/M2_City,SpeedSolo|SpeedTeam,16800,5,2,10,/Game/UI/Preview/T_M2,MUSIC_RACE_B
MAP_VOLCANO,MAP_VOLCANO_NAME,/Game/Maps/M3_Volcano,SpeedSolo|SpeedTeam,13500,3,2,10,/Game/UI/Preview/T_M3,MUSIC_RACE_A
MAP_ARCTIC,MAP_ARCTIC_NAME,/Game/Maps/M4_Arctic,SpeedSolo|SpeedTeam,15400,4,2,10,/Game/UI/Preview/T_M4,MUSIC_RACE_C
MAP_CLOUD_ARENA,MAP_ARENA_NAME,/Game/Maps/M5_Arena,BattleFFA|BattleTeam,0,4,2,10,/Game/UI/Preview/T_M5,MUSIC_BATTLE_A
MAP_STORM_EYE,MAP_STORM_NAME,/Game/Maps/M6_Storm,BattleFFA|BattleTeam,0,3,2,10,/Game/UI/Preview/T_M6,MUSIC_BATTLE_B
MAP_AIRBASE,MAP_AIRBASE_NAME,/Game/Maps/M7_Airbase,BattleFFA|BattleTeam,0,4,2,10,/Game/UI/Preview/T_M7,MUSIC_BATTLE_A
MAP_ENDLESS,MAP_ENDLESS_NAME,/Game/Maps/E1_Endless,SingleEndurance,0,0,1,1,/Game/UI/Preview/T_E1,MUSIC_SINGLE
```

```csv
# DT_Mode.csv — 모드 규칙 자체를 데이터화
Id,GameModeClass,Lives,RespawnDelay,InvulnDuration,TimeLimitSec,SuddenDeathAtSec,HardCutSec,TeamCountMin,TeamCountMax,AllowFriendlyFire,ScoreTable,CountdownSec
SingleEndurance,/Script/FPG.SingleEnduranceGameMode,1,0,0,0,0,0,0,0,false,,3
SpeedSolo,/Script/FPG.SpeedRaceGameMode,-1,5.0,3.0,480,0,480,0,0,false,,3
SpeedTeam,/Script/FPG.SpeedRaceGameMode,-1,5.0,3.0,480,0,480,2,5,false,10;8;6;5;4;3;2;1,3
BattleFFA,/Script/FPG.BattleGameMode,3,8.0,3.0,360,360,480,0,0,false,,3
BattleTeam,/Script/FPG.BattleGameMode,-1,8.0,3.0,360,360,480,2,5,false,,3
```

> `CountdownSec` (2026-12-04, D-30) — 출발 전 3·2·1 카운트다운 초. 0 이면 바로 출발.

> **모드 규칙을 데이터로 뺀 이유**: "부활 시간을 8초에서 6초로" 같은 조정이 출시 후 수십 번 발생합니다. `Lives=-1`은 무제한(팀 공유 풀 사용)을 뜻합니다.

---

## 17.7 DT_Economy / DT_Progression

```csv
# DT_Economy.csv — 세션 크레딧 획득량 (07번 문서)
Id,Value
CREDIT_PER_KM,15
CREDIT_PER_RING,10
CREDIT_PER_KILL,40
CREDIT_PER_ASSIST,16
CREDIT_RANK_BONUS_MAX,20
CREDIT_RANK_BONUS_MIN,5
CREDIT_RANK_BONUS_INTERVAL,30
```

```csv
# DT_Progression.csv — XP 및 레벨 곡선
Id,Value
XP_MATCH_COMPLETE,100
XP_WIN,150
XP_PER_KILL,25
XP_PER_KM_SINGLE,6
XP_NEW_RECORD,200
XP_DAILY_FIRST_WIN,300
```

`DT_LevelCurve.csv` — 레벨 1~30, 누적 40시간 목표. **30행 전체는 [실제 파일](../Config/DataTables/DT_LevelCurve.csv)에 있습니다.** 아래는 형태 요약입니다.

| 구간 | 평균 XP/레벨 | 구간 총 XP | 총량 대비 |
|---|---|---|---|
| 초반 L2~L10 | 941 | 8,470 | 9.6% |
| 중반 L11~L20 | 2,775 | 27,750 | 31.4% |
| 후반 L21~L30 | 5,212 | 52,120 | **59.0%** |
| **전체 L1~L30** | | **88,340** | 100% |

앵커 값 (변경 금지 — 이 7개를 고정하고 나머지를 보간했습니다):
`L2=400` `L3=500` `L5=750` `L10=1600` `L16=2900` `L22=4300` `L30=6500`

> ✅ **2026-08-11 (D-14) — 이전 표본의 `CumulativeXP` 열은 폐기되었습니다.**
> 구 표본은 `RequiredXP`와 `CumulativeXP`가 서로 모순이었습니다(구간 평균 필요 XP가 그 구간 마지막 레벨 요구량보다 큼 → 우상향 곡선 성립 불가).
> **"누적 40시간" 목표와의 정합성**을 기준으로 `RequiredXP`를 채택했습니다. 구 `CumulativeXP`(총 128,000)는 약 58~64시간으로 목표를 초과했고, 재계산값(88,340)은 약 40~44시간입니다. → [14 D-14](14_open_questions.md)
>
> ⚠️ **시간 환산은 추정치입니다** (1판 ≈ 187 XP, 6분/판 → 약 2,000 XP/시간). 승률·킬 수 가정이 미검증이므로 **M1 텔레메트리(`match_end`)로 교정**하십시오.
> 교정 시 **곡선 형태는 유지하고 `DT_Progression`의 획득량을 조정**하는 편이 안전합니다 — 곡선을 건드리면 `UnlockLevel` 참조가 전부 흔들립니다.

```csv
# DT_ItemDropRate.csv — 역전 보정 (06 §6.4)
Context,Common,Rare,Epic,Legendary
DEFAULT,50,33,14,3
RACE_RANK_TOP,70,25,5,0
RACE_RANK_MID,50,33,14,3
RACE_RANK_BOTTOM,30,35,27,8
```

---

## 17.8 DT_Enemy — 싱글 적기

```csv
# DT_Enemy.csv
Id,Tier,HP,Damage,FireRate,DetectRange,AggroTime,BehaviorTree,SpawnFromKm,CreditReward
ENEMY_INTERCEPTOR_T1,1,60,5,0.5,120000,8,/Game/AI/BT_Interceptor,5,40
ENEMY_INTERCEPTOR_T2,2,110,8,0.7,160000,12,/Game/AI/BT_Interceptor,15,60
ENEMY_INTERCEPTOR_T3,3,180,12,1.0,200000,15,/Game/AI/BT_Ace,30,90
ENEMY_SAM_SITE,2,250,20,0.3,180000,20,/Game/AI/BT_Static,30,70
```

```csv
# DT_DifficultyScaling.csv — 50km 이후 무한 스케일링 (04번 문서)
Id,Value
SCALE_START_KM,50
SCALE_STEP_KM,5
SCALE_HP_PER_STEP,0.08
SCALE_DENSITY_PER_STEP,0.05
SCALE_MAX_MULTIPLIER,3.0
```

---

## 17.9 세이브 데이터

### 로컬 세이브 (`FPGSaveGame`)
```cpp
USTRUCT()
struct FFPGSaveData
{
    int32   SaveVersion;              // 마이그레이션용. 반드시 첫 필드
    int32   PlayerLevel;
    int64   CurrentXP;
    int64   SkyCoin;
    TArray<FName> UnlockedAircraft;
    TArray<FName> UnlockedModules;
    TArray<FName> OwnedCosmetics;
    TMap<FName, FFPGLoadout>  Loadouts;      // 기체별 부품 구성
    TMap<FName, FFPGMapRecord> MapRecords;   // 맵별 최고 기록
    FFPGSettings Settings;                    // 키 바인딩, 그래픽, 접근성
    FDateTime LastDailyReset;
};
```

| 항목 | 정책 |
|---|---|
| 저장 시점 | 경기 종료 시, 설정 변경 시, 상점 구매 시 |
| 클라우드 | Steam Cloud 동기화 (설정 + 진행도) |
| **버전 관리** | `SaveVersion` 불일치 시 마이그레이션 함수 순차 적용 |
| 손상 대응 | 파싱 실패 시 백업 슬롯 → 실패 시 초기화 후 알림 |

> **현재 구현 (2026-12-04, D-30)**: 위 구조체 대신 `UFPGProfileSave`(SaveGame 슬롯 `FPGProfile`) 하나에 프로필·설정·진행도를 둡니다. `SaveVersion` 2 — 총 XP(`TotalXP`, 레벨은 곡선에서 계산)·`SkyCoin`·`MatchesPlayed`·`Wins`·`TotalKills`·`LastWinDate`(UTC)·`bTutorialDone`·`bAskedPractice` 추가. 해금은 목록을 저장하지 않고 레벨과 `UnlockLevel` 로 계산합니다.
> **v3 (2026-12-05, D-34)**: `PilotId`(기본 `PILOT_VEGA`) · `PilotOutfits`(조종사 ID → `HelmetId`·`SuitId`) 추가. 없거나 잠긴 장비는 `DT_Pilot` 의 기본 장비로.
>
> **v4 (2026-12-05, D-38)**: `PaintId`(기본 `PAINT_DEFAULT`) 추가 — 기체 도장, 모든 기체 공통 (§17.17). 없거나 잠긴 도장은 기본 도장으로.
>
> **v5 (2026-12-07, D-42)**: `ScenarioRecords`(미션 ID → `Clears`·`BestTimeSec`·`BestKills`) · `LastScenarioMission` 추가 — 시나리오 진행 (§17.19). 해금 목록은 저장하지 않고 "앞 미션을 깼는가"로 계산합니다. 기록은 `UFPGProfileSubsystem::RecordScenarioClear` 한 곳에서만 씁니다(P3).
>
> **v6 (2026-12-07, D-44)**: `ScenarioFaction` 추가 — 시나리오 소속 부대(`DT_ScenarioFaction` 행 ID, HAWKS·EAGLES). None = 아직 안 고름 → 시나리오 첫 화면에서 고르게 함. `UFPGProfileSubsystem::SetScenarioFaction` 이 저장까지 합니다. 진행 기록(`ScenarioRecords`)은 부대와 상관없이 하나입니다.

> **`SaveVersion`을 처음부터 넣으십시오.** 나중에 필드를 추가할 때 이게 없으면 기존 유저의 세이브가 전부 깨지고, 출시 후에 그 일이 벌어지면 되돌릴 방법이 없습니다.

### 리더보드 제출 (`FFPGRecord`)
```cpp
struct FFPGRecord
{
    int64   DistanceCm;        // 정렬 키
    FName   MapId;
    int32   Seed;              // 주간 리더보드 검증용
    FName   AircraftId;
    int32   Kills;
    float   PlayTimeSec;
    TArray<uint8> InputStream; // 압축된 입력 기록 (<50KB) — 재시뮬 검증용
};
```

---

## 17.10 네트워크 메시지

### 복제 상태 (Replicated Properties)

| 클래스 | 속성 | 조건 |
|---|---|---|
| `GameState` | `MatchPhase`, `ServerStartTimeUtc`, `RemainingSec`, `AirspaceRadius`, `AirspaceCenter` | 전원 |
| `PlayerState` | `Nickname`, `TeamId`, `Kills`, `Deaths`, `Assists`, `Rank`, `SessionCredit`, `LivesLeft`, `AircraftId` | 전원 |
| `AircraftPawn` | `MoveState`, `HP`, `DamageState`, `SelectedSlot` | 전원 (거리별 빈도 차등) |
| `WeaponSlot` | `Slots[]` | **소유자만** (적에게 내 아이템을 노출하지 않음) |

### RPC 목록

| 방향 | 이름 | 신뢰성 | 설명 |
|---|---|---|---|
| C→S | `ServerSendMove(FFPGMove)` | Unreliable | 60Hz. 손실 대비 3프레임 중복 |
| S→C | `ClientAckMove(FFPGMoveState, Timestamp)` | Unreliable | 화해용 |
| C→S | `ServerFire(SlotIndex, AimDir, ClientTime)` | Reliable | 발사 요청 |
| S→All | `MulticastFireFX(PawnId, ItemId, Origin, Dir)` | Unreliable | 이펙트 |
| S→All | `MulticastKill(KillerId, VictimId, ItemId)` | Reliable | 킬피드 |
| C→S | `ServerPlacePing(WorldPos, PingType)` | Reliable | 핑 (2초 쿨다운 서버 검증) |
| S→Team | `ClientReceivePing(PlayerId, Pos, Type)` | Reliable | 팀원에게만 |
| C→S | `ServerBuyItem(PoiId, ItemId, SettingsVersion)` | Reliable | 상점 구매 |
| C→S | `ServerSetReady(bool, SettingsVersion)` | Reliable | 레디 토글 |
| C→S | `ServerChangeRoomSetting(FRoomSettingChange)` | Reliable | 방장 전용 |
| S→All | `ClientRoomStateUpdate(FRoomState)` | Reliable | 방 상태 |
| S→All | `ClientToast(FToastEvent)` | Reliable | 토스트 |

### 방 상태 구조체
```cpp
USTRUCT()
struct FFPGRoomState
{
    FString  RoomName;
    FString  JoinCode;            // 6자리
    int32    HostPlayerId;
    EGameMode Mode;
    FName    MapId;
    int32    TeamCount;
    ERoomLockState LockState;
    uint32   SettingsVersion;     // 경합 방지 → 16 §16.11
    TArray<FFPGRoomPlayer> Players;
};

USTRUCT()
struct FFPGRoomPlayer
{
    int32   PlayerId;
    FString Nickname;
    int32   TeamId;
    bool    bIsReady;
    int32   PingMs;
    FName   AircraftId;
};
```

### 토스트 이벤트
```cpp
USTRUCT()
struct FFPGToastEvent
{
    EToastType Type;      // MODE_CHANGED, MAP_CHANGED, PLAYER_JOIN ...
    FName   BeforeKey;    // 변경 전 (문자열 키)
    FName   AfterKey;     // 변경 후
    FString PlayerName;   // 입장/퇴장/방장 위임용
};
```
→ 표시 규격은 [09 §9.3](09_ui_ux_flow.md)

---

## 17.11 이동 동기화 구조체

```cpp
// 클라이언트 → 서버 (입력)
USTRUCT()
struct FFPGMove
{
    float   ClientTimestamp;
    float   DeltaTime;       // ★ 2026-08-12 추가
    uint8   InputFlags;      // 비트: W,A,S,D,Space,Ctrl,Fire
    FVector2D AimDelta;      // 마우스 델타
    uint8   SelectedSlot;
};

// 서버 → 클라이언트 (권위 상태)
USTRUCT()
struct FFPGMoveState
{
    float     Timestamp;     // 어느 Move까지 처리했는지
    FVector_NetQuantize100 Location;
    FQuat     Rotation;
    FVector_NetQuantize100 Velocity;
    float     Throttle;
    float     BoostRemaining;
    float     BoostCooldownRemaining;  // ★ 2026-08-12 추가
    float     StallSeconds;            // ★ 2026-08-12 추가
    EFlightState State;
};
```

- `InputFlags`를 **비트 플래그로 압축**해 60Hz 전송의 대역폭을 줄입니다.
- `FVector_NetQuantize100`은 cm 단위 정밀도로 압축 전송하는 Unreal 내장 타입입니다.
- **`FFPGMove`에 위치를 넣지 않습니다.** 위치를 클라이언트가 보내면 텔레포트핵이 가능해집니다. **입력만 보내고 위치는 서버가 계산**합니다.
- `FFPGMove.DeltaTime` — 재실행(Replay) 시 각 Move가 **자신이 적용됐던 시간 폭**을 기억하고 있어야 같은 결과가 나옵니다. `CharacterMovementComponent`의 `SavedMove`와 같은 이유입니다.

> 🔴 **`BoostCooldownRemaining`과 `StallSeconds`가 원안에서 빠져 있었습니다** (2026-08-12, 구현 중 발견).
> 둘 다 **프레임을 넘어 누적되는 값**이라, 상태 구조체 밖에 있으면 화해 후 `PendingMoves`를 재실행할 때 원본과 다른 결과가 나옵니다. 쿨다운이 리셋돼 부스트가 무한이 되거나, 스톨 진입 시점이 매번 달라집니다.
> 증상이 "가끔 화면이 튄다"로만 나타나 추적이 극히 어려운 종류입니다.
>
> **이 구조체에 필드를 추가할 때의 판단 기준**: *"이 값이 없으면 재실행 결과가 달라지는가?"* 달라진다면 반드시 여기 넣어야 합니다.
> `FPG.Flight.SimulateMove.Replay` 테스트가 이 조건을 검사합니다 — 중간 상태로 되돌린 뒤 재실행해 원본과 **비트 단위로** 일치하는지 봅니다.

---

## 17.12 텔레메트리 이벤트

밸런싱의 유일한 객관적 근거입니다([10 §10.6](10_tech_stack.md)). **개인 식별 정보를 담지 않으며**, 옵트아웃을 제공합니다.

| 이벤트 | 필드 | 답하려는 질문 |
|---|---|---|
| `match_start` | mode, map, playerCount, aircraftId | 어떤 모드/기체가 실제로 선택되는가 |
| `match_end` | mode, map, durationSec, rank, kills, deaths | 세션 길이가 목표와 맞는가 |
| `poi_visit` | poiType, mapId, atSec, creditSpent | **POI 딜레마 가설이 작동하는가** ← 최우선 |
| `poi_skip` | poiType, distanceFromPath | 왜 안 들르는가 |
| `player_death` | cause, killerItemId, atSec, positionLayer | 어디서 죽는가 |
| `item_use` | itemId, hit(bool), targetDistance | 어떤 아이템이 안 쓰이는가 |
| `session_quit` | phase, atSec, mapProgress | **어디서 이탈하는가** ← 온보딩 개선 근거 |
| `tutorial_step` | stepId, completed, retries | 어느 조작에서 막히는가 |
| `settings_changed` | key, value | 어떤 옵션이 실제로 필요한가 |
| `fps_sample` | avgFps, gpuTier, resolution | 최적화 우선순위 |

> **`poi_visit` / `poi_skip` / `session_quit` 세 가지는 v1.0부터 반드시 수집**하십시오. 각각 이 게임의 핵심 설계 가설, 밸런스 문제, 온보딩 실패 지점을 직접 측정합니다.

---

## 17.13 문자열 테이블

```csv
# Localization/StringTable_KO.csv
Key,Text
AIRCRAFT_FALCON_NAME,팰컨
ITEM_GUIDED_MISSILE_NAME,유도 미사일
POI_REPAIR_NAME,정비소
TOAST_MODE_CHANGED,게임 모드 변경
TOAST_SETTINGS_RESET,설정이 변경되어 준비 상태가 해제되었습니다.
HUD_ALTITUDE_FORMAT,{0}m
LOBBY_LOCKED_TOOLTIP,전원 준비 완료 — 설정을 변경하려면 준비를 해제하세요
```

| 규칙 | 내용 |
|---|---|
| 언어 | `_KO` `_EN` `_ZH_CN` `_JA` |
| 서식 인자 | `{0}` `{1}` 순번 방식 (언어마다 어순이 다르므로 이름 있는 인자 권장) |
| 누락 검사 | CI에서 언어 간 키 집합 비교 → 누락 시 **빌드 실패** |
| 길이 여유 | UI 버튼은 한국어 기준 폭의 **1.3배**를 확보 → [09 §9.8](09_ui_ux_flow.md) |

---

## 17.14 검증 규칙 (`ValidateAll()`)

CI와 에디터 시작 시 자동 실행되며, 하나라도 실패하면 **빌드를 통과시키지 않습니다**.

| # | 규칙 |
|---|---|
| V1 | 모든 `Id`가 표 안에서 유일한가 |
| V2 | `DT_Aircraft`의 스탯 5개 합이 정확히 100인가 |
| V3 | 모든 `EffectClass` / `AbilityClass` / `BehaviorTree` 경로가 실제로 존재하는가 |
| V4 | `MeshPath` / `IconPath` / `PreviewPath` 에셋이 존재하는가 |
| V5 | `DT_Map.SupportedModes`의 모드가 `DT_Mode`에 존재하는가 |
| V6 | `DT_ItemDropRate` 각 행의 합이 100인가 |
| V7 | 모든 `NameKey`가 4개 언어 문자열 테이블에 존재하는가 |
| V8 | `UnlockLevel`이 `DT_LevelCurve` 범위 안인가 |
| V9 | `MinSpeed < MaxSpeed < BoostSpeed` 인가 |
| V10 | `ModeMask`가 `SpeedOnly`인 아이템이 전투 드롭 테이블에 없는가 |

> 이 10개 규칙이 **런타임 크래시의 상당 부분을 빌드 단계로 앞당깁니다.** 특히 V3·V4·V7은 "출시 빌드에서만 크래시"라는 최악의 상황을 막습니다.

### 구현 현황 (2026-08-11)

엔진 프로젝트가 생기기 전이라 **[`Tools/validate_data.py`](../Tools/validate_data.py)가 선행 구현**을 맡고 있습니다. [GitHub Actions](../.github/workflows/validate-data.yml)에서 `Config/DataTables/**` 변경 시 자동 실행됩니다.

| 상태 | 규칙 |
|---|---|
| ✅ 검사 중 | **V1 · V2 · V5 · V6 · V8 · V9** + V10(대리 검사) |
| ✅ 추가 검사 | T0(표 존재) · F1(BOM) · C1(`#` 주석) · E1(열거형) · E2(레벨 곡선 정합) · E3(부호) |
| ⏸ 보류 | **V3 · V4 · V7** — `Content/`·`Localization/` 필요 (M2) |

**엔진 도입 시 할 일**: 위 규칙을 `UFPGDataRegistry::ValidateAll()`로 이관하고 V3·V4·V7을 추가하십시오. 파이썬 스크립트는 CSV를 사람이 편집하는 한 계속 유용하므로(에디터를 안 켜도 검증됨) 폐기하지 말고 **양쪽을 유지**하는 편이 낫습니다.

> V10은 **대리 검사**입니다. 원 규칙은 "전투 드롭 테이블"을 대상으로 하지만 `DT_ItemDropRate`는 아이템별이 아닌 (Context × Grade) 확률표라 직접 검사할 대상이 없습니다. 현재는 `Category=RaceOnly` ↔ `ModeMask=SpeedOnly` 정합성으로 대체하고 있으며, 드롭 로직 구현 시 원 규칙으로 교체하십시오.

---

## 17.15 DT_Pilot / DT_PilotGear — 조종사 · 헬멧/옷 (2026-12-05 신설, D-34)

> 🔴 **P8** — 조종사와 장비는 **외형만** 바꿉니다. 능력치·가격 열을 넣지 마십시오 (검증 **E7** 이 막음).

### DT_Pilot.csv
| 열 | 타입 | 설명 |
|---|---|---|
| `Id` | FName | `PILOT_VEGA` 등 (행 이름) |
| `Callsign` | FString | `VEGA` — 에셋 경로의 `{CS}` 자리 |
| `DisplayName` | FString | 표시 이름 (TODO M2: 문자열 테이블 키) |
| `Sex` / `Origin` | FName | `F`·`M` / ISO 3166-1 alpha-2 |
| `PairAircraft` | FName | 짝 기체 (표시용, `DT_Aircraft` 에 있어야 함) |
| `CharacterClass` | FString | 메타휴먼 블루프린트 클래스 경로 |
| `SignatureColor` | RRGGBB | 개인 색 — 장비 재질 슬롯 3, 색 값 `PILOT` |
| `UnlockLevel` | int | 0 = 기본 제공 |
| `DefaultHelmet` / `DefaultSuit` | FName | `DT_PilotGear` 의 Helmet / Suit 행 |
| `HelmetFit` | `X;Y;Z;Scale[;Yaw]` | 헬멧 원점의 Body 컴포넌트 공간 위치(cm)·배율·방향(기본 90 = +Y 정면). `make_pilot_gear.ps1` 가 채움. 아트 값 |

### DT_PilotGear.csv
| 열 | 타입 | 설명 |
|---|---|---|
| `Id` | FName | `HELMET_JET_GREY`, `SUIT_COVERALL_OLIVE` 등 |
| `Slot` | FName | `Helmet` · `Suit` |
| `Style` | FName | 헬멧 `NONE`·`JET`·`OPEN`·`CLASSIC`, 옷 `CASUAL`·`COVERALL`·`TACTICAL` |
| `DisplayName` | FString | 표시 이름 |
| `MeshPath` | FString | 헬멧 = 공용 스태틱 메시, 옷 = `{CS}` 가 든 조종사별 스켈레탈 메시. 비면 메시 없음(헬멧 없음 · 메타휴먼 기본 옷) |
| `Color1~3` | RRGGBB · `PILOT` | 재질 슬롯 0·1·2 — 헬멧: 셸·바이저·테두리 / 옷: 원단·장갑·부츠·장구 |
| `HideHair` | bool | 헬멧이 머리카락 그룸을 숨기는가 |
| `HideOutfit` | bool | 메타휴먼 기본 옷을 숨기는가 |
| `UnlockLevel` | int | 0 = 기본 제공 |

검증 E7(`Tools/validate_data.py`): 능력치·가격 열 금지, `Slot` 값, 색 형식, 헬멧 경로에 `{CS}` 금지, `DefaultHelmet`·`DefaultSuit` 슬롯 일치, `PairAircraft` 존재, `HelmetFit` 형식.

## 17.16 DT_Emblem / DT_Team / DT_Squadron — 부대 엠블럼 · 팀 색 · 시안 부대 (2026-12-05 신설, D-35)

> 🔴 **P8** — 부대·엠블럼·팀 색은 **외형만** 바꿉니다. 능력치·가격 열을 넣지 마십시오 (검증 **E8** 이 막음).
> 엠블럼은 자유 이미지 업로드가 아니라 **조각 조합**입니다. 조합은 코드 한 줄 `FRAME.SYMBOL.FIELD.SYMBOLCOLOR.RIM` 로 오갑니다
> (예: `FRAME_SHIELD.SYM_HAWK.C_MAROON.C_IVORY.C_GOLD`) — 방 참가자 정보·맵 URL 옵션 `?FPGPlayEmblem=`·부대 DB 에 그대로 실립니다.

### DT_Emblem.csv — 엠블럼 조각
| 열 | 타입 | 설명 |
|---|---|---|
| `Id` | FName | `FRAME_SHIELD`, `SYM_HAWK`, `C_GOLD` 등 |
| `Kind` | FName | `Frame`(틀) · `Symbol`(문양) · `Color`(색) |
| `DisplayName` | FString | 표시 이름 (TODO M2: 문자열 테이블 키) |
| `Shape` | 점 목록 | Frame·Symbol — 100×100 칸(위가 y=0)의 다각형 꼭짓점 `x y x y …`. 다각형이 여럿이면 ` / `, `*` 로 시작하면 테두리 색 장식(예: 매의 부리). 단순 다각형(자기 교차 없음)이어야 함 |
| `Color` | RRGGBB | Color 행만 |
| `SymbolScale` | float | Frame 행만 — 문양을 가운데(50,50) 기준으로 줄이는 비율 0.3~1.0 (틀 안에 들어가게). 다른 행은 1. 아트 값 |
| `UnlockLevel` | int | 0 = 기본 제공 |

틀은 테두리(테두리색) + 안쪽 88% 바탕(바탕색) 두 층, 문양은 문양색, 장식은 테두리색으로 칠합니다 (`FPGEmblem::FieldInset`).
기체 위 메시와 UI 그림을 **같은 도형**에서 만들므로 화면마다 모양이 어긋나지 않습니다.

### DT_Team.csv — 팀 색
| 열 | 타입 | 설명 |
|---|---|---|
| `Id` | FName | `TEAM_RED` 등. **행 순서 = 팀 번호(0부터)** |
| `DisplayName` | FString | 레드 팀 등 |
| `Label` | FString | 이름표·로비용 영문 대문자 (`RED`) — 이름표 기본 폰트에 한글이 없음 |
| `Color` | RRGGBB | 기체 강조색(Accent 슬롯: 꼬리 끝·날개 끝 띠)·이름표·로비 |

### DT_Squadron.csv — 시안 부대
| 열 | 타입 | 설명 |
|---|---|---|
| `Id` | FName | `SQ_HAWK` 등 — 부대 DB 의 부대 ID 로도 씀 |
| `Name` | FString | 매 부대 등 |
| `Tag` | FString | 영문 대문자·숫자 2~5자, 이름표 `[HAWK]` |
| `Frame` · `Symbol` | FName | DT_Emblem 의 Frame · Symbol 행 |
| `FieldColor` · `SymbolColor` · `RimColor` | FName | DT_Emblem 의 Color 행. 바탕색 ≠ 문양색 |
| `Members` | `A;B;C` | 가상 부대원 콜사인. 첫 번째가 부대장 |

검증 E8(`Tools/validate_data.py`): 능력치·가격 열 금지, `Kind` 값, 도형 형식·0~100 범위, 색 형식, 팀 2~5개·색 중복 금지·`Label` 형식, 부대 태그 형식·중복, 조각 참조·종류, 바탕색≠문양색, 부대원 1명 이상.

### 부대 DB (세이브 슬롯 `FPGSquadronDb`, M3 전 오프라인 대역)
`UFPGSquadronDb` — `SaveVersion`(첫 필드) · `Squadrons[]`(Id·Name·Tag·EmblemCode·Members[]·PresetId·Version) · `Serial`.
`Members[0]` 이 부대장. 시안 부대는 시작할 때 DT_Squadron 으로 다시 채우되, 가입한 실제 플레이어는 남깁니다.
규칙(설계 값): 부대원 최대 30 · 이름 2~16자 · 태그 2~5자 · 한 사람 한 부대 · 엠블럼 변경은 부대장만 · 시안 부대 엠블럼 잠금.

## 17.17 DT_Paint — 기체 도장 (2026-12-05 신설, D-38)

> 🔴 **P8** — 도장은 **외형만** 바꿉니다. 능력치·가격 열을 넣지 마십시오 (검증 **E9** 가 막음).
> 한 사람의 도장이 **모든 기체에 공통**으로 적용됩니다. 몸통·날개(Body·Wing 슬롯)만 바뀌고 패널선·때 자국은 그대로,
> 팀전의 팀 색(Accent 슬롯: 꼬리 끝·날개 끝·미사일 머리)과 부대 엠블럼은 도장 위에 그대로 보입니다.

| 열 | 타입 | 설명 |
|---|---|---|
| `Id` | FName | `PAINT_DESERT` 등. **첫 행은 `PAINT_DEFAULT`(Color 비움)** = 기체 고유 도장 |
| `DisplayName` | FString | 표시 이름 (TODO M2: 문자열 테이블 키) |
| `Color` | RRGGBB | sRGB. 너무 밝은 색은 재질에서 선형 밝기 0.40 까지 회색 쪽으로 낮춤 (`FPGAircraftBody::PaintTarget`) |
| `UnlockLevel` | int | 0 = 기본 제공 |

검증 E9(`Tools/validate_data.py`): 능력치·가격 열 금지 · 첫 행은 색 없는 기본 도장 · 색 형식 · 색 중복 금지 · **DT_Team 팀 색과 같은 도장 금지**.
세이브: 프로필 v4 `PaintId` (§17.9). 경기 URL `?FPGPlayPaint=<Id>` — DT_Paint 에 있을 때만 받음. 없거나 잠긴 도장은 `PAINT_DEFAULT`.

## 17.18 DT_TeamRole — 팀전 역할 (2026-12-06 신설, D-40)

> 🔴 **P8** — 역할은 기체 스탯을 바꾸지 않습니다. 탐지·스텔스·골인 권한·역할 무기만 다릅니다. 모든 역할 무료.
> 팀당 역할 1명씩(5명 = 5역할). 표가 비면 D-37 규칙(누구나 골인, 탐지 제한 없음)으로 돌아갑니다.

| 열 | 타입 | 설명 |
|---|---|---|
| `Id` | FName | `ROLE_SENTINEL` 등 |
| `Order` | int | 선택 화면 순서 · 빈 역할 채우는 순서 |
| `Callsign` / `DisplayName` / `Short` | FString | 영문 이름 · 한국어 표시 이름 · 두 글자 약칭(아이콘 대신) |
| `Color` | RRGGBB | 역할 색 (선택 화면 띠·HUD) |
| `DetectRangeM` | float | 이 기체가 적을 탐지하는 반경 (m). 팀 누구라도 범위 안이면 팀 전체가 봄 |
| `Stealth` | Name | `None` · `Partial`(SeesPartialStealth 관측자 범위 안 또는 관측 팀 거점 근처에서만 보임) · `Full`(절대 안 보임) |
| `SeesPartialStealth` | bool | Partial 스텔스를 볼 수 있는가 (정찰) |
| `RevealNearEnemyBaseM` | float | Partial 스텔스가 상대 거점 중심에서 이 거리 안이면 드러남 |
| `CanCapture` | bool | 상대 거점 골인 승리 가능 (선봉만) |
| `RoleItem` | FName | 슬롯 3 에 넣는 역할 무기 (`DT_Item` Category=Role). 비우면 기총만 |
| `Summary` | FString | 선택 화면 설명 |

"보임" = 락온 가능 · 미니맵 적 표시 · 이름표 · 봇 조준 대상. 기체 자체는 눈에 보입니다(레이더 스텔스).
관련 `DT_CombatTuning`: `TEAM_RETALIATE_SEC`(봇이 자기를 맞힌 안 보이는 적에게 반격하는 시간) · `WARHEAD_FUSE_M` · `FLAK_FUSE_M`(근접 신관).

## 17.19 DT_Scenario / DT_ScenarioCast / DT_ScenarioLine — 시나리오 모드 (2026-12-07 신설, D-42)

> 기획·줄거리는 [19](19_scenario_mode.md). 행 순서가 아니라 **`Act`·`Order`** 순서가 해금 순서입니다 (`UFPGDataRegistry::GetScenarioIds`).
> 검증: C++ `FPGScenario::Validate`(ValidateAll · 테스트 `FPG.Scenario.Data`) · 파이썬 **E10**.
> 🔴 P8 — 보상은 XP·Sky Coin 뿐. 적 체력 배율은 **적에게만** 걸리고 플레이어 기체 스탯은 그대로입니다.

### DT_Scenario.csv — 미션

| 열 | 타입 | 설명 |
|---|---|---|
| `Id` | FName | `SC_A1_M1` (막 1 미션 1) |
| `Act` / `Order` | int | 막 · 막 안 순서. 겹치면 검증 실패 |
| `ActTitle` / `Title` | FString | 막 제목 · 미션 제목 |
| `MapId` | FName | `DT_MapLayout` 의 맵 |
| `Objective` | Name | `Destroy`(모든 파상 격추) · `Survive`(SurviveSec 버티기) · `Boss`(BossCast 격추) · `Reach`(링 순서대로, **마지막 링 = 적 거점** 골인) · `Defend`(우리 거점 체력이 남은 채 SurviveSec 버티기) |
| `TimeLimitSec` | float | 섬멸·에이스·돌파의 시간 제한 (필수) |
| `SurviveSec` | float | 생존·방어의 목표 시간 (필수) |
| `Lives` | int | 목숨 (≥1) |
| `AllyTeam` / `EnemyTeam` | int | `DT_Team` 행 번호 (0 RED · 1 BLUE · 3 GOLD · 4 VIOLET). 같으면 실패 |
| `Wingmen` | `A;B` | 아군 `DT_ScenarioCast` (D-43 부터 플레이어는 늘 잭이라 빠지는 사람 없음) |
| `EnemyCast` | `A;B` | 이름 있는 적 — 앞에서부터 파상 순서대로 이 이름·짝 기체로 나옴 |
| `EnemyAircraft` | `A;B` | 이름 없는 적이 돌아가며 타는 기체 |
| `EnemyPaint` | FName | 적 도장 (`DT_Paint`, 비우면 기체 고유) |
| `EnemyName` | ASCII | 이름 없는 적 이름표 앞부분 (`TARGET` → `TARGET-3`). 이름표 폰트에 한글이 없어 ASCII |
| `EnemyHpPct` | float | 적 체력 % (기체 BaseHP 기준) |
| `Waves` | `3;3;4` | 파상별 적 수. 지금 파상을 다 잡으면 다음 파상 |
| `BossCast` / `BossAircraft` / `BossHpPct` / `BossWave` | | 에이스 미션 — 누가 · 무슨 기체(비우면 조종사 짝 기체) · 체력 % · 몇 번째 파상에 함께 나오나 |
| `RingCount` | int | 돌파 링 수 (마지막이 적 거점) |
| `DefendHP` | float | 방어 거점 체력 |
| `FirstClearXp` / `FirstClearCoin` | int | 첫 클리어 보너스 (XP 항목 `MISSION`) |
| `Summary` | FString | 한 줄 줄거리 (메뉴·카운트다운) |
| `Rank` | FString | 이 미션을 깨면 잭이 받는 계급 (D-43). 비우면 진급 없음. 홈 부제의 "현재 계급" = 마지막으로 깬 미션의 Rank |
| `Medal` | FString | 이 미션을 깨면 받는 훈장 (D-43). **Rank·Medal 중 하나는 있어야 함** (E10 · 테스트). 표시만 — 보상·성능과 무관(P8) |
| `LoadingArt` | FString | 이 에피소드 로딩 화면 그림 (D-59) — `BATTLE`·`DAWN`·`SPACE`(타이틀 시안 텍스처 `T_FPG_TitleArt_<값>`). 비우면 평소 로딩 화면, 있으면 그림 + 시즌 전환 표지("SEASON 3" · 시즌 제목). 다른 값 = E10 · 테스트 실패. 지금은 `SC_A3_M1`(Season 3 첫 에피소드) 만 `SPACE` |

### DT_ScenarioCast.csv — 등장인물

| 열 | 설명 |
|---|---|
| `Id` | `CAST_VEGA` 등. `CAST_PLAYER`(주인공 잭 — 화자 이름은 이 행의 콜사인 `LANCER`, D-43) · `CAST_NARRATOR`(지문) |
| `Name` / `Callsign` / `Title` | 한글 이름 · 무전 콜사인(ASCII, 이름표에도 씀) · 직함 |
| `Faction` | `ALLY`(플레이어 부대) · `RIVAL`(라이벌 부대) · `ALLY_HQ` · `RIVAL_HQ` · `SERAK` · `NONE` (D-44 — 어느 쪽이 HAWKS 인지는 플레이어가 고름) |
| `Color` | RRGGBB — 자막의 화자 색 |
| `PilotId` | `DT_Pilot` (비행하는 인물만). 짝 기체 `PairAircraft` 를 탐 |
| `Squadron` | `DT_Squadron` — 꼬리 엠블럼 · 이름표 태그. **ALLY·RIVAL 인물은 비움** — `DT_ScenarioFaction` 의 Squadron 을 씀 |
| `Role` | `DT_TeamRole` — 1군·2군 안의 역할 (D-43, 설정·표시용) |
| `Aircraft` | `DT_Aircraft` — 이 인물이 윙맨일 때 타는 기체. 순서: 미션 지정 → `Aircraft` → 조종사 `PairAircraft` → FALCON |

### DT_ScenarioFaction.csv — 소속 부대 선택 (D-44)

시나리오 첫 화면에서 고르는 부대. 고른 행이 **우리**, 다른 행이 **라이벌**입니다. 정확히 2행 (E10 · `FPGScenario::Validate`).

| 열 | 설명 |
|---|---|
| `Id` | `HAWKS` · `EAGLES` — 세이브 `ScenarioFaction` 에 들어가는 값 |
| `Order` | 선택 화면 순서. 아직 안 골랐을 때의 기본은 첫 행 |
| `Unit` | `{ALLY}` / `{RIVAL}` — 부대 이름 (ASCII) |
| `Callsign` | `{ALLY_CS}` / `{RIVAL_CS}` — 무전 콜사인 앞부분 (`{RIVAL_CS} 2` → `EAGLE 2`, ASCII) |
| `Nation` | `{ALLY_NATION}` / `{RIVAL_NATION}` — 진영 (자유 연합 · 북방 동맹) |
| `Bird` | `{ALLY_BIRD}` / `{RIVAL_BIRD}` — 상징 새 (매 · 독수리) |
| `Squadron` | `DT_Squadron` — 이 부대 인물의 꼬리 엠블럼 |
| `Color` / `Summary` | 선택 화면 강조색 · 설명 |

**토큰** — `DT_ScenarioLine.Text` · `DT_ScenarioCast.Title` · `DT_Scenario.Summary`·`EnemyName` 에 부대 이름을 직접 쓰지 않고 위 토큰을 씁니다 (직접 쓰면 E10 · 테스트 `FPG.Scenario.Faction` 실패). 바꾸는 곳은 `FPGScenario::ApplyFactions` 하나. 한국어 조사가 붙는 토큰은 두 값의 받침이 같아야 합니다 (연합·동맹 = 받침 있음, 매·독수리 = 받침 없음).

### DT_ScenarioLine.csv — 대사

| 열 | 설명 |
|---|---|
| `Id` | `L_A1M1_01` |
| `MissionId` | 미션 |
| `Trigger` | `Briefing`(메뉴 브리핑) · `Intro`(도입 컷신) · `Start` · `Wave2` · `Wave3` · `Boss` · `Half`(진행 절반) · `Danger`(거점 체력 절반) · `Ally`(아군 첫 격추) · `Win` · `Lose` · `Outro`(성공 컷신) |
| `Speaker` | `DT_ScenarioCast` |
| `Text` | 대사. `{PLAYER}` = 플레이어 콜사인. 쉼표가 있으니 **항상 큰따옴표** |

한 미션에서 같은 Trigger 의 대사는 **행 순서대로** 이어서 나옵니다. 표시 시간은 글자 수에 비례(1.6초 + 글자당 0.075초, 2.6~7.5초 — 연출 값이라 코드).
관련 `DT_CombatTuning`: `SCN_COUNTDOWN_SEC` · `SCN_SPAWN_DIST_M` · `SCN_SPAWN_SPREAD_M` · `SCN_WAVE_GAP_SEC` · `SCN_RESPAWN_SEC` · `SCN_ESCORT_RADIUS_M` · `SCN_RING_RADIUS_M` · `SCN_RING_ALT_M` · `SCN_RING_SWAY_M` · `SCN_DEFEND_HIT` · `SCN_SURVIVE_MIN_ALIVE` · 영화식 연출(D-46) `SCN_CINE_BLEND_SEC`(컷신↔게임 화면 카메라 전환 초) · `SCN_CINE_GLIDE_MPS`(컷신 중 편대 비행 속도 m/s) · `SCN_CINE_GLIDE_MAX_SEC`(도입 편대가 날아 들어오는 최대 초).
