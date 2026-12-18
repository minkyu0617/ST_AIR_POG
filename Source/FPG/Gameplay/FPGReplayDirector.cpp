#include "Gameplay/FPGReplayDirector.h"

#include "Core/FPGActorIterator.h"
#include "Core/Services/FPGDataRegistry.h"
#include "Flight/FPGAircraftPawn.h"
#include "Gameplay/FPGBotPilotComponent.h"
#include "Gameplay/FPGCombatActors.h"
#include "Gameplay/FPGItemRules.h"
#include "Items/FPGItemVisuals.h"
#include "UI/FPGHUD.h"

#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

DEFINE_LOG_CATEGORY_STATIC(LogFPGReplay, Log, All);

namespace
{
	const float Speeds[] = { 0.25f, 0.5f, 1.f, 2.f, 4.f };
	constexpr int32 NumSpeeds = 5;
}

AFPGReplayDirector::AFPGReplayDirector()
{
	PrimaryActorTick.bCanEverTick = true;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
}

AFPGReplayDirector* AFPGReplayDirector::Get(UWorld* World)
{
	if (!World) { return nullptr; }
	for (TFPGActorIterator<AFPGReplayDirector> It(World); It; ++It) { return *It; }
	return nullptr;
}

float AFPGReplayDirector::GetSpeed() const { return Speeds[FMath::Clamp(SpeedIndex, 0, NumSpeeds - 1)]; }

bool AFPGReplayDirector::StartReplay(AFPGAircraftPawn* LocalPawn, const FString& Path, bool bTest)
{
	if (!LocalPawn || !Replay.LoadFromFile(Path) || Replay.Actors.Num() == 0 || Replay.Frames.Num() == 0)
	{
		UE_LOG(LogFPGReplay, Error, TEXT("리플레이를 읽지 못했습니다: %s"), *Path);
		return false;
	}
	Local = LocalPawn;
	bTestMode = bTest;
	if (bTestMode) { SpeedIndex = NumSpeeds - 1; }
	LocalPawn->SetReplayPlaybackSpeed(GetSpeed());
	Puppets.SetNum(Replay.Actors.Num());
	Shown.Init(false, Replay.Actors.Num());
	LastTracer.Init(-100.f, Replay.Actors.Num());

	// 로컬 폰 = 기록 주인 (Actors[0])
	const FFPGReplayActor& Me = Replay.Actors[0];
	LocalPawn->SetPreMatchHold(true);
	LocalPawn->SetFrozen(true);
	LocalPawn->SetActorEnableCollision(false);
	if (!Me.AircraftId.IsNone()) { LocalPawn->ChangeAircraft(Me.AircraftId); }
	if (!Me.Paint.IsNone()) { LocalPawn->SetPaint(Me.Paint); }
	LocalPawn->SetInsignia(Me.Emblem, Me.Team, Me.Tag);
	Puppets[0] = LocalPawn;
	Shown[0] = true;

	if (APlayerController* PC = Cast<APlayerController>(LocalPawn->GetController()))
	{
		if (AFPGHUD* Hud = Cast<AFPGHUD>(PC->GetHUD())) { Hud->ShowReplayHud(); }
	}
	UE_LOG(LogFPGReplay, Display, TEXT("리플레이 시작 — %s · %s · %.1f초 · 프레임 %d · 기체 %d · 사건 %d"), *Replay.Run.PlayerName, *Replay.Run.MapId.ToString(),
		Replay.Duration(), Replay.Frames.Num(), Replay.Actors.Num(), Replay.Events.Num());
	bStarted = true;
	Time = PrevTime = 0.f;
	Apply(true);
	return true;
}

void AFPGReplayDirector::Seek(float DeltaSec)
{
	Time = FMath::Clamp(Time + DeltaSec, 0.f, Replay.Duration());
	Apply(true);
}

void AFPGReplayDirector::StepSpeed(int32 Dir)
{
	SpeedIndex = FMath::Clamp(SpeedIndex + Dir, 0, NumSpeeds - 1);
	if (AFPGAircraftPawn* P = Local.Get()) { P->SetReplayPlaybackSpeed(GetSpeed()); }
}

