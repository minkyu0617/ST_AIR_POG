#include "Gameplay/FPGMatchDirector.h"
#include "Gameplay/FPGDroneCarrier.h"
#include "Gameplay/FPGDroneCam.h"
#include "Squadron/FPGEmblem.h"
#include "Core/FPGActorIterator.h"

#include "Gameplay/FPGBotPilotComponent.h"
#include "Gameplay/FPGCoinFeedback.h"
#include "Core/Audio/FPGSounds.h"
#include "AudioMixerBlueprintLibrary.h"
#include "Gameplay/FPGCombatActors.h"
#include "Gameplay/FPGItemRules.h"
#include "Gameplay/FPGLoadoutComponent.h"
#include "Gameplay/FPGMatchFlow.h"
#include "Gameplay/FPGMatchStats.h"
#include "Core/Services/FPGProfileSubsystem.h"
#include "Gameplay/FPGPickupField.h"
#include "Combat/FPGHealthComponent.h"
#include "Core/Services/FPGDataRegistry.h"
#include "Flight/FPGAircraftPawn.h"
#include "Flight/FlightMovementComponent.h"
#include "Items/FPGItemVisuals.h"
#include "World/FPGMapBlockout.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "TimerManager.h"
#include "UnrealClient.h"

DEFINE_LOG_CATEGORY_STATIC(LogFPGDirector, Log, All);

namespace
{
	constexpr float M = 100.f;

	const FLinearColor BotColors[] = {
		FLinearColor(1.0f, 0.25f, 0.25f), FLinearColor(1.0f, 0.62f, 0.12f), FLinearColor(0.70f, 0.40f, 1.0f),
		FLinearColor(0.25f, 0.85f, 0.55f), FLinearColor(1.0f, 0.4f, 0.8f) };

	float HpOf(const AFPGAircraftPawn* P) { return (P && P->GetHealth()) ? P->GetHealth()->GetCurrentHP() : 0.f; }
}

AFPGMatchDirector::AFPGMatchDirector()
{
	PrimaryActorTick.bCanEverTick = true;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
}

AFPGMatchDirector* AFPGMatchDirector::Get(UWorld* World)
{
	if (!World) { return nullptr; }
	for (TFPGActorIterator<AFPGMatchDirector> It(World); It; ++It) { return *It; }
	return nullptr;
}

// ─────────────────────────────────────────────────────────────
// 시작 · 스폰
// ─────────────────────────────────────────────────────────────

void AFPGMatchDirector::StartMatch(AFPGAircraftPawn* InPlayer, int32 BotCount, float TimeLimitOverride, bool bTest, bool bRunLab)
{
	UWorld* World = GetWorld();
	if (!World || !InPlayer || !HasAuthority()) { return; }

	Player = InPlayer;
	bTestMode = bTest;
	FPGSounds::ResetPlayCounts();   // 보고서의 효과음 집계는 이 경기만
	BotsToSpawn = BotCount;
	InPlayer->Tags.Insert(TEXT("PLAYER"), 0);

	// 모드 규칙 — DT_Mode BattleFFA (docs/04 §4.4)
	if (const UFPGDataRegistry* Reg = FPGItems::Registry(this))
	{
		if (const FFPGModeRow* Mode = Reg->FindMode(TEXT("BattleFFA")))
		{
			StartLives = Mode->Lives > 0 ? Mode->Lives : 3;
			RespawnDelay = Mode->RespawnDelay;
			TimeLimit = Mode->TimeLimitSec > 0.f ? Mode->TimeLimitSec : 360.f;
			CountdownSec = Mode->CountdownSec;
		}
	}
	if (TimeLimitOverride > 0.f) { TimeLimit = TimeLimitOverride; }

	// 맵 · 획득 요소
	AFPGMapBlockout* Map = nullptr;
	for (TFPGActorIterator<AFPGMapBlockout> It(World); It; ++It) { Map = *It; break; }
	MapId = Map ? Map->GetMapId().ToString() : TEXT("NOMAP");
	if (Map)
	{
		FActorSpawnParameters P;
		P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		if (AFPGPickupField* F = World->SpawnActor<AFPGPickupField>(FVector::ZeroVector, FRotator::ZeroRotator, P))
		{
			F->Populate(Map, /*bRaceMode=*/false, /*Seed=*/1201);
			Field = F;
		}
		FVector C; double R;
		if (Map->GetBoundary(C, R)) { LabOrigin = C + FVector(0, 0, 3500.0 * M); }
		else { LabOrigin = Map->GetMapCenter() + FVector(0, 0, 3500.0 * M); }
	}

	Register(InPlayer, FPGItemVisuals::Hex(TEXT("5CC8FF")));

	if (bTest && FParse::Param(FCommandLine::Get(), TEXT("FPGFxShot"))) { BeginFxShot(); }
	else if (bTest && FParse::Param(FCommandLine::Get(), TEXT("FPGHudShot"))) { BeginHudShot(); }
	else if (bTest && FParse::Param(FCommandLine::Get(), TEXT("FPGViewShot"))) { BeginViewShot(); }
	else if (bTest && bRunLab) { BeginLab(); }
	else { BeginBattle(); }
}

AFPGAircraftPawn* AFPGMatchDirector::SpawnBot(int32 Index, const FVector& Location, const FRotator& Rotation)
{
	UWorld* World = GetWorld();
	const FTransform Xf(Rotation, Location);
	AFPGAircraftPawn* Bot = World->SpawnActorDeferred<AFPGAircraftPawn>(AFPGAircraftPawn::StaticClass(), Xf, nullptr, nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!Bot) { return nullptr; }
	const FString Name = Index < 0 ? FString(TEXT("DUMMY")) : FString::Printf(TEXT("BOT-%d"), Index + 1);
	Bot->ConfigureAsBot(Name, Index < 0 ? FLinearColor(0.85f, 0.85f, 0.9f) : BotColors[Index % UE_ARRAY_COUNT(BotColors)]);
	UGameplayStatics::FinishSpawningActor(Bot, Xf);
	return Bot;
}

void AFPGMatchDirector::Register(AFPGAircraftPawn* Pawn, const FLinearColor& Color)
{
	if (!Pawn || !Pawn->GetHealth()) { return; }
	FEntry& E = Entries.AddDefaulted_GetRef();
	E.Pawn = Pawn;
	E.Lives = StartLives;
	E.Color = Color;
	TWeakObjectPtr<AFPGAircraftPawn> Weak = Pawn;
	Pawn->GetHealth()->OnDeath.AddWeakLambda(this, [this, Weak](AActor* Killer)
	{
		if (AFPGAircraftPawn* P = Weak.Get()) { HandleDeath(P, Killer); }
	});
}

FVector AFPGMatchDirector::RandomSafePoint(FRotator& OutRotation)
{
	FVector Center = FVector::ZeroVector;
	double R = 3000.0 * M;
	for (TFPGActorIterator<AFPGMapBlockout> It(GetWorld()); It; ++It)
	{
		if (!It->GetBoundary(Center, R)) { Center = It->GetMapCenter(); R = FMath::Min(It->GetMapHalfExtent().X, It->GetMapHalfExtent().Y); }
		break;
	}
	const float A = FMath::FRandRange(0.f, 2.f * PI);
	const float D = FMath::FRandRange(0.3f, 0.6f) * R;
	const FVector P(Center.X + FMath::Cos(A) * D, Center.Y + FMath::Sin(A) * D, 1200.0 * M);
	OutRotation = FRotator(0.f, (FVector(Center.X, Center.Y, P.Z) - P).Rotation().Yaw, 0.f);
	return P;
}

// ─────────────────────────────────────────────────────────────
// 격추 · 부활 · 종료
// ─────────────────────────────────────────────────────────────

void AFPGMatchDirector::HandleDeath(AFPGAircraftPawn* Victim, AActor* Killer)
{
	if (!Victim || bLabRunning) { return; }
	FEntry* VE = Entries.FindByPredicate([Victim](const FEntry& E) { return E.Pawn.Get() == Victim; });
	if (!VE || VE->DiedAt >= 0.f) { return; }

	UFPGMatchStats* Stats = UFPGMatchStats::Get(this);
	UFPGLoadoutComponent* VL = Victim->GetLoadout();
	AFPGAircraftPawn* KillerPawn = Cast<AFPGAircraftPawn>(VL && VL->LastHitBy.IsValid() ? VL->LastHitBy.Get() : Killer);
	if (KillerPawn == Victim) { KillerPawn = nullptr; }
	const FName Weapon = VL ? VL->LastHitItem : NAME_None;

	VE->Deaths++;
	VE->Lives--;
	VE->DiedAt = GetWorld()->GetTimeSeconds();

	if (KillerPawn)
	{
		if (FEntry* KE = Entries.FindByPredicate([KillerPawn](const FEntry& E) { return E.Pawn.Get() == KillerPawn; })) { KE->Kills++; }
		if (UFPGLoadoutComponent* KL = KillerPawn->GetLoadout())
		{
			KL->AddCredits(FMath::RoundToInt(FPGItems::Economy(this, TEXT("CREDIT_PER_KILL"), 40.f)));

			// 격추 보상 — 상대가 가진 아이템 중 가장 좋은 것 1개 (docs/06 §6.4)
			if (VL && FPGItems::Combat(this, TEXT("KILL_DROP_ITEM"), 1.f) > 0.f)
			{
				const UFPGDataRegistry* Reg = FPGItems::Registry(this);
				FName Best;
				int32 BestGrade = -1;
				for (int32 i = 1; i <= (VL ? VL->LastItemSlot() : 2); ++i)
				{
					const FName Id = VL->GetSlots()[i].ItemId;
					const FFPGItemRow* Row = Reg && !Id.IsNone() ? Reg->FindItem(Id) : nullptr;
					if (Row && static_cast<int32>(Row->Grade) > BestGrade) { BestGrade = static_cast<int32>(Row->Grade); Best = Id; }
				}
				if (!Best.IsNone() && KL->GiveItem(Best, true) != UFPGLoadoutComponent::EGive::Failed && Stats)
				{
					Stats->Record(EFPGMatchEvent::Box, KillerPawn, Victim, Best, 0.f,
						FString::Printf(TEXT("%s 격추 보상 ▸ %s"), *UFPGMatchStats::NameOf(KillerPawn), *FPGItemVisuals::GetDisplayName(Best).ToString()));
				}
			}
		}
	}

	if (Stats)
	{
		const FString WeaponName = Weapon.IsNone() ? FString(TEXT("충돌")) : FPGItemVisuals::GetDisplayName(Weapon).ToString();
		const int32 KillIndex = Stats->GetEvents().Num();
		Stats->Record(EFPGMatchEvent::Kill, KillerPawn, Victim, Weapon, 0.f,
			KillerPawn ? FString::Printf(TEXT("%s ▸ %s  [%s]"), *UFPGMatchStats::NameOf(KillerPawn), *UFPGMatchStats::NameOf(Victim), *WeaponName)
			           : FString::Printf(TEXT("%s 추락"), *UFPGMatchStats::NameOf(Victim)));
		// 도움 크레딧 (docs/06 §6.6 · D-73) — 도움 판정은 경기 기록(TallyKill)이 격추 사건에 붙여 둠
		if (Stats->GetEvents().IsValidIndex(KillIndex))
		{
			const int32 AssistCredit = FMath::RoundToInt(FPGItems::Economy(this, TEXT("CREDIT_PER_ASSIST"), 16.f));
			for (const TWeakObjectPtr<AActor>& A : Stats->GetEvents()[KillIndex].Assisters)
			{
				const AFPGAircraftPawn* AP = Cast<AFPGAircraftPawn>(A.Get());
				if (UFPGLoadoutComponent* AL = AP ? AP->GetLoadout() : nullptr) { AL->AddCredits(AssistCredit); }
			}
		}
	}

	// 격추 연출(블록아웃) — 섬광 후 기체를 숨깁니다. docs/06 §6.5 의 스핀·이젝션은 M2.
	AFPGFx::BlastAircraft(Victim);   // 격추 폭발 (D-67) — 불덩이·검은 연기·불타는 파편
	Victim->SetActorHiddenInGame(true);
	Victim->SetActorEnableCollision(false);

	if (VE->Lives > 0)
	{
		FTimerHandle H;
		TWeakObjectPtr<AFPGAircraftPawn> Weak = Victim;
		GetWorldTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(this, [this, Weak]()
		{
			if (AFPGAircraftPawn* P = Weak.Get()) { Respawn(P); }
		}), FMath::Max(RespawnDelay, 0.1f), false);
	}
	else
	{
		VE->bEliminated = true;
		if (Stats)
		{
			Stats->Record(EFPGMatchEvent::Eliminated, Victim, nullptr, NAME_None, 0.f,
				FString::Printf(TEXT("%s 탈락 (목숨 소진)"), *UFPGMatchStats::NameOf(Victim)));
		}
	}
}

