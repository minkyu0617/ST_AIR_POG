// 엔진 화염·애프터버너 (D-39) — AFPGAircraftPawn 의 화면 효과 부분.
//
// 노즐마다: 노즐 안쪽 발광 원판 · 바깥 불꽃(주황) · 안쪽 심(파랑→부스트 때 흰 주황) · 충격파 마디 4개(부스트 때만).
// 출력(Throttle 0~1)과 부스트 분사(BoostRemaining > 0)를 부드럽게 따라가 길이·밝기·색을 바꿉니다.
// 부스트 중엔 기체 뒤에 주황 점광원 하나 (그림자 없음) — 기체 꼬리와 주변을 비춥니다.
//
// 수치는 아트 값이라 CSV 가 아니라 코드에 둡니다 (P5 는 밸런스 수치 대상). 시뮬레이션에는 아무 영향이 없습니다.

#include "Flight/FPGAircraftPawn.h"
#include "Combat/FPGHealthComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/Visual/FPGMaterials.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Flight/FPGAircraftBody.h"
#include "Flight/FlightMovementComponent.h"
#include "Gameplay/FPGLoadoutComponent.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace
{
	enum : uint8 { KGlow = 0, KFlame = 1, KCore = 2, KDiamond = 3 };
	constexpr int32 NumDiamonds = 4;

	const FLinearColor FlameIdle(1.f, 0.36f, 0.08f);
	const FLinearColor FlameAB(1.f, 0.42f, 0.1f);
	const FLinearColor CoreIdle(0.35f, 0.55f, 1.f);
	const FLinearColor CoreAB(1.f, 0.8f, 0.55f);
	const FLinearColor Diamond(1.f, 0.78f, 0.5f);
}

void AFPGAircraftPawn::BuildExhaust(UStaticMeshComponent* Body, FName ForAircraft)
{
	for (UStaticMeshComponent* C : ExhaustParts) { if (C) { C->DestroyComponent(); } }
	ExhaustParts.Reset();
	ExhaustMats.Reset();
	ExhaustKind.Reset();
	ExhaustNozzle.Reset();
	if (ExhaustLight) { ExhaustLight->DestroyComponent(); ExhaustLight = nullptr; }
	if (!Body) { return; }

	TArray<FVector> Nozzles;
	FPGAircraftBody::GetNozzles(ForAircraft, Nozzles, ExhaustNozzleR);
	UStaticMesh* Flame = FPGAircraftBody::GetFlameMesh(false);
	UStaticMesh* Spindle = FPGAircraftBody::GetFlameMesh(true);
	UStaticMesh* Cyl = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	using namespace FPGMaterials;

	// 기체 메시 컴포넌트에 붙입니다 — 그 로컬 좌표(cm)가 곧 노즐 좌표 (Hull 의 비균등 스케일과 무관)
	auto Add = [&](UStaticMesh* Mesh, UMaterialInstanceDynamic* Mat, uint8 Kind, const FVector& Nozzle)
	{
		if (!Mesh || !Mat) { return; }
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
		C->SetStaticMesh(Mesh);
		C->SetMaterial(0, Mat);
		C->SetCastShadow(false);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetCanEverAffectNavigation(false);
		C->SetupAttachment(Body);
		C->SetRelativeLocation(Nozzle);
		C->RegisterComponent();
		AddInstanceComponent(C);
		ExhaustParts.Add(C);
		ExhaustMats.Add(Mat);
		ExhaustKind.Add(Kind);
		ExhaustNozzle.Add(Nozzle);
	};
	// 기체마다 일렁임이 달라 보이게
	const float Seed = static_cast<float>(GetTypeHash(GetFName()) % 997) * 0.37f;
	auto FlameMat = [&](const FLinearColor& Color, float Fade)
	{
		UMaterialInstanceDynamic* M = Make(this, EKind::Flame, Color);
		if (M) { M->SetScalarParameterValue(TEXT("Fade"), Fade); M->SetScalarParameterValue(TEXT("Seed"), Seed); }
		return M;
	};

	for (const FVector& N : Nozzles)
	{
		// 노즐 안쪽 발광 원판 — 원통(+Z 축)을 눕혀 노즐 구멍을 막습니다
		Add(Cyl, Make(this, EKind::Glow, FlameIdle * 6.f), KGlow, N + FVector(10.f, 0.f, 0.f));
		Add(Flame, FlameMat(FlameIdle, 1.4f), KFlame, N);
		Add(Flame, FlameMat(CoreIdle, 2.2f), KCore, N);
		for (int32 k = 0; k < NumDiamonds; ++k) { Add(Spindle, FlameMat(Diamond, 0.f), KDiamond + k, N); }
	}

	if (Nozzles.Num() > 0)
	{
		FVector Avg = FVector::ZeroVector;
		for (const FVector& N : Nozzles) { Avg += N; }
		Avg /= Nozzles.Num();
		ExhaustLight = NewObject<UPointLightComponent>(this);
		ExhaustLight->SetupAttachment(Body);
		ExhaustLight->SetRelativeLocation(Avg - FVector(ExhaustNozzleR * 4.f, 0.f, 0.f));
		ExhaustLight->SetCastShadows(false);
		ExhaustLight->SetIntensityUnits(ELightUnits::Candelas);
		ExhaustLight->SetLightColor(FLinearColor(1.f, 0.55f, 0.25f));
		ExhaustLight->SetAttenuationRadius(2200.f);
		ExhaustLight->SetIntensity(0.f);
		ExhaustLight->SetVisibility(false);
		ExhaustLight->RegisterComponent();
		AddInstanceComponent(ExhaustLight);
	}
	UpdateExhaust(0.f);
}