void AFPGReplayDirector::Restart()
{
	Time = 0.f;
	bPaused = false;
	Apply(true);
}

int32 AFPGReplayDirector::GetKillsSoFar() const
{
	int32 N = 0;
	for (const FFPGReplayEvent& E : Replay.Events)
	{
		if (E.T <= Time && E.Kind == FFPGReplayEvent::EKind::Kill && E.Killer == 0 && E.Victim != 0) { ++N; }
	}
	return N;
}

int32 AFPGReplayDirector::GetEnemiesAt() const
{
	int32 N = 0;
	for (int32 i = 1; i < Shown.Num(); ++i) { if (Shown[i]) { ++N; } }
	return N;
}

void AFPGReplayDirector::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!bStarted) { return; }
	if (!bPaused && !IsEnded())
	{
		Time = FMath::Min(Time + DeltaSeconds * GetSpeed(), Replay.Duration());
		Apply(false);
	}

	if (bTestMode && !bReported)
	{
		const float Dur = FMath::Max(Replay.Duration(), 0.1f);
		const float Marks[] = { 0.2f, 0.55f, 0.9f };
		constexpr int32 NumMarks = 3;
		if (TestShots < NumMarks && Time >= Dur * Marks[TestShots])
		{
			const FString Path = FPaths::Combine(FPaths::ScreenShotDir(), FString::Printf(TEXT("FPG_RPL_%02d.png"), TestShots));
			FScreenshotRequest::RequestScreenshot(Path, /*bShowUI=*/true, /*bAddFilenameSuffix=*/false);
			UE_LOG(LogFPGReplay, Display, TEXT("FPGReplayTest shot: %s"), *Path);
			++TestShots;
		}
		if (IsEnded())
		{
			bReported = true;
			const bool bPlayerDead = Replay.Actors[0].DeathT >= 0.f;
			const bool bPass = TestShots == NumMarks && MaxPuppets > 0 && Shown[0] != bPlayerDead;
			const FString Text = FString::Printf(TEXT("리플레이 보고서\n  %s · %s · %.1f초 · 프레임 %d · 기체 %d (동시 최대 꼭두각시 %d) · 격추 %d / 기록 %d · 촬영 %d\n  결과: %s\n"),
				*Replay.Run.PlayerName, *Replay.Run.MapId.ToString(), Replay.Duration(), Replay.Frames.Num(), Replay.Actors.Num(), MaxPuppets, GetKillsSoFar(), Replay.Run.Kills, TestShots,
				bPass ? TEXT("PASS") : TEXT("FAIL"));
			UE_LOG(LogFPGReplay, Display, TEXT("%s"), *Text);
			FFileHelper::SaveStringToFile(Text, *(FPaths::ProjectLogDir() / TEXT("FPGReplayReport.txt")), FFileHelper::EEncodingOptions::ForceUTF8);
			FTimerHandle H;
			GetWorldTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(this, []() { FPlatformMisc::RequestExit(false, TEXT("FPGReplayTest")); }), 1.0f, false);
		}
	}
}

AFPGAircraftPawn* AFPGReplayDirector::EnsurePuppet(int32 Id)
{
	if (!Puppets.IsValidIndex(Id)) { return nullptr; }
	if (AFPGAircraftPawn* P = Puppets[Id].Get()) { return P; }
	UWorld* World = GetWorld();
	const FFPGReplayActor& A = Replay.Actors[Id];
	const UFPGDataRegistry* Reg = FPGItems::Registry(this);
	const FTransform Xf(FRotator::ZeroRotator, FVector(0, 0, -1.0e6));
	AFPGAircraftPawn* P = World->SpawnActorDeferred<AFPGAircraftPawn>(AFPGAircraftPawn::StaticClass(), Xf, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!P) { return nullptr; }
	P->ConfigureAsBot(A.Name, Reg ? Reg->GetTeamColor(A.Team) : FLinearColor::White);
	UGameplayStatics::FinishSpawningActor(P, Xf);
	if (!A.AircraftId.IsNone()) { P->ChangeAircraft(A.AircraftId); }
	P->SetInsignia(A.Emblem, A.Team, A.Tag);
	if (!A.Paint.IsNone()) { P->SetPaint(A.Paint); }
	if (UFPGBotPilotComponent* Bot = P->GetBotPilot()) { Bot->SetEnabled(false); }
	P->SetPreMatchHold(true);
	P->SetFrozen(true);
	P->SetActorEnableCollision(false);
	P->SetActorHiddenInGame(true);
	Puppets[Id] = P;
	return P;
}

