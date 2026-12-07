#include "Core/Services/FPGDataRegistry.h"
#include "Gameplay/FPGScenario.h"

#include "Combat/FPGHealthComponent.h"
#include "Engine/DataTable.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

DEFINE_LOG_CATEGORY_STATIC(LogFPGData, Log, All);

namespace
{
	/** DT_Flight의 키 이름. FFPGFlightParams의 필드와 1:1로 대응합니다. */
	namespace FlightKeys
	{
		static const FName CruiseSpeed(TEXT("CRUISE_SPEED"));
		static const FName AccelThrust(TEXT("ACCEL_THRUST"));
		static const FName DecelBrake(TEXT("DECEL_BRAKE"));
		static const FName ThrottleRate(TEXT("THROTTLE_RATE"));
		static const FName RollMaxAngle(TEXT("ROLL_MAX_ANGLE"));
		static const FName BankTurnAt30(TEXT("BANK_TURN_RATE_AT_30DEG"));
		static const FName BankTurnAt75(TEXT("BANK_TURN_RATE_AT_75DEG"));
		static const FName AttitudeInertia(TEXT("ATTITUDE_INERTIA_SEC"));
		static const FName SpeedLossRoll(TEXT("SPEED_LOSS_ROLL_PCT"));
		static const FName SpeedLossVector(TEXT("SPEED_LOSS_VECTOR_PCT"));
		static const FName SpeedLossMax(TEXT("SPEED_LOSS_MAX_PCT"));
		static const FName DiveAccelBonus(TEXT("DIVE_ACCEL_BONUS"));
		static const FName DiveAccelRefPitch(TEXT("DIVE_ACCEL_REF_PITCH"));
		static const FName StallSpeed(TEXT("STALL_SPEED"));
		static const FName StallEnterSec(TEXT("STALL_ENTER_SEC"));
		static const FName StallRecoverSpeed(TEXT("STALL_RECOVER_SPEED"));
		static const FName StallInputScale(TEXT("STALL_INPUT_SCALE"));
		static const FName StallNoseDownRate(TEXT("STALL_NOSE_DOWN_RATE"));
		static const FName AltitudeCeilingM(TEXT("ALTITUDE_CEILING_M"));
		static const FName AltitudeCeilingMult(TEXT("ALTITUDE_CEILING_POWER_MULT"));
	}

	/** DT_Health의 키. FFPGHealthTuning의 필드와 1:1 대응합니다. */
	namespace HealthKeys
	{
		static const FName DamagedThreshold(TEXT("DAMAGED_THRESHOLD_PCT"));
		static const FName CriticalThreshold(TEXT("CRITICAL_THRESHOLD_PCT"));
		static const FName DamagedMaxSpeed(TEXT("DAMAGED_MAX_SPEED_MULT"));
		static const FName DamagedTurnRate(TEXT("DAMAGED_TURN_RATE_MULT"));
		static const FName CriticalMaxSpeed(TEXT("CRITICAL_MAX_SPEED_MULT"));
		static const FName CriticalTurnRate(TEXT("CRITICAL_TURN_RATE_MULT"));
		static const FName TerrainCollisionDamage(TEXT("TERRAIN_COLLISION_DAMAGE"));
		static const FName DamageCooldown(TEXT("DAMAGE_COOLDOWN_SEC"));
		static const FName SpawnInvulnerability(TEXT("SPAWN_INVULNERABILITY_SEC"));
	}
}

FString UFPGDataRegistry::GetDefaultDataDirectory()
{
	return FPaths::Combine(FPaths::ProjectConfigDir(), TEXT("DataTables"));
}

void UFPGDataRegistry::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	TArray<FString> Problems;
	LoadFromDirectory(GetDefaultDataDirectory(), Problems);

	for (const FString& Problem : Problems)
	{
		UE_LOG(LogFPGData, Warning, TEXT("%s"), *Problem);
	}

	TArray<FString> Errors;
	if (!ValidateAll(Errors))
	{
		// 크래시시키지 않습니다. 데이터가 없어도 C++ 기본값으로 날 수는 있어야
		// 개발이 멈추지 않습니다. 다만 P5가 깨진 상태이므로 크게 남깁니다.
		for (const FString& Error : Errors)
		{
			UE_LOG(LogFPGData, Error, TEXT("데이터 검증 실패: %s"), *Error);
		}
	}
}