void AFPGMatchDirector::Respawn(AFPGAircraftPawn* Pawn)
{
	FEntry* E = Entries.FindByPredicate([Pawn](const FEntry& X) { return X.Pawn.Get() == Pawn; });
	if (!E || !bRunning) { return; }
	FRotator Rot;
	const FVector Loc = RandomSafePoint(Rot);
	Pawn->RespawnAt(Loc, Rot);
	E->DiedAt = -1.f;
	if (UFPGMatchStats* S = UFPGMatchStats::Get(this))
	{
		S->Record(EFPGMatchEvent::Respawn, Pawn, nullptr, NAME_None, 0.f,
			FString::Printf(TEXT("%s 부활 (남은 목숨 %d)"), *UFPGMatchStats::NameOf(Pawn), E->Lives));
	}
}

float AFPGMatchDirector::GetTimeLeft() const
{
	return bRunning ? FMath::Max(0.f, TimeLimit - (GetWorld()->GetTimeSeconds() - StartTime)) : 0.f;
}

int32 AFPGMatchDirector::GetAliveCount() const
{
	int32 N = 0;
	for (const FEntry& E : Entries) { if (!E.bEliminated && E.Pawn.IsValid() && E.Pawn.Get() != Dummy.Get()) { ++N; } }
	return N;
}

int32 AFPGMatchDirector::GetLivesLeft(const AFPGAircraftPawn* Pawn) const
{
	const FEntry* E = Entries.FindByPredicate([Pawn](const FEntry& X) { return X.Pawn.Get() == Pawn; });
	return E ? E->Lives : 0;
}

void AFPGMatchDirector::EndMatch(const FString& Reason)
{
	if (!bRunning) { return; }
	bRunning = false;
	Banner = FString::Printf(TEXT("경기 종료 — %s"), *Reason);

	// 순위: 생존 > 남은 목숨 > 격추
	TArray<FEntry> Sorted = Entries.FilterByPredicate([this](const FEntry& E) { return E.Pawn.Get() != Dummy.Get(); });
	Sorted.Sort([](const FEntry& A, const FEntry& B)
	{
		if (A.bEliminated != B.bEliminated) { return !A.bEliminated; }
		if (A.Lives != B.Lives) { return A.Lives > B.Lives; }
		return A.Kills > B.Kills;
	});

	FString Extra;
	if (LabLines.Num() > 0)
	{
		Extra += FString::Printf(TEXT("아이템 실험실 — 통과 %d · 실패 %d\n"), LabPass, LabFail);
		for (const FString& L : LabLines) { Extra += TEXT("  ") + L + TEXT("\n"); }
		Extra += TEXT("\n");
	}
	Extra += FString::Printf(TEXT("실전 순위 (%s, %.0f초)\n"), *Reason, GetWorld()->GetTimeSeconds() - StartTime);
	int32 Rank = 1;
	for (const FEntry& E : Sorted)
	{
		const AFPGAircraftPawn* P = E.Pawn.Get();
		const UFPGLoadoutComponent* L = P ? P->GetLoadout() : nullptr;
		FString Items;
		if (L)
		{
			for (int32 i = 1; i <= (L ? L->LastItemSlot() : 2); ++i)
			{
				if (!L->GetSlots()[i].IsEmpty()) { Items += FPGItemVisuals::GetDisplayName(L->GetSlots()[i].ItemId).ToString() + TEXT(" "); }
			}
		}
		Extra += FString::Printf(TEXT("  %d위 %-7s [%s] 격추 %d · 격추당함 %d · 남은 목숨 %d · 크레딧 %d · 보유 [%s]%s\n"),
			Rank++, *UFPGMatchStats::NameOf(P), P ? *P->GetAircraftId().ToString().Replace(TEXT("AIRCRAFT_"), TEXT("")) : TEXT("-"), E.Kills, E.Deaths, FMath::Max(E.Lives, 0), L ? L->GetCredits() : 0, *Items.TrimEnd(),
			E.bEliminated ? TEXT(" (탈락)") : TEXT(""));
	}

	// 효과음 재생 집계 (docs/18) — 에셋을 찾아 재생을 요청한 횟수. 소리가 실제로 났는지는 녹음 WAV(Saved/Audio)로 확인.
	{
		using namespace FPGSounds;
		auto Any = [](std::initializer_list<EFPGSfx> L) { int32 N = 0; for (EFPGSfx S : L) { N += PlayCount(S); } return N; };
		struct FCheck { const TCHAR* Name; int32 N; };
		const FCheck Checks[] =
		{
			{ TEXT("엔진(조종석)"), Any({ EFPGSfx::Engine_Idle_Loop, EFPGSfx::Engine_Cruise_Loop, EFPGSfx::Engine_Afterburner_Loop }) },
			{ TEXT("기관포(조종석)"), Any({ EFPGSfx::Cannon_Burst }) },
			{ TEXT("다른 기체 제트"), Any({ EFPGSfx::Jet_Far_Loop }) },
			{ TEXT("다른 기체 기관포"), Any({ EFPGSfx::Cannon_Burst_World, EFPGSfx::Cannon_Far }) },
			{ TEXT("폭발"), Any({ EFPGSfx::Explosion_Air_Near, EFPGSfx::Explosion_Air_Far }) },
		};
		Extra += TEXT("\n효과음 (재생 요청 횟수)\n");
		for (const FCheck& C : Checks)
		{
			Extra += FString::Printf(TEXT("  %s  %-16s %d\n"), C.N > 0 ? TEXT("PASS") : TEXT("FAIL"), C.Name, C.N);
		}
		FString All;
		for (int32 i = 0; i < Count; ++i)
		{
			const EFPGSfx Sfx = static_cast<EFPGSfx>(i);
			if (PlayCount(Sfx) > 0) { All += FString::Printf(TEXT("%s %d · "), *AssetName(Sfx).Replace(TEXT("S_FPG_"), TEXT("")), PlayCount(Sfx)); }
		}
		Extra += TEXT("  전체: ") + All.LeftChop(3) + TEXT("\n");
	}

	if (UFPGMatchStats* S = UFPGMatchStats::Get(this))
	{
		S->Record(EFPGMatchEvent::Info, nullptr, nullptr, NAME_None, 0.f, Banner);
		S->WriteReport(MapId, Extra);
	}
	UE_LOG(LogFPGDirector, Display, TEXT("%s\n%s"), *Banner, *Extra);

	PublishResult(Reason, Sorted);

	if (bTestMode)
	{
		ViewPlayer();
		Step(1.0f, [this]() { Shot(TEXT("END"), true); });
		Step(2.0f, []() { FPlatformMisc::RequestExit(false, TEXT("FPGMatchTest")); });
	}
}

TArray<FFPGResultRow> AFPGMatchDirector::BuildScoreRows() const
{
	// 순위: 생존 > 남은 목숨 > 격추 (EndMatch 와 같은 규칙)
	TArray<FEntry> Sorted = Entries.FilterByPredicate([this](const FEntry& E) { return E.Pawn.IsValid() && E.Pawn.Get() != Dummy.Get(); });
	Sorted.StableSort([](const FEntry& A, const FEntry& B)
	{
		if (A.bEliminated != B.bEliminated) { return !A.bEliminated; }
		if (A.Lives != B.Lives) { return A.Lives > B.Lives; }
		return A.Kills > B.Kills;
	});
	const UFPGProfileSubsystem* Profiles = UFPGProfileSubsystem::Get(this);
	const FString Callsign = Profiles ? Profiles->GetProfile()->PilotName : FString();
	const UFPGMatchStats* Stats = UFPGMatchStats::Get(this);
	TArray<FFPGResultRow> Out;
	for (const FEntry& E : Sorted)
	{
		const AFPGAircraftPawn* P = E.Pawn.Get();
		FFPGResultRow Row;
		Row.bIsPlayer = P && P == Player.Get();
		Row.Name = (Row.bIsPlayer && !Callsign.IsEmpty()) ? Callsign : UFPGMatchStats::NameOf(P);
		Row.AircraftId = P ? P->GetAircraftId() : NAME_None;
		Row.Kills = E.Kills;
		Row.Deaths = E.Deaths;
		if (Stats)
		{
			const FFPGCombatTally T = Stats->GetTally(P);
			Row.Assists = T.Assists;
			Row.Damage = T.Damage;
			Row.BestMulti = T.BestMulti;
		}
		Row.LivesLeft = FMath::Max(E.Lives, 0);
		Row.Credits = (P && P->GetLoadout()) ? P->GetLoadout()->GetCredits() : 0;
		Row.bEliminated = E.bEliminated;
		Row.Color = E.Color;
		Out.Add(MoveTemp(Row));
	}
	return Out;
}

void AFPGMatchDirector::PublishResult(const FString& Reason, const TArray<FEntry>& Sorted)
{
	FFPGMatchResult R;
	R.Reason = Reason;
	R.DurationSec = GetWorld()->GetTimeSeconds() - StartTime;
	R.MapId = FName(*MapId);
	R.ModeId = TEXT("BattleFFA");

	int32 PlayerKills = 0;
	TArray<FFPGResultRow> Rows = BuildScoreRows();
	for (int32 i = 0; i < Rows.Num(); ++i)
	{
		if (Rows[i].bIsPlayer) { R.PlayerRank = i + 1; PlayerKills = Rows[i].Kills; }
	}
	R.Rows = MoveTemp(Rows);

	// 보상 (docs/07 §7.4~7.5) — 서버가 결과를 보고 지급합니다 (P3). 자동 테스트는 세이브를 건드리지 않습니다.
	if (!bTestMode && R.PlayerRank > 0)
	{
		if (UFPGProfileSubsystem* Prof = UFPGProfileSubsystem::Get(this))
		{
			FFPGRewardInput In;
			In.Rank = R.PlayerRank;
			In.NumPlayers = Sorted.Num();
			In.Kills = PlayerKills;
			In.bCompleted = true;
			// 개발용 촬영(-FPGFlowShot)은 화면만 확인하고 세이브는 건드리지 않습니다.
			R.Rewards = Prof->GrantMatchRewards(In, !FParse::Param(FCommandLine::Get(), TEXT("FPGFlowShot")));
			R.bHasRewards = true;
		}
	}

	if (UFPGMatchFlowSubsystem* Flow = UFPGMatchFlowSubsystem::Get(this)) { Flow->FinishMatch(MoveTemp(R)); }
}

// ─────────────────────────────────────────────────────────────
// 실전
// ─────────────────────────────────────────────────────────────

