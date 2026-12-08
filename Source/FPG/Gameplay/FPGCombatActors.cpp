#include "Gameplay/FPGCombatActors.h"
#include "Core/FPGActorIterator.h"

#include "Gameplay/FPGLoadoutComponent.h"
#include "Core/Audio/FPGSounds.h"
#include "Flight/FPGAircraftPawn.h"
#include "Flight/FlightMovementComponent.h"
#include "Combat/FPGHealthComponent.h"
#include "Items/FPGItemVisuals.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace
{
	UStaticMesh* ShapeMesh(int32 Shape)
	{
		static const TCHAR* Paths[] = {
			TEXT("/Engine/BasicShapes/Cube.Cube"), TEXT("/Engine/BasicShapes/Sphere.Sphere"), TEXT("/Engine/BasicShapes/Cylinder.Cylinder") };
		return LoadObject<UStaticMesh>(nullptr, Paths[FMath::Clamp(Shape, 0, 2)]);
	}

	/** 0 = 일반, 1 = 발광, 2 = 반투명. */
	UMaterialInterface* ShapeMaterial(int32 Kind)
	{
		static const TCHAR* Paths[] = {
			TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"),
			TEXT("/Engine/EngineMaterials/EmissiveMeshMaterial.EmissiveMeshMaterial"),
			TEXT("/Engine/EngineDebugMaterials/M_SimpleTranslucent.M_SimpleTranslucent") };
		return LoadObject<UMaterialInterface>(nullptr, Paths[FMath::Clamp(Kind, 0, 2)]);
	}

	/** 메시 크기를 Size(cm) 로 맞춘 부품 하나. */
	UStaticMeshComponent* MakePart(AActor* Owner, USceneComponent* Parent, int32 Shape, int32 MatKind,
		const FLinearColor& Color, const FVector& Size, const FVector& Offset = FVector::ZeroVector, const FRotator& Rot = FRotator::ZeroRotator)
	{
		UStaticMesh* Mesh = ShapeMesh(Shape);
		UMaterialInterface* Mat = ShapeMaterial(MatKind);
		if (!Owner || !Mesh || !Mat) { return nullptr; }
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(Owner);
		C->SetupAttachment(Parent);
		C->SetStaticMesh(Mesh);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetCastShadow(MatKind == 0);
		C->SetRelativeLocationAndRotation(Offset, Rot);
		C->SetRelativeScale3D(Size / (Mesh->GetBounds().BoxExtent * 2.0));
		UMaterialInstanceDynamic* Mid = UMaterialInstanceDynamic::Create(Mat, Owner);
		Mid->SetVectorParameterValue(TEXT("Color"), Color);
		C->SetMaterial(0, Mid);
		C->RegisterComponent();
		Owner->AddInstanceComponent(C);
		return C;
	}

	bool IsAliveAircraft(const AActor* A)
	{
		const AFPGAircraftPawn* P = Cast<AFPGAircraftPawn>(A);
		return P && P->GetHealth() && !P->GetHealth()->IsDead();
	}

	UFPGLoadoutComponent* LoadoutOf(const AActor* A)
	{
		return A ? A->FindComponentByClass<UFPGLoadoutComponent>() : nullptr;
	}

	FVector VelocityOf(const AActor* A)
	{
		const AFPGAircraftPawn* P = Cast<AFPGAircraftPawn>(A);
		return (P && P->GetFlightMovement()) ? P->GetFlightMovement()->GetStateSnapshot().Velocity : FVector::ZeroVector;
	}
}

// ─────────────────────────────────────────────────────────────
// AFPGFx
// ─────────────────────────────────────────────────────────────

AFPGFx::AFPGFx()
{
	PrimaryActorTick.bCanEverTick = true;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
}

void AFPGFx::Init(int32 Shape, const FLinearColor& Color, bool bInGlass, float Life, bool bInGrow)
{
	Mesh = MakePart(this, GetRootComponent(), Shape, bInGlass ? 2 : 1, Color, FVector(100.0));
	Mid = Mesh ? Cast<UMaterialInstanceDynamic>(Mesh->GetMaterial(0)) : nullptr;
	Lifetime = FMath::Max(Life, 0.02f);
	bGrow = bInGrow;
	bGlass = bInGlass;
	BaseColor = Color;
	SetLifeSpan(Lifetime + 0.05f);
}