UDataTable* UFPGDataRegistry::LoadTable(const FString& Directory, const FString& TableName,
                                        const UScriptStruct* RowStruct, TArray<FString>& OutProblems)
{
	const FString Path = FPaths::Combine(Directory, TableName + TEXT(".csv"));

	FString Csv;
	if (!FFileHelper::LoadFileToString(Csv, *Path))
	{
		OutProblems.Add(FString::Printf(TEXT("%s 를 읽을 수 없습니다 (%s)"), *TableName, *Path));
		return nullptr;
	}

	UDataTable* Table = NewObject<UDataTable>(this, UDataTable::StaticClass(), FName(*TableName), RF_Transient);
	Table->RowStruct = const_cast<UScriptStruct*>(RowStruct);

	// 엔진 파서를 씁니다. 따옴표·이스케이프 처리를 직접 짜면 반드시 어긋납니다.
	const TArray<FString> Errors = Table->CreateTableFromCSVString(Csv);
	for (const FString& Error : Errors)
	{
		OutProblems.Add(FString::Printf(TEXT("%s: %s"), *TableName, *Error));
	}

	return Table;
}

bool UFPGDataRegistry::LoadFromDirectory(const FString& Directory, TArray<FString>& OutProblems)
{
	const int32 ProblemsBefore = OutProblems.Num();

	AircraftTable = LoadTable(Directory, TEXT("DT_Aircraft"), FFPGAircraftRow::StaticStruct(), OutProblems);
	ItemTable     = LoadTable(Directory, TEXT("DT_Item"),     FFPGItemRow::StaticStruct(),     OutProblems);
	ModuleTable   = LoadTable(Directory, TEXT("DT_Module"),   FFPGModuleRow::StaticStruct(),   OutProblems);
	FlightTable   = LoadTable(Directory, TEXT("DT_Flight"),   FFPGValueRow::StaticStruct(),    OutProblems);
	HealthTable   = LoadTable(Directory, TEXT("DT_Health"),   FFPGValueRow::StaticStruct(),    OutProblems);
	EconomyTable  = LoadTable(Directory, TEXT("DT_Economy"),  FFPGValueRow::StaticStruct(),    OutProblems);
	CombatTable   = LoadTable(Directory, TEXT("DT_CombatTuning"), FFPGValueRow::StaticStruct(), OutProblems);
	DropRateTable = LoadTable(Directory, TEXT("DT_ItemDropRate"), FFPGItemDropRateRow::StaticStruct(), OutProblems);
	PoiTable      = LoadTable(Directory, TEXT("DT_Poi"),      FFPGPoiRow::StaticStruct(),      OutProblems);
	ModeTable     = LoadTable(Directory, TEXT("DT_Mode"),     FFPGModeRow::StaticStruct(),     OutProblems);
	ProgressionTable = LoadTable(Directory, TEXT("DT_Progression"), FFPGValueRow::StaticStruct(), OutProblems);
	LevelCurveTable  = LoadTable(Directory, TEXT("DT_LevelCurve"),  FFPGLevelCurveRow::StaticStruct(), OutProblems);
	PilotTable       = LoadTable(Directory, TEXT("DT_Pilot"),       FFPGPilotRow::StaticStruct(),      OutProblems);
	PilotGearTable   = LoadTable(Directory, TEXT("DT_PilotGear"),   FFPGPilotGearRow::StaticStruct(),  OutProblems);
	EmblemTable      = LoadTable(Directory, TEXT("DT_Emblem"),      FFPGEmblemPartRow::StaticStruct(), OutProblems);
	TeamTable        = LoadTable(Directory, TEXT("DT_Team"),        FFPGTeamRow::StaticStruct(),       OutProblems);
	TeamRoleTable    = LoadTable(Directory, TEXT("DT_TeamRole"),    FFPGTeamRoleRow::StaticStruct(),   OutProblems);
	SquadronTable    = LoadTable(Directory, TEXT("DT_Squadron"),    FFPGSquadronPresetRow::StaticStruct(), OutProblems);
	PaintTable       = LoadTable(Directory, TEXT("DT_Paint"),       FFPGPaintRow::StaticStruct(),      OutProblems);
	ScenarioTable     = LoadTable(Directory, TEXT("DT_Scenario"),     FFPGScenarioRow::StaticStruct(),     OutProblems);
	ScenarioCastTable = LoadTable(Directory, TEXT("DT_ScenarioCast"), FFPGScenarioCastRow::StaticStruct(), OutProblems);
	ScenarioLineTable = LoadTable(Directory, TEXT("DT_ScenarioLine"), FFPGScenarioLineRow::StaticStruct(), OutProblems);
	ScenarioFactionTable = LoadTable(Directory, TEXT("DT_ScenarioFaction"), FFPGScenarioFactionRow::StaticStruct(), OutProblems);

	// DT_Map·DT_Enemy·DT_LevelCurve 는 아직 읽지 않습니다. 그 값을 쓰는 시스템
	// (맵 선택·적기·진행도)을 만들 때 여기에 한 줄씩 추가하십시오.
	// DT_Economy·DT_CombatTuning·DT_ItemDropRate·DT_Poi·DT_Mode 는 아이템 획득·전투
	// (2026-12-01, docs/06 §6.9)부터 읽습니다.

	return OutProblems.Num() == ProblemsBefore;
}

