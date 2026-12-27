#include "Gameplay/FPGScenarioDirector.h"

#include "Combat/FPGHealthComponent.h"
#include "Core/FPGActorIterator.h"
#include "Core/Services/FPGDataRegistry.h"
#include "Core/Services/FPGProfileSubsystem.h"
#include "Core/Visual/FPGMaterials.h"
#include "Flight/FPGAircraftPawn.h"
#include "Gameplay/FPGBotPilotComponent.h"
#include "Gameplay/FPGCombatActors.h"
#include "Gameplay/FPGItemRules.h"
#include "Gameplay/FPGLoadoutComponent.h"
#include "Gameplay/FPGMatchFlow.h"
#include "Gameplay/FPGMatchStats.h"
#include "Gameplay/FPGTeamBattle.h"
#include "Items/FPGItemVisuals.h"
#include "Squadron/FPGEmblem.h"
#include "UI/FPGHUD.h"
#include "UI/FPGUiKit.h"
#include "World/FPGMapBlockout.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "TimerManager.h"
#include "UnrealClient.h"

DEFINE_LOG_CATEGORY_STATIC(LogFPGScenario, Log, All);

#define LOCTEXT_NAMESPACE "FPGScenario"

namespace
{
	constexpr double M = 100.0;
	constexpr int32 EnemySide = 0;   // 맵 TeamBase 0 = 적 쪽
	constexpr int32 OurSide = 1;     // 맵 TeamBase 1 = 우리 쪽

	float Tune(const UObject* Ctx, const TCHAR* Key, float Fallback) { return FPGItems::Combat(Ctx, Key, Fallback); }

	FLinearColor CastColor(const FFPGScenarioCastRow* Cast)
	{
		return (Cast && Cast->Color.Len() == 6) ? FPGItemVisuals::Hex(*Cast->Color) : FLinearColor(0.75f, 0.83f, 0.9f);
	}
}

AFPGScenarioDirector::AFPGScenarioDirector()
{
	PrimaryActorTick.bCanEverTick = true;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
}

AFPGScenarioDirector* AFPGScenarioDirector::Get(UWorld* World)
{
	if (!World) { return nullptr; }
	for (TFPGActorIterator<AFPGScenarioDirector> It(World); It; ++It) { return *It; }
	return nullptr;
}

const FFPGScenarioRow* AFPGScenarioDirector::GetMission() const
{
	const UFPGDataRegistry* Reg = FPGItems::Registry(this);
	return Reg ? Reg->FindScenario(MissionId) : nullptr;
}

// ─────────────────────────────────────────────────────────────
// 시작
// ─────────────────────────────────────────────────────────────

bool AFPGScenarioDirector::StartMission(AFPGAircraftPawn* InPlayer, FName InMissionId, bool bTest)
{
	UWorld* World = GetWorld();
	const UFPGDataRegistry* Reg = FPGItems::Registry(this);
	const FFPGScenarioRow* Row = Reg ? Reg->FindScenario(InMissionId) : nullptr;
	if (!World || !InPlayer || !HasAuthority() || !Row)
	{
		UE_LOG(LogFPGScenario, Error, TEXT("시나리오 미션 %s 를 시작할 수 없습니다 (DT_Scenario 확인)"), *InMissionId.ToString());
		return false;
	}

	Player = InPlayer;
	MissionId = InMissionId;
	bTestMode = bTest;
	// `-FPGScenarioRealTime` — 자동 테스트지만 대사·카메라 전환을 실제 속도로 (영화식 연출 확인용, D-46)
	bRealTime = bTestMode && FParse::Param(FCommandLine::Get(), TEXT("FPGScenarioRealTime"));
	Objective = FPGScenario::ParseObjective(Row->Objective);
	Waves = FPGScenario::ParseWaves(Row->Waves);
	Lives = FMath::Max(1, Row->Lives);
	DefendMax = DefendHP = Row->DefendHP;
	for (int32 N : Waves) { EnemiesTotal += N; }
	if (Objective == EFPGScenarioObjective::Boss) { EnemiesTotal += 1; }

	AFPGMapBlockout* Map = nullptr;
	for (TFPGActorIterator<AFPGMapBlockout> It(World); It; ++It) { Map = *It; break; }
	MapId = Map ? Map->GetMapId().ToString() : TEXT("NOMAP");
	ResolveBases();

	// 소속 부대 (D-44) — 프로필에서 고른 부대. 자동 테스트는 `-FPGScenarioFaction=EAGLES` 로 바꿀 수 있음
	{
		const UFPGProfileSubsystem* Prof = UFPGProfileSubsystem::Get(this);
		FName Chosen = Prof ? Prof->GetScenarioFaction() : NAME_None;
		FString Arg;
		if (FParse::Value(FCommandLine::Get(), TEXT("FPGScenarioFaction="), Arg)) { Chosen = FName(*Arg); }
		Factions = FPGScenario::ResolveFactions(*Reg, Chosen);
		UE_LOG(LogFPGScenario, Display, TEXT("시나리오 소속 %s · 라이벌 %s"), Factions.Ally ? *Factions.Ally->Unit : TEXT("?"), Factions.Rival ? *Factions.Rival->Unit : TEXT("?"));
	}

	// 플레이어 — 고른 부대의 잭
	InPlayer->Tags.AddUnique(TEXT("PLAYER"));
	{
		const FFPGScenarioCastRow* Me = Reg->FindScenarioCast(TEXT("CAST_PLAYER"));
		const FName Squad = Me ? FPGScenario::CastSquadron(*Me, Factions) : (Factions.Ally ? Factions.Ally->Squadron : FName(TEXT("SQ_HAWK")));
		const FFPGSquadronPresetRow* SqRow = Reg->FindSquadronPreset(Squad);
		InPlayer->SetInsignia(FPGEmblem::FromPreset(Squad, Reg).ToCode(), Row->AllyTeam, SqRow ? SqRow->Tag : FString(TEXT("HAWK")));
	}
	if (bTestMode) { InPlayer->SetAutopilot(true); }
	PlacePlayer(false);
	GiveStartItems(InPlayer);
	if (UFPGHealthComponent* H = InPlayer->GetHealth())
	{
		Actors.Add({ InPlayer, TEXT("CAST_PLAYER"), TEXT("PLAYER"), true, false, true });
		H->OnDeath.AddWeakLambda(this, [this](AActor* Killer) { HandleDeath(0, Killer); });
	}

	SpawnWingmen();
	if (Objective == EFPGScenarioObjective::Reach) { BuildRings(); }
	if (Objective == EFPGScenarioObjective::Defend) { BuildDefendZone(); }

	if (APlayerController* PC = Cast<APlayerController>(InPlayer->GetController()))
	{
		if (AFPGHUD* Hud = Cast<AFPGHUD>(PC->GetHUD())) { Hud->ShowScenarioHud(); }
	}

	UE_LOG(LogFPGScenario, Display, TEXT("시나리오 시작 — %s %s (%s · %s) 목숨 %d · 적 %d · 윙맨 %d"), *MissionId.ToString(), *Row->Title,
		*MapId, *Row->Objective.ToString(), Lives, EnemiesTotal, Actors.Num() - 1);
	ReportLines.Add(FString::Printf(TEXT("미션 %s「%s」 맵 %s · 목표 %s · 목숨 %d · 적 총 %d · 윙맨 %d"), *MissionId.ToString(), *Row->Title, *MapId,
		*Row->Objective.ToString(), Lives, EnemiesTotal, Actors.Num() - 1));
	ReportLines.Add(FString::Printf(TEXT("  소속 %s · 라이벌 %s (D-44)"), Factions.Ally ? *Factions.Ally->Unit : TEXT("?"), Factions.Rival ? *Factions.Rival->Unit : TEXT("?")));

	BeginIntro();
	return true;
}

void AFPGScenarioDirector::ResolveBases()
{
	AFPGMapBlockout* Map = nullptr;
	for (TFPGActorIterator<AFPGMapBlockout> It(GetWorld()); It; ++It) { Map = *It; break; }
	TArray<AFPGMapBlockout::FTeamBase> Found;
	if (Map && Map->GetTeamBases(Found) && Found.Num() >= 2)
	{
		for (const AFPGMapBlockout::FTeamBase& B : Found)
		{
			FBase& Dst = Bases[FMath::Clamp(B.Team, 0, 1)];
			Dst.Center = B.Center;
			Dst.Radius = B.Radius;
			Dst.HalfHeight = B.HalfHeight;
		}
		return;
	}
	// 거점 데이터가 없는 맵 — 공역 양 끝 (팀전과 같은 대비책)
	FVector C = Map ? Map->GetMapCenter() : FVector::ZeroVector;
	double R = 5000.0 * M;
	if (Map && !Map->GetBoundary(C, R)) { R = FMath::Min(Map->GetMapHalfExtent().X, Map->GetMapHalfExtent().Y); }
	UE_LOG(LogFPGScenario, Warning, TEXT("맵 %s 에 TeamBase 가 없어 공역 양 끝을 씁니다"), *MapId);
	Bases[EnemySide].Center = FVector(C.X + R * 0.6, C.Y, 500.0 * M);
	Bases[OurSide].Center = FVector(C.X - R * 0.6, C.Y, 500.0 * M);
}