AFPGFx* AFPGFx::Beam(UWorld* World, const FVector& A, const FVector& B, const FLinearColor& Glow, float Width, float Life)
{
	if (!World) { return nullptr; }
	const FVector D = B - A;
	AFPGFx* Fx = World->SpawnActor<AFPGFx>((A + B) * 0.5, D.Rotation());
	if (!Fx) { return nullptr; }
	Fx->Init(0, Glow, false, Life, false);
	Fx->BaseScale = FVector(D.Size(), Width, Width) / 100.0;
	if (Fx->Mesh) { Fx->Mesh->SetRelativeScale3D(Fx->BaseScale); }
	return Fx;
}

AFPGFx* AFPGFx::Flash(UWorld* World, const FVector& C, float Diameter, const FLinearColor& Glow, float Life)
{
	if (!World) { return nullptr; }
	AFPGFx* Fx = World->SpawnActor<AFPGFx>(C, FRotator::ZeroRotator);
	if (!Fx) { return nullptr; }
	Fx->Init(1, Glow, false, Life, false);
	Fx->BaseScale = FVector(Diameter / 100.0);
	if (Fx->Mesh) { Fx->Mesh->SetRelativeScale3D(Fx->BaseScale); }
	return Fx;
}

AFPGFx* AFPGFx::Burst(UWorld* World, const FVector& C, float Diameter, const FLinearColor& Color, float Life)
{
	if (!World) { return nullptr; }
	AFPGFx* Fx = World->SpawnActor<AFPGFx>(C, FRotator::ZeroRotator);
	if (!Fx) { return nullptr; }
	Fx->Init(1, Color, true, Life, true);
	Fx->BaseScale = FVector(Diameter / 100.0);
	return Fx;
}

AFPGFx* AFPGFx::Bubble(UWorld* World, const FVector& C, float Diameter, const FLinearColor& Color, float Life)
{
	if (!World) { return nullptr; }
	AFPGFx* Fx = World->SpawnActor<AFPGFx>(C, FRotator::ZeroRotator);
	if (!Fx) { return nullptr; }
	Fx->Init(1, Color, true, Life, false);
	Fx->bHold = true;
	Fx->BaseScale = FVector(Diameter / 100.0);
	if (Fx->Mesh) { Fx->Mesh->SetRelativeScale3D(Fx->BaseScale); }
	return Fx;
}

void AFPGFx::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Age += DeltaSeconds;
	const float T = FMath::Clamp(Age / Lifetime, 0.f, 1.f);
	if (!Mesh) { return; }

	// 따라다니기 · 날아가기 (D-54)
	if (FollowActor.IsValid())
	{
		SetActorLocation(FollowActor->GetActorLocation() + FollowOffset);
	}
	else if (!Drift.IsNearlyZero() || Gravity > 0.f)
	{
		Drift.Z -= Gravity * DeltaSeconds;
		SetActorLocation(GetActorLocation() + Drift * DeltaSeconds);
	}

	if (bHold)
	{
		// 크기 그대로 — 끝 0.3 초(또는 수명의 30%)에만 옅어짐
		const float FadeStart = FMath::Max(Lifetime - 0.3f, Lifetime * 0.7f);
		const float F = Age <= FadeStart ? 1.f : FMath::Clamp(1.f - (Age - FadeStart) / FMath::Max(Lifetime - FadeStart, 0.01f), 0.f, 1.f);
		if (bGlass && Mid)
		{
			FLinearColor C = BaseColor;
			C.A = BaseColor.A * F;
			Mid->SetVectorParameterValue(TEXT("Color"), C);
		}
		else
		{
			Mesh->SetRelativeScale3D(BaseScale * FMath::Max(F, 0.05f));
		}
		return;
	}

	if (bGrow)
	{
		// 0.15 → 1.0 으로 커지며 옅어짐
		Mesh->SetRelativeScale3D(BaseScale * FMath::Lerp(0.15f, 1.f, FMath::Sqrt(T)));
	}
	else
	{
		// 빔·섬광은 굵기만 줄여 사라지게
		const float K = 1.f - T * T;
		Mesh->SetRelativeScale3D(FVector(BaseScale.X, BaseScale.Y * K, BaseScale.Z * K));
	}
	if (bGlass && Mid)
	{
		FLinearColor C = BaseColor;
		C.A = BaseColor.A * (1.f - T);
		Mid->SetVectorParameterValue(TEXT("Color"), C);
	}
}

// ─────────────────────────────────────────────────────────────
// AFPGProjectile
// ─────────────────────────────────────────────────────────────