const FFPGAircraftRow* UFPGDataRegistry::FindAircraft(FName Id) const
{
	if (!AircraftTable) { return nullptr; }
	return AircraftTable->FindRow<FFPGAircraftRow>(Id, TEXT("FindAircraft"), /*bWarnIfRowMissing=*/false);
}

const FFPGItemRow* UFPGDataRegistry::FindItem(FName Id) const
{
	if (!ItemTable) { return nullptr; }
	return ItemTable->FindRow<FFPGItemRow>(Id, TEXT("FindItem"), false);
}

const FFPGModuleRow* UFPGDataRegistry::FindModule(FName Id) const
{
	if (!ModuleTable) { return nullptr; }
	return ModuleTable->FindRow<FFPGModuleRow>(Id, TEXT("FindModule"), false);
}

float UFPGDataRegistry::GetFlightValue(FName Key, float Fallback) const
{
	if (!FlightTable) { return Fallback; }
	if (const FFPGValueRow* Row = FlightTable->FindRow<FFPGValueRow>(Key, TEXT("GetFlightValue"), false))
	{
		return Row->Value;
	}
	return Fallback;
}

float UFPGDataRegistry::GetHealthValue(FName Key, float Fallback) const
{
	if (!HealthTable) { return Fallback; }
	if (const FFPGValueRow* Row = HealthTable->FindRow<FFPGValueRow>(Key, TEXT("GetHealthValue"), false))
	{
		return Row->Value;
	}
	return Fallback;
}

namespace
{
	float FindValue(const UDataTable* Table, FName Key, float Fallback, const TCHAR* Context)
	{
		if (!Table) { return Fallback; }
		if (const FFPGValueRow* Row = Table->FindRow<FFPGValueRow>(Key, Context, false)) { return Row->Value; }
		return Fallback;
	}
}

float UFPGDataRegistry::GetEconomyValue(FName Key, float Fallback) const
{
	return FindValue(EconomyTable, Key, Fallback, TEXT("GetEconomyValue"));
}

float UFPGDataRegistry::GetCombatValue(FName Key, float Fallback) const
{
	return FindValue(CombatTable, Key, Fallback, TEXT("GetCombatValue"));
}

const FFPGItemDropRateRow* UFPGDataRegistry::FindDropRate(FName Context) const
{
	return DropRateTable ? DropRateTable->FindRow<FFPGItemDropRateRow>(Context, TEXT("FindDropRate"), false) : nullptr;
}

const FFPGPoiRow* UFPGDataRegistry::FindPoiByType(FName Type) const
{
	if (!PoiTable) { return nullptr; }
	for (const TPair<FName, uint8*>& Pair : PoiTable->GetRowMap())
	{
		const FFPGPoiRow* Row = reinterpret_cast<const FFPGPoiRow*>(Pair.Value);
		if (Row && Row->Type == Type) { return Row; }
	}
	return nullptr;
}

float UFPGDataRegistry::GetProgressionValue(FName Key, float Fallback) const
{
	return FindValue(ProgressionTable, Key, Fallback, TEXT("GetProgressionValue"));
}

TArray<int64> UFPGDataRegistry::GetLevelCurve() const
{
	TArray<int64> Out;
	if (!LevelCurveTable) { return Out; }
	TArray<TPair<int32, int64>> Rows;
	for (const TPair<FName, uint8*>& It : LevelCurveTable->GetRowMap())
	{
		const FFPGLevelCurveRow* Row = reinterpret_cast<const FFPGLevelCurveRow*>(It.Value);
		const int32 Level = FCString::Atoi(*It.Key.ToString());
		if (Row && Level > 0) { Rows.Emplace(Level, Row->CumulativeXP); }
	}
	Rows.Sort([](const TPair<int32, int64>& A, const TPair<int32, int64>& B) { return A.Key < B.Key; });
	for (const TPair<int32, int64>& R : Rows) { Out.Add(R.Value); }
	return Out;
}

