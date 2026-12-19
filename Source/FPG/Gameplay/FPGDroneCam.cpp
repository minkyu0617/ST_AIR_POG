#include "Gameplay/FPGDroneCam.h"

#include "Core/FPGActorIterator.h"
#include "Flight/FPGAircraftPawn.h"
#include "Gameplay/FPGAllyView.h"
#include "Gameplay/FPGDroneCarrier.h"

#include "Components/SceneCaptureComponent2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"

namespace
{
	/** '신호 끊김' 을 보여 주는 시간 (초). UX 상수. */
	constexpr float LostHoldSec = 1.2f;
	/** 표적을 바라보는 최대 거리 (cm) — 더 멀면 진행 방향. UX 상수. */
	constexpr float LookRangeCm = 3000.f * 100.f;
}

AFPGDroneCam::AFPGDroneCam()
{
	PrimaryActorTick.bCanEverTick = true;
	// 드론이 이번 프레임 움직인 뒤에 찍어야 한 프레임 늦지 않습니다.
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));

	Capture = CreateDefaultSubobject<USceneCaptureComponent2D>(TEXT("DroneCapture"));
	Capture->SetupAttachment(GetRootComponent());
	Capture->CaptureSource = ESceneCaptureSource::SCS_FinalColorLDR;
	Capture->bCaptureEveryFrame = false;
	Capture->bCaptureOnMovement = false;
	Capture->bAlwaysPersistRenderingState = true;   // 노출·TAA 기록 유지 — 깜빡임 방지
	Capture->ShowFlags.SetMotionBlur(false);
	Capture->FOVAngle = FeedFov;
	FPostProcessSettings& PP = Capture->PostProcessSettings;
	// 작은 창이라 비싼 것은 줄입니다 (아군 시점 창 D-63 과 같음)
	PP.bOverride_DynamicGlobalIlluminationMethod = true;
	PP.DynamicGlobalIlluminationMethod = EDynamicGlobalIlluminationMethod::None;
	PP.bOverride_ReflectionMethod = true;
	PP.ReflectionMethod = EReflectionMethod::ScreenSpace;
	PP.bOverride_MotionBlurAmount = true;
	PP.MotionBlurAmount = 0.f;
	// 감시 카메라 느낌 — 색을 거의 빼고 대비를 올리고 가장자리를 어둡게
	PP.bOverride_ColorSaturation = true;
	PP.ColorSaturation = FVector4(0.18f, 0.18f, 0.18f, 1.f);
	PP.bOverride_ColorContrast = true;
	PP.ColorContrast = FVector4(1.05f, 1.05f, 1.05f, 1.f);
	// 어두운 곳 끌어올림 — 밤 맵(상하이 등)에서 대비만 올리면 창이 거의 검게 나와 감시 카메라처럼 암부를 밝힘
	PP.bOverride_ColorGamma = true;
	PP.ColorGamma = FVector4(1.6f, 1.6f, 1.6f, 1.f);
	PP.bOverride_VignetteIntensity = true;
	PP.VignetteIntensity = 0.45f;
	Capture->PostProcessBlendWeight = 1.f;
}

AFPGDroneCam* AFPGDroneCam::Get(const UWorld* World)
{
	if (!World) { return nullptr; }
	for (TFPGActorIterator<AFPGDroneCam> It(World); It; ++It) { return *It; }
	return nullptr;
}

AFPGDroneCam* AFPGDroneCam::GetOrSpawn(UWorld* World)
{
	if (AFPGDroneCam* Existing = Get(World)) { return Existing; }
	if (!World) { return nullptr; }
	FActorSpawnParameters SP;
	SP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	return World->SpawnActor<AFPGDroneCam>(FVector::ZeroVector, FRotator::ZeroRotator, SP);
}

void AFPGDroneCam::EnsureTarget()
{
	if (RenderTarget) { return; }
	RenderTarget = NewObject<UTextureRenderTarget2D>(this, NAME_None, RF_Transient);
	RenderTarget->RenderTargetFormat = RTF_RGBA8_SRGB;
	RenderTarget->ClearColor = FLinearColor(0.03f, 0.05f, 0.06f, 1.f);
	RenderTarget->InitAutoFormat(FeedWidth, FeedHeight);
	RenderTarget->UpdateResourceImmediate(true);
	Capture->TextureTarget = RenderTarget;
}

AFPGWingDrone* AFPGDroneCam::NextDrone(int32 From) const
{
	const UFPGDroneCarrierComponent* C = Carrier.Get();
	if (!C) { return nullptr; }
	TArray<AFPGWingDrone*> All;
	C->GetDrones(All);
	AFPGWingDrone* Best = nullptr;
	for (AFPGWingDrone* D : All)
	{
		if (!D || !D->IsAlive() || D->GetIndex() <= From) { continue; }
		if (!Best || D->GetIndex() < Best->GetIndex()) { Best = D; }
	}
	return Best;
}

