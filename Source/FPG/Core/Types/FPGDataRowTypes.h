// FPG — DataTable 행 구조체와 공용 열거형.
//
// docs/16 §16.12의 Core/Types/ — "공용 enum, 구조체 (의존 없음)".
// 열거형 정의는 docs/17 §17.2, 열 정의는 docs/17 §17.3~§17.7을 따릅니다.
//
// 🔴 열을 추가·변경할 때는 반드시 docs/17을 함께 고치십시오.
//    여기와 CSV 헤더와 문서가 어긋나면 값이 조용히 기본값으로 떨어지고,
//    "CSV를 고쳤는데 게임이 안 변한다"는 추적하기 힘든 상황이 됩니다.
//    검증 규칙 E4(Tools/validate_data.py)가 DT_Flight에 대해 이걸 막아줍니다.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "FPGDataRowTypes.generated.h"

// ── 열거형 (docs/17 §17.2) ───────────────────────────────────
// 숫자가 아니라 **문자열로 저장**합니다. 숫자로 두면 나중에 순서가 바뀔 때
// 기존 데이터가 전부 어긋납니다.

UENUM(BlueprintType)
enum class EItemGrade : uint8
{
	Common,
	Rare,
	Epic,
	Legendary
};

UENUM(BlueprintType)
enum class EItemCategory : uint8
{
	Gun,
	Attack,
	Defense,
	Utility,
	RaceOnly,
	/** 팀전 역할 전용 무기 (D-40) — 상자·상점·최초 아이템 고르기에 나오지 않고 역할이 지급합니다. */
	Role
};

UENUM(BlueprintType)
enum class EModeMask : uint8
{
	All,
	BattleOnly,
	SpeedOnly,
	SingleOnly
};

// ── 행 구조체 ────────────────────────────────────────────────
//
// CSV의 **첫 열은 행 이름(RowName)** 이 되며 UPROPERTY로 선언하지 않습니다.
// 즉 DT_Aircraft.csv의 `Id` 열은 아래 구조체에 나타나지 않고 FName 키가 됩니다.

/** DT_Aircraft.csv — docs/17 §17.3 */
USTRUCT(BlueprintType)
struct FFPGAircraftRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere) FName NameKey;
	UPROPERTY(EditAnywhere) FName DescKey;

	/** 🔴 다섯 값의 합은 반드시 100입니다. P2W 방지의 핵심 (P8, 검증 규칙 V2). */
	UPROPERTY(EditAnywhere) int32 Speed = 0;
	UPROPERTY(EditAnywhere) int32 Accel = 0;
	UPROPERTY(EditAnywhere) int32 Turn = 0;
	UPROPERTY(EditAnywhere) int32 Durability = 0;
	UPROPERTY(EditAnywhere) int32 BoostPower = 0;

	UPROPERTY(EditAnywhere) float BaseHP = 100.f;

	UPROPERTY(EditAnywhere) float MaxSpeed = 0.f;
	UPROPERTY(EditAnywhere) float MinSpeed = 0.f;
	UPROPERTY(EditAnywhere) float BoostSpeed = 0.f;

	UPROPERTY(EditAnywhere) float RollRate = 0.f;
	UPROPERTY(EditAnywhere) float PitchRate = 0.f;
	UPROPERTY(EditAnywhere) float YawRate = 0.f;

	UPROPERTY(EditAnywhere) float BoostDuration = 0.f;
	UPROPERTY(EditAnywhere) float BoostCooldown = 0.f;

	UPROPERTY(EditAnywhere) int32 ExtraItemSlots = 0;

	/** 에셋이 아직 없어 비어 있을 수 있습니다. 검증 V3·V4는 "비어 있지 않으면 존재해야 한다"로 구현하십시오. */
	UPROPERTY(EditAnywhere) FSoftClassPath AbilityClass;
	UPROPERTY(EditAnywhere) FSoftObjectPath MeshPath;
	UPROPERTY(EditAnywhere) FSoftObjectPath IconPath;

	/** 0 = 기본 제공. 곡선(DT_LevelCurve)에 없는 것이 정상입니다 (D-14). */
	UPROPERTY(EditAnywhere) int32 UnlockLevel = 0;

	UPROPERTY(EditAnywhere) int32 StorePrice_Same = 0;
	UPROPERTY(EditAnywhere) int32 StorePrice_Upgrade = 0;

	/** 경기 중 비행기 마켓 등급 — Base / Upper / Premium (07 §7.8). 프리미엄도 스탯 합 100 (P8). */
	UPROPERTY(EditAnywhere) FName Tier;
	/** 비행기 마켓 가격 (세션 크레딧). */
	UPROPERTY(EditAnywhere) int32 MarketPrice = 0;
	/** 특수 성능 — 세미콜론 목록: STEALTH · SLOT_PLUS · GUIDED_ROCKETS · MISSILE_PLUS · FLARE_PLUS · GUN_PLUS */
	UPROPERTY(EditAnywhere) FString Perks;
};

