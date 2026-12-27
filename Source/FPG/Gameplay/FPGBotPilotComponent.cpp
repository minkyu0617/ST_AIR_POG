#include "Gameplay/FPGBotPilotComponent.h"
#include "Gameplay/FPGTeamMatchDirector.h"
#include "Gameplay/FPGSignals.h"
#include "Core/FPGActorIterator.h"

#include "Gameplay/FPGItemRules.h"
#include "Gameplay/FPGLoadoutComponent.h"
#include "Gameplay/FPGPickupField.h"
#include "Combat/FPGHealthComponent.h"
#include "Core/Services/FPGDataRegistry.h"
#include "Flight/FPGAircraftPawn.h"
#include "Flight/FlightMovementComponent.h"
#include "World/FPGMapBlockout.h"

#include "Engine/World.h"
#include "EngineUtils.h"

namespace
{
	constexpr float M = 100.f;
	uint8 F(EFPGInputFlags Flag) { return static_cast<uint8>(Flag); }
}

UFPGBotPilotComponent::UFPGBotPilotComponent()
{
	PrimaryComponentTick.bCanEverTick = false;   // 기체 Tick 이 직접 부릅니다
}

AFPGAircraftPawn* UFPGBotPilotComponent::GetPawn() const { return Cast<AFPGAircraftPawn>(GetOwner()); }
AFPGAircraftPawn* UFPGBotPilotComponent::GetEnemy() const { return Enemy.Get(); }

float UFPGBotPilotComponent::Tune(const TCHAR* Key, float Fallback) const { return FPGItems::Combat(this, Key, Fallback); }

const TCHAR* UFPGBotPilotComponent::GetGoalName() const
{
	switch (Goal)
	{
	case EGoal::Pickup: return TEXT("파밍");
	case EGoal::Shop:   return TEXT("무기점");
	case EGoal::Repair: return TEXT("정비소");
	case EGoal::Fight:  return TEXT("교전");
	case EGoal::Objective: return bObjectiveAttack ? TEXT("거점 공격") : TEXT("거점 수비");
	case EGoal::Signal: return TEXT("신호 대응");
	default:            return TEXT("순찰");
	}
}

void UFPGBotPilotComponent::SetPeacefulFor(float Seconds)
{
	PeacefulUntil = (GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f) + Seconds;
}

void UFPGBotPilotComponent::SetObjective(const FVector& Location, double Radius, bool bAttack)
{
	bHasObjective = true;
	bObjectiveAttack = bAttack;
	ObjectiveLocation = Location;
	ObjectiveRadius = Radius;
	ReplanIn = 0.f;
}

void UFPGBotPilotComponent::SetSignalOrder(EFPGSignal Kind, const FVector& Location, AActor* Target, float Seconds)
{
	SignalKind = static_cast<uint8>(Kind);
	SignalLocation = Location;
	SignalTarget = Target;
	SignalUntil = (GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f) + Seconds;
	ReplanIn = 0.f;
}

