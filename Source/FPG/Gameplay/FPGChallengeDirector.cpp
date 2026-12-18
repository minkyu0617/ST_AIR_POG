#include "Gameplay/FPGChallengeDirector.h"

#include "Combat/FPGHealthComponent.h"
#include "Core/FPGActorIterator.h"
#include "Core/Services/FPGDataRegistry.h"
#include "Core/Services/FPGProfileSave.h"
#include "Core/Services/FPGProfileSubsystem.h"
#include "Flight/FPGAircraftPawn.h"
#include "Flight/FlightTypes.h"
#include "Gameplay/FPGBotPilotComponent.h"
#include "Gameplay/FPGCombatActors.h"
#include "Gameplay/FPGItemRules.h"
#include "Gameplay/FPGLoadoutComponent.h"
#include "Gameplay/FPGMatchFlow.h"
#include "Gameplay/FPGMatchStats.h"
#include "Gameplay/FPGTeamBattle.h"
#include "UI/FPGHUD.h"
#include "World/FPGMapBlockout.h"

#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "TimerManager.h"
#include "UnrealClient.h"

DEFINE_LOG_CATEGORY_STATIC(LogFPGChallenge, Log, All);

#define LOCTEXT_NAMESPACE "FPGChallenge"

namespace
{
	constexpr double M = 100.0;
	constexpr int32 PlayerTeam = 1;   // BLUE
	constexpr int32 EnemyTeam = 0;    // RED
}

AFPGChallengeDirector::AFPGChallengeDirector()
{
	PrimaryActorTick.bCanEverTick = true;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
}

AFPGChallengeDirector* AFPGChallengeDirector::Get(UWorld* World)
{
	if (!World) { return nullptr; }
	for (TFPGActorIterator<AFPGChallengeDirector> It(World); It; ++It) { return *It; }
	return nullptr;
}

float AFPGChallengeDirector::Tune(const TCHAR* Key, float Fallback) const
{
	return FPGItems::Combat(this, Key, Fallback);
}

// ─────────────────────────────────────────────────────────────
// 시작
// ─────────────────────────────────────────────────────────────

