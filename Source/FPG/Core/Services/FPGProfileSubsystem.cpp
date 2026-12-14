#include "Core/Services/FPGProfileSubsystem.h"
#include "Gameplay/FPGScenario.h"

#include "Core/Services/FPGDataRegistry.h"
#include "Core/Types/FPGDataRowTypes.h"

#include "AudioDevice.h"
#include "Misc/DateTime.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"

DEFINE_LOG_CATEGORY_STATIC(LogFPGProfile, Log, All);

void UFPGProfileSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	if (UGameplayStatics::DoesSaveGameExist(SlotName, 0))
	{
		Profile = Cast<UFPGProfileSave>(UGameplayStatics::LoadGameFromSlot(SlotName, 0));
		if (!Profile)
		{
			// docs/17 §17.9 손상 대응 — 백업 슬롯은 아직 없음. 기본값으로 시작하고 로그를 남깁니다.
			UE_LOG(LogFPGProfile, Warning, TEXT("프로필 세이브(%s)를 읽지 못했습니다 — 기본값으로 시작합니다."), SlotName);
		}
	}
	if (!Profile)
	{
		Profile = NewObject<UFPGProfileSave>(this);
	}
	Migrate(*Profile);
	ApplyRuntimeSettings();
}

UFPGProfileSubsystem* UFPGProfileSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	const UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
	return GI ? GI->GetSubsystem<UFPGProfileSubsystem>() : nullptr;
}

void UFPGProfileSubsystem::Migrate(UFPGProfileSave& InOut) const
{
	// v1 → v2: 진행도·온보딩 필드 추가. 기본값(0·false)이 곧 올바른 이전 값입니다.
	//   단, v1 사용자는 이미 홈 화면을 써 본 사람이므로 "조작 연습" 질문은 그대로 묻습니다.
	if (InOut.SaveVersion < UFPGProfileSave::CurrentVersion)
	{
		InOut.SaveVersion = UFPGProfileSave::CurrentVersion;
	}
	if (InOut.AircraftId.IsNone()) { InOut.AircraftId = TEXT("AIRCRAFT_FALCON"); }
	// v2 → v3: 조종사 필드 추가 (D-34). 기본값이 곧 올바른 이전 값입니다.
	if (InOut.PilotId.IsNone()) { InOut.PilotId = TEXT("PILOT_VEGA"); }
	// v3 → v4: 기체 도장 (D-38). 기본 도장이 곧 이전 모습입니다.
	if (InOut.PaintId.IsNone()) { InOut.PaintId = TEXT("PAINT_DEFAULT"); }
	// v4 → v5: 시나리오 기록 (D-42). 빈 기록 = 첫 미션만 열림 — 이전 사용자도 처음부터 시작합니다.
	// v5 → v6: 시나리오 소속 부대 (D-44). None = 시나리오에 처음 들어갈 때 고르게 함.
	// v6 → v7: 시점 모드 (D-57). 기본값 false(추적 시점)가 곧 이전 모습입니다.
	//   GitHub main 에서는 같은 필드를 v5 로 저장했습니다 — 그 세이브도 필드 이름으로 읽히므로 값이 그대로 남습니다.
	// v7 → v8: 홈 화면 팀전 구성 (D-68). 기본 5:5 · 역할 자동.
	if (InOut.TeamBattleSize <= 0) { InOut.TeamBattleSize = 5; }
}

bool UFPGProfileSubsystem::Save()
{
	if (!Profile) { return false; }
	const bool bOk = UGameplayStatics::SaveGameToSlot(Profile, SlotName, 0);
	if (!bOk) { UE_LOG(LogFPGProfile, Warning, TEXT("프로필 저장 실패 (%s)"), SlotName); }
	return bOk;
}