const FFPGModeRow* UFPGDataRegistry::FindMode(FName Id) const
{
	return ModeTable ? ModeTable->FindRow<FFPGModeRow>(Id, TEXT("FindMode"), false) : nullptr;
}

TArray<FName> UFPGDataRegistry::GetAircraftIds() const
{
	return AircraftTable ? AircraftTable->GetRowNames() : TArray<FName>();
}

TArray<FName> UFPGDataRegistry::GetModeIds() const
{
	return ModeTable ? ModeTable->GetRowNames() : TArray<FName>();
}

TArray<FName> UFPGDataRegistry::GetModuleIds() const
{
	return ModuleTable ? ModuleTable->GetRowNames() : TArray<FName>();
}

const FFPGPilotRow* UFPGDataRegistry::FindPilot(FName Id) const
{
	return PilotTable ? PilotTable->FindRow<FFPGPilotRow>(Id, TEXT("FindPilot"), false) : nullptr;
}

const FFPGPilotGearRow* UFPGDataRegistry::FindPilotGear(FName Id) const
{
	return PilotGearTable ? PilotGearTable->FindRow<FFPGPilotGearRow>(Id, TEXT("FindPilotGear"), false) : nullptr;
}

const FFPGEmblemPartRow* UFPGDataRegistry::FindEmblemPart(FName Id) const
{
	return EmblemTable ? EmblemTable->FindRow<FFPGEmblemPartRow>(Id, TEXT("FindEmblemPart"), false) : nullptr;
}

const FFPGTeamRow* UFPGDataRegistry::FindTeam(FName Id) const
{
	return TeamTable ? TeamTable->FindRow<FFPGTeamRow>(Id, TEXT("FindTeam"), false) : nullptr;
}

const FFPGTeamRoleRow* UFPGDataRegistry::FindTeamRole(FName Id) const
{
	return TeamRoleTable ? TeamRoleTable->FindRow<FFPGTeamRoleRow>(Id, TEXT("FindTeamRole"), false) : nullptr;
}

TArray<FName> UFPGDataRegistry::GetTeamRoleIds() const
{
	TArray<FName> Ids = TeamRoleTable ? TeamRoleTable->GetRowNames() : TArray<FName>();
	Ids.Sort([this](const FName& A, const FName& B)
	{
		const FFPGTeamRoleRow* RA = FindTeamRole(A);
		const FFPGTeamRoleRow* RB = FindTeamRole(B);
		return (RA ? RA->Order : 0) < (RB ? RB->Order : 0);
	});
	return Ids;
}

const FFPGSquadronPresetRow* UFPGDataRegistry::FindSquadronPreset(FName Id) const
{
	return SquadronTable ? SquadronTable->FindRow<FFPGSquadronPresetRow>(Id, TEXT("FindSquadronPreset"), false) : nullptr;
}

TArray<FName> UFPGDataRegistry::GetEmblemPartIds(FName Kind) const
{
	TArray<FName> Out;
	if (!EmblemTable) { return Out; }
	for (const FName Id : EmblemTable->GetRowNames())
	{
		const FFPGEmblemPartRow* Row = FindEmblemPart(Id);
		if (Row && Row->Kind == Kind) { Out.Add(Id); }
	}
	return Out;
}

TArray<FName> UFPGDataRegistry::GetTeamIds() const
{
	return TeamTable ? TeamTable->GetRowNames() : TArray<FName>();
}

FLinearColor UFPGDataRegistry::GetTeamColor(int32 TeamIndex) const
{
	const TArray<FName> Ids = GetTeamIds();
	const FFPGTeamRow* Row = Ids.IsValidIndex(TeamIndex) ? FindTeam(Ids[TeamIndex]) : nullptr;
	return (Row && Row->Color.Len() == 6) ? FLinearColor(FColor::FromHex(Row->Color)) : FLinearColor(0.6f, 0.62f, 0.66f);
}