void AFPGChallengeDirector::StartChallenge(AFPGAircraftPawn* InPlayer, bool bTest)
{
	UWorld* World = GetWorld();
	if (!World || !InPlayer || !HasAuthority()) { return; }
	Player = InPlayer;
	bTestMode = bTest;
	RunId = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	if (bTestMode)
	{
		TestTimeLimit = 60.f;
		FParse::Value(FCommandLine::Get(), TEXT("FPGChallengeTime="), TestTimeLimit);
	}

	// 위협 곡선 (P5)
	Curve.StartAlive = FMath::RoundToInt(Tune(TEXT("CHL_START_ALIVE"), Curve.StartAlive));
	Curve.MaxAlive = FMath::RoundToInt(Tune(TEXT("CHL_MAX_ALIVE"), Curve.MaxAlive));
	Curve.RampSec = Tune(TEXT("CHL_RAMP_SEC"), Curve.RampSec);
	Curve.StartHpPct = Tune(TEXT("CHL_START_HP_PCT"), Curve.StartHpPct);
	Curve.HpPctPerMin = Tune(TEXT("CHL_HP_PCT_PER_MIN"), Curve.HpPctPerMin);
	Curve.MaxHpPct = Tune(TEXT("CHL_MAX_HP_PCT"), Curve.MaxHpPct);
	Curve.StartGapSec = Tune(TEXT("CHL_START_GAP_SEC"), Curve.StartGapSec);
	Curve.MinGapSec = Tune(TEXT("CHL_MIN_GAP_SEC"), Curve.MinGapSec);
	Curve.GapCutPerMin = Tune(TEXT("CHL_GAP_CUT_PER_MIN"), Curve.GapCutPerMin);
	Curve.AceEverySec = Tune(TEXT("CHL_ACE_EVERY_SEC"), Curve.AceEverySec);
	Curve.AceHpMult = Tune(TEXT("CHL_ACE_HP_MULT"), Curve.AceHpMult);
	Threat = FPGChallenge::ThreatAt(0.f, Curve);

	AFPGMapBlockout* Map = nullptr;
	for (TFPGActorIterator<AFPGMapBlockout> It(World); It; ++It) { Map = *It; break; }
	MapId = Map ? Map->GetMapId().ToString() : TEXT("NOMAP");

	// 기준 기록 — 개인 최고 · 이번 주 1위 (HUD "최고 기록까지")
	if (UFPGChallengeSubsystem* Rec = UFPGChallengeSubsystem::Get(this))
	{
		if (const FFPGChallengeRun* Best = Rec->GetPersonalBest()) { BestAtStart = Best->SurviveSec; }
		Rec->Backend().QueryTop(FPGChallenge::EPeriod::Week, Rec->CurrentPeriodKey(FPGChallenge::EPeriod::Week), 1,
			[WeakThis = TWeakObjectPtr<AFPGChallengeDirector>(this)](const TArray<FFPGChallengeRun>& Top)
			{
				if (WeakThis.IsValid() && Top.Num()) { WeakThis->WeekTopAtStart = Top[0].SurviveSec; }
			});
	}

	// 플레이어 — 목숨 1개, 기본 아이템 2개 (팀전 출격 준비와 같은 규칙, D-37)
	InPlayer->Tags.AddUnique(TEXT("PLAYER"));
	InPlayer->SetTeam(PlayerTeam);
	if (bTestMode) { InPlayer->SetAutopilot(true); }
	if (UFPGLoadoutComponent* L = InPlayer->GetLoadout())
	{
		L->ResetForRespawn();
		if (const UFPGDataRegistry* Reg = FPGItems::Registry(this))
		{
			for (const FName& Id : FPGTeamBattle::DefaultItems(*Reg, 2)) { L->GiveItem(Id, /*bConvertIfFull=*/false); }
		}
		L->SelectSlot(1);
	}
	MinZ = InPlayer->GetActorLocation().Z - Tune(TEXT("CHL_MIN_ALT_BELOW_START_M"), 200.f) * M;

	// 리플레이 머리
	Replay = FFPGReplay();
	Replay.SampleHz = FMath::Clamp(Tune(TEXT("CHL_REPLAY_HZ"), 10.f), 2.f, 30.f);
	{
		const UFPGProfileSubsystem* Prof = UFPGProfileSubsystem::Get(this);
		const FString Name = Prof && !Prof->GetProfile()->PilotName.IsEmpty() ? Prof->GetProfile()->PilotName : FString(TEXT("PILOT"));
		Actors.Add({ InPlayer, Name, true, false, AddReplayActor(InPlayer, Name, true, false) });
		if (UFPGHealthComponent* H = InPlayer->GetHealth())
		{
			H->OnDeath.AddWeakLambda(this, [this](AActor* Killer) { HandleDeath(0, Killer); });
		}
	}

	if (APlayerController* PC = Cast<APlayerController>(InPlayer->GetController()))
	{
		if (AFPGHUD* Hud = Cast<AFPGHUD>(PC->GetHUD())) { Hud->ShowChallengeHud(); }
	}

	UE_LOG(LogFPGChallenge, Display, TEXT("챌린지 시작 — 맵 %s · 기체 %s · 개인 최고 %.1f초%s"), *MapId, *InPlayer->GetAircraftId().ToString(), BestAtStart,
		bTestMode ? *FString::Printf(TEXT(" (자동 테스트 %.0f초)"), TestTimeLimit) : TEXT(""));
	ReportLines.Add(FString::Printf(TEXT("맵 %s · 기체 %s · 위협 곡선 동시 %d→%d (%.0f초마다 +1) · 체력 %.0f%%→%.0f%% · 에이스 %.0f초마다"),
		*MapId, *InPlayer->GetAircraftId().ToString(), Curve.StartAlive, Curve.MaxAlive, Curve.RampSec, Curve.StartHpPct, Curve.MaxHpPct, Curve.AceEverySec));

	// 카운트다운 (경기 흐름) — 끝나면 Go
	Stage = EStage::Countdown;
	InPlayer->SetPreMatchHold(true);
	UFPGMatchFlowSubsystem* Flow = UFPGMatchFlowSubsystem::Get(this);
	const float Sec = Tune(TEXT("CHL_COUNTDOWN_SEC"), 3.f);
	if (Flow && Sec > 0.f && !bTestMode)
	{
		Flow->BeginCountdown(Sec, LOCTEXT("CountdownSub", "챌린지 — 목숨 1개 · 끝없이 몰려오는 적에게서 오래 버티십시오"),
			[WeakThis = TWeakObjectPtr<AFPGChallengeDirector>(this)]() { if (WeakThis.IsValid()) { WeakThis->Go(); } });
		return;
	}
	if (Flow) { Flow->MarkPlaying(); }
	Go();
}

