#include "World/FPGMapBlockout.h"
#include "Core/FPGActorIterator.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/SkyLightComponent.h"
#include "Core/Visual/FPGMaterials.h"
#include "Engine/DirectionalLight.h"
#include "Engine/SkyLight.h"
#include "EngineUtils.h"
#include "Components/PostProcessComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/StaticMesh.h"
#include "Components/StaticMeshComponent.h"
#include "World/FPGWorldShapes.h"
#include "World/FPGRoadGrid.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"

DEFINE_LOG_CATEGORY_STATIC(LogFPGMap, Log, All);

using namespace FPGMapLayout;

namespace
{
	constexpr double M = 100.0;   // 1 m = 100 cm (D-16)
	constexpr bool CVarDetailedBridges = true;   // false 면 예전 상자 다리 (비교용)
	/** 우주 맵 고정 노출 (EV100, D-36) — 아트 값 */
	constexpr float SpaceExposureEV100 = 1.5f;

	FVector2D Dir2D(const FVector2D& From, const FVector2D& To)
	{
		const FVector2D D = To - From;
		return D.IsNearlyZero() ? FVector2D(1.0, 0.0) : D.GetSafeNormal();
	}

	double YawOf(const FVector2D& Dir)
	{
		return FMath::RadiansToDegrees(FMath::Atan2(Dir.Y, Dir.X));
	}

	using EKind = FPGMaterials::EKind;
	uint8 K(EKind Kind) { return static_cast<uint8>(Kind); }

	/**
	 * 맵별 분위기 — docs/05 §5.6 의 색 스크립트를 조명으로 옮긴 아트 값 (밸런스 수치가 아니라 코드에 둡니다).
	 * 태양 각도(°)·색·밝기(lux), 안개 색·농도, 노출 보정(EV, ExposureBias 에 더함), 창문 불빛, 바다.
	 */
	struct FMood
	{
		float SunPitch, SunYaw; FLinearColor SunColor; float SunLux;
		FLinearColor FogColor; float FogDensity; float FogFalloff;
		float ExposureOffset; float Window; float LitRatio; float LandmarkGlow;
		bool bOcean; FLinearColor Surround;   // 맵 바깥 — 바다 또는 이어지는 땅
	};

	const FMood& MoodFor(FName MapId)
	{
		static const TMap<FName, FMood> Moods = {
			// 강철 청 + 석양 주황 — 낮게 깔린 해가 빌딩 협곡을 옆에서 비춥니다
			{ TEXT("MAP_NEW_YORK"), { -9.f, 250.f, FLinearColor(1.f, 0.6f, 0.36f), 7.f, FLinearColor(0.62f, 0.46f, 0.4f), 0.01f, 0.12f, 0.4f, 0.9f, 0.32f, 0.15f, true, FLinearColor(0.03f, 0.08f, 0.14f) } },
			// 회녹 안개 + 벽돌 적색 — 흐린 하늘, 짙은 안개 (지붕 위 지름길이 흐려 보이게)
			{ TEXT("MAP_LONDON"),   { -38.f, 140.f, FLinearColor(0.85f, 0.9f, 0.9f), 4.f, FLinearColor(0.5f, 0.56f, 0.53f), 0.03f, 0.14f, 0.6f, 0.4f, 0.3f, 0.05f, false, FLinearColor(0.16f, 0.2f, 0.11f) } },
			// 야경 남보라 + 네온 마젠타 — 달빛 + 창문 불빛 + 발광 랜드마크
			{ TEXT("MAP_SHANGHAI"), { -32.f, 200.f, FLinearColor(0.45f, 0.52f, 1.f), 0.8f, FLinearColor(0.05f, 0.03f, 0.11f), 0.007f, 0.1f, 1.2f, 3.f, 0.28f, 0.9f, true, FLinearColor(0.01f, 0.02f, 0.05f) } },
			// 황금 사바나 + 석양 주홍 — 먼지 섞인 따뜻한 안개, 바다 없음
			{ TEXT("MAP_KENYA"),    { -13.f, 280.f, FLinearColor(1.f, 0.68f, 0.4f), 9.f, FLinearColor(0.78f, 0.56f, 0.34f), 0.016f, 0.1f, 0.2f, 0.1f, 0.1f, 0.05f, false, FLinearColor(0.5f, 0.38f, 0.2f) } },
			// 한강 청록 + 가을 단풍 — 맑은 가을 낮
			{ TEXT("MAP_SEOUL"),    { -40.f, 160.f, FLinearColor(1.f, 0.95f, 0.88f), 10.f, FLinearColor(0.6f, 0.72f, 0.8f), 0.01f, 0.12f, 0.f, 0.12f, 0.2f, 0.05f, false, FLinearColor(0.16f, 0.2f, 0.1f) } },
			// 우주 (D-36) — 낮게 비껴 드는 하얀 항성광 하나, 안개 없음, 정거장 표시등은 은은하게 발광
			{ TEXT("MAP_SPACE"),    { -20.f, 160.f, FLinearColor(1.f, 0.94f, 0.84f), 12.f, FLinearColor(0.f, 0.f, 0.f), 0.f, 0.2f, 0.f, 2.f, 0.35f, 0.35f, false, FLinearColor(0.f, 0.f, 0.f) } },
		};
		if (const FMood* Found = Moods.Find(MapId)) { return *Found; }
		return Moods.FindChecked(TEXT("MAP_SEOUL"));
	}

	/** 배치·재질 캐시 키 — HDR 발광색(1 초과)끼리 8비트로 뭉개져 같은 재질을 쓰지 않도록 실수값 그대로. */
	FString ColorKey(const FLinearColor& C)
	{
		return FString::Printf(TEXT("%.3f,%.3f,%.3f,%.2f"), C.R, C.G, C.B, C.A);
	}

	/** 산의 눈 시작 고도 (m). 적도 고산(케냐산)만 만년설 — 나머지 맵은 눈 없음. */
	double SnowLineMeters(FName MapId)
	{
		return MapId == TEXT("MAP_KENYA") ? 4300.0 : 1.0e6;
	}

	/**
	 * 맵별 도로 격자 (2026-12-03, docs/14 D-26) — 실제 도시 사진·지도를 참고한 아트 값.
	 * - 뉴욕: 맨해튼 1811 격자. 섬이 지도 북쪽에서 약 29° 기울어 있고(데이터 폴리곤도 28.8°),
	 *   스트리트 간격 약 80 m(264 ft), 애버뉴 간격 약 260 m. 애버뉴는 전부 넓은 길, 스트리트는 10 개마다 큰 길(14th·23rd·34th…).
	 * - 런던: 격자 도시가 아님 — 작은 블록(약 110~130 m)을 살짝 돌려 미국식 바둑판 인상을 줄입니다.
	 * - 상하이: 푸시 쪽 도로가 남북에서 약 10° 기울어진 중간 크기 블록.
	 * - 서울: 강남 격자처럼 큰 블록 (기본값).
	 */
	FPGRoadGrid::FConfig GridFor(FName MapId)
	{
		FPGRoadGrid::FConfig C;
		if (MapId == TEXT("MAP_NEW_YORK")) { C.Pitch[0] = 80.0; C.Pitch[1] = 260.0; C.Major[0] = 10; C.Major[1] = 1; C.AngleDeg = 28.8; }
		else if (MapId == TEXT("MAP_LONDON")) { C.Pitch[0] = 125.0; C.Pitch[1] = 105.0; C.Major[0] = 4; C.Major[1] = 4; C.AngleDeg = 14.0; }
		else if (MapId == TEXT("MAP_SHANGHAI")) { C.Pitch[0] = 170.0; C.Pitch[1] = 140.0; C.Major[0] = 3; C.Major[1] = 4; C.AngleDeg = -10.0; }
		return C;
	}

	/**
	 * 영화 색보정 (2026-12-03, docs/14 D-22) — 맵마다 다른 필름 톤.
	 * 공통 방향: 채도를 살짝 빼고, 그림자는 차갑게(청록), 밝은 곳은 따뜻하게 — 항공 액션 영화의 주황·청록 대비.
	 * 화이트밸런스(K), 채도, 그림자 색, 하이라이트 색, 대비.
	 */
	struct FGrade
	{
		float WhiteTemp; float Saturation; FVector4 ShadowGain; FVector4 HighlightGain; float Contrast;
	};

	const FGrade& GradeFor(FName MapId)
	{
		static const TMap<FName, FGrade> Grades = {
			{ TEXT("MAP_NEW_YORK"), { 7000.f, 0.86f, FVector4(0.9f, 0.98f, 1.1f, 1.f),  FVector4(1.08f, 1.f, 0.88f, 1.f), 1.14f } },
			{ TEXT("MAP_LONDON"),   { 6300.f, 0.78f, FVector4(0.92f, 1.f, 1.06f, 1.f),  FVector4(1.03f, 1.f, 0.95f, 1.f), 1.1f } },
			{ TEXT("MAP_SHANGHAI"), { 6000.f, 0.95f, FVector4(0.88f, 0.95f, 1.14f, 1.f), FVector4(1.08f, 0.98f, 0.94f, 1.f), 1.12f } },
			{ TEXT("MAP_KENYA"),    { 7200.f, 0.84f, FVector4(0.92f, 0.98f, 1.06f, 1.f), FVector4(1.1f, 1.f, 0.86f, 1.f), 1.15f } },
			{ TEXT("MAP_SEOUL"),    { 6800.f, 0.85f, FVector4(0.9f, 0.98f, 1.08f, 1.f),  FVector4(1.06f, 1.f, 0.9f, 1.f), 1.12f } },
			// 우주 — 그림자는 차가운 남색, 항성광 쪽은 살짝 따뜻하게, 대비 강하게
			{ TEXT("MAP_SPACE"),    { 6500.f, 1.f,  FVector4(0.86f, 0.92f, 1.18f, 1.f), FVector4(1.06f, 1.f, 0.94f, 1.f), 1.18f } },
		};
		if (const FGrade* Found = Grades.Find(MapId)) { return *Found; }
		return Grades.FindChecked(TEXT("MAP_SEOUL"));
	}
}

FPGRoadGrid::FConfig AFPGMapBlockout::GridConfig() const { return GridFor(MapId); }