void AFPGScenarioDirector::PlacePlayer(bool bRespawn)
{
	AFPGAircraftPawn* P = Player.Get();
	if (!P) { return; }
	const FVector Own = Bases[OurSide].Center;
	FVector Dir = (Bases[EnemySide].Center - Own).GetSafeNormal2D();
	if (Dir.IsNearlyZero()) { Dir = FVector::ForwardVector; }
	const double Back = Tune(this, TEXT("TEAM_SPAWN_BACK_M"), 900.f) * M;
	const double Alt = Tune(this, TEXT("TEAM_SPAWN_ALT_M"), 250.f) * M;
	const FVector Loc = Own - Dir * Back + FVector(0, 0, Alt);
	const FRotator Rot(0.f, Dir.Rotation().Yaw, 0.f);
	P->RespawnAt(Loc, Rot);
	if (bRespawn) { GiveStartItems(P); }
}

void AFPGScenarioDirector::GiveStartItems(AFPGAircraftPawn* Pawn)
{
	UFPGLoadoutComponent* L = Pawn ? Pawn->GetLoadout() : nullptr;
	const UFPGDataRegistry* Reg = FPGItems::Registry(this);
	if (!L || !Reg) { return; }
	L->ResetForRespawn();
	// 팀전 출격 준비 화면의 기본 아이템 2개와 같은 규칙 (D-37) — 미션별 장비 선택은 미결정 (D-42)
	for (const FName& Id : FPGTeamBattle::DefaultItems(*Reg, 2)) { L->GiveItem(Id, /*bConvertIfFull=*/false); }
	L->SelectSlot(1);
}

AFPGAircraftPawn* AFPGScenarioDirector::SpawnAircraft(const FString& Name, FName CastId, FName AircraftId, FName Paint, int32 Team, float HpPct, const FVector& Loc, const FRotator& Rot)
{
	UWorld* World = GetWorld();
	const UFPGDataRegistry* Reg = FPGItems::Registry(this);
	const FFPGScenarioCastRow* Cast = Reg ? Reg->FindScenarioCast(CastId) : nullptr;
	const FTransform Xf(Rot, Loc);
	AFPGAircraftPawn* Pawn = World->SpawnActorDeferred<AFPGAircraftPawn>(AFPGAircraftPawn::StaticClass(), Xf, nullptr, nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!Pawn) { return nullptr; }
	Pawn->ConfigureAsBot(Name, Reg ? Reg->GetTeamColor(Team) : FLinearColor::White);
	UGameplayStatics::FinishSpawningActor(Pawn, Xf);

	// 기체 — 미션 지정 → 인물 지정(DT_ScenarioCast.Aircraft) → 조종사 짝 기체(DT_Pilot.PairAircraft)
	FName Air = AircraftId;
	if (Air.IsNone() && Cast) { Air = Cast->Aircraft; }
	if (Air.IsNone() && Cast && Reg)
	{
		if (const FFPGPilotRow* Pilot = Reg->FindPilot(Cast->PilotId)) { Air = Pilot->PairAircraft; }
	}
	if (Air.IsNone() || (Reg && !Reg->FindAircraft(Air))) { Air = TEXT("AIRCRAFT_FALCON"); }
	Pawn->ChangeAircraft(Air);

	FString Code, Tag;
	const FName Squad = Cast ? FPGScenario::CastSquadron(*Cast, Factions) : NAME_None;
	if (!Squad.IsNone() && Reg)
	{
		Code = FPGEmblem::FromPreset(Squad, Reg).ToCode();
		if (const FFPGSquadronPresetRow* Sq = Reg->FindSquadronPreset(Squad)) { Tag = Sq->Tag; }
	}
	Pawn->SetInsignia(Code, Team, Tag);
	if (!Paint.IsNone()) { Pawn->SetPaint(Paint); }
	if (UFPGHealthComponent* H = Pawn->GetHealth())
	{
		H->SetMaxHPKeepRatio(H->GetMaxHP() * FMath::Max(0.05f, HpPct / 100.f));
		H->ResetToFull();
	}
	return Pawn;
}

void AFPGScenarioDirector::SpawnWingmen()
{
	const FFPGScenarioRow* Row = GetMission();
	const UFPGDataRegistry* Reg = FPGItems::Registry(this);
	AFPGAircraftPawn* P = Player.Get();
	if (!Row || !Reg || !P) { return; }

	// 시나리오의 플레이어는 늘 주인공 잭(CAST_PLAYER) — 고른 조종사 모델과 상관없이 윙맨 명단을 그대로 씁니다
	TArray<FName> Wing;
	for (const FName& C : FPGScenario::ParseIdList(Row->Wingmen))
	{
		if (Reg->FindScenarioCast(C)) { Wing.Add(C); }
	}

	const FVector Fwd = P->GetActorForwardVector().GetSafeNormal2D();
	const FVector Right = FVector::CrossProduct(FVector::UpVector, Fwd).GetSafeNormal();
	const double Spacing = Tune(this, TEXT("TEAM_SPAWN_SPACING_M"), 140.f) * M;
	for (int32 i = 0; i < Wing.Num(); ++i)
	{
		// V 편대 — 좌우로 번갈아 뒤로
		const int32 Rank = i / 2 + 1;
		const double Side = (i % 2 == 0 ? -1.0 : 1.0) * Rank * Spacing;
		const FVector Loc = P->GetActorLocation() - Fwd * Rank * Spacing * 0.8 + Right * Side;
		const FFPGScenarioCastRow* Cast = Reg->FindScenarioCast(Wing[i]);
		const FString Name = Cast ? Cast->Callsign : Wing[i].ToString();
		if (AFPGAircraftPawn* W = SpawnAircraft(Name, Wing[i], NAME_None, NAME_None, Row->AllyTeam, 100.f, Loc, P->GetActorRotation()))
		{
			GiveStartItems(W);
			const int32 Index = Actors.Add({ W, Wing[i], Name, true, false, true });
			if (UFPGHealthComponent* H = W->GetHealth())
			{
				H->OnDeath.AddWeakLambda(this, [this, Index](AActor* Killer) { HandleDeath(Index, Killer); });
			}
		}
	}
}

void AFPGScenarioDirector::SpawnWave(int32 WaveIndex)
{
	const FFPGScenarioRow* Row = GetMission();
	const UFPGDataRegistry* Reg = FPGItems::Registry(this);
	AFPGAircraftPawn* P = Player.Get();
	if (!Row || !Reg || !P || !Waves.IsValidIndex(WaveIndex)) { return; }

	const TArray<FName> Named = FPGScenario::ParseIdList(Row->EnemyCast);
	const TArray<FName> Air = FPGScenario::ParseIdList(Row->EnemyAircraft);
	const double Dist = Tune(this, TEXT("SCN_SPAWN_DIST_M"), 2600.f) * M;
	const double Spread = Tune(this, TEXT("SCN_SPAWN_SPREAD_M"), 700.f) * M;

	// 나오는 곳 — 방어·돌파는 적 거점 쪽에서 우리 쪽으로, 나머지는 플레이어 앞
	FVector Origin = P->GetActorLocation();
	FVector Toward = P->GetActorForwardVector().GetSafeNormal2D();
	if (Objective == EFPGScenarioObjective::Defend || Objective == EFPGScenarioObjective::Reach)
	{
		Origin = Objective == EFPGScenarioObjective::Defend ? Bases[OurSide].Center : P->GetActorLocation();
		Toward = (Bases[EnemySide].Center - Origin).GetSafeNormal2D();
	}
	if (Toward.IsNearlyZero()) { Toward = FVector::ForwardVector; }
	const FVector Right = FVector::CrossProduct(FVector::UpVector, Toward).GetSafeNormal();
	const double MinZ = FMath::Min(Bases[0].Center.Z, Bases[1].Center.Z);

	const bool bBossHere = Objective == EFPGScenarioObjective::Boss && !bBossSpawned && WaveIndex + 1 == Row->BossWave;
	const int32 Count = Waves[WaveIndex] + (bBossHere ? 1 : 0);
	for (int32 i = 0; i < Count; ++i)
	{
		const bool bBoss = bBossHere && i == 0;
		const double Off = (i - (Count - 1) * 0.5) * (Spread / FMath::Max(1, Count - 1) * 2.0);
		FVector Loc = Origin + Toward * Dist + Right * Off;
		Loc.Z = FMath::Max(MinZ, Origin.Z) + FMath::FRandRange(-1.f, 1.f) * 120.0 * M;
		const FRotator Rot(0.f, (-Toward).Rotation().Yaw, 0.f);

		FName CastId = NAME_None;   // 이름 없는 적 (표적기·후속기·세라크 전투기)
		FName Aircraft = Air.Num() ? Air[EnemiesSpawned % Air.Num()] : FName(TEXT("AIRCRAFT_FALCON"));
		const FString Prefix = FPGScenario::ApplyFactions(Row->EnemyName, Factions);
		FString Name = FString::Printf(TEXT("%s-%d"), Prefix.IsEmpty() ? TEXT("BANDIT") : *Prefix, EnemiesSpawned + 1);
		float Hp = Row->EnemyHpPct;
		if (bBoss)
		{
			CastId = Row->BossCast;
			Aircraft = Row->BossAircraft;
			Hp = Row->BossHpPct;
			const FFPGScenarioCastRow* Cast = Reg->FindScenarioCast(CastId);
			Name = Cast ? Cast->Callsign : CastId.ToString();
		}
		else if (Named.IsValidIndex(EnemiesSpawned))
		{
			CastId = Named[EnemiesSpawned];
			const FFPGScenarioCastRow* Cast = Reg->FindScenarioCast(CastId);
			Name = Cast ? Cast->Callsign : CastId.ToString();
			Aircraft = NAME_None;   // 짝 기체
		}

		AFPGAircraftPawn* E = SpawnAircraft(Name, CastId, Aircraft, Row->EnemyPaint, Row->EnemyTeam, Hp, Loc, Rot);
		if (!E) { continue; }
		const int32 Index = Actors.Add({ E, CastId, Name, true, bBoss, false });
		if (UFPGHealthComponent* H = E->GetHealth())
		{
			H->OnDeath.AddWeakLambda(this, [this, Index](AActor* Killer) { HandleDeath(Index, Killer); });
		}
		if (bBoss) { bBossSpawned = true; }
		else { ++EnemiesSpawned; }
	}
	ReportLines.Add(FString::Printf(TEXT("%5.1f초 파상 %d — %d기%s"), GetWorld()->GetTimeSeconds() - StartTime, WaveIndex + 1, Count, bBossHere ? TEXT(" (에이스 포함)") : TEXT("")));

	if (WaveIndex == 1) { SayOnce(TEXT("Wave2")); }
	if (WaveIndex == 2) { SayOnce(TEXT("Wave3")); }
	if (bBossHere) { SayOnce(TEXT("Boss")); }
	UpdateBotGoals();
}