bool UFPGBotPilotComponent::ApplySignalGoal(const FVector& Loc, float Now)
{
	if (Now >= SignalUntil) { return false; }
	const EFPGSignal Kind = static_cast<EFPGSignal>(SignalKind);
	const AActor* T = SignalTarget.Get();
	// 적이 우리 팀 레이더에서 사라지면 마지막으로 본 자리까지만 압니다 (D-40)
	const AFPGAircraftPawn* Mine = GetPawn();
	if (T && AFPGTeamMatchDirector::IsVisibleToTeam(this, Mine ? Mine->GetTeam() : -1, T)) { SignalLocation = T->GetActorLocation(); }
	const FVector Point = SignalLocation;
	const float Reach = Tune(TEXT("SIGNAL_REACH_RADIUS_M"), 300.f) * M;

	if (Kind == EFPGSignal::Danger)
	{
		// 위험 — 그 지점 근처에 있으면 반대쪽으로 물러납니다. 충분히 멀면 신호를 끝냅니다.
		const float Retreat = Tune(TEXT("SIGNAL_DANGER_RETREAT_M"), 2500.f) * M;
		const FVector Away = (Loc - Point).GetSafeNormal2D();
		if (FVector::Dist2D(Loc, Point) > Retreat || Away.IsNearlyZero()) { SignalUntil = -1.f; return false; }
		Goal = EGoal::Signal;
		GoalLocation = Point + Away * Retreat * 1.2f + FVector(0, 0, Loc.Z - Point.Z);
		GoalRadius = Reach;
		return true;
	}
	if (Kind == EFPGSignal::Assist && !T) { SignalUntil = -1.f; return false; }

	Goal = EGoal::Signal;
	GoalRadius = Reach;
	if (FVector::Dist(Loc, Point) < Reach * 2.f)
	{
		// 도착 — 그 지점(보낸 사람) 둘레를 돕니다
		const float A = Now * 0.35f + float(GetTypeHash(GetOwner()->GetName()) % 628) * 0.01f;
		GoalLocation = Point + FVector(FMath::Cos(A), FMath::Sin(A), 0.f) * Reach;
	}
	else
	{
		GoalLocation = Point;
	}
	return true;
}

void UFPGBotPilotComponent::ResetForRespawn()
{
	Goal = EGoal::Wander;
	Enemy.Reset();
	ReplanIn = 0.f;
	WanderIn = 0.f;
}

