#include "Gameplay/FPGCoinFeedback.h"

#include "Gameplay/FPGCombatActors.h"
#include "Items/FPGItemVisuals.h"

#include "Components/AudioComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "HAL/PlatformFileManager.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/FileHelper.h"
#include "Sound/SoundWaveProcedural.h"
#include "TimerManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogFPGCoin, Log, All);

namespace FPGCoinFeedback
{
	void ToneFrequencies(int32 Combo, float& OutLow, float& OutHigh)
	{
		const float Shift = FMath::Pow(2.f, FMath::Clamp(Combo, 0, MaxCombo) / 12.f);
		OutLow = BaseLowHz * Shift;
		OutHigh = BaseHighHz * Shift;
	}

	void GenerateChime(int32 Combo, TArray<int16>& OutSamples)
	{
		float Low, High;
		ToneFrequencies(Combo, Low, High);
		const int32 N = FMath::RoundToInt(TotalSec * SampleRate);
		const int32 Split = FMath::RoundToInt(FirstToneSec * SampleRate);
		OutSamples.SetNumUninitialized(N);
		double Phase = 0.0;
		for (int32 i = 0; i < N; ++i)
		{
			const bool bFirst = i < Split;
			const float F = bFirst ? Low : High;
			const float T = (bFirst ? i : i - Split) / float(SampleRate);
			// 위상을 이어 붙여 음이 바뀌는 순간 딸깍 소리가 나지 않게 합니다.
			Phase += 2.0 * PI * F / SampleRate;
			// 짧은 어택(3 ms) · 첫 음은 평평하게 · 둘째 음은 지수 감쇠
			const float Attack = FMath::Min(1.f, T / 0.003f);
			const float Env = bFirst ? Attack * 0.85f : Attack * FMath::Exp(-T * 9.f);
			const float Wave = FMath::Sin(Phase) + 0.32f * FMath::Sin(2.0 * Phase) + 0.12f * FMath::Sin(3.0 * Phase);
			const float Fade = (i > N - 200) ? (N - i) / 200.f : 1.f;   // 끝 클릭 방지
			OutSamples[i] = static_cast<int16>(FMath::Clamp(Wave / 1.44f * Env * Fade * 0.9f, -1.f, 1.f) * 32767.f);
		}
	}

	void PlayChime(UObject* WorldContext, int32 Combo, float Volume)
	{
		UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
		if (!World || World->GetNetMode() == NM_DedicatedServer) { return; }

		TArray<int16> Samples;
		GenerateChime(Combo, Samples);

		USoundWaveProcedural* Wave = NewObject<USoundWaveProcedural>();
		Wave->SetSampleRate(SampleRate);
		Wave->NumChannels = 1;
		Wave->Duration = TotalSec;
		Wave->SoundGroup = SOUNDGROUP_Default;
		Wave->bLooping = false;
		Wave->QueueAudio(reinterpret_cast<const uint8*>(Samples.GetData()), Samples.Num() * sizeof(int16));

		if (UAudioComponent* Comp = UGameplayStatics::SpawnSound2D(World, Wave, Volume, 1.f, 0.f, nullptr, false, true))
		{
			// 절차 음원은 데이터가 끝나도 무음을 계속 내므로 길이만큼 재생 후 멈춥니다.
			TWeakObjectPtr<UAudioComponent> Weak = Comp;
			FTimerHandle H;
			World->GetTimerManager().SetTimer(H, FTimerDelegate::CreateLambda([Weak]() { if (Weak.IsValid()) { Weak->Stop(); } }), TotalSec + 0.05f, false);
		}
		UE_LOG(LogFPGCoin, Verbose, TEXT("coin chime combo %d"), Combo);
	}

	bool WriteWav(const FString& Path, const TArray<int16>& Samples)
	{
		TArray<uint8> Bytes;
		auto Put32 = [&Bytes](uint32 V) { for (int32 i = 0; i < 4; ++i) { Bytes.Add((V >> (8 * i)) & 0xFF); } };
		auto Put16 = [&Bytes](uint16 V) { Bytes.Add(V & 0xFF); Bytes.Add(V >> 8); };
		auto PutTag = [&Bytes](const char* Tag) { for (int32 i = 0; i < 4; ++i) { Bytes.Add(Tag[i]); } };
		const uint32 DataBytes = Samples.Num() * 2;
		PutTag("RIFF"); Put32(36 + DataBytes); PutTag("WAVE");
		PutTag("fmt "); Put32(16); Put16(1); Put16(1); Put32(SampleRate); Put32(SampleRate * 2); Put16(2); Put16(16);
		PutTag("data"); Put32(DataBytes);
		Bytes.Append(reinterpret_cast<const uint8*>(Samples.GetData()), DataBytes);
		return FFileHelper::SaveArrayToFile(Bytes, *Path);
	}
}

// ─────────────────────────────────────────────────────────────

AFPGCoinFlyFx::AFPGCoinFlyFx()
{
	PrimaryActorTick.bCanEverTick = true;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
}

void AFPGCoinFlyFx::Start(const FVector& From, AActor* InTarget, bool bInSmall)
{
	bSmall = bInSmall;
	StartScale = bInSmall ? 0.35f : 1.f;
	StartLoc = From;
	Target = InTarget;
	SetActorLocation(From);
	SetLifeSpan(Duration + 0.2f);

	UStaticMesh* Cyl = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	UMaterialInterface* Glow = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineMaterials/EmissiveMeshMaterial.EmissiveMeshMaterial"));
	UMaterialInterface* Lit = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	auto Make = [&](UMaterialInterface* Mat, const FLinearColor& Color, const FVector& SizeCm) -> UStaticMeshComponent*
	{
		if (!Cyl || !Mat) { return nullptr; }
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
		C->SetupAttachment(Root);
		C->SetStaticMesh(Cyl);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetCastShadow(false);
		C->SetRelativeRotation(FRotator(0, 0, 90));
		C->SetRelativeScale3D(SizeCm / (Cyl->GetBounds().BoxExtent * 2.0));
		UMaterialInstanceDynamic* Mid = UMaterialInstanceDynamic::Create(Mat, this);
		Mid->SetVectorParameterValue(TEXT("Color"), Color);
		C->SetMaterial(0, Mid);
		C->RegisterComponent();
		AddInstanceComponent(C);
		return C;
	};
	Rim = Make(Glow, FPGItemVisuals::Hex(TEXT("FFD27A")) * 4.f, FVector(1200, 1200, 160));
	Face = Make(Lit, FPGItemVisuals::Hex(TEXT("FFC23D")), FVector(980, 980, 200));
}

void AFPGCoinFlyFx::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Age += DeltaSeconds;
	const float T = FMath::Clamp(Age / Duration, 0.f, 1.f);
	const FVector Goal = Target.IsValid() ? Target->GetActorLocation() : StartLoc;
	// 처음엔 천천히, 끝에 빨려 들어가게 (ease-in) + 살짝 위로 휘는 궤적
	const float E = T * T;
	SetActorLocation(FMath::Lerp(StartLoc, Goal, E) + FVector(0, 0, (bSmall ? 300.f : 900.f) * FMath::Sin(T * PI)));
	Root->SetRelativeRotation(FRotator(0.f, 1080.f * Age, 0.f));
	SetActorScale3D(FVector(FMath::Lerp(StartScale, StartScale * 0.18f, E)));
	if (T >= 1.f)
	{
		AFPGFx::Flash(GetWorld(), Goal, bSmall ? 350.f : 900.f, FPGItemVisuals::Hex(TEXT("FFE39A")) * (bSmall ? 6.f : 12.f), 0.15f);
		Destroy();
	}
}