/** DT_Item.csv — docs/17 §17.4 */
USTRUCT(BlueprintType)
struct FFPGItemRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere) EItemCategory Category = EItemCategory::Attack;
	UPROPERTY(EditAnywhere) EItemGrade Grade = EItemGrade::Common;

	UPROPERTY(EditAnywhere) FSoftClassPath EffectClass;

	/** 🔴 음수 = 회복입니다 (docs/17 §17.4 규약). 회복 전용 열을 따로 두지 않습니다. */
	UPROPERTY(EditAnywhere) float Damage = 0.f;

	/** −1 = 무한. */
	UPROPERTY(EditAnywhere) int32 Ammo = 0;

	UPROPERTY(EditAnywhere) float Cooldown = 0.f;

	/** 0 = 히트스캔. */
	UPROPERTY(EditAnywhere) float Range = 0.f;
	UPROPERTY(EditAnywhere) float ProjectileSpeed = 0.f;

	UPROPERTY(EditAnywhere) bool RequiresLockOn = false;

	UPROPERTY(EditAnywhere) float Duration = 0.f;
	UPROPERTY(EditAnywhere) float Radius = 0.f;

	UPROPERTY(EditAnywhere) EModeMask ModeMask = EModeMask::All;

	UPROPERTY(EditAnywhere) int32 ShopPrice = 0;

	/** 상대에게 경고가 뜨는 선행 시간 (docs/06 밸런싱 원칙 1). */
	UPROPERTY(EditAnywhere) float WarnBeforeFire = 0.f;
};

/** DT_Module.csv — docs/17 §17.5 */
USTRUCT(BlueprintType)
struct FFPGModuleRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere) FName NameKey;
	UPROPERTY(EditAnywhere) int32 UnlockLevel = 0;
	UPROPERTY(EditAnywhere) int32 CoinPrice = 0;
	UPROPERTY(EditAnywhere) int32 InGamePrice = 0;

	/** "스탯:배율" 세미콜론 구분. 덧셈이 아니라 **곱셈**입니다 (docs/17 §17.5). */
	UPROPERTY(EditAnywhere) FString StatModifiers;
};

/**
 * `Id,Value` 두 열짜리 표의 공용 행.
 * DT_Flight · DT_Economy · DT_Progression · DT_DifficultyScaling이 이 형태입니다.
 */
USTRUCT(BlueprintType)
struct FFPGValueRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere) float Value = 0.f;
};

/** DT_ItemDropRate.csv — 상황(Context)별 등급 확률(%) (docs/06 §6.4). 행 합계 100 (V6). */
USTRUCT(BlueprintType)
struct FFPGItemDropRateRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere) float Common = 0.f;
	UPROPERTY(EditAnywhere) float Rare = 0.f;
	UPROPERTY(EditAnywhere) float Epic = 0.f;
	UPROPERTY(EditAnywhere) float Legendary = 0.f;
};

/** DT_Poi.csv — 주요 장소 (docs/05 §5.2). */
USTRUCT(BlueprintType)
struct FFPGPoiRow : public FTableRowBase
{
	GENERATED_BODY()