void UFPGBotPilotComponent::Replan()
{
	AFPGAircraftPawn* Me = GetPawn();
	UWorld* World = GetWorld();
	if (!Me || !World) { return; }
	if (Rng.GetInitialSeed() == 0) { Rng.Initialize(GetTypeHash(Me->GetName())); }

	UFPGLoadoutComponent* L = Me->GetLoadout();
	UFPGHealthComponent* H = Me->GetHealth();
	AFPGPickupField* Field = AFPGPickupField::Get(World);
	const FVector Loc = Me->GetActorLocation();
	const float Now = World->GetTimeSeconds();

	// ── 적 선택 ──
	AFPGAircraftPawn* Best = nullptr;
	// 팀전 공격조가 상대 거점 2 km 안에 들어오면 교전보다 골인을 먼저 합니다 (D-37).
	const bool bFinalApproach = bHasObjective && bObjectiveAttack && FVector::Dist(Loc, ObjectiveLocation) < 2000.f * M;
	// 골인 전담(뱅가드)은 거점으로 가는 내내 교전하지 않고, 방금 자기를 맞힌 적에게만 반격합니다 (D-40 후속, TEAM_VANGUARD_RUSH).
	const bool bRunner = bObjectiveRunner && bHasObjective && bObjectiveAttack && Tune(TEXT("TEAM_VANGUARD_RUSH"), 1.f) > 0.5f;
	const float RetaliateSec = Tune(TEXT("TEAM_RETALIATE_SEC"), 3.f);
	if (Now >= PeacefulUntil && L && !bFinalApproach)
	{
		const float Engage = Tune(TEXT("BOT_ENGAGE_RANGE_M"), 1600.f) * M;
		float BestD = Engage;
		if (AFPGAircraftPawn* Cur = Enemy.Get())
		{
			// 이미 쫓던 적은 1.5 배 거리까지 놓지 않습니다 (목표가 매번 바뀌면 아무도 못 잡음).
			const float D = FVector::Dist(Cur->GetActorLocation(), Loc);
			const bool bCurHitMe = L->LastHitBy.Get() == Cur && Now - L->LastHitAt < RetaliateSec;
			if ((!bRunner || bCurHitMe) && D < Engage * 1.5f && Cur->GetHealth() && !Cur->GetHealth()->IsDead() && !Cur->IsHidden()) { Best = Cur; BestD = -1.f; }
		}
		if (!Best)
		{
			for (AFPGAircraftPawn* E : L->GetEnemies())
			{
				// 팀전 탐지 (D-40) — 우리 레이더에 안 잡힌 적(스텔스)은 노리지 않습니다.
				// 단, 방금(TEAM_RETALIATE_SEC) 나를 때린 적은 눈으로 보고 반격합니다.
				const bool bHitMe = L->LastHitBy.Get() == E && Now - L->LastHitAt < RetaliateSec;
				if (bRunner && !bHitMe) { continue; }
				if (!bHitMe && !AFPGTeamMatchDirector::IsVisibleToTeam(this, Me->GetTeam(), E)) { continue; }
				const float D = FVector::Dist(E->GetActorLocation(), Loc);
				if (D < BestD) { BestD = D; Best = E; }
			}
		}
	}
	// 팀 신호 (D-50) — 아군이 "공격" 으로 찍은 적은 거리와 관계없이 먼저 쫓습니다.
	if (Now < SignalUntil && static_cast<EFPGSignal>(SignalKind) == EFPGSignal::Attack && !bFinalApproach && !bRunner)
	{
		AFPGAircraftPawn* Marked = Cast<AFPGAircraftPawn>(SignalTarget.Get());
		if (Marked && Marked->GetHealth() && !Marked->GetHealth()->IsDead() && !Marked->IsHidden() && !UFPGLoadoutComponent::AreAllies(Me, Marked))
		{
			// 레이더에서 사라진 적은 쫓지 않고 마지막으로 본 자리로 갑니다 (ApplySignalGoal)
			if (AFPGTeamMatchDirector::IsVisibleToTeam(this, Me->GetTeam(), Marked)) { Best = Marked; }
		}
		else if (SignalTarget.IsValid())
		{
			SignalUntil = -1.f;   // 찍은 적이 격추됨 — 명령 끝
		}
	}
	Enemy = Best;

	if (Best) { Goal = EGoal::Fight; return; }

	if (ApplySignalGoal(Loc, Now)) { return; }

	// ── 팀전 목표 (D-37) — 공격조는 상대 거점 링 한가운데로, 수비조는 우리 거점 둘레를 돕니다 ──
	if (bHasObjective)
	{
		Goal = EGoal::Objective;
		GoalRadius = ObjectiveRadius;
		if (bObjectiveAttack)
		{
			GoalLocation = ObjectiveLocation;
		}
		else
		{
			const float A = Now * 0.12f + float(GetTypeHash(Me->GetName()) % 628) * 0.01f;
			GoalLocation = ObjectiveLocation + FVector(FMath::Cos(A), FMath::Sin(A), 0.f) * ObjectiveRadius * 3.0 + FVector(0, 0, 80.0 * M);
		}
		return;
	}

	// ── 정비소 ──
	double Radius = 0.0;
	FVector Poi;
	if (H && L && Field && H->GetHealthRatio() < 0.5f && L->GetCredits() >= Field->GetRepairCost(Me)
		&& Field->FindNearestPoi(TEXT("RepairBay"), Loc, Poi, Radius))
	{
		Goal = EGoal::Repair; GoalLocation = Poi; GoalRadius = Radius; return;
	}

	// ── 비행기 마켓 — 지금보다 높은 등급을 살 돈이 모이면 (07 §7.8) ──
	if (L && Field && Field->FindNearestPoi(TEXT("AircraftStore"), Loc, Poi, Radius))
	{
		const UFPGDataRegistry* Reg = FPGItems::Registry(this);
		const FFPGAircraftRow* Cur = Reg ? Reg->FindAircraft(Me->GetAircraftId()) : nullptr;
		// 진열은 무작위라 가장 싼 상위 기체만 보고 가면 헛걸음합니다 (실전 테스트: 350 들고 두 번 정박, 구매 0).
		// 상위 등급 가격의 중앙값을 기준으로 하고, 헛걸음하면 45초 동안 다시 가지 않습니다.
		TArray<int32> Prices;
		if (Reg && Cur)
		{
			for (const FName& Id : Reg->GetAircraftIds())
			{
				const FFPGAircraftRow* R = Reg->FindAircraft(Id);
				if (R && R->MarketPrice > 0 && AFPGPickupField::TierRank(R->Tier) == AFPGPickupField::TierRank(Cur->Tier) + 1) { Prices.Add(R->MarketPrice); }
			}
		}
		Prices.Sort();
		const int32 Want = Prices.Num() > 0 ? Prices[Prices.Num() / 2] : TNumericLimits<int32>::Max();
		if (Goal == EGoal::Shop && ShopType == TEXT("AircraftStore") && Field->GetDockView(Me).bDocked) { MarketRetryAt = Now + 45.f; }
		if (Now >= MarketRetryAt && L->GetCredits() >= Want)
		{
			Goal = EGoal::Shop; ShopType = TEXT("AircraftStore"); GoalLocation = Poi; GoalRadius = Radius; return;
		}
	}

	// ── 무기점 — 빈 슬롯이 있고 고급 이상을 살 돈 (또는 아이템이 하나도 없으면 가장 싼 것) ──
	if (L && Field && L->HasFreeItemSlot() && Field->FindNearestPoi(TEXT("WeaponShop"), Loc, Poi, Radius))
	{
		bool bEmptyHanded = true;
		for (int32 i = 1; i <= L->LastItemSlot(); ++i) { bEmptyHanded &= L->GetSlots()[i].IsEmpty(); }
		const int32 Want = bEmptyHanded ? Field->GetCheapestPrice() : Field->GetCheapestPrice() * 2;
		if (Want > 0 && L->GetCredits() >= Want)
		{
			Goal = EGoal::Shop; ShopType = TEXT("WeaponShop"); GoalLocation = Poi; GoalRadius = Radius; return;
		}
	}

	// ── 파밍 ──
	FVector Pick;
	if (Field && Field->FindNearestPickup(Loc, 12000.0 * M, /*bBoxesOnly=*/false, Pick))
	{
		Goal = EGoal::Pickup; GoalLocation = Pick; GoalRadius = 0.0; return;
	}

	// ── 순찰 ──
	Goal = EGoal::Wander;
	WanderIn -= 0.3f;
	if (WanderIn <= 0.f || FVector::Dist(WanderPoint, Loc) < 600.f * M)
	{
		FVector Center = FVector::ZeroVector;
		double R = 3000.0 * M;
		for (TFPGActorIterator<AFPGMapBlockout> It(World); It; ++It)
		{
			if (!It->GetBoundary(Center, R)) { Center = It->GetMapCenter(); R = FMath::Min(It->GetMapHalfExtent().X, It->GetMapHalfExtent().Y); }
			break;
		}
		const float A = Rng.FRandRange(0.f, 2.f * PI);
		const float Dist = Rng.FRandRange(0.2f, 0.7f) * R;
		WanderPoint = FVector(Center.X + FMath::Cos(A) * Dist, Center.Y + FMath::Sin(A) * Dist, Rng.FRandRange(700.f, 1600.f) * M);
		WanderIn = 25.f;
	}
	GoalLocation = WanderPoint;
}