FString UFPGDataRegistry::GetTeamLabel(int32 TeamIndex) const
{
	const TArray<FName> Ids = GetTeamIds();
	const FFPGTeamRow* Row = Ids.IsValidIndex(TeamIndex) ? FindTeam(Ids[TeamIndex]) : nullptr;
	return Row ? Row->Label : FString::Printf(TEXT("T%d"), TeamIndex + 1);
}

const FFPGPaintRow* UFPGDataRegistry::FindPaint(FName Id) const
{
	return PaintTable ? PaintTable->FindRow<FFPGPaintRow>(Id, TEXT("FindPaint"), false) : nullptr;
}

TArray<FName> UFPGDataRegistry::GetPaintIds() const
{
	return PaintTable ? PaintTable->GetRowNames() : TArray<FName>();
}

bool UFPGDataRegistry::GetPaintColor(FName PaintId, FLinearColor& OutLinear) const
{
	const FFPGPaintRow* Row = FindPaint(PaintId);
	if (!Row || Row->Color.Len() != 6) { return false; }
	OutLinear = FLinearColor(FColor::FromHex(Row->Color));
	return true;
}

const FFPGScenarioRow* UFPGDataRegistry::FindScenario(FName Id) const
{
	return ScenarioTable ? ScenarioTable->FindRow<FFPGScenarioRow>(Id, TEXT("FindScenario"), false) : nullptr;
}

TArray<FName> UFPGDataRegistry::GetScenarioIds() const
{
	TArray<FName> Ids = ScenarioTable ? ScenarioTable->GetRowNames() : TArray<FName>();
	Ids.StableSort([this](const FName& A, const FName& B)
	{
		const FFPGScenarioRow* RA = FindScenario(A);
		const FFPGScenarioRow* RB = FindScenario(B);
		if (!RA || !RB) { return RA != nullptr; }
		return RA->Act != RB->Act ? RA->Act < RB->Act : RA->Order < RB->Order;
	});
	return Ids;
}

const FFPGScenarioFactionRow* UFPGDataRegistry::FindScenarioFaction(FName Id) const
{
	return ScenarioFactionTable ? ScenarioFactionTable->FindRow<FFPGScenarioFactionRow>(Id, TEXT("FindScenarioFaction"), false) : nullptr;
}

TArray<FName> UFPGDataRegistry::GetScenarioFactionIds() const
{
	TArray<FName> Ids = ScenarioFactionTable ? ScenarioFactionTable->GetRowNames() : TArray<FName>();
	Ids.Sort([this](const FName& A, const FName& B)
	{
		const FFPGScenarioFactionRow* RA = FindScenarioFaction(A);
		const FFPGScenarioFactionRow* RB = FindScenarioFaction(B);
		return (RA ? RA->Order : 0) < (RB ? RB->Order : 0);
	});
	return Ids;
}

const FFPGScenarioCastRow* UFPGDataRegistry::FindScenarioCast(FName Id) const
{
	return ScenarioCastTable ? ScenarioCastTable->FindRow<FFPGScenarioCastRow>(Id, TEXT("FindScenarioCast"), false) : nullptr;
}

TArray<const FFPGScenarioLineRow*> UFPGDataRegistry::GetScenarioLines(FName MissionId, FName Trigger) const
{
	TArray<const FFPGScenarioLineRow*> Out;
	if (!ScenarioLineTable) { return Out; }
	for (const FName& RowName : ScenarioLineTable->GetRowNames())
	{
		const FFPGScenarioLineRow* Row = ScenarioLineTable->FindRow<FFPGScenarioLineRow>(RowName, TEXT("GetScenarioLines"), false);
		if (Row && (MissionId.IsNone() || Row->MissionId == MissionId) && (Trigger.IsNone() || Row->Trigger == Trigger)) { Out.Add(Row); }
	}
	return Out;
}

TArray<FName> UFPGDataRegistry::GetSquadronPresetIds() const
{
	return SquadronTable ? SquadronTable->GetRowNames() : TArray<FName>();
}

TArray<FName> UFPGDataRegistry::GetPilotIds() const
{
	return PilotTable ? PilotTable->GetRowNames() : TArray<FName>();
}

TArray<FName> UFPGDataRegistry::GetPilotGearIds(FName Slot) const
{
	TArray<FName> Out;
	if (!PilotGearTable) { return Out; }
	for (const FName Id : PilotGearTable->GetRowNames())
	{
		const FFPGPilotGearRow* Row = FindPilotGear(Id);
		if (Row && Row->Slot == Slot) { Out.Add(Id); }
	}
	return Out;
}

