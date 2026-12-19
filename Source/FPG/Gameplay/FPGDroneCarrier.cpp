#include "Gameplay/FPGDroneCarrier.h"

#include "Core/FPGActorIterator.h"
#include "Core/Audio/FPGSounds.h"
#include "Combat/FPGHealthComponent.h"
#include "Flight/FPGAircraftPawn.h"
#include "Flight/FlightMovementComponent.h"
#include "Gameplay/FPGBotPilotComponent.h"
#include "Gameplay/FPGCombatActors.h"
#include "Gameplay/FPGItemRules.h"
#include "Gameplay/FPGLoadoutComponent.h"
#include "Gameplay/FPGMatchStats.h"
#include "Gameplay/FPGReplayDirector.h"
#include "Gameplay/FPGTeamMatchDirector.h"
#include "Items/FPGItemVisuals.h"

#include "CollisionQueryParams.h"
#include "Engine/World.h"

namespace
{
	constexpr float M = 100.f;   // m → cm
	/** 드론 모형 배율 — 레시피(약 1.2 m) × 3.5 ≈ 4 m. 아트 값이라 코드에 둡니다 (P5 는 밸런스 수치 대상). */
	constexpr float DroneModelScale = 3.5f;
	const FName DroneGunId(TEXT("DRONE_GUN"));
	const FName DroneStrikeId(TEXT("DRONE_STRIKE"));

	bool IsAlivePawn(const AActor* A)
	{
		const AFPGAircraftPawn* P = Cast<AFPGAircraftPawn>(A);
		return P && P->GetHealth() && !P->GetHealth()->IsDead() && !P->IsHidden();
	}

	FVector VelocityOf(const AActor* A)
	{
		const AFPGAircraftPawn* P = Cast<AFPGAircraftPawn>(A);
		return (P && P->GetFlightMovement()) ? P->GetFlightMovement()->GetStateSnapshot().Velocity : FVector::ZeroVector;
	}

	FString NameOf(const AActor* A) { return UFPGMatchStats::NameOf(A); }

	/** Viewer 편 레이더(팀전 역할 모드)에 보이는가 — 다른 모드는 늘 true. 드론 정찰도 여기에 들어갑니다. */
	bool CanSee(const AFPGAircraftPawn* Viewer, const AActor* Target)
	{
		return Viewer && AFPGTeamMatchDirector::IsVisibleToTeam(Viewer, Viewer->GetTeam(), Target);
	}
}

// ─────────────────────────────────────────────────────────────
// AFPGWingDrone
// ─────────────────────────────────────────────────────────────

AFPGWingDrone::AFPGWingDrone()
{
	PrimaryActorTick.bCanEverTick = true;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	Model = CreateDefaultSubobject<USceneComponent>(TEXT("Model"));
	Model->SetupAttachment(Root);
}

float AFPGWingDrone::Tune(const TCHAR* Key, float Fallback) const { return FPGItems::Combat(this, Key, Fallback); }

void AFPGWingDrone::Init(UFPGDroneCarrierComponent* InCarrier, int32 InIndex, float InHP, const FVector& InVelocity)
{
	Carrier = InCarrier;
	CarrierPawn = InCarrier ? Cast<AFPGAircraftPawn>(InCarrier->GetOwner()) : nullptr;
	Index = InIndex;
	HP = FMath::Max(InHP, 1.f);
	Velocity = InVelocity;
	GoalLoc = GetActorLocation();
	GoalVel = InVelocity;
	NextShotAt = GetWorld() ? GetWorld()->GetTimeSeconds() + 0.5f : 0.f;

	TArray<TObjectPtr<UPrimitiveComponent>> Parts;
	FPGItemVisuals::BuildInto(this, Model, TEXT("WING_DRONE"), DroneModelScale, /*bLights=*/false, Parts);
	// 출격 섬광 — 운용기 배 아래에서 떨어져 나오는 느낌 (판정 없음)
	AFPGFx::Flash(GetWorld(), GetActorLocation(), 260.f, FPGItemVisuals::Hex(TEXT("5CE8FF")) * 6.f, 0.15f);
}

AFPGAircraftPawn* AFPGWingDrone::GetCarrierPawn() const { return CarrierPawn.Get(); }

bool AFPGWingDrone::IsHostileTo(const AFPGWingDrone* Drone, const AFPGAircraftPawn* Viewer)
{
	if (!Drone || !Drone->IsAlive() || !Viewer) { return false; }
	const AFPGAircraftPawn* OwnerPawn = Drone->GetCarrierPawn();
	return OwnerPawn && OwnerPawn != Viewer && !UFPGLoadoutComponent::AreAllies(OwnerPawn, Viewer);
}

void AFPGWingDrone::GetHostileDrones(const UWorld* World, const AFPGAircraftPawn* Viewer, TArray<AFPGWingDrone*>& Out)
{
	Out.Reset();
	for (TFPGActorIterator<AFPGWingDrone> It(World); It; ++It)
	{
		if (IsHostileTo(*It, Viewer)) { Out.Add(*It); }
	}
}

void AFPGWingDrone::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (bDead || DeltaSeconds <= 0.f) { return; }
	if (!HasAuthority()) { return; }
	// 운용기가 사라졌으면 함께 사라집니다 (격추는 운용기 컴포넌트가 OnDeath 에서 먼저 터뜨림)
	if (!CarrierPawn.IsValid() || !Carrier.IsValid()) { Scrap(false); return; }
	// 안전장치 — 운용기가 격추됐는데 아직 남아 있으면 바로 터짐 (D-77)
	if (const UFPGHealthComponent* CH = CarrierPawn->GetHealth(); CH && CH->IsDead()) { BlowUp(); return; }

	if (bStriking) { TickStrike(DeltaSeconds); return; }
	TickFollow(DeltaSeconds);
	TickGun();
}

