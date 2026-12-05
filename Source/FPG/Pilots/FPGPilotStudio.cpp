#include "Pilots/FPGPilotStudio.h"

#include "Pilots/FPGPilotAppearance.h"
#include "Core/FPGActorIterator.h"
#include "Core/Services/FPGDataRegistry.h"
#include "Core/Services/FPGProfileSave.h"
#include "Core/Visual/FPGMaterials.h"

#include "Components/PointLightComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/StaticMesh.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"

DEFINE_LOG_CATEGORY_STATIC(LogFPGStudio, Log, All);

namespace
{
	/** 아이템 사진 부스(0,0,50 km)와 겹치지 않는 상공. */
	const FVector StudioOrigin(2000000.0, 0.0, 5000000.0);
	/** 카메라는 +X 쪽에서 −X 를 봅니다. 캐릭터 정면도 +X 로 돌려 세웁니다. */
	constexpr float CaptureFov = 24.f;

	FLinearColor Hex(const TCHAR* H) { return FLinearColor(FColor::FromHex(H)); }
}

AFPGPilotStudio::AFPGPilotStudio()
{
	PrimaryActorTick.bCanEverTick = false;
	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(SceneRoot);
	Turntable = CreateDefaultSubobject<USceneComponent>(TEXT("Turntable"));
	Turntable->SetupAttachment(SceneRoot);
}

AFPGPilotStudio* AFPGPilotStudio::Get(UWorld* World)
{
	if (!World) { return nullptr; }
	for (TFPGActorIterator<AFPGPilotStudio> It(World); It; ++It) { return *It; }
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	return World->SpawnActor<AFPGPilotStudio>(StudioOrigin, FRotator::ZeroRotator, Params);
}

void AFPGPilotStudio::BeginPlay()
{
	Super::BeginPlay();
	BuildSet();
}