void AFPGChallengeDirector::Go()
{
	if (Stage != EStage::Countdown) { return; }
	Stage = EStage::Playing;
	if (AFPGAircraftPawn* P = Player.Get()) { P->SetPreMatchHold(false); }
	StartTime = GetWorld()->GetTimeSeconds();
	NextSpawnAt = StartTime + 1.0f;
	NextAceAt = Curve.AceEverySec > 0.f ? StartTime + Curve.AceEverySec : -1.f;
	NextSampleAt = StartTime;
	bRecording = true;
	if (UFPGMatchStats* S = UFPGMatchStats::Get(this)) { S->Record(EFPGMatchEvent::Info, nullptr, nullptr, NAME_None, 0.f, TEXT("챌린지 시작")); }
	if (bTestMode)
	{
		FTimerHandle H;
		GetWorldTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(this, [this]() { Shot(TEXT("playing")); }), 10.f, false);
		FTimerHandle H2;
		GetWorldTimerManager().SetTimer(H2, FTimerDelegate::CreateWeakLambda(this, [this]() { Shot(TEXT("later")); }), FMath::Max(12.f, TestTimeLimit * 0.75f), false);
	}
}

// ─────────────────────────────────────────────────────────────
// 진행
// ─────────────────────────────────────────────────────────────

void AFPGChallengeDirector::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (Stage == EStage::Playing) { TickPlaying(DeltaSeconds); }
	// 격추 뒤 폭발까지 잠깐 더 녹화 (리플레이 끝 장면)
	if (bRecording && (Stage == EStage::Playing || Stage == EStage::Ending))
	{
		const float Now = GetWorld()->GetTimeSeconds();
		if (Now >= NextSampleAt)
		{
			NextSampleAt = Now + 1.f / Replay.SampleHz;
			SampleReplay(Now - StartTime);
		}
	}
}

float AFPGChallengeDirector::GetElapsed() const
{
	if (Stage == EStage::Playing) { return GetWorld()->GetTimeSeconds() - StartTime; }
	if (Stage == EStage::Ending || Stage == EStage::Finished) { return EndTime - StartTime; }
	return 0.f;
}

int32 AFPGChallengeDirector::GetEnemiesAlive() const
{
	int32 N = 0;
	for (int32 i = 1; i < Actors.Num(); ++i) { if (Actors[i].bAlive && Actors[i].Pawn.IsValid()) { ++N; } }
	return N;
}

void AFPGChallengeDirector::TickPlaying(float DeltaSeconds)
{
	AFPGAircraftPawn* P = Player.Get();
	if (!P) { return; }
	const float Now = GetWorld()->GetTimeSeconds();
	const float Elapsed = Now - StartTime;

	const FPGChallenge::FThreat New = FPGChallenge::ThreatAt(Elapsed, Curve);
	if (New.Level > Threat.Level)
	{
		ThreatUpAt = Now;
		ReportLines.Add(FString::Printf(TEXT("%6.1f초 위협 %d 단계 — 동시 적 %d · 체력 %.0f%% · 간격 %.1f초"), Elapsed, New.Level, New.MaxAlive, New.HpPct, New.GapSec));
	}
	Threat = New;

	// 빈자리 채우기 — 동시 적 수가 위협 단계만큼 될 때까지, 간격을 두고 한 기씩
	if (Now >= NextSpawnAt && GetEnemiesAlive() < Threat.MaxAlive)
	{
		const bool bAce = NextAceAt > 0.f && Now >= NextAceAt;
		if (bAce) { NextAceAt = Now + Curve.AceEverySec; }
		SpawnEnemy(bAce);
		NextSpawnAt = Now + Threat.GapSec;
	}

	if (Now >= NextGoalUpdate)
	{
		NextGoalUpdate = Now + 0.5f;
		UpdateBotGoals();
	}

	if (bTestMode && TestTimeLimit > 0.f && Elapsed >= TestTimeLimit)
	{
		Finish(LOCTEXT("TestEnd", "자동 테스트 시간 끝"));
	}
}

