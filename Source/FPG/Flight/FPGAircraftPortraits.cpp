#include "Flight/FPGAircraftPortraits.h"

#include "Flight/FPGAircraftBody.h"
#include "Core/FPGActorIterator.h"
#include "Core/Visual/FPGMaterials.h"

#include "Components/PointLightComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"

namespace
{
	/** 조종사 스튜디오(+2000 km X)·아이템 사진 부스(0,0,50 km)와 겹치지 않는 상공. */
	const FVector StudioOrigin(-2000000.0, 0.0, 5000000.0);
	/** 기체 사이 간격 (cm) — 점광원 감쇠 반경보다 넓게. */
	constexpr double BaySpacing = 20000.0;
	constexpr float PortraitFov = 30.f;
	constexpr float HeroFov = 26.f;
	/** 텍스처 스트리밍이 다 올라올 때까지 다시 찍는 시간 (초) · 간격. */
	constexpr float WarmSeconds = 3.f;
	constexpr float ShotInterval = 0.2f;

	/** 초상 카메라 방향 (기체 쪽에서 카메라 쪽) — 기수(+X) 왼쪽 앞 위에서 내려다보는 3/4 각. */
	FVector PortraitDir() { return FVector(1.0, -0.85, 0.6).GetSafeNormal(); }
	/** 대표 그림 — 옆에 가깝게, 낮게. */
	FVector HeroDir() { return FVector(0.55, -1.0, 0.22).GetSafeNormal(); }

	FLinearColor Hex(const TCHAR* H) { return FLinearColor(FColor::FromHex(H)); }
}

AFPGAircraftPortraits::AFPGAircraftPortraits()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bTickEvenWhenPaused = true;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
}

AFPGAircraftPortraits* AFPGAircraftPortraits::Get(UWorld* World)
{
	if (!World) { return nullptr; }
	for (TFPGActorIterator<AFPGAircraftPortraits> It(World); It; ++It) { return *It; }
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	return World->SpawnActor<AFPGAircraftPortraits>(StudioOrigin, FRotator::ZeroRotator, Params);
}

USceneCaptureComponent2D* AFPGAircraftPortraits::MakeCapture(UTextureRenderTarget2D* Target, float Fov)
{
	USceneCaptureComponent2D* C = NewObject<USceneCaptureComponent2D>(this, NAME_None, RF_Transient);
	C->SetupAttachment(GetRootComponent());
	C->FOVAngle = Fov;
	C->TextureTarget = Target;
	C->CaptureSource = ESceneCaptureSource::SCS_FinalColorLDR;
	C->bCaptureEveryFrame = false;
	C->bCaptureOnMovement = false;
	C->PrimitiveRenderMode = ESceneCapturePrimitiveRenderMode::PRM_UseShowOnlyList;
	C->ShowFlags.SetDirectionalLights(false);
	C->ShowFlags.SetSkyLighting(false);
	C->ShowFlags.SetAtmosphere(false);
	C->ShowFlags.SetFog(false);
	C->ShowFlags.SetVolumetricFog(false);
	C->ShowFlags.SetCloud(false);
	C->ShowFlags.SetMotionBlur(false);
	FPostProcessSettings& PP = C->PostProcessSettings;
	PP.bOverride_AutoExposureMethod = true;
	PP.AutoExposureMethod = EAutoExposureMethod::AEM_Manual;
	PP.bOverride_AutoExposureApplyPhysicalCameraExposure = true;
	PP.AutoExposureApplyPhysicalCameraExposure = false;
	PP.bOverride_AutoExposureBias = true;
	PP.AutoExposureBias = -2.f;   // 조종사 스튜디오와 같은 수동 노출
	PP.bOverride_DynamicGlobalIlluminationMethod = true;
	PP.DynamicGlobalIlluminationMethod = EDynamicGlobalIlluminationMethod::None;
	PP.bOverride_ReflectionMethod = true;
	PP.ReflectionMethod = EReflectionMethod::ScreenSpace;
	PP.bOverride_VignetteIntensity = true;
	PP.VignetteIntensity = 0.45f;
	C->RegisterComponent();
	AddInstanceComponent(C);
	return C;
}