TArray<FName> UFPGDataRegistry::GetItemIds() const
{
	return ItemTable ? ItemTable->GetRowNames() : TArray<FName>();
}

void UFPGDataRegistry::BuildHealthTuning(FFPGHealthTuning& Out) const
{
	Out.DamagedThresholdPct    = GetHealthValue(HealthKeys::DamagedThreshold,      Out.DamagedThresholdPct);
	Out.CriticalThresholdPct   = GetHealthValue(HealthKeys::CriticalThreshold,     Out.CriticalThresholdPct);
	Out.DamagedMaxSpeedMult    = GetHealthValue(HealthKeys::DamagedMaxSpeed,       Out.DamagedMaxSpeedMult);
	Out.DamagedTurnRateMult    = GetHealthValue(HealthKeys::DamagedTurnRate,       Out.DamagedTurnRateMult);
	Out.CriticalMaxSpeedMult   = GetHealthValue(HealthKeys::CriticalMaxSpeed,      Out.CriticalMaxSpeedMult);
	Out.CriticalTurnRateMult   = GetHealthValue(HealthKeys::CriticalTurnRate,      Out.CriticalTurnRateMult);
	Out.TerrainCollisionDamage = GetHealthValue(HealthKeys::TerrainCollisionDamage, Out.TerrainCollisionDamage);
	Out.DamageCooldownSec        = GetHealthValue(HealthKeys::DamageCooldown,       Out.DamageCooldownSec);
	Out.SpawnInvulnerabilitySec  = GetHealthValue(HealthKeys::SpawnInvulnerability, Out.SpawnInvulnerabilitySec);
}

bool UFPGDataRegistry::BuildFlightParams(FName AircraftId, FFPGFlightParams& Out) const
{
	const FFPGAircraftRow* Row = FindAircraft(AircraftId);
	if (!Row)
	{
		return false;
	}

	// ── 기체별 (DT_Aircraft) ─────────────────────────────────
	Out.MinSpeed      = Row->MinSpeed;
	Out.MaxSpeed      = Row->MaxSpeed;
	Out.BoostSpeed    = Row->BoostSpeed;
	Out.RollRate      = Row->RollRate;
	Out.PitchRate     = Row->PitchRate;
	Out.YawRate       = Row->YawRate;
	Out.BoostDuration = Row->BoostDuration;
	Out.BoostCooldown = Row->BoostCooldown;

	// ── 기체 공통 (DT_Flight) ────────────────────────────────
	// 값이 없으면 Out의 기존 값(C++ 기본값)을 유지합니다. 조용한 실패를 막는 건
	// ValidateAll()과 CI의 E4 규칙입니다.
	Out.CruiseSpeed               = GetFlightValue(FlightKeys::CruiseSpeed,         Out.CruiseSpeed);
	Out.AccelThrust               = GetFlightValue(FlightKeys::AccelThrust,         Out.AccelThrust);
	Out.DecelBrake                = GetFlightValue(FlightKeys::DecelBrake,          Out.DecelBrake);
	Out.ThrottleRate              = GetFlightValue(FlightKeys::ThrottleRate,        Out.ThrottleRate);
	Out.RollMaxAngle              = GetFlightValue(FlightKeys::RollMaxAngle,        Out.RollMaxAngle);
	Out.BankTurnRateAt30          = GetFlightValue(FlightKeys::BankTurnAt30,        Out.BankTurnRateAt30);
	Out.BankTurnRateAt75          = GetFlightValue(FlightKeys::BankTurnAt75,        Out.BankTurnRateAt75);
	Out.AttitudeInertiaSec        = GetFlightValue(FlightKeys::AttitudeInertia,     Out.AttitudeInertiaSec);
	Out.SpeedLossRollPct          = GetFlightValue(FlightKeys::SpeedLossRoll,       Out.SpeedLossRollPct);
	Out.SpeedLossVectorPct        = GetFlightValue(FlightKeys::SpeedLossVector,     Out.SpeedLossVectorPct);
	Out.SpeedLossMaxPct           = GetFlightValue(FlightKeys::SpeedLossMax,        Out.SpeedLossMaxPct);
	Out.DiveAccelBonus            = GetFlightValue(FlightKeys::DiveAccelBonus,      Out.DiveAccelBonus);
	Out.DiveAccelRefPitch         = GetFlightValue(FlightKeys::DiveAccelRefPitch,   Out.DiveAccelRefPitch);
	Out.StallSpeed                = GetFlightValue(FlightKeys::StallSpeed,          Out.StallSpeed);
	Out.StallEnterSec             = GetFlightValue(FlightKeys::StallEnterSec,       Out.StallEnterSec);
	Out.StallRecoverSpeed         = GetFlightValue(FlightKeys::StallRecoverSpeed,   Out.StallRecoverSpeed);
	Out.StallInputScale           = GetFlightValue(FlightKeys::StallInputScale,     Out.StallInputScale);
	Out.StallNoseDownRate         = GetFlightValue(FlightKeys::StallNoseDownRate,   Out.StallNoseDownRate);
	Out.AltitudeCeilingM          = GetFlightValue(FlightKeys::AltitudeCeilingM,    Out.AltitudeCeilingM);
	Out.AltitudeCeilingPowerMult  = GetFlightValue(FlightKeys::AltitudeCeilingMult, Out.AltitudeCeilingPowerMult);

	return true;
}