void AFPGChallengeDirector::SpawnEnemy(bool bAce)
{
	UWorld* World = GetWorld();
	AFPGAircraftPawn* P = Player.Get();
	const UFPGDataRegistry* Reg = FPGItems::Registry(this);
	if (!World || !P || !Reg) { return; }

	// 자리 — 플레이어 둘레 원 위. 대부분 앞쪽 반원에서 오지만 가끔 뒤에서도 (피해야 할 이유)
	const double Dist = Tune(TEXT("CHL_SPAWN_DIST_M"), 2200.f) * M;
	const float BehindChance = Tune(TEXT("CHL_SPAWN_BEHIND_CHANCE"), 0.2f);
	const float Yaw = P->GetActorRotation().Yaw + (FMath::FRand() < BehindChance ? FMath::FRandRange(120.f, 240.f) : FMath::FRandRange(-90.f, 90.f));
	const FVector Dir = FRotator(0.f, Yaw, 0.f).Vector();
	FVector Loc = P->GetActorLocation() + Dir * Dist;
	Loc.Z = FMath::Max(MinZ, P->GetActorLocation().Z + FMath::FRandRange(-1.f, 1.f) * Tune(TEXT("CHL_SPAWN_ALT_SPREAD_M"), 150.f) * M);
	const FRotator Rot(0.f, (-Dir).Rotation().Yaw, 0.f);

	const TArray<FName> Air = Reg->GetAircraftIds();
	const FName AircraftId = Air.Num() ? Air[FMath::RandRange(0, Air.Num() - 1)] : FName(TEXT("AIRCRAFT_FALCON"));
	const FString Name = bAce ? FString::Printf(TEXT("ACE-%d"), ++AcesSpawned) : FString::Printf(TEXT("BANDIT-%d"), EnemiesSpawned + 1);

	const FTransform Xf(Rot, Loc);
	AFPGAircraftPawn* E = World->SpawnActorDeferred<AFPGAircraftPawn>(AFPGAircraftPawn::StaticClass(), Xf, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!E) { return; }
	E->ConfigureAsBot(Name, Reg->GetTeamColor(EnemyTeam));
	UGameplayStatics::FinishSpawningActor(E, Xf);
	E->ChangeAircraft(AircraftId);
	E->SetInsignia(FString(), EnemyTeam, bAce ? FString(TEXT("ACE")) : FString());
	if (bAce) { E->SetPaint(TEXT("PAINT_NIGHT")); }
	if (UFPGHealthComponent* H = E->GetHealth())
	{
		const float Pct = Threat.HpPct * (bAce ? Curve.AceHpMult : 1.f);
		H->SetMaxHPKeepRatio(H->GetMaxHP() * FMath::Max(0.05f, Pct / 100.f));
		H->ResetToFull();
	}
	if (UFPGLoadoutComponent* L = E->GetLoadout())
	{
		L->ResetForRespawn();
		for (const FName& Id : FPGTeamBattle::DefaultItems(*Reg, bAce ? 2 : 1)) { L->GiveItem(Id, false); }
	}

	const int32 Index = Actors.Add({ E, Name, true, bAce, AddReplayActor(E, Name, false, bAce) });
	if (UFPGHealthComponent* H = E->GetHealth())
	{
		H->OnDeath.AddWeakLambda(this, [this, Index](AActor* Killer) { HandleDeath(Index, Killer); });
	}
	if (!bAce) { ++EnemiesSpawned; }
	if (bAce)
	{
		ReportLines.Add(FString::Printf(TEXT("%6.1f초 에이스 %s 등장 (%s)"), GetElapsed(), *Name, *AircraftId.ToString()));
		if (UFPGMatchStats* S = UFPGMatchStats::Get(this)) { S->Record(EFPGMatchEvent::Info, E, nullptr, NAME_None, 0.f, FString::Printf(TEXT("에이스 %s 등장"), *Name)); }
	}
	UpdateBotGoals();
}

void AFPGChallengeDirector::UpdateBotGoals()
{
	AFPGAircraftPawn* P = Player.Get();
	if (!P) { return; }
	const double Hunt = Tune(TEXT("CHL_HUNT_RADIUS_M"), 250.f) * M;
	for (int32 i = 1; i < Actors.Num(); ++i)
	{
		AFPGAircraftPawn* E = Actors[i].Pawn.Get();
		UFPGBotPilotComponent* Bot = E ? E->GetBotPilot() : nullptr;
		if (Bot && Actors[i].bAlive) { Bot->SetObjective(P->GetActorLocation(), Hunt, false); }   // 플레이어를 찾아옴 (교전 거리에 들면 교전)
	}
}