void AFPGMatchDirector::BeginBattle()
{
	UWorld* World = GetWorld();
	AFPGAircraftPawn* P = Player.Get();
	if (!World || !P) { return; }
	bLabRunning = false;
	if (AFPGAircraftPawn* D = Dummy.Get()) { D->Destroy(); }
	Dummy.Reset();

	P->SetFrozen(false);
	// 테스트 시작 기체 — `-FPGTestAircraft=AIRCRAFT_HIVE` (run_match.ps1 -Aircraft, D-76). 없거나 모르는 ID 면 FALCON.
	FName StartAircraft(TEXT("AIRCRAFT_FALCON"));
	{
		FString Wanted;
		const UFPGDataRegistry* Reg = FPGItems::Registry(this);
		if (bTestMode && FParse::Value(FCommandLine::Get(), TEXT("FPGTestAircraft="), Wanted) && Reg && Reg->FindAircraft(FName(*Wanted)))
		{
			StartAircraft = FName(*Wanted);
		}
	}
	P->ChangeAircraft(StartAircraft);
	P->FPGResetAircraft();
	if (P->GetLoadout())
	{
		P->GetLoadout()->ResetForRespawn();
		// 실험실에서 준 테스트 코인은 실전에 가져가지 않습니다 (1차 실행에서 1,350 이 넘어가 RAPTOR 를 삼).
		P->GetLoadout()->TrySpend(P->GetLoadout()->GetCredits());
	}
	if (bTestMode) { P->SetAutopilot(true); }
	ViewPlayer();

	// 봇 — 시작 지점 주위 1.5 km 고리
	const FVector Start = P->GetActorLocation();
	for (int32 i = 0; i < BotsToSpawn; ++i)
	{
		const float A = 2.f * PI * (i + 1) / (BotsToSpawn + 1);
		const FVector Loc = Start + FVector(FMath::Cos(A), FMath::Sin(A), 0.f) * 1500.f * M + FVector(0, 0, 200.f * M);
		if (AFPGAircraftPawn* Bot = SpawnBot(i, Loc, P->GetActorRotation()))
		{
			Register(Bot, BotColors[i % UE_ARRAY_COUNT(BotColors)]);
			// 봇 소속 부대 — 시안 부대(DT_Squadron)를 돌아가며. 외형만 (D-35, P8)
			if (const UFPGDataRegistry* Reg = FPGItems::Registry(this))
			{
				const TArray<FName> Presets = Reg->GetSquadronPresetIds();
				if (Presets.Num() > 0)
				{
					const FName Pick = Presets[i % Presets.Num()];
					const FFPGSquadronPresetRow* Row = Reg->FindSquadronPreset(Pick);
					Bot->SetInsignia(FPGEmblem::FromPreset(Pick, Reg).ToCode(), -1, Row ? Row->Tag : FString());
				}
				// 봇 도장 — DT_Paint 를 돌아가며 (첫 행 기본 도장 포함). 외형만 (D-38)
				const TArray<FName> Paints = Reg->GetPaintIds();
				if (Paints.Num() > 0) { Bot->SetPaint(Paints[(i + 1) % Paints.Num()]); }
			}
			// 시작 기체 — 기본 등급 2종 번갈아 (마켓·랜덤박스로 올라가게)
			Bot->ChangeAircraft(i % 2 == 0 ? FName(TEXT("AIRCRAFT_DART")) : FName(TEXT("AIRCRAFT_FALCON")));
			// 테스트: 처음 35 초는 파밍·쇼핑만 (아이템을 갖춘 뒤 교전이 일어나게)
			if (bTestMode && Bot->GetBotPilot()) { Bot->GetBotPilot()->SetPeacefulFor(35.f); }
		}
	}
	if (bTestMode && P->GetBotPilot()) { P->GetBotPilot()->SetPeacefulFor(35.f); }

	// 코인 외형 촬영 — 근접(60 m) · 중거리(400 m, 코인 줄) · 획득 장면은 실전 중 조종석 컷에서
	if (bTestMode)
	{
		FVector Coin;
		if (Field.IsValid() && Field->GetNearestCoin(P->GetActorLocation(), Coin))
		{
			Step(1.5f, [this, Coin]() { ViewFrom(Coin + FVector(-3500.f, -4500.f, 1200.f), Coin); });
			Step(1.0f, [this]() { Shot(TEXT("coin_near"), false); });
			Step(0.4f, [this, Coin]() { ViewFrom(Coin + FVector(-25000.f, -30000.f, 9000.f), Coin); });
			Step(1.0f, [this]() { Shot(TEXT("coin_mid"), false); });
			Step(0.4f, [this]() { ViewPlayer(); });
		}
	}

	// 효과음 자동 검증 — 실전 첫 30 초의 마스터 출력을 WAV 로 녹음 (Saved/Audio/FPGMatchAudio.wav)
	if (bTestMode)
	{
		UAudioMixerBlueprintLibrary::StartRecordingOutput(this, 40.f);
		Step(30.f, [this]()
		{
			UAudioMixerBlueprintLibrary::StopRecordingOutput(this, EAudioRecordingExportType::WavFile, TEXT("FPGMatchAudio"), FPaths::ProjectSavedDir() / TEXT("Audio"));
			// 비교용 원본 차임도 저장
			TArray<int16> Ref;
			FPGCoinFeedback::GenerateChime(0, Ref);
			FPGCoinFeedback::WriteWav(FPaths::ProjectSavedDir() / TEXT("Audio") / TEXT("FPG_CoinChime_0.wav"), Ref);
			UE_LOG(LogFPGDirector, Display, TEXT("audio recording saved"));
		});
	}

	Banner = FString::Printf(TEXT("전투 개인전 — 봇 %d · 목숨 %d · %.0f초"), BotsToSpawn, StartLives, TimeLimit);

	// 경기 전 카운트다운 (docs/09 §9.1) — 모두 제자리에서 기다렸다가 같이 출발합니다.
	// 자동 테스트는 기존 시간표를 지키려고 바로 시작합니다.
	UFPGMatchFlowSubsystem* Flow = UFPGMatchFlowSubsystem::Get(this);
	if (!bTestMode && Flow && CountdownSec > 0.f)
	{
		for (const FEntry& E : Entries) { if (AFPGAircraftPawn* Q = E.Pawn.Get()) { Q->SetPreMatchHold(true); } }
		Flow->BeginCountdown(CountdownSec,
			FText::Format(NSLOCTEXT("FPGMatch", "CountdownSub", "전투 · 개인전 — 상대 {0}기 · 목숨 {1}"), FText::AsNumber(BotsToSpawn), FText::AsNumber(StartLives)),
			[WeakThis = TWeakObjectPtr<AFPGMatchDirector>(this)]() { if (WeakThis.IsValid()) { WeakThis->Go(); } });
		return;
	}
	if (Flow) { Flow->MarkPlaying(); }
	Go();
}

void AFPGMatchDirector::Go()
{
	for (const FEntry& E : Entries) { if (AFPGAircraftPawn* Q = E.Pawn.Get()) { Q->SetPreMatchHold(false); } }
	StartTime = GetWorld()->GetTimeSeconds();
	NextPilotShot = StartTime + 6.f;
	bRunning = true;
	if (UFPGMatchStats* S = UFPGMatchStats::Get(this)) { S->Record(EFPGMatchEvent::Info, nullptr, nullptr, NAME_None, 0.f, Banner); }
}

void AFPGMatchDirector::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!bRunning || !GetWorld()) { return; }
	const float Now = GetWorld()->GetTimeSeconds();

	// 종료 조건 — 시간 · 생존자 1 이하
	int32 Alive = 0;
	for (const FEntry& E : Entries) { if (!E.bEliminated && E.Pawn.IsValid()) { ++Alive; } }
	if (Now - StartTime >= TimeLimit) { EndMatch(TEXT("시간 종료")); return; }
	if (Entries.Num() > 1 && Alive <= 1) { EndMatch(TEXT("최후 1인")); return; }

	if (!bTestMode) { return; }

	// 장면 촬영 — 새 사건(첫 랜덤박스·첫 구매·아이템별 첫 사용·격추)마다 한 장
	if (UFPGMatchStats* S = UFPGMatchStats::Get(this))
	{
		const TArray<FFPGMatchEventRecord>& Ev = S->GetEvents();
		for (; SeenEvents < Ev.Num(); ++SeenEvents)
		{
			const FFPGMatchEventRecord& E = Ev[SeenEvents];
			FString Key;
			switch (E.Kind)
			{
			case EFPGMatchEvent::Coin:
				// 내 코인 획득 — 첫 번째는 조종석(HUD +10·아이콘), 두 번째는 옆에서 본 빨려 드는 액션
				if (E.Subject.Get() == Player.Get())
				{
					if (!ShotKeys.Contains(TEXT("coin_hud")))
					{
						ShotKeys.Add(TEXT("coin_hud"));
						LastActionShot = Now;
						FTimerHandle H;
						GetWorldTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(this, [this]() { Shot(TEXT("coin_hud"), true); }), 0.1f, false);
						continue;
					}
					Key = TEXT("coin_action");
				}
				break;
			case EFPGMatchEvent::Box:      Key = TEXT("box"); break;
			case EFPGMatchEvent::Purchase: Key = TEXT("buy"); break;
			case EFPGMatchEvent::Repair:   Key = TEXT("repair"); break;
			case EFPGMatchEvent::AircraftSwap: Key = FString::Printf(TEXT("aircraft%d"), ShotKeys.Num()); break;
			case EFPGMatchEvent::Kill:     Key = FString::Printf(TEXT("kill%d"), ShotKeys.Num()); break;
			case EFPGMatchEvent::ItemUse:  Key = TEXT("use_") + E.ItemId.ToString(); break;
			default: break;
			}
			if (Key.IsEmpty() || ShotKeys.Contains(Key) || Now - LastActionShot < 2.5f || !E.Subject.IsValid()) { continue; }
			ShotKeys.Add(Key);
			const FString Name = Key.Replace(TEXT("ITEM_"), TEXT(""));
			ActionShot(E.Subject.Get(), Name);
			break;
		}
	}

	// 조종석 화면 (HUD 포함) — 15 초마다
	if (Now >= NextPilotShot && Now - LastActionShot > 1.5f)
	{
		NextPilotShot = Now + 15.f;
		Shot(FString::Printf(TEXT("pilot_%03d"), FMath::RoundToInt(Now - StartTime)), true);
	}
}

// ─────────────────────────────────────────────────────────────
// 촬영 · 단계 실행
// ─────────────────────────────────────────────────────────────

void AFPGMatchDirector::Step(float Delay, TFunction<void()> Fn)
{
	Steps.Add({ Delay, MoveTemp(Fn) });
	if (!GetWorldTimerManager().IsTimerActive(StepTimer))
	{
		GetWorldTimerManager().SetTimer(StepTimer, this, &AFPGMatchDirector::RunNextStep, FMath::Max(Steps[0].Delay, 0.01f), false);
	}
}

void AFPGMatchDirector::RunNextStep()
{
	if (Steps.Num() == 0) { return; }
	FStep S = MoveTemp(Steps[0]);
	Steps.RemoveAt(0);
	if (S.Fn) { S.Fn(); }
	if (Steps.Num() > 0)
	{
		GetWorldTimerManager().SetTimer(StepTimer, this, &AFPGMatchDirector::RunNextStep, FMath::Max(Steps[0].Delay, 0.01f), false);
	}
}

void AFPGMatchDirector::Shot(const FString& Name, bool bUI)
{
	const FString Path = FPaths::Combine(FPaths::ScreenShotDir(), FString::Printf(TEXT("FPG_MATCH_%02d_%s.png"), ShotIndex++, *Name));
	FScreenshotRequest::RequestScreenshot(Path, bUI, /*bAddFilenameSuffix=*/false);
	UE_LOG(LogFPGDirector, Display, TEXT("FPGMatchTest shot: %s"), *Path);
}

void AFPGMatchDirector::ViewFrom(const FVector& Location, const FVector& LookAt)
{
	APlayerController* PC = Player.IsValid() ? Cast<APlayerController>(Player->GetController()) : nullptr;
	if (!PC) { return; }
	if (!Camera.IsValid())
	{
		Camera = GetWorld()->SpawnActor<ACameraActor>(Location, FRotator::ZeroRotator);
		if (Camera.IsValid())
		{
			UCameraComponent* CC = Camera->GetCameraComponent();
			CC->SetFieldOfView(70.f);
			CC->bConstrainAspectRatio = false;
			// 카메라를 순간이동시키면 모션 블러로 장면이 뭉개집니다 (1차 실전 촬영).
			CC->PostProcessSettings.bOverride_MotionBlurAmount = true;
			CC->PostProcessSettings.MotionBlurAmount = 0.f;
			CC->PostProcessBlendWeight = 1.f;
		}
	}
	if (ACameraActor* Cam = Camera.Get())
	{
		Cam->SetActorLocationAndRotation(Location, (LookAt - Location).Rotation());
		PC->SetViewTarget(Cam);
	}
}

void AFPGMatchDirector::ViewPlayer()
{
	APlayerController* PC = Player.IsValid() ? Cast<APlayerController>(Player->GetController()) : nullptr;
	if (PC) { PC->SetViewTarget(Player.Get()); }
}

void AFPGMatchDirector::ActionShot(AActor* Subject, const FString& Name)
{
	if (!Subject) { return; }
	LastActionShot = GetWorld()->GetTimeSeconds();
	// 주체 뒤 위에서 — 기체와 앞쪽 상황이 함께 보이게
	const FVector Fwd = Subject->GetActorForwardVector();
	const FVector Eye = Subject->GetActorLocation() - Fwd * 4000.f + FVector(0, 0, 1200.f) + Subject->GetActorRightVector() * 1000.f;
	ViewFrom(Eye, Subject->GetActorLocation() + Fwd * 3000.f);
	TWeakObjectPtr<AActor> Weak = Subject;
	FTimerHandle H1, H2;
	GetWorldTimerManager().SetTimer(H1, FTimerDelegate::CreateWeakLambda(this, [this, Weak, Name]()
	{
		// 따라가며 한 번 더 맞춘 뒤 촬영
		if (AActor* S = Weak.Get())
		{
			const FVector F = S->GetActorForwardVector();
			ViewFrom(S->GetActorLocation() - F * 4000.f + FVector(0, 0, 1200.f) + S->GetActorRightVector() * 1000.f, S->GetActorLocation() + F * 3000.f);
		}
		// 다른 기체를 따라가는 컷이라 내 HUD 는 빼고 찍습니다.
		Shot(Name, false);
	}), 0.12f, false);
	GetWorldTimerManager().SetTimer(H2, FTimerDelegate::CreateWeakLambda(this, [this]() { ViewPlayer(); }), 0.6f, false);
}

// ─────────────────────────────────────────────────────────────
// 무기·록온 HUD 촬영 (-FPGHudShot, D-54) — 영상 대신 장면별 스크린샷
// ─────────────────────────────────────────────────────────────

