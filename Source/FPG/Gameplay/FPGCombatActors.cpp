#include "Gameplay/FPGCombatActors.h"
#include "Core/FPGActorIterator.h"

#include "Gameplay/FPGLoadoutComponent.h"
#include "Core/Audio/FPGSounds.h"
#include "Flight/FPGAircraftPawn.h"
#include "Flight/FlightMovementComponent.h"
#include "Combat/FPGHealthComponent.h"
#include "Items/FPGItemVisuals.h"

#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/Visual/FPGMaterials.h"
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

	if (TickRealistic(DeltaSeconds, T)) { return; }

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
// 사실적 폭발·연기 (D-67) — 불덩이 · 뭉게 연기 · 불티 · 파편 · 빛
// ─────────────────────────────────────────────────────────────

namespace
{
	/** 구 메시 + 라이브러리 재질 (없으면 MakePart 의 엔진 재질 그대로). */
	void UseLibraryMaterial(AFPGFx* Fx, UStaticMeshComponent* Mesh, TObjectPtr<UMaterialInstanceDynamic>& Mid, FPGMaterials::EKind Kind)
	{
		if (!Mesh || !FPGMaterials::HasLibrary()) { return; }
		if (UMaterialInterface* M = FPGMaterials::Get(Kind))
		{
			Mid = UMaterialInstanceDynamic::Create(M, Fx);
			Mesh->SetMaterial(0, Mid);
		}
	}

	FRotator RandomRot() { return FRotator(FMath::FRandRange(-90.f, 90.f), FMath::FRandRange(0.f, 360.f), FMath::FRandRange(0.f, 360.f)); }
	float EaseOut(float T, float Pow) { return 1.f - FMath::Pow(1.f - FMath::Clamp(T, 0.f, 1.f), Pow); }
}

AFPGFx* AFPGFx::Fireball(UWorld* World, const FVector& C, float Diameter, float Life, float InHeat)
{
	if (!World) { return nullptr; }
	AFPGFx* Fx = World->SpawnActor<AFPGFx>(C, RandomRot());
	if (!Fx) { return nullptr; }
	Fx->Init(1, FLinearColor(1.f, 0.5f, 0.15f, 0.8f), true, Life, false);
	Fx->Mode = EMode::Fireball;
	Fx->Heat = InHeat;
	Fx->StartScale = 0.3f;
	Fx->BaseScale = FVector(Diameter / 100.0);
	UseLibraryMaterial(Fx, Fx->Mesh, Fx->Mid, FPGMaterials::EKind::Fireball);
	if (Fx->Mid)
	{
		Fx->Mid->SetScalarParameterValue(TEXT("Seed"), FMath::FRandRange(0.f, 100.f));
		Fx->Mid->SetScalarParameterValue(TEXT("Heat"), InHeat);
		Fx->Mid->SetScalarParameterValue(TEXT("Age"), 0.f);
	}
	if (Fx->Mesh) { Fx->Mesh->SetRelativeScale3D(Fx->BaseScale * Fx->StartScale); }
	return Fx;
}

AFPGFx* AFPGFx::Smoke(UWorld* World, const FVector& C, float Diameter, const FLinearColor& Color, float Life, float InStartScale)
{
	if (!World) { return nullptr; }
	AFPGFx* Fx = World->SpawnActor<AFPGFx>(C, RandomRot());
	if (!Fx) { return nullptr; }
	Fx->Init(1, Color, true, Life, false);
	Fx->Mode = EMode::Smoke;
	Fx->StartScale = InStartScale;
	Fx->BaseScale = FVector(Diameter / 100.0);
	UseLibraryMaterial(Fx, Fx->Mesh, Fx->Mid, FPGMaterials::EKind::Smoke);
	if (Fx->Mid)
	{
		Fx->Mid->SetScalarParameterValue(TEXT("Seed"), FMath::FRandRange(0.f, 100.f));
		FLinearColor C0 = Color; C0.A = 0.f;
		Fx->Mid->SetVectorParameterValue(TEXT("Color"), C0);
		// 흰 연기는 빛을 많이 흩뜨려 그늘에서도 하얗게 보임 — 반투명 조명이 어두운 만큼 스스로 조금 밝힘
		const float Lum = Color.GetLuminance();
		Fx->Mid->SetVectorParameterValue(TEXT("Glow"), Lum > 0.5f ? FLinearColor(Color.R, Color.G, Color.B) * 0.3f * Lum : FLinearColor::Black);
	}
	if (Fx->Mesh) { Fx->Mesh->SetRelativeScale3D(Fx->BaseScale * InStartScale); }
	return Fx;
}