// ─────────────────────────────────────────────────────────────
// 돌파 링 · 방어 거점 표시
// ─────────────────────────────────────────────────────────────

void AFPGScenarioDirector::BuildRings()
{
	const FFPGScenarioRow* Row = GetMission();
	UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	if (!Row || !Sphere) { return; }

	const FVector From = Bases[OurSide].Center;
	const FVector To = Bases[EnemySide].Center;
	const double Alt = FMath::Max(From.Z, To.Z) + Tune(this, TEXT("SCN_RING_ALT_M"), 600.f) * M;
	Rings = FPGScenario::RingPath(From, To, Row->RingCount, Tune(this, TEXT("SCN_RING_SWAY_M"), 900.f) * M, Alt, GetTypeHash(MissionId), /*bEndAtTarget=*/true);

	const FLinearColor Gold = FPGItemVisuals::Hex(TEXT("FFC23D"));
	RingNextMat = FPGMaterials::Make(this, FPGMaterials::EKind::Glow, Gold * 8.f);
	RingLaterMat = FPGMaterials::Make(this, FPGMaterials::EKind::Glow, Gold * 1.2f);
	const double R = Tune(this, TEXT("SCN_RING_RADIUS_M"), 220.f) * M;
	for (int32 r = 0; r < Rings.Num(); ++r)
	{
		const bool bLast = r == Rings.Num() - 1;
		// 링은 진행 방향을 보고 섭니다. 마지막 링(적 거점)은 팀전 거점처럼 눕혀 둡니다 (위에서 골인)
		const FVector Prev = r == 0 ? From : Rings[r - 1];
		FVector Dir = (Rings[r] - Prev).GetSafeNormal();
		if (Dir.IsNearlyZero()) { Dir = FVector::ForwardVector; }
		FVector A1, A2;
		if (bLast) { A1 = FVector::ForwardVector; A2 = FVector::RightVector; }
		else
		{
			A1 = FVector::CrossProduct(Dir, FVector::UpVector).GetSafeNormal();
			if (A1.IsNearlyZero()) { A1 = FVector::RightVector; }
			A2 = FVector::CrossProduct(A1, Dir).GetSafeNormal();
		}
		const double Radius = bLast ? Bases[EnemySide].Radius : R;
		FRingParts& Parts = RingParts.AddDefaulted_GetRef();
		const int32 N = 36;
		for (int32 i = 0; i < N; ++i)
		{
			const double A = 2.0 * PI * i / N;
			UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
			C->SetStaticMesh(Sphere);
			C->SetMobility(EComponentMobility::Movable);
			C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			C->SetCastShadow(false);
			C->SetupAttachment(GetRootComponent());
			C->RegisterComponent();
			C->SetWorldLocation(Rings[r] + (A1 * FMath::Cos(A) + A2 * FMath::Sin(A)) * Radius);
			C->SetWorldScale3D(FVector((bLast ? 14.0 : 10.0) * M / 50.0));
			C->SetMaterial(0, r == 0 ? RingNextMat.Get() : RingLaterMat.Get());
			StageParts.Add(C);
			Parts.Parts.Add(C);
		}
	}
}

void AFPGScenarioDirector::BuildDefendZone()
{
	UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	UStaticMesh* Cyl = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	const UFPGDataRegistry* Reg = FPGItems::Registry(this);
	const FFPGScenarioRow* Row = GetMission();
	if (!Sphere || !Cyl || !Row) { return; }
	const FBase& B = Bases[OurSide];
	const FLinearColor Col = Reg ? Reg->GetTeamColor(Row->AllyTeam) : FLinearColor(0.2f, 0.5f, 1.f);
	UMaterialInstanceDynamic* Glow = FPGMaterials::Make(this, FPGMaterials::EKind::Glow, Col * 6.f);
	UMaterialInstanceDynamic* Beam = FPGMaterials::Make(this, FPGMaterials::EKind::Glass, FLinearColor(Col.R, Col.G, Col.B, 0.22f));
	auto Add = [this](UStaticMesh* Mesh, const FVector& Loc, const FVector& Scale, UMaterialInterface* Mat)
	{
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
		C->SetStaticMesh(Mesh);
		C->SetMobility(EComponentMobility::Movable);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetCastShadow(false);
		C->SetupAttachment(GetRootComponent());
		C->RegisterComponent();
		C->SetWorldLocation(Loc);
		C->SetWorldScale3D(Scale);
		C->SetMaterial(0, Mat);
		StageParts.Add(C);
	};
	for (int32 i = 0; i < 48; ++i)
	{
		const double A = 2.0 * PI * i / 48;
		Add(Sphere, B.Center + FVector(FMath::Cos(A), FMath::Sin(A), 0.0) * B.Radius, FVector(14.0 * M / 50.0), Glow);
	}
	const double Top = B.Center.Z + 1000.0 * M;
	Add(Cyl, FVector(B.Center.X, B.Center.Y, Top * 0.5), FVector(60.0 * M / 100.0, 60.0 * M / 100.0, Top / 100.0), Beam);
}

// ─────────────────────────────────────────────────────────────
// 단계
// ─────────────────────────────────────────────────────────────

void AFPGScenarioDirector::SetAllHold(bool bHold)
{
	for (const FActor& A : Actors) { if (AFPGAircraftPawn* P = A.Pawn.Get()) { P->SetPreMatchHold(bHold); } }
}

void AFPGScenarioDirector::BeginIntro()
{
	Stage = EStage::Intro;
	SetAllHold(true);
	if (bTestMode)
	{
		FTimerHandle H;
		GetWorldTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(this, [this]() { Shot(TEXT("intro")); }), 0.6f, false);
	}
	// 영화식 도입 (D-46) — 아군 편대가 미션 시작 위치로 날아 들어오는 것을 시네마 카메라로
	GlideFrom.Reset();
	for (const FActor& A : Actors)
	{
		if (A.bAlly && A.Pawn.IsValid()) { GlideFrom.Add({ A.Pawn, A.Pawn->GetActorLocation(), FRotator(0.f, A.Pawn->GetActorRotation().Yaw, 0.f) }); }
	}
	Glide = EGlide::In;
	TitleTime = 0.f;
	BeginCinema(/*bFromGameplay=*/false);
	if (bRealTime)
	{
		for (const float At : { 2.5f, 7.f, 12.f })
		{
			FTimerHandle HS;
			GetWorldTimerManager().SetTimer(HS, FTimerDelegate::CreateWeakLambda(this, [this]() { if (Stage == EStage::Intro) { Shot(TEXT("cine")); } }), At, false);
		}
	}
	Say(TEXT("Intro"), /*bLetterbox=*/true, [WeakThis = TWeakObjectPtr<AFPGScenarioDirector>(this)]()
	{
		if (!WeakThis.IsValid()) { return; }
		// 컷신 → 게임 화면: 카메라가 조종석 뒤로 넘어가고 막이 걷힌 뒤 카운트다운
		WeakThis->EndCinema([WeakThis]() { if (WeakThis.IsValid()) { WeakThis->BeginCountdown(); } });
	});
}