void AFPGChallengeDirector::HandleDeath(int32 Index, AActor* Killer)
{
	if (!Actors.IsValidIndex(Index) || !Actors[Index].bAlive || Stage != EStage::Playing) { return; }
	FActor& A = Actors[Index];
	AFPGAircraftPawn* Victim = A.Pawn.Get();
	A.bAlive = false;

	UFPGLoadoutComponent* VL = Victim ? Victim->GetLoadout() : nullptr;
	AFPGAircraftPawn* KillerPawn = Cast<AFPGAircraftPawn>(VL && VL->LastHitBy.IsValid() ? VL->LastHitBy.Get() : Killer);
	if (KillerPawn == Victim) { KillerPawn = nullptr; }
	if (UFPGMatchStats* Stats = UFPGMatchStats::Get(this))
	{
		Stats->Record(EFPGMatchEvent::Kill, KillerPawn, Victim, VL ? VL->LastHitItem : NAME_None, 0.f,
			KillerPawn ? FString::Printf(TEXT("%s ▸ %s"), *UFPGMatchStats::NameOf(KillerPawn), *A.Name) : FString::Printf(TEXT("%s 추락"), *A.Name));
	}

	// 리플레이 사건
	{
		const float T = GetWorld()->GetTimeSeconds() - StartTime;
		FFPGReplayEvent& Ev = Replay.Events.AddDefaulted_GetRef();
		Ev.T = T;
		Ev.Kind = FFPGReplayEvent::EKind::Kill;
		Ev.Victim = A.ReplayId;
		const FActor* K = KillerPawn ? Actors.FindByPredicate([KillerPawn](const FActor& X) { return X.Pawn.Get() == KillerPawn; }) : nullptr;
		Ev.Killer = K ? K->ReplayId : 0xFFFF;
		if (Replay.Actors.IsValidIndex(A.ReplayId)) { Replay.Actors[A.ReplayId].DeathT = T; }
	}

	if (Index == 0)
	{
		AFPGFx::BlastAircraft(Victim);   // 격추 폭발 (D-67)
		Victim->SetActorHiddenInGame(true);
		Victim->SetActorEnableCollision(false);
		Finish(KillerPawn ? FText::Format(LOCTEXT("LoseBy", "{0} 에게 격추"), FText::FromString(UFPGMatchStats::NameOf(KillerPawn))) : LOCTEXT("LoseCrash", "추락"));
		return;
	}

	if (KillerPawn && KillerPawn == Player.Get())
	{
		++Kills;
		const int32 Every = FMath::RoundToInt(Tune(TEXT("CHL_ITEM_EVERY_KILLS"), 3.f));
		if (Every > 0 && Kills % Every == 0) { GiveSupply(); }
	}
	ReportLines.Add(FString::Printf(TEXT("%6.1f초 %s 격추%s"), GetElapsed(), *A.Name, KillerPawn ? *FString::Printf(TEXT(" (by %s)"), *UFPGMatchStats::NameOf(KillerPawn)) : TEXT("")));
	RemoveActor(Index, true);
}

void AFPGChallengeDirector::GiveSupply()
{
	AFPGAircraftPawn* P = Player.Get();
	UFPGLoadoutComponent* L = P ? P->GetLoadout() : nullptr;
	const UFPGDataRegistry* Reg = FPGItems::Registry(this);
	if (!L || !Reg) { return; }
	const TArray<FName> Pool = FPGTeamBattle::SelectableItems(*Reg);
	if (!Pool.Num()) { return; }
	const FName Id = Pool[FMath::RandRange(0, Pool.Num() - 1)];
	if (L->GiveItem(Id, /*bConvertIfFull=*/true) != UFPGLoadoutComponent::EGive::Failed)
	{
		LastSupply = Id;
		SupplyAt = GetWorld()->GetTimeSeconds();
		ReportLines.Add(FString::Printf(TEXT("%6.1f초 보급 %s (격추 %d)"), GetElapsed(), *Id.ToString(), Kills));
	}
}

