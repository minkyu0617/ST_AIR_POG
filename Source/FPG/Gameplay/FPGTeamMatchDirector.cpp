#include "Gameplay/FPGTeamMatchDirector.h"
#include "Gameplay/FPGDroneCarrier.h"

#include "Combat/FPGHealthComponent.h"
#include "Core/FPGActorIterator.h"
#include "Core/Services/FPGDataRegistry.h"
#include "Core/Services/FPGProfileSubsystem.h"
#include "Core/Types/FPGDataRowTypes.h"
#include "Core/Visual/FPGMaterials.h"
#include "Flight/FPGAircraftPawn.h"
#include "Flight/FlightMovementComponent.h"
#include "Gameplay/FPGAllyView.h"
#include "Gameplay/FPGBotPilotComponent.h"
#include "Gameplay/FPGCombatActors.h"
#include "Gameplay/FPGItemRules.h"
#include "Gameplay/FPGLoadoutComponent.h"
#include "Gameplay/FPGMatchFlow.h"
#include "Gameplay/FPGMatchStats.h"
#include "Items/FPGItemVisuals.h"
#include "Net/FPGRoomSubsystem.h"
#include "UI/FPGHUD.h"
#include "World/FPGMapBlockout.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "HAL/IConsoleManager.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "TimerManager.h"
#include "UnrealClient.h"

DEFINE_LOG_CATEGORY_STATIC(LogFPGTeam, Log, All);

#define LOCTEXT_NAMESPACE "FPGTeamMatch"

namespace
{
	constexpr double M = 100.0;

	float Tune(const UObject* Ctx, const TCHAR* Key, float Fallback) { return FPGItems::Combat(Ctx, Key, Fallback); }
}

AFPGTeamMatchDirector::AFPGTeamMatchDirector()
{
	PrimaryActorTick.bCanEverTick = true;
	// 결과 화면이 게임을 멈춰도 시상대 연출이 끝나 있어야 하므로 일시정지 중 틱은 필요 없습니다.
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
}

AFPGTeamMatchDirector* AFPGTeamMatchDirector::Get(UWorld* World)
{
	if (!World) { return nullptr; }
	for (TFPGActorIterator<AFPGTeamMatchDirector> It(World); It; ++It) { return *It; }
	return nullptr;
}

FLinearColor AFPGTeamMatchDirector::GetTeamColor(int32 Team) const
{
	const UFPGDataRegistry* Reg = FPGItems::Registry(this);
	return Reg ? Reg->GetTeamColor(Team) : (Team == 0 ? FPGItemVisuals::Hex(TEXT("E0463A")) : FPGItemVisuals::Hex(TEXT("2F7BE0")));
}

FText AFPGTeamMatchDirector::GetTeamName(int32 Team) const
{
	const UFPGDataRegistry* Reg = FPGItems::Registry(this);
	const FString L = Reg ? Reg->GetTeamLabel(Team) : FString();
	return FText::FromString(!L.IsEmpty() ? L : (Team == 0 ? FString(TEXT("RED")) : FString(TEXT("BLUE"))));
}

// ─────────────────────────────────────────────────────────────
// 시작
// ─────────────────────────────────────────────────────────────

void AFPGTeamMatchDirector::StartMatch(AFPGAircraftPawn* InPlayer, bool bTest)
{
	UWorld* World = GetWorld();
	if (!World || !InPlayer || !HasAuthority()) { return; }
	Player = InPlayer;
	bTestMode = bTest;

	if (const UFPGDataRegistry* Reg = FPGItems::Registry(this))
	{
		if (const FFPGModeRow* Mode = Reg->FindMode(FPGTeamBattle::ModeId()))
		{
			RoundTime = Mode->TimeLimitSec > 0.f ? Mode->TimeLimitSec : 600.f;
			IntermissionSec = Mode->IntermissionSec > 0.f ? Mode->IntermissionSec : 15.f;
			CountdownSec = Mode->CountdownSec;
			TeamSize = Mode->TeamSize > 0 ? Mode->TeamSize : 5;
			StartItemCount = Mode->StartItemCount > 0 ? Mode->StartItemCount : 2;
			Series.RoundsToWin = Mode->RoundsToWin > 0 ? Mode->RoundsToWin : 4;
			Series.MaxRounds = Mode->MaxRounds > 0 ? Mode->MaxRounds : 7;
		}
	}
	if (bTest)
	{
		// 자동 테스트 — 판을 짧게 (명령줄 -FPGRoundTime=40)
		FParse::Value(FCommandLine::Get(), TEXT("FPGRoundTime="), RoundTime);
		FParse::Value(FCommandLine::Get(), TEXT("FPGRoundsToWin="), Series.RoundsToWin);
		IntermissionSec = FMath::Min(IntermissionSec, 5.f);
	}

	// 홈 화면 팀전 출격 (D-68) — 방이 없으면 출격 화면에서 고른 팀 인원·내 역할로 아군·적 봇을 채웁니다.
	//   `?FPGTeamSize=3?FPGTeamRole=ROLE_VANGUARD` (자동 테스트는 명령줄 -FPGTeamSize= · -FPGTeamRole=).
	{
		const UFPGRoomSubsystem* Room = UFPGRoomSubsystem::Get(this);
		const bool bRoom = Room && Room->IsInRoom() && Room->GetState().ModeId == FPGTeamBattle::ModeId();
		if (!bRoom)
		{
			const AGameModeBase* GM = World->GetAuthGameMode();
			const FString Opt = GM ? GM->OptionsString : FString();
			int32 Size = UGameplayStatics::GetIntOption(Opt, TEXT("FPGTeamSize"), 0);
			FString RoleOpt = UGameplayStatics::ParseOption(Opt, TEXT("FPGTeamRole"));
			FParse::Value(FCommandLine::Get(), TEXT("FPGTeamSize="), Size);
			FParse::Value(FCommandLine::Get(), TEXT("FPGTeamRole="), RoleOpt);
			if (Size > 0) { TeamSize = FMath::Clamp(Size, 1, TeamSize); }
			const UFPGDataRegistry* Reg = FPGItems::Registry(this);
			if (!RoleOpt.IsEmpty() && Reg && Reg->FindTeamRole(FName(*RoleOpt))) { PlayerRoleRequest = FName(*RoleOpt); }
		}
	}

	// 관전자 (D-62) — 방 관전석에 앉았거나 자동 테스트 -FPGSpectate
	if (const UFPGRoomSubsystem* Room = UFPGRoomSubsystem::Get(this); Room && Room->IsInRoom() && Room->GetState().ModeId == FPGTeamBattle::ModeId())
	{
		bSpectator = Room->IsLocalSpectator();
		SpectatorCount = Room->GetState().Spectators.Num();
	}
	if (bTest && FParse::Param(FCommandLine::Get(), TEXT("FPGSpectate"))) { bSpectator = true; SpectatorCount = FMath::Max(SpectatorCount, 1); }
	if (bSpectator) { ParkSpectatorPawn(InPlayer); }

	for (TFPGActorIterator<AFPGMapBlockout> It(World); It; ++It) { MapId = It->GetMapId().ToString(); break; }
	MatchStart = World->GetTimeSeconds();
	ResolveBases();
	BuildMembers(InPlayer);
	BuildBaseVisuals();
	// 아군 시점 창 (D-63) — 관전자는 이미 두 팀을 돌려 보므로 필요 없음
	if (!bSpectator && !AllyView.IsValid())
	{
		FActorSpawnParameters SP;
		SP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AllyView = World->SpawnActor<AFPGAllyView>(FVector::ZeroVector, FRotator::ZeroRotator, SP);
	}
	if (APlayerController* PC = Cast<APlayerController>(InPlayer->GetController()))
	{
		if (AFPGHUD* Hud = Cast<AFPGHUD>(PC->GetHUD())) { Hud->ShowTeamHud(); }
	}
	UE_LOG(LogFPGTeam, Display, TEXT("팀전 시작 — %s · %d:%d · %d판 %d선승 · 판당 %.0f초 · 거점 %s / %s%s"), *MapId, TeamSize, TeamSize,
		Series.MaxRounds, Series.RoundsToWin, RoundTime, *Bases[0].Label, *Bases[1].Label, bSpectator ? TEXT(" · 관전") : TEXT(""));
	BeginRound();
}

