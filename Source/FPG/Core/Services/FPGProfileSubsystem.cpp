#include "Core/Services/FPGProfileSubsystem.h"

#include "AudioDevice.h"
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
	// v1 이 첫 버전입니다. 필드를 추가하면 여기서 이전 버전 값을 채우십시오.
	if (InOut.SaveVersion < UFPGProfileSave::CurrentVersion)
	{
		InOut.SaveVersion = UFPGProfileSave::CurrentVersion;
	}
	if (InOut.AircraftId.IsNone()) { InOut.AircraftId = TEXT("AIRCRAFT_FALCON"); }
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
	return FString::Printf(TEXT("?FPGPlayMode=%s?FPGPlayMap=%s?FPGPlayAircraft=%s?FPGPlayBots=%d"),
		*Profile->LastModeId.ToString(), *Profile->LastMapId.ToString(),
		*Profile->AircraftId.ToString(), FMath::Max(1, Profile->BotCount));
}