	/** AircraftStore / WeaponShop / RepairBay — DT_MapLayout 의 Poi 행 Shape 와 같은 값. */
	UPROPERTY(EditAnywhere) FName Type;
	UPROPERTY(EditAnywhere) FString NameKey;
	UPROPERTY(EditAnywhere) FString IconPath;
	/** 정박 속도 상한 (cm/s). */
	UPROPERTY(EditAnywhere) float DockSpeedLimit = 0.f;
	/** 이만큼 머물러야 정박 완료 (초). */
	UPROPERTY(EditAnywhere) float DockTimeSec = 0.f;
	UPROPERTY(EditAnywhere) int32 BaseRepairCost = 0;
	/** 방문마다 수리비 배율 (docs/04 §4.1 — 1.6배씩 증가). */
	UPROPERTY(EditAnywhere) float RepairCostMultiplier = 1.f;
	UPROPERTY(EditAnywhere) int32 BoostRefillCost = 0;
	UPROPERTY(EditAnywhere) int32 AmmoRefillCost = 0;
};

/** DT_Mode.csv — 모드 규칙 (docs/04). */
USTRUCT(BlueprintType)
struct FFPGModeRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere) FString GameModeClass;
	/** −1 = 무제한. */
	UPROPERTY(EditAnywhere) int32 Lives = 0;
	UPROPERTY(EditAnywhere) float RespawnDelay = 0.f;
	UPROPERTY(EditAnywhere) float InvulnDuration = 0.f;
	UPROPERTY(EditAnywhere) float TimeLimitSec = 0.f;
	UPROPERTY(EditAnywhere) float SuddenDeathAtSec = 0.f;
	UPROPERTY(EditAnywhere) float HardCutSec = 0.f;
	UPROPERTY(EditAnywhere) int32 TeamCountMin = 0;
	UPROPERTY(EditAnywhere) int32 TeamCountMax = 0;
	UPROPERTY(EditAnywhere) bool AllowFriendlyFire = false;
	UPROPERTY(EditAnywhere) FString ScoreTable;
	/** 경기 전 카운트다운 (docs/09 §9.1 "3초 카운트다운"). 0 이면 바로 시작. */
	UPROPERTY(EditAnywhere) float CountdownSec = 0.f;

	// ── 라운드제 팀전 (BattleTeam, D-37). 다른 모드는 0 ──
	/** 팀당 인원 (5 = 5:5). 빈자리는 봇이 채웁니다. */
	UPROPERTY(EditAnywhere) int32 TeamSize = 0;
	/** 이 판 수를 먼저 이기면 경기 승리 (4 = 7판 4선승). */
	UPROPERTY(EditAnywhere) int32 RoundsToWin = 0;
	UPROPERTY(EditAnywhere) int32 MaxRounds = 0;
	/** 방에서 전원 준비 뒤 조종사·전투기·아이템을 고르는 시간 (초). */
	UPROPERTY(EditAnywhere) float SelectSec = 0.f;
	/** 판 사이 대기 (초) — 이때만 아이템을 바꿀 수 있습니다. */
	UPROPERTY(EditAnywhere) float IntermissionSec = 0.f;
	/** 최초 아이템 수. */
	UPROPERTY(EditAnywhere) int32 StartItemCount = 0;
};

/**
 * DT_LevelCurve.csv — 레벨 곡선 (docs/07 §7.4, D-14). 행 이름 = Level.
 * CumulativeXP = 그 레벨에 "도달"하는 데 필요한 누적 XP (L1 = 0).
 */
USTRUCT(BlueprintType)
struct FFPGLevelCurveRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere) int32 RequiredXP = 0;
	UPROPERTY(EditAnywhere) int32 CumulativeXP = 0;
};

/**
 * DT_MapLayout — 맵 블록아웃 배치 (docs/05 §5.6, D-17).
 *
 * 좌표(`Points`)는 **디자인 시안의 픽셀 좌표** 그대로입니다. Claude Design 캔버스의
 * 맵 보드에서 읽은 값을 옮겨 적으면 되고, 맵별 `Meta` 행의 배율(m/px)로 월드 좌표가 됩니다.
 * 시안 위쪽 = 북쪽 = 월드 +X, 시안 오른쪽 = 동쪽 = 월드 +Y.
 *
 * 형식: `x:y;x:y;...` (세미콜론으로 점 구분). 길이·높이 열은 전부 **미터**.
 * Kind 별 열 사용법은 Config/DataTables/README.md 를 보십시오.
 */