void AFPGScenarioDirector::BeginCountdown()
{
	if (Stage != EStage::Intro) { return; }
	Stage = EStage::Countdown;
	const FFPGScenarioRow* Row = GetMission();
	UFPGMatchFlowSubsystem* Flow = UFPGMatchFlowSubsystem::Get(this);
	const float Sec = Tune(this, TEXT("SCN_COUNTDOWN_SEC"), 3.f);
	if (Flow && Row && Sec > 0.f && !bTestMode)
	{
		const FText Sub = FText::Format(LOCTEXT("CountdownSub", "Season {0}, Episode {1} · {2} — {3}"), FText::AsNumber(Row->Act), FText::AsNumber(Row->Order), FText::FromString(Row->Title),
			FText::FromString(FPGScenario::ApplyFactions(Row->Summary, Factions)));
		Flow->BeginCountdown(Sec, Sub, [WeakThis = TWeakObjectPtr<AFPGScenarioDirector>(this)]() { if (WeakThis.IsValid()) { WeakThis->Go(); } });
		return;
	}
	if (Flow) { Flow->MarkPlaying(); }
	Go();
}

void AFPGScenarioDirector::Go()
{
	Stage = EStage::Playing;
	SetAllHold(false);
	StartTime = GetWorld()->GetTimeSeconds();
	NextWave = 0;
	NextWaveAt = StartTime + 0.5f;
	Say(TEXT("Start"), false);
	if (UFPGMatchStats* S = UFPGMatchStats::Get(this))
	{
		const FFPGScenarioRow* Row = GetMission();
		S->Record(EFPGMatchEvent::Info, nullptr, nullptr, NAME_None, 0.f, FString::Printf(TEXT("시나리오 %s 시작"), Row ? *Row->Title : *MissionId.ToString()));
	}
	if (bTestMode)
	{
		FTimerHandle H;
		GetWorldTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(this, [this]() { Shot(TEXT("playing")); }), 12.f, false);
		// `-FPGScenarioGod` — 자동 조종 플레이어 체력을 계속 채움 (성공 흐름 끝까지 확인용, run_scenario.ps1 -God).
		// 차폐(GrantShield)는 공격 아이템까지 막아서 쓰지 않습니다.
		bTestGod = FParse::Param(FCommandLine::Get(), TEXT("FPGScenarioGod"));
		if (bTestGod) { ReportLines.Add(TEXT("  (플레이어 체력 자동 회복 -FPGScenarioGod)")); }
	}
}

void AFPGScenarioDirector::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	TickLines(DeltaSeconds);
	TickCinema(DeltaSeconds);
	if (Stage == EStage::Playing) { TickPlaying(DeltaSeconds); }
}

int32 AFPGScenarioDirector::GetEnemiesAlive() const
{
	int32 N = 0;
	for (const FActor& A : Actors) { if (!A.bAlly && A.bAlive && A.Pawn.IsValid()) { ++N; } }
	return N;
}

void AFPGScenarioDirector::TickPlaying(float DeltaSeconds)
{
	const FFPGScenarioRow* Row = GetMission();
	AFPGAircraftPawn* P = Player.Get();
	if (!Row || !P) { return; }
	const float Now = GetWorld()->GetTimeSeconds();
	const float Elapsed = Now - StartTime;
	if (bTestGod)
	{
		if (UFPGHealthComponent* HC = P->GetHealth()) { if (!HC->IsDead() && HC->GetHealthRatio() < 0.7f) { HC->ResetToFull(); } }
	}

	// 플레이어 부활
	if (PlayerRespawnAt > 0.f && Now >= PlayerRespawnAt)
	{
		PlayerRespawnAt = -1.f;
		PlacePlayer(true);
		Actors[0].bAlive = true;
	}

	// 파상 — 지금 파상을 다 잡으면 다음 파상. 생존·방어는 적이 줄면 마지막 파상을 반복
	const bool bEndless = Objective == EFPGScenarioObjective::Survive || Objective == EFPGScenarioObjective::Defend;
	const int32 Alive = GetEnemiesAlive();
	if (NextWaveAt > 0.f && Now >= NextWaveAt)
	{
		NextWaveAt = -1.f;
		SpawnWave(FMath::Min(NextWave, Waves.Num() - 1));
		++NextWave;
	}
	else if (NextWaveAt < 0.f)
	{
		const bool bMore = NextWave < Waves.Num();
		const int32 MinAlive = bEndless ? FMath::RoundToInt(Tune(this, TEXT("SCN_SURVIVE_MIN_ALIVE"), 2.f)) : 0;
		if ((bMore || bEndless) && Alive <= MinAlive)
		{
			NextWaveAt = Now + Tune(this, TEXT("SCN_WAVE_GAP_SEC"), 4.f);
		}
	}

	if (Now >= NextGoalUpdate)
	{
		NextGoalUpdate = Now + 0.5f;
		UpdateBotGoals();
	}

	// ── 목표별 판정 ──
	switch (Objective)
	{
	case EFPGScenarioObjective::Destroy:
		// 이번 틱에 파상이 나왔을 수 있으니 다시 셉니다
		if (NextWave >= Waves.Num() && NextWaveAt < 0.f && GetEnemiesAlive() == 0) { Finish(true, LOCTEXT("WinDestroy", "적 전멸")); return; }
		break;
	case EFPGScenarioObjective::Boss:
		// 에이스가 떨어지면 성공 (BossWave 이전 파상은 다 잡아야 에이스가 나옴)
		if (bBossSpawned)
		{
			const FActor* Boss = Actors.FindByPredicate([](const FActor& A) { return A.bBoss; });
			if (Boss && !Boss->bAlive) { Finish(true, LOCTEXT("WinBoss", "에이스 격추")); return; }
			if (Boss && Boss->Pawn.IsValid() && Boss->Pawn->GetHealth() && Boss->Pawn->GetHealth()->GetHealthRatio() <= 0.5f) { SayOnce(TEXT("Half")); }
		}
		break;
	case EFPGScenarioObjective::Survive:
	case EFPGScenarioObjective::Defend:
		if (Elapsed >= Row->SurviveSec * 0.5f) { SayOnce(TEXT("Half")); }
		if (Elapsed >= Row->SurviveSec)
		{
			Finish(true, Objective == EFPGScenarioObjective::Defend ? LOCTEXT("WinDefend", "거점 방어 성공") : LOCTEXT("WinSurvive", "버티기 성공"));
			return;
		}
		break;
	case EFPGScenarioObjective::Reach:
		if (Rings.IsValidIndex(NextRing) && Actors[0].bAlive)
		{
			const FVector Loc = P->GetActorLocation();
			const bool bLast = NextRing == Rings.Num() - 1;
			bool bPassed;
			if (bLast)
			{
				const FBase& B = Bases[EnemySide];
				bPassed = FVector::Dist2D(Loc, B.Center) < B.Radius && FMath::Abs(Loc.Z - B.Center.Z) < B.HalfHeight;
			}
			else
			{
				bPassed = FVector::Dist(Loc, Rings[NextRing]) < Tune(this, TEXT("SCN_RING_RADIUS_M"), 220.f) * M;
			}
			if (bPassed)
			{
				AFPGFx::Flash(GetWorld(), Rings[NextRing], 6000.f, FPGItemVisuals::Hex(TEXT("FFC23D")) * 10.f, 0.6f);
				if (RingParts.IsValidIndex(NextRing)) { for (UStaticMeshComponent* C : RingParts[NextRing].Parts) { if (C) { C->SetVisibility(false); } } }
				++NextRing;
				if (RingParts.IsValidIndex(NextRing)) { for (UStaticMeshComponent* C : RingParts[NextRing].Parts) { if (C) { C->SetMaterial(0, RingNextMat); } } }
				ReportLines.Add(FString::Printf(TEXT("%5.1f초 링 %d / %d 통과"), Elapsed, NextRing, Rings.Num()));
				if (NextRing * 2 >= Rings.Num()) { SayOnce(TEXT("Half")); }
				if (NextRing >= Rings.Num()) { Finish(true, LOCTEXT("WinReach", "목표 골인")); return; }
			}
		}
		break;
	default:
		break;
	}

	if (Objective == EFPGScenarioObjective::Destroy && GetProgress() >= 0.5f) { SayOnce(TEXT("Half")); }

	// 방어 — 적이 거점 링에 닿으면 거점 체력이 깎이고 그 적은 사라집니다
	if (Objective == EFPGScenarioObjective::Defend)
	{
		const FBase& B = Bases[OurSide];
		for (int32 i = 0; i < Actors.Num(); ++i)
		{
			FActor& A = Actors[i];
			AFPGAircraftPawn* E = A.Pawn.Get();
			if (A.bAlly || !A.bAlive || !E) { continue; }
			if (FVector::Dist2D(E->GetActorLocation(), B.Center) < B.Radius && FMath::Abs(E->GetActorLocation().Z - B.Center.Z) < B.HalfHeight * 2.0)
			{
				DefendHP = FMath::Max(0.f, DefendHP - Tune(this, TEXT("SCN_DEFEND_HIT"), 20.f));
				ReportLines.Add(FString::Printf(TEXT("%5.1f초 %s 거점 돌입 — 거점 체력 %.0f"), Elapsed, *A.Name, DefendHP));
				RemoveActor(i, true);
				if (DefendHP <= DefendMax * 0.5f) { SayOnce(TEXT("Danger")); }
			}
		}
		if (DefendHP <= 0.f) { Finish(false, LOCTEXT("LoseDefend", "거점 함락")); return; }
	}

	// 시간 제한 (생존·방어는 시간이 곧 목표)
	if (!bEndless && Row->TimeLimitSec > 0.f && Elapsed >= Row->TimeLimitSec)
	{
		Finish(false, LOCTEXT("LoseTime", "시간 초과"));
		return;
	}
	if (!bEndless && Row->TimeLimitSec > 0.f && Elapsed >= Row->TimeLimitSec * 0.5f && Objective != EFPGScenarioObjective::Boss && Objective != EFPGScenarioObjective::Reach
		&& Objective != EFPGScenarioObjective::Destroy)
	{
		SayOnce(TEXT("Half"));
	}
}