AFPGFx* AFPGFx::SmokeStreak(UWorld* World, const FVector& A, const FVector& B, float Diameter, const FLinearColor& Color, float Life, float InStartScale)
{
	const FVector D = B - A;
	AFPGFx* Fx = Smoke(World, (A + B) * 0.5, Diameter, Color, Life, InStartScale);
	if (!Fx) { return nullptr; }
	Fx->SetActorRotation(D.IsNearlyZero() ? RandomRot() : FRotator(D.Rotation().Pitch, D.Rotation().Yaw, FMath::FRandRange(0.f, 360.f)));
	Fx->bStreak = true;
	if (Fx->Mid && !D.IsNearlyZero()) { Fx->Mid->SetVectorParameterValue(TEXT("Axis"), FLinearColor(D.GetSafeNormal())); }
	Fx->BaseScale = FVector((D.Size() * 2.2f + Diameter) / 100.0, Diameter / 100.0, Diameter / 100.0);   // 앞뒤로 겹쳐 끊김 없게
	if (Fx->Mesh) { Fx->Mesh->SetRelativeScale3D(FVector(Fx->BaseScale.X, Fx->BaseScale.Y * InStartScale, Fx->BaseScale.Z * InStartScale)); }
	return Fx;
}

AFPGFx* AFPGFx::Spark(UWorld* World, const FVector& C, const FVector& Velocity, float Length, const FLinearColor& Glow, float Life)
{
	if (!World) { return nullptr; }
	AFPGFx* Fx = World->SpawnActor<AFPGFx>(C, Velocity.Rotation());
	if (!Fx) { return nullptr; }
	Fx->Init(0, Glow, false, Life, false);
	Fx->Mode = EMode::Spark;
	Fx->BaseScale = FVector(Length, Length * 0.06f, Length * 0.06f) / 100.0;
	Fx->Drift = Velocity;
	Fx->Gravity = 980.f;
	if (Fx->Mesh) { Fx->Mesh->SetRelativeScale3D(Fx->BaseScale); }
	return Fx;
}

AFPGFx* AFPGFx::Debris(UWorld* World, const FVector& C, const FVector& Velocity, float Size, bool bBurning, float Life)
{
	if (!World) { return nullptr; }
	AFPGFx* Fx = World->SpawnActor<AFPGFx>(C, RandomRot());
	if (!Fx) { return nullptr; }
	Fx->Mode = EMode::Debris;
	Fx->Mesh = MakePart(Fx, Fx->GetRootComponent(), 0, 0, FLinearColor(0.05f, 0.05f, 0.055f),
		FVector(Size, Size * FMath::FRandRange(0.3f, 0.8f), Size * FMath::FRandRange(0.08f, 0.25f)));
	Fx->Lifetime = FMath::Max(Life, 0.05f);
	Fx->SetLifeSpan(Fx->Lifetime + 0.05f);
	Fx->Drift = Velocity;
	Fx->Gravity = 980.f;
	Fx->Spin = FRotator(FMath::FRandRange(-400.f, 400.f), FMath::FRandRange(-400.f, 400.f), FMath::FRandRange(-400.f, 400.f));
	if (bBurning)
	{
		Fx->SetTrail(0.06f, FLinearColor(0.08f, 0.075f, 0.07f, 0.5f), Size * 6.f, 2.4f, Size * 2.5f);
	}
	return Fx;
}

void AFPGFx::AddLight(const FLinearColor& Color, float Intensity, float Radius)
{
	UPointLightComponent* L = NewObject<UPointLightComponent>(this);
	L->SetupAttachment(GetRootComponent());
	L->SetIntensityUnits(ELightUnits::Candelas);
	L->SetIntensity(Intensity);
	L->SetLightColor(Color);
	L->SetAttenuationRadius(Radius);
	L->SetCastShadows(false);
	L->RegisterComponent();
	AddInstanceComponent(L);
	Light = L;
	LightBase = Intensity;
}

void AFPGFx::SetTrail(float Interval, const FLinearColor& SmokeColor, float SmokeDiameter, float SmokeLife, float FireDiameter)
{
	TrailEvery = FMath::Max(Interval, 0.02f);
	TrailColor = SmokeColor;
	TrailDia = SmokeDiameter;
	TrailLife = SmokeLife;
	TrailFire = FireDiameter;
	TrailLast = GetActorLocation();
}