void UFPGProfileSubsystem::ApplyRuntimeSettings() const
{
	if (!Profile) { return; }
	const FFPGUserSettings& S = Profile->Settings;

	// 마스터 볼륨 — 사운드 클래스(음악·효과음)는 M2 에 생깁니다.
	if (GEngine)
	{
		if (FAudioDeviceHandle Device = GEngine->GetMainAudioDevice())
		{
			Device->SetTransientPrimaryVolume(FMath::Clamp(S.MasterVolume, 0.f, 1.f));
		}
	}

	// D-22 영화 톤 효과 끄기. 포스트 프로세스 볼륨이 값을 덮어도 품질 CVar 가 0 이면 그려지지 않습니다.
	auto SetCVar = [](const TCHAR* Name, int32 Value)
	{
		if (IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(Name))
		{
			V->Set(Value, ECVF_SetByGameSetting);
		}
	};
	SetCVar(TEXT("r.MotionBlurQuality"), S.bMotionBlur ? 4 : 0);
	SetCVar(TEXT("r.SceneColorFringeQuality"), S.bChromaticAberration ? 1 : 0);
	SetCVar(TEXT("r.FilmGrain"), S.bFilmGrain ? 1 : 0);
}

void UFPGProfileSubsystem::ResetSettingsToDefault()
{
	if (!Profile) { return; }
	Profile->Settings = FFPGUserSettings();
	ApplyRuntimeSettings();
}

FFPGLoadout UFPGProfileSubsystem::GetLoadout(FName AircraftId) const
{
	FFPGLoadout Out;
	if (Profile)
	{
		if (const FFPGLoadout* Found = Profile->Loadouts.Find(AircraftId)) { Out = *Found; }
	}
	Out.Modules.SetNum(ModuleSlotCount);
	return Out;
}

void UFPGProfileSubsystem::SetLoadoutModule(FName AircraftId, int32 SlotIndex, FName ModuleId)
{
	if (!Profile || SlotIndex < 0 || SlotIndex >= ModuleSlotCount) { return; }
	FFPGLoadout& L = Profile->Loadouts.FindOrAdd(AircraftId);
	L.Modules.SetNum(ModuleSlotCount);
	// 같은 부품을 두 슬롯에 끼우지 않습니다 — 효과가 곱으로 쌓이면 트레이드오프가 무너집니다 (docs/07 §7.3).
	if (!ModuleId.IsNone())
	{
		for (int32 i = 0; i < ModuleSlotCount; ++i)
		{
			if (i != SlotIndex && L.Modules[i] == ModuleId) { L.Modules[i] = NAME_None; }
		}
	}
	L.Modules[SlotIndex] = ModuleId;
}

FString UFPGProfileSubsystem::BuildPlayUrlOptions() const
{
	if (!Profile) { return FString(); }
	// 잠긴 기체(옛 세이브·레벨 곡선 변경)는 기본 기체로 출격합니다 (docs/07 §7.2).
	const FName Aircraft = IsAircraftUnlocked(Profile->AircraftId) ? Profile->AircraftId : FName(TEXT("AIRCRAFT_FALCON"));
	FString Out = FString::Printf(TEXT("?FPGPlayMode=%s?FPGPlayMap=%s?FPGPlayAircraft=%s?FPGPlayBots=%d?FPGPlayPaint=%s"),
		*Profile->LastModeId.ToString(), *Profile->LastMapId.ToString(),
		*Aircraft.ToString(), FMath::Max(1, Profile->BotCount), *GetPaint().ToString());
	// 팀전 (D-68) — 방 없이 출격하면 진행자가 이 구성으로 아군·적 봇을 채웁니다 (AFPGTeamMatchDirector::BuildMembers).
	if (Profile->LastModeId == TEXT("BattleTeam"))
	{
		Out += FString::Printf(TEXT("?FPGTeamSize=%d"), FMath::Max(1, Profile->TeamBattleSize));
		if (!Profile->TeamBattleRole.IsNone()) { Out += FString::Printf(TEXT("?FPGTeamRole=%s"), *Profile->TeamBattleRole.ToString()); }
	}
	return Out;
}