void AFPGWingDrone::TickFollow(float DeltaSeconds)
{
	// 목표 지점으로 붙는 속도 + 목표 속도 맞추기 → 최고 속도·가속 제한. 짧은 시간 안에 편대·궤도에 자리 잡습니다.
	const float MaxSpeed = Tune(TEXT("WING_DRONE_SPEED_MPS"), 500.f) * M;
	const float Accel = Tune(TEXT("WING_DRONE_ACCEL_MPS2"), 400.f) * M;
	const float Gain = Tune(TEXT("WING_DRONE_FOLLOW_GAIN"), 1.6f);
	const FVector Loc = GetActorLocation();
	// 운용기 순간이동(텔레포트 마커·부활) 뒤 너무 멀면 제자리로 (보이지 않는 거리)
	if (FVector::DistSquared(Loc, GoalLoc) > FMath::Square(12000.f * M))
	{
		SetActorLocation(GoalLoc);
		Velocity = GoalVel;
		return;
	}
	FVector Desired = GoalVel + (GoalLoc - Loc) * Gain;
	Desired = Desired.GetClampedToMaxSize(MaxSpeed);
	const FVector Delta = (Desired - Velocity).GetClampedToMaxSize(Accel * DeltaSeconds);
	Velocity += Delta;
	SetActorLocation(Loc + Velocity * DeltaSeconds);
	if (Velocity.SizeSquared() > FMath::Square(500.f))
	{
		// 진행 방향 + 옆으로 미끄러지는 만큼 살짝 기울임 (보기만)
		FRotator R = Velocity.Rotation();
		const FVector Side = FVector::CrossProduct(FVector::UpVector, Velocity.GetSafeNormal());
		R.Roll = FMath::Clamp(float(FVector::DotProduct(Delta / FMath::Max(DeltaSeconds, 0.001f), Side)) / Accel * -35.f, -45.f, 45.f);
		SetActorRotation(R);
	}
}

void AFPGWingDrone::TickGun()
{
	AActor* T = GunTarget.Get();
	UWorld* World = GetWorld();
	if (!T || !World || !IsAlivePawn(T)) { return; }
	const float Now = World->GetTimeSeconds();
	if (Now < NextShotAt) { return; }

	const float Range = Tune(TEXT("WING_DRONE_GUN_RANGE_M"), 600.f) * M;
	const FVector Loc = GetActorLocation();
	const FVector TLoc = T->GetActorLocation();
	const float Dist = FVector::Dist(Loc, TLoc);
	if (Dist > Range || Dist < 1.f) { return; }
	NextShotAt = Now + FMath::Max(Tune(TEXT("WING_DRONE_GUN_INTERVAL_SEC"), 0.25f), 0.03f);

	// 앞질러 쏘기 — 탄 속도로 날아가는 동안 표적이 움직일 거리만큼
	const float BulletSpeed = FMath::Max(Tune(TEXT("WING_DRONE_GUN_SPEED_MPS"), 1500.f) * M, 1000.f);
	const FVector TVel = VelocityOf(T);
	const FVector Aim = (TLoc + TVel * (Dist / BulletSpeed) - Loc).GetSafeNormal();
	const FVector Dir = FMath::VRandCone(Aim, FMath::DegreesToRadians(Tune(TEXT("WING_DRONE_GUN_SPREAD_DEG"), 1.5f)));
	const float HitRadius = Tune(TEXT("GUN_HIT_RADIUS_M"), 7.f) * M;

	// 판정은 기총과 같은 방식 — 탄 직선과 표적 중심의 거리 (표적의 앞질러 간 위치 기준)
	const FVector Lead = TLoc + TVel * (Dist / BulletSpeed) - Loc;
	const float Along = FVector::DotProduct(Lead, Dir);
	const bool bHit = Along > 0.f && Along < Range && (Lead - Dir * Along).SizeSquared() <= HitRadius * HitRadius;
	if (bHit)
	{
		UFPGLoadoutComponent::DealDamage(T, Tune(TEXT("WING_DRONE_GUN_DAMAGE"), 2.f), CarrierPawn.Get(), DroneGunId);
		AFPGFx::Flash(World, TLoc, 240.f, FPGItemVisuals::Hex(TEXT("FFE2A8")) * 18.f, 0.05f);
	}
	// 연출 — 작은 섬광 + 예광탄 (판정 없음)
	const FVector Muzzle = Loc + GetActorForwardVector() * 150.f;
	if (AFPGFx* Flash = AFPGFx::Flash(World, Muzzle, 150.f, FPGItemVisuals::Hex(TEXT("FFE7A8")) * 10.f, 0.04f)) { Flash->SetDrift(Velocity, 0.f); }
	if (AFPGFx* Tracer = AFPGFx::Beam(World, Muzzle, Muzzle + Dir * 2500.f, FPGItemVisuals::Hex(TEXT("FF8A5C")) * 8.f, 16.f, FMath::Clamp(Dist / BulletSpeed, 0.05f, 0.3f)))
	{
		Tracer->SetDrift(Dir * BulletSpeed + Velocity, 0.f);
		Tracer->SetHold();
	}
}

void AFPGWingDrone::BeginStrike(AActor* Target, const FVector& Point)
{
	if (bDead || bStriking) { return; }
	bStriking = true;
	StrikeTarget = Target;
	StrikePoint = Point;
	StrikeAge = 0.f;
	GunTarget.Reset();
	// 돌입 신호 — 엔진 불꽃 섬광
	AFPGFx::Flash(GetWorld(), GetActorLocation() - GetActorForwardVector() * 200.f, 420.f, FPGItemVisuals::Hex(TEXT("FFB35C")) * 12.f, 0.12f);
}