AFPGProjectile::AFPGProjectile()
{
	PrimaryActorTick.bCanEverTick = true;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
}

void AFPGProjectile::Launch(AActor* InShooter, AActor* InTarget, FName InItemId, float InDamage, float InSpeed, float InRangeCm,
	float InTurnDegPerSec, float InFuseCm, bool bMissileLook)
{
	Shooter = InShooter;
	Target = InTarget;
	ItemId = InItemId;
	Damage = InDamage;
	Speed = FMath::Max(InSpeed, 1000.f);
	TurnRate = InTurnDegPerSec;
	Fuse = InFuseCm;
	LifeLeft = InRangeCm / Speed;
	Velocity = GetActorForwardVector() * Speed;
	bWasGuided = InTarget != nullptr;
	bMissileTrail = bMissileLook;
	// 발사 순간 하얀 연기 뭉치 (D-54)
	if (bMissileLook) { AFPGFx::Burst(GetWorld(), GetActorLocation() - Velocity.GetSafeNormal() * 300.f, 520.f, FLinearColor(0.92f, 0.94f, 0.96f, 0.45f), 0.7f); }

	// 블록아웃 모양 — 흰 동체 + 주황 분사. 실제 크기보다 키워 멀리서도 보이게 합니다.
	const double Len = bMissileLook ? 520.0 : 300.0;
	const double Dia = bMissileLook ? 60.0 : 40.0;
	MakePart(this, Root, 2, 0, FPGItemVisuals::Hex(TEXT("E9EEF3")), FVector(Dia, Dia, Len), FVector::ZeroVector, FRotator(-90, 0, 0));
	MakePart(this, Root, 1, 0, FPGItemVisuals::Hex(bMissileLook ? TEXT("D8323F") : TEXT("EE7A2E")), FVector(Dia * 1.05), FVector(Len * 0.5, 0, 0));
	MakePart(this, Root, 1, 1, FPGItemVisuals::Hex(TEXT("FFB35C")) * 12.f, FVector(Dia * 2.2), FVector(-Len * 0.55, 0, 0));
}

void AFPGProjectile::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	// 연기 꼬리 (D-54) — 미사일은 흰 연기가 길게, 로켓은 주황 짧게. 화면 효과만.
	const float NowT = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f;
	if (NowT >= NextTrail)
	{
		const FVector Tail = GetActorLocation() - Velocity.GetSafeNormal() * (bMissileTrail ? 320.f : 180.f);
		if (bMissileTrail) { AFPGFx::Burst(GetWorld(), Tail, 700.f, FLinearColor(0.9f, 0.92f, 0.95f, 0.38f), 1.1f); }
		else { AFPGFx::Burst(GetWorld(), Tail, 380.f, FLinearColor(1.f, 0.62f, 0.3f, 0.45f), 0.35f); }
		NextTrail = NowT + (bMissileTrail ? 0.035f : 0.05f);
	}

	if (!HasAuthority()) { return; }

	// 유도 — 대상이 플레어 중이면 유도를 잃습니다 (docs/06 D1).
	AActor* T = Target.Get();
	if (T)
	{
		const UFPGLoadoutComponent* TL = LoadoutOf(T);
		if (!IsAliveAircraft(T) || (TL && TL->IsFlaring()))
		{
			bLostTarget = IsAliveAircraft(T);
			Target.Reset();
			T = nullptr;
		}
	}
	if (T && TurnRate > 0.f)
	{
		const FVector ToTarget = T->GetActorLocation() - GetActorLocation();
		const float TimeToHit = ToTarget.Size() / Speed;
		const FVector Aim = (T->GetActorLocation() + VelocityOf(T) * TimeToHit * 0.8f) - GetActorLocation();
		const FVector Cur = Velocity.GetSafeNormal();
		const FVector Des = Aim.GetSafeNormal();
		const float Angle = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(Cur | Des, -1.f, 1.f)));
		const float Step = TurnRate * DeltaSeconds;
		const FQuat Full = FQuat::FindBetweenNormals(Cur, Des);
		const FQuat Part = FQuat::Slerp(FQuat::Identity, Full, Angle > KINDA_SMALL_NUMBER ? FMath::Min(1.f, Step / Angle) : 1.f);
		Velocity = Part.RotateVector(Cur) * Speed;

		// 피격 대상에게 접근 경고 (W1)
		if (UFPGLoadoutComponent* TL = LoadoutOf(T)) { TL->Warn(EFPGWarn::Lock, 0.3f); }
	}

	const FVector OldLoc = GetActorLocation();
	const FVector NewLoc = OldLoc + Velocity * DeltaSeconds;
	SetActorLocationAndRotation(NewLoc, Velocity.Rotation());

	// 근접 신관 — 쏜 사람을 뺀 살아 있는 기체.
	// 이번 프레임에 지나온 **선분 전체**와의 최근접 거리로 판정합니다. 끝점만 보면 프레임이 낮을 때
	// (탄속 630 m/s · 20 fps = 한 프레임 31 m) 신관 반경 14 m 를 건너뛰어 절대 맞지 않습니다
	// — 2026-12-02 아이템 실험실에서 미사일·로켓 피해 0 으로 발견.
	for (TFPGActorIterator<AFPGAircraftPawn> It(GetWorld()); It; ++It)
	{
		if (*It == Shooter.Get() || !IsAliveAircraft(*It)) { continue; }
		// 근접 폭발탄(이지스)은 아군 옆에서 터지지 않습니다 (D-40)
		if (BurstRadius > 0.f && !bFriendlyFire && UFPGLoadoutComponent::AreAllies(*It, Cast<AFPGAircraftPawn>(Shooter.Get()))) { continue; }
		if (FMath::PointDistToSegmentSquared(It->GetActorLocation(), OldLoc, NewLoc) <= FMath::Square(Fuse))
		{
			Explode(*It);
			return;
		}
	}

	LifeLeft -= DeltaSeconds;
	if (LifeLeft <= 0.f) { Explode(nullptr); }
}