void AFPGTeamMatchDirector::ResolveBases()
{
	AFPGMapBlockout* Map = nullptr;
	for (TFPGActorIterator<AFPGMapBlockout> It(GetWorld()); It; ++It) { Map = *It; break; }
	TArray<AFPGMapBlockout::FTeamBase> Found;
	if (Map && Map->GetTeamBases(Found))
	{
		for (const AFPGMapBlockout::FTeamBase& B : Found)
		{
			const int32 T = FMath::Clamp(B.Team, 0, 1);
			Bases[T].Center = B.Center;
			Bases[T].Radius = B.Radius;
			Bases[T].HalfHeight = B.HalfHeight;
			Bases[T].Label = B.Label;
		}
		return;
	}
	// 거점 데이터가 없는 맵 — 공역 양 끝 (경고만 남기고 진행)
	FVector C = Map ? Map->GetMapCenter() : FVector::ZeroVector;
	double R = 5000.0 * M;
	if (Map && !Map->GetBoundary(C, R)) { R = FMath::Min(Map->GetMapHalfExtent().X, Map->GetMapHalfExtent().Y); }
	UE_LOG(LogFPGTeam, Warning, TEXT("맵 %s 에 TeamBase 가 없어 공역 양 끝을 거점으로 씁니다 (DT_MapLayout)"), *MapId);
	Bases[0].Center = FVector(C.X - R * 0.6, C.Y, 500.0 * M);
	Bases[1].Center = FVector(C.X + R * 0.6, C.Y, 500.0 * M);
	Bases[0].Label = TEXT("West");
	Bases[1].Label = TEXT("East");
}