void AFPGWingDrone::TickStrike(float DeltaSeconds)
{
	UWorld* World = GetWorld();
	if (!World) { return; }
	StrikeAge += DeltaSeconds;
	const float Speed = Tune(TEXT("WING_DRONE_STRIKE_SPEED_MPS"), 600.f) * M;
	const float Accel = Tune(TEXT("WING_DRONE_STRIKE_ACCEL_MPS2"), 500.f) * M;
	float Turn = Tune(TEXT("WING_DRONE_STRIKE_TURN_DEG_PER_SEC"), 100.f);
	const float Fuse = Tune(TEXT("WING_DRONE_STRIKE_FUSE_M"), 30.f) * M;
	const FVector Loc = GetActorLocation();
	FVector Dir = Velocity.GetSafeNormal();
	if (Dir.IsNearlyZero()) { Dir = GetActorForwardVector(); }

	AActor* T = StrikeTarget.Get();
	if (T && !IsAlivePawn(T)) { StrikeTarget.Reset(); T = nullptr; StrikePoint = Loc + Dir * 1500.f * M; }
	// 플레어 — 유도를 잃고 직진 (군집 드론·미사일과 같은 대응 수단, docs/06 §6.7 원칙1)
	if (T)
	{
		const UFPGLoadoutComponent* TL = Cast<AFPGAircraftPawn>(T) ? Cast<AFPGAircraftPawn>(T)->GetLoadout() : nullptr;
		if (TL && TL->IsFlaring())
		{
			StrikeTarget.Reset();
			T = nullptr;
			StrikePoint = Loc + Dir * 1500.f * M;
			if (UFPGMatchStats* S = UFPGMatchStats::Get(this))
			{
				S->Record(EFPGMatchEvent::Info, CarrierPawn.Get(), nullptr, DroneStrikeId, 0.f, TEXT("드론 자폭 — 플레어에 유도를 잃음"));
			}
		}
	}

	FVector Aim = StrikePoint;
	if (T)
	{
		const FVector TLoc = T->GetActorLocation();
		const float Lead = FMath::Min(FVector::Dist(TLoc, Loc) / FMath::Max(Velocity.Size(), Speed * 0.5f), 1.5f);
		Aim = TLoc + VelocityOf(T) * Lead;
		// 쫓기는 쪽에 W1(록온 당함) 경고 — 긴급 위협 경보(D-75)가 이어받습니다
		if (UFPGLoadoutComponent* TL = Cast<AFPGAircraftPawn>(T)->GetLoadout()) { TL->Warn(EFPGWarn::Lock, 0.3f); }
	}
	// 종말 유도 — 가까우면 회전을 크게 키우고, 기수에서 비낀 만큼 감속해 회전 반경을 줄입니다.
	// (공격 모드 궤도 반경 250 m 가 돌입 회전 반경 ≈ 340 m 보다 작아, 표적 둘레를 맴돌기만 하던 문제)
	const FVector ToAim = (Aim - Loc).GetSafeNormal();
	float SpeedGoal = Speed;
	if (FVector::DistSquared(Aim, Loc) <= FMath::Square(Tune(TEXT("WING_DRONE_STRIKE_TERMINAL_M"), 400.f) * M))
	{
		Turn *= FMath::Max(Tune(TEXT("WING_DRONE_STRIKE_TERMINAL_TURN_MULT"), 5.f), 1.f);
		const float MinRatio = FMath::Clamp(Tune(TEXT("WING_DRONE_STRIKE_TERMINAL_MIN_SPEED_RATIO"), 0.4f), 0.1f, 1.f);
		SpeedGoal = Speed * FMath::Lerp(MinRatio, 1.f, FMath::Max(float(FVector::DotProduct(Dir, ToAim)), 0.f));
	}
	Dir = FMath::VInterpNormalRotationTo(Dir, ToAim, DeltaSeconds, Turn);
	const float NewSpeed = FMath::FInterpConstantTo(float(Velocity.Size()), SpeedGoal, DeltaSeconds, Accel);
	Velocity = Dir * NewSpeed;
	const FVector NewLoc = Loc + Velocity * DeltaSeconds;

	// 지형·건물에 닿으면 그 자리에서
	FHitResult Hit;
	FCollisionQueryParams Q(SCENE_QUERY_STAT(FPGDroneStrike), false, this);
	Q.AddIgnoredActor(CarrierPawn.Get());
	if (World->LineTraceSingleByChannel(Hit, Loc, NewLoc, ECC_Visibility, Q) && Hit.bBlockingHit && !Cast<AFPGAircraftPawn>(Hit.GetActor()))
	{
		SetActorLocation(Hit.Location);
		Detonate();
		return;
	}
	SetActorLocationAndRotation(NewLoc, Velocity.Rotation());

	// 근접 신관 — 이번 프레임 지나온 선분 기준 (빠른 속도에 표적을 뚫고 지나가지 않게)
	const bool bNearTarget = T && FMath::PointDistToSegment(T->GetActorLocation(), Loc, NewLoc) <= Fuse;
	const bool bAtPoint = !T && FMath::PointDistToSegment(StrikePoint, Loc, NewLoc) <= Fuse;
	if (bNearTarget || bAtPoint || StrikeAge >= Tune(TEXT("WING_DRONE_STRIKE_MAX_SEC"), 8.f))
	{
		Detonate();
		return;
	}

	// 돌입 연기 꼬리 (판정 없음)
	if (World->GetTimeSeconds() >= NextTrailAt)
	{
		NextTrailAt = World->GetTimeSeconds() + 0.05f;
		if (AFPGFx* S = AFPGFx::Smoke(World, Loc - Dir * 250.f, 320.f, FLinearColor(0.55f, 0.55f, 0.57f, 0.5f), 0.9f, 0.4f)) { S->SetDrift(Velocity * 0.1f, 0.f); }
	}
}