void AFPGProjectile::Explode(AActor* Victim)
{
	if (bExploded) { return; }
	bExploded = true;
	if (BurstRadius > 0.f)
	{
		// 광역 폭발 (D-40) — 반경 안 기체 전부. 헤일스톰은 아군·쏜 사람도 맞습니다(사용자 규칙), 이지스는 적만.
		const FVector C = GetActorLocation();
		TArray<AFPGAircraftPawn*> Hit;
		for (TFPGActorIterator<AFPGAircraftPawn> It(GetWorld()); It; ++It)
		{
			if (IsAliveAircraft(*It) && FVector::DistSquared(It->GetActorLocation(), C) <= FMath::Square(BurstRadius)) { Hit.Add(*It); }
		}
		for (AFPGAircraftPawn* P : Hit) { UFPGLoadoutComponent::DealDamage(P, Damage, Shooter.Get(), ItemId, bFriendlyFire); }
		const bool bBig = BurstRadius > 50000.f;
		FPGSounds::PlayNearFar(this, EFPGSfx::Explosion_Air_Near, EFPGSfx::Explosion_Air_Far, C, bBig ? 1.f : 0.8f);
		AFPGFx::Flash(GetWorld(), C, BurstRadius * 0.5f, FPGItemVisuals::Hex(bBig ? TEXT("FFF1C9") : TEXT("9FE3FF")) * (bBig ? 30.f : 14.f), bBig ? 0.6f : 0.35f);
		AFPGFx::Burst(GetWorld(), C, BurstRadius * 2.f, FPGItemVisuals::Hex(bBig ? TEXT("FF8A1F") : TEXT("5CC8FF")) * FLinearColor(1, 1, 1, 0.45f), bBig ? 1.6f : 0.6f);
		Destroy();
		return;
	}
	if (Victim) { UFPGLoadoutComponent::DealDamage(Victim, Damage, Shooter.Get(), ItemId); }
	// 탄두 폭발 — 격추 폭발(기체 효과음)보다 작게. 빗나가 수명이 다한 탄은 더 작게.
	FPGSounds::PlayNearFar(this, EFPGSfx::Explosion_Air_Near, EFPGSfx::Explosion_Air_Far, GetActorLocation(), Victim ? 0.55f : 0.3f);
	AFPGFx::Flash(GetWorld(), GetActorLocation(), Victim ? 1600.f : 900.f, FPGItemVisuals::Hex(TEXT("FFB35C")) * 10.f, 0.35f);
	// 폭발 구 + 연기 (D-54)
	AFPGFx::Burst(GetWorld(), GetActorLocation(), Victim ? 3200.f : 1800.f, FLinearColor(1.f, 0.55f, 0.18f, 0.55f), 0.5f);
	AFPGFx::Burst(GetWorld(), GetActorLocation(), Victim ? 4200.f : 2400.f, FLinearColor(0.32f, 0.32f, 0.34f, 0.45f), 1.6f);
	Destroy();
}