void AFPGAircraftPawn::UpdateExhaust(float DeltaSeconds)
{
	if (ExhaustParts.Num() == 0 || !Movement) { return; }

	const bool bDead = Health && Health->IsDead();
	float TargetBurn = bDead ? 0.f : FMath::Clamp(Movement->GetThrottle(), 0.f, 1.f);
	// 니트로·윈드 드래프트 중에도 애프터버너 불꽃 (D-54)
	const bool bBuff = Loadout && Loadout->GetBuffRemaining() > 0.f;
	float TargetAB = (!bDead && (Movement->GetBoostRemaining() > 0.f || bBuff)) ? 1.f : 0.f;
	if (ExhaustPreview >= 0.f)   // 촬영용 (-FPGExhaustShot)
	{
		TargetBurn = FMath::Min(ExhaustPreview, 1.f);
		TargetAB = ExhaustPreview > 1.5f ? 1.f : 0.f;
	}
	if (DeltaSeconds <= 0.f) { ExhaustBurn = TargetBurn; ExhaustAB = TargetAB; }
	else
	{
		ExhaustBurn = FMath::FInterpTo(ExhaustBurn, TargetBurn, DeltaSeconds, 4.f);
		// 켜질 땐 확, 꺼질 땐 천천히 — 점화 느낌
		ExhaustAB = FMath::FInterpTo(ExhaustAB, TargetAB, DeltaSeconds, TargetAB > ExhaustAB ? 12.f : 3.f);
	}
	const float B = ExhaustBurn, A = ExhaustAB, R = ExhaustNozzleR;
	const float Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f;

	for (int32 i = 0; i < ExhaustParts.Num(); ++i)
	{
		UStaticMeshComponent* C = ExhaustParts[i];
		UMaterialInstanceDynamic* M = ExhaustMats[i];
		if (!C || !M) { continue; }
		if (bDead) { C->SetVisibility(false); continue; }
		const uint8 Kind = ExhaustKind[i];
		const FVector& N = ExhaustNozzle[i];
		// 길이 일렁임 — 노즐마다 위상이 달라 쌍발이 똑같이 움직이지 않게
		const float Ph = static_cast<float>(i) * 1.7f;
		const float Wob = 1.f + 0.05f * FMath::Sin(Now * 41.f + Ph) + 0.03f * FMath::Sin(Now * 67.f + Ph * 2.f);

		if (Kind == KGlow)
		{
			// 원통 지름 100·높이 100 (원점 가운데) → 노즐 구멍 크기의 얇은 원판, 축을 -X 로
			C->SetRelativeRotation(FRotator(90.f, 0.f, 0.f));
			C->SetRelativeScale3D(FVector(R * 1.8f / 100.f, R * 1.8f / 100.f, 0.1f));
			M->SetVectorParameterValue(TEXT("Color"), FLinearColor::LerpUsingHSV(FlameIdle, FlameAB, A) * (3.f + 6.f * B + 10.f * A));
			C->SetVisibility(true);
			continue;
		}
		if (Kind == KFlame)
		{
			const float Len = R * (1.6f + 3.2f * B + 7.f * A) * Wob;
			const float Rad = R * (0.8f + 0.06f * A);
			C->SetRelativeScale3D(FVector(Len, Rad, Rad));
			M->SetVectorParameterValue(TEXT("Color"), FMath::Lerp(FlameIdle, FlameAB, A));
			M->SetScalarParameterValue(TEXT("Intensity"), 0.6f + 1.4f * B + 1.2f * A);
			C->SetVisibility(true);
			continue;
		}
		if (Kind == KCore)
		{
			const float Len = R * (1.0f + 1.6f * B + 4.5f * A) * Wob;
			const float Rad = R * (0.5f + 0.08f * A);
			C->SetRelativeScale3D(FVector(Len, Rad, Rad));
			M->SetVectorParameterValue(TEXT("Color"), FMath::Lerp(CoreIdle, CoreAB, A));
			M->SetScalarParameterValue(TEXT("Intensity"), 1.5f + 2.5f * B + 4.5f * A);
			C->SetVisibility(true);
			continue;
		}
		// 충격파 마디 (마하 다이아몬드) — 부스트 때만, 뒤로 갈수록 작고 어둡게
		const int32 k = Kind - KDiamond;
		const bool bOn = A > 0.04f;
		C->SetVisibility(bOn);
		if (!bOn) { continue; }
		const float Gap = R * (1.25f + 0.35f * A);
		const float Len = R * 0.85f * (1.f - 0.12f * k);
		const float Rad = R * 0.34f * (1.f - 0.15f * k) * (0.6f + 0.4f * A);
		C->SetRelativeLocation(N - FVector(R * 0.9f + Gap * k, 0.f, 0.f));
		C->SetRelativeScale3D(FVector(Len, Rad, Rad));
		M->SetScalarParameterValue(TEXT("Intensity"), 7.f * A * (1.f - 0.2f * k) * Wob);
	}

	if (ExhaustLight)
	{
		const float Light = bDead ? 0.f : (A * 9000.f + B * 250.f);   // 칸델라
		ExhaustLight->SetVisibility(Light > 10.f);
		ExhaustLight->SetIntensity(Light);
	}
}