void AFPGWingDrone::Detonate()
{
	if (bDead) { return; }
	bDead = true;
	UWorld* World = GetWorld();
	const FVector Loc = GetActorLocation();
	AFPGAircraftPawn* OwnerPawn = CarrierPawn.Get();
	const float Radius = Tune(TEXT("WING_DRONE_BLAST_RADIUS_M"), 120.f) * M;
	const float Damage = Tune(TEXT("WING_DRONE_BLAST_DAMAGE"), 55.f);
	const float Edge = FMath::Clamp(Tune(TEXT("WING_DRONE_BLAST_EDGE_RATIO"), 0.5f), 0.f, 1.f);

	int32 Victims = 0;
	if (OwnerPawn && OwnerPawn->GetLoadout())
	{
		// 적만 맞습니다 — 아군·운용기 자신은 안전 (DT_Mode 아군 오사 없음)
		for (AFPGAircraftPawn* E : OwnerPawn->GetLoadout()->GetEnemies())
		{
			const float D = FVector::Dist(E->GetActorLocation(), Loc);
			if (D > Radius) { continue; }
			const float Dmg = Damage * FMath::Lerp(1.f, Edge, D / FMath::Max(Radius, 1.f));
			if (UFPGLoadoutComponent::DealDamage(E, Dmg, OwnerPawn, DroneStrikeId) > 0.f) { ++Victims; }
		}
		// 폭발 반경 안의 적 드론도 부서집니다
		TArray<AFPGWingDrone*> Hostile;
		GetHostileDrones(World, OwnerPawn, Hostile);
		for (AFPGWingDrone* D : Hostile)
		{
			if (D != this && FVector::DistSquared(D->GetActorLocation(), Loc) <= Radius * Radius) { D->Scrap(true); }
		}
	}

	// 강한 공중 폭발 연출 (D-67 묶음 ×1.8) + 충격파 구
	AFPGFx::Blast(World, Loc, EFPGBlast::Warhead, Velocity * 0.25f, 1.8f);
	AFPGFx::Burst(World, Loc, Radius * 2.f, FLinearColor(1.f, 0.55f, 0.2f, 0.25f), 0.45f);
	FPGSounds::PlayNearFar(this, EFPGSfx::Explosion_Air_Near, EFPGSfx::Explosion_Air_Far, Loc, 1.f);
	if (UFPGMatchStats* S = UFPGMatchStats::Get(this))
	{
		S->Record(EFPGMatchEvent::ItemEffect, OwnerPawn, nullptr, DroneStrikeId, Victims,
			FString::Printf(TEXT("%s 드론 자폭 — 반경 %.0f m 안 %d기 피해"), *NameOf(OwnerPawn), Radius / M, Victims));
	}
	if (UFPGDroneCarrierComponent* C = Carrier.Get()) { C->NotifyDroneLost(this); }
	Destroy();
}

void AFPGWingDrone::TakeHit(float Amount, AActor* By)
{
	if (bDead || Amount <= 0.f) { return; }
	HP -= Amount;
	AFPGFx::Flash(GetWorld(), GetActorLocation(), 200.f, FPGItemVisuals::Hex(TEXT("FFE2A8")) * 14.f, 0.05f);
	if (HP > 0.f) { return; }
	if (UFPGMatchStats* S = UFPGMatchStats::Get(this))
	{
		S->Record(EFPGMatchEvent::Info, By, CarrierPawn.Get(), NAME_None, 0.f,
			FString::Printf(TEXT("%s 이(가) %s 의 드론을 격추"), *NameOf(By), *NameOf(CarrierPawn.Get())));
	}
	Scrap(true);
}

void AFPGWingDrone::Scrap(bool bEffect)
{
	if (bDead) { return; }
	bDead = true;
	if (bEffect && GetWorld())
	{
		AFPGFx::Blast(GetWorld(), GetActorLocation(), EFPGBlast::Dud, Velocity * 0.3f, 0.8f);
		FPGSounds::PlayNearFar(this, EFPGSfx::Explosion_Air_Near, EFPGSfx::Explosion_Air_Far, GetActorLocation(), 0.35f);
	}
	if (UFPGDroneCarrierComponent* C = Carrier.Get()) { C->NotifyDroneLost(this); }
	Destroy();
}

void AFPGWingDrone::BlowUp()
{
	if (bDead) { return; }
	bDead = true;
	if (UWorld* World = GetWorld())
	{
		// 자폭(×1.8)보다 한 단계 작은 탄두 폭발 — 운용기 폭발과 함께 사방에서 터지는 느낌. 판정 없음.
		AFPGFx::Blast(World, GetActorLocation(), EFPGBlast::Warhead, Velocity * 0.3f, 1.2f);
		FPGSounds::PlayNearFar(this, EFPGSfx::Explosion_Air_Near, EFPGSfx::Explosion_Air_Far, GetActorLocation(), 0.7f);
	}
	if (UFPGDroneCarrierComponent* C = Carrier.Get()) { C->NotifyDroneLost(this); }
	Destroy();
}

// ─────────────────────────────────────────────────────────────
// UFPGDroneCarrierComponent
// ─────────────────────────────────────────────────────────────

const FName UFPGDroneCarrierComponent::PerkId(TEXT("DRONE_CARRIER"));

UFPGDroneCarrierComponent::UFPGDroneCarrierComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
}

UFPGDroneCarrierComponent* UFPGDroneCarrierComponent::Of(const AActor* Actor)
{
	return Actor ? Actor->FindComponentByClass<UFPGDroneCarrierComponent>() : nullptr;
}

AFPGAircraftPawn* UFPGDroneCarrierComponent::GetPawn() const { return Cast<AFPGAircraftPawn>(GetOwner()); }
float UFPGDroneCarrierComponent::Tune(const TCHAR* Key, float Fallback) const { return FPGItems::Combat(this, Key, Fallback); }
float UFPGDroneCarrierComponent::Now() const { return GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f; }

bool UFPGDroneCarrierComponent::IsCarrier() const
{
	const AFPGAircraftPawn* P = GetPawn();
	return P && P->GetLoadout() && P->GetLoadout()->HasPerk(PerkId) && P->GetHealth() && !P->GetHealth()->IsDead();
}

int32 UFPGDroneCarrierComponent::GetCapacity() const
{
	return FMath::Clamp(FMath::RoundToInt(Tune(TEXT("WING_DRONE_COUNT"), 3.f)), 1, 6);
}