namespace
{
	const UFPGDataRegistry* RegistryOf(const UGameInstanceSubsystem* Self)
	{
		const UGameInstance* GI = Self ? Self->GetGameInstance() : nullptr;
		return GI ? GI->GetSubsystem<UFPGDataRegistry>() : nullptr;
	}
}

bool UFPGProfileSubsystem::IsPaintUnlocked(FName PaintId) const
{
	const UFPGDataRegistry* Reg = RegistryOf(this);
	const FFPGPaintRow* Row = Reg ? Reg->FindPaint(PaintId) : nullptr;
	return Row && GetLevel() >= Row->UnlockLevel;
}

FName UFPGProfileSubsystem::GetPaint() const
{
	// 옛 세이브·CSV 변경으로 사라졌거나 잠긴 도장은 기본 도장으로 (조종사 장비와 같은 처리)
	if (Profile && IsPaintUnlocked(Profile->PaintId)) { return Profile->PaintId; }
	return TEXT("PAINT_DEFAULT");
}

void UFPGProfileSubsystem::SetPaint(FName PaintId)
{
	if (Profile && IsPaintUnlocked(PaintId)) { Profile->PaintId = PaintId; }
}

FName UFPGProfileSubsystem::GetScenarioFaction() const
{
	const UFPGDataRegistry* Reg = RegistryOf(this);
	return Profile && Reg && Reg->FindScenarioFaction(Profile->ScenarioFaction) ? Profile->ScenarioFaction : NAME_None;
}

void UFPGProfileSubsystem::SetScenarioFaction(FName FactionId)
{
	const UFPGDataRegistry* Reg = RegistryOf(this);
	if (Profile && Reg && Reg->FindScenarioFaction(FactionId))
	{
		Profile->ScenarioFaction = FactionId;
		Save();
	}
}

// ─────────────────────────────────────────────────────────────
// 진행도
// ─────────────────────────────────────────────────────────────

int32 UFPGProfileSubsystem::GetLevel() const
{
	const UFPGDataRegistry* Reg = RegistryOf(this);
	return Profile && Reg ? FPGProgression::LevelForXp(Reg->GetLevelCurve(), Profile->TotalXP) : 1;
}

float UFPGProfileSubsystem::GetLevelProgress(int64& OutInto, int64& OutNeed) const
{
	OutInto = 0;
	OutNeed = 0;
	const UFPGDataRegistry* Reg = RegistryOf(this);
	return Profile && Reg ? FPGProgression::LevelProgress(Reg->GetLevelCurve(), Profile->TotalXP, OutInto, OutNeed) : 0.f;
}

int32 UFPGProfileSubsystem::GetUnlockLevel(FName AircraftId) const
{
	const UFPGDataRegistry* Reg = RegistryOf(this);
	const FFPGAircraftRow* Row = Reg ? Reg->FindAircraft(AircraftId) : nullptr;
	// 프리미엄 기체는 경기 중 마켓 전용 (docs/07 §7.8) — 해금 대상이 아닙니다.
	return (Row && Row->Tier != TEXT("Premium")) ? FMath::Max(0, Row->UnlockLevel) : 0;
}

bool UFPGProfileSubsystem::IsAircraftUnlocked(FName AircraftId) const
{
	return GetLevel() >= GetUnlockLevel(AircraftId);
}

bool UFPGProfileSubsystem::IsModuleUnlocked(FName ModuleId) const
{
	if (ModuleId.IsNone()) { return true; }
	const UFPGDataRegistry* Reg = RegistryOf(this);
	const FFPGModuleRow* Row = Reg ? Reg->FindModule(ModuleId) : nullptr;
	return !Row || GetLevel() >= Row->UnlockLevel;
}