void AFPGScenarioDirector::UpdateBotGoals()
{
	AFPGAircraftPawn* P = Player.Get();
	if (!P) { return; }
	const double Escort = Tune(this, TEXT("SCN_ESCORT_RADIUS_M"), 250.f) * M;
	for (int32 i = 0; i < Actors.Num(); ++i)
	{
		const FActor& A = Actors[i];
		AFPGAircraftPawn* Pawn = A.Pawn.Get();
		UFPGBotPilotComponent* Bot = Pawn ? Pawn->GetBotPilot() : nullptr;
		if (!Bot || !A.bAlive) { continue; }
		if (i == 0)
		{
			// 자동 테스트의 플레이어 — 돌파는 다음 링으로 (링 한가운데를 그대로 통과)
			if (Objective == EFPGScenarioObjective::Reach && Rings.IsValidIndex(NextRing)) { Bot->SetObjective(Rings[NextRing], 50.0 * M, true); }
			continue;
		}
		if (A.bAlly)
		{
			Bot->SetObjective(P->GetActorLocation(), Escort, false);   // 편대장 둘레 호위
		}
		else if (Objective == EFPGScenarioObjective::Defend)
		{
			Bot->SetObjective(Bases[OurSide].Center, Bases[OurSide].Radius, true);   // 거점 돌진
		}
		else
		{
			Bot->SetObjective(P->GetActorLocation(), Escort, false);   // 플레이어를 찾아옴 (교전 거리에 들면 교전)
		}
	}
}

void AFPGScenarioDirector::HandleDeath(int32 Index, AActor* Killer)
{
	if (!Actors.IsValidIndex(Index) || !Actors[Index].bAlive || Stage == EStage::Finished) { return; }
	FActor& A = Actors[Index];
	AFPGAircraftPawn* Victim = A.Pawn.Get();
	A.bAlive = false;

	UFPGLoadoutComponent* VL = Victim ? Victim->GetLoadout() : nullptr;
	AFPGAircraftPawn* KillerPawn = Cast<AFPGAircraftPawn>(VL && VL->LastHitBy.IsValid() ? VL->LastHitBy.Get() : Killer);
	if (KillerPawn == Victim) { KillerPawn = nullptr; }
	if (!A.bAlly && KillerPawn && KillerPawn == Player.Get()) { ++Kills; }
	if (UFPGMatchStats* Stats = UFPGMatchStats::Get(this))
	{
		Stats->Record(EFPGMatchEvent::Kill, KillerPawn, Victim, VL ? VL->LastHitItem : NAME_None, 0.f,
			KillerPawn ? FString::Printf(TEXT("%s › %s"), *UFPGMatchStats::NameOf(KillerPawn), *A.Name) : FString::Printf(TEXT("%s 추락"), *A.Name));
	}
	const float Elapsed = GetWorld()->GetTimeSeconds() - StartTime;
	ReportLines.Add(FString::Printf(TEXT("%5.1f초 %s 격추%s"), Elapsed, *A.Name, KillerPawn ? *FString::Printf(TEXT(" (by %s)"), *UFPGMatchStats::NameOf(KillerPawn)) : TEXT("")));

	if (Index == 0)
	{
		// 플레이어 — 연출만 하고 액터는 남겨 둡니다 (부활)
		++Deaths;
		--Lives;
		AFPGFx::BlastAircraft(Victim);   // 격추 폭발 (D-67)
		Victim->SetActorHiddenInGame(true);
		Victim->SetActorEnableCollision(false);
		if (Lives <= 0) { Finish(false, LOCTEXT("LoseShotDown", "격추")); return; }
		PlayerRespawnAt = GetWorld()->GetTimeSeconds() + Tune(this, TEXT("SCN_RESPAWN_SEC"), 4.f);
		return;
	}
	if (A.bAlly) { SayOnce(TEXT("Ally")); }
	RemoveActor(Index, true);
}

void AFPGScenarioDirector::RemoveActor(int32 Index, bool bExplode)
{
	if (!Actors.IsValidIndex(Index)) { return; }
	FActor& A = Actors[Index];
	A.bAlive = false;
	AFPGAircraftPawn* P = A.Pawn.Get();
	if (!P) { return; }
	if (bExplode)
	{
		AFPGFx::BlastAircraft(P);   // 격추 폭발 (D-67) — 불덩이·검은 연기·불타는 파편
	}
	P->SetActorHiddenInGame(true);
	P->SetActorEnableCollision(false);
	if (UFPGBotPilotComponent* Bot = P->GetBotPilot()) { Bot->SetEnabled(false); }
	P->SetFrozen(true);
	// 격추 처리(OnDeath 의 다른 구독자)가 끝난 뒤 지웁니다
	FTimerHandle H;
	TWeakObjectPtr<AFPGAircraftPawn> Weak = P;
	GetWorldTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(this, [Weak]() { if (Weak.IsValid()) { Weak->Destroy(); } }), 3.f, false);
}

// ─────────────────────────────────────────────────────────────
// 끝 · 결과
// ─────────────────────────────────────────────────────────────

void AFPGScenarioDirector::DevFinish(bool bSuccess)
{
	if (Stage == EStage::Playing || Stage == EStage::Intro || Stage == EStage::Countdown)
	{
		if (Stage != EStage::Playing) { Stage = EStage::Playing; StartTime = GetWorld()->GetTimeSeconds(); }
		Finish(bSuccess, LOCTEXT("DevEnd", "개발용 종료"));
	}
}