USTRUCT(BlueprintType)
struct FFPGMapLayoutRow : public FTableRowBase
{
	GENERATED_BODY()

	/** MAP_NEW_YORK 등 (D-17 예약 ID). */
	UPROPERTY(EditAnywhere) FName MapId;

	/** Meta · Area · Landmark · Cluster · Mountain · Wall · Gate · Route · Poi · Zone */
	UPROPERTY(EditAnywhere) FName Kind;

	/** Kind 별 세부 형태 (예: Area=Polygon/Ellipse/River, Gate=Start/Checkpoint/Finish). */
	UPROPERTY(EditAnywhere) FName Shape;

	/** 월드에 띄울 라벨 (ASCII — 기본 TextRender 폰트에 한글 글리프가 없습니다). */
	UPROPERTY(EditAnywhere) FString Label;

	UPROPERTY(EditAnywhere) FString Points;

	UPROPERTY(EditAnywhere) float Width = 0.f;
	UPROPERTY(EditAnywhere) float Height = 0.f;
	UPROPERTY(EditAnywhere) float Altitude = 0.f;
	UPROPERTY(EditAnywhere) int32 Count = 0;

	/** #RRGGBB */
	UPROPERTY(EditAnywhere) FString Color;
};

/**
 * DT_Pilot.csv — 조종사 8명 (docs/17 §17.15, D-32 · D-34).
 * 🔴 P8 — 조종사는 외형·연출만 바꿉니다. 능력치 열을 추가하지 마십시오 (Tools/validate_data.py E7).
 */
USTRUCT(BlueprintType)
struct FFPGPilotRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere) FString Callsign;
	/** 표시 이름 — TODO(M2): 문자열 테이블 키로 바꿉니다 (docs/09 §9.8). */
	UPROPERTY(EditAnywhere) FString DisplayName;
	/** F · M */
	UPROPERTY(EditAnywhere) FName Sex;
	/** ISO 3166-1 alpha-2 */
	UPROPERTY(EditAnywhere) FName Origin;
	/** 짝 기체 — 표시·추천용. 고른 기체를 바꾸지 않습니다. */
	UPROPERTY(EditAnywhere) FName PairAircraft;
	/** 메타휴먼 블루프린트 클래스 경로 (…/BP_MHC_<CS>.BP_MHC_<CS>_C). */
	UPROPERTY(EditAnywhere) FString CharacterClass;
	/** RRGGBB — 개인 색 (비행운·장비 강조색 "PILOT"). */
	UPROPERTY(EditAnywhere) FString SignatureColor;
	UPROPERTY(EditAnywhere) int32 UnlockLevel = 0;
	UPROPERTY(EditAnywhere) FName DefaultHelmet;
	UPROPERTY(EditAnywhere) FName DefaultSuit;
	/**
	 * 헬멧 맞춤 — `X;Y;Z;Scale` = 헬멧 원점의 Body 컴포넌트 공간 위치(cm, 기준 자세)와 균일 배율.
	 * 비어 있으면 head 뼈 위치로 추정합니다. Tools/metahuman/make_pilot_gear.py 가 머리 형상을 재서 채웁니다.
	 * 아트 값이라 밸런스(P5) 대상이 아닙니다.
	 */
	UPROPERTY(EditAnywhere) FString HelmetFit;
};

/**
 * DT_PilotGear.csv — 조종사 헬멧·옷 (docs/17 §17.15, D-34).
 * 🔴 P8 — 외형 전용. 스탯 열 금지.
 */
USTRUCT(BlueprintType)
struct FFPGPilotGearRow : public FTableRowBase
{
	GENERATED_BODY()