int32 UFPGDroneCarrierComponent::GetAliveCount() const
{
	int32 N = 0;
	for (const TWeakObjectPtr<AFPGWingDrone>& D : Drones) { if (D.IsValid() && D->IsAlive()) { ++N; } }
	return N;
}

int32 UFPGDroneCarrierComponent::GetReadyCount() const
{
	int32 N = 0;
	for (const TWeakObjectPtr<AFPGWingDrone>& D : Drones) { if (D.IsValid() && D->IsAlive() && !D->IsStriking()) { ++N; } }
	return N;
}

float UFPGDroneCarrierComponent::GetRebuildRemaining() const
{
	return NextRebuildAt < 0.f ? 0.f : FMath::Max(0.f, NextRebuildAt - Now());
}

float UFPGDroneCarrierComponent::GetRebuildTotal() const { return Tune(TEXT("WING_DRONE_REBUILD_SEC"), 20.f); }

void UFPGDroneCarrierComponent::GetDrones(TArray<AFPGWingDrone*>& Out) const
{
	Out.Reset();
	for (const TWeakObjectPtr<AFPGWingDrone>& D : Drones) { if (D.IsValid() && D->IsAlive()) { Out.Add(D.Get()); } }
}

void UFPGDroneCarrierComponent::Order(const FString& Text)
{
	LastOrderAt = Now();
	LastOrderText = Text;
}

void UFPGDroneCarrierComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	ClearDrones(false);
	Super::EndPlay(EndPlayReason);
}

void UFPGDroneCarrierComponent::ClearDrones(bool bBlowUp)
{
	// 배열을 먼저 비워 Scrap → NotifyDroneLost 가 재생산 시계를 걸지 않게 합니다.
	TArray<TWeakObjectPtr<AFPGWingDrone>> Old = MoveTemp(Drones);
	Drones.Reset();
	for (TWeakObjectPtr<AFPGWingDrone>& D : Old)
	{
		if (!D.IsValid()) { continue; }
		if (bBlowUp) { D->BlowUp(); }
		else { D->Scrap(false); }
	}
	NextRebuildAt = -1.f;
}

void UFPGDroneCarrierComponent::BeginPlay()
{
	Super::BeginPlay();
	if (const AFPGAircraftPawn* Me = GetPawn())
	{
		if (UFPGHealthComponent* H = Me->GetHealth()) { H->OnDeath.AddUObject(this, &UFPGDroneCarrierComponent::HandleCarrierDeath); }
	}
}

void UFPGDroneCarrierComponent::HandleCarrierDeath(AActor* /*Killer*/)
{
	// 운용기 폭발과 같은 프레임에 드론도 모두 폭발 (D-77) — 돌입 중인 드론 포함, 피해는 없음
	AFPGAircraftPawn* Me = GetPawn();
	if (!Me || !Me->HasAuthority() || Drones.Num() == 0) { return; }
	const int32 Alive = GetAliveCount();
	ClearDrones(/*bBlowUp=*/true);
	bDeployed = false;
	AttackTarget.Reset();
	Spotted.Reset();
	if (Alive > 0)
	{
		if (UFPGMatchStats* S = UFPGMatchStats::Get(this))
		{
			S->Record(EFPGMatchEvent::Info, Me, nullptr, NAME_None, float(Alive),
				FString::Printf(TEXT("%s 격추 — 드론 %d기 함께 폭발"), *NameOf(Me), Alive));
		}
	}
}

void UFPGDroneCarrierComponent::ResetForRespawn()
{
	ClearDrones(false);
	bDeployed = false;
	Mode = EFPGDroneMode::Escort;
	AttackTarget.Reset();
	Spotted.Reset();
	NextBotStrikeAt = 0.f;
}

void UFPGDroneCarrierComponent::NotifyDroneLost(AFPGWingDrone* Drone)
{
	for (TWeakObjectPtr<AFPGWingDrone>& D : Drones) { if (D.Get() == Drone) { D.Reset(); } }
	if (NextRebuildAt < 0.f && Drones.Num() > 0) { NextRebuildAt = Now() + GetRebuildTotal(); }
}

void UFPGDroneCarrierComponent::SpawnDrone(int32 Slot)
{
	AFPGAircraftPawn* Me = GetPawn();
	UWorld* World = GetWorld();
	if (!Me || !World || !Drones.IsValidIndex(Slot)) { return; }
	// 운용기 배 아래·조금 뒤에서 떨어져 나옵니다
	const FVector At = Me->GetActorLocation() - Me->GetActorUpVector() * 400.f - Me->GetActorForwardVector() * 600.f
		+ Me->GetActorRightVector() * (Slot - (GetCapacity() - 1) * 0.5f) * 500.f;
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	P.Owner = Me;
	if (AFPGWingDrone* D = World->SpawnActor<AFPGWingDrone>(At, Me->GetActorRotation(), P))
	{
		D->Init(this, Slot, Tune(TEXT("WING_DRONE_HP"), 30.f), VelocityOf(Me));
		Drones[Slot] = D;
	}
}

bool UFPGDroneCarrierComponent::IsUsableTarget(const AActor* T, float MaxRangeCm) const
{
	const AFPGAircraftPawn* Me = GetPawn();
	const AFPGAircraftPawn* TP = Cast<AFPGAircraftPawn>(T);
	if (!Me || !TP || TP == Me || !IsAlivePawn(TP) || UFPGLoadoutComponent::AreAllies(Me, TP)) { return false; }
	if (!CanSee(Me, TP)) { return false; }
	return FVector::DistSquared(Me->GetActorLocation(), TP->GetActorLocation()) <= FMath::Square(MaxRangeCm);
}