AFPGMapBlockout::AFPGMapBlockout()
{
	PrimaryActorTick.bCanEverTick = false;   // 정적 배치

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(SceneRoot);
	SceneRoot->SetMobility(EComponentMobility::Static);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cone(TEXT("/Engine/BasicShapes/Cone.Cone"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Sphere(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Mat(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));

	// 밝은 바닥이 화면 대부분을 차지하면 자동 노출이 끌어올려 시안 색이 하얗게 바랩니다.
	// 블록아웃 색이 시안과 비교 가능하도록 노출을 고정 보정합니다.
	PostProcess = CreateDefaultSubobject<UPostProcessComponent>(TEXT("PostProcess"));
	PostProcess->SetupAttachment(SceneRoot);
	PostProcess->bUnbound = true;
	PostProcess->Settings.bOverride_AutoExposureBias = true;
	PostProcess->Settings.AutoExposureBias = ExposureBias;
	// 발광(창문·엔진·코인 테두리)이 번지고, 화면 가장자리가 살짝 어두워 시선이 가운데로 모이게.
	// 영화 같은 화면 (2026-12-03, D-22) — 맵별 색은 ApplyGrade 가 덮어씁니다.
	FPostProcessSettings& S = PostProcess->Settings;
	S.bOverride_BloomIntensity = true;           S.BloomIntensity = 1.1f;
	S.bOverride_BloomThreshold = true;           S.BloomThreshold = 1.f;
	S.bOverride_VignetteIntensity = true;        S.VignetteIntensity = 0.55f;
	S.bOverride_ColorSaturation = true;          S.ColorSaturation = FVector4(0.86f, 0.86f, 0.86f, 1.f);
	S.bOverride_ColorContrast = true;            S.ColorContrast = FVector4(1.12f, 1.12f, 1.12f, 1.f);
	// 필름 톤 곡선 — 어두운 곳은 깊게, 밝은 곳은 부드럽게 넘어가도록
	S.bOverride_FilmSlope = true;                S.FilmSlope = 0.84f;
	S.bOverride_FilmToe = true;                  S.FilmToe = 0.58f;
	S.bOverride_FilmShoulder = true;             S.FilmShoulder = 0.3f;
	// 렌즈 — 태양 플레어, 가장자리 색수차, 필름 그레인
	S.bOverride_LensFlareIntensity = true;       S.LensFlareIntensity = 0.55f;
	S.bOverride_LensFlareBokehSize = true;       S.LensFlareBokehSize = 3.5f;
	S.bOverride_LensFlareThreshold = true;       S.LensFlareThreshold = 6.f;
	S.bOverride_SceneFringeIntensity = true;     S.SceneFringeIntensity = 0.45f;
	S.bOverride_FilmGrainIntensity = true;       S.FilmGrainIntensity = 0.12f;
	// 속도감 — 화면 가장자리 흐림 (카메라 회전 기준)
	S.bOverride_MotionBlurAmount = true;         S.MotionBlurAmount = 0.35f;
	S.bOverride_MotionBlurMax = true;            S.MotionBlurMax = 3.f;

	Fog = CreateDefaultSubobject<UExponentialHeightFogComponent>(TEXT("Fog"));
	Fog->SetupAttachment(SceneRoot);

	CubeMesh = Cube.Object;
	CylinderMesh = Cylinder.Object;
	ConeMesh = Cone.Object;
	SphereMesh = Sphere.Object;
	BaseMaterial = Mat.Object;
}

void AFPGMapBlockout::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	if (!bDeferBuild) { Build(); }
}

void AFPGMapBlockout::BeginPlay()
{
	Super::BeginPlay();
	ApplyMood();
	GetWorldTimerManager().SetTimer(LabelTimer, this, &AFPGMapBlockout::FaceLabels, 0.1f, true);
}

void AFPGMapBlockout::FaceLabels()
{
	const APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
	if (!PC || !PC->PlayerCameraManager) { return; }
	const FRotator Facing(0.0, PC->PlayerCameraManager->GetCameraRotation().Yaw + 180.0, 0.0);
	for (const TWeakObjectPtr<UTextRenderComponent>& T : LabelTexts) { if (T.IsValid()) { T->SetWorldRotation(Facing); } }
}

void AFPGMapBlockout::EnlargeSkyDome()
{
	UWorld* World = GetWorld();
	if (!World || !World->IsGameWorld()) { return; }   // 에디터에선 레벨을 건드리지 않습니다
	constexpr double WantRadius = 200000.0 * M;        // 200 km — 별 껍질·성운(반투명)과 겹쳐도 하늘은 깊이를 쓰지 않습니다
	for (TObjectIterator<UStaticMeshComponent> It; It; ++It)
	{
		if (It->GetWorld() != World || !It->GetStaticMesh() || It->GetStaticMesh()->GetName() != TEXT("SM_SkySphere")) { continue; }
		const double Radius = It->Bounds.BoxExtent.GetMax();
		if (Radius < 1.0 || Radius >= WantRadius) { continue; }
		It->SetMobility(EComponentMobility::Movable);
		It->SetWorldScale3D(It->GetComponentScale() * (WantRadius / Radius));
	}
}

void AFPGMapBlockout::ApplyLocalMood()
{
	// 이 액터 안의 것 (안개·후처리·창문 불빛) — 에디터 배치 중에도 적용됩니다.
	const FMood& Mood = MoodFor(MapId);
	WindowStrength = Mood.Window;
	WindowLitRatio = Mood.LitRatio;
	if (PostProcess)
	{
		FPostProcessSettings& S = PostProcess->Settings;
		S.AutoExposureBias = ExposureBias + Mood.ExposureOffset;
		const FGrade& G = GradeFor(MapId);
		S.bOverride_WhiteTemp = true;            S.WhiteTemp = G.WhiteTemp;
		S.ColorSaturation = FVector4(G.Saturation, G.Saturation, G.Saturation, 1.f);
		S.ColorContrast = FVector4(G.Contrast, G.Contrast, G.Contrast, 1.f);
		S.bOverride_ColorGainShadows = true;     S.ColorGainShadows = G.ShadowGain;
		S.bOverride_ColorGainHighlights = true;  S.ColorGainHighlights = G.HighlightGain;
		// 우주 (D-36): 화면 대부분이 검은 하늘이라 자동 노출이 끝까지 밝혀 버립니다 — 노출을 고정합니다.
		// 값은 EV100 (프로젝트 기본 "확장 휘도 범위"). 항성광 기준으로 스크린샷을 보며 맞춘 아트 값.
		S.bOverride_AutoExposureMinBrightness = bSpaceMap;
		S.bOverride_AutoExposureMaxBrightness = bSpaceMap;
		S.AutoExposureMinBrightness = SpaceExposureEV100;
		S.AutoExposureMaxBrightness = SpaceExposureEV100;
		// 항성 원반·표시등이 번지도록 블룸을 조금 더
		S.BloomIntensity = bSpaceMap ? 1.6f : 1.1f;
	}
	if (Fog)
	{
		Fog->SetVisibility(!bSpaceMap);   // 우주엔 안개가 없습니다
		Fog->SetFogDensity(Mood.FogDensity);
		Fog->SetFogHeightFalloff(Mood.FogFalloff);
		Fog->SetFogInscatteringColor(Mood.FogColor);
		Fog->SetDirectionalInscatteringColor(Mood.SunColor * 0.6f);
		Fog->SetStartDistance(1500.f * 100.f);   // 1.5 km 안은 맑게 — 장애물 인지 거리 (docs/02 §2.4)
		// 높이 퍼지는 옅은 둘째 안개 — 하늘 아랫단까지 뿌옇게 덮어 하늘/지면 경계선을 지웁니다 (D-21 알려진 문제).
		Fog->SecondFogData.FogDensity = Mood.FogDensity * 0.28f;
		Fog->SecondFogData.FogHeightFalloff = 0.03f;
		Fog->SecondFogData.FogHeightOffset = 0.f;
		Fog->SetDirectionalInscatteringExponent(6.f);   // 해 쪽 안개가 빛나는 범위 — 역광 실루엣
		Fog->MarkRenderStateDirty();
	}
}

void AFPGMapBlockout::ApplyMood()
{
	UWorld* World = GetWorld();
	if (!World) { return; }
	ApplyLocalMood();
	const FMood& Mood = MoodFor(MapId);

	// 태양(또는 달) — 레벨의 첫 방향광을 맵 분위기에 맞춥니다.
	for (TFPGActorIterator<ADirectionalLight> It(World); It; ++It)
	{
		if (UDirectionalLightComponent* L = Cast<UDirectionalLightComponent>(It->GetLightComponent()))
		{
			L->SetMobility(EComponentMobility::Movable);
			It->SetActorRotation(FRotator(Mood.SunPitch, Mood.SunYaw, 0.f));
			L->SetLightColor(Mood.SunColor);
			L->SetIntensity(Mood.SunLux);
			// 빛줄기 — 구름·빌딩 사이로 새는 햇살 (영화 같은 역광)
			L->SetEnableLightShaftBloom(true);
			L->SetBloomScale(0.1f);
			L->SetBloomThreshold(8.f);
			L->SetBloomTint(Mood.SunColor.ToFColor(true));
			L->bEnableLightShaftOcclusion = true;
			L->MarkRenderStateDirty();
		}
		break;
	}
	// 레벨에 다른 높이 안개가 있으면 끄고 이 맵의 안개만 씁니다.
	for (TObjectIterator<UExponentialHeightFogComponent> It; It; ++It)
	{
		if (It->GetWorld() == World && *It != Fog) { It->SetVisibility(false); }
	}
	// 우주 (D-36): 대기·구름을 끄고 보조광·환경광을 바꿉니다. 다른 맵이면 되돌립니다.
	ApplySpaceEnvironment(bSpaceMap);
	EnlargeSkyDome();
	for (TFPGActorIterator<ASkyLight> It(World); It; ++It)
	{
		if (USkyLightComponent* S = It->GetLightComponent()) { S->RecaptureSky(); }
	}
}

FRotator AFPGMapBlockout::GetSunRotation() const
{
	const FMood& Mood = MoodFor(MapId);
	return FRotator(Mood.SunPitch, Mood.SunYaw, 0.f);
}

int32 AFPGMapBlockout::GetInstanceCount() const
{
	int32 Total = 0;
	for (const auto& Pair : Batches)
	{
		if (Pair.Value) { Total += Pair.Value->GetInstanceCount(); }
	}
	return Total;
}

void AFPGMapBlockout::ClearGenerated()
{
	MountainPeaks.Reset();
	for (UActorComponent* Comp : Generated)
	{
		if (Comp) { Comp->DestroyComponent(); }
	}
	Generated.Reset();
	LabelTexts.Reset();
	Batches.Reset();
	RiverLines.Reset();
	RouteLines.Reset();
	KeepOut.Reset();
	ClearPolys.Reset();
	bHasStart = false;
}

bool AFPGMapBlockout::Build()
{
	ClearGenerated();
	LandmarkSpots.Reset();
	ParkBlocks.Reset();
	CartoScene.Reset();
	CartoOverview = nullptr;

	LoadBuildingModels();
	if (!CubeMesh || !CylinderMesh || !ConeMesh || !SphereMesh || !BaseMaterial)
	{
		return false;   // 쿠킹 전 등 에셋 참조가 아직 없을 수 있습니다.
	}

	TMap<FName, FMapData> Maps;
	TArray<FString> Errors;
	LoadAll(GetDefaultCsvPath(), Maps, Errors);
	for (const FString& E : Errors) { UE_LOG(LogFPGMap, Warning, TEXT("%s"), *E); }

	const FMapData* Found = Maps.Find(MapId);
	if (!Found)
	{
		UE_LOG(LogFPGMap, Error, TEXT("DT_MapLayout 에 '%s' 가 없습니다."), *MapId.ToString());
		return false;
	}
	Data = *Found;
	bSpaceMap = DetectSpaceMap();
	// 플레이 중 맵을 바꾸면(FPGLoadMap) 태양·안개도 그 맵 분위기로 — 재질보다 먼저 (창문 불빛 값).
	// 우주 여부(데이터)를 알아야 하므로 데이터를 읽은 뒤에 적용합니다 (D-36).
	if (HasActorBegunPlay()) { ApplyMood(); } else { ApplyLocalMood(); }

	TArray<FString> Problems;
	if (!Validate(Data, Problems))
	{
		for (const FString& P : Problems) { UE_LOG(LogFPGMap, Error, TEXT("%s"), *P); }
		// 계속 세웁니다 — 일부가 틀려도 나머지는 날아보며 확인할 수 있어야 합니다.
	}

	// 지표(물·도심·자연) 지도와 나무 모델 (D-25), 맵별 도로 격자 (D-26)
	FPGRoadGrid::Current() = GridFor(MapId);
	CollectSurfaces();
	LoadTreeMeshes();
	Occupied.Reset();
	OccupiedHeights.Reset();
	FarAxis.Reset();
	for (const FFPGMapLayoutRow& Row : Data.Rows)
	{
		TArray<FVector2D> P;
		if (Row.Kind == KindZone && Row.Shape == TEXT("TeamBase") && ParsePoints(Row.Points, P)) { FarAxis.Add(PxToWorld(P[0]) / M); }
	}

	// 산포 회피 정보를 먼저 모읍니다 (건물이 강·경로·랜드마크 위에 서지 않게).
	for (const FFPGMapLayoutRow& Row : Data.Rows)
	{
		TArray<FVector2D> Pts;
		if (!ParsePoints(Row.Points, Pts)) { continue; }

		if (Row.Kind == KindArea && Row.Shape == TEXT("River"))
		{
			RiverLines.Add({ Pts, MetersToPx(Row.Width * 0.5 + 95.0) });   // 둔치 공원 + 강변도로 자리 (D-25)
		}
		else if (Row.Kind == KindArea && Row.Count > 0)
		{
			// Area 의 Count > 0 = "건물 금지 구역" (공원·호수·섬 등)
			if (Row.Shape == TEXT("Ellipse") && Pts.Num() >= 2)
			{
				TArray<FVector2D> Poly;
				for (int32 i = 0; i < 24; ++i)
				{
					const double A = 2.0 * PI * i / 24;
					Poly.Add(Pts[0] + FVector2D(FMath::Cos(A) * Pts[1].X, FMath::Sin(A) * Pts[1].Y));
				}
				ClearPolys.Add(Poly);
			}
			else if (Pts.Num() >= 3)
			{
				ClearPolys.Add(Pts);
			}
		}
		else if (Row.Kind == KindRoute && Row.Width > 0.f)
		{
			RouteLines.Add({ Pts, MetersToPx(Row.Width * 0.5) });
		}
		else if (Row.Kind == KindLandmark || Row.Kind == KindGate || Row.Kind == KindMountain)
		{
			const double R = FMath::Max<double>(Row.Width * 0.5 + 80.0, Row.Kind == KindGate ? 300.0 : 120.0);
			for (const FVector2D& P : Pts) { KeepOut.Add({ P, MetersToPx(R) }); }
		}
	}

	BuildGround();

	FRandomStream Stream(Data.Seed);
	int32 AreaLayer = 0;
	for (int32 RowIndex = 0; RowIndex < Data.Rows.Num(); ++RowIndex)
	{
		const FFPGMapLayoutRow& Row = Data.Rows[RowIndex];
		CurrentRowId = Data.RowIds.IsValidIndex(RowIndex) ? Data.RowIds[RowIndex] : NAME_None;
		if      (Row.Kind == KindArea)     { BuildArea(Row, AreaLayer++); }
		else if (Row.Kind == KindCluster)  { BuildCluster(Row, Stream); }
		else if (Row.Kind == KindLandmark || Row.Kind == KindMountain) { BuildLandmark(Row); }
		else if (Row.Kind == KindWall)     { BuildWall(Row); }
		else if (Row.Kind == KindGate)     { BuildGate(Row); }
		else if (Row.Kind == KindRoute)    { if (bShowRoutes) { BuildRoute(Row); } }
		else if (Row.Kind == KindPoi)      { BuildPoi(Row); }
		else if (Row.Kind == KindZone)     { BuildZone(Row); }
	}

	// 도로·공원·가로수 / 초원 나무 (D-25) — 건물·강·산이 다 선 뒤에 빈자리를 채웁니다
	if (bUrbanMap) { DressCity(Stream); }
	if (!bSpaceMap) { DressNature(Stream); }   // 우주엔 나무가 없습니다

	// 전체 지도 바탕 (D-69) — 지명이 있는 맵만. 로딩 중에 만들어 두어 지도를 열 때 멈칫하지 않게.
	if (Data.Rows.ContainsByPredicate([](const FFPGMapLayoutRow& R) { return R.Kind == KindLabel; })) { CartoScene = BuildCartoScene(); }

	UE_LOG(LogFPGMap, Log, TEXT("%s 블록아웃 완료 — 인스턴스 %d개, 배치 %d종"),
		*MapId.ToString(), GetInstanceCount(), Batches.Num());
	return true;
}

// ─────────────────────────────────────────────────────────────
// 배치 도우미
// ─────────────────────────────────────────────────────────────

UMaterialInstanceDynamic* AFPGMapBlockout::GetMaterial(const FLinearColor& Color)
{
	const FString Key = FString::Printf(TEXT("%s_%d"), *ColorKey(Color), CurrentKind);
	if (TObjectPtr<UMaterialInstanceDynamic>* Existing = Materials.Find(Key))
	{
		if (*Existing) { return *Existing; }
	}
	const EKind Kind = static_cast<EKind>(CurrentKind);
	UMaterialInstanceDynamic* MID = nullptr;
	if (Kind == EKind::Surface)
	{
		// 랜드마크·게이트·POI — 살짝 금속성 + 야간 맵에서는 네온처럼 발광
		FPGMaterials::FPaint Paint;
		Paint.Metallic = 0.3f;
		Paint.Roughness = 0.3f;
		Paint.Emissive = Color * MoodFor(MapId).LandmarkGlow;
		Paint.Rim = Color * 0.25f;
		Paint.RimPower = 3.f;
		MID = FPGMaterials::MakeSurface(this, Color, Paint);
	}
	else
	{
		FLinearColor Use = Color;
		if (Kind == EKind::Water)
		{
			// 물은 데이터 색보다 어둡고 덜 선명하게 — 하늘 반사가 색을 얹습니다 (2026-12-03, 영화 톤)
			const float L = Color.GetLuminance();
			Use = FLinearColor::LerpUsingHSV(FLinearColor(L, L, L), Color, 0.55f) * 0.55f;
			Use.A = 1.f;
		}
		MID = FPGMaterials::Make(this, Kind, Use);
	}
	if (!MID) { MID = UMaterialInstanceDynamic::Create(BaseMaterial, this); MID->SetVectorParameterValue(TEXT("Color"), Color); }
	if (Kind == EKind::Building || Kind == EKind::Window)
	{
		MID->SetScalarParameterValue(TEXT("WindowStrength"), WindowStrength);
		MID->SetScalarParameterValue(TEXT("LitRatio"), WindowLitRatio);
	}
	if (Kind == EKind::Terrain)
	{
		MID->SetScalarParameterValue(TEXT("SnowLine"), SnowLineMeters(MapId) * M);
	}
	if (Kind == EKind::Ground)
	{
		// 도심 = 도로망, 자연(사바나·공원·둔치) = 풀·흙 (D-25). 도로 간격은 FPGRoadGrid 와 같아야 합니다.
		const bool bRoads = bUrbanMap && SurfaceOfColor(Color, true) == ESurface::Urban;
		if (!bUrbanMap && Kind == EKind::Ground)
		{
			// 케냐 대지구대 바닥: 사진(나쿠루·헬스게이트)은 붉은 사막이 아니라 누렇고 초록 도는 초원 (D-26)
			const FLinearColor Savanna(0.2f, 0.17f, 0.07f);
			MID->SetVectorParameterValue(TEXT("Color"), FLinearColor::LerpUsingHSV(Color, Savanna, 0.6f));
		}
		MID->SetScalarParameterValue(TEXT("Urban"), bRoads ? 1.f : 0.f);
		const FPGRoadGrid::FConfig& Grid = FPGRoadGrid::Current();
		MID->SetScalarParameterValue(TEXT("GridX"), (float)Grid.Pitch[0]);
		MID->SetScalarParameterValue(TEXT("GridY"), (float)Grid.Pitch[1]);
		MID->SetScalarParameterValue(TEXT("MajorX"), (float)Grid.Major[0]);
		MID->SetScalarParameterValue(TEXT("MajorY"), (float)Grid.Major[1]);
		MID->SetScalarParameterValue(TEXT("GridAngle"), (float)FMath::DegreesToRadians(Grid.AngleDeg));
	}
	Materials.Add(Key, MID);
	return MID;
}

UInstancedStaticMeshComponent* AFPGMapBlockout::GetBatch(UStaticMesh* Mesh, const FLinearColor& Color, bool bSolid)
{
	const FString Key = FString::Printf(TEXT("%s_%s_%d_%d"), *Mesh->GetName(), *ColorKey(Color), bSolid ? 1 : 0, CurrentKind);
	if (TObjectPtr<UInstancedStaticMeshComponent>* Existing = Batches.Find(Key))
	{
		return *Existing;
	}

	UInstancedStaticMeshComponent* ISM = NewObject<UInstancedStaticMeshComponent>(this, NAME_None, RF_Transient);
	ISM->CreationMethod = EComponentCreationMethod::UserConstructionScript;
	ISM->SetupAttachment(SceneRoot);
	ISM->SetMobility(EComponentMobility::Static);
	ISM->SetStaticMesh(Mesh);
	if (CurrentKind == LandmarkKind)
	{
		// 랜드마크 모델 (D-26) — 슬롯 이름으로: Main 데이터 색 · Glass 유리 · Trim 짙은 금속/지붕 · Accent 발광 색 · Stone 밝은 석재
		const bool bTerrain = Mesh->GetName().Contains(TEXT("Escarpment"));   // 절벽: 풀 덮인 대지 + 붉은 암벽 (무광)
		const TArray<FStaticMaterial>& Slots = Mesh->GetStaticMaterials();
		for (int32 i = 0; i < Slots.Num(); ++i)
		{
			const FString Name = Slots[i].MaterialSlotName.ToString();
			UMaterialInterface* Mat = nullptr;
			if (bTerrain)
			{
				TGuardValue<uint8> G(CurrentKind, K(EKind::Terrain));
				Mat = GetMaterial(Name.StartsWith(TEXT("Accent")) ? LandmarkAccent : Color);
			}
			else if (const FLinearColor* Paint = [&Name]() -> const FLinearColor*
				{
					// 실제 사진 색 (2026-12-04): 금박·단청 붉은색·흰 칠·납/철 지붕·개구부 그늘·단청 초록
					static const FLinearColor Gold(0.78f, 0.58f, 0.24f), Red(0.5f, 0.1f, 0.07f), White(0.86f, 0.86f, 0.84f),
						Lead(0.28f, 0.31f, 0.32f), Dark(0.035f, 0.035f, 0.04f), Green(0.16f, 0.44f, 0.38f);
					if (Name.StartsWith(TEXT("Gold")))  { return &Gold; }
					if (Name.StartsWith(TEXT("Red")))   { return &Red; }
					if (Name.StartsWith(TEXT("White"))) { return &White; }
					if (Name.StartsWith(TEXT("Lead")))  { return &Lead; }
					if (Name.StartsWith(TEXT("Dark")))  { return &Dark; }
					if (Name.StartsWith(TEXT("Green"))) { return &Green; }
					return nullptr;
				}())
			{
				const bool bMetal = Name.StartsWith(TEXT("Gold")) || Name.StartsWith(TEXT("Lead"));
				TGuardValue<uint8> G(CurrentKind, K(bMetal ? EKind::Surface : EKind::Facade));
				Mat = GetMaterial(*Paint);
			}
			else if (Name.StartsWith(TEXT("Glass")))
			{
				// 건물 색이 살짝 비치는 반사 유리 (63 빌딩 금빛, 상하이 타워 청록 등)
				TGuardValue<uint8> G(CurrentKind, K(EKind::Window));
				const FLinearColor Tint = FMath::Lerp(FLinearColor(0.22f, 0.26f, 0.3f), Color, 0.4f) * 0.9f;   // HSV 보간은 색상환을 돌아 초록이 됐습니다
				UMaterialInstanceDynamic* Glass = GetMaterial(FLinearColor(Tint.R, Tint.G, Tint.B, 1.f));
				Glass->SetScalarParameterValue(TEXT("PanelVariation"), 0.3f);   // 매끈한 커튼월 (샤드·상하이 타워)
				Mat = Glass;
			}
			else if (Name.StartsWith(TEXT("Trim")))
			{
				TGuardValue<uint8> G(CurrentKind, K(EKind::Surface));
				Mat = GetMaterial(FLinearColor(0.2f, 0.21f, 0.22f));   // 슬레이트·납 지붕, 철골
			}
			else if (Name.StartsWith(TEXT("Accent")))
			{
				TGuardValue<uint8> G(CurrentKind, K(EKind::Surface));
				Mat = GetMaterial(LandmarkAccent);
			}
			else
			{
				TGuardValue<uint8> G(CurrentKind, K(EKind::Facade));
				Mat = GetMaterial(Name.StartsWith(TEXT("Stone")) ? FLinearColor(0.72f, 0.7f, 0.65f) : Color);
			}
			ISM->SetMaterial(i, Mat);
		}
	}
	else
	{
		ISM->SetMaterial(0, GetMaterial(Color));
	}
	if (CurrentKind == K(EKind::Foliage) && Mesh->GetStaticMaterials().Num() >= 2)
	{
		// 나무: 0 잎 · 1 줄기 (Tools/blender/make_props.py). 충돌 없음 — 수만 그루라 물리 몸체를 만들지 않습니다.
		TObjectPtr<UMaterialInstanceDynamic>& Bark = Materials.FindOrAdd(TEXT("TreeTrunk"));
		if (!Bark) { Bark = FPGMaterials::MakeSurface(this, FLinearColor(0.13f, 0.1f, 0.075f), FPGMaterials::FPaint::Matte()); }
		ISM->SetMaterial(1, Bark);
	}
	if (CurrentKind == K(EKind::Facade) && Mesh->GetStaticMaterials().Num() >= 3)
	{
		// 건물 모델 슬롯: 0 외벽(맵 색) · 1 유리 · 2 금속 (Tools/blender/make_buildings.py)
		const float Tint = FMath::Frac(Color.R * 7.31f + Color.G * 3.17f + Color.B * 5.03f);   // 외벽 색마다 유리 톤을 다르게
		// 너무 어두우면 건물이 검은 덩어리로 보였습니다 (2026-12-03 근접 촬영) — 하늘빛 도는 회청색 쪽으로
		const FLinearColor GlassTint = Tint < 0.4f ? FLinearColor(0.2f, 0.27f, 0.32f)         // 청록
			: (Tint < 0.7f ? FLinearColor(0.24f, 0.25f, 0.27f) : FLinearColor(0.27f, 0.23f, 0.19f));   // 무채 · 브론즈
		{
			TGuardValue<uint8> G(CurrentKind, K(EKind::Window));
			ISM->SetMaterial(1, GetMaterial(GlassTint));
		}
		const FString TrimKey = TEXT("BuildingTrim");
		TObjectPtr<UMaterialInstanceDynamic>& Trim = Materials.FindOrAdd(TrimKey);
		if (!Trim)
		{
			FPGMaterials::FPaint P = FPGMaterials::FPaint::Metal();
			P.Roughness = 0.5f;
			Trim = FPGMaterials::MakeSurface(this, FLinearColor(0.16f, 0.17f, 0.18f), P);
		}
		ISM->SetMaterial(2, Trim);
	}
	const bool bCollide = (bSolid || bObstacleCollision) && CurrentKind != K(EKind::Foliage) && CurrentKind != LandmarkKind;
	ISM->SetCollisionProfileName(bCollide ? TEXT("BlockAll") : TEXT("NoCollision"));
	ISM->SetCastShadow(true);
	ISM->RegisterComponent();
	AddInstanceComponent(ISM);

	Generated.Add(ISM);
	Batches.Add(Key, ISM);
	return ISM;
}

void AFPGMapBlockout::AddShapeCentered(UStaticMesh* Mesh, const FLinearColor& Color, const FVector& Center,
	const FVector& Size, const FRotator& Rotation, bool bSolid)
{
	// 엔진 기본 도형의 실제 크기·피벗을 가정하지 않고 바운드에서 읽습니다.
	const FBoxSphereBounds Bounds = Mesh->GetBounds();
	const FVector Unit = Bounds.BoxExtent * 2.0;
	const FVector Scale(Size.X / Unit.X, Size.Y / Unit.Y, Size.Z / Unit.Z);
	const FVector MeshPivot = Rotation.RotateVector(Bounds.Origin * Scale);

	GetBatch(Mesh, Color, bSolid)->AddInstance(
		FTransform(Rotation, Center - MeshPivot, Scale), /*bWorldSpace=*/false);
}

void AFPGMapBlockout::AddShape(UStaticMesh* Mesh, const FLinearColor& Color, const FVector2D& Center, double BaseZ,
	const FVector& Size, double YawDeg, bool bSolid, double PitchDeg, double RollDeg)
{
	AddShapeCentered(Mesh, Color, FVector(Center.X, Center.Y, BaseZ + Size.Z * 0.5), Size,
		FRotator(PitchDeg, YawDeg, RollDeg), bSolid);
}

void AFPGMapBlockout::AddRing(const FLinearColor& Color, const FVector& Center, double Diameter, double Thickness, double NormalYawDeg)
{
	// 세로로 선 고리 — 법선이 NormalYawDeg 방향. 기본 도형에 토러스가 없어 조각으로 만듭니다.
	constexpr int32 Segments = 28;
	const double R = Diameter * 0.5;
	const double SegLen = 2.0 * PI * R / Segments * 1.08;
	const FVector Side = FRotator(0.0, NormalYawDeg + 90.0, 0.0).Vector();   // 고리 평면의 가로축
	for (int32 i = 0; i < Segments; ++i)
	{
		const double A = 2.0 * PI * i / Segments;
		const FVector Offset = Side * (FMath::Cos(A) * R) + FVector::UpVector * (FMath::Sin(A) * R);
		// 조각의 길이 방향 = 원의 접선
		const FVector Tangent = (Side * -FMath::Sin(A) + FVector::UpVector * FMath::Cos(A)).GetSafeNormal();
		const FRotator Rot = FRotationMatrix::MakeFromXZ(Tangent, FRotator(0.0, NormalYawDeg, 0.0).Vector()).Rotator();
		AddShapeCentered(CubeMesh, Color, Center + Offset, FVector(SegLen, Thickness, Thickness), Rot);
	}
}

void AFPGMapBlockout::AddLabel(const FString& Text, const FVector& Location, const FLinearColor& Color)
{
	if (!bShowLabels || Text.IsEmpty()) { return; }

	UTextRenderComponent* T = NewObject<UTextRenderComponent>(this, NAME_None, RF_Transient);
	T->CreationMethod = EComponentCreationMethod::UserConstructionScript;
	T->SetupAttachment(SceneRoot);
	T->SetText(FText::FromString(Text));
	T->SetTextRenderColor(Color.ToFColor(true));
	T->SetHorizontalAlignment(EHTA_Center);
	T->SetVerticalAlignment(EVRTA_TextBottom);
	T->SetWorldSize(60.0 * M);
	// 대부분의 코스가 남→북(+X)으로 진행하므로, 남쪽에서 읽히게 돌려 둡니다.
	T->SetRelativeLocationAndRotation(Location, FRotator(0.0, 180.0, 0.0));
	T->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	T->RegisterComponent();
	AddInstanceComponent(T);
	Generated.Add(T);
	LabelTexts.Add(T);
}

bool AFPGMapBlockout::IsBlockedForScatter(const FVector2D& Px, double FootprintPx) const
{
	for (const auto& R : RiverLines)
	{
		if (DistanceToPolyline(Px, R.Key) < R.Value + FootprintPx) { return true; }
	}
	for (const auto& R : RouteLines)
	{
		if (DistanceToPolyline(Px, R.Key) < R.Value + FootprintPx) { return true; }
	}
	for (const auto& K : KeepOut)
	{
		if (FVector2D::Distance(Px, K.Key) < K.Value + FootprintPx) { return true; }
	}
	for (const TArray<FVector2D>& Poly : ClearPolys)
	{
		if (PointInPolygon(Px, Poly)) { return true; }
	}
	return false;
}

// ─────────────────────────────────────────────────────────────
// 형태별 생성
// ─────────────────────────────────────────────────────────────

void AFPGMapBlockout::BuildGround()
{
	const FVector2D A = PxToWorld(FVector2D(0.0, 0.0));
	const FVector2D B = PxToWorld(Data.CanvasPx);
	const FVector2D Center = (A + B) * 0.5;
	const FVector2D Size(FMath::Abs(A.X - B.X), FMath::Abs(A.Y - B.Y));

	MapCenter = FVector(Center.X, Center.Y, 0.0);
	MapHalfExtent = Size * 0.5;

	// 우주 (D-36): 땅·바다 대신 보이지 않는 경계 + 흐린 격자
	if (bSpaceMap) { BuildSpaceFloor(); return; }

	// 윗면이 Z=0 이 되도록 50 m 두께. 바닥은 항상 충돌합니다 (지형 충돌 데미지 대상).
	{
		// 바탕이 물색이면(뉴욕 — 섬 사이가 강·만) 실제 물로 (D-25)
		TGuardValue<uint8> G(CurrentKind, K(BaseSurface == ESurface::Water ? EKind::Water : EKind::Ground));
		AddShape(CubeMesh, Data.GroundColor, Center, -50.0 * M, FVector(Size.X, Size.Y, 50.0 * M), 0.0, /*bSolid=*/true);
	}

	// 맵 바깥 — 바다(또는 이어지는 땅)를 300 km 까지 깝니다. 없으면 대기 행성의 검은 지면이
	// 지평선에 납작한 남색 띠로 보였습니다 (2026-12-02 촬영). 윗면이 −2 m 라 맵 바닥 아래에 숨습니다.
	{
		const FMood& Mood = MoodFor(MapId);
		TGuardValue<uint8> G(CurrentKind, K(Mood.bOcean ? EKind::Water : EKind::Ground));
		AddShape(CubeMesh, Mood.Surround, Center, -52.0 * M, FVector(300000.0 * M, 300000.0 * M, 50.0 * M), 0.0, /*bSolid=*/true);
	}
}

void AFPGMapBlockout::BuildArea(const FFPGMapLayoutRow& Row, int32 LayerIndex)
{
	TArray<FVector2D> Pts;
	if (!ParsePoints(Row.Points, Pts)) { return; }

	const FLinearColor Color = ParseColor(Row.Color);
	const bool bWater = Row.Shape == TEXT("River") || SurfaceOfColor(Color, bUrbanMap) == ESurface::Water;
	TGuardValue<uint8> KindGuard(CurrentKind, K(bWater ? EKind::Water : EKind::Ground));
	const double Tile = FMath::Max(1.0, MetersToPx(Data.TileMeters));
	// 면끼리 Z-파이팅하지 않게 나중 행일수록 살짝 위에 둡니다.
	const double TopZ = (0.5 + LayerIndex * 0.4) * M;
	const double Thickness = 1.0 * M;

	TFunction<bool(const FVector2D&)> Inside;
	if (Row.Shape == TEXT("Polygon"))
	{
		Inside = [Pts](const FVector2D& P) { return PointInPolygon(P, Pts); };
	}
	else if (Row.Shape == TEXT("Ellipse") && Pts.Num() >= 2)
	{
		const FVector2D C = Pts[0], Rad = Pts[1];
		Inside = [C, Rad](const FVector2D& P)
		{
			const double X = (P.X - C.X) / FMath::Max(Rad.X, 0.01), Y = (P.Y - C.Y) / FMath::Max(Rad.Y, 0.01);
			return X * X + Y * Y <= 1.0;
		};
	}
	else if (Row.Shape == TEXT("River"))
	{
		const double Half = MetersToPx(Row.Width * 0.5);
		Inside = [Pts, Half](const FVector2D& P) { return DistanceToPolyline(P, Pts) <= Half; };
	}
	else
	{
		return;
	}

	// 가로줄 단위로 연속 구간을 하나의 상자로 합칩니다 — 인스턴스 수를 크게 줄입니다.
	for (double Y = Tile * 0.5; Y < Data.CanvasPx.Y; Y += Tile)
	{
		double RunStart = -1.0;
		for (double X = Tile * 0.5; X < Data.CanvasPx.X + Tile; X += Tile)
		{
			const bool bIn = X < Data.CanvasPx.X && Inside(FVector2D(X, Y));
			if (bIn && RunStart < 0.0) { RunStart = X - Tile * 0.5; }
			if (!bIn && RunStart >= 0.0)
			{
				const double RunEnd = X - Tile * 0.5;
				const FVector2D W0 = PxToWorld(FVector2D(RunStart, Y - Tile * 0.5));
				const FVector2D W1 = PxToWorld(FVector2D(RunEnd, Y + Tile * 0.5));
				AddShape(CubeMesh, Color, (W0 + W1) * 0.5, TopZ - Thickness,
					FVector(FMath::Abs(W1.X - W0.X), FMath::Abs(W1.Y - W0.Y), Thickness));
				RunStart = -1.0;
			}
		}
	}

	// 물가 (D-25): 강은 제방·둔치 공원·강변도로, 물 위 땅(뉴욕 섬)은 호안 + 산책로
	if (Row.Shape == TEXT("River") && bUrbanMap) { BuildRiverBanks(Pts, Row.Width * 0.5); }
	else if (!bWater && BaseSurface == ESurface::Water && Row.Shape == TEXT("Polygon")) { BuildShoreline(Pts); }
}

void AFPGMapBlockout::BuildCluster(const FFPGMapLayoutRow& Row, FRandomStream& Stream)
{
	if (Row.Shape == TEXT("Asteroid")) { BuildAsteroids(Row, Stream); return; }   // 우주 소행성대 (D-36)

	TArray<FVector2D> Pts;
	if (!ParsePoints(Row.Points, Pts) || Row.Count <= 0) { return; }

	const FLinearColor Color = ParseColor(Row.Color);
	const bool bPolygon = Pts.Num() >= 3;
	const double RadiusPx = MetersToPx(Row.Width);
	const double MinH = FMath::Max(5.0, (double)Row.Altitude);
	const double MaxH = FMath::Max(MinH, (double)Row.Height);

	UStaticMesh* Mesh = CubeMesh;
	if (Row.Shape == TEXT("Sphere"))   { Mesh = SphereMesh; }
	if (Row.Shape == TEXT("Cylinder")) { Mesh = CylinderMesh; }
	TGuardValue<uint8> KindGuard(CurrentKind, K(Mesh == SphereMesh ? EKind::Surface : EKind::Building));

	FBox2D PolyBox(ForceInit);
	for (const FVector2D& P : Pts) { PolyBox += P; }

	int32 Placed = 0;
	for (int32 Attempt = 0; Attempt < Row.Count * 6 && Placed < Row.Count; ++Attempt)
	{
		FVector2D Px;
		if (bPolygon)
		{
			Px = FVector2D(Stream.FRandRange(PolyBox.Min.X, PolyBox.Max.X), Stream.FRandRange(PolyBox.Min.Y, PolyBox.Max.Y));
			if (!PointInPolygon(Px, Pts)) { continue; }
		}
		else
		{
			// 원 안 균일 분포
			const double R = RadiusPx * FMath::Sqrt(Stream.FRand());
			const double A = Stream.FRandRange(0.f, 2.f * PI);
			Px = Pts[0] + FVector2D(FMath::Cos(A), FMath::Sin(A)) * R;
		}

		// 높을수록 드물게 — 스카이라인이 몇 개의 랜드마크로 읽히도록.
		const double T = FMath::Pow(Stream.FRand(), 2.2);
		const double H = FMath::Lerp(MinH, MaxH, T);
		const double Foot = Mesh == SphereMesh ? H : FMath::Clamp(H * Stream.FRandRange(0.18f, 0.35f), 15.0, 70.0);

		if (Px.X < 0.0 || Px.Y < 0.0 || Px.X > Data.CanvasPx.X || Px.Y > Data.CanvasPx.Y) { continue; }
		if (IsBlockedForScatter(Px, MetersToPx(Foot * 0.5))) { continue; }

		const double Yaw = Stream.FRandRange(0.f, 90.f);
		if (Mesh == CubeMesh)
		{
			if (!AddBuilding(Color, PxToWorld(Px), Foot * M, H * M, Yaw, Stream)) { continue; }   // 도로·공원·다른 건물과 겹침
		}
		else if (Mesh == SphereMesh && TreeMeshes.Num() == TreeCount && SurfaceOfColor(Color, false) == ESurface::Natural)
		{
			// 초록 구 군집 = 나무 (케냐 아카시아) — 나무 모델로 (D-25)
			AddTree(bUrbanMap ? TreeBroad : TreeAcacia, FVector(PxToWorld(Px), 0.0), H / 9.0 * Stream.FRandRange(0.8f, 1.2f), Color, Stream);
		}
		else
		{
			AddShape(Mesh, Color, PxToWorld(Px), 0.0, FVector(Foot * M, Foot * M, H * M), Yaw);
		}
		++Placed;
	}

	if (!Row.Label.IsEmpty() && !bPolygon)
	{
		AddLabel(Row.Label, FVector(PxToWorld(Pts[0]), (MaxH + 40.0) * M), FLinearColor::White);
	}
}

void AFPGMapBlockout::BuildLandmark(const FFPGMapLayoutRow& Row)
{
	TArray<FVector2D> Pts;
	if (!ParsePoints(Row.Points, Pts)) { return; }

	const FLinearColor Color = ParseColor(Row.Color, FLinearColor::White);
	const FVector2D P0 = PxToWorld(Pts[0]);
	const double Base = Row.Altitude * M;
	const double W = FMath::Max(1.0, (double)Row.Width) * M;
	const double H = Row.Height * M;

	if (Row.Shape == TEXT("Station")) { BuildStation(Row); return; }   // 우주정거장 — 팀전 거점 (D-36)

	if (Row.Shape == TEXT("Bridge") && Pts.Num() >= 2)
	{
		if (CVarDetailedBridges)   // 교각·난간·현수교 케이블 (D-25)
		{
			BuildBridge(Row, Pts);
			return;
		}
		const FVector2D P1 = PxToWorld(Pts[1]);
		const FVector2D Dir = Dir2D(P0, P1);
		const double Len = FVector2D::Distance(P0, P1);
		const double Yaw = YawOf(Dir);
		AddShape(CubeMesh, Color, (P0 + P1) * 0.5, Base, FVector(Len, W, 6.0 * M), Yaw);
		// 교각 — 갑판 아래 통과를 눈으로 가늠할 수 있게.
		for (const double F : { 0.25, 0.5, 0.75 })
		{
			AddShape(CubeMesh, Color * 0.8f, P0 + Dir * Len * F, 0.0, FVector(10.0 * M, W * 0.6, Base), Yaw);
		}
		// 주탑 (Height > 0 일 때 — 타워 브리지·사장교)
		if (H > 0.0)
		{
			for (const double F : { 0.3, 0.7 })
			{
				AddShape(CubeMesh, Color, P0 + Dir * Len * F, 0.0, FVector(W, W, H), Yaw);
			}
		}
		AddLabel(Row.Label, FVector((P0 + P1) * 0.5, Base + FMath::Max(H, 40.0 * M) + 20.0 * M), FLinearColor::White);
		return;
	}

	if (Row.Shape == TEXT("Ring"))
	{
		const double NormalYaw = Pts.Num() >= 2 ? YawOf(Dir2D(P0, PxToWorld(Pts[1]))) : 0.0;
		if (UStaticMesh* Eye = CurrentRowId.IsNone() ? nullptr : LoadLandmark(CurrentRowId.ToString()))
		{
			// 런던 아이 모델 (D-26): 바퀴 축 = 모델 Y → 데이터의 법선 방향. 지름 120 m 기준.
			AddLandmarkModel(Eye, Color, Color, FVector(P0, Base), W / (120.0 * M), NormalYaw - 90.0);
			AddLabel(Row.Label, FVector(P0, Base + W + 20.0 * M), FLinearColor::White);
			return;
		}
		AddRing(Color, FVector(P0, Base + W * 0.5), W, FMath::Max(4.0 * M, W * 0.04), NormalYaw);
		AddShape(CubeMesh, Color * 0.7f, P0, 0.0, FVector(12.0 * M, 12.0 * M, Base), NormalYaw);   // 지지대
		AddLabel(Row.Label, FVector(P0, Base + W + 20.0 * M), FLinearColor::White);
		return;
	}

	if (Row.Kind == KindMountain)
	{
		// 능선 있는 절차 지형 (2026-12-03, D-23) — 원뿔 대신. 충돌은 보이지 않는 원뿔이 맡습니다.
		{
			TGuardValue<uint8> KindGuard(CurrentKind, K(EKind::Terrain));
			AddShape(FPGWorldShapes::GetMountain(GetTypeHash(Row.Label)), Color, P0, Base, FVector(W, W, H), 0.0);
			MountainPeaks.Add(P0);
		}
		DressMountain(GetTypeHash(Row.Label), P0, Base, W, H, Color);   // 경사면 숲 (D-25)
		if (bObstacleCollision)
		{
			TGuardValue<uint8> KindGuard(CurrentKind, ColliderKind);
			AddShape(ConeMesh, Color, P0, Base, FVector(W * 0.8, W * 0.8, H), 0.0);
			if (UInstancedStaticMeshComponent* C = GetBatch(ConeMesh, Color, false)) { C->SetVisibility(false); C->SetCastShadow(false); }
		}
		AddLabel(Row.Label, FVector(P0, Base + H + 30.0 * M), FLinearColor::White);
		return;
	}

	// 실제 형태 모델 (D-26) — 없으면 아래 기본 도형
	if (BuildLandmarkModel(Row, P0, Base, W, H)) { return; }

	if (Row.Shape == TEXT("Cone"))
	{
		// 산 위에 얹던 원뿔 만년설은 건너뜁니다 — 지형 재질이 고도로 눈을 그립니다 (D-23).
		for (const FVector2D& Peak : MountainPeaks) { if (FVector2D::Distance(Peak, P0) < 1.0 * M) { return; } }
	}

	UStaticMesh* Mesh = CubeMesh;
	if (Row.Shape == TEXT("Cylinder")) { Mesh = CylinderMesh; }
	if (Row.Shape == TEXT("Cone"))     { Mesh = ConeMesh; }
	if (Row.Shape == TEXT("Sphere"))   { Mesh = SphereMesh; }
	TGuardValue<uint8> KindGuard(CurrentKind, K((Mesh == CubeMesh || Mesh == CylinderMesh) ? EKind::Building : EKind::Surface));

	const double Depth = (Row.Shape == TEXT("Box") && Row.Count > 0) ? Row.Count * M : W;   // Box 는 Count=깊이(m) 허용
	AddShape(Mesh, Color, P0, Base, FVector(W, Depth, H), 0.0);
	AddLabel(Row.Label, FVector(P0, Base + H + 30.0 * M), FLinearColor::White);
}

void AFPGMapBlockout::BuildWall(const FFPGMapLayoutRow& Row)
{
	TArray<FVector2D> Pts;
	if (!ParsePoints(Row.Points, Pts)) { return; }
	const FLinearColor Color = ParseColor(Row.Color);
	// 벽 = 지형 절벽(케냐 대지구대 단층애 등). 판자 같은 상자 대신 길게 늘인 능선 메시를 겹쳐 울퉁불퉁한 벼랑으로 (D-25).
	// 충돌은 예전 상자가 그대로 맡습니다 (보이지 않게).
	const uint32 Seed = GetTypeHash(Row.Points);
	// 실제 단층애 모델 (D-26) — 헬스게이트 사진처럼 평평한 꼭대기 + 수직 암벽. 없으면 능선 메시 (D-25)
	const bool bEscarpment = BuildEscarpment(Row, Pts);
	for (int32 i = 0; i + 1 < Pts.Num(); ++i)
	{
		const FVector2D A = PxToWorld(Pts[i]), B = PxToWorld(Pts[i + 1]);
		const double Len = FVector2D::Distance(A, B);
		const FVector2D Dir = Dir2D(A, B);
		const double Yaw = YawOf(Dir);
		if (bEscarpment) { /* 모델로 이미 세움 */ }
		else
		{
			TGuardValue<uint8> KindGuard(CurrentKind, K(EKind::Terrain));
			// 조각을 촘촘히 겹치고 길게 늘여 봉우리들이 이어진 능선이 되게 (따로 서면 톱니처럼 보였습니다)
			// 간격 0.7W, 조각 길이 약 8W — 봉우리 사이 골이 높이의 1/10 정도로 얕아져 하나의 벼랑으로 읽힙니다
			const int32 Pieces = FMath::Max(1, FMath::CeilToInt(Len / (Row.Width * M * 0.7)));
			for (int32 p = 0; p <= Pieces; ++p)
			{
				FRandomStream Rs(int32(Seed + i * 131 + p * 17));
				const FVector2D C = A + Dir * (Len * p / Pieces) + FVector2D(-Dir.Y, Dir.X) * Rs.FRandRange(-0.3f, 0.3f) * Row.Width * M;
				AddShape(FPGWorldShapes::GetMountain(Seed + uint32(i * 7 + p) % 6u), Color, C, 0.0,
					FVector(Row.Width * M * Rs.FRandRange(7.0f, 9.0f), Row.Width * M * Rs.FRandRange(3.0f, 4.0f), Row.Height * M * Rs.FRandRange(0.88f, 1.0f)), Yaw + Rs.FRandRange(-4.f, 4.f));
			}
		}
		if (bObstacleCollision)
		{
			TGuardValue<uint8> KindGuard(CurrentKind, ColliderKind);
			AddShape(CubeMesh, Color, (A + B) * 0.5, 0.0, FVector(Len + Row.Width * M, Row.Width * M, Row.Height * M), Yaw);
			if (UInstancedStaticMeshComponent* Cb = GetBatch(CubeMesh, Color, false)) { Cb->SetVisibility(false); Cb->SetCastShadow(false); }
		}
	}
	AddLabel(Row.Label, FVector(PxToWorld(Pts[Pts.Num() / 2]), (Row.Height + 40.0) * M), FLinearColor::White);
}

void AFPGMapBlockout::BuildGate(const FFPGMapLayoutRow& Row)
{
	TArray<FVector2D> Pts;
	if (!ParsePoints(Row.Points, Pts)) { return; }

	const FVector2D P0 = PxToWorld(Pts[0]);
	const FVector2D Dir = Pts.Num() >= 2 ? Dir2D(P0, PxToWorld(Pts[1])) : FVector2D(1.0, 0.0);
	const double Yaw = YawOf(Dir);
	const double W = Row.Width * M;
	const double H = W * 0.6;
	const double Bar = FMath::Max(6.0 * M, W * 0.04);
	const double CenterZ = Row.Altitude * M;
	const FLinearColor Color = ParseColor(Row.Color, FLinearColor::White);

	// 진행 방향에 수직인 사각 프레임
	const FVector2D Side(-Dir.Y, Dir.X);
	const FVector C(P0, CenterZ);
	const FRotator Rot(0.0, Yaw, 0.0);
	const FVector SideV(Side, 0.0);
	AddShapeCentered(CubeMesh, Color, C + SideV * (W * 0.5), FVector(Bar, Bar, H), Rot);
	AddShapeCentered(CubeMesh, Color, C - SideV * (W * 0.5), FVector(Bar, Bar, H), Rot);
	AddShapeCentered(CubeMesh, Color, C + FVector(0, 0, H * 0.5), FVector(Bar, W + Bar, Bar), Rot);
	AddShapeCentered(CubeMesh, Color, C - FVector(0, 0, H * 0.5), FVector(Bar, W + Bar, Bar), Rot);

	AddLabel(Row.Label, C + FVector(0, 0, H * 0.5 + 20.0 * M), Color);

	if (Row.Shape == TEXT("Start"))
	{
		bHasStart = true;
		// 게이트 뒤쪽 600 m 에서 출발해 게이트를 통과하며 시작합니다.
		StartLocation = C - FVector(Dir, 0.0) * 600.0 * M;
		StartRotation = Rot;
	}
}

void AFPGMapBlockout::BuildRoute(const FFPGMapLayoutRow& Row)
{
	TArray<FVector2D> Pts;
	if (!ParsePoints(Row.Points, Pts)) { return; }

	const FLinearColor Color = ParseColor(Row.Color, FLinearColor::White);
	const double Spacing = FMath::Max(100.0, (double)(Row.Count > 0 ? Row.Count : 500)) * M;
	const double Z = Row.Altitude * M;

	double Carry = 0.0;
	for (int32 i = 0; i + 1 < Pts.Num(); ++i)
	{
		const FVector2D A = PxToWorld(Pts[i]), B = PxToWorld(Pts[i + 1]);
		const double Len = FVector2D::Distance(A, B);
		const FVector2D Dir = Dir2D(A, B);
		for (double D = Carry; D < Len; D += Spacing)
		{
			AddShapeCentered(SphereMesh, Color, FVector(A + Dir * D, Z), FVector(14.0 * M), FRotator::ZeroRotator);
			Carry = D + Spacing - Len;
		}
	}
	AddLabel(Row.Label, FVector(PxToWorld(Pts[0]), Z + 40.0 * M), Color);
}

void AFPGMapBlockout::BuildPoi(const FFPGMapLayoutRow& Row)
{
	TArray<FVector2D> Pts;
	if (!ParsePoints(Row.Points, Pts)) { return; }

	// docs/05 §5.2 — 구름 위 부유 플랫폼(직경 300~500 m) + 통과형 격납 링.
	const FVector2D P = PxToWorld(Pts[0]);
	const double D = (Row.Width > 0.f ? Row.Width : 400.0) * M;
	const double Z = Row.Altitude * M;
	const FLinearColor Color = ParseColor(Row.Color, FLinearColor::Green);

	BuildSkyPlatform(FVector(P, Z), D, Color);
	AddLabel(FString::Printf(TEXT("%s  %.0fm"), *Row.Label, Row.Altitude), FVector(P, Z + D * 0.6), Color);
}

bool AFPGMapBlockout::AddBuilding(const FLinearColor& RowColor, const FVector2D& Center, double Foot, double H, double Yaw, FRandomStream& Stream)
{
	// 건물 하나를 기단 · 몸체 · 셋백 상층 · 옥상 설비로 조립합니다 (2026-12-03, D-23).
	// 상자 하나였을 때는 "회색 기둥 숲"으로 보였습니다.
	// 외장 3종: 원래 색(콘크리트) · 따뜻한 석재 · 유리 커튼월. 유리는 Color.A < 0.5 로 재질에 알립니다.
	// Blender 모델이 있으면 그것을 씁니다 (D-24). 아래 상자 조합은 모델이 없을 때(재생성 전·테스트)만.
	bool bPlaced = false;
	if (AddBuildingModel(RowColor, Center, Foot, H, Yaw, Stream, bPlaced)) { return bPlaced; }
	const float Pick = Stream.FRand();
	FLinearColor C = RowColor;
	if (H > 60.0 * M && Pick < 0.45f)
	{
		C = FLinearColor(0.2f, 0.26f, 0.32f, 0.f) * FLinearColor(RowColor.R + 0.5f, RowColor.G + 0.5f, RowColor.B + 0.5f, 0.f) * 0.8f;   // 유리
		C.A = 0.f;
	}
	else if (Pick < 0.75f)
	{
		C = RowColor * FLinearColor(1.12f, 1.04f, 0.9f);   // 석재
		C.A = 1.f;
	}

	const double FootY = Foot * Stream.FRandRange(0.7f, 1.f);
	if (H > 90.0 * M)
	{
		// 고층: 기단 · 몸체 · 셋백 · 왕관 · (가장 높은 것만) 첨탑
		const double Podium = FMath::Clamp(H * 0.08, 10.0 * M, 24.0 * M);
		const double Crown = H * Stream.FRandRange(0.08f, 0.16f);
		const double Shaft = H - Podium - Crown;
		const FLinearColor Base(RowColor.R * 0.85f, RowColor.G * 0.85f, RowColor.B * 0.85f, 1.f);
		AddShape(CubeMesh, Base, Center, 0.0, FVector(Foot * 1.35, FootY * 1.35, Podium), Yaw);
		AddShape(CubeMesh, C, Center, Podium, FVector(Foot, FootY, Shaft), Yaw);
		AddShape(CubeMesh, C, Center, Podium + Shaft, FVector(Foot * 0.72, FootY * 0.72, Crown), Yaw);
		const FLinearColor Mech(0.22f, 0.23f, 0.25f, 1.f);
		AddShape(CubeMesh, Mech, Center, H, FVector(Foot * 0.35, FootY * 0.35, 5.0 * M), Yaw);
		if (H > 200.0 * M && Stream.FRand() < 0.6f)
		{
			AddShape(CylinderMesh, Mech, Center, H + 5.0 * M, FVector(2.5 * M, 2.5 * M, H * 0.12), 0.0);
		}
		return true;
	}

	// 중저층: 몸체 + (가끔) 옆동 + 옥상 설비 1~2개
	AddShape(CubeMesh, C, Center, 0.0, FVector(Foot, FootY, H), Yaw);
	if (Stream.FRand() < 0.35f)
	{
		const FVector2D Off = FVector2D(FRotator(0.0, Yaw, 0.0).Vector()) * Foot * 0.55;
		AddShape(CubeMesh, C, Center + Off, 0.0, FVector(Foot * 0.6, FootY * 0.8, H * Stream.FRandRange(0.45f, 0.75f)), Yaw);
	}
	const int32 Units = H < 25.0 * M ? 0 : Stream.RandRange(1, 2);   // 낮은 건물은 옥상 설비 생략 — 인스턴스 수 절약
	for (int32 u = 0; u < Units; ++u)
	{
		const FVector2D Off(Stream.FRandRange(-0.25f, 0.25f) * Foot, Stream.FRandRange(-0.25f, 0.25f) * FootY);
		AddShape(CubeMesh, FLinearColor(0.3f, 0.31f, 0.32f, 1.f), Center + Off, H,
			FVector(Foot * Stream.FRandRange(0.15f, 0.3f), FootY * Stream.FRandRange(0.15f, 0.3f), Stream.FRandRange(2.5f, 5.f) * M), Yaw);
	}
	return true;
}

void AFPGMapBlockout::LoadBuildingModels()
{
	if (BuildingModels.Num() > 0) { return; }
	// 이름 · 등급 (Tools/blender/make_buildings.py 의 VARIANTS 와 맞춤)
	static const TPair<const TCHAR*, int32> Names[] = {
		{ TEXT("Shop_A"), 0 }, { TEXT("Shop_B"), 0 }, { TEXT("Apt_A"), 1 }, { TEXT("Apt_B"), 1 },
		{ TEXT("Office_A"), 2 }, { TEXT("Office_B"), 2 }, { TEXT("Tower_A"), 3 }, { TEXT("Tower_B"), 3 },
		{ TEXT("Terrace_A"), ClassTerrace }, { TEXT("Terrace_B"), ClassTerrace }, { TEXT("Brownstone_A"), ClassBrownstone },
		{ TEXT("Deco_A"), ClassDeco }, { TEXT("Deco_B"), ClassDeco }, { TEXT("Classic_A"), ClassClassic }, { TEXT("Classic_B"), ClassClassic } };
	for (const TPair<const TCHAR*, int32>& N : Names)
	{
		const FString Path = FString::Printf(TEXT("/Game/FPG/Meshes/Buildings/SM_FPG_Bldg_%s.SM_FPG_Bldg_%s"), N.Key, N.Key);
		UStaticMesh* Mesh = Cast<UStaticMesh>(StaticLoadObject(UStaticMesh::StaticClass(), nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet));
		if (!Mesh) { continue; }
		FBuildingModel B;
		B.Mesh = Mesh;
		B.Height = Mesh->GetBounds().BoxExtent.Z * 2.0;
		B.Class = N.Value;
		BuildingModels.Add(B);
		BuildingModelRefs.Add(Mesh);
	}
}

bool AFPGMapBlockout::AddBuildingModel(const FLinearColor& RowColor, const FVector2D& Center, double Foot, double H, double Yaw, FRandomStream& Stream, bool& bOutPlaced)
{
	// 반환: 모델 경로로 처리했는지 (false 면 상자 조합으로). bOutPlaced: 실제로 세웠는지 (겹치면 건너뜀)
	bOutPlaced = false;
	if (BuildingModels.Num() == 0) { return false; }

	// 높이로 등급 후보를 고르고, 그 안에서 높이가 가장 가까운 모델 (둘이 비슷하면 무작위).
	// 아파트(판상형)는 서울 인상의 핵심이라 중층에서 자주 고릅니다.
	const double Hm = H / M;
	const float Roll = Stream.FRand();
	int32 Want;
	if (Hm < 24.0)       { Want = 0; }
	else if (Hm < 70.0)  { Want = Roll < 0.6f ? 1 : 2; }
	else if (Hm < 160.0) { Want = Roll < 0.35f ? 1 : 2; }
	else                 { Want = Roll < 0.3f ? 2 : 3; }

	// 도시 양식 (D-26, 실제 사진 참고) — 런던: 낮은 곳은 벽돌 테라스, 중층은 석조 / 뉴욕: 브라운스톤, 전쟁 전 벽돌 고층(옥상 물탱크)
	// 상하이 와이탄 행: 신고전 석조. 해당 모델이 없으면 원래 등급으로.
	auto Has = [this](int32 C) { for (const FBuildingModel& B : BuildingModels) { if (B.Class == C) { return true; } } return false; };
	int32 Styled = Want;
	if (CurrentRowId == TEXT("SH_BUND")) { Styled = ClassClassic; }
	else if (MapId == TEXT("MAP_LONDON")) { Styled = Hm < 24.0 ? ClassTerrace : (Hm < 70.0 && Roll < 0.6f ? ClassClassic : Want); }
	else if (MapId == TEXT("MAP_NEW_YORK")) { Styled = Hm < 24.0 ? ClassBrownstone : (Hm < 130.0 && Roll < 0.75f ? ClassDeco : Want); }
	if (Has(Styled)) { Want = Styled; }

	const FBuildingModel* Best = nullptr;
	double BestErr = TNumericLimits<double>::Max();
	for (const FBuildingModel& B : BuildingModels)
	{
		if (B.Class != Want) { continue; }
		const double Err = FMath::Abs(FMath::Loge(H / B.Height)) + Stream.FRandRange(0.f, 0.25f);
		if (Err < BestErr) { BestErr = Err; Best = &B; }
	}
	if (!Best) { return false; }

	// 비율을 지키며 키웁니다 — 층 높이가 너무 달라지지 않게 가로·세로 배율을 각각 제한
	const double Sz = FMath::Clamp(H / Best->Height, 0.6, 1.6);
	const double Sxy = FMath::Clamp(H / Best->Height, 0.8, 1.25) * Stream.FRandRange(0.92f, 1.08f);
	const FBoxSphereBounds Bounds = Best->Mesh->GetBounds();
	const FVector Size(Bounds.BoxExtent.X * 2.0 * Sxy, Bounds.BoxExtent.Y * 2.0 * Sxy, Best->Height * Sz);

	// 외벽 색: 맵 색을 바탕으로 콘크리트 · 밝은 석재 · 흰 도장(아파트)
	FLinearColor C = RowColor;
	const float Pick = Stream.FRand();
	if (StyleWallColor(Best->Class, Stream, C)) {}
	else if (Best->Class == 1) { C = FLinearColor::LerpUsingHSV(RowColor, FLinearColor(0.82f, 0.8f, 0.76f), 0.7f); }
	else if (Pick < 0.35f)     { C = RowColor * FLinearColor(1.15f, 1.06f, 0.92f); }
	C = FLinearColor(FMath::Min(C.R, 1.f), FMath::Min(C.G, 1.f), FMath::Min(C.B, 1.f), 1.f);

	// 도심: 도로 격자에 맞춰 90° 단위로 돌리고 블록 안(인도 안쪽)에 넣습니다 — 건물이 도로 위에 서지 않게 (D-25).
	FVector2D Where = Center;
	double UseYaw = Yaw + 90.0 * Stream.RandRange(0, 3);
	if (bUrbanMap)
	{
		const int32 Quarter = Stream.RandRange(0, 3);
		UseYaw = 90.0 * Quarter + FPGRoadGrid::Current().AngleDeg;
		const FVector2D HalfM = (Quarter % 2 == 0) ? FVector2D(Size.X, Size.Y) * 0.5 / M : FVector2D(Size.Y, Size.X) * 0.5 / M;
		const FVector2D Pm = FPGRoadGrid::ToLocal(Center / M);   // 격자 좌표 (맵별 회전, D-26)
		const FIntPoint Blk = FPGRoadGrid::Block(Pm);
		if (IsParkBlock(Blk)) { return true; }
		const FBox2D In = FPGRoadGrid::BlockInterior(Blk);
		const FVector2D Room = In.GetSize() * 0.5 - HalfM - FVector2D(2.0, 2.0);   // 인도에서 2 m 띄움
		if (Room.X < 0.0 || Room.Y < 0.0) { return true; }   // 블록보다 큼
		const FVector2D Cm(FMath::Clamp(Pm.X, In.GetCenter().X - Room.X, In.GetCenter().X + Room.X),
			FMath::Clamp(Pm.Y, In.GetCenter().Y - Room.Y, In.GetCenter().Y + Room.Y));
		const FBox2D Foot2(Cm - HalfM - FVector2D(3.0, 3.0), Cm + HalfM + FVector2D(3.0, 3.0));   // 건물 사이 6 m
		TArray<FBox2D>& Taken = Occupied.FindOrAdd(Blk);
		for (const FBox2D& T : Taken) { if (T.Intersect(Foot2)) { return true; } }
		Taken.Add(Foot2);
		OccupiedHeights.FindOrAdd(Blk).Add(float(Size.Z / M));
		Where = FPGRoadGrid::ToWorld(Cm) * M;
		if (IsBlockedForScatter(Data.Frame.ToPx(Where), MetersToPx(FMath::Max(HalfM.X, HalfM.Y)))) { return true; }
	}
	TGuardValue<uint8> G(CurrentKind, K(EKind::Facade));
	AddShape(Best->Mesh, C, Where, 0.0, Size, UseYaw);
	bOutPlaced = true;
	return true;
}

void AFPGMapBlockout::BuildSkyPlatform(const FVector& DeckCenter, double Diameter, const FLinearColor& Accent)
{
	// 구름 위 부유 플랫폼 (2026-12-03, D-23) — 갑판 · 역원뿔 선체 · 발광띠 · 착륙등 · 관제탑 · 추진기 · 격납 링.
	// 치수는 docs/05 §5.2 (지름 300~500 m). GetPois 의 정박 구(링 중심 = 갑판 위 0.3·D)와 맞춰 둡니다.
	using namespace FPGMaterials;
	const double R = Diameter * 0.5;

	UStaticMeshComponent* Plat = NewObject<UStaticMeshComponent>(this, NAME_None, RF_Transient);
	Plat->CreationMethod = EComponentCreationMethod::UserConstructionScript;
	Plat->SetupAttachment(SceneRoot);
	Plat->SetStaticMesh(FPGWorldShapes::GetPlatform());
	Plat->SetRelativeLocation(DeckCenter);
	Plat->SetRelativeScale3D(FVector(R, R, R));
	FPaint Deck;  Deck.Metallic = 0.2f;  Deck.Roughness = 0.55f;
	FPaint Hull;  Hull.Metallic = 0.75f; Hull.Roughness = 0.38f; Hull.Rim = FLinearColor(0.4f, 0.5f, 0.6f) * 0.08f;
	FPaint Trim;  Trim.Emissive = Accent * 6.f;
	Plat->SetMaterial(FPGWorldShapes::PlatDeck, MakeSurface(this, FLinearColor(0.58f, 0.6f, 0.63f), Deck));
	Plat->SetMaterial(FPGWorldShapes::PlatHull, MakeSurface(this, FLinearColor(0.07f, 0.075f, 0.085f), Hull, EKind::Aircraft));
	Plat->SetMaterial(FPGWorldShapes::PlatTrim, MakeSurface(this, Accent, Trim));
	Plat->SetCollisionProfileName(bObstacleCollision ? TEXT("BlockAll") : TEXT("NoCollision"));
	Plat->RegisterComponent();
	AddInstanceComponent(Plat);
	Generated.Add(Plat);

	const FVector2D P(DeckCenter.X, DeckCenter.Y);
	const double Z = DeckCenter.Z;
	{
		// 갑판 표시 — 중앙 착륙 원 (색) + 안쪽 원 (갑판색) = 고리 무늬
		TGuardValue<uint8> G(CurrentKind, K(EKind::Surface));
		// 갑판 상판 — 절차 메시의 뚜껑이 어둡게 보여(원인 미확인, 2026-12-03 촬영) 밝은 판을 한 겹 덮습니다.
		AddShape(CylinderMesh, FLinearColor(0.5f, 0.52f, 0.55f), P, Z, FVector(R * 1.99, R * 1.99, 0.3 * M));
		AddShape(CylinderMesh, Accent * 0.55f, P, Z + 0.3 * M, FVector(R * 0.62, R * 0.62, 0.25 * M));
		AddShape(CylinderMesh, FLinearColor(0.36f, 0.38f, 0.41f), P, Z + 0.55 * M, FVector(R * 0.56, R * 0.56, 0.2 * M));
		// 관제탑 — 갑판 가장자리 쪽
		const FVector2D TowerAt = P + FVector2D(-0.62, -0.62) * R;
		AddShape(CylinderMesh, FLinearColor(0.2f, 0.21f, 0.23f), TowerAt, Z, FVector(R * 0.12, R * 0.12, R * 0.2));
		AddShape(CylinderMesh, FLinearColor(0.12f, 0.13f, 0.15f), TowerAt, Z + R * 0.2, FVector(R * 0.18, R * 0.18, R * 0.06));
	}
	{
		// 발광: 착륙등 고리 · 관제탑 창 · 비컨 · 선체 아래 추진기
		TGuardValue<uint8> G(CurrentKind, K(EKind::Glow));
		constexpr int32 Lights = 36;
		for (int32 i = 0; i < Lights; ++i)
		{
			const double A = 2.0 * PI * i / Lights;
			AddShape(CubeMesh, Accent * 8.f, P + FVector2D(FMath::Cos(A), FMath::Sin(A)) * R * 0.93, Z,
				FVector(R * 0.035, R * 0.035, 0.6 * M), FMath::RadiansToDegrees(A));
		}
		const FVector2D TowerAt = P + FVector2D(-0.62, -0.62) * R;
		AddShape(CylinderMesh, FLinearColor(1.f, 0.85f, 0.6f) * 3.f, TowerAt, Z + R * 0.205, FVector(R * 0.185, R * 0.185, R * 0.018));
		AddShapeCentered(SphereMesh, FLinearColor(1.f, 0.2f, 0.15f) * 20.f, FVector(TowerAt, Z + R * 0.28), FVector(R * 0.03), FRotator::ZeroRotator);
		for (int32 i = 0; i < 3; ++i)
		{
			const double A = 2.0 * PI * i / 3 + 0.5;
			AddShape(CylinderMesh, FLinearColor(0.55f, 0.8f, 1.f) * 10.f, P + FVector2D(FMath::Cos(A), FMath::Sin(A)) * R * 0.28,
				Z - R * 0.42, FVector(R * 0.1, R * 0.1, R * 0.02));
		}
		// 격납 링 — 네온 (정박 구 중심 = 갑판 위 0.3·D 와 같은 위치)
		AddRing(Accent * 5.f, FVector(P, Z + Diameter * 0.3), Diameter * 0.5, 8.0 * M, 0.0);
	}
	{
		// 링 받침대 — 링 아래쪽 양옆에서 갑판으로
		TGuardValue<uint8> G(CurrentKind, K(EKind::Aircraft));
		const double RingR = Diameter * 0.25, RingZ = Z + Diameter * 0.3;
		for (const double Sgn : { -1.0, 1.0 })
		{
			const double A = FMath::DegreesToRadians(-60.0);
			const FVector Foot(P.X, P.Y + Sgn * RingR * FMath::Cos(A) * 1.25, Z);
			const FVector Top(P.X, P.Y + Sgn * RingR * FMath::Cos(A), RingZ + RingR * FMath::Sin(A));
			const FVector Mid = (Foot + Top) * 0.5;
			const FRotator Rot = FRotationMatrix::MakeFromZ(Top - Foot).Rotator();
			AddShapeCentered(CubeMesh, FLinearColor(0.1f, 0.11f, 0.12f), Mid, FVector(6.0 * M, 6.0 * M, (Top - Foot).Size()), Rot);
		}
	}
}

void AFPGMapBlockout::BuildZone(const FFPGMapLayoutRow& Row)
{
	TArray<FVector2D> Pts;
	if (!ParsePoints(Row.Points, Pts)) { return; }

	const FVector2D C = PxToWorld(Pts[0]);
	const double R = Row.Width * 0.5 * M;
	const FLinearColor Color = ParseColor(Row.Color, FLinearColor::White);

	// 팀전 거점 링은 경기 규칙(팀전 진행자)이 직접 세웁니다 — 다른 모드에서는 보이지 않아야 합니다 (D-37).
	if (Row.Shape == TEXT("TeamBase")) { return; }
	// 우주 (D-36)
	if (Row.Shape == TEXT("Space"))  { BuildStarfield(Row); return; }
	if (Row.Shape == TEXT("Nebula")) { BuildNebula(Row); return; }
	if (Row.Shape == TEXT("Planet")) { BuildPlanet(Row); return; }
	if (Row.Shape == TEXT("Wreck"))  { BuildWreck(Row); return; }
	if (Row.Shape == TEXT("Boundary") && bSpaceMap) { BuildSpaceBoundary(Row); return; }

	if (Row.Shape == TEXT("Boundary"))
	{
		// 전투 공역 경계 — 400 m 마다 기둥. Height 0 이면 세우지 않습니다 (개인전 범위만 정함, D-69).
		if (Row.Height <= 0.f) { return; }
		const int32 Posts = FMath::Clamp(FMath::RoundToInt(2.0 * PI * R / (400.0 * M)), 12, 200);
		for (int32 i = 0; i < Posts; ++i)
		{
			const double A = 2.0 * PI * i / Posts;
			AddShape(CylinderMesh, Color, C + FVector2D(FMath::Cos(A), FMath::Sin(A)) * R, 0.0,
				FVector(20.0 * M, 20.0 * M, (Row.Height > 0.f ? Row.Height : 600.0) * M));
		}
		return;
	}

	// 안개·먼지·상승기류·분수 등 — 둘레에 낮은 표지 기둥과 이름표만 둡니다 (블록아웃).
	const double H = (Row.Height > 0.f ? Row.Height : 60.0) * M;
	for (int32 i = 0; i < 12; ++i)
	{
		const double A = 2.0 * PI * i / 12;
		AddShape(CylinderMesh, Color, C + FVector2D(FMath::Cos(A), FMath::Sin(A)) * R, Row.Altitude * M,
			FVector(8.0 * M, 8.0 * M, H));
	}
	AddLabel(Row.Label, FVector(C, Row.Altitude * M + H + 30.0 * M), Color);
}

bool AFPGMapBlockout::GetStartTransform(FVector& OutLocation, FRotator& OutRotation) const
{
	if (!bHasStart) { return false; }
	OutLocation = GetActorTransform().TransformPosition(StartLocation);
	OutRotation = StartRotation + FRotator(0.0, GetActorRotation().Yaw, 0.0);
	return true;
}

// ─────────────────────────────────────────────────────────────
// 게임플레이 조회 — 코인·랜덤박스·상점 배치 (docs/06 §6.9)
// ─────────────────────────────────────────────────────────────

void AFPGMapBlockout::GetRoutePaths(TArray<TArray<FVector>>& Out) const
{
	const FVector Origin = GetActorLocation();
	for (const FFPGMapLayoutRow& Row : Data.Rows)
	{
		if (Row.Kind != KindRoute) { continue; }
		TArray<FVector2D> Pts;
		if (!ParsePoints(Row.Points, Pts) || Pts.Num() < 2) { continue; }
		TArray<FVector>& Path = Out.AddDefaulted_GetRef();
		for (const FVector2D& P : Pts) { Path.Add(Origin + FVector(PxToWorld(P), Row.Altitude * M)); }
	}
}

void AFPGMapBlockout::GetPois(TArray<FPoiInfo>& Out) const
{
	const FVector Origin = GetActorLocation();
	for (const FFPGMapLayoutRow& Row : Data.Rows)
	{
		if (Row.Kind != KindPoi) { continue; }
		TArray<FVector2D> Pts;
		if (!ParsePoints(Row.Points, Pts)) { continue; }
		// BuildPoi 와 같은 치수: 플랫폼 지름 D, 링은 플랫폼 위 0.3·D.
		const double D = (Row.Width > 0.f ? Row.Width : 400.0) * M;
		FPoiInfo& Info = Out.AddDefaulted_GetRef();
		Info.Type = Row.Shape;
		Info.Label = Row.Label;
		Info.Center = Origin + FVector(PxToWorld(Pts[0]), Row.Altitude * M + D * 0.2);
		Info.Radius = D * 0.6;
	}
}

bool AFPGMapBlockout::GetTeamBases(TArray<FTeamBase>& Out) const
{
	Out.Reset();
	for (const FFPGMapLayoutRow& Row : Data.Rows)
	{
		if (Row.Kind != KindZone || Row.Shape != TEXT("TeamBase")) { continue; }
		TArray<FVector2D> Pts;
		if (!ParsePoints(Row.Points, Pts) || Pts.Num() == 0) { continue; }
		FTeamBase& B = Out.AddDefaulted_GetRef();
		B.Team = Row.Count;
		B.Center = GetActorLocation() + FVector(PxToWorld(Pts[0]), Row.Altitude * M);
		B.Radius = Row.Width * 0.5 * M;
		B.HalfHeight = Row.Height * 0.5 * M;
		B.Label = Row.Label;
	}
	Out.Sort([](const FTeamBase& A, const FTeamBase& B) { return A.Team < B.Team; });
	return Out.Num() == 2;
}

bool AFPGMapBlockout::GetBoundary(FVector& OutCenter, double& OutRadius) const
{
	for (const FFPGMapLayoutRow& Row : Data.Rows)
	{
		if (Row.Kind != KindZone || Row.Shape != TEXT("Boundary")) { continue; }
		TArray<FVector2D> Pts;
		if (!ParsePoints(Row.Points, Pts)) { continue; }
		OutCenter = GetActorLocation() + FVector(PxToWorld(Pts[0]), 0.0);
		OutRadius = Row.Width * 0.5 * M;
		return true;
	}
	return false;
}