void AFPGScenarioDirector::Finish(bool bSuccess, const FText& Reason)
{
	if (Stage != EStage::Playing) { return; }
	Stage = EStage::Ending;
	EndTime = GetWorld()->GetTimeSeconds();
	Outcome.bSuccess = bSuccess;
	Outcome.Reason = Reason;
	Outcome.TimeSec = EndTime - StartTime;
	Outcome.Kills = Kills;
	Outcome.Deaths = Deaths;
	ReportLines.Add(FString::Printf(TEXT("%5.1f초 %s — %s"), Outcome.TimeSec, bSuccess ? TEXT("성공") : TEXT("실패"), *Reason.ToString()));
	UE_LOG(LogFPGScenario, Display, TEXT("시나리오 %s %s — %s (%.1f초, 격추 %d)"), *MissionId.ToString(), bSuccess ? TEXT("성공") : TEXT("실패"),
		*Reason.ToString(), Outcome.TimeSec, Kills);

	// 성공이 정해졌으면 마무리 장면까지 내 기체를 지킵니다 — 그 사이 떨어지면 나 없이 장면이 나왔습니다
	if (UFPGHealthComponent* PH = (bSuccess && Player.IsValid()) ? Player->GetHealth() : nullptr) { PH->SetOutcomeProtected(true); }

	// 무전 한마디 뒤, 성공이면 컷신 → 결과. 남은 적은 멈춥니다.
	for (int32 i = 1; i < Actors.Num(); ++i)
	{
		if (!Actors[i].bAlly && Actors[i].bAlive) { if (AFPGAircraftPawn* E = Actors[i].Pawn.Get()) { if (UFPGBotPilotComponent* B = E->GetBotPilot()) { B->SetPeacefulFor(600.f); } } }
	}
	Lines.Reset();   // 밀린 무전은 버림
	bSceneLetterbox = false;
	SceneDone = nullptr;
	TWeakObjectPtr<AFPGScenarioDirector> WeakThis(this);
	Say(bSuccess ? TEXT("Win") : TEXT("Lose"), false);
	if (bTestMode)
	{
		FTimerHandle H;
		GetWorldTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(this, [this]() { Shot(Outcome.bSuccess ? TEXT("win") : TEXT("lose")); }), 0.3f, false);
	}
	FTimerHandle H;
	GetWorldTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(this, [WeakThis, bSuccess]()
	{
		if (!WeakThis.IsValid()) { return; }
		if (bSuccess)
		{
			WeakThis->Lines.Reset();
			// 부활을 기다리던 중 성공했으면 (아군이 마지막 적을 잡음) 지금 돌려놓고 장면을 시작합니다
			if (WeakThis->PlayerRespawnAt > 0.f && WeakThis->Actors.IsValidIndex(0))
			{
				WeakThis->PlayerRespawnAt = -1.f;
				WeakThis->PlacePlayer(true);
				WeakThis->Actors[0].bAlive = true;
			}
			WeakThis->SetAllHold(true);
			// 게임 화면 → 시네마 (D-46): 살아 있는 아군 편대가 앞으로 날아가는 것을 비춤
			WeakThis->GlideFrom.Reset();
			for (const FActor& A : WeakThis->Actors)
			{
				if (A.bAlly && A.bAlive && A.Pawn.IsValid()) { WeakThis->GlideFrom.Add({ A.Pawn, A.Pawn->GetActorLocation(), FRotator(0.f, A.Pawn->GetActorRotation().Yaw, 0.f) }); }
			}
			WeakThis->Glide = EGlide::Out;
			WeakThis->GlideTime = 0.f;
			WeakThis->BeginCinema(/*bFromGameplay=*/true);
			if (WeakThis->bRealTime)
			{
				FTimerHandle H3;
				WeakThis->GetWorldTimerManager().SetTimer(H3, FTimerDelegate::CreateWeakLambda(WeakThis.Get(), [WeakThis]() { if (WeakThis.IsValid()) { WeakThis->Shot(TEXT("outro_cine")); } }), 4.f, false);
			}
			if (WeakThis->bTestMode)
			{
				FTimerHandle H2;
				WeakThis->GetWorldTimerManager().SetTimer(H2, FTimerDelegate::CreateWeakLambda(WeakThis.Get(), [WeakThis]() { if (WeakThis.IsValid()) { WeakThis->Shot(TEXT("outro")); } }), 0.4f, false);
			}
			WeakThis->Say(TEXT("Outro"), true, [WeakThis]() { if (WeakThis.IsValid()) { WeakThis->Publish(); } });
		}
		else
		{
			WeakThis->Publish();
		}
	}), bTestMode ? 1.0f : 3.5f, false);
}

void AFPGScenarioDirector::Publish()
{
	if (Stage == EStage::Finished) { return; }
	Stage = EStage::Finished;
	Lines.Reset();
	const FFPGScenarioRow* Row = GetMission();
	UFPGProfileSubsystem* Prof = UFPGProfileSubsystem::Get(this);
	const bool bCommit = !bTestMode && !FParse::Param(FCommandLine::Get(), TEXT("FPGFlowShot"));

	if (Outcome.bSuccess && Prof && Row)
	{
		const UFPGProfileSubsystem::FScenarioClear Clear = Prof->RecordScenarioClear(MissionId, Outcome.TimeSec, Kills, bCommit);
		Outcome.bFirstClear = Clear.bFirstClear;
		Outcome.bNewBestTime = Clear.bNewBestTime;
		Outcome.NewlyUnlocked = Clear.NewlyUnlocked;

		// 보상 (P3 — 진행자가 결과를 보고 지급). 첫 클리어만 미션 보너스
		FFPGRewardInput In;
		In.Rank = 1;
		In.NumPlayers = 1;
		In.Kills = Kills;
		In.bCompleted = true;
		if (Clear.bFirstClear) { In.BonusXp = Row->FirstClearXp; In.BonusSkyCoin = Row->FirstClearCoin; }
		Outcome.Rewards = Prof->GrantMatchRewards(In, bCommit);
		Outcome.bHasRewards = !bTestMode;
	}
	if (Prof)
	{
		if (const FFPGScenarioRecord* Rec = Prof->GetScenarioRecord(MissionId)) { Outcome.BestTimeSec = Rec->BestTimeSec; }
	}
	if (const UFPGDataRegistry* Reg = FPGItems::Registry(this)) { Outcome.NextMission = FPGScenario::NextMission(Reg->GetScenarioIds(), MissionId); }

	// 결과 화면은 경기 흐름(UFPGMatchFlowSubsystem)으로 띄웁니다 — HUD 가 시나리오 결과 화면을 고릅니다
	FFPGMatchResult R;
	R.Reason = Outcome.Reason.ToString();
	R.DurationSec = Outcome.TimeSec;
	R.MapId = FName(*MapId);
	R.ModeId = FPGScenario::ModeId();
	R.PlayerRank = Outcome.bSuccess ? 1 : 0;
	R.bHasRewards = Outcome.bHasRewards;
	R.Rewards = Outcome.Rewards;
	if (bTestMode) { WriteReport(); }
	if (UFPGMatchFlowSubsystem* Flow = UFPGMatchFlowSubsystem::Get(this)) { Flow->FinishMatch(MoveTemp(R)); }

	if (bTestMode)
	{
		FTimerHandle H;
		GetWorldTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(this, [this]() { Shot(TEXT("result")); }), 1.0f, false);
		FTimerHandle H2;
		GetWorldTimerManager().SetTimer(H2, FTimerDelegate::CreateWeakLambda(this, []() { FPlatformMisc::RequestExit(false, TEXT("FPGScenarioTest")); }), 2.5f, false);
	}
}

// ─────────────────────────────────────────────────────────────
// 대사
// ─────────────────────────────────────────────────────────────

void AFPGScenarioDirector::SayOnce(FName Trigger)
{
	if (Said.Contains(Trigger)) { return; }
	Said.Add(Trigger);
	Say(Trigger, false);
}

void AFPGScenarioDirector::Say(FName Trigger, bool bLetterbox, TFunction<void()> OnDone)
{
	const UFPGDataRegistry* Reg = FPGItems::Registry(this);
	const UFPGProfileSubsystem* Prof = UFPGProfileSubsystem::Get(this);
	const FString Me = Prof ? Prof->GetProfile()->PilotName : FString();
	Said.Add(Trigger);

	TArray<FLine> New;
	for (const FFPGScenarioLineRow* L : Reg ? Reg->GetScenarioLines(MissionId, Trigger) : TArray<const FFPGScenarioLineRow*>())
	{
		const FFPGScenarioCastRow* Cast = Reg->FindScenarioCast(L->Speaker);
		FLine& Line = New.AddDefaulted_GetRef();
		Line.CastId = L->Speaker;
		Line.Text = FPGScenario::ApplyFactions(FPGScenario::FormatLine(L->Text, Me), Factions);
		Line.Color = CastColor(Cast);
		if (Cast)
		{
			Line.Speaker = Cast->Callsign;  // 시나리오의 플레이어는 늘 잭(LANCER) — 프로필 콜사인을 쓰지 않음 (D-43)
			const FString Title = FPGScenario::ApplyFactions(Cast->Title, Factions);
			Line.SpeakerName = Cast->Name.IsEmpty() ? Title : FString::Printf(TEXT("%s · %s"), *Cast->Name, *Title);
		}
		// 읽는 시간 — 글자 수에 비례 (자동 테스트는 짧게)
		Line.Duration = (bTestMode && !bRealTime) ? 0.35f : FMath::Clamp(1.6f + 0.075f * Line.Text.Len(), 2.6f, 7.5f);
		ReportLines.Add(FString::Printf(TEXT("        [%s] %s: %s"), *Trigger.ToString(), *Line.Speaker, *Line.Text));
	}

	if (bLetterbox)
	{
		// 컷신은 무전을 밀어내고 처음부터
		Lines = MoveTemp(New);
		LineTime = 0.f;
		++LineSerial;
		bSceneLetterbox = true;
		SceneDone = MoveTemp(OnDone);
		if (Lines.Num() == 0) { bSceneLetterbox = false; TFunction<void()> Done = MoveTemp(SceneDone); if (Done) { Done(); } }
		return;
	}
	if (Lines.Num() == 0) { LineTime = 0.f; }
	Lines.Append(MoveTemp(New));
	if (OnDone) { OnDone(); }
}

void AFPGScenarioDirector::TickLines(float DeltaSeconds)
{
	if (Lines.Num() == 0) { return; }
	LineTime += DeltaSeconds;
	if (LineTime >= Lines[0].Duration) { SkipLine(); }
}

