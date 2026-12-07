#include "Core/Audio/FPGSounds.h"

#include "Core/Services/FPGProfileSave.h"
#include "Core/Services/FPGProfileSubsystem.h"
#include "Gameplay/FPGItemRules.h"

#include "Components/AudioComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"
#include "UObject/StrongObjectPtr.h"

DEFINE_LOG_CATEGORY_STATIC(LogFPGSfx, Log, All);

namespace
{
	struct FEntry { const TCHAR* Name; const TCHAR* Folder; };

	const FEntry GEntries[] =
	{
#define FPG_SFX_ENTRY(Name, Folder) { TEXT(#Name), TEXT(#Folder) },
		FPG_SFX_LIST(FPG_SFX_ENTRY)
#undef FPG_SFX_ENTRY
	};
	static_assert(UE_ARRAY_COUNT(GEntries) == FPGSounds::Count, "FPG_SFX_LIST 와 EFPGSfx 개수가 다릅니다");

	int32 GPlayCounts[FPGSounds::Count] = {};

	const FEntry& EntryOf(EFPGSfx Sfx) { return GEntries[FMath::Clamp(static_cast<int32>(Sfx), 0, FPGSounds::Count - 1)]; }

	UWorld* WorldOf(const UObject* Ctx)
	{
		UWorld* W = Ctx ? Ctx->GetWorld() : nullptr;
		return (W && W->GetNetMode() != NM_DedicatedServer) ? W : nullptr;
	}

	/** World 음 공통 감쇠 에셋 (런타임 생성, 루트에 고정). */
	USoundAttenuation* WorldAttenuationAsset()
	{
		static TStrongObjectPtr<USoundAttenuation> Asset;
		if (!Asset.IsValid())
		{
			Asset.Reset(NewObject<USoundAttenuation>(GetTransientPackage(), TEXT("ATT_FPG_World")));
			Asset->Attenuation = FPGSounds::WorldAttenuation();
		}
		return Asset.Get();
	}

	FSoundAttenuationSettings MakeWorldAttenuation()
	{
		// docs/18 §18.3 — 브라우저 미리듣기에서 정한 출발점. 게임 안에서 맞춘 값이 아닙니다(플레이테스트 후 데이터로).
		FSoundAttenuationSettings S;
		S.bAttenuate = true;
		S.bSpatialize = true;
		S.AttenuationShape = EAttenuationShape::Sphere;
		S.AttenuationShapeExtents = FVector(FPGSounds::NearFadeStartCm, 0.f, 0.f);   // 300 m 안은 감쇠 없음
		S.FalloffDistance = 500000.f - FPGSounds::NearFadeStartCm;                   // 5 km 에서 최소
		S.DistanceAlgorithm = EAttenuationDistanceModel::NaturalSound;
		S.dBAttenuationAtMax = -50.f;
		// 고음 차단 — 공기가 고음을 먼저 흡수
		S.bAttenuateWithLPF = true;
		S.LPFRadiusMin = FPGSounds::NearFadeStartCm;
		S.LPFRadiusMax = 500000.f;
		S.LPFFrequencyAtMin = 18000.f;
		S.LPFFrequencyAtMax = 700.f;
		return S;
	}
}

namespace FPGSounds
{
	FString AssetName(EFPGSfx Sfx) { return FString(TEXT("S_FPG_")) + EntryOf(Sfx).Name; }
	const TCHAR* Folder(EFPGSfx Sfx) { return EntryOf(Sfx).Folder; }

	FString AssetPath(EFPGSfx Sfx)
	{
		const FString N = AssetName(Sfx);
		return FString::Printf(TEXT("/Game/FPG/Audio/SFX/%s/%s.%s"), Folder(Sfx), *N, *N);
	}

	bool IsLoop(EFPGSfx Sfx) { return FCString::Strstr(EntryOf(Sfx).Name, TEXT("_Loop")) != nullptr; }

	USoundBase* Get(EFPGSfx Sfx)
	{
		if (Sfx >= EFPGSfx::Count) { return nullptr; }
		return Cast<USoundBase>(StaticLoadObject(USoundBase::StaticClass(), nullptr, *AssetPath(Sfx), nullptr, LOAD_NoWarn | LOAD_Quiet));
	}

	float UserVolume(const UObject* WorldContext)
	{
		const UFPGProfileSubsystem* P = WorldContext ? UFPGProfileSubsystem::Get(WorldContext) : nullptr;
		const UFPGProfileSave* Save = P ? P->GetProfile() : nullptr;
		return Save ? FMath::Clamp(Save->Settings.SfxVolume, 0.f, 1.f) : 1.f;
	}

	const FSoundAttenuationSettings& WorldAttenuation()
	{
		static const FSoundAttenuationSettings S = MakeWorldAttenuation();
		return S;
	}

	void NearFarWeights(float DistCm, float& OutNear, float& OutFar)
	{
		const float T = FMath::Clamp((DistCm - NearFadeStartCm) / (FarFadeEndCm - NearFadeStartCm), 0.f, 1.f);
		OutNear = FMath::Cos(T * HALF_PI);
		OutFar = FMath::Sin(T * HALF_PI);
	}