void AFPGMatchDirector::BeginHudShot()
{
	UWorld* World = GetWorld();
	AFPGAircraftPawn* P = Player.Get();
	if (!World || !P) { return; }
	bLabRunning = true;
	Banner = TEXT("HUD 촬영");

	Dummy = SpawnBot(-1, LabOrigin + FVector(700.f * M, 0, 0), FRotator::ZeroRotator);
	if (AFPGAircraftPawn* D = Dummy.Get())
	{
		D->GetBotPilot()->SetEnabled(false);
		Register(D, FLinearColor(0.85f, 0.85f, 0.9f));
	}
	LabPose(P, LabOrigin, FRotator::ZeroRotator);

	auto Reset = [this](const FVector& DummyAt, const FRotator& DummyRot)
	{
		AFPGAircraftPawn* Me = Player.Get();
		AFPGAircraftPawn* Tgt = Dummy.Get();
		if (!Me || !Tgt) { return; }
		GetWorldTimerManager().ClearTimer(GunTimer);
		for (AFPGAircraftPawn* X : { Me, Tgt })
		{
			X->GetLoadout()->ResetForRespawn();
			X->GetLoadout()->ClearAircraftOffer();
			X->GetHealth()->Heal(1000.f);
		}
		Me->SetDevForceAim(false);
		LabPose(Me, LabOrigin, FRotator::ZeroRotator);
		LabPose(Tgt, DummyAt, DummyRot);
		ViewPlayer();
	};
	auto Fire = [](AFPGAircraftPawn* X) { if (X) { X->GetLoadout()->UseSlot(X->GetLoadout()->GetSelected()); } };

	// 스폰 무적(3 s)이 끝날 때까지
	// 표적은 조준점에서 조금 비켜 — 록온 표시가 조준점에 묻히지 않게
	const FVector Ahead = FVector(450.f * M, 30.f * M, 14.f * M);
	Step(4.0f, [this, Reset, Ahead]() { Reset(LabOrigin + Ahead, FRotator::ZeroRotator); });

	// 1~3. 유도 미사일 — 추적 → 록온 → 발사 후 명중까지
	Step(0.5f, [this]() { LabGive(Player.Get(), TEXT("ITEM_GUIDED_MISSILE")); });
	Step(0.4f, [this]() { Shot(TEXT("HUD_01_TRACKING"), true); });
	Step(0.75f, [this]() { Shot(TEXT("HUD_02_LOCKED"), true); });
	Step(0.3f, [this, Fire]() { Fire(Player.Get()); });
	Step(0.2f, [this]() { Shot(TEXT("HUD_03_MISSILE"), true); });
	// 같은 순간을 옆에서 — 연기 꼬리 (미사일 위치 기준)
	Step(0.05f, [this]()
	{
		// 미사일 뒤 위에서 앞을 봄 — 연기 꼬리와 표적이 함께
		FVector At = LabOrigin + FVector(200.f * M, 0, 0);
		FVector Fwd = FVector::ForwardVector;
		for (TFPGActorIterator<AFPGProjectile> It(GetWorld()); It; ++It) { At = It->GetActorLocation(); Fwd = It->GetActorForwardVector(); break; }
		ViewFrom(At - Fwd * 70.f * M + FVector(0, 14.f * M, 12.f * M), At + Fwd * 120.f * M);
	});
	Step(0.1f, [this]() { Shot(TEXT("HUD_04_MISSILE_SIDE"), false); });
	Step(0.3f, [this]() { ViewPlayer(); });

	// 5. 기총 — 예광탄 · 명중 표시
	Step(1.2f, [this, Reset]()
	{
		Reset(LabOrigin + FVector(500.f * M, 3.f * M, 1.5f * M), FRotator::ZeroRotator);
		TWeakObjectPtr<AFPGAircraftPawn> W = Player.Get();
		GetWorldTimerManager().SetTimer(GunTimer, FTimerDelegate::CreateWeakLambda(this, [W]()
		{
			if (W.IsValid()) { W->GetLoadout()->UseSlot(UFPGLoadoutComponent::GunSlot); }
		}), 0.05f, true);
	});
	Step(0.6f, [this]() { Shot(TEXT("HUD_05_GUN"), true); });

	// 6. 조준경 — 우클릭 (줌 · 탄퍼짐 −40%)
	Step(0.3f, [this]() { GetWorldTimerManager().ClearTimer(GunTimer); if (Player.IsValid()) { Player->SetDevForceAim(true); } });
	Step(0.7f, [this]() { Shot(TEXT("HUD_06_SCOPE"), true); });

	// 6B~6E. 줌 조준 록온 (D-78) — 보통 록온 거리(1.5 km) 밖 1.8 km 표적을 줌으로 지정 → 줌 풀어도 유지 → 발사
	Step(0.3f, [this, Reset]()
	{
		Reset(LabOrigin + FVector(1800.f * M, 40.f * M, 25.f * M), FRotator::ZeroRotator);
		LabGive(Player.Get(), TEXT("ITEM_GUIDED_MISSILE"));
		if (Player.IsValid()) { Player->SetDevForceAim(true); }
	});
	Step(0.3f, [this]() { Shot(TEXT("HUD_06B_ZOOM_TRACKING"), true); });
	Step(0.5f, [this]() { Shot(TEXT("HUD_06C_ZOOM_LOCKED"), true); });
	Step(0.1f, [this]() { if (Player.IsValid()) { Player->SetDevForceAim(false); } });
	Step(0.6f, [this]() { Shot(TEXT("HUD_06D_DESIGNATED"), true); });
	Step(0.1f, [this, Fire]() { Fire(Player.Get()); });
	Step(0.4f, [this]() { Shot(TEXT("HUD_06E_ZOOM_MISSILE"), true); });

	// 6F. 화면 밖 적 화살표 (D-79) — 오른쪽 뒤 0.9 km 표적
	Step(1.2f, [this, Reset]() { Reset(LabOrigin + FVector(-300.f * M, 850.f * M, 60.f * M), FRotator::ZeroRotator); });
	Step(0.4f, [this]() { Shot(TEXT("HUD_06F_OFFSCREEN_ARROW"), true); });

	// 7~8. 내가 록온 당함 → 미사일 접근 (왼쪽 뒤 7~8시)
	Step(0.3f, [this, Reset]()
	{
		const FVector At = LabOrigin + FVector(-380.f * M, -320.f * M, 40.f * M);
		Reset(At, (LabOrigin - At).Rotation());
		LabGive(Dummy.Get(), TEXT("ITEM_GUIDED_MISSILE"));
	});
	Step(0.45f, [this]() { Shot(TEXT("HUD_07_LOCKED_ON_ME"), true); });
	Step(0.7f, [this, Fire]() { Fire(Dummy.Get()); });
	Step(0.45f, [this]() { Shot(TEXT("HUD_08_INCOMING"), true); });
	// 긴급 경보 (D-75) — 세 번째 "Warning" 직후: 가장자리 빨간 필터가 가장 진하고 칸 3개가 켜짐
	Step(0.5f, [this]() { Shot(TEXT("HUD_08B_THREAT_WARNING"), true); });

	// 9. 아이템 발현 — 레일건 (등급 색 문구 · 칸 튀어오름 · 빔)
	Step(1.6f, [this, Reset]()
	{
		Reset(LabOrigin + FVector(1500.f * M, 0, 0), FRotator(0, 180.f, 0));
		LabGive(Player.Get(), TEXT("ITEM_RAILGUN"));
	});
	Step(0.4f, [this, Fire]() { Fire(Player.Get()); });
	Step(0.5f, [this]() { Shot(TEXT("HUD_09_RAILGUN"), true); });

	// 10. 차폐 필드
	Step(1.0f, [this, Reset, Ahead]()
	{
		Reset(LabOrigin + Ahead, FRotator::ZeroRotator);
		LabGive(Player.Get(), TEXT("ITEM_SHIELD_FIELD"));
	});
	Step(0.3f, [this, Fire]() { Fire(Player.Get()); });
	Step(0.35f, [this]() { Shot(TEXT("HUD_10_SHIELD"), true); });
	Step(0.05f, [this]() { ViewFrom(LabOrigin + FVector(-45.f * M, 75.f * M, 18.f * M), LabOrigin); });
	Step(0.1f, [this]() { Shot(TEXT("HUD_10B_SHIELD_SIDE"), false); });
	Step(0.2f, [this]() { ViewPlayer(); });

	// 11. 플레어 — 옆에서
	Step(1.0f, [this, Reset]()
	{
		Reset(LabOrigin + FVector(700.f * M, 0, 0), FRotator::ZeroRotator);
		LabGive(Player.Get(), TEXT("ITEM_FLARE"));
	});
	Step(0.3f, [this, Fire]() { Fire(Player.Get()); });
	Step(0.25f, [this]() { ViewFrom(LabOrigin + FVector(-60.f * M, 140.f * M, 30.f * M), LabOrigin + FVector(-20.f * M, 0, -10.f * M)); });
	Step(0.12f, [this]() { Shot(TEXT("HUD_11_FLARE_SIDE"), false); });

	Step(1.5f, []() { FPlatformMisc::RequestExit(false, TEXT("FPGHudShot")); });
}

// ─────────────────────────────────────────────────────────────
// 시점 모드 촬영 (-FPGViewShot, D-57) — 추적 ↔ 조종석, 롤, 조준경, 격추 → 추적 복귀, 부활 → 조종석 복귀
// ─────────────────────────────────────────────────────────────

void AFPGMatchDirector::BeginViewShot()
{
	if (!Player.IsValid()) { return; }
	bLabRunning = true;
	Banner = TEXT("시점 촬영");

	// 도시가 보이는 고도(약 900 m)에서 맵 중심을 향해
	const FVector At = LabOrigin + FVector(-2200.f * M, 0, -2600.f * M);
	Dummy = SpawnBot(-1, At + FVector(450.f * M, 30.f * M, 14.f * M), FRotator::ZeroRotator);
	if (AFPGAircraftPawn* D = Dummy.Get())
	{
		D->GetBotPilot()->SetEnabled(false);
		D->SetFrozen(true);
		Register(D, FLinearColor(0.85f, 0.85f, 0.9f));
	}

	auto Pose = [this, At](bool bCockpit, const FRotator& Rot)
	{
		if (AFPGAircraftPawn* P = Player.Get()) { P->SetCockpitView(bCockpit); LabPose(P, At, Rot); ViewPlayer(); }
	};
	// 눈으로 본 것과 실제 상태를 함께 남깁니다
	auto Snap = [this](const TCHAR* Name)
	{
		const AFPGAircraftPawn* P = Player.Get();
		const APlayerController* PC = P ? Cast<APlayerController>(P->GetController()) : nullptr;
		UE_LOG(LogFPGDirector, Display, TEXT("FPGViewShot %s: 조종석카메라=%d FOV=%.1f HP=%.0f"), Name,
			P && P->IsCockpitCameraActive() ? 1 : 0, PC && PC->PlayerCameraManager ? PC->PlayerCameraManager->GetFOVAngle() : 0.f, HpOf(P));
		Shot(Name, true);
	};

	Step(4.0f, [Pose]() { Pose(false, FRotator::ZeroRotator); });   // 스폰 무적(3 s)이 끝난 뒤
	Step(2.0f, [Snap]() { Snap(TEXT("VIEW_01_CHASE_LEVEL")); });
	Step(0.3f, [Pose]() { Pose(true, FRotator::ZeroRotator); });
	Step(1.0f, [Snap]() { Snap(TEXT("VIEW_02_COCKPIT_LEVEL")); });
	Step(0.3f, [Pose]() { Pose(true, FRotator(0.f, 0.f, 40.f)); });
	Step(1.0f, [Snap]() { Snap(TEXT("VIEW_03_COCKPIT_ROLL")); });
	Step(0.3f, [this, Pose]() { Pose(true, FRotator::ZeroRotator); if (Player.IsValid()) { Player->SetDevForceAim(true); } });
	Step(1.0f, [Snap]() { Snap(TEXT("VIEW_04_COCKPIT_SCOPE")); });
	Step(0.3f, [this]() { if (Player.IsValid()) { Player->SetDevForceAim(false); } });
	Step(1.0f, [Snap]() { Snap(TEXT("VIEW_05_COCKPIT_SCOPE_OFF")); });
	// 격추 — 실전과 같은 경로(HandleDeath: 섬광·기체 숨김)를 타도록 실험실 표시를 잠깐 끕니다
	Step(0.3f, [this]()
	{
		bLabRunning = false;
		if (Player.IsValid()) { Player->GetHealth()->ApplyDamage(1000.f, Dummy.Get()); }
		bLabRunning = true;
	});
	Step(0.25f, [Snap]() { Snap(TEXT("VIEW_06_DEATH")); });
	Step(1.0f, [Snap]() { Snap(TEXT("VIEW_06B_DEATH_CHASE")); });   // 섬광이 걷힌 뒤 — 추적 시점으로 돌아간 것이 보이게
	Step(0.5f, [this, At]() { if (Player.IsValid()) { Player->RespawnAt(At, FRotator::ZeroRotator); } });
	Step(1.0f, [Snap]() { Snap(TEXT("VIEW_07_RESPAWN")); });

	Step(1.5f, []() { FPlatformMisc::RequestExit(false, TEXT("FPGViewShot")); });
}

// ─────────────────────────────────────────────────────────────
// 아이템 사용·폭발 효과 촬영 (-FPGFxShot, D-67) — 효과만 옆에서, HUD 없이
// ─────────────────────────────────────────────────────────────