// ─────────────────────────────────────────────────────────────
// AFPGMine
// ─────────────────────────────────────────────────────────────

AFPGMine::AFPGMine()
{
	PrimaryActorTick.bCanEverTick = true;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
}

void AFPGMine::Arm(AActor* InOwner, FName InItemId, float InDamage, float InRadiusCm, float InLife)
{
	Dropper = InOwner;
	ItemId = InItemId;
	Damage = InDamage;
	Radius = InRadiusCm;
	LifeLeft = InLife;
	// 실물보다 크게(지름 약 7 m) — 시속 900 km 에서도 보여야 피할 수 있습니다 (docs/06 §6.7 원칙1).
	FPGItemVisuals::BuildInto(this, Root, TEXT("ITEM_SKY_MINE"), 3.5f, /*bLights=*/true, Parts);
}

void AFPGMine::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Root->AddLocalRotation(FRotator(0.f, 40.f * DeltaSeconds, 0.f));
	if (!HasAuthority()) { return; }

	ArmDelay -= DeltaSeconds;
	LifeLeft -= DeltaSeconds;
	if (LifeLeft <= 0.f) { Destroy(); return; }
	if (ArmDelay > 0.f) { return; }

	for (TFPGActorIterator<AFPGAircraftPawn> It(GetWorld()); It; ++It)
	{
		if (!IsAliveAircraft(*It)) { continue; }
		// 떨어뜨린 사람도 무장 후에는 걸립니다 — 단, 처음 1.5 초는 면제.
		if (*It == Dropper.Get() && LifeLeft > 0.f && ArmDelay > -0.9f) { continue; }
		if (FVector::DistSquared(It->GetActorLocation(), GetActorLocation()) <= FMath::Square(Radius))
		{
			UFPGLoadoutComponent::DealDamage(*It, Damage, Dropper.Get(), ItemId);
			It->ApplySpin(35.f);
			FPGSounds::PlayNearFar(this, EFPGSfx::Explosion_Air_Near, EFPGSfx::Explosion_Air_Far, GetActorLocation(), 0.7f);
			AFPGFx::Flash(GetWorld(), GetActorLocation(), 2400.f, FPGItemVisuals::Hex(TEXT("FF4D5E")) * 10.f, 0.4f);
			Destroy();
			return;
		}
	}
}

// ─────────────────────────────────────────────────────────────
// AFPGDroneSwarm
// ─────────────────────────────────────────────────────────────

AFPGDroneSwarm::AFPGDroneSwarm()
{
	PrimaryActorTick.bCanEverTick = true;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
}

void AFPGDroneSwarm::Launch(AActor* InOwner, AActor* InTarget, FName InItemId, float InTotalDamage, float InLife, int32 Count)
{
	Owner_ = InOwner;
	Target = InTarget;
	ItemId = InItemId;
	LifeLeft = FMath::Max(InLife, 0.1f);
	Dps = InTotalDamage / LifeLeft;

	const int32 Clusters = FMath::Max(1, (Count + 1) / 2);
	for (int32 i = 0; i < Clusters; ++i)
	{
		USceneComponent* Pivot = NewObject<USceneComponent>(this);
		Pivot->SetupAttachment(Root);
		Pivot->RegisterComponent();
		AddInstanceComponent(Pivot);
		TArray<TObjectPtr<UPrimitiveComponent>> Parts;
		FPGItemVisuals::BuildInto(this, Pivot, TEXT("ITEM_DRONE_SWARM"), 1.6f, /*bLights=*/false, Parts);
		Drones.Add(Pivot);
	}
}

void AFPGDroneSwarm::Disperse()
{
	AFPGFx::Burst(GetWorld(), GetActorLocation(), 6000.f, FLinearColor(1.f, 0.7f, 0.3f, 0.4f), 0.6f);
	Destroy();
}