void UFPGBotPilotComponent::UseItems()
{
	AFPGAircraftPawn* Me = GetPawn();
	UFPGLoadoutComponent* L = Me ? Me->GetLoadout() : nullptr;
	UFPGHealthComponent* H = Me ? Me->GetHealth() : nullptr;
	const UFPGDataRegistry* Reg = FPGItems::Registry(this);
	if (!L || !H || !Reg) { return; }

	const EFPGWarn Warn = L->GetWarnings();
	AFPGAircraftPawn* E = Enemy.Get();
	const FVector Loc = Me->GetActorLocation();
	const FVector Fwd = Me->GetActorForwardVector();
	const FVector ToE = E ? E->GetActorLocation() - Loc : FVector::ZeroVector;
	const float Dist = ToE.Size();
	const float AngleDeg = E ? FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(ToE.GetSafeNormal() | Fwd, -1.f, 1.f))) : 180.f;
	const bool bBehind = E && (ToE.GetSafeNormal() | Fwd) < -0.3f;
	const float ItemCone = Tune(TEXT("BOT_ITEM_CONE_DEG"), 12.f);

	// 슬롯 3 = 팀전 역할 무기 (D-40)
	for (int32 Slot = 1; Slot < UFPGLoadoutComponent::NumSlots; ++Slot)
	{
		const FFPGSlotState& S = L->GetSlots()[Slot];
		if (S.IsEmpty() || !L->IsSlotReady(Slot)) { continue; }
		const FFPGItemRow* Row = Reg->FindItem(S.ItemId);
		if (!Row) { continue; }

		bool bUse = false;
		switch (FPGItems::EffectOf(*Row))
		{
		case EFPGItemEffect::Flare:      bUse = EnumHasAnyFlags(Warn, EFPGWarn::Lock); break;
		case EFPGItemEffect::Shield:     bUse = EnumHasAnyFlags(Warn, EFPGWarn::Aim | EFPGWarn::Area); break;
		case EFPGItemEffect::Heal:       bUse = !L->IsHealing() && H->GetHealthRatio() < 0.55f && !EnumHasAnyFlags(Warn, EFPGWarn::Lock | EFPGWarn::Aim); break;
		case EFPGItemEffect::SpeedBuff:  bUse = (Goal == EGoal::Fight) ? Dist > 1300.f * M : FVector::Dist(GoalLocation, Loc) > 4000.f * M; break;
		case EFPGItemEffect::Smoke:      bUse = bBehind && Dist < 1500.f * M; break;
		case EFPGItemEffect::Mine:       bUse = bBehind && Dist < 1200.f * M; break;
		case EFPGItemEffect::Rewind:     bUse = Loc.Z < Tune(TEXT("BOT_MIN_ALTITUDE_M"), 250.f) * M * 0.4f; break;
		case EFPGItemEffect::Projectile:
			if (Row->RequiresLockOn)
			{
				L->SelectSlot(Slot);   // 락온은 선택 슬롯 기준으로 계산됩니다
				bUse = L->GetLockTarget() != nullptr;
			}
			else
			{
				bUse = E && Dist < Row->Range && AngleDeg < 6.f;
			}
			break;
		case EFPGItemEffect::ChargeBeam: bUse = E && Dist < Row->Range * 0.9f && AngleDeg < 3.f; break;
		case EFPGItemEffect::Rail:       bUse = E && Dist < Row->Range * 0.9f && AngleDeg < 2.5f; break;
		case EFPGItemEffect::Emp:        bUse = E && Dist < Row->Radius * 0.8f; break;
		case EFPGItemEffect::Drones:     bUse = E && Dist < Row->Range && AngleDeg < ItemCone * 4.f; break;
		case EFPGItemEffect::Flak:
			L->SelectSlot(Slot);
			bUse = L->GetLockTarget() != nullptr || (E && Dist < Row->Range * 0.7f && AngleDeg < 10.f);
			break;
		case EFPGItemEffect::Warhead:
		{
			// 대형 탄두 — 적이 앞에 있고, 폭발 반경 안에 아군·나 자신이 없을 때만 (아군 피해, D-40)
			bUse = E && Dist > Row->Radius * 1.3f && Dist < Row->Range * 0.6f && AngleDeg < 6.f;
			if (bUse)
			{
				for (TFPGActorIterator<AFPGAircraftPawn> It(GetWorld()); It; ++It)
				{
					if (*It != Me && UFPGLoadoutComponent::AreAllies(Me, *It) && FVector::Dist(It->GetActorLocation(), E->GetActorLocation()) < Row->Radius * 1.2f) { bUse = false; break; }
				}
			}
			break;
		}
		default: break;
		}
		if (bUse)
		{
			L->SelectSlot(Slot);
			L->UseSlot(Slot);
		}
	}
}