void AFPGPilotStudio::BuildSet()
{
	// ── 바닥 원판 · 뒷벽 ── (아트 값 — 밸런스 아님)
	auto AddShape = [this](const TCHAR* Path, const FTransform& Xf, const FLinearColor& Color, float Roughness)
	{
		UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, Path);
		if (!Mesh) { return; }
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this, NAME_None, RF_Transient);
		C->SetStaticMesh(Mesh);
		C->SetupAttachment(SceneRoot);
		C->SetRelativeTransform(Xf);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		FPGMaterials::FPaint P = FPGMaterials::FPaint::Matte();
		P.Roughness = Roughness;
		C->SetMaterial(0, FPGMaterials::MakeSurface(C, Color, P));
		C->RegisterComponent();
		AddInstanceComponent(C);
		SetParts.Add(C);
	};
	// 기본 도형: Cylinder 100×100×100 cm (원점 중심), Plane 100×100 cm (+Z 법선)
	AddShape(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"), FTransform(FRotator::ZeroRotator, FVector(0, 0, -2.0), FVector(1.7, 1.7, 0.04)), Hex(TEXT("1B2B40")), 0.6f);
	AddShape(TEXT("/Engine/BasicShapes/Plane.Plane"), FTransform(FRotator::ZeroRotator, FVector(0, 0, -4.0), FVector(20, 20, 1)), Hex(TEXT("0D1A2B")), 0.9f);
	// 뒷벽: 평면(+Z 법선)을 피치 −90° 로 세워 법선이 카메라(+X) 쪽을 보게 합니다.
	AddShape(TEXT("/Engine/BasicShapes/Plane.Plane"), FTransform(FRotator(-90, 0, 0), FVector(-260.0, 0, 400.0), FVector(20, 20, 1)), Hex(TEXT("112238")), 0.95f);

	// ── 조명: 주광(앞 왼쪽 위) · 보조광 · 역광 2개 ──
	auto AddLight = [this](const FVector& At, const FLinearColor& Color, float Candela, bool bShadow)
	{
		UPointLightComponent* L = NewObject<UPointLightComponent>(this, NAME_None, RF_Transient);
		L->SetupAttachment(SceneRoot);
		L->SetRelativeLocation(At);
		L->SetLightColor(Color);
		L->SetIntensityUnits(ELightUnits::Candelas);
		L->SetIntensity(Candela);
		L->SetAttenuationRadius(1500.f);
		L->SetSourceRadius(40.f);
		L->SetSoftSourceRadius(60.f);
		L->SetCastShadows(bShadow);
		L->RegisterComponent();
		AddInstanceComponent(L);
	};
	AddLight(FVector(260.0, 170.0, 260.0), Hex(TEXT("FFF1E2")), 260.f, true);
	AddLight(FVector(230.0, -220.0, 140.0), Hex(TEXT("BFD4FF")), 150.f, false);
	AddLight(FVector(-180.0, 140.0, 230.0), Hex(TEXT("FFFFFF")), 160.f, false);
	AddLight(FVector(-180.0, -140.0, 200.0), Hex(TEXT("9FC8FF")), 110.f, false);

	// ── 렌더 타깃 + 캡처 ──
	Target = NewObject<UTextureRenderTarget2D>(this, NAME_None, RF_Transient);
	Target->RenderTargetFormat = RTF_RGBA8_SRGB;
	Target->ClearColor = Hex(TEXT("0D1A2B"));
	Target->InitAutoFormat(TargetWidth, TargetHeight);
	Target->UpdateResourceImmediate(true);

	Capture = NewObject<USceneCaptureComponent2D>(this, NAME_None, RF_Transient);
	Capture->SetupAttachment(SceneRoot);
	Capture->FOVAngle = CaptureFov;
	Capture->TextureTarget = Target;
	Capture->CaptureSource = ESceneCaptureSource::SCS_FinalColorLDR;
	Capture->bCaptureEveryFrame = false;
	Capture->bCaptureOnMovement = false;
	Capture->bAlwaysPersistRenderingState = true;   // 머리카락·피부 시간 누적(TAA) 유지
	Capture->PrimitiveRenderMode = ESceneCapturePrimitiveRenderMode::PRM_UseShowOnlyList;
	Capture->ShowFlags.SetDirectionalLights(false);
	Capture->ShowFlags.SetSkyLighting(false);
	Capture->ShowFlags.SetAtmosphere(false);
	Capture->ShowFlags.SetFog(false);
	Capture->ShowFlags.SetVolumetricFog(false);
	Capture->ShowFlags.SetCloud(false);
	Capture->ShowFlags.SetMotionBlur(false);
	FPostProcessSettings& PP = Capture->PostProcessSettings;
	PP.bOverride_AutoExposureMethod = true;
	PP.AutoExposureMethod = EAutoExposureMethod::AEM_Manual;
	PP.bOverride_AutoExposureApplyPhysicalCameraExposure = true;
	PP.AutoExposureApplyPhysicalCameraExposure = false;
	PP.bOverride_AutoExposureBias = true;
	// 수동 노출. 0 이면 2~3 단 과노출이라 CSV 색(네이비 27324A 등)이 하늘색·크림색으로 날아갔습니다.
	PP.AutoExposureBias = -2.f;
	PP.bOverride_DynamicGlobalIlluminationMethod = true;
	PP.DynamicGlobalIlluminationMethod = EDynamicGlobalIlluminationMethod::None;
	PP.bOverride_ReflectionMethod = true;
	PP.ReflectionMethod = EReflectionMethod::ScreenSpace;
	PP.bOverride_VignetteIntensity = true;
	PP.VignetteIntensity = 0.3f;
	Capture->RegisterComponent();
	AddInstanceComponent(Capture);
	Frame();
}