void AFPGMatchDirector::BeginFxShot()
{
	UWorld* World = GetWorld();
	AFPGAircraftPawn* P = Player.Get();
	if (!World || !P) { return; }
	bLabRunning = true;
	Banner = TEXT("효과 촬영");

	Dummy = SpawnBot(-1, LabOrigin + FVector(700.f * M, 0, 0), FRotator::ZeroRotator);
	if (AFPGAircraftPawn* D = Dummy.Get())
	{
		D->GetBotPilot()->SetEnabled(false);
		Register(D, FLinearColor(0.85f, 0.85f, 0.9f));
	}
	LabPose(P, LabOrigin, FRotator::ZeroRotator);

	auto Reset = [this](const FVector& DummyAt, const FRotator& DummyRot)
	{
		AFPGAircraftPawn* Me = Player.Get();
		AFPGAircraftPawn* Tgt = Dummy.Get();
		if (!Me || !Tgt) { return; }
		GetWorldTimerManager().ClearTimer(GunTimer);
		for (AFPGAircraftPawn* X : { Me, Tgt })
		{
			X->GetLoadout()->ResetForRespawn();
			X->GetLoadout()->ClearAircraftOffer();
			X->GetHealth()->Heal(1000.f);
		}
		LabPose(Me, LabOrigin, FRotator::ZeroRotator);
		LabPose(Tgt, DummyAt, DummyRot);
	};
	auto Fire = [](AFPGAircraftPawn* X) { if (X) { X->GetLoadout()->UseSlot(X->GetLoadout()->GetSelected()); } };
	const FVector Ahead = FVector(450.f * M, 30.f * M, 14.f * M);
	Step(4.0f, [this, Reset, Ahead]() { Reset(LabOrigin + Ahead, FRotator::ZeroRotator); });

	// 1~2. 유도 미사일 발사 — 옆 뒤에서 (발사 연기 · 분사 · 연기 꼬리)
	Step(0.5f, [this]() { LabGive(Player.Get(), TEXT("ITEM_GUIDED_MISSILE")); });
	Step(1.0f, [this]() { ViewFrom(LabOrigin + FVector(-55.f * M, 50.f * M, 18.f * M), LabOrigin + FVector(130.f * M, 0, 0)); });
	Step(0.1f, [this, Fire]() { Fire(Player.Get()); });
	Step(0.15f, [this]() { Shot(TEXT("FX_01_LAUNCH"), false); });
	Step(0.25f, [this]() { Shot(TEXT("FX_01B_LAUNCH_0.4s"), false); });
	// 비행 경로 옆에서 — 지나온 연기 꼬리 전체
	Step(0.02f, [this]() { ViewFrom(LabOrigin + FVector(-40.f * M, 70.f * M, 30.f * M), LabOrigin + FVector(220.f * M, 0, 5.f * M)); });
	Step(0.2f, [this]() { Shot(TEXT("FX_02_TRAIL"), false); });

	// 3~5. 탄두 폭발 — 표적 바로 앞에서 쏘아 곧바로 터지게 (피해 1)
	Step(1.6f, [this, Reset]()
	{
		const FVector At = LabOrigin + FVector(600.f * M, 0, 0);
		Reset(At, FRotator::ZeroRotator);
		ViewFrom(At + FVector(-40.f * M, 110.f * M, 20.f * M), At);
	});
	Step(0.4f, [this]()
	{
		AFPGAircraftPawn* Tgt = Dummy.Get();
		if (!Tgt) { return; }
		const FVector From = Tgt->GetActorLocation() - FVector(40.f * M, 0, 0);
		if (AFPGProjectile* Pr = GetWorld()->SpawnActor<AFPGProjectile>(From, FRotator::ZeroRotator))
		{
			Pr->Launch(Player.Get(), Tgt, TEXT("ITEM_GUIDED_MISSILE"), 1.f, 630.f * M, 2000.f * M, 0.f, 14.f * M, true);
		}
	});
	Step(0.1f, [this]() { Shot(TEXT("FX_03_HIT_0.1s"), false); });
	Step(0.3f, [this]() { Shot(TEXT("FX_04_HIT_0.4s"), false); });
	Step(0.9f, [this]() { Shot(TEXT("FX_05_HIT_1.3s"), false); });

	// 6. 기총 명중 — 표적 옆에서
	Step(1.0f, [this, Reset]()
	{
		const FVector At = LabOrigin + FVector(320.f * M, 2.f * M, 1.f * M);
		Reset(At, FRotator::ZeroRotator);
		ViewFrom(At + FVector(-25.f * M, 40.f * M, 8.f * M), At);
		TWeakObjectPtr<AFPGAircraftPawn> W = Player.Get();
		GetWorldTimerManager().SetTimer(GunTimer, FTimerDelegate::CreateWeakLambda(this, [W]()
		{
			if (W.IsValid()) { W->GetLoadout()->UseSlot(UFPGLoadoutComponent::GunSlot); }
		}), 0.05f, true);
	});
	Step(0.5f, [this]() { Shot(TEXT("FX_06_GUN_HITS"), false); });
	Step(0.1f, [this]() { GetWorldTimerManager().ClearTimer(GunTimer); });

	// 7~8. 플레어 — 옆에서
	Step(0.8f, [this, Reset]()
	{
		Reset(LabOrigin + FVector(700.f * M, 0, 0), FRotator::ZeroRotator);
		LabGive(Player.Get(), TEXT("ITEM_FLARE"));
		ViewFrom(LabOrigin + FVector(-50.f * M, 110.f * M, 20.f * M), LabOrigin + FVector(-30.f * M, 0, -10.f * M));
	});
	Step(0.3f, [this, Fire]() { Fire(Player.Get()); });
	Step(0.3f, [this]() { Shot(TEXT("FX_07_FLARE"), false); });
	Step(0.8f, [this]() { Shot(TEXT("FX_08_FLARE_1.1s"), false); });

	// 9~12. 기체 격추 폭발 — 옆에서 시간 순서대로
	Step(1.0f, [this, Reset]()
	{
		const FVector At = LabOrigin + FVector(600.f * M, 0, 0);
		Reset(At, FRotator::ZeroRotator);
		ViewFrom(At + FVector(-50.f * M, 150.f * M, 25.f * M), At);
	});
	// 실험실 중에는 HandleDeath 가 연출을 건너뛰므로 격추 연출을 직접 부릅니다 (게임과 같은 함수)
	Step(0.5f, [this]() { if (AFPGAircraftPawn* D = Dummy.Get()) { AFPGFx::BlastAircraft(D); D->SetActorHiddenInGame(true); } });
	Step(0.1f, [this]() { Shot(TEXT("FX_09_KILL_0.1s"), false); });
	Step(0.4f, [this]() { Shot(TEXT("FX_10_KILL_0.5s"), false); });
	Step(1.0f, [this]() { Shot(TEXT("FX_11_KILL_1.5s"), false); });
	Step(1.5f, [this]() { Shot(TEXT("FX_12_KILL_3.0s"), false); });

	Step(1.0f, []() { FPlatformMisc::RequestExit(false, TEXT("FPGFxShot")); });
}

// ─────────────────────────────────────────────────────────────
// 아이템 실험실 — 16종 효과를 수치로 판정
// ─────────────────────────────────────────────────────────────

void AFPGMatchDirector::LabPose(AFPGAircraftPawn* Pawn, const FVector& Location, const FRotator& Rotation)
{
	if (!Pawn) { return; }
	Pawn->SetFrozen(true);
	Pawn->TeleportAircraft(Location, Rotation);
}

void AFPGMatchDirector::LabGive(AFPGAircraftPawn* Pawn, FName ItemId)
{
	if (UFPGLoadoutComponent* L = Pawn ? Pawn->GetLoadout() : nullptr)
	{
		L->GiveItem(ItemId, false);
		for (int32 i = 1; i <= L->LastItemSlot(); ++i) { if (L->GetSlots()[i].ItemId == ItemId) { L->SelectSlot(i); } }
	}
}

void AFPGMatchDirector::LabResult(const FString& Name, bool bPass, const FString& Detail)
{
	const FString Line = FString::Printf(TEXT("%s  %-16s %s"), bPass ? TEXT("PASS") : TEXT("FAIL"), *Name, *Detail);
	LabLines.Add(Line);
	(bPass ? LabPass : LabFail)++;
	UE_LOG(LogFPGDirector, Display, TEXT("LAB %s"), *Line);
	if (UFPGMatchStats* S = UFPGMatchStats::Get(this)) { S->Record(EFPGMatchEvent::Info, nullptr, nullptr, NAME_None, 0.f, TEXT("실험실 ") + Line); }
}

void AFPGMatchDirector::LabCase(const FString& Name, FName ItemId, TFunction<void()> Setup, float Wait, TFunction<FString()> Check, float ShotAt)
{
	Step(0.6f, [this, Name, Setup]()
	{
		AFPGAircraftPawn* P = Player.Get();
		AFPGAircraftPawn* D = Dummy.Get();
		if (!P || !D) { return; }
		Banner = FString::Printf(TEXT("아이템 실험실 — %s"), *Name);
		for (AFPGAircraftPawn* X : { P, D })
		{
			X->ChangeAircraft(TEXT("AIRCRAFT_FALCON"));
			X->GetLoadout()->ResetForRespawn();
			X->GetLoadout()->ClearAircraftOffer();
			X->GetHealth()->Heal(1000.f);
		}
		// 기본 배치: 플레이어 → +X, 표적은 600 m 앞에서 플레이어를 봄
		LabPose(P, LabOrigin, FRotator::ZeroRotator);
		LabPose(D, LabOrigin + FVector(600.f * M, 0, 0), FRotator(0, 180.f, 0));
		LabValue = 0.f;
		LabVector = FVector::ZeroVector;
		Setup();
		// 옆에서 둘 다 보이게
		const FVector Mid = (P->GetActorLocation() + D->GetActorLocation()) * 0.5f;
		const float Span = FMath::Max(FVector::Dist(P->GetActorLocation(), D->GetActorLocation()), 30000.f);
		ViewFrom(Mid + FVector(-0.1f * Span, -0.55f * Span, 0.14f * Span), Mid);
	});
	Step(ShotAt, [this, Name]() { Shot(FString::Printf(TEXT("LAB_%s"), *Name), true); });
	Step(FMath::Max(Wait - ShotAt, 0.05f), [this, Name, Check]()
	{
		const FString Detail = Check();
		LabResult(Name, Detail.StartsWith(TEXT("OK")), Detail);
	});
}

