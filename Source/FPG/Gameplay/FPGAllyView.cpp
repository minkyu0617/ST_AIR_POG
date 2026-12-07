#include "Gameplay/FPGAllyView.h"

#include "Combat/FPGHealthComponent.h"
#include "Core/FPGActorIterator.h"
#include "Flight/FPGAircraftPawn.h"

#include "Camera/CameraTypes.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"

namespace
{
	/** '격추됨' 을 보여 주는 시간 (초). UX 상수. */
	constexpr float DownHoldSec = 1.5f;
}

AFPGAllyView::AFPGAllyView()
{
	PrimaryActorTick.bCanEverTick = true;
	// 아군 카메라(스프링 암)가 움직인 뒤에 찍어야 한 프레임 늦지 않습니다.
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));

	Capture = CreateDefaultSubobject<USceneCaptureComponent2D>(TEXT("AllyCapture"));
	Capture->SetupAttachment(GetRootComponent());
	Capture->CaptureSource = ESceneCaptureSource::SCS_FinalColorLDR;
	Capture->bCaptureEveryFrame = false;
	Capture->bCaptureOnMovement = false;
	Capture->bAlwaysPersistRenderingState = true;   // 노출·TAA 기록 유지 — 매 프레임 깜빡임 방지
	Capture->ShowFlags.SetMotionBlur(false);
	Capture->FOVAngle = 95.f;
	// 작은 창이라 비싼 것은 줄입니다 (본 화면 품질에는 영향 없음)
	FPostProcessSettings& PP = Capture->PostProcessSettings;
	PP.bOverride_DynamicGlobalIlluminationMethod = true;
	PP.DynamicGlobalIlluminationMethod = EDynamicGlobalIlluminationMethod::None;
	PP.bOverride_ReflectionMethod = true;
	PP.ReflectionMethod = EReflectionMethod::ScreenSpace;
	PP.bOverride_MotionBlurAmount = true;
	PP.MotionBlurAmount = 0.f;
	Capture->PostProcessBlendWeight = 1.f;
}

AFPGAllyView* AFPGAllyView::Get(UWorld* World)
{
	if (!World) { return nullptr; }
	for (TFPGActorIterator<AFPGAllyView> It(World); It; ++It) { return *It; }
	return nullptr;
}

void AFPGAllyView::Show(AFPGAircraftPawn* InTarget, int32 InSlot)
{
	if (!InTarget) { Hide(); return; }
	if (!RenderTarget)
	{
		RenderTarget = NewObject<UTextureRenderTarget2D>(this, NAME_None, RF_Transient);
		RenderTarget->RenderTargetFormat = RTF_RGBA8_SRGB;
		RenderTarget->ClearColor = FLinearColor(0.05f, 0.1f, 0.17f, 1.f);
		RenderTarget->InitAutoFormat(FeedWidth, FeedHeight);
		RenderTarget->UpdateResourceImmediate(true);
		Capture->TextureTarget = RenderTarget;
	}
	Target = InTarget;
	Slot = InSlot;
	DownSince = -1.f;
	UpdateCapture(0.f);
}

void AFPGAllyView::Hide()
{
	Target.Reset();
	Slot = 0;
	DownSince = -1.f;
}

void AFPGAllyView::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!Target.IsValid())
	{
		if (Slot != 0) { Hide(); }   // 기체가 사라짐 (맵 이동 등)
		return;
	}
	const float Now = GetWorld()->GetTimeSeconds();
	if (DownSince >= 0.f)
	{
		// 격추 표시 중 — 마지막 장면을 그대로 두고 잠시 뒤 닫음
		if (Now - DownSince >= DownHoldSec) { Hide(); }
		return;
	}
	const AFPGAircraftPawn* P = Target.Get();
	const UFPGHealthComponent* H = P->GetHealth();
	if (P->IsHidden() || (H && H->IsDead()))
	{
		DownSince = Now;
		return;
	}
	UpdateCapture(DeltaSeconds);
}

void AFPGAllyView::UpdateCapture(float DeltaSeconds)
{
	AFPGAircraftPawn* P = Target.Get();
	if (!P || !Capture) { return; }
	// 그 기체가 화면 주인일 때 쓰는 시점 그대로 (활성 카메라 컴포넌트)
	FMinimalViewInfo View;
	P->CalcCamera(DeltaSeconds, View);
	Capture->SetWorldLocationAndRotation(View.Location, View.Rotation);
	Capture->FOVAngle = View.FOV;
	Capture->CaptureScene();
}