void AFPGDroneCam::Cycle(UFPGDroneCarrierComponent* InCarrier)
{
	if (!InCarrier) { Close(); return; }
	if (Carrier.Get() != InCarrier) { Close(); Carrier = InCarrier; }
	// 지금 보는 드론 다음 번호 → 없으면 닫기 (처음이면 첫 드론)
	const int32 From = (IsShowing() && Drone.IsValid()) ? Drone->GetIndex() : (IsShowing() ? Slot - 1 : -1);
	const bool bWasOpen = IsShowing();
	AFPGWingDrone* Next = NextDrone(From);
	if (!Next && !bWasOpen) { Next = NextDrone(-1); }
	if (!Next) { Close(); return; }
	Follow(InCarrier, Next);
}

void AFPGDroneCam::Follow(UFPGDroneCarrierComponent* InCarrier, AFPGWingDrone* InDrone)
{
	if (!InCarrier || !InDrone || !InDrone->IsAlive()) { return; }
	EnsureTarget();
	Carrier = InCarrier;
	Drone = InDrone;
	Slot = InDrone->GetIndex() + 1;
	LostAt = -1.f;
	bLostByStrike = false;
	bWasStriking = InDrone->IsStriking();
	// 자기 몸체는 찍지 않음
	Capture->HiddenActors.Reset();
	Capture->HiddenActors.Add(InDrone);
	// 같은 자리의 팀전 아군 시점 창(D-63)은 닫음 — 나중에 연 창 하나만
	if (AFPGAllyView* AV = AFPGAllyView::Get(GetWorld()); AV && AV->IsShowing()) { AV->Hide(); }
	UpdateCapture(0.f, /*bSnap=*/true);
}

void AFPGDroneCam::Close()
{
	Carrier.Reset();
	Drone.Reset();
	LookTarget.Reset();
	Slot = 0;
	LostAt = -1.f;
	bLostByStrike = false;
	bWasStriking = false;
	if (Capture) { Capture->HiddenActors.Reset(); }
}

void AFPGDroneCam::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!Carrier.IsValid()) { if (Slot != 0) { Close(); } return; }

	// 운용기가 격추·기체 교체·숨김이면 닫음. 팀전 아군 시점 창을 열었으면 그쪽에 자리를 넘김.
	const UFPGDroneCarrierComponent* C = Carrier.Get();
	const AFPGAircraftPawn* CarrierPawn = Cast<AFPGAircraftPawn>(C->GetOwner());
	const AFPGAllyView* AV = AFPGAllyView::Get(GetWorld());
	if (!CarrierPawn || !C->IsCarrier() || CarrierPawn->IsHidden() || (AV && AV->IsShowing()))
	{
		Close();
		return;
	}

	const float Now = GetWorld()->GetTimeSeconds();
	if (LostAt >= 0.f)
	{
		// 신호 끊김 — 마지막 장면을 두고 잠시 뒤 다음 드론으로, 없으면 닫음
		if (Now - LostAt >= LostHoldSec)
		{
			if (AFPGWingDrone* Next = NextDrone(Slot - 1) ? NextDrone(Slot - 1) : NextDrone(-1)) { Follow(Carrier.Get(), Next); }
			else { Close(); }
		}
		return;
	}
	const AFPGWingDrone* D = Drone.Get();
	if (!D || !D->IsAlive())
	{
		LostAt = Now;
		bLostByStrike = bWasStriking;
		LookTarget.Reset();
		return;
	}
	bWasStriking = D->IsStriking();
	UpdateCapture(DeltaSeconds, false);
}

void AFPGDroneCam::UpdateCapture(float DeltaSeconds, bool bSnap)
{
	const AFPGWingDrone* D = Drone.Get();
	const UFPGDroneCarrierComponent* C = Carrier.Get();
	if (!D || !C || !Capture) { return; }

	FVector Fwd = D->GetVelocity().GetSafeNormal();
	if (Fwd.IsNearlyZero()) { Fwd = D->GetActorForwardVector(); }
	// 짐벌 = 기수 아래 (모형 약 4 m — 앞 2.6 m · 아래 0.6 m)
	const FVector Loc = D->GetActorLocation() + Fwd * 260.f - FVector::UpVector * 60.f;

	// 바라볼 곳 — 돌입 중이면 기수 방향(표적에 꽂히는 장면), 아니면 기총 대상 → 공격 표적 → 진행 방향을 조금 내려다봄
	AActor* Look = nullptr;
	FRotator Want;
	if (D->IsStriking())
	{
		Want = Fwd.Rotation();
		Look = D->GetStrikeTarget();
	}
	else
	{
		for (AActor* Cand : { D->GetGunTarget(), C->GetAttackTarget() })
		{
			if (Cand && FVector::DistSquared(Cand->GetActorLocation(), Loc) <= LookRangeCm * LookRangeCm) { Look = Cand; break; }
		}
		if (Look) { Want = (Look->GetActorLocation() - Loc).Rotation(); }
		else
		{
			Want = Fwd.Rotation();
			Want.Pitch -= (C->GetMode() == EFPGDroneMode::Scout) ? 12.f : 6.f;   // 정찰은 땅을 더 내려다봄
		}
	}
	Want.Roll = 0.f;
	LookTarget = Look;
	ViewRot = bSnap ? Want : FMath::RInterpTo(ViewRot, Want, DeltaSeconds, D->IsStriking() ? 12.f : 5.f);
	ViewLoc = Loc;

	Capture->SetWorldLocationAndRotation(ViewLoc, ViewRot);
	Capture->FOVAngle = FeedFov;
	Capture->CaptureScene();
}