AFPGFx* AFPGFx::Flare(UWorld* World, const FVector& C, const FVector& Velocity, float Life)
{
	// 마그네슘 플레어 — 눈부신 흰노랑 점 + 굵은 흰 연기 꼬리, 아래로 휘며 떨어짐
	AFPGFx* F = Flash(World, C, 200.f, FLinearColor(1.f, 0.86f, 0.62f) * 80.f, Life);
	if (!F) { return nullptr; }
	F->SetDrift(Velocity, 1200.f);
	F->SetHold();
	F->SetTrail(0.05f, FLinearColor(0.9f, 0.9f, 0.92f, 0.42f), 340.f, 2.2f, 0.f);
	F->AddLight(FLinearColor(1.f, 0.8f, 0.55f), 2.5e4f, 6000.f);
	return F;
}

void AFPGFx::Blast(UWorld* World, const FVector& C, EFPGBlast Kind, const FVector& Inherit, float Scale)
{
	if (!World) { return; }
	struct FP { float Fire; int32 Balls; float FireLife; int32 Smokes; float SmokeLife; FLinearColor SmokeC; int32 Sparks; int32 Debris; int32 Burning; float Light; };
	FP P;
	switch (Kind)
	{
	case EFPGBlast::Dud:      P = { 1400.f, 2, 0.7f, 2, 3.5f, FLinearColor(0.22f, 0.21f, 0.2f, 0.75f), 8, 0, 0, 3.0e5f }; break;
	case EFPGBlast::Flak:     P = { 900.f, 1, 0.35f, 2, 3.5f, FLinearColor(0.07f, 0.07f, 0.07f, 0.9f), 10, 0, 0, 2.0e5f }; break;
	case EFPGBlast::Aircraft: P = { 4200.f, 7, 1.5f, 10, 7.0f, FLinearColor(0.09f, 0.085f, 0.08f, 0.9f), 26, 10, 6, 3.0e6f }; break;
	case EFPGBlast::Big:      P = { 9000.f, 8, 1.8f, 6, 6.0f, FLinearColor(0.2f, 0.19f, 0.18f, 0.8f), 30, 0, 0, 6.0e6f }; break;
	case EFPGBlast::Warhead:
	default:                  P = { 2600.f, 4, 1.0f, 5, 4.5f, FLinearColor(0.16f, 0.15f, 0.14f, 0.85f), 16, 5, 0, 1.0e6f }; break;
	}
	const float F = P.Fire * Scale;
	const FVector Up = FVector::UpVector;

	// 1. 순간 섬광 — 아주 짧은 흰 빛
	Flash(World, C, F * 0.75f, FLinearColor(1.f, 0.9f, 0.72f) * 40.f, 0.09f);

	// 2. 불덩이 무리 — 가운데 큰 것 + 둘레 작은 것들이 조금씩 밀려나며 식음. 첫 불덩이에 빛.
	for (int32 i = 0; i < P.Balls; ++i)
	{
		const FVector Dir = FMath::VRand();
		const FVector Off = i == 0 ? FVector::ZeroVector : Dir * F * FMath::FRandRange(0.15f, 0.4f);
		const float Dia = F * (i == 0 ? 0.85f : FMath::FRandRange(0.45f, 0.7f));
		if (AFPGFx* B = Fireball(World, C + Off, Dia, P.FireLife * FMath::FRandRange(0.8f, 1.2f), 5.f))
		{
			B->SetDrift(Inherit * 0.15f + Dir * F * (i == 0 ? 0.05f : 0.3f) + Up * 300.f, 0.f);
			if (i == 0) { B->AddLight(FLinearColor(1.f, 0.6f, 0.3f), P.Light * Scale * Scale, F * 12.f); }
		}
	}

	// 3. 연기 — 불이 식은 자리에 남는 검은 뭉게 연기, 천천히 퍼지며 떠오름
	for (int32 i = 0; i < P.Smokes; ++i)
	{
		const FVector Dir = FMath::VRand();
		const FVector Off = Dir * F * FMath::FRandRange(0.1f, 0.5f);
		if (AFPGFx* S = Smoke(World, C + Off, F * FMath::FRandRange(0.8f, 1.3f), P.SmokeC, P.SmokeLife * FMath::FRandRange(0.8f, 1.2f), 0.3f))
		{
			S->SetDrift(Inherit * 0.08f + Dir * F * 0.12f + Up * 250.f, 0.f);
		}
	}

	// 4. 불티 — 사방으로 튀어 떨어짐
	for (int32 i = 0; i < P.Sparks; ++i)
	{
		const FVector Dir = FMath::VRand();
		const FVector V = Inherit * 0.3f + Dir * FMath::FRandRange(6000.f, 16000.f) * FMath::Sqrt(Scale);
		Spark(World, C + Dir * F * 0.15f, V, FMath::FRandRange(300.f, 800.f) * Scale, FLinearColor(1.f, 0.6f, 0.25f) * 25.f, FMath::FRandRange(0.4f, 0.9f));
	}

	// 5. 파편 — 일부는 불·연기 꼬리를 끌며 떨어짐
	for (int32 i = 0; i < P.Debris; ++i)
	{
		const FVector Dir = FMath::VRand();
		const FVector V = Inherit * 0.5f + Dir * FMath::FRandRange(3000.f, 9000.f) + Up * 1500.f;
		Debris(World, C + Dir * F * 0.1f, V, FMath::FRandRange(60.f, 180.f) * Scale, i < P.Burning, FMath::FRandRange(2.f, 3.5f));
	}
}

