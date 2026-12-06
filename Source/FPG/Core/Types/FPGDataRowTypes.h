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
	RaceOnly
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
 * DT_TeamRole.csv — 5:5 팀전 역할 (D-40, 잠정). 행 순서 = 팀 안 자리 순서 (자리 k → 역할 k).
 * 이름(DisplayName·ClassName)은 가제 — 바꿀 때 이 표만 고칩니다. 코드는 Id 만 씁니다.
 * 수치 열은 역할 능력 설계값입니다. ⚠️ 2026-12-06 현재 전투기 선택 화면 표시만 쓰고 게임 규칙엔 아직 반영 전.
 */
USTRUCT(BlueprintType)
struct FFPGTeamRoleRow : public FTableRowBase
{
	GENERATED_BODY()

	/** 역할 이름 (가제) — 예: 워처 */
	UPROPERTY(EditAnywhere) FString DisplayName;
	/** 기종 분류 — 예: 정찰기 */
	UPROPERTY(EditAnywhere) FString ClassName;
	/** 영문 대문자 표기 (기본 폰트 영역) */
	UPROPERTY(EditAnywhere) FString Label;
	/** 역할 아이콘 글자 한 개 (KS X 1001 도형 — 기본 폰트 CJK 폴백에 있음) */
	UPROPERTY(EditAnywhere) FString Glyph;
	/** RRGGBB — 역할 아이콘 색 */
	UPROPERTY(EditAnywhere) FString Color;
	/** 한 줄 설명 — 수치는 넣지 않습니다 (아래 열에서 붙임) */
	UPROPERTY(EditAnywhere) FString Summary;
	/** 적 탐지 반경 (km) */
	UPROPERTY(EditAnywhere) float DetectRadiusKm = 10.f;
	/** 적 탐지에 잡히지 않음 */
	UPROPERTY(EditAnywhere) bool bStealth = false;
	/** 스텔스여도 적 본부 이 반경(km) 안에서는 드러남. 0 = 해당 없음 */
	UPROPERTY(EditAnywhere) float RevealRadiusKm = 0.f;
	/** 기본 미사일 수 */
	UPROPERTY(EditAnywhere) int32 MissileCount = 0;
	UPROPERTY(EditAnywhere) bool bGun = false;
	/** 고유 무기 이름. 비면 없음 */
	UPROPERTY(EditAnywhere) FString SpecialName;
	/** 고유 무기 쿨타임 (초) */
	UPROPERTY(EditAnywhere) float SpecialCooldown = 0.f;
	/** 고유 무기 폭발 반경 (m). 0 = 직격 */
	UPROPERTY(EditAnywhere) float SpecialRadiusM = 0.f;
	/** 고유 무기가 아군에게도 피해 */
	UPROPERTY(EditAnywhere) bool bFriendlyFire = false;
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