void AFPGTeamMatchDirector::BuildMembers(AFPGAircraftPawn* InPlayer)
{
	const UFPGDataRegistry* Reg = FPGItems::Registry(this);
	const UFPGProfileSubsystem* Prof = UFPGProfileSubsystem::Get(this);
	const UFPGRoomSubsystem* Room = UFPGRoomSubsystem::Get(this);

	// 참가자 목록 — 방(오프라인 방)이 있으면 그대로, 없으면 사람 1 + 봇으로 채움
	struct FSeat { FString Name; FName Pilot; FName Aircraft; TArray<FName> Items; int32 Team; bool bPlayer; FString Emblem; FString Tag; FName Role; };
	TArray<FSeat> Seats;
	if (Room && Room->IsInRoom() && Room->GetState().ModeId == FPGTeamBattle::ModeId())
	{
		for (const FFPGRoomPlayer& P : Room->GetState().Players)
		{
			Seats.Add({ P.Nickname, P.PilotId, P.AircraftId, P.Items, FMath::Clamp(P.Team, 0, 1), P.Id == Room->GetLocalId(), P.EmblemCode, P.SquadronTag, P.RoleId });
		}
	}
	if (!bSpectator && !Seats.ContainsByPredicate([](const FSeat& S) { return S.bPlayer; }))
	{
		Seats.Insert({ Prof ? Prof->GetProfile()->PilotName : FString(TEXT("PILOT")), Prof ? Prof->GetProfile()->PilotId : FName(TEXT("PILOT_VEGA")),
			InPlayer->GetAircraftId(), {}, 0, true, FString(), FString(), PlayerRoleRequest }, 0);
	}
	// 빈자리 봇 (테스트·방 없이 실행)
	FRandomStream Rng(4242);
	TArray<FName> Aircraft, Pilots, Pool;
	if (Reg)
	{
		for (const FName& Id : Reg->GetAircraftIds()) { if (const FFPGAircraftRow* Row = Reg->FindAircraft(Id); Row && Row->Tier != TEXT("Premium")) { Aircraft.Add(Id); } }
		Pilots = Reg->GetPilotIds();
		Pool = FPGTeamBattle::SelectableItems(*Reg);
	}
	int32 Serial = 0;
	auto CountTeam = [&Seats](int32 T) { int32 N = 0; for (const FSeat& S : Seats) { N += S.Team == T ? 1 : 0; } return N; };
	while (Seats.Num() < TeamSize * 2)
	{
		FSeat S;
		S.Name = FString::Printf(TEXT("BOT-%d"), ++Serial + 100);
		S.Team = CountTeam(0) <= CountTeam(1) ? 0 : 1;
		S.bPlayer = false;
		S.Aircraft = Aircraft.Num() ? Aircraft[Rng.RandRange(0, Aircraft.Num() - 1)] : FName(TEXT("AIRCRAFT_FALCON"));
		S.Pilot = Pilots.Num() ? Pilots[Rng.RandRange(0, Pilots.Num() - 1)] : FName(TEXT("PILOT_VEGA"));
		TArray<FName> P2 = Pool;
		while (S.Items.Num() < StartItemCount && P2.Num()) { const FName I = P2[Rng.RandRange(0, P2.Num() - 1)]; S.Items.Add(I); P2.Remove(I); }
		Seats.Add(S);
	}
	// 시험용 (D-78) — `-FPGTeamHive` (run_match.ps1 -Team -Hive): 팀마다 첫 봇 한 기를 드론 운용기 HIVE 로
	if (FParse::Param(FCommandLine::Get(), TEXT("FPGTeamHive")) && Reg && Reg->FindAircraft(TEXT("AIRCRAFT_HIVE")))
	{
		bool bDone[2] = { false, false };
		for (FSeat& S : Seats)
		{
			if (!S.bPlayer && !bDone[S.Team]) { S.Aircraft = TEXT("AIRCRAFT_HIVE"); bDone[S.Team] = true; }
		}
	}

	// 역할 (D-40) — 팀마다 역할당 1명. 방에서 고르지 않은 자리(테스트·빈자리 봇)는 남은 역할을 차례로 채웁니다.
	const TArray<FName> RoleIds = Reg ? Reg->GetTeamRoleIds() : TArray<FName>();
	bRoles = RoleIds.Num() > 0;
	if (bRoles)
	{
		for (int32 T = 0; T < FPGTeamBattle::NumTeams; ++T)
		{
			TArray<FName> Free = RoleIds;
			for (FSeat& S : Seats) { if (S.Team == T && Free.Contains(S.Role)) { Free.Remove(S.Role); } else if (S.Team == T) { S.Role = NAME_None; } }
			// 인원이 역할 수보다 적은 팀 (홈 화면 2:2·3:3 등, D-68) — 골인할 수 있는 역할(뱅가드)을 봇에게 먼저 줘서
			// 거점 골인 승리가 사라지지 않게 합니다. 자동 역할인 사람은 남은 역할을 받습니다. 5:5 는 예전 순서 그대로.
			if (CountTeam(T) < RoleIds.Num())
			{
				Free.StableSort([Reg](const FName& A, const FName& B)
				{
					const FFPGTeamRoleRow* RA = Reg->FindTeamRole(A);
					const FFPGTeamRoleRow* RB = Reg->FindTeamRole(B);
					return (RA && RA->CanCapture) && !(RB && RB->CanCapture);
				});
				for (FSeat& S : Seats) { if (S.Team == T && !S.bPlayer && S.Role.IsNone() && Free.Num()) { S.Role = Free[0]; Free.RemoveAt(0); } }
			}
			for (FSeat& S : Seats) { if (S.Team == T && S.Role.IsNone() && Free.Num()) { S.Role = Free[0]; Free.RemoveAt(0); } }
		}
	}

	UWorld* World = GetWorld();
	TArray<int32> PerTeam = { 0, 0 };
	for (const FSeat& S : Seats)
	{
		FMember& Mb = Members.AddDefaulted_GetRef();
		// 프로필 콜사인이 비어 있으면 태그가 "None" 이 되어 킬 피드에 그대로 찍힙니다
		Mb.Name = S.Name.IsEmpty() ? FString(S.bPlayer ? TEXT("PILOT") : TEXT("BOT")) : S.Name;
		Mb.PilotId = S.Pilot.IsNone() ? FName(TEXT("PILOT_VEGA")) : S.Pilot;
		Mb.AircraftId = S.Aircraft.IsNone() ? FName(TEXT("AIRCRAFT_FALCON")) : S.Aircraft;
		Mb.Team = S.Team;
		Mb.bPlayer = S.bPlayer;
		Mb.Items = (Reg && FPGTeamBattle::IsValidItemSet(*Reg, S.Items, StartItemCount)) ? S.Items : (Reg ? FPGTeamBattle::DefaultItems(*Reg, StartItemCount) : TArray<FName>());
		if (S.bPlayer && Prof) { Mb.Outfit = Prof->GetOutfit(Mb.PilotId); }
		ApplyRole(Mb, S.Role);
		const int32 MyIndex = Members.Num() - 1;

		FVector Loc; FRotator Rot;
		SpawnTransform(S.Team, PerTeam[S.Team]++, TeamSize, Loc, Rot);
		AFPGAircraftPawn* Pawn = nullptr;
		if (S.bPlayer)
		{
			Pawn = InPlayer;
			PlayerIndex = MyIndex;
			Pawn->Tags.Insert(FName(*Mb.Name), 0);
			Pawn->Tags.AddUnique(TEXT("PLAYER"));
			if (bTestMode) { Pawn->SetAutopilot(true); }
		}
		else
		{
			const FTransform Xf(Rot, Loc);
			Pawn = World->SpawnActorDeferred<AFPGAircraftPawn>(AFPGAircraftPawn::StaticClass(), Xf, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
			if (!Pawn) { continue; }
			Pawn->ConfigureAsBot(Mb.Name, GetTeamColor(S.Team));
			UGameplayStatics::FinishSpawningActor(Pawn, Xf);
		}
		Pawn->ChangeAircraft(Mb.AircraftId);
		Pawn->SetInsignia(S.Emblem, S.Team, S.Tag);
		Mb.Pawn = Pawn;
		TWeakObjectPtr<AFPGTeamMatchDirector> WeakThis(this);
		if (UFPGHealthComponent* H = Pawn->GetHealth())
		{
			H->OnDeath.AddWeakLambda(this, [WeakThis, MyIndex](AActor* Killer)
			{
				if (WeakThis.IsValid()) { WeakThis->HandleDeath(MyIndex, Killer); }
			});
		}
	}
	AssignRoles();
}

void AFPGTeamMatchDirector::ApplyRole(FMember& Mb, FName RoleId)
{
	const UFPGDataRegistry* Reg = FPGItems::Registry(this);
	const FFPGTeamRoleRow* Row = (Reg && !RoleId.IsNone()) ? Reg->FindTeamRole(RoleId) : nullptr;
	Mb.RoleId = Row ? RoleId : NAME_None;
	if (!Row)
	{
		// 역할 표가 없으면 D-37 규칙 그대로 — 누구나 골인, 스텔스 없음, 탐지 무제한
		Mb.DetectRangeCm = 1.0e9f; Mb.Stealth = 0; Mb.bSeesPartialStealth = false; Mb.RevealNearEnemyBaseCm = 0.f; Mb.bCanCapture = true; Mb.RoleItem = NAME_None;
		return;
	}
	Mb.DetectRangeCm = Row->DetectRangeM * float(M);
	Mb.Stealth = Row->Stealth == TEXT("Full") ? 2 : (Row->Stealth == TEXT("Partial") ? 1 : 0);
	Mb.bSeesPartialStealth = Row->SeesPartialStealth;
	Mb.RevealNearEnemyBaseCm = Row->RevealNearEnemyBaseM * float(M);
	Mb.bCanCapture = Row->CanCapture;
	Mb.RoleItem = Row->RoleItem;
}

void AFPGTeamMatchDirector::AssignRoles()
{
	// 봇 공격조 — 골인할 수 있는 역할(선봉)은 늘 공격, 나머지는 TEAM_BOT_ATTACKERS 명까지 판마다 돌아가며 호위
	const int32 Attackers = FMath::Clamp(FMath::RoundToInt(Tune(this, TEXT("TEAM_BOT_ATTACKERS"), 3.f)), 0, TeamSize);
	TArray<int32> Seen = { 0, 0 };
	for (FMember& Mb : Members)
	{
		const int32 k = Seen[Mb.Team]++;
		Mb.bAttacker = bRoles ? (Mb.bCanCapture || ((k + Series.RoundsPlayed) % TeamSize) < Attackers - 1)
			: ((k + Series.RoundsPlayed) % TeamSize) < Attackers;
	}
}

bool AFPGTeamMatchDirector::IsMemberVisibleTo(int32 Team, int32 MemberIndex) const
{
	if (Team < 0 || Team >= FPGTeamBattle::NumTeams) { return true; }
	if (!Members.IsValidIndex(MemberIndex) || Members[MemberIndex].Team == Team) { return true; }
	return Visible[Team].IsValidIndex(MemberIndex) ? Visible[Team][MemberIndex] : true;
}

bool AFPGTeamMatchDirector::IsVisibleToTeam(const UObject* WorldContext, int32 Team, const AActor* Target)
{
	UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	const AFPGTeamMatchDirector* D = Get(World);
	if (!D || !D->bRoles) { return true; }
	return D->IsMemberVisibleTo(Team, D->IndexOf(Target));
}

void AFPGTeamMatchDirector::UpdateVisibility()
{
	// 탐지 (D-40)
	//   일반: 우리 팀 살아 있는 기체 중 하나라도 자기 DetectRange 안에 적이 있으면 팀 전체가 봄.
	//   Partial(선봉): 일반 탐지에 안 잡힘 — 우리 정찰기(SeesPartialStealth) 범위 안이거나 우리 거점 RevealNearEnemyBase 안이면 드러남.
	//   Full(암살): 어떤 탐지에도 안 잡힘.
	const double IdentifyCm = Tune(this, TEXT("TEAM_MARK_IDENTIFY_M"), 2000.f) * M;
	for (int32 T = 0; T < FPGTeamBattle::NumTeams; ++T)
	{
		TArray<FPGTeamBattle::FDetectObserver> Obs;
		for (const FMember& O : Members)
		{
			const AFPGAircraftPawn* OP = O.Pawn.Get();
			if (O.Team == T && O.bAlive && OP) { Obs.Add({ OP->GetActorLocation(), O.DetectRangeCm, O.bSeesPartialStealth }); }
		}
		Visible[T].Init(false, Members.Num());
		Identified[T].Init(false, Members.Num());
		InSight[T].Init(false, Members.Num());
		for (int32 i = 0; i < Members.Num(); ++i)
		{
			const FMember& E = Members[i];
			const AFPGAircraftPawn* EP = E.Pawn.Get();
			if (E.Team == T || !EP || !E.bAlive) { Visible[T][i] = E.Team == T; continue; }
			Visible[T][i] = FPGTeamBattle::CanTeamDetect({ EP->GetActorLocation(), E.Stealth, E.RevealNearEnemyBaseCm }, Obs, Bases[T].Center);
			// 드론 정찰 (D-76) — 우리 팀 드론 둘레의 적은 드러남. 부분 스텔스(선봉)도 보이고, 완전 스텔스(암살)는 그대로 안 보임.
			if (!Visible[T][i] && E.Stealth < 2 && UFPGDroneCarrierComponent::IsSpottedForTeam(GetWorld(), T, EP)) { Visible[T][i] = true; }
			if (!Visible[T][i]) { continue; }
			// 역할 식별 (D-70) — 가장 가까운 우리 편이 식별 거리 안이면 역할을, 가린 것이 없으면 방향까지 압니다
			const AFPGAircraftPawn* Near = nullptr;
			double Best = FMath::Square(IdentifyCm);
			for (const FMember& O : Members)
			{
				const AFPGAircraftPawn* OP = O.Pawn.Get();
				if (O.Team != T || !O.bAlive || !OP) { continue; }
				const double D2 = FVector::DistSquared(OP->GetActorLocation(), EP->GetActorLocation());
				if (D2 < Best) { Best = D2; Near = OP; }
			}
			if (!Near) { continue; }
			Identified[T][i] = true;
			FCollisionQueryParams Q(SCENE_QUERY_STAT(FPGMarkSight), false, Near);
			Q.AddIgnoredActor(EP);
			InSight[T][i] = !GetWorld()->LineTraceTestByChannel(Near->GetActorLocation(), EP->GetActorLocation(), ECC_Visibility, Q);
		}
	}
}

void AFPGTeamMatchDirector::UpdateNameTags()
{
	// 내 팀 레이더에 안 잡힌 적은 이름표를 숨깁니다 (기체 자체는 눈으로 보임 — 스텔스는 레이더 스텔스).
	// 관전자는 두 팀 모두 봅니다 (스텔스 숨김은 선수 화면에만, D-62).
	const int32 MyTeam = GetPlayerTeam();
	for (int32 i = 0; i < Members.Num(); ++i)
	{
		if (AFPGAircraftPawn* P = Members[i].Pawn.Get()) { P->SetNameTagVisible(bSpectator || IsMemberVisibleTo(MyTeam, i)); }
	}
}

void AFPGTeamMatchDirector::SpawnTransform(int32 Team, int32 Slot, int32 TeamCount, FVector& OutLoc, FRotator& OutRot) const
{
	const FVector Own = Bases[Team].Center;
	const FVector Enemy = Bases[1 - Team].Center;
	FVector Dir = (Enemy - Own).GetSafeNormal2D();
	if (Dir.IsNearlyZero()) { Dir = FVector::ForwardVector; }
	const FVector Right = FVector::CrossProduct(FVector::UpVector, Dir).GetSafeNormal();
	const double Back = Tune(this, TEXT("TEAM_SPAWN_BACK_M"), 900.f) * M;
	const double Spacing = Tune(this, TEXT("TEAM_SPAWN_SPACING_M"), 140.f) * M;
	const double Alt = Tune(this, TEXT("TEAM_SPAWN_ALT_M"), 250.f) * M;
	const double Off = (Slot - (TeamCount - 1) * 0.5) * Spacing;
	// 가운데가 앞으로 나온 V 편대
	OutLoc = Own - Dir * (Back + FMath::Abs(Off) * 0.5) + Right * Off + FVector(0, 0, Alt);
	OutRot = FRotator(0.f, Dir.Rotation().Yaw, 0.f);
}

void AFPGTeamMatchDirector::BuildBaseVisuals()
{
	UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	UStaticMesh* Cyl = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	if (!Sphere || !Cyl) { return; }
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
		if (Mat) { C->SetMaterial(0, Mat); }
		StageParts.Add(C);
		return C;
	};
	for (int32 T = 0; T < FPGTeamBattle::NumTeams; ++T)
	{
		const FBase& B = Bases[T];
		const FLinearColor Col = GetTeamColor(T);
		UMaterialInstanceDynamic* Glow = FPGMaterials::Make(this, FPGMaterials::EKind::Glow, Col * 6.f);
		UMaterialInstanceDynamic* Faint = FPGMaterials::Make(this, FPGMaterials::EKind::Glow, Col * 1.5f);
		UMaterialInstanceDynamic* Beam = FPGMaterials::Make(this, FPGMaterials::EKind::Glass, FLinearColor(Col.R, Col.G, Col.B, 0.22f));
		// 골인 링 — 판정 반경 그대로, 위아래 두께 표시는 옅은 링
		const int32 N = 48;
		for (int32 i = 0; i < N; ++i)
		{
			const double A = 2.0 * PI * i / N;
			const FVector P = B.Center + FVector(FMath::Cos(A), FMath::Sin(A), 0.0) * B.Radius;
			Add(Sphere, P, FVector(14.0 * M / 50.0), Glow);
			if (i % 3 == 0)
			{
				Add(Sphere, P + FVector(0, 0, B.HalfHeight), FVector(6.0 * M / 50.0), Faint);
				Add(Sphere, P - FVector(0, 0, B.HalfHeight), FVector(6.0 * M / 50.0), Faint);
			}
		}
		// 빛기둥 — 멀리서도 거점 방향이 보이게 (지면 ~ 링 위 1 km)
		const double Top = B.Center.Z + 1000.0 * M;
		Add(Cyl, FVector(B.Center.X, B.Center.Y, Top * 0.5), FVector(60.0 * M / 100.0, 60.0 * M / 100.0, Top / 100.0), Beam);
	}
}