bool UFPGProfileSubsystem::IsPilotUnlocked(FName PilotId) const
{
	const UFPGDataRegistry* Reg = RegistryOf(this);
	const FFPGPilotRow* Row = Reg ? Reg->FindPilot(PilotId) : nullptr;
	return Row && GetLevel() >= Row->UnlockLevel;
}

bool UFPGProfileSubsystem::IsPilotGearUnlocked(FName GearId) const
{
	const UFPGDataRegistry* Reg = RegistryOf(this);
	const FFPGPilotGearRow* Row = Reg ? Reg->FindPilotGear(GearId) : nullptr;
	return Row && GetLevel() >= Row->UnlockLevel;
}

FFPGPilotOutfit UFPGProfileSubsystem::GetOutfit(FName PilotId) const
{
	FFPGPilotOutfit Out;
	const UFPGDataRegistry* Reg = RegistryOf(this);
	const FFPGPilotRow* Pilot = Reg ? Reg->FindPilot(PilotId) : nullptr;
	if (Pilot) { Out.HelmetId = Pilot->DefaultHelmet; Out.SuitId = Pilot->DefaultSuit; }
	if (const FFPGPilotOutfit* Saved = Profile ? Profile->PilotOutfits.Find(PilotId) : nullptr)
	{
		// 옛 세이브·CSV 변경으로 사라졌거나 잠긴 장비는 기본값으로 (aircraft 와 같은 처리, docs/07 §7.2)
		if (!Saved->HelmetId.IsNone() && IsPilotGearUnlocked(Saved->HelmetId)) { Out.HelmetId = Saved->HelmetId; }
		if (!Saved->SuitId.IsNone() && IsPilotGearUnlocked(Saved->SuitId)) { Out.SuitId = Saved->SuitId; }
	}
	return Out;
}

void UFPGProfileSubsystem::SetPilotGear(FName PilotId, FName GearId)
{
	const UFPGDataRegistry* Reg = RegistryOf(this);
	const FFPGPilotGearRow* Gear = Reg ? Reg->FindPilotGear(GearId) : nullptr;
	if (!Profile || !Gear || !Reg->FindPilot(PilotId) || !IsPilotGearUnlocked(GearId)) { return; }
	FFPGPilotOutfit& O = Profile->PilotOutfits.FindOrAdd(PilotId);
	if (Gear->Slot == TEXT("Helmet")) { O.HelmetId = GearId; }
	else if (Gear->Slot == TEXT("Suit")) { O.SuitId = GearId; }
}

FFPGMatchRewards UFPGProfileSubsystem::GrantMatchRewards(const FFPGRewardInput& InInput, bool bCommit)
{
	FFPGMatchRewards R;
	const UFPGDataRegistry* Reg = RegistryOf(this);
	if (!Profile) { return R; }

	FFPGRewardInput Input = InInput;
	const FString Today = FDateTime::UtcNow().ToString(TEXT("%Y-%m-%d"));
	Input.bFirstWinToday = Profile->LastWinDate != Today;

	R = FPGProgression::ComputeRewards(FFPGRewardTable::FromRegistry(Reg), Input);
	const TArray<int64> Curve = Reg ? Reg->GetLevelCurve() : TArray<int64>();
	R.XpBefore = Profile->TotalXP;
	R.XpAfter = Profile->TotalXP + R.TotalXp;
	FPGProgression::ApplyLevels(Curve, R);

	// 새로 해금된 것 — UnlockLevel 이 (이전 레벨, 새 레벨] 안
	if (Reg && R.LevelAfter > R.LevelBefore)
	{
		for (const FName Id : Reg->GetAircraftIds())
		{
			const int32 L = GetUnlockLevel(Id);
			if (L > R.LevelBefore && L <= R.LevelAfter) { R.UnlockedAircraft.Add(Id); }
		}
		for (const FName Id : Reg->GetModuleIds())
		{
			const FFPGModuleRow* Row = Reg->FindModule(Id);
			if (Row && Row->UnlockLevel > R.LevelBefore && Row->UnlockLevel <= R.LevelAfter) { R.UnlockedModules.Add(Id); }
		}
	}

	if (Input.bCompleted && bCommit)
	{
		Profile->TotalXP = R.XpAfter;
		Profile->SkyCoin += R.SkyCoin;
		Profile->MatchesPlayed += 1;
		Profile->TotalKills += FMath::Max(0, Input.Kills);
		if (Input.Rank == 1 && Input.NumPlayers > 1)
		{
			Profile->Wins += 1;
			Profile->LastWinDate = Today;
		}
		Save();
	}
	UE_LOG(LogFPGProfile, Log, TEXT("경기 보상: +%d XP (Lv.%d → Lv.%d), +%d Sky Coin"), R.TotalXp, R.LevelBefore, R.LevelAfter, R.SkyCoin);
	return R;
}