	/** Helmet · Suit */
	UPROPERTY(EditAnywhere) FName Slot;
	/** 모양 — 헬멧 NONE·JET·OPEN·CLASSIC, 옷 CASUAL·COVERALL·TACTICAL. 에셋 생성 스크립트가 씁니다. */
	UPROPERTY(EditAnywhere) FName Style;
	UPROPERTY(EditAnywhere) FString DisplayName;
	/** 헬멧 = 스태틱 메시, 옷 = 스켈레탈 메시(조종사 체형별 — `{CS}` 를 콜사인으로 바꿈). 비면 메시 없음. */
	UPROPERTY(EditAnywhere) FString MeshPath;
	/** RRGGBB 또는 PILOT(조종사 개인 색). 재질 슬롯 0·1·2 — 헬멧: 셸·바이저·테두리, 옷: 원단·장갑/부츠·장구. */
	UPROPERTY(EditAnywhere) FString Color1;
	UPROPERTY(EditAnywhere) FString Color2;
	UPROPERTY(EditAnywhere) FString Color3;
	/** 헬멧이 머리카락을 덮는가 (머리카락 그룸을 숨김). */
	UPROPERTY(EditAnywhere) bool HideHair = false;
	/** 메타휴먼 기본 옷을 숨기는가. */
	UPROPERTY(EditAnywhere) bool HideOutfit = false;
	UPROPERTY(EditAnywhere) int32 UnlockLevel = 0;
};

/**
 * DT_Emblem.csv — 부대 엠블럼 조각 (docs/17 §17.16, D-35).
 * 엠블럼은 자유 업로드가 아니라 틀(Frame) · 문양(Symbol) · 색(Color) 세 종류 조각의 조합입니다.
 * 🔴 P8 — 외형 전용. 스탯 열 금지.
 */
USTRUCT(BlueprintType)
struct FFPGEmblemPartRow : public FTableRowBase
{
	GENERATED_BODY()

	/** Frame · Symbol · Color */
	UPROPERTY(EditAnywhere) FName Kind;
	/** 표시 이름 — TODO(M2): 문자열 테이블 키로 바꿉니다 (docs/09 §9.8). */
	UPROPERTY(EditAnywhere) FString DisplayName;
	/**
	 * 모양 (Frame·Symbol) — 100×100 칸(위가 y=0)의 다각형 꼭짓점 `x y x y ...`.
	 * 다각형이 여럿이면 ` / ` 로 나눕니다. `*` 로 시작하는 다각형은 테두리 색(장식)으로 칠합니다.
	 */
	UPROPERTY(EditAnywhere) FString Shape;
	/** RRGGBB (Color) */
	UPROPERTY(EditAnywhere) FString Color;
	/** Frame 전용 — 문양을 가운데 기준으로 줄이는 비율 (틀 안에 들어가게). 다른 행은 1. 아트 값. */
	UPROPERTY(EditAnywhere) float SymbolScale = 1.f;
	UPROPERTY(EditAnywhere) int32 UnlockLevel = 0;
};

/**
 * DT_TeamRole.csv — 5:5 팀전 역할 (D-40). 팀마다 역할당 1명. 이름은 가제 — 화면 표시는 전부 이 표에서 읽습니다.
 * 거리 단위 m. 수치는 밸런스 값이라 코드에 두지 않습니다 (P5).
 */
USTRUCT(BlueprintType)
struct FFPGTeamRoleRow : public FTableRowBase
{
	GENERATED_BODY()