// ─────────────────────────────────────────────────────────────
// 판 진행
// ─────────────────────────────────────────────────────────────

void AFPGTeamMatchDirector::ApplyItems(FMember& Mb)
{
	AFPGAircraftPawn* P = Mb.Pawn.Get();
	UFPGLoadoutComponent* L = P ? P->GetLoadout() : nullptr;
	if (!L) { return; }
	L->ResetForRespawn();
	// 팀전은 아이템 2칸 + 역할 무기(슬롯 3) — 아이템 칸이 3인 기체도 2칸으로 (D-40)
	if (bRoles) { L->SetItemSlotCount(StartItemCount); }
	for (const FName& Id : Mb.Items) { L->GiveItem(Id, /*bConvertIfFull=*/false); }
	if (bRoles) { L->SetRoleItem(Mb.RoleItem); }
	L->SelectSlot(1);
}

void AFPGTeamMatchDirector::BeginRound()
{
	UWorld* World = GetWorld();
	if (!World) { return; }
	AssignRoles();
	TArray<int32> PerTeam = { 0, 0 };
	for (FMember& Mb : Members)
	{
		AFPGAircraftPawn* P = Mb.Pawn.Get();
		if (!P) { continue; }
		FVector Loc; FRotator Rot;
		SpawnTransform(Mb.Team, PerTeam[Mb.Team]++, TeamSize, Loc, Rot);
		P->RespawnAt(Loc, Rot);
		P->SetPreMatchHold(true);
		Mb.bAlive = true;
		Mb.LastLocation = Loc;
		Mb.WarnSince = -1.f;
		ApplyItems(Mb);
		if (UFPGBotPilotComponent* Bot = P->GetBotPilot())
		{
			const int32 Target = Mb.bAttacker ? 1 - Mb.Team : Mb.Team;
			Bot->SetObjective(Bases[Target].Center, Bases[Target].Radius, Mb.bAttacker);
			Bot->SetObjectiveRunner(bRoles && Mb.bCanCapture);
		}
	}
	if (!bSpectator) { SpectateTarget.Reset(); }
	CloseAllyView();
	ViewPlayer();

	Phase = EPhase::Countdown;
	PhaseStart = World->GetTimeSeconds();
	const FText Sub = FText::Format(LOCTEXT("RoundSub", "{0}판 · {1} {2} : {3} {4} — 상대 거점에 골인하거나 전멸시키세요"),
		FText::AsNumber(Series.GetRoundNumber()), GetTeamName(0), FText::AsNumber(Series.Wins[0]), FText::AsNumber(Series.Wins[1]), GetTeamName(1));
	UFPGMatchFlowSubsystem* Flow = UFPGMatchFlowSubsystem::Get(this);
	if (Flow && CountdownSec > 0.f && !bTestMode)
	{
		Flow->BeginCountdown(CountdownSec, Sub, [WeakThis = TWeakObjectPtr<AFPGTeamMatchDirector>(this)]() { if (WeakThis.IsValid()) { WeakThis->Go(); } });
		return;
	}
	if (Flow) { Flow->MarkPlaying(); }
	Go();
}

void AFPGTeamMatchDirector::Go()
{
	for (FMember& Mb : Members) { if (AFPGAircraftPawn* P = Mb.Pawn.Get()) { P->SetPreMatchHold(false); } }
	Phase = EPhase::Round;
	PhaseStart = GetWorld()->GetTimeSeconds();
	PhaseEnd = PhaseStart + RoundTime;
	if (UFPGMatchStats* S = UFPGMatchStats::Get(this))
	{
		S->Record(EFPGMatchEvent::Info, nullptr, nullptr, NAME_None, 0.f,
			FString::Printf(TEXT("%d판 시작 — %s %d : %d %s"), Series.GetRoundNumber(), *GetTeamName(0).ToString(), Series.Wins[0], Series.Wins[1], *GetTeamName(1).ToString()));
	}
}

float AFPGTeamMatchDirector::GetPhaseRemaining() const
{
	const UWorld* World = GetWorld();
	if (!World) { return 0.f; }
	if (Phase == EPhase::Round || Phase == EPhase::Intermission) { return FMath::Max(0.f, PhaseEnd - World->GetTimeSeconds()); }
	if (Phase == EPhase::Countdown) { return RoundTime; }
	return 0.f;
}

int32 AFPGTeamMatchDirector::CountAlive(int32 Team) const
{
	int32 N = 0;
	for (const FMember& Mb : Members) { N += (Mb.Team == Team && Mb.bAlive) ? 1 : 0; }
	return N;
}

int32 AFPGTeamMatchDirector::GetSpectateIndex() const
{
	return IndexOf(SpectateTarget.Get());
}

int32 AFPGTeamMatchDirector::IndexOf(const AActor* Pawn) const
{
	if (!Pawn) { return INDEX_NONE; }
	return Members.IndexOfByPredicate([Pawn](const FMember& Mb) { return Mb.Pawn.Get() == Pawn; });
}

bool AFPGTeamMatchDirector::GetBase(int32 Team, FVector& OutCenter, double& OutRadius, FString& OutLabel) const
{
	if (Team < 0 || Team >= FPGTeamBattle::NumTeams) { return false; }
	OutCenter = Bases[Team].Center;
	OutRadius = Bases[Team].Radius;
	OutLabel = Bases[Team].Label;
	return true;
}