// ─────────────────────────────────────────────────────────────
// 시나리오 모드 (D-42)
// ─────────────────────────────────────────────────────────────

bool UFPGProfileSubsystem::IsScenarioCleared(FName MissionId) const
{
	const FFPGScenarioRecord* R = GetScenarioRecord(MissionId);
	return R && R->Clears > 0;
}

const FFPGScenarioRecord* UFPGProfileSubsystem::GetScenarioRecord(FName MissionId) const
{
	return Profile ? Profile->ScenarioRecords.Find(MissionId) : nullptr;
}

TSet<FName> UFPGProfileSubsystem::GetClearedScenarios() const
{
	TSet<FName> Out;
	if (!Profile) { return Out; }
	for (const TPair<FName, FFPGScenarioRecord>& P : Profile->ScenarioRecords) { if (P.Value.Clears > 0) { Out.Add(P.Key); } }
	return Out;
}

bool UFPGProfileSubsystem::IsScenarioUnlocked(FName MissionId) const
{
	const UFPGDataRegistry* Reg = RegistryOf(this);
	return Reg && FPGScenario::IsUnlocked(Reg->GetScenarioIds(), GetClearedScenarios(), MissionId);
}

UFPGProfileSubsystem::FScenarioClear UFPGProfileSubsystem::RecordScenarioClear(FName MissionId, float TimeSec, int32 Kills, bool bCommit)
{
	FScenarioClear Out;
	const UFPGDataRegistry* Reg = RegistryOf(this);
	if (!Profile || !Reg || !Reg->FindScenario(MissionId)) { return Out; }

	const TArray<FName> Ordered = Reg->GetScenarioIds();
	const FFPGScenarioRecord Old = Profile->ScenarioRecords.FindRef(MissionId);
	Out.bFirstClear = Old.Clears == 0;
	Out.bNewBestTime = Old.BestTimeSec <= 0.f || TimeSec < Old.BestTimeSec;
	const FName Next = FPGScenario::NextMission(Ordered, MissionId);
	if (!Next.IsNone() && !FPGScenario::IsUnlocked(Ordered, GetClearedScenarios(), Next)) { Out.NewlyUnlocked = Next; }

	if (bCommit)
	{
		FFPGScenarioRecord& R = Profile->ScenarioRecords.FindOrAdd(MissionId);
		R.Clears += 1;
		if (Out.bNewBestTime) { R.BestTimeSec = TimeSec; }
		R.BestKills = FMath::Max(R.BestKills, Kills);
		if (!Next.IsNone()) { Profile->LastScenarioMission = Next; }
		Save();
	}
	UE_LOG(LogFPGProfile, Log, TEXT("시나리오 클리어 %s — %.1f초 · 격추 %d%s%s"), *MissionId.ToString(), TimeSec, Kills,
		Out.bFirstClear ? TEXT(" · 첫 클리어") : TEXT(""), Out.NewlyUnlocked.IsNone() ? TEXT("") : *FString::Printf(TEXT(" · %s 해금"), *Out.NewlyUnlocked.ToString()));
	return Out;
}