AFPGAircraftPortraits::FBay* AFPGAircraftPortraits::EnsureBay(FName Id)
{
	if (Id.IsNone()) { return nullptr; }
	if (FBay* Found = Bays.Find(Id)) { return Found; }
	UStaticMesh* Mesh = FPGAircraftBody::GetMesh(Id);
	if (!Mesh) { return nullptr; }

	FBay& B = Bays.Add(Id);
	const FVector At(0.0, BaySpacing * Bays.Num(), 0.0);

	// 기체
	B.Body = NewObject<UStaticMeshComponent>(this, NAME_None, RF_Transient);
	B.Body->SetStaticMesh(Mesh);
	B.Body->SetupAttachment(GetRootComponent());
	B.Body->SetUsingAbsoluteScale(true);
	B.Body->SetRelativeLocation(At);
	B.Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	B.Body->RegisterComponent();
	AddInstanceComponent(B.Body);
	FPGAircraftBody::PaintBody(B.Body, Id, this, nullptr, FLinearColor(FColor::FromHex(FPGAircraftBody::ShapeFor(Id).Acc)), false);
	Keep.Add(B.Body);
	// 캡처만으로는 텍스처 스트리밍이 낮은 밉에 머물 수 있어 전부 올려 둡니다.
	for (const TCHAR* Kind : { TEXT("BaseColor"), TEXT("Roughness"), TEXT("Normal") })
	{
		if (UTexture2D* T = FPGAircraftBody::GetTexture(Id, Kind)) { T->SetForceMipLevelsToBeResident(60.f); }
	}

	const FBoxSphereBounds Bounds = B.Body->CalcBounds(B.Body->GetComponentTransform());
	B.Center = Bounds.Origin;
	B.Radius = FMath::Max(static_cast<float>(Bounds.SphereRadius), 200.f);
	const FVector Local = GetActorTransform().InverseTransformPosition(B.Center);

	// 뒷판 — 카메라 반대쪽, 화면 배경색과 같은 짙은 남색. 조명 감쇠로 가운데가 밝은 비네트가 됩니다.
	if (UStaticMesh* Plane = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane")))
	{
		B.Backdrop = NewObject<UStaticMeshComponent>(this, NAME_None, RF_Transient);
		B.Backdrop->SetStaticMesh(Plane);
		B.Backdrop->SetupAttachment(GetRootComponent());
		B.Backdrop->SetRelativeLocation(Local - PortraitDir() * B.Radius * 2.6);
		B.Backdrop->SetRelativeRotation(FRotationMatrix::MakeFromZ(PortraitDir()).Rotator());
		B.Backdrop->SetRelativeScale3D(FVector(B.Radius * 0.14));
		B.Backdrop->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		B.Backdrop->SetCastShadow(false);
		FPGMaterials::FPaint P = FPGMaterials::FPaint::Matte();
		P.Roughness = 0.95f;
		B.Backdrop->SetMaterial(0, FPGMaterials::MakeSurface(B.Backdrop, Hex(TEXT("1A2E48")), P));
		B.Backdrop->RegisterComponent();
		AddInstanceComponent(B.Backdrop);
		Keep.Add(B.Backdrop);
	}

	// 조명 — 주광(카메라 쪽 위) · 보조광(반대 옆) · 역광(뒤 위). 세기는 거리 제곱에 맞춰 반지름으로 늘립니다.
	const float Scale2 = FMath::Square(B.Radius / 300.f);
	auto AddLight = [&](const FVector& Dir, const FLinearColor& Color, float Candela, bool bShadow)
	{
		UPointLightComponent* L = NewObject<UPointLightComponent>(this, NAME_None, RF_Transient);
		L->SetupAttachment(GetRootComponent());
		L->SetRelativeLocation(Local + Dir.GetSafeNormal() * B.Radius * 2.2);
		L->SetLightColor(Color);
		L->SetIntensityUnits(ELightUnits::Candelas);
		L->SetIntensity(Candela * Scale2);
		L->SetAttenuationRadius(B.Radius * 6.f);
		L->SetSourceRadius(B.Radius * 0.3f);
		L->SetCastShadows(bShadow);
		L->RegisterComponent();
		AddInstanceComponent(L);
		Keep.Add(L);
	};
	AddLight(FVector(0.8, -0.3, 0.9), Hex(TEXT("FFF1E2")), 300.f, true);
	AddLight(FVector(0.4, 1.0, 0.2), Hex(TEXT("BFD4FF")), 120.f, false);
	AddLight(FVector(-1.0, 0.2, 0.7), Hex(TEXT("9FC8FF")), 220.f, false);

	// 초상 렌더 타깃 + 캡처
	B.Target = NewObject<UTextureRenderTarget2D>(this, NAME_None, RF_Transient);
	B.Target->RenderTargetFormat = RTF_RGBA8_SRGB;
	B.Target->ClearColor = Hex(TEXT("0D1A2B"));
	B.Target->InitAutoFormat(PortraitSize, PortraitSize);
	B.Target->UpdateResourceImmediate(true);
	Keep.Add(B.Target);
	B.Capture = MakeCapture(B.Target, PortraitFov);
	Keep.Add(B.Capture);
	const double Dist = B.Radius * 0.92 / FMath::Tan(FMath::DegreesToRadians(PortraitFov * 0.5));
	const FVector Eye = Local + PortraitDir() * Dist;
	B.Capture->SetRelativeLocation(Eye);
	B.Capture->SetRelativeRotation((Local - Eye).Rotation());
	B.Capture->ShowOnlyComponent(B.Body);
	if (B.Backdrop) { B.Capture->ShowOnlyComponent(B.Backdrop); }
	B.Shots = WarmSeconds;
	B.Capture->CaptureScene();
	return &B;
}

UTextureRenderTarget2D* AFPGAircraftPortraits::GetPortrait(FName Id)
{
	FBay* B = EnsureBay(Id);
	return B ? B->Target.Get() : nullptr;
}

UTextureRenderTarget2D* AFPGAircraftPortraits::ShowHero(FName Id)
{
	if (!HeroTarget)
	{
		HeroTarget = NewObject<UTextureRenderTarget2D>(this, NAME_None, RF_Transient);
		HeroTarget->RenderTargetFormat = RTF_RGBA8_SRGB;
		HeroTarget->ClearColor = Hex(TEXT("0D1A2B"));
		HeroTarget->InitAutoFormat(HeroWidth, HeroHeight);
		HeroTarget->UpdateResourceImmediate(true);
		HeroCapture = MakeCapture(HeroTarget, HeroFov);
	}
	if (Id != HeroId && EnsureBay(Id))
	{
		HeroId = Id;
		AimHero();
	}
	return HeroTarget;
}

void AFPGAircraftPortraits::AimHero()
{
	FBay* B = Bays.Find(HeroId);
	if (!B || !HeroCapture) { return; }
	const FVector Local = GetActorTransform().InverseTransformPosition(B->Center);
	// 가로로 긴 그림 — 기체 지름이 화면 가로의 약 70% 가 되게. 기체는 조금 오른쪽에 (왼쪽은 글자 자리).
	const double Dist = B->Radius * 1.35 / FMath::Tan(FMath::DegreesToRadians(HeroFov * 0.5));
	const FVector Eye = Local + HeroDir() * Dist;
	const FVector Look = Local + FVector::CrossProduct(FVector::UpVector, HeroDir()).GetSafeNormal() * B->Radius * 0.35;
	HeroCapture->SetRelativeLocation(Eye);
	HeroCapture->SetRelativeRotation((Look - Eye).Rotation());
	if (!HeroBackdrop)
	{
		if (UStaticMesh* Plane = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane")))
		{
			HeroBackdrop = NewObject<UStaticMeshComponent>(this, NAME_None, RF_Transient);
			HeroBackdrop->SetStaticMesh(Plane);
			HeroBackdrop->SetupAttachment(GetRootComponent());
			HeroBackdrop->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			HeroBackdrop->SetCastShadow(false);
			FPGMaterials::FPaint P = FPGMaterials::FPaint::Matte();
			P.Roughness = 1.f;
			// 선택 화면 배경(060B14)에 가까운 색 — 그림 가장자리가 배경에 녹아들게
			HeroBackdrop->SetMaterial(0, FPGMaterials::MakeSurface(HeroBackdrop, Hex(TEXT("0A1420")), P));
			HeroBackdrop->RegisterComponent();
			AddInstanceComponent(HeroBackdrop);
		}
	}
	if (HeroBackdrop)
	{
		HeroBackdrop->SetRelativeLocation(Local - HeroDir() * B->Radius * 3.0);
		HeroBackdrop->SetRelativeRotation(FRotationMatrix::MakeFromZ(HeroDir()).Rotator());
		HeroBackdrop->SetRelativeScale3D(FVector(B->Radius * 0.25));
	}
	HeroCapture->ClearShowOnlyComponents();
	HeroCapture->ShowOnlyComponent(B->Body);
	if (HeroBackdrop) { HeroCapture->ShowOnlyComponent(HeroBackdrop); }
	HeroShots = WarmSeconds;
	HeroCapture->CaptureScene();
}

void AFPGAircraftPortraits::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	ShotClock += DeltaSeconds;
	if (ShotClock < ShotInterval) { return; }
	const float Step = ShotClock;
	ShotClock = 0.f;
	for (TPair<FName, FBay>& P : Bays)
	{
		FBay& B = P.Value;
		if (B.Shots <= 0.f || !B.Capture) { continue; }
		B.Shots -= Step;
		B.Capture->CaptureScene();
	}
	if (HeroShots > 0.f && HeroCapture)
	{
		HeroShots -= Step;
		HeroCapture->CaptureScene();
	}
}