void AFPGTeamMatchDirector::HandleDeath(int32 VictimIndex, AActor* Killer)
{
	if (!Members.IsValidIndex(VictimIndex) || Phase != EPhase::Round) { return; }
	FMember& V = Members[VictimIndex];
	if (!V.bAlive) { return; }
	AFPGAircraftPawn* VP = V.Pawn.Get();
	V.bAlive = false;
	V.Stats.Deaths++;

	UFPGLoadoutComponent* VL = VP ? VP->GetLoadout() : nullptr;
	AActor* KillerActor = (VL && VL->LastHitBy.IsValid()) ? VL->LastHitBy.Get() : Killer;
	const int32 K = IndexOf(KillerActor);
	const float Now = GetWorld()->GetTimeSeconds();
	if (Members.IsValidIndex(K) && K != VictimIndex && Members[K].Team != V.Team)
	{
		FMember& KM = Members[K];
		KM.Stats.Kills++;
		// 우리 거점 근처에서의 처치 = 방어 (TEAM_DEFENSE_RADIUS_M)
		if (AFPGAircraftPawn* KP = KM.Pawn.Get())
		{
			const double R = Tune(this, TEXT("TEAM_DEFENSE_RADIUS_M"), 1500.f) * M;
			if (FVector::Dist2D(KP->GetActorLocation(), Bases[KM.Team].Center) <= R) { KM.Stats.DefenseKills++; }
		}
	}
	// 도움 — 경기 기록(UFPGMatchStats)이 격추 사건을 받으며 정하고 Assist 사건으로 남깁니다 (D-73, ASSIST_WINDOW_SEC).
	//        ProcessStatEvents 가 그 사건을 읽어 Stats.Assists 에 더합니다 — 킬 피드·스코어보드와 같은 값.
	if (bTestMode && KillShotAt <= 0.f && Members.IsValidIndex(K)) { KillShotAt = Now + 0.6f; }   // 자동 촬영 — 첫 격추 직후 킬 피드

	if (UFPGMatchStats* S = UFPGMatchStats::Get(this))
	{
		const FName Weapon = VL ? VL->LastHitItem : NAME_None;
		const FString WeaponName = Weapon.IsNone() ? FString(TEXT("충돌")) : FPGItemVisuals::GetDisplayName(Weapon).ToString();
		S->Record(EFPGMatchEvent::Kill, Members.IsValidIndex(K) ? Members[K].Pawn.Get() : nullptr, VP, Weapon, 0.f,
			Members.IsValidIndex(K) ? FString::Printf(TEXT("%s ▸ %s  [%s]"), *Members[K].Name, *V.Name, *WeaponName) : FString::Printf(TEXT("%s 추락"), *V.Name));
	}
	if (VP)
	{
		AFPGFx::BlastAircraft(VP);   // 격추 폭발 (D-67) — 불덩이·검은 연기·불타는 파편
		VP->SetActorHiddenInGame(true);
		VP->SetActorEnableCollision(false);
	}
	if (V.bPlayer)
	{
		// 작은 창으로 보던 아군이 있으면 그 아군을 화면 전체로 이어서 봅니다 (D-63)
		AFPGAllyView* AV = AllyView.Get();
		AFPGAircraftPawn* Watched = AV && AV->IsShowing() && !AV->IsTargetDown() ? AV->GetTarget() : nullptr;
		const int32 Wi = IndexOf(Watched);
		CloseAllyView();
		if (Members.IsValidIndex(Wi) && Members[Wi].bAlive) { SetSpectateTarget(Watched, 0.6f); }
		UpdateSpectate();
	}
}

void AFPGTeamMatchDirector::UpdateSpectate()
{
	// 관전자 (D-62) — 보던 기체가 격추되면 같은 팀 다음 기체로, 그 팀이 전멸했으면 상대 팀으로
	if (bSpectator)
	{
		const int32 Cur = IndexOf(SpectateTarget.Get());
		if (Members.IsValidIndex(Cur) && Members[Cur].bAlive) { return; }
		const int32 PrefTeam = Members.IsValidIndex(Cur) ? Members[Cur].Team : 0;
		AFPGAircraftPawn* Next = nullptr;
		for (int32 Pass = 0; Pass < 2 && !Next; ++Pass)
		{
			for (int32 k = 0; k < Members.Num(); ++k)
			{
				const FMember& Mb = Members[(FMath::Max(Cur, 0) + 1 + k) % Members.Num()];
				if (Mb.bAlive && Mb.Pawn.IsValid() && (Pass == 1 || Mb.Team == PrefTeam)) { Next = Mb.Pawn.Get(); break; }
			}
		}
		// 판 사이(모두 격추된 팀이 있을 때)에는 마지막 장면을 그대로 둡니다
		if (Next) { SetSpectateTarget(Next, 0.6f); }
		return;
	}
	// 리스폰이 없으니 격추되면 살아 있는 아군 시점으로 (다음 판에 내 기체로 돌아옴)
	if (!Members.IsValidIndex(PlayerIndex) || Members[PlayerIndex].bAlive) { return; }
	AFPGAircraftPawn* Cur = SpectateTarget.Get();
	const int32 CurIdx = IndexOf(Cur);
	if (Members.IsValidIndex(CurIdx) && Members[CurIdx].bAlive) { return; }
	SpectateTarget.Reset();
	for (const FMember& Mb : Members)
	{
		if (Mb.Team == Members[PlayerIndex].Team && Mb.bAlive && Mb.Pawn.IsValid()) { SpectateTarget = Mb.Pawn; break; }
	}
	APlayerController* PC = Player.IsValid() ? Cast<APlayerController>(Player->GetController()) : nullptr;
	if (PC && SpectateTarget.IsValid()) { PC->SetViewTargetWithBlend(SpectateTarget.Get(), 0.6f); }
}

void AFPGTeamMatchDirector::SetSpectateTarget(AFPGAircraftPawn* Target, float Blend)
{
	if (!Target) { return; }
	SpectateTarget = Target;
	APlayerController* PC = Player.IsValid() ? Cast<APlayerController>(Player->GetController()) : nullptr;
	if (!PC) { return; }
	if (Blend > 0.f) { PC->SetViewTargetWithBlend(Target, Blend); }
	else { PC->SetViewTarget(Target); }
}

void AFPGTeamMatchDirector::CycleSpectate(int32 Step, bool bSwitchTeam)
{
	if (!bSpectator || Members.Num() == 0) { return; }
	const int32 Cur = IndexOf(SpectateTarget.Get());
	const int32 CurTeam = Members.IsValidIndex(Cur) ? Members[Cur].Team : 0;
	const int32 N = Members.Num();
	const int32 Dir = Step < 0 ? -1 : 1;
	for (int32 k = 1; k <= N; ++k)
	{
		const int32 i = ((FMath::Max(Cur, 0) + Dir * k) % N + N) % N;
		const FMember& Mb = Members[i];
		if (!Mb.bAlive || !Mb.Pawn.IsValid()) { continue; }
		if (bSwitchTeam && Mb.Team == CurTeam) { continue; }
		SetSpectateTarget(Mb.Pawn.Get(), 0.35f);
		return;
	}
}

void AFPGTeamMatchDirector::HandleSpectatorInput()
{
	// 관전 조작 (D-62) — 기체는 정지 상태라 비행 키가 비어 있습니다. UX 키 배치(밸런스 아님).
	APlayerController* PC = Player.IsValid() ? Cast<APlayerController>(Player->GetController()) : nullptr;
	if (!PC || !PC->IsLocalController()) { return; }
	auto Any = [PC](std::initializer_list<FKey> Keys) { for (const FKey& K : Keys) { if (PC->WasInputKeyJustPressed(K)) { return true; } } return false; };
	if (Any({ EKeys::Right, EKeys::D, EKeys::Gamepad_RightShoulder, EKeys::Gamepad_DPad_Right, EKeys::LeftMouseButton })) { CycleSpectate(+1); }
	else if (Any({ EKeys::Left, EKeys::A, EKeys::Gamepad_LeftShoulder, EKeys::Gamepad_DPad_Left, EKeys::RightMouseButton })) { CycleSpectate(-1); }
	else if (Any({ EKeys::Up, EKeys::Down, EKeys::W, EKeys::S, EKeys::Gamepad_DPad_Up, EKeys::Gamepad_DPad_Down, EKeys::Gamepad_FaceButton_Top })) { CycleSpectate(+1, /*bSwitchTeam=*/true); }
}

// ─────────────────────────────────────────────────────────────
// 아군 시점 (D-63)
// ─────────────────────────────────────────────────────────────

TArray<int32> AFPGTeamMatchDirector::GetAllySlots() const
{
	TArray<int32> Out;
	if (bSpectator || !Members.IsValidIndex(PlayerIndex)) { return Out; }
	const int32 MyTeam = Members[PlayerIndex].Team;
	for (int32 i = 0; i < Members.Num(); ++i)
	{
		if (i != PlayerIndex && Members[i].Team == MyTeam) { Out.Add(i); }
	}
	return Out;
}

bool AFPGTeamMatchDirector::ViewAlly(int32 Slot)
{
	if (bSpectator || Phase != EPhase::Round) { return false; }
	const TArray<int32> Slots = GetAllySlots();
	if (!Slots.IsValidIndex(Slot - 1)) { return false; }
	const FMember& Mb = Members[Slots[Slot - 1]];
	if (!Mb.bAlive || !Mb.Pawn.IsValid()) { return false; }
	const bool bMeAlive = Members.IsValidIndex(PlayerIndex) && Members[PlayerIndex].bAlive;
	if (bMeAlive)
	{
		// 살아 있음 — 오른쪽 작은 창 (내 기체는 계속 조종)
		AFPGAllyView* AV = AllyView.Get();
		if (!AV) { return false; }
		if (AV->IsShowing() && AV->GetSlot() == Slot && !AV->IsTargetDown()) { AV->Hide(); }
		else { AV->Show(Mb.Pawn.Get(), Slot); }
		return true;
	}
	// 격추됨 — 화면 전체를 그 아군으로
	SetSpectateTarget(Mb.Pawn.Get(), 0.35f);
	return true;
}