	void EngineMix(float Throttle, float Afterburner, float Out[3], float& OutPitch)
	{
		const float T = FMath::Clamp(Throttle, 0.f, 1.f);
		const float AB = FMath::Clamp(Afterburner, 0.f, 1.f);
		// 아이들 ↔ 순항: 스로틀 0.2~0.7 에서 등전력 크로스페이드. 애프터버너가 켜지면 순항을 덮습니다.
		const float X = FMath::Clamp((T - 0.2f) / 0.5f, 0.f, 1.f);
		const float Base = 1.f - 0.75f * AB;
		Out[0] = FMath::Cos(X * HALF_PI) * Base;
		Out[1] = FMath::Sin(X * HALF_PI) * Base;
		Out[2] = AB;
		OutPitch = 0.92f + 0.16f * T + 0.04f * AB;
	}

	EFPGHitCause HitCause(bool bHasAttacker, uint8 ItemEffect)
	{
		if (!bHasAttacker) { return EFPGHitCause::Collision; }
		switch (static_cast<EFPGItemEffect>(ItemEffect))
		{
		case EFPGItemEffect::Projectile:
		case EFPGItemEffect::Warhead:
		case EFPGItemEffect::Mine:
			return EFPGHitCause::MissileProximity;
		case EFPGItemEffect::Flak:
			return EFPGHitCause::Flak;
		default:
			// 기총·레일건·레이저·드론 — 총알류
			return EFPGHitCause::Bullet;
		}
	}

	EFPGSfx HitSfx(EFPGHitCause Cause)
	{
		switch (Cause)
		{
		case EFPGHitCause::MissileProximity: return EFPGSfx::Hit_Missile_Proximity;
		case EFPGHitCause::Flak:             return EFPGSfx::Hit_Flak;
		case EFPGHitCause::Collision:        return EFPGSfx::Hit_Collision;
		default:                             return EFPGSfx::Hit_Bullet;
		}
	}

	bool ListenerLocation(const UObject* WorldContext, FVector& Out)
	{
		UWorld* W = WorldOf(WorldContext);
		APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
		if (!PC) { return false; }
		FVector Front, Right;
		PC->GetAudioListenerPosition(Out, Front, Right);
		return true;
	}

	UAudioComponent* Play2D(const UObject* WorldContext, EFPGSfx Sfx, float Volume, float Pitch, bool bUI)
	{
		UWorld* W = WorldOf(WorldContext);
		USoundBase* S = W ? Get(Sfx) : nullptr;
		if (!S) { return nullptr; }
		NotePlayed(Sfx);
		UAudioComponent* C = UGameplayStatics::CreateSound2D(W, S, Volume * UserVolume(WorldContext), Pitch, 0.f, nullptr, false, true);
		if (C)
		{
			C->bIsUISound = bUI;
			C->Play();
		}
		return C;
	}

	UAudioComponent* PlayAt(const UObject* WorldContext, EFPGSfx Sfx, const FVector& Location, float Volume, AActor* AttachTo)
	{
		UWorld* W = WorldOf(WorldContext);
		USoundBase* S = W ? Get(Sfx) : nullptr;
		if (!S || Volume <= 0.001f) { return nullptr; }
		NotePlayed(Sfx);
		const float V = Volume * UserVolume(WorldContext);
		if (AttachTo && AttachTo->GetRootComponent())
		{
			return UGameplayStatics::SpawnSoundAttached(S, AttachTo->GetRootComponent(), NAME_None, FVector::ZeroVector,
				EAttachLocation::KeepRelativeOffset, true, V, 1.f, 0.f, WorldAttenuationAsset());
		}
		return UGameplayStatics::SpawnSoundAtLocation(W, S, Location, FRotator::ZeroRotator, V, 1.f, 0.f, WorldAttenuationAsset());
	}

	void PlayNearFar(const UObject* WorldContext, EFPGSfx Near, EFPGSfx Far, const FVector& Location, float Volume, AActor* AttachTo)
	{
		FVector L;
		const float Dist = ListenerLocation(WorldContext, L) ? FVector::Dist(L, Location) : 0.f;
		float N, F;
		NearFarWeights(Dist, N, F);
		if (N > 0.05f) { PlayAt(WorldContext, Near, Location, Volume * N, AttachTo); }
		if (F > 0.05f) { PlayAt(WorldContext, Far, Location, Volume * F, AttachTo); }
	}

	UAudioComponent* MakeLoop(AActor* Owner, EFPGSfx Sfx, bool b3D)
	{
		if (!Owner || !WorldOf(Owner)) { return nullptr; }
		USoundBase* S = Get(Sfx);
		if (!S) { return nullptr; }
		UAudioComponent* C = NewObject<UAudioComponent>(Owner);
		C->SetSound(S);
		C->bAutoActivate = false;
		C->bAutoDestroy = false;
		C->bAllowSpatialization = b3D;
		C->bIsUISound = false;
		if (b3D) { C->AttenuationSettings = WorldAttenuationAsset(); }
		if (Owner->GetRootComponent()) { C->SetupAttachment(Owner->GetRootComponent()); }
		C->RegisterComponent();
		return C;
	}

	int32 PlayCount(EFPGSfx Sfx) { return Sfx < EFPGSfx::Count ? GPlayCounts[static_cast<int32>(Sfx)] : 0; }
	void ResetPlayCounts() { FMemory::Memzero(GPlayCounts); }

	void NotePlayed(EFPGSfx Sfx)
	{
		if (Sfx < EFPGSfx::Count) { ++GPlayCounts[static_cast<int32>(Sfx)]; }
		UE_LOG(LogFPGSfx, Verbose, TEXT("sfx %s"), *AssetName(Sfx));
	}
}