void AFPGDroneSwarm::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Spin += 140.f * DeltaSeconds;

	AActor* T = Target.Get();
	if (!HasAuthority()) { return; }
	LifeLeft -= DeltaSeconds;
	if (!T || !IsAliveAircraft(T) || LifeLeft <= 0.f) { Destroy(); return; }

	// 플레어에 교란 — D-18① 제안을 잠정 적용 (대응 수단이 없으면 §6.7 원칙1 위반)
	if (const UFPGLoadoutComponent* TL = LoadoutOf(T))
	{
		if (TL->IsFlaring()) { Disperse(); return; }
	}

	// 대상을 쫓아가 주위를 돕니다. 속도 520 m/s — 부스트보다 빠름.
	const FVector Goal = T->GetActorLocation();
	const FVector ToGoal = Goal - GetActorLocation();
	const float Dist = ToGoal.Size();
	const float Step = 52000.f * DeltaSeconds;
	SetActorLocation(Dist <= Step ? Goal : GetActorLocation() + ToGoal / Dist * Step);

	for (int32 i = 0; i < Drones.Num(); ++i)
	{
		const float A = FMath::DegreesToRadians(Spin + 360.f * i / Drones.Num());
		Drones[i]->SetRelativeLocation(FVector(FMath::Cos(A) * 4000.f, FMath::Sin(A) * 4000.f, 1200.f * FMath::Sin(A * 2.f)));
	}

	if (UFPGLoadoutComponent* TL = LoadoutOf(T)) { TL->Warn(EFPGWarn::Lock, 0.3f); }

	if (Dist < 15000.f)
	{
		Pending += Dps * DeltaSeconds;
		if (Pending >= 5.f)
		{
			const float Chunk = Pending;
			Pending = 0.f;
			UFPGLoadoutComponent::DealDamage(T, Chunk, Owner_.Get(), ItemId);
			if (Drones.Num() > 0)
			{
				AFPGFx::Beam(GetWorld(), Drones[0]->GetComponentLocation(), T->GetActorLocation(),
					FPGItemVisuals::Hex(TEXT("FF4D5E")) * 6.f, 60.f, 0.12f);
			}
		}
	}
}

// ─────────────────────────────────────────────────────────────
// AFPGSmokeTrail
// ─────────────────────────────────────────────────────────────

AFPGSmokeTrail::AFPGSmokeTrail()
{
	PrimaryActorTick.bCanEverTick = true;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
}

void AFPGSmokeTrail::Start(AActor* InOwner, float InDuration, float InRadiusCm, float InInterval, float InBlindSec)
{
	Emitter = InOwner;
	EmitLeft = InDuration;
	Radius = InRadiusCm;
	Interval = FMath::Max(InInterval, 0.05f);
	BlindSec = InBlindSec;
}

void AFPGSmokeTrail::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	constexpr float PuffLife = 15.f;

	// 방출
	EmitLeft -= DeltaSeconds;
	SinceLast += DeltaSeconds;
	AActor* E = Emitter.Get();
	if (EmitLeft > 0.f && E && SinceLast >= Interval)
	{
		SinceLast = 0.f;
		const FVector At = E->GetActorLocation() - E->GetActorForwardVector() * 3000.f;
		if (UStaticMeshComponent* P = MakePart(this, Root, 1, 2, FLinearColor(0.78f, 0.80f, 0.84f, 0.55f), FVector(Radius * 1.2f)))
		{
			P->SetUsingAbsoluteLocation(true);
			P->SetWorldLocation(At);
			PuffMeshes.Add(P);
			PuffAges.Add(0.f);
		}
	}

	// 퍼프 성장·소멸 + 통과한 적 실명 (내 락온 불가)
	for (int32 i = PuffMeshes.Num() - 1; i >= 0; --i)
	{
		PuffAges[i] += DeltaSeconds;
		UStaticMeshComponent* P = PuffMeshes[i];
		if (!P || PuffAges[i] > PuffLife)
		{
			if (P) { P->DestroyComponent(); }
			PuffMeshes.RemoveAt(i);
			PuffAges.RemoveAt(i);
			continue;
		}
		const float Grow = FMath::Lerp(0.6f, 1.f, FMath::Min(PuffAges[i] / 2.f, 1.f));
		P->SetRelativeScale3D(FVector(Radius * 2.f * Grow / 100.f));
	}

	if (HasAuthority())
	{
		for (TFPGActorIterator<AFPGAircraftPawn> It(GetWorld()); It; ++It)
		{
			if (*It == E || !IsAliveAircraft(*It)) { continue; }
			for (const UStaticMeshComponent* P : PuffMeshes)
			{
				if (P && FVector::DistSquared(P->GetComponentLocation(), It->GetActorLocation()) <= FMath::Square(Radius))
				{
					if (UFPGLoadoutComponent* L = LoadoutOf(*It)) { L->ApplyBlind(BlindSec); }
					break;
				}
			}
		}
	}

	if (EmitLeft <= 0.f && PuffMeshes.Num() == 0) { Destroy(); }
}