int32 AFPGTeamMatchDirector::GetViewedAllySlot() const
{
	const bool bMeAlive = Members.IsValidIndex(PlayerIndex) && Members[PlayerIndex].bAlive;
	if (bMeAlive)
	{
		const AFPGAllyView* AV = AllyView.Get();
		return AV && AV->IsShowing() ? AV->GetSlot() : 0;
	}
	const int32 Idx = IndexOf(SpectateTarget.Get());
	const int32 Pos = GetAllySlots().Find(Idx);
	return Pos == INDEX_NONE ? 0 : Pos + 1;
}

void AFPGTeamMatchDirector::CloseAllyView()
{
	if (AFPGAllyView* AV = AllyView.Get(); AV && AV->IsShowing()) { AV->Hide(); }
}

void AFPGTeamMatchDirector::HandleAllyViewInput()
{
	// 숫자 키 1~4 (숫자 패드 포함) = 아군 1~4번 · 0 = 창 닫기 (` 는 개발 콘솔 키라 안 씀). 팀전에는 무기점이 없어 1~4 가 비어 있습니다.
	APlayerController* PC = Player.IsValid() ? Cast<APlayerController>(Player->GetController()) : nullptr;
	if (!PC || !PC->IsLocalController()) { return; }
	static const FKey SlotKeys[4][2] = {
		{ EKeys::One, EKeys::NumPadOne }, { EKeys::Two, EKeys::NumPadTwo },
		{ EKeys::Three, EKeys::NumPadThree }, { EKeys::Four, EKeys::NumPadFour } };
	for (int32 i = 0; i < 4; ++i)
	{
		if (PC->WasInputKeyJustPressed(SlotKeys[i][0]) || PC->WasInputKeyJustPressed(SlotKeys[i][1])) { ViewAlly(i + 1); return; }
	}
	if (PC->WasInputKeyJustPressed(EKeys::Zero) || PC->WasInputKeyJustPressed(EKeys::NumPadZero))
	{
		CloseAllyView();
	}
}

void AFPGTeamMatchDirector::ParkSpectatorPawn(AFPGAircraftPawn* Pawn)
{
	if (!Pawn) { return; }
	// 이 PC 의 기체는 카메라 주인으로만 남깁니다 — 보이지 않고, 부딪히지 않고, 적 목록(숨김 제외)·봇 표적에도 안 잡힘.
	Pawn->Tags.AddUnique(TEXT("SPECTATOR"));
	Pawn->SetPreMatchHold(true);
	Pawn->SetActorHiddenInGame(true);
	Pawn->SetActorEnableCollision(false);
	Pawn->SetNameTagVisible(false);
	Pawn->SetAutopilot(false);
}

void AFPGTeamMatchDirector::ProcessStatEvents()
{
	UFPGMatchStats* S = UFPGMatchStats::Get(this);
	if (!S) { return; }
	const TArray<FFPGMatchEventRecord>& Ev = S->GetEvents();
	for (; SeenEvents < Ev.Num(); ++SeenEvents)
	{
		const FFPGMatchEventRecord& E = Ev[SeenEvents];
		if (E.Kind == EFPGMatchEvent::Damage)
		{
			const int32 A = IndexOf(E.Subject.Get());
			const int32 V = IndexOf(E.Other.Get());
			if (Members.IsValidIndex(A) && Members.IsValidIndex(V) && Members[A].Team != Members[V].Team)
			{
				Members[A].Stats.Damage += E.Amount;
			}
			if (Members.IsValidIndex(V) && Members[V].WarnSince >= 0.f) { Members[V].bHitDuringWarn = true; }
		}
		else if (E.Kind == EFPGMatchEvent::Assist)
		{
			// 도움 (D-73) — 판정은 UFPGMatchStats::TallyKill (아군·격추자 제외, ASSIST_WINDOW_SEC 안)
			const int32 A = IndexOf(E.Subject.Get());
			if (Members.IsValidIndex(A)) { Members[A].Stats.Assists++; }
		}
		else if (E.Kind == EFPGMatchEvent::ItemEffect && E.ItemId == TEXT("ITEM_SHIELD_FIELD"))
		{
			// DealDamage 가 차폐로 막은 피해를 Subject = 막은 기체, Amount = 막은 양으로 남깁니다.
			const int32 V = IndexOf(E.Subject.Get());
			if (Members.IsValidIndex(V)) { Members[V].Stats.Blocked += E.Amount; }
		}
	}
}

void AFPGTeamMatchDirector::TrackMovementAndWarnings(float Now)
{
	const float MinWarn = Tune(this, TEXT("TEAM_EVADE_MIN_WARN_SEC"), 0.4f);
	for (FMember& Mb : Members)
	{
		AFPGAircraftPawn* P = Mb.Pawn.Get();
		if (!P || !Mb.bAlive) { continue; }
		const FVector L = P->GetActorLocation();
		const double Step = FVector::Dist(L, Mb.LastLocation);
		if (Step < 2000.0 * M) { Mb.Stats.DistanceM += float(Step / M); }   // 순간이동(부활·되감기)은 빼기
		Mb.LastLocation = L;

		// 회피 — 락온·조준 경고가 켜졌다 꺼질 때까지 한 번도 맞지 않았으면 1회
		const UFPGLoadoutComponent* Ld = P->GetLoadout();
		const bool bWarn = Ld && EnumHasAnyFlags(Ld->GetWarnings(), EFPGWarn::Lock | EFPGWarn::Aim);
		if (bWarn && Mb.WarnSince < 0.f) { Mb.WarnSince = Now; Mb.bHitDuringWarn = false; }
		else if (!bWarn && Mb.WarnSince >= 0.f)
		{
			if (!Mb.bHitDuringWarn && Now - Mb.WarnSince >= MinWarn) { Mb.Stats.Evades++; }
			Mb.WarnSince = -1.f;
		}
	}
}

void AFPGTeamMatchDirector::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	UWorld* World = GetWorld();
	if (!World) { return; }
	const float Now = World->GetTimeSeconds();
	if (bTestMode) { TestTick(Now); }
	if (bSpectator && (Phase == EPhase::Countdown || Phase == EPhase::Round || Phase == EPhase::Intermission)) { HandleSpectatorInput(); }
	if (!bSpectator && Phase == EPhase::Round) { HandleAllyViewInput(); }
	else { CloseAllyView(); }   // 판 사이·연출 중에는 창 없음

	if (Phase == EPhase::Ceremony) { TickCeremony(Now, DeltaSeconds); return; }
	if (Phase == EPhase::Intermission)
	{
		if (Now >= PhaseEnd)
		{
			if (Series.IsOver()) { BeginCeremony(); }
			else { BeginRound(); }
		}
		return;
	}
	if (Phase != EPhase::Round) { return; }

	ProcessStatEvents();
	TrackMovementAndWarnings(Now);
	UpdateSpectate();
	if (bRoles) { UpdateVisibility(); UpdateNameTags(); }

	// 자동 시험 기록 (D-69) — 첫 접촉 시각과 그때까지의 평균 프레임
	if (bTestMode && !bContactLogged)
	{
		++ContactFrames;
		double Near = TNumericLimits<double>::Max();
		for (const FMember& A : Members)
		{
			for (const FMember& B : Members)
			{
				if (A.Team == 0 && B.Team == 1 && A.bAlive && B.bAlive && A.Pawn.IsValid() && B.Pawn.IsValid()) { Near = FMath::Min(Near, FVector::Dist(A.Pawn->GetActorLocation(), B.Pawn->GetActorLocation())); }
			}
		}
		if (Near < 3000.0 * M)
		{
			bContactLogged = true;
			const float T = FMath::Max(0.01f, Now - PhaseStart);
			UE_LOG(LogFPGTeam, Display, TEXT("CONTACT %s %.1fs after round start, avg %.1f fps, HQ gap %.1f km"), *MapId, T, ContactFrames / T, FVector::Dist2D(Bases[0].Center, Bases[1].Center) / (1000.0 * M));
		}
	}

	// 거점 골인 — 살아 있는 기체가 상대 링 안으로
	for (int32 i = 0; i < Members.Num(); ++i)
	{
		const FMember& Mb = Members[i];
		const AFPGAircraftPawn* P = Mb.Pawn.Get();
		if (!P || !Mb.bAlive || !Mb.bCanCapture) { continue; }   // 역할이 있으면 선봉만 골인 (D-40)
		const FBase& Target = Bases[1 - Mb.Team];
		if (FPGTeamBattle::IsInsideBase(P->GetActorLocation(), Target.Center, Target.Radius, Target.HalfHeight))
		{
			FPGTeamBattle::FRoundResult R;
			R.How = FPGTeamBattle::ERoundEnd::BaseCapture;
			R.Winner = Mb.Team;
			EndRound(R, i);
			return;
		}
	}

	const FPGTeamBattle::FRoundResult Elim = FPGTeamBattle::DecideElimination(CountAlive(0), CountAlive(1));
	if (Elim.How != FPGTeamBattle::ERoundEnd::None) { EndRound(Elim, INDEX_NONE); return; }

	if (Now >= PhaseEnd)
	{
		EndRound(FPGTeamBattle::DecideTimeUp(CountAlive(0), CountAlive(1)), INDEX_NONE);
	}
}