bool UFPGDataRegistry::ValidateAll(TArray<FString>& OutErrors) const
{
	const int32 ErrorsBefore = OutErrors.Num();

	if (!AircraftTable || AircraftTable->GetRowMap().Num() == 0)
	{
		OutErrors.Add(TEXT("DT_Aircraft 가 비어 있습니다"));
	}
	if (!FlightTable || FlightTable->GetRowMap().Num() == 0)
	{
		OutErrors.Add(TEXT("DT_Flight 가 비어 있습니다"));
	}

	// V2 — 기체 스탯 5개 합 = 100. P8(P2W 금지)의 기계적 방어선입니다.
	// CI의 파이썬 검증기와 중복이지만, 여기서 한 번 더 보는 이유는 **로드
	// 결과**를 검사하기 때문입니다. CSV는 멀쩡한데 열 이름이 어긋나 값이
	// 0으로 들어온 경우는 파이썬 쪽이 잡지 못합니다.
	if (AircraftTable)
	{
		for (const TPair<FName, uint8*>& Pair : AircraftTable->GetRowMap())
		{
			const FFPGAircraftRow* Row = reinterpret_cast<const FFPGAircraftRow*>(Pair.Value);
			if (!Row) { continue; }

			const int32 Sum = Row->Speed + Row->Accel + Row->Turn + Row->Durability + Row->BoostPower;
			if (Sum != 100)
			{
				OutErrors.Add(FString::Printf(
					TEXT("V2 위반 — %s 스탯 합이 %d 입니다 (기대 100). 열 이름 불일치일 수 있습니다"),
					*Pair.Key.ToString(), Sum));
			}

			// V9 — MinSpeed < MaxSpeed < BoostSpeed
			if (!(Row->MinSpeed < Row->MaxSpeed && Row->MaxSpeed < Row->BoostSpeed))
			{
				OutErrors.Add(FString::Printf(
					TEXT("V9 위반 — %s 속도 순서 (Min=%.0f Max=%.0f Boost=%.0f)"),
					*Pair.Key.ToString(), Row->MinSpeed, Row->MaxSpeed, Row->BoostSpeed));
			}
		}
	}

	// V10(대리) — Category=RaceOnly 와 ModeMask=SpeedOnly 의 정합성.
	if (ItemTable)
	{
		for (const TPair<FName, uint8*>& Pair : ItemTable->GetRowMap())
		{
			const FFPGItemRow* Row = reinterpret_cast<const FFPGItemRow*>(Pair.Value);
			if (!Row) { continue; }

			const bool bRaceOnly = (Row->Category == EItemCategory::RaceOnly);
			const bool bSpeedOnly = (Row->ModeMask == EModeMask::SpeedOnly);
			if (bRaceOnly != bSpeedOnly)
			{
				OutErrors.Add(FString::Printf(
					TEXT("V10 위반 — %s 의 Category 와 ModeMask 가 어긋납니다"), *Pair.Key.ToString()));
			}
		}
	}

	// 시나리오 모드 (D-42) — 미션·등장인물·대사 참조. 맵 ID 는 FPG.Scenario.Data 테스트가 DT_MapLayout 과 대조합니다.
	if (ScenarioTable)
	{
		FPGScenario::Validate(*this, TSet<FName>(), OutErrors);
	}

	return OutErrors.Num() == ErrorsBefore;
}