AActor* UFPGDroneCarrierComponent::FindNearestEnemy(float MaxRangeCm, float ConeDot) const
{
	const AFPGAircraftPawn* Me = GetPawn();
	if (!Me || !Me->GetLoadout()) { return nullptr; }
	AActor* Best = nullptr;
	float BestD2 = FMath::Square(MaxRangeCm);
	for (AFPGAircraftPawn* E : Me->GetLoadout()->GetEnemies())
	{
		if (!CanSee(Me, E)) { continue; }
		const FVector To = E->GetActorLocation() - Me->GetActorLocation();
		const float D2 = To.SizeSquared();
		if (D2 > BestD2) { continue; }
		if (ConeDot > -1.f && FVector::DotProduct(To.GetSafeNormal(), Me->GetActorForwardVector()) < ConeDot) { continue; }
		BestD2 = D2;
		Best = E;
	}
	return Best;
}

void UFPGDroneCarrierComponent::CycleMode()
{
	switch (Mode)
	{
	case EFPGDroneMode::Escort: SetMode(EFPGDroneMode::Attack); break;
	case EFPGDroneMode::Attack: SetMode(EFPGDroneMode::Scout); break;
	default:                    SetMode(EFPGDroneMode::Escort); break;
	}
}

void UFPGDroneCarrierComponent::SetMode(EFPGDroneMode NewMode, AActor* Target)
{
	const AFPGAircraftPawn* Me = GetPawn();
	if (!Me || !Me->HasAuthority()) { return; }
	Mode = NewMode;
	AttackTarget.Reset();
	if (Mode == EFPGDroneMode::Attack)
	{
		const float Range = Tune(TEXT("WING_DRONE_ATTACK_RANGE_M"), 3000.f) * M;
		const UFPGLoadoutComponent* L = Me->GetLoadout();
		// 표적 우선순위: 지정 → 록온 완료 → 추적 중 → 기수 앞 70° 안 가장 가까운 적 → 사방 가장 가까운 적
		for (AActor* Candidate : { Target, L ? L->GetLockTarget() : nullptr, L ? L->GetLockCandidate() : nullptr })
		{
			if (Candidate && IsUsableTarget(Candidate, Range)) { AttackTarget = Candidate; break; }
		}
		if (!AttackTarget.IsValid()) { AttackTarget = FindNearestEnemy(Range, FMath::Cos(FMath::DegreesToRadians(35.f))); }
		if (!AttackTarget.IsValid()) { AttackTarget = FindNearestEnemy(Range, -1.f); }
		NextReacquireAt = Now() + 0.5f;
	}
	switch (Mode)
	{
	case EFPGDroneMode::Attack:
		Order(AttackTarget.IsValid() ? FString::Printf(TEXT("드론 공격 — %s"), *NameOf(AttackTarget.Get())) : FString(TEXT("드론 공격 — 표적 찾는 중")));
		break;
	case EFPGDroneMode::Scout: Order(TEXT("드론 정찰 — 앞으로 펼침")); break;
	default:                   Order(TEXT("드론 호위 — 내 곁으로")); break;
	}
}

bool UFPGDroneCarrierComponent::Strike(AActor* Preferred, AFPGWingDrone* PreferDrone)
{
	AFPGAircraftPawn* Me = GetPawn();
	if (!Me || !Me->HasAuthority() || !IsCarrier()) { return false; }
	const float Range = Tune(TEXT("WING_DRONE_STRIKE_RANGE_M"), 2500.f) * M;
	const UFPGLoadoutComponent* L = Me->GetLoadout();

	// 표적 — 지정 → 록온 완료 → 추적 중 → 공격 표적 → 기수 앞 80° 안 → 기수 앞 반구
	AActor* Target = nullptr;
	for (AActor* Candidate : { Preferred, L ? L->GetLockTarget() : nullptr, L ? L->GetLockCandidate() : nullptr, AttackTarget.Get() })
	{
		if (Candidate && IsUsableTarget(Candidate, Range)) { Target = Candidate; break; }
	}
	if (!Target) { Target = FindNearestEnemy(Range, FMath::Cos(FMath::DegreesToRadians(40.f))); }
	if (!Target) { Target = FindNearestEnemy(Range, 0.f); }
	const FVector Point = Me->GetActorLocation() + Me->GetActorForwardVector() * Range * 0.5f;
	const FVector Goal = Target ? Target->GetActorLocation() : Point;

	// 보낼 드론 — 드론 카메라로 보던 드론(D-77)이 준비돼 있으면 그것, 아니면 돌입 중이 아닌 것 중 표적에 가장 가까운 것
	AFPGWingDrone* Pick = nullptr;
	float BestD2 = TNumericLimits<float>::Max();
	if (PreferDrone && PreferDrone->IsAlive() && !PreferDrone->IsStriking() && PreferDrone->GetCarrierPawn() == Me) { Pick = PreferDrone; }
	for (const TWeakObjectPtr<AFPGWingDrone>& D : Drones)
	{
		if (Pick && Pick == PreferDrone) { break; }   // 보던 드론으로 정함
		if (!D.IsValid() || !D->IsAlive() || D->IsStriking()) { continue; }
		const float D2 = FVector::DistSquared(D->GetActorLocation(), Goal);
		if (D2 < BestD2) { BestD2 = D2; Pick = D.Get(); }
	}
	if (!Pick)
	{
		Order(TEXT("자폭할 드론이 없습니다"));
		return false;
	}
	Pick->BeginStrike(Target, Point);
	LastStrikeDrone = Pick;
	Order(Target ? FString::Printf(TEXT("드론 자폭 돌입 — %s"), *NameOf(Target)) : FString(TEXT("드론 자폭 돌입 — 전방")));
	if (UFPGMatchStats* S = UFPGMatchStats::Get(this))
	{
		S->Record(EFPGMatchEvent::ItemUse, Me, Target, DroneStrikeId, 0.f,
			FString::Printf(TEXT("%s 드론 자폭 돌입 → %s"), *NameOf(Me), Target ? *NameOf(Target) : TEXT("전방")));
	}
	return true;
}

void UFPGDroneCarrierComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	AFPGAircraftPawn* Me = GetPawn();
	if (!Me || !Me->HasAuthority()) { return; }

	// 운용기가 아니거나(다른 기체·격추·탈락) 숨겨졌으면 드론을 거둡니다. 격추면 함께 부서지는 연출.
	// 리플레이(D-74) 재생 중인 기체는 궤적만 따라가므로 드론을 띄우지 않습니다 (재생 화면에서 피해가 나지 않게).
	if (!IsCarrier() || Me->IsHidden() || AFPGReplayDirector::Get(GetWorld()))
	{
		if (Drones.Num() > 0) { ClearDrones(/*bEffect=*/Me->GetHealth() && Me->GetHealth()->IsDead()); }
		bDeployed = false;
		Mode = EFPGDroneMode::Escort;
		AttackTarget.Reset();
		Spotted.Reset();
		return;
	}

	// 출격 — 처음엔 한꺼번에, 그 뒤 잃은 드론은 WING_DRONE_REBUILD_SEC 마다 한 기씩
	const int32 Cap = GetCapacity();
	if (Drones.Num() != Cap) { Drones.SetNum(Cap); }
	if (!bDeployed)
	{
		for (int32 i = 0; i < Cap; ++i) { if (!Drones[i].IsValid()) { SpawnDrone(i); } }
		bDeployed = true;
		NextRebuildAt = -1.f;
	}
	else
	{
		int32 Missing = INDEX_NONE;
		for (int32 i = 0; i < Cap; ++i) { if (!Drones[i].IsValid() || !Drones[i]->IsAlive()) { Missing = i; break; } }
		if (Missing == INDEX_NONE) { NextRebuildAt = -1.f; }
		else if (NextRebuildAt < 0.f) { NextRebuildAt = Now() + GetRebuildTotal(); }
		else if (Now() >= NextRebuildAt)
		{
			SpawnDrone(Missing);
			NextRebuildAt = -1.f;
			for (int32 i = 0; i < Cap; ++i) { if (!Drones[i].IsValid()) { NextRebuildAt = Now() + GetRebuildTotal(); break; } }
		}
	}

	if (Me->IsAutoPiloted()) { TickBot(Me); }
	TickOrders(Me);
	TickRecon(Me);
}

void UFPGDroneCarrierComponent::TickBot(AFPGAircraftPawn* Me)
{
	// 봇(과 자동 조종 테스트) — 교전 상대가 있으면 공격 명령, 가까워지면 한 기씩 자폭
	const UFPGBotPilotComponent* Bot = Me->GetBotPilot();
	AActor* Enemy = Bot ? Bot->GetEnemy() : nullptr;
	const float AttackRange = Tune(TEXT("WING_DRONE_ATTACK_RANGE_M"), 3000.f) * M;
	if (Enemy && IsUsableTarget(Enemy, AttackRange))
	{
		if (Mode != EFPGDroneMode::Attack || AttackTarget.Get() != Enemy) { SetMode(EFPGDroneMode::Attack, Enemy); }
		if (Now() >= NextBotStrikeAt && GetReadyCount() > 0
			&& IsUsableTarget(Enemy, Tune(TEXT("WING_DRONE_BOT_STRIKE_RANGE_M"), 1200.f) * M))
		{
			Strike(Enemy);
			NextBotStrikeAt = Now() + Tune(TEXT("WING_DRONE_BOT_STRIKE_GAP_SEC"), 8.f);
		}
	}
	else if (Mode != EFPGDroneMode::Escort && !AttackTarget.IsValid())
	{
		SetMode(EFPGDroneMode::Escort);
	}
}

void UFPGDroneCarrierComponent::TickOrders(AFPGAircraftPawn* Me)
{
	const float T = Now();
	const FVector MeLoc = Me->GetActorLocation();
	const FVector MeVel = VelocityOf(Me);
	const FMatrix Basis = FRotationMatrix::MakeFromX(Me->GetActorForwardVector());   // 롤 없는 운용기 기준축
	const FVector Fwd = Basis.GetUnitAxis(EAxis::X);
	const FVector Right = Basis.GetUnitAxis(EAxis::Y);
	const FVector Up = Basis.GetUnitAxis(EAxis::Z);
	const float GunRange = Tune(TEXT("WING_DRONE_GUN_RANGE_M"), 600.f) * M;
	const float Leash = Tune(TEXT("WING_DRONE_LEASH_M"), 4500.f) * M;
	const bool bHold = Me->IsInPreMatchHold();

	// 공격 표적 유지 — 죽었거나 안 보이거나 너무 멀면 0.5 초마다 다시 찾음
	if (Mode == EFPGDroneMode::Attack)
	{
		if (AttackTarget.IsValid() && !IsUsableTarget(AttackTarget.Get(), Leash)) { AttackTarget.Reset(); }
		if (!AttackTarget.IsValid() && T >= NextReacquireAt)
		{
			AttackTarget = FindNearestEnemy(Tune(TEXT("WING_DRONE_ATTACK_RANGE_M"), 3000.f) * M, -1.f);
			NextReacquireAt = T + 0.5f;
		}
	}
	AActor* Target = Mode == EFPGDroneMode::Attack ? AttackTarget.Get() : nullptr;
	const int32 N = FMath::Max(Drones.Num(), 1);

	// 가까운 적 (드론 기준, 기총 사거리 안, 우리 편에 보이는 적)
	auto NearestTo = [&](const FVector& From) -> AActor*
	{
		AActor* Best = nullptr;
		float BestD2 = GunRange * GunRange;
		if (!Me->GetLoadout()) { return nullptr; }
		for (AFPGAircraftPawn* E : Me->GetLoadout()->GetEnemies())
		{
			if (!CanSee(Me, E)) { continue; }
			const float D2 = FVector::DistSquared(E->GetActorLocation(), From);
			if (D2 < BestD2) { BestD2 = D2; Best = E; }
		}
		return Best;
	};

	for (int32 i = 0; i < Drones.Num(); ++i)
	{
		AFPGWingDrone* D = Drones[i].Get();
		if (!D || !D->IsAlive() || D->IsStriking()) { continue; }
		const float Phase = 360.f * i / N;
		AActor* Gun = nullptr;
		if (Target)
		{
			// 표적 둘레 궤도 — 세 기가 120° 씩 나눠 돌며 위아래로 출렁임
			const float A = FMath::DegreesToRadians(T * Tune(TEXT("WING_DRONE_ORBIT_DEG_PER_SEC"), 40.f) + Phase);
			const float R = Tune(TEXT("WING_DRONE_ORBIT_RADIUS_M"), 250.f) * M;
			const FVector TVel = VelocityOf(Target);
			const FVector Offset(FMath::Cos(A) * R, FMath::Sin(A) * R, FMath::Sin(A * 2.f) * R * 0.25f);
			D->SetGoal(Target->GetActorLocation() + TVel * 0.25f + Offset, TVel);
			Gun = Target;
		}
		else if (Mode == EFPGDroneMode::Scout)
		{
			// 앞으로 넓게 — 가운데 기준 좌우로 간격을 두고, 조금 위에서
			const float Side = i - (N - 1) * 0.5f;
			const FVector Goal = MeLoc + Fwd * Tune(TEXT("WING_DRONE_SCOUT_AHEAD_M"), 1600.f) * M
				+ Right * Side * Tune(TEXT("WING_DRONE_SCOUT_SPREAD_M"), 900.f) * M + Up * 150.f * M;
			D->SetGoal(Goal, MeVel);
		}
		else
		{
			// 호위 편대 — 운용기 뒤쪽 고리 (반지름 60 m, 위아래 30 m). 가까이 온 적만 쏨.
			const float A = FMath::DegreesToRadians(Phase + 90.f);
			const FVector Local(-70.f * M, FMath::Cos(A) * 60.f * M, FMath::Sin(A) * 30.f * M + 8.f * M);
			D->SetGoal(MeLoc + Fwd * Local.X + Right * Local.Y + Up * Local.Z, MeVel);
			Gun = NearestTo(D->GetActorLocation());
		}
		// 공격 모드 표적이 사거리 밖이면 그동안 가까운 적을 쏨
		if (Gun && FVector::DistSquared(Gun->GetActorLocation(), D->GetActorLocation()) > GunRange * GunRange) { Gun = NearestTo(D->GetActorLocation()); }
		D->SetGunTarget(bHold || Mode == EFPGDroneMode::Scout ? nullptr : Gun);
	}
}