void AFPGTeamMatchDirector::EndRound(const FPGTeamBattle::FRoundResult& Result, int32 CapturerIndex)
{
	if (Phase != EPhase::Round) { return; }
	ProcessStatEvents();
	Series.Record(Result.Winner);
	if (Members.IsValidIndex(CapturerIndex)) { Members[CapturerIndex].Stats.Captures++; }
	for (FMember& Mb : Members)
	{
		if (Mb.bAlive) { Mb.Stats.RoundsSurvived++; }
		if (AFPGAircraftPawn* P = Mb.Pawn.Get()) { P->SetPreMatchHold(true); }
		// 경고 도중에 판이 끝나면 회피로 치지 않습니다.
		Mb.WarnSince = -1.f;
	}

	FText How;
	switch (Result.How)
	{
	case FPGTeamBattle::ERoundEnd::BaseCapture:
		How = FText::Format(LOCTEXT("HowCapture", "거점 골인 — {0} ▸ {1}"), FText::FromString(Members.IsValidIndex(CapturerIndex) ? Members[CapturerIndex].Name : FString()),
			FText::FromString(Bases[1 - Result.Winner].Label));
		break;
	case FPGTeamBattle::ERoundEnd::Elimination: How = LOCTEXT("HowElim", "상대 전멸"); break;
	default:
		How = Result.Winner >= 0 ? LOCTEXT("HowTime", "시간 종료 — 생존 수 우세")
		                         : LOCTEXT("HowTimeTie", "시간 종료 — 생존 수 같음");
		break;
	}
	RoundBanner = Result.Winner >= 0
		? FText::Format(LOCTEXT("RoundWin", "{0} 승리 · {1}"), GetTeamName(Result.Winner), How)
		: FText::Format(LOCTEXT("RoundDraw", "무승부 — 재대결합니다 · {0}"), How);
	if (UFPGMatchStats* S = UFPGMatchStats::Get(this))
	{
		S->Record(EFPGMatchEvent::Info, nullptr, nullptr, NAME_None, 0.f, FString::Printf(TEXT("%s  (%s %d : %d %s)"),
			*RoundBanner.ToString(), *GetTeamName(0).ToString(), Series.Wins[0], Series.Wins[1], *GetTeamName(1).ToString()));
	}
	UE_LOG(LogFPGTeam, Display, TEXT("%s — %d : %d"), *RoundBanner.ToString(), Series.Wins[0], Series.Wins[1]);
	BeginIntermission();
}

void AFPGTeamMatchDirector::BeginIntermission()
{
	Phase = EPhase::Intermission;
	PhaseStart = GetWorld()->GetTimeSeconds();
	// 경기가 끝났으면 대기 없이 3초 뒤 승리 연출
	PhaseEnd = PhaseStart + (Series.IsOver() ? 3.f : IntermissionSec);
	if (bSpectator || (Members.IsValidIndex(PlayerIndex) && !Members[PlayerIndex].bAlive)) { UpdateSpectate(); }
}

bool AFPGTeamMatchDirector::RequestSetItems(int32 MemberIndex, const TArray<FName>& Items)
{
	// 🔴 P3 — 바꿀 수 있는 때는 판 사이 대기뿐 (사용자 요구: 설정은 경기 중 변경 불가, 판 사이 15초만)
	if (Phase != EPhase::Intermission || Series.IsOver() || !Members.IsValidIndex(MemberIndex)) { return false; }
	const UFPGDataRegistry* Reg = FPGItems::Registry(this);
	if (!Reg || !FPGTeamBattle::IsValidItemSet(*Reg, Items, StartItemCount)) { return false; }
	Members[MemberIndex].Items = Items;
	return true;
}

// ─────────────────────────────────────────────────────────────
// 시점 · 결과
// ─────────────────────────────────────────────────────────────

void AFPGTeamMatchDirector::ViewPlayer()
{
	APlayerController* PC = Player.IsValid() ? Cast<APlayerController>(Player->GetController()) : nullptr;
	if (!PC) { return; }
	if (bSpectator)
	{
		// 관전자 — 판이 새로 시작해도 보던 기체를 계속 (처음엔 레드 첫 기체)
		AFPGAircraftPawn* Target = SpectateTarget.Get();
		if (!Target) { for (const FMember& Mb : Members) { if (Mb.Pawn.IsValid()) { Target = Mb.Pawn.Get(); break; } } }
		SetSpectateTarget(Target, 0.f);
		return;
	}
	PC->SetViewTarget(Player.Get());
}

void AFPGTeamMatchDirector::ViewFrom(const FVector& Location, const FVector& LookAt, float Fov)
{
	APlayerController* PC = Player.IsValid() ? Cast<APlayerController>(Player->GetController()) : nullptr;
	if (!PC) { return; }
	if (!Camera.IsValid())
	{
		Camera = GetWorld()->SpawnActor<ACameraActor>(Location, FRotator::ZeroRotator);
		if (ACameraActor* Cam = Camera.Get())
		{
			UCameraComponent* CC = Cam->GetCameraComponent();
			CC->bConstrainAspectRatio = false;
			CC->PostProcessSettings.bOverride_MotionBlurAmount = true;
			CC->PostProcessSettings.MotionBlurAmount = 0.f;
			CC->PostProcessBlendWeight = 1.f;
		}
	}
	if (ACameraActor* Cam = Camera.Get())
	{
		Cam->GetCameraComponent()->SetFieldOfView(Fov);
		Cam->SetActorLocationAndRotation(Location, (LookAt - Location).Rotation());
		if (PC->GetViewTarget() != Cam) { PC->SetViewTarget(Cam); }
	}
}

int32 AFPGTeamMatchDirector::GetMvpIndex() const
{
	const int32 W = Series.GetWinner();
	int32 Best = INDEX_NONE;
	for (int32 i = 0; i < Members.Num(); ++i)
	{
		if (W >= 0 && Members[i].Team != W) { continue; }
		if (Best == INDEX_NONE || Members[i].Stats.MvpScore() > Members[Best].Stats.MvpScore()) { Best = i; }
	}
	return Best;
}

int32 AFPGTeamMatchDirector::GetStatLeader(FPGTeamBattle::EStat Stat) const
{
	int32 Best = INDEX_NONE;
	float BestV = 0.f;
	for (int32 i = 0; i < Members.Num(); ++i)
	{
		const float V = FPGTeamBattle::StatValue(Members[i].Stats, Stat);
		if (V > BestV) { BestV = V; Best = i; }
	}
	return Best;
}

void AFPGTeamMatchDirector::DevFinish(int32 Winner)
{
	const int32 W = FMath::Clamp(Winner, 0, 1);
	if (Phase == EPhase::Ceremony || Phase == EPhase::Finished) { return; }
	Series.Wins[W] = Series.RoundsToWin;
	Phase = EPhase::Round;
	FPGTeamBattle::FRoundResult R;
	R.How = FPGTeamBattle::ERoundEnd::Elimination;
	R.Winner = W;
	Series.Wins[W] -= 1;   // EndRound 가 1 을 더함
	EndRound(R, INDEX_NONE);
}