uint8 UFPGBotPilotComponent::Steer(const FVector& Target, float DesiredSpeed, bool bAllowBoost, float DeltaSeconds)
{
	AFPGAircraftPawn* Me = GetPawn();
	UFlightMovementComponent* Mv = Me ? Me->GetFlightMovement() : nullptr;
	if (!Mv) { return 0; }

	const FVector Loc = Me->GetActorLocation();

	// 장애물 회피 (2026-12-05, D-36) — 충돌이 켜진 지형지물(우주 소행성대 등). 4 프레임마다 2.5 초 앞을 구로 훑어
	// 막히면 맞은 면 바깥쪽으로 1.5 초쯤 비켜 갑니다. 평평한 바닥(법선이 위)은 아래 "지면 회피"가 맡습니다.
	// 충돌이 꺼진 도시 맵에서는 걸리는 것이 지면뿐이라 동작이 바뀌지 않습니다.
	if ((Frame % 4) == 0 && GetWorld())
	{
		const FVector Vel = Mv->GetStateSnapshot().Velocity;
		FHitResult Hit;
		FCollisionQueryParams Q(SCENE_QUERY_STAT(FPGBotAvoid), false, Me);
		if (Vel.SizeSquared() > 1.f
			&& GetWorld()->SweepSingleByChannel(Hit, Loc, Loc + Vel * 2.5f, FQuat::Identity, ECC_WorldStatic, FCollisionShape::MakeSphere(30.f * M), Q)
			&& Hit.bBlockingHit && Hit.ImpactNormal.Z < 0.85f && !Cast<AFPGAircraftPawn>(Hit.GetActor()))
		{
			FVector Away = Hit.ImpactNormal - Vel.GetSafeNormal() * FVector::DotProduct(Hit.ImpactNormal, Vel.GetSafeNormal());
			if (Away.IsNearlyZero()) { Away = FVector::UpVector; }
			AvoidDir = (Vel.GetSafeNormal() + Away.GetSafeNormal() * 1.4f).GetSafeNormal();
			AvoidUntilFrame = Frame + 90;
		}
	}
	const FVector Aim = (Frame < AvoidUntilFrame && !AvoidDir.IsNearlyZero()) ? Loc + AvoidDir * 2000.f * M : Target;

	const FRotator Want = (Aim - Loc).Rotation();
	const FRotator Cur = Me->GetActorRotation();
	float DesiredPitch = FMath::Clamp(Want.Pitch, -40.f, 40.f);

	// 지면 회피 — 최저 고도 아래거나 3초 뒤 그 아래로 내려갈 예정이면 기수를 듭니다.
	const float MinAlt = Tune(TEXT("BOT_MIN_ALTITUDE_M"), 250.f) * M;
	const FVector Ahead = Loc + Mv->GetStateSnapshot().Velocity * 3.f;
	if (Loc.Z < MinAlt || Ahead.Z < MinAlt * 0.6f) { DesiredPitch = FMath::Max(DesiredPitch, 25.f); }

	const float YawErr = FRotator::NormalizeAxis(Want.Yaw - Cur.Yaw);
	const float PitchErr = DesiredPitch - Cur.Pitch;
	const bool bTurn = FMath::Abs(YawErr) > 2.5f || FMath::Abs(PitchErr) > 2.5f;

	uint8 Flags = 0;
	// 느리게 정박해야 할 때는 한 프레임씩 번갈아 스로틀을 조절합니다 (벡터 기동 중에는 W/S 가 피치라서).
	const bool bThrottleFrame = !bTurn || (DesiredSpeed < Mv->GetSpeed() * 0.8f && (Frame % 2) == 0);
	if (!bThrottleFrame)
	{
		Flags |= F(EFPGInputFlags::Vector);
		if (PitchErr > 1.f) { Flags |= F(EFPGInputFlags::Thrust); }
		else if (PitchErr < -1.f) { Flags |= F(EFPGInputFlags::Brake); }
		if (YawErr > 1.f) { Flags |= F(EFPGInputFlags::RollRight); }
		else if (YawErr < -1.f) { Flags |= F(EFPGInputFlags::RollLeft); }
	}
	else
	{
		const float Speed = Mv->GetSpeed();
		if (Speed < DesiredSpeed * 0.97f) { Flags |= F(EFPGInputFlags::Thrust); }
		else if (Speed > DesiredSpeed * 1.03f) { Flags |= F(EFPGInputFlags::Brake); }
	}

	if (bAllowBoost && !bTurn && Mv->GetBoostCooldownRemaining() <= 0.f) { Flags |= F(EFPGInputFlags::Boost); }
	return Flags;
}