void AFPGFx::BlastAircraft(AActor* Victim)
{
	if (!Victim) { return; }
	Blast(Victim->GetWorld(), Victim->GetActorLocation(), EFPGBlast::Aircraft, VelocityOf(Victim));
}

bool AFPGFx::TickRealistic(float DeltaSeconds, float T)
{
	if (Light)
	{
		const float K = 1.f - T;
		Light->SetIntensity(LightBase * (Mode == EMode::Basic ? (0.75f + 0.25f * FMath::FRand()) : K * K));
	}
	if (TrailEvery > 0.f)
	{
		TrailClock += DeltaSeconds;
		if (TrailClock >= TrailEvery)
		{
			TrailClock = 0.f;
			const FVector Now = GetActorLocation();
			SmokeStreak(GetWorld(), TrailLast, Now, TrailDia, TrailColor, TrailLife, 0.45f);
			if (TrailFire > 0.f) { Fireball(GetWorld(), Now, TrailFire, 0.35f, 7.f); }
			TrailLast = Now;
		}
	}
	if (!Spin.IsZero()) { AddActorLocalRotation(Spin * DeltaSeconds); }

	switch (Mode)
	{
	case EMode::Fireball:
		if (Mesh) { Mesh->SetRelativeScale3D(BaseScale * FMath::Lerp(StartScale, 1.f, EaseOut(T, 3.f))); }
		if (Mid)
		{
			Mid->SetScalarParameterValue(TEXT("Age"), T);
			Mid->SetScalarParameterValue(TEXT("Opacity"), 1.f - FMath::SmoothStep(0.55f, 1.f, T));
		}
		return true;
	case EMode::Smoke:
	{
		const float G = FMath::Lerp(StartScale, 1.f, EaseOut(T, 2.f));
		if (Mesh) { Mesh->SetRelativeScale3D(bStreak ? FVector(BaseScale.X, BaseScale.Y * G, BaseScale.Z * G) : BaseScale * G); }
		if (Mid)
		{
			FLinearColor C = BaseColor;
			C.A = BaseColor.A * FMath::Min(1.f, T / 0.06f) * FMath::Pow(1.f - T, 1.4f);
			Mid->SetVectorParameterValue(TEXT("Color"), C);
		}
		return true;
	}
	case EMode::Spark:
		if (!Drift.IsNearlyZero()) { SetActorRotation(Drift.Rotation()); }
		if (Mesh) { Mesh->SetRelativeScale3D(FVector(BaseScale.X * (1.f - 0.5f * T), BaseScale.Y * (1.f - T), BaseScale.Z * (1.f - T))); }
		if (Mid) { Mid->SetVectorParameterValue(TEXT("Color"), BaseColor * FMath::Square(1.f - T)); }
		return true;
	case EMode::Debris:
		return true;
	default:
		return false;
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
	// → D-67: 사출 연기 두 뭉치 + 모터 점화 불꽃
	if (bMissileLook)
	{
		const FVector Back = GetActorLocation() - Velocity.GetSafeNormal() * 350.f;
		AFPGFx::Smoke(GetWorld(), Back, 1100.f, FLinearColor(0.95f, 0.95f, 0.96f, 0.85f), 2.6f, 0.35f);
		AFPGFx::Smoke(GetWorld(), Back - Velocity.GetSafeNormal() * 500.f + FVector(0, 0, -150.f), 900.f, FLinearColor(0.92f, 0.92f, 0.93f, 0.7f), 2.2f, 0.35f);
		AFPGFx::Fireball(GetWorld(), Back, 420.f, 0.18f, 14.f);
	}
	TrailLast = GetActorLocation();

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
	// → D-67: 지나온 길을 끊김 없이 잇는 뭉게 연기 (미사일 흰 연기 길게, 로켓 회색 짧게)
	if (NowT >= NextTrail)
	{
		const FVector Tail = GetActorLocation() - Velocity.GetSafeNormal() * (bMissileTrail ? 320.f : 180.f);
		if (TrailLast.IsZero()) { TrailLast = Tail; }
		if (bMissileTrail) { AFPGFx::SmokeStreak(GetWorld(), TrailLast, Tail, 900.f, FLinearColor(0.97f, 0.97f, 0.98f, 0.85f), 3.0f, 0.3f); }
		else { AFPGFx::SmokeStreak(GetWorld(), TrailLast, Tail, 380.f, FLinearColor(0.55f, 0.53f, 0.5f, 0.5f), 1.1f, 0.4f); }
		TrailLast = Tail;
		NextTrail = NowT + 0.035f;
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
		// 아군 옆에서는 터지지 않고 지나갑니다 (docs/04 아군 오사 없음) — 헤일스톰 대형 탄두만 예외 (D-40)
		if (!bFriendlyFire && UFPGLoadoutComponent::AreAllies(*It, Cast<AFPGAircraftPawn>(Shooter.Get()))) { continue; }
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
		// D-67: 사실적 폭발 — 헤일스톰은 큰 불덩이, 이지스 근접탄은 검은 대공포 연기
		if (bBig) { AFPGFx::Blast(GetWorld(), C, EFPGBlast::Big, FVector::ZeroVector, FMath::Clamp(BurstRadius / 50000.f, 1.f, 3.f)); }
		else { AFPGFx::Blast(GetWorld(), C, EFPGBlast::Flak, Velocity * 0.05f, FMath::Clamp(BurstRadius / 3000.f, 0.8f, 3.f)); }
		Destroy();
		return;
	}
	if (Victim) { UFPGLoadoutComponent::DealDamage(Victim, Damage, Shooter.Get(), ItemId); }
	// 탄두 폭발 — 격추 폭발(기체 효과음)보다 작게. 빗나가 수명이 다한 탄은 더 작게.
	FPGSounds::PlayNearFar(this, EFPGSfx::Explosion_Air_Near, EFPGSfx::Explosion_Air_Far, GetActorLocation(), Victim ? 0.55f : 0.3f);
	// 사실적 폭발 (D-67) — 불덩이·검은 연기·불티·파편. 맞은 기체 속도를 이어받아 함께 흘러감.
	AFPGFx::Blast(GetWorld(), GetActorLocation(), Victim ? EFPGBlast::Warhead : EFPGBlast::Dud,
		(Victim ? VelocityOf(Victim) * 0.7f : FVector::ZeroVector) + Velocity * 0.05f);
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
		// 아군은 건드리지 않고 기뢰도 그대로 남습니다 (docs/04 아군 오사 없음)
		if (UFPGLoadoutComponent::AreAllies(*It, Cast<AFPGAircraftPawn>(Dropper.Get()))) { continue; }
		if (FVector::DistSquared(It->GetActorLocation(), GetActorLocation()) <= FMath::Square(Radius))
		{
			UFPGLoadoutComponent::DealDamage(*It, Damage, Dropper.Get(), ItemId);
			It->ApplySpin(35.f);
			FPGSounds::PlayNearFar(this, EFPGSfx::Explosion_Air_Near, EFPGSfx::Explosion_Air_Far, GetActorLocation(), 0.7f);
			AFPGFx::Blast(GetWorld(), GetActorLocation(), EFPGBlast::Warhead, VelocityOf(*It) * 0.5f);   // D-67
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
	AFPGFx::Blast(GetWorld(), GetActorLocation(), EFPGBlast::Dud, FVector::ZeroVector, 1.2f);   // D-67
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
			// 연막은 적의 시야만 가립니다 (docs/06 U2)
			if (UFPGLoadoutComponent::AreAllies(*It, Cast<AFPGAircraftPawn>(E))) { continue; }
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