	/** 고르기 화면·필터 순서 */
	UPROPERTY(EditAnywhere) int32 Order = 0;
	/** 영문 콜사인 (크게 쓰는 이름) */
	UPROPERTY(EditAnywhere) FString Callsign;
	UPROPERTY(EditAnywhere) FString DisplayName;
	/** 두 글자 약칭 (칸 머리·미니맵) */
	UPROPERTY(EditAnywhere) FString Short;
	/** RRGGBB — 역할 아이콘 색 */
	UPROPERTY(EditAnywhere) FString Color;
	/** 이 역할 기체가 적을 탐지하는 반경 (m). 팀 전체가 공유합니다. */
	UPROPERTY(EditAnywhere) float DetectRangeM = 10000.f;
	/** None · Partial(선봉 — 상대 정찰기 범위·상대 거점 근처에서 드러남) · Full(어떤 탐지에도 안 잡힘) */
	UPROPERTY(EditAnywhere) FName Stealth = TEXT("None");
	/** Partial 스텔스를 볼 수 있는가 (정찰기) */
	UPROPERTY(EditAnywhere) bool SeesPartialStealth = false;
	/** Partial 스텔스가 상대 거점에서 이 거리(m) 안이면 드러남 */
	UPROPERTY(EditAnywhere) float RevealNearEnemyBaseM = 0.f;
	/** 상대 거점 골인으로 판을 이길 수 있는가 */
	UPROPERTY(EditAnywhere) bool CanCapture = false;
	/** 역할 전용 무기 (DT_Item, Category=Role) — 슬롯 3. 없으면 비움 */
	UPROPERTY(EditAnywhere) FName RoleItem;
	UPROPERTY(EditAnywhere) FString Summary;
};

/** DT_Team.csv — 팀전 팀 색 (docs/04 §4.6, D-35). 행 순서 = 팀 번호(0부터). 최대 5팀. */
USTRUCT(BlueprintType)
struct FFPGTeamRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere) FString DisplayName;
	/** 이름표·로비에 쓰는 짧은 영문 표기 (기본 폰트에 한글이 없는 곳). */
	UPROPERTY(EditAnywhere) FString Label;
	/** RRGGBB — 기체 강조색(Accent)·이름표·로비 표시 */
	UPROPERTY(EditAnywhere) FString Color;
};

/**
 * DT_Paint.csv — 기체 도장 (D-38). 외형 전용 (P8) — 능력치·가격 열을 두지 않습니다.
 * 한 사람의 도장이 모든 기체에 적용됩니다. Color 가 비면 기체 고유 도장(구운 텍스처 그대로).
 * 팀전에서도 도장은 그대로이고, 꼬리 끝·날개 끝·미사일 머리(Accent)만 팀 색이 됩니다.
 */
USTRUCT(BlueprintType)
struct FFPGPaintRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere) FString DisplayName;
	/** RRGGBB (sRGB). 비면 기본 도장. 너무 밝은 색은 재질에서 회색 쪽으로 낮춥니다 (FPGAircraftBody::PaintTarget). */
	UPROPERTY(EditAnywhere) FString Color;
	UPROPERTY(EditAnywhere) int32 UnlockLevel = 0;
};

/**
 * DT_Squadron.csv — 미리 만들어 둔 시안 부대 (매·독수리·번개·별, D-35).
 * 오프라인 스텁(M3 전)에서는 가입해 볼 수 있는 부대이자 봇의 소속 부대입니다. 부대장·부대원은 가상 조종사.
 */
USTRUCT(BlueprintType)
struct FFPGSquadronPresetRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere) FString Name;
	/** 부대 태그 — 대문자·숫자 2~5자 (이름표 `[HAWK]`) */
	UPROPERTY(EditAnywhere) FString Tag;
	UPROPERTY(EditAnywhere) FName Frame;
	UPROPERTY(EditAnywhere) FName Symbol;
	UPROPERTY(EditAnywhere) FName FieldColor;
	UPROPERTY(EditAnywhere) FName SymbolColor;
	UPROPERTY(EditAnywhere) FName RimColor;
	/** 가상 부대원 콜사인 `A;B;C` — 첫 번째가 부대장 */
	UPROPERTY(EditAnywhere) FString Members;
};

/**
 * DT_Scenario.csv — 시나리오 모드 미션 (D-42, docs/19). 막(Act)·순서(Order) 순으로 해금됩니다.
 * 목록 문자열은 `;` 로 나눕니다. 수치는 밸런스 값이라 코드에 두지 않습니다 (P5).
 */
USTRUCT(BlueprintType)
struct FFPGScenarioRow : public FTableRowBase
{
	GENERATED_BODY()