void AFPGScenarioDirector::SkipLine()
{
	if (Lines.Num() == 0) { return; }
	Lines.RemoveAt(0);
	LineTime = 0.f;
	++LineSerial;
	if (Lines.Num() == 0 && bSceneLetterbox)
	{
		bSceneLetterbox = false;
		TFunction<void()> Done = MoveTemp(SceneDone);
		SceneDone = nullptr;
		if (Done) { Done(); }
	}
}

void AFPGScenarioDirector::SkipScene()
{
	if (!bSceneLetterbox) { SkipLine(); return; }
	// 건너뛰면 편대가 시작 위치로 한 번에 옮겨지므로 짧게 검은 화면으로 가림 (D-46)
	if (APlayerController* PC = PlayerPC()) { if (PC->PlayerCameraManager) { PC->PlayerCameraManager->StartCameraFade(1.f, 0.f, 0.45f, FLinearColor::Black, false, false); } }
	Lines.Reset();
	LineTime = 0.f;
	bSceneLetterbox = false;
	TFunction<void()> Done = MoveTemp(SceneDone);
	SceneDone = nullptr;
	if (Done) { Done(); }
}

const AFPGScenarioDirector::FLine* AFPGScenarioDirector::GetCurrentLine(bool& bOutLetterbox) const
{
	bOutLetterbox = bSceneLetterbox;
	return Lines.Num() > 0 ? &Lines[0] : nullptr;
}

float AFPGScenarioDirector::GetLineProgress() const
{
	return Lines.Num() > 0 ? FMath::Clamp(LineTime / FMath::Max(0.1f, Lines[0].Duration * 0.45f), 0.f, 1.f) : 0.f;
}

// ─────────────────────────────────────────────────────────────
// 화면용
// ─────────────────────────────────────────────────────────────

float AFPGScenarioDirector::GetTimeLeft() const
{
	const FFPGScenarioRow* Row = GetMission();
	if (!Row) { return -1.f; }
	const bool bTimed = Objective == EFPGScenarioObjective::Survive || Objective == EFPGScenarioObjective::Defend;
	const float Limit = bTimed ? Row->SurviveSec : Row->TimeLimitSec;
	if (Limit <= 0.f) { return -1.f; }
	if (Stage != EStage::Playing) { return Stage == EStage::Ending || Stage == EStage::Finished ? FMath::Max(0.f, Limit - Outcome.TimeSec) : Limit; }
	return FMath::Max(0.f, Limit - (GetWorld()->GetTimeSeconds() - StartTime));
}

float AFPGScenarioDirector::GetProgress() const
{
	const FFPGScenarioRow* Row = GetMission();
	if (!Row) { return 0.f; }
	switch (Objective)
	{
	case EFPGScenarioObjective::Destroy:
	{
		int32 Down = 0;
		for (const FActor& A : Actors) { if (!A.bAlly && !A.bAlive) { ++Down; } }
		return EnemiesTotal > 0 ? float(Down) / EnemiesTotal : 0.f;
	}
	case EFPGScenarioObjective::Reach:   return Rings.Num() > 0 ? float(NextRing) / Rings.Num() : 0.f;
	case EFPGScenarioObjective::Survive:
	case EFPGScenarioObjective::Defend:  return Row->SurviveSec > 0.f ? 1.f - GetTimeLeft() / Row->SurviveSec : 0.f;
	case EFPGScenarioObjective::Boss:
	{
		const FActor* Boss = Actors.FindByPredicate([](const FActor& A) { return A.bBoss; });
		if (!Boss) { return 0.f; }
		if (!Boss->bAlive) { return 1.f; }
		const UFPGHealthComponent* H = Boss->Pawn.IsValid() ? Boss->Pawn->GetHealth() : nullptr;
		return H ? 1.f - H->GetHealthRatio() : 0.f;
	}
	default: return 0.f;
	}
}

float AFPGScenarioDirector::GetBarRatio() const
{
	return Objective == EFPGScenarioObjective::Boss ? 1.f - GetProgress() : GetProgress();
}

FText AFPGScenarioDirector::GetProgressText() const
{
	switch (Objective)
	{
	case EFPGScenarioObjective::Destroy:
	{
		int32 Down = 0;
		for (const FActor& A : Actors) { if (!A.bAlly && !A.bAlive) { ++Down; } }
		return FText::Format(LOCTEXT("ProgDestroy", "격추 {0} / {1}"), FText::AsNumber(Down), FText::AsNumber(EnemiesTotal));
	}
	case EFPGScenarioObjective::Reach:
		return FText::Format(LOCTEXT("ProgReach", "링 {0} / {1}"), FText::AsNumber(NextRing), FText::AsNumber(Rings.Num()));
	case EFPGScenarioObjective::Survive:
		return FText::Format(LOCTEXT("ProgSurvive", "버티기 {0}"), FPGUi::Clock(FMath::Max(0.f, GetTimeLeft())));
	case EFPGScenarioObjective::Defend:
		return FText::Format(LOCTEXT("ProgDefend", "거점 체력 {0} · 남은 시간 {1}"), FText::AsNumber(FMath::RoundToInt(DefendHP)), FPGUi::Clock(FMath::Max(0.f, GetTimeLeft())));
	case EFPGScenarioObjective::Boss:
	{
		const FActor* Boss = Actors.FindByPredicate([](const FActor& A) { return A.bBoss; });
		if (!Boss) { return FText::Format(LOCTEXT("ProgBossWait", "호위기 {0}기 남음"), FText::AsNumber(GetEnemiesAlive())); }
		return FText::Format(LOCTEXT("ProgBoss", "{0} 장갑 {1}%"), FText::FromString(Boss->Name), FText::AsNumber(FMath::RoundToInt(GetBarRatio() * 100.f)));
	}
	default:
		return FText::GetEmpty();
	}
}

void AFPGScenarioDirector::GetMarks(TArray<FMark>& Out) const
{
	for (int32 i = 1; i < Actors.Num(); ++i)
	{
		const FActor& A = Actors[i];
		const AFPGAircraftPawn* P = A.Pawn.Get();
		if (!P || !A.bAlive) { continue; }
		FMark& K = Out.AddDefaulted_GetRef();
		K.Location = P->GetActorLocation();
		K.Yaw = P->GetActorRotation().Yaw;
		K.bAlly = A.bAlly;
		K.bBoss = A.bBoss;
		K.Name = A.Name;
		K.Pawn = const_cast<AFPGAircraftPawn*>(P);
	}
}

void AFPGScenarioDirector::GetAllies(TArray<FAllyView>& Out) const
{
	for (int32 i = 1; i < Actors.Num(); ++i)
	{
		const FActor& A = Actors[i];
		if (!A.bAlly) { continue; }
		Out.Add({ A.Name, A.bAlive && A.Pawn.IsValid(), A.Pawn });
	}
}

float AFPGScenarioDirector::GetRespawnIn() const
{
	return PlayerRespawnAt > 0.f ? FMath::Max(0.f, PlayerRespawnAt - GetWorld()->GetTimeSeconds()) : -1.f;
}

bool AFPGScenarioDirector::GetNextRing(FVector& OutLocation) const
{
	if (!Rings.IsValidIndex(NextRing)) { return false; }
	OutLocation = Rings[NextRing];
	return true;
}

// ─────────────────────────────────────────────────────────────
// 자동 테스트
// ─────────────────────────────────────────────────────────────

void AFPGScenarioDirector::Shot(const FString& Name)
{
	if (!bTestMode) { return; }
	const FString Path = FPaths::Combine(FPaths::ScreenShotDir(), FString::Printf(TEXT("FPG_SCN_%s_%02d_%s.png"), *MissionId.ToString(), ShotIndex++, *Name));
	FScreenshotRequest::RequestScreenshot(Path, /*bShowUI=*/true, /*bAddFilenameSuffix=*/false);
	UE_LOG(LogFPGScenario, Display, TEXT("FPGScenarioTest shot: %s"), *Path);
}

void AFPGScenarioDirector::WriteReport()
{
	FString Text = TEXT("시나리오 보고서\n");
	for (const FString& L : ReportLines) { Text += TEXT("  ") + L + TEXT("\n"); }
	Text += FString::Printf(TEXT("  결과: %s (%s) · %.1f초 · 격추 %d · 격추당함 %d · 남은 목숨 %d · 남은 적 %d\n"),
		Outcome.bSuccess ? TEXT("PASS 성공") : TEXT("실패"), *Outcome.Reason.ToString(), Outcome.TimeSec, Kills, Deaths, Lives, GetEnemiesAlive());
	UE_LOG(LogFPGScenario, Display, TEXT("%s"), *Text);
}

// ─────────────────────────────────────────────────────────────
// 영화식 연출 (D-46) — 컷신은 시네마 카메라, 미션은 조종석 뒤 시점
// 샷 거리·각도는 연출(아트) 값이라 코드에, 시간·속도는 DT_CombatTuning SCN_CINE_* (P5)
// ─────────────────────────────────────────────────────────────

APlayerController* AFPGScenarioDirector::PlayerPC() const
{
	const AFPGAircraftPawn* P = Player.Get();
	return P ? Cast<APlayerController>(P->GetController()) : nullptr;
}