void UFPGDroneCarrierComponent::TickRecon(AFPGAircraftPawn* Me)
{
	const float T = Now();
	Spotted.RemoveAll([T](const FSpot& S) { return !S.Target.IsValid() || S.Until < T || !IsAlivePawn(S.Target.Get()); });
	if (!Me->GetLoadout()) { return; }
	const float Range = Tune(TEXT("WING_DRONE_RECON_RANGE_M"), 1500.f) * M
		* (Mode == EFPGDroneMode::Scout ? Tune(TEXT("WING_DRONE_SCOUT_RANGE_MULT"), 1.6f) : 1.f);
	const float Hold = Tune(TEXT("WING_DRONE_SPOT_HOLD_SEC"), 2.f);
	for (AFPGAircraftPawn* E : Me->GetLoadout()->GetEnemies())
	{
		bool bSeen = false;
		for (const TWeakObjectPtr<AFPGWingDrone>& D : Drones)
		{
			if (D.IsValid() && D->IsAlive() && FVector::DistSquared(D->GetActorLocation(), E->GetActorLocation()) <= Range * Range) { bSeen = true; break; }
		}
		if (!bSeen) { continue; }
		FSpot* Existing = Spotted.FindByPredicate([E](const FSpot& S) { return S.Target.Get() == E; });
		if (Existing) { Existing->Until = T + Hold; }
		else { Spotted.Add({ E, T + Hold }); }
	}
}

bool UFPGDroneCarrierComponent::HasSpotted(const AActor* Target) const
{
	if (!Target) { return false; }
	const float T = Now();
	for (const FSpot& S : Spotted) { if (S.Target.Get() == Target && S.Until >= T) { return true; } }
	return false;
}

bool UFPGDroneCarrierComponent::IsSpottedForViewer(const AFPGAircraftPawn* Viewer, const AActor* Target)
{
	if (!Viewer || !Target) { return false; }
	for (TFPGActorIterator<AFPGAircraftPawn> It(Viewer->GetWorld()); It; ++It)
	{
		if (*It != Viewer && !UFPGLoadoutComponent::AreAllies(*It, Viewer)) { continue; }
		if (const UFPGDroneCarrierComponent* C = Of(*It)) { if (C->HasSpotted(Target)) { return true; } }
	}
	return false;
}

bool UFPGDroneCarrierComponent::IsSpottedForTeam(const UWorld* World, int32 Team, const AActor* Target)
{
	if (!World || Team < 0 || !Target) { return false; }
	for (TFPGActorIterator<AFPGAircraftPawn> It(World); It; ++It)
	{
		if (It->GetTeam() != Team) { continue; }
		if (const UFPGDroneCarrierComponent* C = Of(*It)) { if (C->HasSpotted(Target)) { return true; } }
	}
	return false;
}

void UFPGDroneCarrierComponent::GetSpottedForViewer(const AFPGAircraftPawn* Viewer, TArray<AActor*>& Out)
{
	Out.Reset();
	if (!Viewer) { return; }
	for (TFPGActorIterator<AFPGAircraftPawn> It(Viewer->GetWorld()); It; ++It)
	{
		if (*It != Viewer && !UFPGLoadoutComponent::AreAllies(*It, Viewer)) { continue; }
		const UFPGDroneCarrierComponent* C = Of(*It);
		if (!C) { continue; }
		const float T = C->Now();
		for (const FSpot& S : C->Spotted)
		{
			AActor* A = S.Target.Get();
			// 팀전 역할 모드의 완전 스텔스(암살)는 드론에도 안 잡힙니다 — 우리 팀 레이더 판정을 그대로 따름
			if (A && S.Until >= T && IsAlivePawn(A) && CanSee(Viewer, A)) { Out.AddUnique(A); }
		}
	}
}