void AFPGChallengeDirector::RemoveActor(int32 Index, bool bExplode)
{
	if (!Actors.IsValidIndex(Index)) { return; }
	FActor& A = Actors[Index];
	A.bAlive = false;
	AFPGAircraftPawn* P = A.Pawn.Get();
	if (!P) { return; }
	if (bExplode) { AFPGFx::BlastAircraft(P); }
	P->SetActorHiddenInGame(true);
	P->SetActorEnableCollision(false);
	if (UFPGBotPilotComponent* Bot = P->GetBotPilot()) { Bot->SetEnabled(false); }
	P->SetFrozen(true);
	FTimerHandle H;
	TWeakObjectPtr<AFPGAircraftPawn> Weak = P;
	GetWorldTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(this, [Weak]() { if (Weak.IsValid()) { Weak->Destroy(); } }), 3.f, false);
}

void AFPGChallengeDirector::GetMarks(TArray<FMark>& Out) const
{
	for (int32 i = 1; i < Actors.Num(); ++i)
	{
		const AFPGAircraftPawn* E = Actors[i].Pawn.Get();
		if (!E || !Actors[i].bAlive) { continue; }
		FMark& K = Out.AddDefaulted_GetRef();
		K.Location = E->GetActorLocation();
		K.Yaw = E->GetActorRotation().Yaw;
		K.bAce = Actors[i].bAce;
		K.Pawn = const_cast<AFPGAircraftPawn*>(E);
	}
}

// ─────────────────────────────────────────────────────────────
// 리플레이 녹화
// ─────────────────────────────────────────────────────────────

uint16 AFPGChallengeDirector::AddReplayActor(AFPGAircraftPawn* Pawn, const FString& Name, bool bPlayer, bool bAce)
{
	FFPGReplayActor& A = Replay.Actors.AddDefaulted_GetRef();
	A.Name = Name;
	A.AircraftId = Pawn ? Pawn->GetAircraftId() : NAME_None;
	A.Paint = Pawn ? Pawn->GetPaint() : NAME_None;
	A.Team = Pawn ? Pawn->GetTeam() : -1;
	A.Emblem = Pawn ? Pawn->GetEmblemCode() : FString();
	A.Tag = Pawn ? Pawn->GetSquadronTag() : FString();
	A.bPlayer = bPlayer;
	A.bAce = bAce;
	A.SpawnT = Stage == EStage::Playing ? GetWorld()->GetTimeSeconds() - StartTime : 0.f;
	return static_cast<uint16>(Replay.Actors.Num() - 1);
}

void AFPGChallengeDirector::SampleReplay(float T)
{
	FFPGReplayFrame& F = Replay.Frames.AddDefaulted_GetRef();
	F.T = T;
	for (const FActor& A : Actors)
	{
		const AFPGAircraftPawn* P = A.Pawn.Get();
		if (!P || !A.bAlive) { continue; }
		FFPGReplaySample& S = F.Samples.AddDefaulted_GetRef();
		S.Id = A.ReplayId;
		S.Loc = FVector3f(P->GetActorLocation());
		S.Rot = FRotator3f(P->GetActorRotation());
		S.Flags = (P->GetLastInputFlags() & static_cast<uint8>(EFPGInputFlags::Fire)) ? 1 : 0;
	}
}

// ─────────────────────────────────────────────────────────────
// 끝 · 결과
// ─────────────────────────────────────────────────────────────

void AFPGChallengeDirector::DevFinish()
{
	if (Stage == EStage::Countdown) { Go(); }
	if (Stage == EStage::Playing) { Finish(LOCTEXT("DevEnd", "개발용 종료")); }
}

