#include "Items/FPGItemPhotoBooth.h"
#include "Core/FPGActorIterator.h"

#include "Items/FPGItemVisuals.h"
#include "Flight/FPGAircraftBody.h"
#include "Core/Visual/FPGMaterials.h"
#include "Core/Services/FPGDataRegistry.h"

#include "Components/PointLightComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/StaticMesh.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "TimerManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogFPGBooth, Log, All);

namespace
{
	/** 맵(최대 25 km 폭, 고도 ~12 km)과 겹치지 않는 상공. */
	const FVector BoothOrigin(0.0, 0.0, 5000000.0);
	/** 칸 간격 — 조명 감쇠 반경보다 충분히 멀리. */
	constexpr double CellSpacing = 5000.0;
	// 전투기 칸 — 기체 반경 ~7 m × 조명 도달 12R 보다 멀리
	constexpr double AircraftSpacing = 20000.0;
	constexpr double AircraftRowY = 40000.0;
	/** 카메라 방향 — 앞(+X)·오른쪽(+Y)·위에서 내려다보는 3/4 시점. 화면 오른쪽 = +X. */
	const FVector CameraDir = FVector(0.42, 0.84, 0.36).GetSafeNormal();
	constexpr float CaptureFov = 30.f;

	FLinearColor Navy() { return FPGItemVisuals::Hex(TEXT("13263D")); }
}

AFPGItemPhotoBooth::AFPGItemPhotoBooth()
{
	PrimaryActorTick.bCanEverTick = false;
	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(SceneRoot);

	// 노출 — 실기 화면 테스트로 맞춘 값. 조정은 명령줄 `-FPGThumbEV=-4` / `-FPGThumbLight=1.5`.
	ExposureBias = 0.f;
	LightScale = 1.f;
}

AFPGItemPhotoBooth* AFPGItemPhotoBooth::Get(UWorld* World)
{
	if (!World) { return nullptr; }
	for (TFPGActorIterator<AFPGItemPhotoBooth> It(World); It; ++It) { return *It; }

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	return World->SpawnActor<AFPGItemPhotoBooth>(BoothOrigin, FRotator::ZeroRotator, Params);
}

void AFPGItemPhotoBooth::BeginPlay()
{
	Super::BeginPlay();

	FParse::Value(FCommandLine::Get(), TEXT("FPGThumbEV="), ExposureBias);
	FParse::Value(FCommandLine::Get(), TEXT("FPGThumbLight="), LightScale);

	// 셰이더 컴파일·텍스처 스트리밍이 끝나기 전 사진은 회색일 수 있어 몇 번 다시 찍습니다.
	GetWorldTimerManager().SetTimer(CaptureTimer, this, &AFPGItemPhotoBooth::CaptureTick, 0.75f, true, 0.25f);
}

void AFPGItemPhotoBooth::CaptureTick()
{
	RecaptureAll();
	if (++CapturePasses >= 8)
	{
		GetWorldTimerManager().ClearTimer(CaptureTimer);
	}
}

void AFPGItemPhotoBooth::RecaptureAll()
{
	for (TPair<FName, FCell>& Pair : Cells)
	{
		if (Pair.Value.Capture) { Pair.Value.Capture->CaptureScene(); }
	}
}

FLinearColor AFPGItemPhotoBooth::GetGradeColor(FName ItemId) const
{
	if (const UGameInstance* GI = GetGameInstance())
	{
		if (const UFPGDataRegistry* Reg = GI->GetSubsystem<UFPGDataRegistry>())
		{
			if (const FFPGItemRow* Row = Reg->FindItem(ItemId))
			{
				// 기본 기총은 등급 개념이 없어 회청색 (시안의 '기본')
				if (Row->Category == EItemCategory::Gun) { return FPGItemVisuals::Hex(TEXT("7F93A8")); }
				return FPGItemVisuals::GradeColor(Row->Grade);
			}
		}
	}
	if (ItemId == FPGItemVisuals::PickupCrateId) { return FPGItemVisuals::Hex(TEXT("FFC23D")); }
	return FPGItemVisuals::GradeColor(EItemGrade::Common);
}

UTexture* AFPGItemPhotoBooth::GetThumbnail(FName ItemId)
{
	return EnsureCell(ItemId).Target;
}