	/** 1~3 */
	UPROPERTY(EditAnywhere) int32 Act = 1;
	/** 막 안 순서 1~ */
	UPROPERTY(EditAnywhere) int32 Order = 1;
	UPROPERTY(EditAnywhere) FString ActTitle;
	UPROPERTY(EditAnywhere) FString Title;
	/** DT_MapLayout 의 MapId */
	UPROPERTY(EditAnywhere) FName MapId;
	/** Destroy · Survive · Boss · Reach · Defend */
	UPROPERTY(EditAnywhere) FName Objective;
	/** 0 = 제한 없음. 넘기면 실패 (생존·방어는 SurviveSec 이 곧 목표) */
	UPROPERTY(EditAnywhere) float TimeLimitSec = 0.f;
	UPROPERTY(EditAnywhere) float SurviveSec = 0.f;
	UPROPERTY(EditAnywhere) int32 Lives = 3;
	/** DT_Team 행 순서 — 플레이어·윙맨 / 적 */
	UPROPERTY(EditAnywhere) int32 AllyTeam = 1;
	UPROPERTY(EditAnywhere) int32 EnemyTeam = 0;
	/** DT_ScenarioCast ID `;` — 윙맨 */
	UPROPERTY(EditAnywhere) FString Wingmen;
	/** 이름 있는 적 (DT_ScenarioCast) — 첫 파상부터 순서대로 이 이름을 씁니다 */
	UPROPERTY(EditAnywhere) FString EnemyCast;
	/** 이름 없는 적 기체 `;` (돌아가며) */
	UPROPERTY(EditAnywhere) FString EnemyAircraft;
	/** DT_Paint — 비우면 기본 도장 */
	UPROPERTY(EditAnywhere) FName EnemyPaint;
	/** 이름 없는 적의 이름표 (ASCII) — TARGET-3 */
	UPROPERTY(EditAnywhere) FString EnemyName;
	/** 적 체력 = 기체 BaseHP × % / 100 */
	UPROPERTY(EditAnywhere) float EnemyHpPct = 100.f;
	/** 파상별 적 수 `3;3;4`. 생존·방어는 마지막 파상을 반복합니다 */
	UPROPERTY(EditAnywhere) FString Waves;
	/** 에이스 (DT_ScenarioCast) — Boss 목표에서 이 적을 격추하면 성공 */
	UPROPERTY(EditAnywhere) FName BossCast;
	/** 비우면 BossCast 조종사의 짝 기체 (DT_Pilot.PairAircraft) */
	UPROPERTY(EditAnywhere) FName BossAircraft;
	UPROPERTY(EditAnywhere) float BossHpPct = 100.f;
	/** 에이스가 함께 나오는 파상 (1부터) */
	UPROPERTY(EditAnywhere) int32 BossWave = 1;
	/** 돌파 링 개수 (Reach) */
	UPROPERTY(EditAnywhere) int32 RingCount = 0;
	/** 방어 거점 체력 (Defend) */
	UPROPERTY(EditAnywhere) float DefendHP = 0.f;
	/** 첫 클리어 보너스 (P8 — XP·Sky Coin 만) */
	UPROPERTY(EditAnywhere) int32 FirstClearXp = 0;
	UPROPERTY(EditAnywhere) int32 FirstClearCoin = 0;
	/** 목표 한 줄 (브리핑·목표 패널) */
	UPROPERTY(EditAnywhere) FString Summary;
	/** 이 미션을 깨면 주인공(잭)이 받는 계급 — 비우면 진급 없음 (D-42 개편, 이야기용 글자 · 스탯 없음 P8) */
	UPROPERTY(EditAnywhere) FString Rank;
	/** 이 미션을 깨면 받는 훈장 — 비우면 없음 */
	UPROPERTY(EditAnywhere) FString Medal;
	/** 이 에피소드 로딩 화면 그림 (D-59) — BATTLE·DAWN·SPACE(타이틀 시안). 비우면 평소 로딩 화면. 있으면 시즌 전환 표지도 띄움. */
	UPROPERTY(EditAnywhere) FString LoadingArt;
};