void AFPGChallengeDirector::Finish(const FText& Reason)
{
	if (Stage != EStage::Playing) { return; }
	Stage = EStage::Ending;
	EndTime = GetWorld()->GetTimeSeconds();
	Outcome.Reason = Reason;

	// 남은 적은 멈춤 (결과 화면 뒤에서 싸우지 않게)
	for (int32 i = 1; i < Actors.Num(); ++i)
	{
		if (AFPGAircraftPawn* E = Actors[i].Pawn.Get()) { if (UFPGBotPilotComponent* B = E->GetBotPilot()) { B->SetPeacefulFor(600.f); } }
	}

	// 기록
	FFPGChallengeRun& Run = Outcome.Run;
	Run.RunId = RunId;
	Run.PlayerName = Actors.Num() ? Actors[0].Name : FString(TEXT("PILOT"));
	Run.PlayerId = TEXT("LOCAL");
	Run.AircraftId = Player.IsValid() ? Player->GetAircraftId() : NAME_None;
	Run.MapId = FName(*MapId);
	Run.SurviveSec = EndTime - StartTime;
	Run.Kills = Kills;
	Run.MaxThreat = Threat.Level;
	Run.PlayedAtUtc = FDateTime::UtcNow();
	Replay.Run = Run;
	ReportLines.Add(FString::Printf(TEXT("%6.1f초 끝 — %s · 격추 %d · 위협 %d 단계 · 등장 %d기(에이스 %d)"), Run.SurviveSec, *Reason.ToString(), Kills, Threat.Level,
		EnemiesSpawned + AcesSpawned, AcesSpawned));
	UE_LOG(LogFPGChallenge, Display, TEXT("챌린지 끝 — %s · 생존 %.1f초 · 격추 %d · 위협 %d"), *Reason.ToString(), Run.SurviveSec, Kills, Threat.Level);

	// 폭발 장면까지 1.5초 더 녹화한 뒤 저장·제출 → 결과
	FTimerHandle H;
	GetWorldTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(this, [this]() { Publish(); }), bTestMode ? 1.0f : 2.5f, false);
}

void AFPGChallengeDirector::Publish()
{
	if (Stage != EStage::Ending) { return; }
	Stage = EStage::Finished;
	bRecording = false;
	const bool bCommit = !bTestMode && !FParse::Param(FCommandLine::Get(), TEXT("FPGFlowShot"));
	// 개발용 — 자동 테스트 기록도 순위표에 남겨 명예의 전당 화면을 채워 볼 때 (`run_challenge.ps1 -Commit`). 보상은 그래도 주지 않음.
	bool bCommitRecord = bCommit;
#if !UE_BUILD_SHIPPING
	bCommitRecord = bCommitRecord || (bTestMode && FParse::Param(FCommandLine::Get(), TEXT("FPGChallengeCommit")));
#endif

	// 리플레이 저장 (임시) → 기록 저장소가 보관 규칙대로 옮김
	const FString Temp = UFPGChallengeSubsystem::TempReplayPath(RunId);
	const bool bSaved = Replay.SaveToFile(Temp);
	if (bTestMode)
	{
		FFPGReplay Check;
		const bool bLoaded = Check.LoadFromFile(Temp);
		const int64 Size = IFileManager::Get().FileSize(*Temp);
		const bool bSame = bLoaded && Check.Frames.Num() == Replay.Frames.Num() && Check.Actors.Num() == Replay.Actors.Num()
			&& Check.Events.Num() == Replay.Events.Num() && Check.Run.RunId == Replay.Run.RunId;
		ReportLines.Add(FString::Printf(TEXT("리플레이 %s — 프레임 %d · 기체 %d · 사건 %d · %.1f초 · %lld 바이트 · 다시 읽기 %s"), bSaved ? TEXT("저장") : TEXT("저장 실패"),
			Replay.Frames.Num(), Replay.Actors.Num(), Replay.Events.Num(), Replay.Duration(), Size, bSame ? TEXT("PASS 일치") : TEXT("FAIL 불일치")));
		ReportLines.Add(FString::Printf(TEXT("리플레이 파일: %s"), *FPaths::ConvertRelativePathToFull(Temp)));
	}

	TWeakObjectPtr<AFPGChallengeDirector> WeakThis(this);
	auto AfterSubmit = [WeakThis, bCommit](const FFPGChallengeSubmitResult& Res)
	{
		if (!WeakThis.IsValid()) { return; }
		AFPGChallengeDirector* D = WeakThis.Get();
		D->Outcome.bSubmitted = Res.bOk;
		D->Outcome.Submit = Res;
		if (const UFPGChallengeSubsystem* Rec = UFPGChallengeSubsystem::Get(D))
		{
			const FFPGChallengeRun* Stored = Rec->FindLocalRun(D->RunId);
			D->Outcome.bReplaySaved = Stored && !Stored->ReplayFile.IsEmpty();
			if (Stored) { D->Outcome.Run.ReplayFile = Stored->ReplayFile; }
		}
		static const TCHAR* const Names[] = { TEXT("주간"), TEXT("월간"), TEXT("연간"), TEXT("전체") };
		for (int32 p = 0; p < FPGChallenge::NumPeriods; ++p)
		{
			D->ReportLines.Add(FString::Printf(TEXT("순위 %s %s — %d위 / %d%s"), Names[p], *Res.PeriodKey[p], Res.Rank[p], Res.Total[p], Res.bHall[p] ? TEXT(" · 명예의 전당") : TEXT("")));
		}

		// 보상 (P3 — 진행자가 결과를 보고 지급). 순위 보상 없음, 판 완료 · 격추 · 개인 최고
		if (UFPGProfileSubsystem* Prof = UFPGProfileSubsystem::Get(D))
		{
			FFPGRewardInput In;
			In.Rank = 0;
			In.NumPlayers = 1;
			In.Kills = D->Kills;
			In.bCompleted = true;
			In.bNewRecord = Res.bPersonalBest;
			D->Outcome.Rewards = Prof->GrantMatchRewards(In, bCommit);
			D->Outcome.bHasRewards = !D->bTestMode;
		}

		FFPGMatchResult R;
		R.Reason = D->Outcome.Reason.ToString();
		R.DurationSec = D->Outcome.Run.SurviveSec;
		R.MapId = D->Outcome.Run.MapId;
		R.ModeId = FPGChallenge::ModeId();
		R.PlayerRank = Res.Rank[0];
		R.bHasRewards = D->Outcome.bHasRewards;
		R.Rewards = D->Outcome.Rewards;
		if (D->bTestMode) { D->WriteReport(); }
		if (UFPGMatchFlowSubsystem* Flow = UFPGMatchFlowSubsystem::Get(D)) { Flow->FinishMatch(MoveTemp(R)); }

		if (D->bTestMode)
		{
			FTimerHandle H;
			D->GetWorldTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(D, [D]() { D->Shot(TEXT("result")); }), 1.0f, false);
			FTimerHandle H2;
			D->GetWorldTimerManager().SetTimer(H2, FTimerDelegate::CreateWeakLambda(D, []() { FPlatformMisc::RequestExit(false, TEXT("FPGChallengeTest")); }), 2.5f, false);
		}
	};

	if (UFPGChallengeSubsystem* Rec = UFPGChallengeSubsystem::Get(this))
	{
		Rec->Submit(Outcome.Run, bSaved ? Temp : FString(), bCommitRecord, AfterSubmit);
	}
	else
	{
		AfterSubmit(FFPGChallengeSubmitResult());
	}
}