void AFPGItemPhotoBooth::BuildAircraftInto(USceneComponent* CellRoot, FName AircraftId, TArray<TObjectPtr<UPrimitiveComponent>>& OutParts)
{
	using namespace FPGMaterials;
	UStaticMeshComponent* Body = NewObject<UStaticMeshComponent>(this, NAME_None, RF_Transient);
	Body->SetupAttachment(CellRoot);
	Body->SetStaticMesh(FPGAircraftBody::GetMesh(AircraftId));
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	// 기수가 화면 왼쪽 앞을 보도록 (3/4 시점 카메라 기준)
	Body->SetRelativeRotation(FRotator(8.0, 200.0, -12.0));
	const FPGAircraftBody::FShape& Sh = FPGAircraftBody::ShapeFor(AircraftId);
	auto Paint = [&](int32 Sec, UMaterialInterface* M)
	{
		const int32 ByName = Body->GetMaterialIndex(FName(FPGAircraftBody::SlotName(Sec)));
		Body->SetMaterial(ByName != INDEX_NONE ? ByName : Sec, M);
	};
	UMaterialInterface* TexBase = FPGAircraftBody::HasTextures(AircraftId) ? FPGMaterials::Get(EKind::AircraftTex) : nullptr;
	if (TexBase)
	{
		for (int32 Sec : { int32(FPGAircraftBody::SecBody), int32(FPGAircraftBody::SecWing), int32(FPGAircraftBody::SecAccent), int32(FPGAircraftBody::SecMetal) })
		{
			UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(TexBase, this);
			M->SetTextureParameterValue(TEXT("BaseColorTex"), FPGAircraftBody::GetTexture(AircraftId, TEXT("BaseColor")));
			M->SetTextureParameterValue(TEXT("RoughnessTex"), FPGAircraftBody::GetTexture(AircraftId, TEXT("Roughness")));
			M->SetTextureParameterValue(TEXT("NormalTex"), FPGAircraftBody::GetTexture(AircraftId, TEXT("Normal")));
			M->SetScalarParameterValue(TEXT("Metallic"), Sec == FPGAircraftBody::SecMetal ? 0.9f : 0.05f);
			M->SetScalarParameterValue(TEXT("PaintOn"), 0.f);
			M->SetScalarParameterValue(TEXT("RefLum"), FPGAircraftBody::RefLum(FPGAircraftBody::BakedColor(AircraftId, Sec)));
			M->SetVectorParameterValue(TEXT("PaintColor"), FLinearColor::Black);
			M->SetVectorParameterValue(TEXT("RimColor"), FPaint::Jet().Rim);
			Paint(Sec, M);
		}
	}
	else
	{
		Paint(FPGAircraftBody::SecBody, MakeSurface(this, FLinearColor(FColor::FromHex(Sh.Base)), FPaint::Jet(), EKind::Aircraft));
		Paint(FPGAircraftBody::SecWing, MakeSurface(this, FLinearColor(FColor::FromHex(Sh.Wing)), FPaint::Jet(), EKind::Aircraft));
		Paint(FPGAircraftBody::SecAccent, MakeSurface(this, FLinearColor(FColor::FromHex(Sh.Acc)), FPaint::Jet(), EKind::Aircraft));
		Paint(FPGAircraftBody::SecMetal, MakeSurface(this, FLinearColor(0.06f, 0.06f, 0.065f), FPaint::Metal()));
	}
	Paint(FPGAircraftBody::SecCanopy, MakeSurface(this, FLinearColor(0.02f, 0.05f, 0.09f), FPaint::Canopy()));
	Body->RegisterComponent();
	AddInstanceComponent(Body);
	OutParts.Add(Body);
}