/**
 * DT_ScenarioFaction.csv — 시나리오 첫 화면에서 고르는 소속 부대 (D-44). 행 ID = HAWKS · EAGLES.
 * 고른 행이 "우리"({ALLY}…), 다른 행이 "라이벌"({RIVAL}…)이 됩니다. 시나리오 문구의 토큰을 이 표로 바꿉니다.
 */
USTRUCT(BlueprintType)
struct FFPGScenarioFactionRow : public FTableRowBase
{
	GENERATED_BODY()

	/** 선택 화면 순서 */
	UPROPERTY(EditAnywhere) int32 Order = 0;
	/** {ALLY} / {RIVAL} — 부대 이름 (ASCII) */
	UPROPERTY(EditAnywhere) FString Unit;
	/** {ALLY_CS} / {RIVAL_CS} — 무전 콜사인 앞부분 (ASCII, "EAGLE 2") */
	UPROPERTY(EditAnywhere) FString Callsign;
	/** {ALLY_NATION} / {RIVAL_NATION} — 소속 진영 */
	UPROPERTY(EditAnywhere) FString Nation;
	/** {ALLY_BIRD} / {RIVAL_BIRD} — 부대 상징 새 */
	UPROPERTY(EditAnywhere) FString Bird;
	/** DT_Squadron — 이 부대 인물들의 꼬리 엠블럼 */
	UPROPERTY(EditAnywhere) FName Squadron;
	/** RRGGBB — 선택 화면 강조색 */
	UPROPERTY(EditAnywhere) FString Color;
	/** 선택 화면 설명 */
	UPROPERTY(EditAnywhere) FString Summary;
};

/** DT_ScenarioCast.csv — 시나리오 등장인물 (D-42). PilotId 는 메타휴먼 조종사 모델이 있는 인물만 (임시 대역 포함). */
USTRUCT(BlueprintType)
struct FFPGScenarioCastRow : public FTableRowBase
{
	GENERATED_BODY()

	/** 한글 이름 (비면 콜사인만) */
	UPROPERTY(EditAnywhere) FString Name;
	/** ASCII — 이름표·자막 머리 */
	UPROPERTY(EditAnywhere) FString Callsign;
	/** ALLY(플레이어 부대) · RIVAL(라이벌 부대) · ALLY_HQ · RIVAL_HQ · SERAK · NONE (D-44 — 어느 쪽이 HAWKS 인지는 플레이어가 고름) */
	UPROPERTY(EditAnywhere) FName Faction;
	UPROPERTY(EditAnywhere) FString Title;
	/** RRGGBB — 자막 화자 색 */
	UPROPERTY(EditAnywhere) FString Color;
	/** DT_Pilot (비행하는 인물) */
	UPROPERTY(EditAnywhere) FName PilotId;
	/** DT_Squadron — 꼬리 엠블럼. ALLY·RIVAL 인물은 비우고 DT_ScenarioFaction 의 Squadron 을 씀 (D-44) */
	UPROPERTY(EditAnywhere) FName Squadron;
	/** DT_TeamRole — 부대 안 역할 (1군·2군이 역할 5종씩, D-42 개편). 지금은 표시·기획용 */
	UPROPERTY(EditAnywhere) FName Role;
	/** DT_Aircraft — 윙맨·적으로 날 때의 기체. 비우면 PilotId 의 짝 기체, 그것도 없으면 FALCON */
	UPROPERTY(EditAnywhere) FName Aircraft;
};

/**
 * DT_ScenarioLine.csv — 브리핑·컷신·무전 대사 한 줄 (D-42). 같은 미션·같은 Trigger 안에서는 CSV 순서대로 나옵니다.
 * Trigger: Briefing · Intro · Start · Wave2 · Wave3 · Boss · Half · Danger · Ally · Win · Lose · Outro
 * Text 의 {PLAYER} 는 플레이어 콜사인으로 바뀝니다.
 */
USTRUCT(BlueprintType)
struct FFPGScenarioLineRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere) FName MissionId;
	UPROPERTY(EditAnywhere) FName Trigger;
	/** DT_ScenarioCast */
	UPROPERTY(EditAnywhere) FName Speaker;
	UPROPERTY(EditAnywhere) FString Text;
};