uint8 UFPGBotPilotComponent::ComputeFlags(float DeltaSeconds)
{
	AFPGAircraftPawn* Me = GetPawn();
	if (!bEnabled || !Me || !Me->GetHealth() || Me->GetHealth()->IsDead()) { return 0; }
	++Frame;

	ReplanIn -= DeltaSeconds;
	if (ReplanIn <= 0.f) { Replan(); ReplanIn = 0.3f; }
	UseItems();

	UFPGLoadoutComponent* L = Me->GetLoadout();
	UFlightMovementComponent* Mv = Me->GetFlightMovement();
	const float MaxSpeed = Mv ? Mv->GetEffectiveMaxSpeed() : 26000.f;
	const FVector Loc = Me->GetActorLocation();

	FVector Target = GoalLocation;
	float Speed = MaxSpeed;
	bool bBoost = false;

	if (Goal == EGoal::Fight && Enemy.IsValid())
	{
		AFPGAircraftPawn* E = Enemy.Get();
		const float Dist = FVector::Dist(E->GetActorLocation(), Loc);
		// 조준 오차 — 사람처럼 조금씩 빗나가게 (1초마다 새로)
		JitterIn -= DeltaSeconds;
		if (JitterIn <= 0.f)
		{
			JitterIn = 1.f;
			AimJitter = Rng.VRand() * FMath::Tan(FMath::DegreesToRadians(Tune(TEXT("BOT_AIM_ERROR_DEG"), 1.5f)));
		}
		const FVector EV = E->GetFlightMovement() ? E->GetFlightMovement()->GetStateSnapshot().Velocity : FVector::ZeroVector;
		const float Lead = Dist / 220000.f;   // 기총 탄속 2,200 m/s (docs/06 §6.2)
		Target = E->GetActorLocation() + EV * Lead + AimJitter * Dist;
		bBoost = Dist > 1500.f * M;

		// 기총 — 사거리 안에서 조준이 맞으면 연사
		if (L && Dist < 90000.f)
		{
			const float Angle = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp((E->GetActorLocation() - Loc).GetSafeNormal() | Me->GetActorForwardVector(), -1.f, 1.f)));
			if (Angle < Tune(TEXT("BOT_FIRE_CONE_DEG"), 4.f))
			{
				// 아이템을 선택해 둔 상태여도 기총은 따로 쏩니다 (봇 전용 단순화)
				L->UseSlot(UFPGLoadoutComponent::GunSlot);
			}
		}
	}
	else if (Goal == EGoal::Shop || Goal == EGoal::Repair)
	{
		const float Dist = FVector::Dist(GoalLocation, Loc);
		if (Dist < GoalRadius * 2.5)
		{
			// 정박 — 링 중심 둘레를 천천히 돌며 속도 제한 아래로 머뭅니다.
			const float A = GetWorld()->GetTimeSeconds() * 0.5f;
			Target = GoalLocation + FVector(FMath::Cos(A), FMath::Sin(A), 0.f) * GoalRadius * 0.4;
			const UFPGDataRegistry* Reg = FPGItems::Registry(this);
			const FFPGPoiRow* Row = Reg ? Reg->FindPoiByType(Goal == EGoal::Shop ? ShopType : FName(TEXT("RepairBay"))) : nullptr;
			Speed = (Row ? Row->DockSpeedLimit : 20000.f) * 0.6f;
		}
		else
		{
			bBoost = Dist > 5000.f * M;
		}
	}
	else
	{
		bBoost = FVector::Dist(GoalLocation, Loc) > 4000.f * M;
	}

	uint8 Flags = Steer(Target, Speed, bBoost, DeltaSeconds);
	if (L && L->IsSealed()) { Flags &= ~F(EFPGInputFlags::Boost); }
	return Flags;
}