AFPGItemPhotoBooth::FCell& AFPGItemPhotoBooth::EnsureCell(FName ItemId)
{
	if (FCell* Existing = Cells.Find(ItemId)) { return *Existing; }

	FCell& Cell = Cells.Add(ItemId);
	// 전투기 (AIRCRAFT_*) — 팀전 선택 화면 초상 (D-40). 아이템보다 훨씬 커서 조명이 이웃 칸에 닿지 않게 따로 멀리 둡니다.
	const bool bAircraft = ItemId.ToString().StartsWith(TEXT("AIRCRAFT_"));
	const FVector CellOffset = bAircraft ? FVector(AircraftSpacing * NextAircraftIndex++, AircraftRowY, 0.0) : FVector(CellSpacing * NextCellIndex++, 0.0, 0.0);

	USceneComponent* CellRoot = NewObject<USceneComponent>(this, NAME_None, RF_Transient);
	CellRoot->SetupAttachment(SceneRoot);
	CellRoot->SetRelativeLocation(CellOffset);
	CellRoot->RegisterComponent();
	AddInstanceComponent(CellRoot);

	TArray<TObjectPtr<UPrimitiveComponent>> Parts;
	if (bAircraft) { BuildAircraftInto(CellRoot, ItemId, Parts); }
	else { FPGItemVisuals::BuildInto(this, CellRoot, ItemId, 1.f, /*bLights=*/true, Parts); }

	// 모델 경계 — 카메라 거리와 바닥 높이를 맞춥니다.
	FBox Box(ForceInit);
	for (UPrimitiveComponent* P : Parts) { if (P) { Box += P->Bounds.GetBox(); } }
	if (!Box.IsValid) { Box = FBox(GetActorLocation() + CellOffset - FVector(50), GetActorLocation() + CellOffset + FVector(50)); }
	const FVector Center = Box.GetCenter();
	const double Radius = FMath::Max(Box.GetExtent().Size(), 40.0);

	const FLinearColor Grade = GetGradeColor(ItemId);

	// ── 배경: 바닥 + 뒷벽 (등급색이 살짝 섞인 남색) ──
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	UMaterialInterface* Mat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	auto AddBackdrop = [&](const FVector& WorldCenter, const FVector& Size, const FLinearColor& Color)
	{
		if (!Cube || !Mat) { return; }
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this, NAME_None, RF_Transient);
		C->SetupAttachment(SceneRoot);
		C->SetStaticMesh(Cube);
		C->SetWorldLocation(WorldCenter);
		C->SetWorldScale3D(Size / (Cube->GetBounds().BoxExtent * 2.0));
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Mat, this);
		MID->SetVectorParameterValue(TEXT("Color"), Color);
		C->SetMaterial(0, MID);
		C->RegisterComponent();
		AddInstanceComponent(C);
		Parts.Add(C);
	};
	// 시안처럼 어두운 남색 바탕 + 은은한 등급 빛. 벽색을 너무 섞으면 화면 테스트에서 배경이
	// 모델보다 튀었습니다(2026-12-01 1차) — 섞는 비율을 낮게 둡니다.
	const double Span = Radius * 8.0;
	// 2차 화면 테스트: 남색 벽도 조명을 받으면 원색 파랑으로 떴습니다 → 알베도를 거의 검정에 가깝게.
	AddBackdrop(FVector(Center.X, Center.Y, Box.Min.Z - 2.0), FVector(Span, Span, 4.0),
		FMath::Lerp(FPGItemVisuals::Hex(TEXT("080D14")), Grade, 0.03f));
	AddBackdrop(Center - CameraDir.GetSafeNormal2D() * Radius * 4.0 + FVector(0, 0, Radius), FVector(Span, 4.0, Span),
		FMath::Lerp(FPGItemVisuals::Hex(TEXT("04070B")), Grade, 0.06f));
	// 뒷벽이 카메라를 마주 보도록 회전
	if (UPrimitiveComponent* Wall = Parts.Last())
	{
		Wall->SetWorldRotation(FRotator(0.0, (-CameraDir.GetSafeNormal2D()).Rotation().Yaw + 90.0, 0.0));
	}

	// ── 조명: 좌상단 주광 · 오른쪽 보조광 · 등급색 역광 ──
	auto AddLight = [&](const FVector& Offset, const FLinearColor& Color, float Intensity, bool bShadow, double Reach = 12.0)
	{
		UPointLightComponent* L = NewObject<UPointLightComponent>(this, NAME_None, RF_Transient);
		L->SetupAttachment(SceneRoot);
		L->SetWorldLocation(Center + Offset * Radius);
		L->SetLightColor(Color);
		L->SetIntensityUnits(ELightUnits::Candelas);
		L->SetIntensity(Intensity * LightScale * FMath::Square(Radius / 100.f));
		L->SetAttenuationRadius(Radius * Reach);
		L->SetCastShadows(bShadow);
		L->RegisterComponent();
		AddInstanceComponent(L);
	};
	// 화면 오른쪽 = +X, 화면 앞 = +Y. 좌상단 = −X·+Y·+Z.
	AddLight(FVector(-2.0, 2.2, 3.0), FLinearColor::White, 48.f, true);
	AddLight(FVector(2.5, 2.0, 0.6), FPGItemVisuals::Hex(TEXT("CFE6FF")), 14.f, false);
	// 등급색 역광은 모델 테두리만 물들이고 뒷벽(4R)까지 닿지 않게 — 3차 화면 테스트에서 벽이 원색으로 떴습니다.
	AddLight(-CameraDir * 1.1 + FVector(0, 0, 1.2), Grade, 8.f, false, 2.8);
	AddLight(FVector(0.0, 1.0, -1.2), FPGItemVisuals::Hex(TEXT("9FB6CC")), 5.f, false);

	// ── 렌더 타깃 + 캡처 ──
	UTextureRenderTarget2D* RT = NewObject<UTextureRenderTarget2D>(this, NAME_None, RF_Transient);
	RT->RenderTargetFormat = RTF_RGBA8_SRGB;
	RT->ClearColor = Navy();
	RT->InitAutoFormat(ThumbWidth, ThumbHeight);
	RT->UpdateResourceImmediate(true);

	USceneCaptureComponent2D* Cap = NewObject<USceneCaptureComponent2D>(this, NAME_None, RF_Transient);
	Cap->SetupAttachment(SceneRoot);
	// 화면에 투영한 모델 크기로 거리를 맞춥니다. 경계 구로 맞추면 세로가 잘렸습니다(1차 화면 테스트:
	// 텔레포트 마커 고리, 순위 도둑). 가로 FOV 30°, 세로는 화면비만큼 좁습니다.
	const FRotator CamRot = (-CameraDir).Rotation();
	const FRotationMatrix CamAxes(CamRot);
	const FVector Right = CamAxes.GetScaledAxis(EAxis::Y), Up = CamAxes.GetScaledAxis(EAxis::Z), Fwd = CamAxes.GetScaledAxis(EAxis::X);
	FVector Corners[8];
	Box.GetVertices(Corners);
	double HalfW = 1.0, HalfH = 1.0, HalfD = 1.0;
	for (const FVector& V : Corners)
	{
		const FVector D = V - Center;
		HalfW = FMath::Max(HalfW, FMath::Abs(D | Right));
		HalfH = FMath::Max(HalfH, FMath::Abs(D | Up));
		HalfD = FMath::Max(HalfD, FMath::Abs(D | Fwd));
	}
	const double TanH = FMath::Tan(FMath::DegreesToRadians(CaptureFov * 0.5));
	const double TanV = TanH * ThumbHeight / ThumbWidth;
	// 상자 꼭짓점 투영은 실제 모양보다 넉넉하므로 0.92 로 조금 당깁니다.
	const double Distance = FMath::Max(HalfW / TanH, HalfH / TanV) * 0.92 + HalfD;
	Cap->SetWorldLocation(Center + CameraDir * Distance);
	Cap->SetWorldRotation(CamRot);
	Cap->FOVAngle = CaptureFov;
	Cap->TextureTarget = RT;
	Cap->CaptureSource = ESceneCaptureSource::SCS_FinalColorLDR;
	Cap->bCaptureEveryFrame = false;
	Cap->bCaptureOnMovement = false;
	Cap->PrimitiveRenderMode = ESceneCapturePrimitiveRenderMode::PRM_UseShowOnlyList;
	for (UPrimitiveComponent* P : Parts) { if (P) { Cap->ShowOnlyComponent(P); } }

	// 맵과 무관한 같은 사진 — 태양·하늘·대기·안개 끔.
	Cap->ShowFlags.SetDirectionalLights(false);
	Cap->ShowFlags.SetSkyLighting(false);
	Cap->ShowFlags.SetAtmosphere(false);
	Cap->ShowFlags.SetFog(false);
	Cap->ShowFlags.SetVolumetricFog(false);
	Cap->ShowFlags.SetCloud(false);
	Cap->ShowFlags.SetMotionBlur(false);

	FPostProcessSettings& PP = Cap->PostProcessSettings;
	PP.bOverride_AutoExposureMethod = true;
	PP.AutoExposureMethod = EAutoExposureMethod::AEM_Manual;
	PP.bOverride_AutoExposureApplyPhysicalCameraExposure = true;
	PP.AutoExposureApplyPhysicalCameraExposure = false;
	PP.bOverride_AutoExposureBias = true;
	PP.AutoExposureBias = ExposureBias;
	PP.bOverride_DynamicGlobalIlluminationMethod = true;
	PP.DynamicGlobalIlluminationMethod = EDynamicGlobalIlluminationMethod::None;
	PP.bOverride_ReflectionMethod = true;
	PP.ReflectionMethod = EReflectionMethod::None;
	PP.bOverride_BloomIntensity = true;
	PP.BloomIntensity = 0.8f;
	PP.bOverride_VignetteIntensity = true;
	PP.VignetteIntensity = 0.35f;

	Cap->RegisterComponent();
	AddInstanceComponent(Cap);
	Cap->CaptureScene();

	// 나중에 생긴 칸(경기 중 처음 얻은 아이템)도 셰이더 준비 후 다시 찍히도록 촬영 타이머를 재시작합니다.
	CapturePasses = 0;
	if (GetWorld() && !GetWorldTimerManager().IsTimerActive(CaptureTimer))
	{
		GetWorldTimerManager().SetTimer(CaptureTimer, this, &AFPGItemPhotoBooth::CaptureTick, 0.75f, true, 0.25f);
	}

	Owned.Add(RT);
	Owned.Add(Cap);
	Cell.Target = RT;
	Cell.Capture = Cap;

	UE_LOG(LogFPGBooth, Log, TEXT("썸네일 칸 '%s' — 부품 %d, 반경 %.0f cm"), *ItemId.ToString(), Parts.Num(), Radius);
	return Cell;
}