void AFPGMatchDirector::BeginLab()
{
	UWorld* World = GetWorld();
	AFPGAircraftPawn* P = Player.Get();
	if (!World || !P) { return; }
	bLabRunning = true;
	Banner = TEXT("아이템 실험실 준비 중");

	Dummy = SpawnBot(-1, LabOrigin + FVector(600.f * M, 0, 0), FRotator(0, 180.f, 0));
	if (AFPGAircraftPawn* D = Dummy.Get())
	{
		D->GetBotPilot()->SetEnabled(false);   // 표적은 움직이지 않습니다
		Register(D, FLinearColor(0.85f, 0.85f, 0.9f));
	}
	LabPose(P, LabOrigin, FRotator::ZeroRotator);

	auto PP = [this]() { return Player.Get(); };
	auto DD = [this]() { return Dummy.Get(); };
	auto Dmg = [this, DD]() { return FMath::RoundToInt(100.f - HpOf(DD())); };
	auto PDmg = [this, PP]() { return FMath::RoundToInt(100.f - HpOf(PP())); };

	// 스폰 무적(3 s)이 끝날 때까지 기다립니다.
	Step(4.0f, [this]() { Banner = TEXT("아이템 실험실 시작"); });

	// 1. 기총 — 1.2 초 연사
	LabCase(TEXT("01_VULCAN"), TEXT("ITEM_VULCAN"), [this, PP]()
	{
		TWeakObjectPtr<AFPGAircraftPawn> W = PP();
		GetWorldTimerManager().SetTimer(GunTimer, FTimerDelegate::CreateWeakLambda(this, [W]()
		{
			if (W.IsValid()) { W->GetLoadout()->UseSlot(UFPGLoadoutComponent::GunSlot); }
		}), 0.05f, true);
		FTimerHandle Stop;
		GetWorldTimerManager().SetTimer(Stop, FTimerDelegate::CreateWeakLambda(this, [this]() { GetWorldTimerManager().ClearTimer(GunTimer); }), 1.2f, false);
	}, 2.0f, [Dmg]() { const int32 D = Dmg(); return FString::Printf(TEXT("%s 1.2초 연사 피해 %d (발당 8)"), D > 0 ? TEXT("OK") : TEXT("NG"), D); }, 0.6f);

	// 2. 유도 미사일 — 락온 후 발사, 피해 30
	LabCase(TEXT("02_MISSILE"), TEXT("ITEM_GUIDED_MISSILE"), [this, PP]()
	{
		LabGive(PP(), TEXT("ITEM_GUIDED_MISSILE"));
		FTimerHandle H;
		TWeakObjectPtr<AFPGAircraftPawn> W = PP();
		// 록온 완료(LOCK_ACQUIRE_SEC 0.8 초, D-54)를 기다린 뒤 발사
		GetWorldTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(this, [W]() { if (W.IsValid()) { W->GetLoadout()->UseSlot(W->GetLoadout()->GetSelected()); } }), 1.2f, false);
	}, 3.4f, [Dmg]() { const int32 D = Dmg(); return FString::Printf(TEXT("%s 피해 %d (기대 30)"), D == 30 ? TEXT("OK") : TEXT("NG"), D); }, 1.6f);

	// 3. 로켓 포드 — 450 m, 8연발
	LabCase(TEXT("03_ROCKET_POD"), TEXT("ITEM_ROCKET_POD"), [this, PP, DD]()
	{
		LabPose(DD(), LabOrigin + FVector(450.f * M, 0, 0), FRotator(0, 180.f, 0));
		LabGive(PP(), TEXT("ITEM_ROCKET_POD"));
		PP()->GetLoadout()->UseSlot(PP()->GetLoadout()->GetSelected());
	}, 2.5f, [Dmg]() { const int32 D = Dmg(); return FString::Printf(TEXT("%s 피해 %d = %d발 명중 (발당 9, 8연발)"), D >= 9 ? TEXT("OK") : TEXT("NG"), D, D / 9); }, 0.5f);

	// 4. 레이저 랜스 — 1.5 초 충전 중 표적에 조준 경고, 피해 55
	LabCase(TEXT("04_LASER_LANCE"), TEXT("ITEM_LASER_LANCE"), [this, PP, DD]()
	{
		LabPose(DD(), LabOrigin + FVector(800.f * M, 0, 0), FRotator(0, 180.f, 0));
		LabGive(PP(), TEXT("ITEM_LASER_LANCE"));
		PP()->GetLoadout()->UseSlot(PP()->GetLoadout()->GetSelected());
		FTimerHandle H;
		TWeakObjectPtr<AFPGAircraftPawn> W = DD();
		GetWorldTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(this, [this, W]()
		{
			if (W.IsValid() && EnumHasAnyFlags(W->GetLoadout()->GetWarnings(), EFPGWarn::Aim)) { LabValue = 1.f; }
		}), 0.8f, false);
	}, 2.4f, [this, Dmg]()
	{
		const int32 D = Dmg();
		return FString::Printf(TEXT("%s 피해 %d (기대 55) · 충전 중 조준 경고 %s"), (D == 55 && LabValue > 0.f) ? TEXT("OK") : TEXT("NG"), D, LabValue > 0.f ? TEXT("있음") : TEXT("없음"));
	}, 1.56f);

	// 5. 레일건 — 0.4 초 경고 후 즉발, 피해 85, 자기 속도 ×0.7
	LabCase(TEXT("05_RAILGUN"), TEXT("ITEM_RAILGUN"), [this, PP, DD]()
	{
		LabPose(DD(), LabOrigin + FVector(1500.f * M, 0, 0), FRotator(0, 180.f, 0));
		LabGive(PP(), TEXT("ITEM_RAILGUN"));
		LabValue = PP()->GetFlightMovement()->GetSpeed();
		PP()->GetLoadout()->UseSlot(PP()->GetLoadout()->GetSelected());
	}, 1.2f, [this, PP, Dmg]()
	{
		const int32 D = Dmg();
		const float Ratio = LabValue > 0.f ? PP()->GetFlightMovement()->GetSpeed() / LabValue : 0.f;
		return FString::Printf(TEXT("%s 피해 %d (기대 85) · 발사 후 속도 ×%.2f (기대 0.70)"), (D == 85 && FMath::IsNearlyEqual(Ratio, 0.7f, 0.02f)) ? TEXT("OK") : TEXT("NG"), D, Ratio);
	}, 0.45f);

	// 6. 기뢰 — 뒤로 투하, 표적을 기뢰 위치로 옮겨 접촉 → 45
	LabCase(TEXT("06_SKY_MINE"), TEXT("ITEM_SKY_MINE"), [this, PP, DD]()
	{
		LabGive(PP(), TEXT("ITEM_SKY_MINE"));
		PP()->GetLoadout()->UseSlot(PP()->GetLoadout()->GetSelected());
		const FVector MineAt = PP()->GetActorLocation() - PP()->GetActorForwardVector() * 4000.f;
		FTimerHandle H;
		TWeakObjectPtr<AFPGAircraftPawn> W = DD();
		GetWorldTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(this, [this, W, MineAt]()
		{
			if (W.IsValid()) { LabPose(W.Get(), MineAt + FVector(0, 1500.f, 0), FRotator(0, 180.f, 0)); }
		}), 1.2f, false);
	}, 2.0f, [Dmg]() { const int32 D = Dmg(); return FString::Printf(TEXT("%s 접촉 피해 %d (기대 45)"), D == 45 ? TEXT("OK") : TEXT("NG"), D); }, 1.25f);

	// 7. EMP — 300 m 안 표적 봉인, 봉인 중 아이템 사용 실패
	LabCase(TEXT("07_EMP_BURST"), TEXT("ITEM_EMP_BURST"), [this, PP, DD]()
	{
		LabPose(DD(), LabOrigin + FVector(300.f * M, 0, 0), FRotator(0, 180.f, 0));
		LabGive(DD(), TEXT("ITEM_FLARE"));
		LabGive(PP(), TEXT("ITEM_EMP_BURST"));
		PP()->GetLoadout()->UseSlot(PP()->GetLoadout()->GetSelected());
	}, 1.2f, [DD]()
	{
		UFPGLoadoutComponent* L = DD()->GetLoadout();
		const bool bSealed = L->IsSealed();
		const bool bBlocked = !L->UseSlot(L->GetSelected());
		return FString::Printf(TEXT("%s 표적 봉인 %s · 봉인 중 플레어 사용 %s"), (bSealed && bBlocked) ? TEXT("OK") : TEXT("NG"),
			bSealed ? TEXT("됨") : TEXT("안 됨"), bBlocked ? TEXT("막힘") : TEXT("됨"));
	}, 0.5f);

	// 8. 군집 드론 — 지속 피해, 표적이 플레어를 쓰면 흩어짐 (D-18① 잠정)
	LabCase(TEXT("08_DRONE_SWARM"), TEXT("ITEM_DRONE_SWARM"), [this, PP]()
	{
		LabGive(PP(), TEXT("ITEM_DRONE_SWARM"));
		PP()->GetLoadout()->UseSlot(PP()->GetLoadout()->GetSelected());
	}, 5.0f, [this, DD, Dmg]()
	{
		const int32 D = Dmg();
		LabGive(DD(), TEXT("ITEM_FLARE"));
		DD()->GetLoadout()->UseSlot(DD()->GetLoadout()->GetSelected());
		int32 Left = 0;
		for (TFPGActorIterator<AFPGDroneSwarm> It(GetWorld()); It; ++It) { ++Left; }
		return FString::Printf(TEXT("%s 4.4초 피해 %d (12초 총 60) · 플레어 후 남은 드론 %d"), (D > 0 && Left == 0) ? TEXT("OK") : TEXT("NG"), D, Left);
	}, 2.5f);

	// 9. 플레어 — 플레어 중인 기체는 락온할 수 없음 → 표적이 쏜 미사일은 유도 없이 빗나감 (피해 0)
	LabCase(TEXT("09_FLARE"), TEXT("ITEM_FLARE"), [this, PP, DD]()
	{
		// 표적은 1 km 앞에서 10° 비껴 봄 — 락온 원뿔(30°) 안이라 플레어가 없으면 유도되어 30 피해
		LabPose(DD(), LabOrigin + FVector(1000.f * M, 0, 0), FRotator(0, 170.f, 0));
		LabGive(PP(), TEXT("ITEM_FLARE"));
		PP()->GetLoadout()->UseSlot(PP()->GetLoadout()->GetSelected());
		LabGive(DD(), TEXT("ITEM_GUIDED_MISSILE"));
		FTimerHandle H;
		TWeakObjectPtr<AFPGAircraftPawn> W = DD();
		GetWorldTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(this, [this, W]()
		{
			if (!W.IsValid()) { return; }
			LabValue = W->GetLoadout()->GetLockCandidate() ? 1.f : 0.f;   // 1 이면 락온됨 (실패)
			W->GetLoadout()->UseSlot(W->GetLoadout()->GetSelected());
		}), 0.3f, false);
	}, 4.0f, [this, PDmg]()
	{
		const int32 D = PDmg();
		return FString::Printf(TEXT("%s 플레어 중 상대 락온 %s · 받은 피해 %d (기대 0, 유도되면 30)"), (D == 0 && LabValue == 0.f) ? TEXT("OK") : TEXT("NG"),
			LabValue == 0.f ? TEXT("불가") : TEXT("됨"), D);
	}, 0.9f);

	// 10. 긴급 수리 팩 — HP 50 에서 3 초에 +35
	LabCase(TEXT("10_REPAIR_PACK"), TEXT("ITEM_REPAIR_PACK"), [this, PP, DD]()
	{
		UFPGLoadoutComponent::DealDamage(PP(), 50.f, DD(), TEXT("ITEM_VULCAN"));
		LabGive(PP(), TEXT("ITEM_REPAIR_PACK"));
		PP()->GetLoadout()->UseSlot(PP()->GetLoadout()->GetSelected());
	}, 3.4f, [PP]() { const float H = HpOf(PP()); return FString::Printf(TEXT("%s HP 50 → %.0f (기대 85)"), FMath::IsNearlyEqual(H, 85.f, 1.f) ? TEXT("OK") : TEXT("NG"), H); }, 1.5f);

	// 11. 차폐 필드 — 레일건을 맞아도 0, 차폐 중 공격 불가
	LabCase(TEXT("11_SHIELD_FIELD"), TEXT("ITEM_SHIELD_FIELD"), [this, PP, DD]()
	{
		LabGive(PP(), TEXT("ITEM_SHIELD_FIELD"));
		PP()->GetLoadout()->UseSlot(PP()->GetLoadout()->GetSelected());
		LabGive(DD(), TEXT("ITEM_RAILGUN"));
		DD()->GetLoadout()->UseSlot(DD()->GetLoadout()->GetSelected());
		LabValue = PP()->GetLoadout()->UseSlot(UFPGLoadoutComponent::GunSlot) ? 1.f : 0.f;
	}, 1.5f, [this, PDmg]()
	{
		const int32 D = PDmg();
		return FString::Printf(TEXT("%s 레일건 피격 피해 %d (기대 0, 맞으면 85) · 차폐 중 기총 %s"), (D == 0 && LabValue == 0.f) ? TEXT("OK") : TEXT("NG"),
			D, LabValue == 0.f ? TEXT("막힘") : TEXT("발사됨"));
	}, 0.5f);

	// 12. 니트로 — 최고 속도 ×1.25
	LabCase(TEXT("12_NITRO"), TEXT("ITEM_NITRO"), [this, PP]()
	{
		LabValue = PP()->GetFlightMovement()->GetEffectiveMaxSpeed();
		LabGive(PP(), TEXT("ITEM_NITRO"));
		PP()->GetLoadout()->UseSlot(PP()->GetLoadout()->GetSelected());
	}, 0.6f, [this, PP]()
	{
		const float Ratio = LabValue > 0.f ? PP()->GetFlightMovement()->GetEffectiveMaxSpeed() / LabValue : 0.f;
		return FString::Printf(TEXT("%s 최고 속도 ×%.2f (기대 1.25) · 남은 버프 %.1f초"), FMath::IsNearlyEqual(Ratio, 1.25f, 0.02f) ? TEXT("OK") : TEXT("NG"),
			Ratio, PP()->GetLoadout()->GetBuffRemaining());
	}, 0.3f);

	// 13. 연막 — 연막 속 표적은 락온 불가
	LabCase(TEXT("13_SMOKE_TRAIL"), TEXT("ITEM_SMOKE_TRAIL"), [this, PP, DD]()
	{
		LabGive(PP(), TEXT("ITEM_SMOKE_TRAIL"));
		PP()->GetLoadout()->UseSlot(PP()->GetLoadout()->GetSelected());
		LabGive(DD(), TEXT("ITEM_GUIDED_MISSILE"));
		const FVector Puff = PP()->GetActorLocation() - PP()->GetActorForwardVector() * 3000.f;
		FTimerHandle H;
		TWeakObjectPtr<AFPGAircraftPawn> W = DD();
		TWeakObjectPtr<AFPGAircraftPawn> WP = PP();
		GetWorldTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(this, [this, W, WP, Puff]()
		{
			// 표적을 연막 속에 두고 플레이어를 바라보게
			if (W.IsValid() && WP.IsValid()) { LabPose(W.Get(), Puff, (WP->GetActorLocation() - Puff).Rotation()); }
		}), 1.0f, false);
	}, 1.8f, [DD]()
	{
		UFPGLoadoutComponent* L = DD()->GetLoadout();
		const bool bBlind = L->IsBlinded();
		const bool bNoLock = L->GetLockCandidate() == nullptr;   // 추적조차 못 함 (D-54)
		return FString::Printf(TEXT("%s 연막 속 표적 실명 %s · 락온 %s"), (bBlind && bNoLock) ? TEXT("OK") : TEXT("NG"), bBlind ? TEXT("됨") : TEXT("안 됨"), bNoLock ? TEXT("불가") : TEXT("됨"));
	}, 1.2f);

	// 14. 텔레포트 마커 — 4 초 전 위치로 복귀
	LabCase(TEXT("14_TELEPORT_MARK"), TEXT("ITEM_TELEPORT_MARK"), [this, PP]()
	{
		LabGive(PP(), TEXT("ITEM_TELEPORT_MARK"));
		LabVector = PP()->GetActorLocation();
		TWeakObjectPtr<AFPGAircraftPawn> W = PP();
		const FVector Away = LabVector + FVector(0, 1000.f * M, 0);
		FTimerHandle H1, H2;
		GetWorldTimerManager().SetTimer(H1, FTimerDelegate::CreateWeakLambda(this, [this, W, Away]() { if (W.IsValid()) { LabPose(W.Get(), Away, FRotator::ZeroRotator); } }), 4.3f, false);
		GetWorldTimerManager().SetTimer(H2, FTimerDelegate::CreateWeakLambda(this, [W]() { if (W.IsValid()) { W->GetLoadout()->UseSlot(W->GetLoadout()->GetSelected()); } }), 4.7f, false);
	}, 5.3f, [this, PP]()
	{
		const float D = FVector::Dist(PP()->GetActorLocation(), LabVector) / M;
		return FString::Printf(TEXT("%s 1 km 이동 후 사용 → 원위치와 거리 %.0f m (기대 0)"), D < 50.f ? TEXT("OK") : TEXT("NG"), D);
	}, 4.8f);

	// 15. 윈드 드래프트 — 가속 ×1.4
	LabCase(TEXT("15_WIND_DRAFT"), TEXT("ITEM_WIND_DRAFT"), [this, PP]()
	{
		LabGive(PP(), TEXT("ITEM_WIND_DRAFT"));
		PP()->GetLoadout()->UseSlot(PP()->GetLoadout()->GetSelected());
	}, 0.6f, [PP]()
	{
		const float A = PP()->GetFlightMovement()->GetModifiers().AccelMult;
		return FString::Printf(TEXT("%s 가속 배율 ×%.2f (기대 1.40)"), FMath::IsNearlyEqual(A, 1.4f, 0.02f) ? TEXT("OK") : TEXT("NG"), A);
	}, 0.3f);

	// 16. 순위 도둑 — 레이스 순위 시스템이 없어 효과 없음 (D-10). 사용만 확인.
	LabCase(TEXT("16_RANK_STEAL"), TEXT("ITEM_RANK_STEAL"), [this, PP]()
	{
		LabGive(PP(), TEXT("ITEM_RANK_STEAL"));
		LabValue = PP()->GetLoadout()->UseSlot(PP()->GetLoadout()->GetSelected()) ? 1.f : 0.f;
	}, 1.6f, [this]()
	{
		return FString::Printf(TEXT("%s 사용 %s — 순위 교환은 레이스 순위 시스템이 생기면 구현 (D-10 존치 미결정)"),
			LabValue > 0.f ? TEXT("OK") : TEXT("NG"), LabValue > 0.f ? TEXT("됨") : TEXT("안 됨"));
	}, 1.2f);

	// ── 기체 (07 §7.8) ──────────────────────────────────────

	// 17. 비행기 마켓 — 정박 후 프리미엄 구매, HP 비율 유지·코인 차감
	LabCase(TEXT("17_AIRCRAFT_MARKET"), NAME_None, [this, PP, DD]()
	{
		FVector Poi; double Radius = 0.0;
		AFPGPickupField* F = Field.Get();
		if (!F || !F->FindNearestPoi(TEXT("AircraftStore"), LabOrigin, Poi, Radius)) { LabValue = -1.f; return; }
		UFPGLoadoutComponent::DealDamage(PP(), 30.f, DD(), TEXT("ITEM_VULCAN"));   // HP 70 %
		PP()->GetLoadout()->AddCredits(2000);
		LabVector = FVector(PP()->GetLoadout()->GetCredits(), 0, 0);
		LabPose(PP(), Poi, FRotator::ZeroRotator);
		PP()->ScaleSpeed(0.3f);   // 정박 속도 제한 아래로
		LabPose(DD(), Poi + FVector(30000.f, 0, 0), FRotator(0, 180.f, 0));
		FTimerHandle H;
		TWeakObjectPtr<AFPGAircraftPawn> W = PP();
		GetWorldTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(this, [this, W]()
		{
			if (W.IsValid() && Field.IsValid()) { LabValue = Field->RequestPurchase(W.Get(), 2) ? 1.f : 0.f; }
		}), 3.6f, false);
	}, 4.2f, [this, PP]()
	{
		const UFPGDataRegistry* Reg = FPGItems::Registry(this);
		const FFPGAircraftRow* R = Reg ? Reg->FindAircraft(PP()->GetAircraftId()) : nullptr;
		const float Ratio = PP()->GetHealth()->GetHealthRatio();
		const int32 Spent = FMath::RoundToInt(LabVector.X) - PP()->GetLoadout()->GetCredits();
		const bool bOk = LabValue > 0.f && R && R->Tier == TEXT("Premium") && FMath::IsNearlyEqual(Ratio, 0.7f, 0.02f) && Spent == R->MarketPrice;
		return FString::Printf(TEXT("%s 정박 후 3번 구매 → %s (%s) · HP %.0f/%.0f = %.0f%% (기대 70%%) · 코인 −%d"), bOk ? TEXT("OK") : TEXT("NG"),
			*PP()->GetAircraftId().ToString(), R ? *R->Tier.ToString() : TEXT("-"), PP()->GetHealth()->GetCurrentHP(), PP()->GetHealth()->GetMaxHP(), Ratio * 100.f, Spent);
	}, 3.9f);

	// 18. 기체 랜덤박스 — 통과하면 제안, F 로 탑승
	LabCase(TEXT("18_AIRCRAFT_BOX"), NAME_None, [this, PP]()
	{
		FVector Box;
		if (!Field.IsValid() || !Field->GetAircraftBox(Box)) { LabValue = -1.f; return; }
		LabPose(PP(), Box, FRotator::ZeroRotator);
		FTimerHandle H;
		TWeakObjectPtr<AFPGAircraftPawn> W = PP();
		GetWorldTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(this, [this, W]()
		{
			if (!W.IsValid()) { return; }
			LabVector = FVector(W->GetLoadout()->GetAircraftOffer().IsNone() ? 0.f : 1.f, 0, 0);
			LabValue = W->AcceptAircraftOffer() ? 1.f : 0.f;
		}), 0.6f, false);
	}, 1.4f, [this, PP]()
	{
		const bool bOk = LabVector.X > 0.f && LabValue > 0.f && PP()->GetAircraftId() != TEXT("AIRCRAFT_FALCON");
		return FString::Printf(TEXT("%s 통과 → 제안 %s · F 수락 → %s"), bOk ? TEXT("OK") : TEXT("NG"), LabVector.X > 0.f ? TEXT("뜸") : TEXT("없음"), *PP()->GetAircraftId().ToString());
	}, 0.9f);

	// 19. 스텔스 — 1 km 에서는 락온 불가, 600 m 에서는 가능 (락온 거리 절반)
	LabCase(TEXT("19_STEALTH"), NAME_None, [this, PP, DD]()
	{
		DD()->ChangeAircraft(TEXT("AIRCRAFT_PHANTOM"));
		LabPose(DD(), LabOrigin + FVector(1000.f * M, 0, 0), FRotator(0, 180.f, 0));
		LabGive(PP(), TEXT("ITEM_GUIDED_MISSILE"));
		FTimerHandle H1, H2;
		TWeakObjectPtr<AFPGAircraftPawn> WP = PP(), WD = DD();
		GetWorldTimerManager().SetTimer(H1, FTimerDelegate::CreateWeakLambda(this, [this, WP, WD]()
		{
			if (!WP.IsValid() || !WD.IsValid()) { return; }
			LabValue = WP->GetLoadout()->GetLockCandidate() ? 1.f : 0.f;   // 1 km — 기대 0
			LabPose(WD.Get(), LabOrigin + FVector(600.f * M, 0, 0), FRotator(0, 180.f, 0));
		}), 0.5f, false);
		GetWorldTimerManager().SetTimer(H2, FTimerDelegate::CreateWeakLambda(this, [this, WP]()
		{
			if (WP.IsValid()) { LabVector = FVector(WP->GetLoadout()->GetLockCandidate() ? 1.f : 0.f, 0, 0); }   // 600 m — 기대 1
		}), 1.0f, false);
	}, 1.3f, [this]()
	{
		const bool bOk = LabValue == 0.f && LabVector.X > 0.f;
		return FString::Printf(TEXT("%s PHANTOM 1 km 락온 %s · 600 m 락온 %s (스텔스 락온 거리 750 m)"), bOk ? TEXT("OK") : TEXT("NG"),
			LabValue == 0.f ? TEXT("불가") : TEXT("됨"), LabVector.X > 0.f ? TEXT("됨") : TEXT("불가"));
	}, 1.1f);

	// 20. 슬롯 +1 — ARSENAL 은 아이템 3개, FALCON 으로 바꾸면 3번 슬롯 환급
	LabCase(TEXT("20_SLOT_PLUS"), NAME_None, [this, PP]()
	{
		PP()->ChangeAircraft(TEXT("AIRCRAFT_ARSENAL"));
		UFPGLoadoutComponent* L = PP()->GetLoadout();
		L->GiveItem(TEXT("ITEM_GUIDED_MISSILE"), false);
		L->GiveItem(TEXT("ITEM_FLARE"), false);
		L->GiveItem(TEXT("ITEM_SMOKE_TRAIL"), false);
		LabValue = 0.f;
		for (int32 i = 1; i <= L->LastItemSlot(); ++i) { LabValue += L->GetSlots()[i].IsEmpty() ? 0.f : 1.f; }
		LabVector = FVector(L->GetCredits(), 0, 0);
	}, 0.8f, [this, PP]()
	{
		UFPGLoadoutComponent* L = PP()->GetLoadout();
		PP()->ChangeAircraft(TEXT("AIRCRAFT_FALCON"));
		const int32 Refund = L->GetCredits() - FMath::RoundToInt(LabVector.X);
		const bool bOk = LabValue == 3.f && L->GetItemSlotCount() == 2 && Refund == 40;
		return FString::Printf(TEXT("%s ARSENAL 아이템 %.0f개 보유 (기대 3) · FALCON 교체 후 슬롯 %d · 3번 슬롯 환급 %d (연막 40)"),
			bOk ? TEXT("OK") : TEXT("NG"), LabValue, L->GetItemSlotCount(), Refund);
	}, 0.4f);

	// 21. 유도 로켓 — 6° 비껴 있는 표적: FALCON 로켓은 빗나가고 RAPTOR 로켓은 휘어 맞음
	LabCase(TEXT("21_GUIDED_ROCKETS"), NAME_None, [this, PP, DD]()
	{
		LabPose(DD(), LabOrigin + FVector(44750.f, 4700.f, 0), FRotator(0, 180.f, 0));
		LabGive(PP(), TEXT("ITEM_ROCKET_POD"));
		PP()->GetLoadout()->UseSlot(PP()->GetLoadout()->GetSelected());
		FTimerHandle H1, H2;
		TWeakObjectPtr<AFPGAircraftPawn> WP = PP(), WD = DD();
		GetWorldTimerManager().SetTimer(H1, FTimerDelegate::CreateWeakLambda(this, [this, WP, WD]()
		{
			if (!WP.IsValid() || !WD.IsValid()) { return; }
			LabValue = 100.f - HpOf(WD.Get());   // FALCON 결과
			WD->GetHealth()->Heal(1000.f);
			WP->ChangeAircraft(TEXT("AIRCRAFT_RAPTOR"));
			WP->GetLoadout()->ResetForRespawn();
			LabGive(WP.Get(), TEXT("ITEM_ROCKET_POD"));
			WP->GetLoadout()->UseSlot(WP->GetLoadout()->GetSelected());
		}), 1.4f, false);
	}, 3.0f, [this, DD]()
	{
		const float Raptor = 100.f - HpOf(DD());
		const bool bOk = LabValue < 9.f && Raptor >= 18.f;
		return FString::Printf(TEXT("%s 6° 비낀 표적 — FALCON 피해 %.0f · RAPTOR(유도 로켓) 피해 %.0f"), bOk ? TEXT("OK") : TEXT("NG"), LabValue, Raptor);
	}, 2.0f);

	// 22. 미사일 강화 — ARSENAL: 미사일 탄 4 · 18° 비낀 표적도 락온 (원뿔 40°)
	LabCase(TEXT("22_MISSILE_PLUS"), NAME_None, [this, PP, DD]()
	{
		LabPose(DD(), LabOrigin + FVector(57063.f, 18541.f, 0), FRotator(0, 180.f, 0));
		LabGive(PP(), TEXT("ITEM_GUIDED_MISSILE"));
		FTimerHandle H;
		TWeakObjectPtr<AFPGAircraftPawn> WP = PP();
		GetWorldTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(this, [this, WP]()
		{
			if (!WP.IsValid()) { return; }
			LabValue = WP->GetLoadout()->GetLockCandidate() ? 1.f : 0.f;   // FALCON — 기대 0
			WP->ChangeAircraft(TEXT("AIRCRAFT_ARSENAL"));
			WP->GetLoadout()->ResetForRespawn();
			LabGive(WP.Get(), TEXT("ITEM_GUIDED_MISSILE"));
		}), 0.4f, false);
	}, 1.0f, [this, PP]()
	{
		UFPGLoadoutComponent* L = PP()->GetLoadout();
		const int32 Ammo = L->GetSlots()[L->GetSelected()].Ammo;
		const bool bLock = L->GetLockCandidate() != nullptr;   // 록온 가능(추적 시작) 여부 (D-54)
		const bool bOk = LabValue == 0.f && bLock && Ammo == 4;
		return FString::Printf(TEXT("%s 18° 표적 — FALCON 락온 %s · ARSENAL 락온 %s · 미사일 탄 %d (기대 4)"), bOk ? TEXT("OK") : TEXT("NG"),
			LabValue > 0.f ? TEXT("됨") : TEXT("불가"), bLock ? TEXT("됨") : TEXT("불가"), Ammo);
	}, 0.7f);

	// 23. 플레어 강화 — RAPTOR: 플레어 탄 4 · 지속 6초
	LabCase(TEXT("23_FLARE_PLUS"), NAME_None, [this, PP]()
	{
		PP()->ChangeAircraft(TEXT("AIRCRAFT_RAPTOR"));
		LabGive(PP(), TEXT("ITEM_FLARE"));
		LabValue = PP()->GetLoadout()->GetSlots()[PP()->GetLoadout()->GetSelected()].Ammo;
		PP()->GetLoadout()->UseSlot(PP()->GetLoadout()->GetSelected());
	}, 5.2f, [this, PP]()
	{
		const bool bFlaring = PP()->GetLoadout()->IsFlaring();
		const bool bOk = LabValue == 4.f && bFlaring;
		return FString::Printf(TEXT("%s 플레어 탄 %.0f (기대 4) · 5.2초 뒤에도 플레어 %s (기본 4초 → 6초)"), bOk ? TEXT("OK") : TEXT("NG"), LabValue, bFlaring ? TEXT("유지") : TEXT("꺼짐"));
	}, 0.4f);

	// 24. 기총 강화 — VEX: 발당 8 → 10.4
	LabCase(TEXT("24_GUN_PLUS"), NAME_None, [this, PP]()
	{
		PP()->ChangeAircraft(TEXT("AIRCRAFT_VEX"));
		TWeakObjectPtr<AFPGAircraftPawn> W = PP();
		GetWorldTimerManager().SetTimer(GunTimer, FTimerDelegate::CreateWeakLambda(this, [W]()
		{
			if (W.IsValid()) { W->GetLoadout()->UseSlot(UFPGLoadoutComponent::GunSlot); }
		}), 0.05f, true);
		FTimerHandle Stop;
		GetWorldTimerManager().SetTimer(Stop, FTimerDelegate::CreateWeakLambda(this, [this]() { GetWorldTimerManager().ClearTimer(GunTimer); }), 1.2f, false);
	}, 2.0f, [DD]()
	{
		const float D = 100.f - HpOf(DD());
		const float Hits = D / 10.4f;
		const bool bOk = D > 0.f && FMath::Abs(Hits - FMath::RoundToFloat(Hits)) < 0.05f;
		return FString::Printf(TEXT("%s 피해 %.1f = %.0f발 × 10.4 (8 × 1.3)"), bOk ? TEXT("OK") : TEXT("NG"), D, Hits);
	}, 0.6f);

	// 25. 드론 운용기 (D-76) — HIVE: 드론 3기 출격 · 공격 명령 → 기총 피해 · 정찰 · 자폭 한 기 → 강한 폭발, 남은 드론 2
	LabCase(TEXT("25_DRONE_CARRIER"), NAME_None, [this, PP, DD]()
	{
		PP()->ChangeAircraft(TEXT("AIRCRAFT_HIVE"));
		if (UFPGDroneCarrierComponent* C = PP()->GetDroneCarrier()) { C->ResetForRespawn(); }
		FTimerHandle H1, H2;
		TWeakObjectPtr<AFPGAircraftPawn> WP = PP(), WD = DD();
		// 드론이 뜬 뒤 공격 명령 (표적 = 600 m 앞 표적기)
		GetWorldTimerManager().SetTimer(H1, FTimerDelegate::CreateWeakLambda(this, [WP, WD]()
		{
			if (!WP.IsValid() || !WD.IsValid()) { return; }
			if (UFPGDroneCarrierComponent* C = WP->GetDroneCarrier()) { C->SetMode(EFPGDroneMode::Attack, WD.Get()); }
		}), 0.4f, false);
		// 2 초 남짓 사격 뒤 — 기총 피해·정찰 기록, 표적 회복, 한 기 자폭 (나머지는 정찰 모드 — 쏘지 않아 자폭 피해만 잼)
		GetWorldTimerManager().SetTimer(H2, FTimerDelegate::CreateWeakLambda(this, [this, WP, WD]()
		{
			if (!WP.IsValid() || !WD.IsValid()) { return; }
			UFPGDroneCarrierComponent* C = WP->GetDroneCarrier();
			LabValue = 100.f - HpOf(WD.Get());                                       // 기총 피해
			LabVector.X = C ? C->GetAliveCount() : 0;                               // 출격 수 (기대 3)
			LabVector.Y = (C && C->HasSpotted(WD.Get())) ? 1.f : 0.f;               // 정찰
			WD->GetHealth()->Heal(1000.f);
			if (C) { C->SetMode(EFPGDroneMode::Scout); C->Strike(WD.Get()); }
		}), 2.4f, false);
	}, 8.0f, [this, PP, DD]()
	{
		UFPGDroneCarrierComponent* C = PP()->GetDroneCarrier();
		const float Blast = 100.f - HpOf(DD());
		const int32 Left = C ? C->GetAliveCount() : -1;
		const bool bOk = LabValue > 0.f && LabVector.X == 3.f && LabVector.Y > 0.f && Blast >= 40.f && Left == 2;
		return FString::Printf(TEXT("%s 드론 출격 %.0f기 (기대 3) · 2초 기총 피해 %.0f · 정찰 %s · 자폭 피해 %.0f (기대 ≥40) · 남은 드론 %d (기대 2)"),
			bOk ? TEXT("OK") : TEXT("NG"), LabVector.X, LabValue, LabVector.Y > 0.f ? TEXT("됨") : TEXT("안 됨"), Blast, Left);
	}, 5.2f);

	// D-77 — 드론 카메라(C: 드론 1 → 자폭한 드론 따라가기 → 신호 끊김 뒤 드론 2) · 운용기 격추 때 드론 즉시 폭발
	LabCase(TEXT("26_DRONE_CAM_DEATH"), NAME_None, [this, PP, DD]()
	{
		for (AFPGAircraftPawn* X : { PP(), DD() })
		{
			X->ChangeAircraft(TEXT("AIRCRAFT_HIVE"));
			if (UFPGDroneCarrierComponent* C = X->GetDroneCarrier()) { C->ResetForRespawn(); }
		}
		FTimerHandle H1, H2, H3, H4;
		TWeakObjectPtr<AFPGAircraftPawn> WP = PP(), WD = DD();
		// 드론이 뜬 뒤 — 공격 명령 + 카메라 켜기 (드론 1)
		GetWorldTimerManager().SetTimer(H1, FTimerDelegate::CreateWeakLambda(this, [this, WP, WD]()
		{
			if (!WP.IsValid() || !WD.IsValid()) { return; }
			UFPGDroneCarrierComponent* C = WP->GetDroneCarrier();
			if (!C) { return; }
			C->SetMode(EFPGDroneMode::Attack, WD.Get());
			if (AFPGDroneCam* Cam = AFPGDroneCam::GetOrSpawn(GetWorld())) { Cam->Cycle(C); }
		}), 0.4f, false);
		// 카메라로 보던 드론으로 자폭 (나머지는 정찰 — 쏘지 않음), 카메라가 그 드론을 따라가는지
		GetWorldTimerManager().SetTimer(H2, FTimerDelegate::CreateWeakLambda(this, [this, WP, WD]()
		{
			if (!WP.IsValid() || !WD.IsValid()) { return; }
			UFPGDroneCarrierComponent* C = WP->GetDroneCarrier();
			AFPGDroneCam* Cam = AFPGDroneCam::Get(GetWorld());
			if (!C || !Cam) { return; }
			LabVector.X = Cam->IsShowing() ? Cam->GetSlot() : 0;                    // 처음 켠 카메라 (기대 1)
			AFPGWingDrone* Viewed = Cam->GetDrone();
			C->SetMode(EFPGDroneMode::Scout);
			if (C->Strike(WD.Get(), Viewed)) { Cam->Follow(C, C->GetLastStrikeDrone()); }
			LabVector.Y = (Viewed && C->GetLastStrikeDrone() == Viewed && Cam->GetDrone() == Viewed) ? 1.f : 0.f;   // 보던 드론이 돌입·카메라 따라감
		}), 1.4f, false);
		// 표적기 드론 다시 채움 (자폭 폭발에 휩쓸렸을 수 있음)
		GetWorldTimerManager().SetTimer(H3, FTimerDelegate::CreateWeakLambda(this, [WD]()
		{
			if (!WD.IsValid()) { return; }
			WD->GetHealth()->Heal(1000.f);
			if (UFPGDroneCarrierComponent* C = WD->GetDroneCarrier()) { C->ResetForRespawn(); }
		}), 8.4f, false);
		// 카메라가 다음 드론으로 넘어갔는지 + 표적기(HIVE) 격추 → 그 순간 드론이 남아 있지 않은지
		GetWorldTimerManager().SetTimer(H4, FTimerDelegate::CreateWeakLambda(this, [this, WP, WD]()
		{
			if (!WP.IsValid() || !WD.IsValid()) { return; }
			const AFPGDroneCam* Cam = AFPGDroneCam::Get(GetWorld());
			LabValue = (Cam && Cam->IsShowing() && !Cam->IsSignalLost()) ? Cam->GetSlot() : 0;   // 기대 2
			UFPGDroneCarrierComponent* DC = WD->GetDroneCarrier();
			const int32 Before = DC ? DC->GetAliveCount() : -1;
			UFPGLoadoutComponent::DealDamage(WD.Get(), 5000.f, WP.Get(), NAME_None);
			const int32 After = DC ? DC->GetAliveCount() : -1;
			int32 InWorld = 0;
			for (TFPGActorIterator<AFPGWingDrone> It(GetWorld()); It; ++It) { if (It->IsAlive() && It->GetCarrierPawn() == WD.Get()) { ++InWorld; } }
			LabVector.Z = Before + 10 * (After + InWorld);                           // 기대 3 (격추 전 3기, 격추 직후 0기)
		}), 9.0f, false);
	}, 9.6f, [this, PP, DD]()
	{
		const bool bDead = DD()->GetHealth()->IsDead();
		const int32 Before = int32(LabVector.Z) % 10, After = int32(LabVector.Z) / 10;
		const bool bOk = LabVector.X == 1.f && LabVector.Y > 0.f && LabValue == 2.f && bDead && Before == 3 && After == 0;
		const FString Detail = FString::Printf(TEXT("%s 카메라 첫 드론 %.0f (기대 1) · 자폭 드론 따라감 %s · 신호 끊김 뒤 드론 %.0f (기대 2) · 운용기 격추 %s · 드론 %d기 → 격추 직후 %d기 (기대 3 → 0)"),
			bOk ? TEXT("OK") : TEXT("NG"), LabVector.X, LabVector.Y > 0.f ? TEXT("됨") : TEXT("안 됨"), LabValue, bDead ? TEXT("됨") : TEXT("안 됨"), Before, After);
		// 정리 — 카메라 끄고 표적기 되살림
		if (AFPGDroneCam* Cam = AFPGDroneCam::Get(GetWorld())) { Cam->Close(); }
		DD()->RespawnAt(DD()->GetActorLocation(), DD()->GetActorRotation());
		DD()->ChangeAircraft(TEXT("AIRCRAFT_FALCON"));
		return Detail;
	}, 2.2f);

	Step(0.5f, [this]() { BeginBattle(); });
}