void AFPGTeamMatchDirector::PublishResult()
{
	FFPGMatchResult R;
	const int32 W = Series.GetWinner();
	R.Reason = W >= 0 ? FString::Printf(TEXT("%s 승리 %d : %d"), *GetTeamName(W).ToString(), Series.Wins[W], Series.Wins[1 - W]) : FString(TEXT("무승부"));
	R.DurationSec = CeremonyStart - MatchStart;
	R.MapId = FName(*MapId);
	R.ModeId = FPGTeamBattle::ModeId();
	// 순위 = 승리 팀 먼저, 팀 안에서는 MVP 점수
	TArray<int32> Order;
	for (int32 i = 0; i < Members.Num(); ++i) { Order.Add(i); }
	Order.Sort([this, W](int32 A, int32 B)
	{
		const bool AW = Members[A].Team == W, BW = Members[B].Team == W;
		if (AW != BW) { return AW; }
		return Members[A].Stats.MvpScore() > Members[B].Stats.MvpScore();
	});
	for (int32 k = 0; k < Order.Num(); ++k)
	{
		const FMember& Mb = Members[Order[k]];
		FFPGResultRow Row;
		Row.Name = Mb.Name;
		Row.AircraftId = Mb.AircraftId;
		Row.Kills = Mb.Stats.Kills;
		Row.Deaths = Mb.Stats.Deaths;
		Row.Assists = Mb.Stats.Assists;
		Row.Damage = Mb.Stats.Damage;
		Row.Captures = Mb.Stats.Captures;
		Row.Team = Mb.Team;
		Row.PilotId = Mb.PilotId;
		Row.RoleId = Mb.RoleId;
		if (const UFPGMatchStats* St = UFPGMatchStats::Get(this)) { Row.BestMulti = St->GetTally(Mb.Pawn.Get()).BestMulti; }
		Row.bIsPlayer = Mb.bPlayer;
		Row.Color = GetTeamColor(Mb.Team);
		if (Mb.bPlayer) { R.PlayerRank = k + 1; }
		R.Rows.Add(MoveTemp(Row));
	}
	if (!bTestMode && Members.IsValidIndex(PlayerIndex))
	{
		if (UFPGProfileSubsystem* Prof = UFPGProfileSubsystem::Get(this))
		{
			// 보상 — 이긴 팀은 1위, 진 팀은 절반 아래 순위로 계산 (docs/07 §7.4 의 순위 보상 재사용)
			FFPGRewardInput In;
			In.NumPlayers = Members.Num();
			In.Rank = Members[PlayerIndex].Team == W ? 1 : TeamSize + 1;
			In.Kills = Members[PlayerIndex].Stats.Kills;
			In.bCompleted = true;
			R.Rewards = Prof->GrantMatchRewards(In, !FParse::Param(FCommandLine::Get(), TEXT("FPGFlowShot")));
			R.bHasRewards = true;
		}
	}
	WriteReport();
	if (UFPGMatchFlowSubsystem* Flow = UFPGMatchFlowSubsystem::Get(this)) { Flow->FinishMatch(MoveTemp(R)); }
}

void AFPGTeamMatchDirector::Shot(const FString& Name, bool bUI)
{
	const FString Path = FPaths::Combine(FPaths::ScreenShotDir(), FString::Printf(TEXT("FPG_TEAM_%02d_%s.png"), ShotIndex++, *Name));
	FScreenshotRequest::RequestScreenshot(Path, bUI, /*bAddFilenameSuffix=*/false);
	UE_LOG(LogFPGTeam, Display, TEXT("FPGTeamTest shot: %s"), *Path);
}

void AFPGTeamMatchDirector::TestTick(float Now)
{
	// 한 번씩만 찍는 장면 — 비트 = 장면 번호
	auto Once = [this](int32 Bit, bool bWhen, const TCHAR* Name, bool bUI)
	{
		if (bWhen && !(TestShots & (1u << Bit))) { TestShots |= 1u << Bit; Shot(Name, bUI); }
	};
	Once(0, Phase == EPhase::Round && Now - PhaseStart > 6.f, TEXT("ROUND"), true);
	Once(1, Phase == EPhase::Round && Members.IsValidIndex(PlayerIndex) && !Members[PlayerIndex].bAlive, TEXT("SPECTATE"), true);
	// 아군 시점 창 (D-63) — 판 시작 10초 뒤 살아 있는 첫 아군 창을 열고 1.5초 뒤 한 장, 3초 뒤 닫음
	if (!bSpectator && Phase == EPhase::Round && AllyView.IsValid() && Members.IsValidIndex(PlayerIndex) && Members[PlayerIndex].bAlive)
	{
		if (AllyTestAt <= 0.f && Now - PhaseStart > 10.f)
		{
			for (int32 Slot = 1; Slot <= 4; ++Slot) { if (ViewAlly(Slot)) { AllyTestAt = Now; break; } }
		}
		Once(9, AllyTestAt > 0.f && Now - AllyTestAt > 1.5f && AllyView->IsShowing(), TEXT("ALLY_VIEW"), true);
		if (AllyTestAt > 0.f && Now - AllyTestAt > 3.f && (TestShots & (1u << 9))) { CloseAllyView(); }
	}
	// 관전자 테스트 (-FPGSpectate, D-62) — 4초마다 다음 기체, 상대 팀으로 넘어간 장면도 한 장
	if (bSpectator && Phase == EPhase::Round)
	{
		if (NextTestCycle <= 0.f) { NextTestCycle = Now + 4.f; }
		if (Now >= NextTestCycle)
		{
			NextTestCycle = Now + 4.f;
			const int32 Before = GetSpectateIndex();
			CycleSpectate(+1, /*bSwitchTeam=*/SpecShotAt <= 0.f);
			const int32 After = GetSpectateIndex();
			if (SpecShotAt <= 0.f && Members.IsValidIndex(Before) && Members.IsValidIndex(After) && Members[Before].Team != Members[After].Team) { SpecShotAt = Now + 1.5f; }
		}
		Once(8, SpecShotAt > 0.f && Now >= SpecShotAt, TEXT("SPECTATOR_OTHER_TEAM"), true);
	}
	// 킬 피드 · 연속 격추 알림 (D-73) — 첫 격추 0.6초 뒤
	Once(10, KillShotAt > 0.f && Now >= KillShotAt, TEXT("KILLFEED"), true);
	// 스코어보드 (D-73, Tab) — 판 시작 16초 뒤 펼치고 1.2초 뒤 한 장, 0.8초 더 두었다 닫음 (판이 먼저 끝나면 다음 판에 다시)
	if (!bSpectator)
	{
		static IConsoleVariable* Board = IConsoleManager::Get().FindConsoleVariable(TEXT("FPG.ShowScoreboard"));
		const bool bBoardDone = (TestShots & (1u << 11)) != 0;
		if (!bBoardDone && Phase == EPhase::Round && Now - PhaseStart > 16.f)
		{
			if (Board && BoardShotAt <= 0.f) { Board->Set(1); BoardShotAt = Now; }
			Once(11, BoardShotAt > 0.f && Now - BoardShotAt > 1.2f, TEXT("SCOREBOARD"), true);
		}
		if (BoardShotAt > 0.f && (Now - BoardShotAt > 2.0f || Phase != EPhase::Round))
		{
			if (Board) { Board->Set(0); }
			BoardShotAt = (TestShots & (1u << 11)) ? -1.f : 0.f;
		}
	}
	Once(2, Phase == EPhase::Intermission && Now - PhaseStart > 1.f && !Series.IsOver(), TEXT("INTERMISSION"), true);
	Once(3, Phase == EPhase::Ceremony && Now - CeremonyStart > 4.6f, TEXT("VICTORY_FIREWORKS"), false);
	Once(4, Phase == EPhase::Ceremony && MedalsGiven > 0 && MedalsGiven == PodiumOrder.Num(), TEXT("PODIUM"), false);
	if (Phase == EPhase::Finished)
	{
		if (FinishedAt <= 0.f) { FinishedAt = Now; }
		Once(5, Now - FinishedAt > 1.5f, TEXT("RESULTS"), true);
		Once(6, Now - FinishedAt > 4.5f, TEXT("STATS"), true);
		if (Now - FinishedAt > 6.f && !(TestShots & (1u << 7))) { TestShots |= 1u << 7; FPlatformMisc::RequestExit(false, TEXT("FPGTeamTest")); }
	}
}

void AFPGTeamMatchDirector::WriteReport() const
{
	FString Text = FString::Printf(TEXT("팀전 보고서 — %s\n결과: %s %d : %d %s (치른 판 %d · 무승부 %d)\n\n"), *MapId,
		*GetTeamName(0).ToString(), Series.Wins[0], Series.Wins[1], *GetTeamName(1).ToString(), Series.RoundsPlayed, Series.Draws);
	Text += TEXT("이름        팀   기체        주행km   딜    회피 방어(막음/처치) 도움 처치 격추당함 골인 생존판\n");
	for (const FMember& Mb : Members)
	{
		const FPGTeamBattle::FPlayerStats& S = Mb.Stats;
		Text += FString::Printf(TEXT("%-10s %-4s %-11s %6.1f %6.0f %4d %6.0f/%d %4d %4d %4d %4d %4d%s\n"), *Mb.Name, *GetTeamName(Mb.Team).ToString(),
			*Mb.AircraftId.ToString().Replace(TEXT("AIRCRAFT_"), TEXT("")), S.DistanceM / 1000.f, S.Damage, S.Evades, S.Blocked, S.DefenseKills,
			S.Assists, S.Kills, S.Deaths, S.Captures, S.RoundsSurvived, Mb.bPlayer ? TEXT("  ← 나") : TEXT(""));
	}
	if (bSpectator) { Text += FString::Printf(TEXT("\n이 PC 는 관전자 (관전석 %d명, D-62)\n"), SpectatorCount); }
	if (UFPGMatchStats* St = UFPGMatchStats::Get(this)) { St->WriteReport(MapId + TEXT("_Team"), Text); }
	UE_LOG(LogFPGTeam, Display, TEXT("\n%s"), *Text);
}

#undef LOCTEXT_NAMESPACE