AFPGAircraftPawn* AFPGScenarioDirector::CastPawn(FName CastId) const
{
	if (CastId.IsNone()) { return nullptr; }
	if (CastId == TEXT("CAST_PLAYER")) { return Player.Get(); }
	for (const FActor& A : Actors)
	{
		if (A.CastId == CastId && A.bAlive && A.Pawn.IsValid()) { return A.Pawn.Get(); }
	}
	return nullptr;
}

float AFPGScenarioDirector::SceneTimeLeft() const
{
	if (!bSceneLetterbox) { return 0.f; }
	float T = -LineTime;
	for (const FLine& L : Lines) { T += L.Duration; }
	return FMath::Max(0.f, T);
}

float AFPGScenarioDirector::GetTitleCard() const
{
	if (TitleTime < 0.f) { return 0.f; }
	// 0.8초 밝아짐 · 3초 유지 · 0.8초 사라짐
	if (TitleTime < 0.8f) { return TitleTime / 0.8f; }
	if (TitleTime < 3.8f) { return 1.f; }
	return FMath::Clamp(1.f - (TitleTime - 3.8f) / 0.8f, 0.f, 1.f);
}

void AFPGScenarioDirector::BeginCinema(bool bFromGameplay)
{
	APlayerController* PC = PlayerPC();
	if (!PC) { return; }
	bCinema = true;
	ShotSerial = -1;
	ShotCount = 0;
	if (!CineCam)
	{
		CineCam = GetWorld()->SpawnActor<ACameraActor>(GetActorLocation(), FRotator::ZeroRotator);
		if (CineCam) { CineCam->GetCameraComponent()->bConstrainAspectRatio = false; }
	}
	if (!CineCam) { return; }
	CutShot();
	ShotCount = 0;   // 첫 대사 컷이 원경(설정 샷)이 되도록
	const float Blend = (bTestMode && !bRealTime) ? 0.2f : Tune(this, TEXT("SCN_CINE_BLEND_SEC"), 1.6f);
	if (bFromGameplay)
	{
		PC->SetViewTargetWithBlend(CineCam, Blend, EViewTargetBlendFunction::VTBlend_EaseInOut, 2.f);
	}
	else
	{
		PC->SetViewTarget(CineCam);
		if (PC->PlayerCameraManager && !bTestMode) { PC->PlayerCameraManager->StartCameraFade(1.f, 0.f, 1.2f, FLinearColor::Black, false, false); }
	}
}

void AFPGScenarioDirector::EndCinema(TFunction<void()> OnDone)
{
	bCinema = false;
	Glide = EGlide::None;
	TitleTime = -1.f;
	APlayerController* PC = PlayerPC();
	AFPGAircraftPawn* P = Player.Get();
	const float Blend = (bTestMode && !bRealTime) ? 0.2f : Tune(this, TEXT("SCN_CINE_BLEND_SEC"), 1.6f);
	if (PC && P) { PC->SetViewTargetWithBlend(P, Blend, EViewTargetBlendFunction::VTBlend_EaseInOut, 2.f); }
	if (bRealTime)
	{
		FTimerHandle HS;
		GetWorldTimerManager().SetTimer(HS, FTimerDelegate::CreateWeakLambda(this, [this]() { Shot(TEXT("to_game")); }), Blend * 0.5f, false);
	}
	FTimerHandle H;
	GetWorldTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(this, [Done = MoveTemp(OnDone)]() { if (Done) { Done(); } }), Blend + 0.05f, false);
}

void AFPGScenarioDirector::TickCinema(float DeltaSeconds)
{
	// 막·HUD 는 0.7초에 걸쳐 바뀜
	CinemaAlpha = FMath::FInterpConstantTo(CinemaAlpha, bCinema ? 1.f : 0.f, DeltaSeconds, 1.f / 0.7f);
	if (TitleTime >= 0.f) { TitleTime += DeltaSeconds; }

	// 편대 비행 — 도입: 남은 컷신 시간만큼 뒤에서 출발해 끝날 때 정확히 시작 위치. 성공: 그 자리에서 앞으로
	if (Glide != EGlide::None)
	{
		const float Speed = Tune(this, TEXT("SCN_CINE_GLIDE_MPS"), 70.f) * M;
		float Dist = 0.f;
		if (Glide == EGlide::In) { Dist = -Speed * FMath::Min(SceneTimeLeft(), Tune(this, TEXT("SCN_CINE_GLIDE_MAX_SEC"), 20.f)); }
		else { GlideTime += DeltaSeconds; Dist = Speed * GlideTime; }
		for (const FGlide& G : GlideFrom)
		{
			if (AFPGAircraftPawn* P = G.Pawn.Get()) { P->TeleportAircraft(G.Loc + G.Rot.Vector() * Dist, G.Rot); }
		}
	}

	if (!CineCam || !bCinema) { return; }
	if (Lines.Num() > 0 && bSceneLetterbox && ShotSerial != LineSerial) { CutShot(); }
	ShotTime += DeltaSeconds;
	PlaceShotCamera();
}

void AFPGScenarioDirector::CutShot()
{
	ShotSerial = LineSerial;
	ShotTime = 0.f;
	ShotLen = Lines.Num() > 0 ? FMath::Max(2.f, Lines[0].Duration) : 6.f;
	ShotSeed = FMath::FRand();
	// 화자 기체가 하늘에 있으면 그 기체를, 아니면(사령부·해설) 편대 전체를 비춤
	AFPGAircraftPawn* Speaker = Lines.Num() > 0 ? CastPawn(Lines[0].CastId) : nullptr;
	AFPGAircraftPawn* Target = Speaker ? Speaker : Player.Get();
	ShotTarget = Target;
	// 0 원경 · 1 옆 따라가기 · 2 앞 아래에서 올려다봄 · 3 뒤 위 · 4 위에서 돌기 · 5 조종석 옆 가까이
	static const int32 Establish[] = { 1, 4, 2, 0 };   // 사령부·해설 — 편대장(플레이어) 기체를 여러 각도로
	static const int32 PlayerTalk[] = { 3, 2, 5, 1 };
	static const int32 OtherTalk[] = { 5, 1, 2 };
	if (ShotCount == 0) { ShotKind = 0; }
	else if (!Speaker) { ShotKind = Establish[ShotCount % 4]; }
	else if (Speaker == Player.Get()) { ShotKind = PlayerTalk[ShotCount % 4]; }
	else { ShotKind = OtherTalk[ShotCount % 3]; }
	++ShotCount;
	PlaceShotCamera();
}

void AFPGScenarioDirector::PlaceShotCamera()
{
	AActor* T = ShotTarget.Get();
	if (!T) { T = Player.Get(); }
	if (!T || !CineCam) { return; }
	const FRotator Yaw(0.f, T->GetActorRotation().Yaw, 0.f);
	const FVector F = Yaw.Vector();
	const FVector R = FRotationMatrix(Yaw).GetUnitAxis(EAxis::Y);
	const FVector U = FVector::UpVector;
	const FVector C = T->GetActorLocation();
	const float A = FMath::Clamp(ShotTime / ShotLen, 0.f, 1.f);
	const float Side = ShotSeed < 0.5f ? 1.f : -1.f;   // 샷마다 왼쪽/오른쪽
	auto Off = [&](float f, float r, float u) { return (F * f + R * r * Side + U * u) * M; };
	FVector From, To, Look = C;
	float Fov = 45.f;
	switch (ShotKind)
	{
	case 0: From = Off(45, -60, 12); To = Off(15, -66, 17); Look = C + F * 8.0 * M; Fov = 50.f; break;   // 원경
	case 1: From = Off(-5, 38, 4); To = Off(8, 36, 6); Fov = 38.f; break;                                     // 옆 따라가기
	case 2: From = Off(32, -8, -5); To = Off(26, -6, -3); Fov = 42.f; break;                                   // 앞 아래
	case 3: From = Off(-40, 10, 12); To = Off(-34, 6, 9); Look = C + F * 30.0 * M; Fov = 55.f; break;         // 뒤 위
	case 4:                                                                                                     // 위에서 돌기
	{
		const float Ang = FMath::DegreesToRadians(200.f + 30.f * A) * Side;
		const FVector P = (F * FMath::Cos(Ang) + R * FMath::Sin(Ang)) * 45.0 * M + U * 24.0 * M;
		From = To = P;
		Fov = 50.f;
		break;
	}
	default: From = Off(10, -24, 4); To = Off(5, -23, 4.5f); Fov = 34.f; break;                                 // 조종석 옆
	}
	const float E = A * A * (3.f - 2.f * A);   // 부드럽게
	const FVector Loc = C + FMath::Lerp(From, To, E);
	CineCam->SetActorLocationAndRotation(Loc, (Look - Loc).Rotation());
	CineCam->GetCameraComponent()->SetFieldOfView(Fov);
}

#undef LOCTEXT_NAMESPACE