void AFPGPilotStudio::ShowPilot(FName PilotId, const FFPGPilotOutfit& Outfit)
{
	const UGameInstance* GI = GetGameInstance();
	const UFPGDataRegistry* Reg = GI ? GI->GetSubsystem<UFPGDataRegistry>() : nullptr;
	const FFPGPilotRow* Row = Reg ? Reg->FindPilot(PilotId) : nullptr;
	if (!Row) { return; }
	if (!Capture) { BuildSet(); }

	TObjectPtr<AActor>* Found = Characters.Find(PilotId);
	AActor* Char = Found ? Found->Get() : nullptr;
	if (!Char)
	{
		Char = FPGPilotAppearance::SpawnPilot(GetWorld(), *Row, Turntable->GetComponentTransform());
		if (Char)
		{
			// 메타휴먼은 +Y 를 보고 서 있으므로(블루프린트 기준) 카메라(+X) 쪽으로 돌립니다.
			Char->AttachToComponent(Turntable, FAttachmentTransformRules::SnapToTargetNotIncludingScale);
			Char->SetActorRelativeRotation(FRotator(0.0, -90.0, 0.0));
			// 메타휴먼 블루프린트마다 몸 중심이 액터 원점에서 조금씩 벗어나 있습니다 (ANVIL 등).
			// 경계 상자 가운데를 회전판 축에 맞춰야 돌려도 화면 가운데에 섭니다.
			// 액터 전체 경계는 쓰지 않습니다 — ANVIL 은 수염(그룸) 경계가 64 cm 밖까지 잡혀 오히려 밀려났습니다.
			// 골반 뼈 위치를 기준으로 합니다.
			FVector Origin = Char->GetActorLocation();
			TArray<USkeletalMeshComponent*> Skels;
			Char->GetComponents(Skels);
			for (const USkeletalMeshComponent* S : Skels)
			{
				if (S->GetFName() == TEXT("Body") && S->GetBoneIndex(TEXT("pelvis")) != INDEX_NONE) { Origin = S->GetBoneLocation(TEXT("pelvis")); break; }
			}
			const FVector Local = Turntable->GetComponentTransform().InverseTransformPosition(Origin);
			Char->AddActorWorldOffset(-Turntable->GetComponentTransform().TransformVector(FVector(Local.X, Local.Y, 0.0)));
			UE_LOG(LogFPGStudio, Log, TEXT("조종사 %s 중심 보정 (%.1f, %.1f) cm"), *PilotId.ToString(), -Local.X, -Local.Y);
			Characters.Add(PilotId, Char);
		}
	}
	if (Current != PilotId)
	{
		for (const TPair<FName, TObjectPtr<AActor>>& P : Characters) { if (P.Value) { P.Value->SetActorHiddenInGame(P.Key != PilotId); } }
		Turntable->SetRelativeRotation(FRotator(0.0, 18.0, 0.0));
		Current = PilotId;
	}
	bMissing = (Char == nullptr);
	if (Char)
	{
		FPGPilotAppearance::ApplyOutfit(Char, PilotId, Outfit, Reg);
		// 키 = 캐릭터 경계 상자 높이 (헬멧 포함)
		FVector Origin, Extent;
		Char->GetActorBounds(/*bOnlyCollidingComponents=*/false, Origin, Extent, true);
		Height = FMath::Clamp(static_cast<float>(Extent.Z * 2.0), 140.f, 210.f);
	}
	Frame();
	RefreshShowOnly();
	if (Capture) { Capture->CaptureScene(); }
}

void AFPGPilotStudio::RefreshShowOnly()
{
	if (!Capture) { return; }
	Capture->ClearShowOnlyComponents();
	Capture->ShowOnlyActors.Reset();
	for (UPrimitiveComponent* P : SetParts) { if (P) { Capture->ShowOnlyComponent(P); } }
	if (TObjectPtr<AActor>* Found = Characters.Find(Current)) { if (Found->Get()) { Capture->ShowOnlyActorComponents(Found->Get(), true); } }
}

void AFPGPilotStudio::Frame()
{
	if (!Capture) { return; }
	// 전신: 키 전체 + 여백, 가까이: 머리~가슴. 세로 화각 = 가로 화각 × 화면비.
	const double TanV = FMath::Tan(FMath::DegreesToRadians(CaptureFov * 0.5)) * TargetHeight / TargetWidth;
	const double ViewH = bCloseUp ? 62.0 : Height * 1.12;
	const double LookZ = bCloseUp ? Height - 24.0 : Height * 0.5;
	const double Dist = (ViewH * 0.5) / TanV;
	const FVector Eye(Dist, 0.0, LookZ + (bCloseUp ? 4.0 : 12.0));
	Capture->SetRelativeLocation(Eye);
	Capture->SetRelativeRotation((FVector(0.0, 0.0, LookZ) - Eye).Rotation());
}

void AFPGPilotStudio::AddYaw(float Degrees)
{
	if (Turntable) { Turntable->AddRelativeRotation(FRotator(0.0, Degrees, 0.0)); }
	if (Capture && !Capture->bCaptureEveryFrame) { Capture->CaptureScene(); }
}

void AFPGPilotStudio::SetYaw(float Degrees)
{
	if (Turntable) { Turntable->SetRelativeRotation(FRotator(0.0, Degrees, 0.0)); }
	if (Capture && !Capture->bCaptureEveryFrame) { Capture->CaptureScene(); }
}

void AFPGPilotStudio::SetCloseUp(bool bClose)
{
	bCloseUp = bClose;
	Frame();
	if (Capture && !Capture->bCaptureEveryFrame) { Capture->CaptureScene(); }
}

void AFPGPilotStudio::SetLive(bool bLive)
{
	if (Capture) { Capture->bCaptureEveryFrame = bLive; }
}