// ─────────────────────────────────────────────────────────────
// 자동 테스트
// ─────────────────────────────────────────────────────────────

void AFPGChallengeDirector::Shot(const FString& Name)
{
	if (!bTestMode) { return; }
	const FString Path = FPaths::Combine(FPaths::ScreenShotDir(), FString::Printf(TEXT("FPG_CHL_%02d_%s.png"), ShotIndex++, *Name));
	FScreenshotRequest::RequestScreenshot(Path, /*bShowUI=*/true, /*bAddFilenameSuffix=*/false);
	UE_LOG(LogFPGChallenge, Display, TEXT("FPGChallengeTest shot: %s"), *Path);
}

void AFPGChallengeDirector::WriteReport()
{
	FString Text = TEXT("챌린지 보고서\n");
	for (const FString& L : ReportLines) { Text += TEXT("  ") + L + TEXT("\n"); }
	const bool bPass = Outcome.Run.SurviveSec > 5.f && (EnemiesSpawned + AcesSpawned) > 0 && Replay.Frames.Num() > 10
		&& ReportLines.ContainsByPredicate([](const FString& L) { return L.Contains(TEXT("PASS 일치")); }) && Outcome.bSubmitted;
	Text += FString::Printf(TEXT("  결과: %s · 생존 %.1f초 · 격추 %d · 남은 적 %d\n"), bPass ? TEXT("PASS") : TEXT("FAIL"), Outcome.Run.SurviveSec, Kills, GetEnemiesAlive());
	UE_LOG(LogFPGChallenge, Display, TEXT("%s"), *Text);
	FFileHelper::SaveStringToFile(Text, *(FPaths::ProjectLogDir() / TEXT("FPGChallengeReport.txt")), FFileHelper::EEncodingOptions::ForceUTF8);
}

#undef LOCTEXT_NAMESPACE