void AFPGReplayDirector::SetShown(int32 Id, bool bShown)
{
	if (!Shown.IsValidIndex(Id) || Shown[Id] == bShown) { return; }
	Shown[Id] = bShown;
	if (AFPGAircraftPawn* P = Puppets[Id].Get()) { P->SetActorHiddenInGame(!bShown); }
}

void AFPGReplayDirector::Apply(bool bJumped)
{
	int32 A = 0, B = 0;
	float Alpha = 0.f;
	if (!Replay.Locate(Time, A, B, Alpha)) { return; }
	const FFPGReplayFrame& FA = Replay.Frames[A];
	const FFPGReplayFrame& FB = Replay.Frames[B];

	// 이번 프레임에 있는 기체 — 둘 다 Id 오름차순 (녹화 순서)
	TArray<bool> Present;
	Present.Init(false, Replay.Actors.Num());
	int32 j = 0;
	for (const FFPGReplaySample& SA : FA.Samples)
	{
		if (!Replay.Actors.IsValidIndex(SA.Id)) { continue; }
		while (j < FB.Samples.Num() && FB.Samples[j].Id < SA.Id) { ++j; }
		const FFPGReplaySample* SB = (j < FB.Samples.Num() && FB.Samples[j].Id == SA.Id) ? &FB.Samples[j] : nullptr;
		const FVector Loc = SB ? FMath::Lerp(FVector(SA.Loc), FVector(SB->Loc), Alpha) : FVector(SA.Loc);
		const FQuat Rot = SB ? FQuat::Slerp(FRotator(SA.Rot).Quaternion(), FRotator(SB->Rot).Quaternion(), Alpha) : FRotator(SA.Rot).Quaternion();
		AFPGAircraftPawn* P = EnsurePuppet(SA.Id);
		if (!P) { continue; }
		P->SetActorLocationAndRotation(Loc, Rot, false, nullptr, ETeleportType::TeleportPhysics);
		Present[SA.Id] = true;

		// 예광탄 — 발사 중이면 0.08초(재생 시간)마다 기수 앞으로 한 줄 (판정 없음)
		if ((SA.Flags & 1) && !bJumped && Time - LastTracer[SA.Id] >= 0.08f)
		{
			LastTracer[SA.Id] = Time;
			const FVector Dir = Rot.GetForwardVector();
			const FVector Start = Loc + Dir * 600.f;
			AFPGFx::Beam(GetWorld(), Start, Start + Dir * 6000.f, FPGItemVisuals::Hex(TEXT("FFD27A")) * 8.f, 30.f, 0.12f);
		}
	}

	// 격추 — 앞으로 재생하며 격추 시각을 지나면 폭발. 뒤로 가거나 건너뛰면 연출 없이 보이기만 맞춤.
	for (int32 Id = 0; Id < Replay.Actors.Num(); ++Id)
	{
		const FFPGReplayActor& RA = Replay.Actors[Id];
		const bool bDead = RA.DeathT >= 0.f && Time >= RA.DeathT;
		if (!bJumped && RA.DeathT >= 0.f && PrevTime < RA.DeathT && Time >= RA.DeathT)
		{
			if (AFPGAircraftPawn* P = Puppets[Id].Get()) { AFPGFx::BlastAircraft(P); }
		}
		SetShown(Id, Present[Id] && !bDead);
	}
	MaxPuppets = FMath::Max(MaxPuppets, GetEnemiesAt());
	PrevTime = Time;
}
