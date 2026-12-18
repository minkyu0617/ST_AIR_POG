#include "UI/FPGFullMapWidget.h"

#include "UI/FPGHudPaint.h"
#include "UI/FPGHudStyle.h"
#include "UI/FPGHudWidget.h"
#include "UI/FPGRoleMarks.h"
#include "UI/FPGSignalPaint.h"
#include "UI/FPGUiKit.h"
#include "Combat/FPGHealthComponent.h"
#include "Core/FPGActorIterator.h"
#include "Flight/FPGAircraftPawn.h"
#include "Gameplay/FPGFlightGuide.h"
#include "Gameplay/FPGItemRules.h"
#include "Gameplay/FPGMatchDirector.h"
#include "Gameplay/FPGScenarioDirector.h"
#include "Gameplay/FPGTeamMatchDirector.h"
#include "World/FPGMapBlockout.h"

#include "Async/Async.h"
#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Input/Reply.h"

#define LOCTEXT_NAMESPACE "FPGFullMap"

using namespace FPGHud;
using namespace FPGHudPaint;

namespace
{
	constexpr float Edge = 48.f;
	constexpr float TopBand = 116.f;    // 팀 점수판(위 가운데) 아래부터
	constexpr float BottomBand = 72.f;  // 도움말 줄
	constexpr float SideMin = 392.f;    // 좌우 패널 자리 (48 + 320 + 24)
	constexpr float PanelTop = 140.f;   // 왼쪽 위 역할 카드 아래
	constexpr double M = 100.0;         // cm → m

	FString Meters(double Cm)
	{
		const double Mtr = Cm / M;
		return Mtr >= 1000.0 ? FString::Printf(TEXT("%.1f km"), Mtr / 1000.0) : FString::Printf(TEXT("%d m"), FMath::RoundToInt(Mtr));
	}

	FString PoiName(const AFPGMapBlockout::FPoiInfo& P)
	{
		if (P.Type == TEXT("WeaponShop")) { return TEXT("무기점"); }
		if (P.Type == TEXT("RepairBay")) { return TEXT("정비소"); }
		if (P.Type == TEXT("AircraftStore")) { return TEXT("비행기 마켓"); }
		return P.Label.IsEmpty() ? P.Type.ToString() : P.Label;
	}

	// ── 어두운 작전지도 위 그리기 (D-71) — 글자는 밝게, 테두리는 어둡게 ──
	constexpr double SectorCm = 500000.0;   // 작전 격자 한 칸 5 km (A1, B3 …)
	constexpr float RulerW = 24.f;          // 격자 이름을 적는 위·왼쪽 띠

	FSlateFontInfo Halo(FSlateFontInfo F, float Width = 2.f, FLinearColor Col = FLinearColor(0.004f, 0.006f, 0.005f, 0.9f))
	{
		F.OutlineSettings = FFontOutlineSettings(FMath::RoundToInt(Width), Col);
		return F;
	}

	/** C 를 중심으로 기울여 쓴 글자 (도, 시계 방향) */
	void TextRotated(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo, const FString& Str, const FVector2f& C,
		const FSlateFontInfo& F, const FLinearColor& Col, float Deg)
	{
		const FVector2f Sz = MeasureText(Str, F);
		const FPaintGeometry PG = Geo.ToPaintGeometry(Sz, FSlateLayoutTransform(C - Sz * 0.5f),
			FSlateRenderTransform(FQuat2D(FMath::DegreesToRadians(Deg))), FVector2f(0.5f, 0.5f));
		FSlateDrawElement::MakeText(Out, Layer, PG, Str, F, ESlateDrawEffect::None, Col);
	}

	/** 채운 다각형 — 첫 점에서 부채꼴. 가장자리는 같은 색 선으로 매끈하게. */
	void Fill(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo, const TArray<FVector2f>& Pts, const FLinearColor& Col)
	{
		if (Pts.Num() < 3 || !FSlateApplication::IsInitialized()) { return; }
		const FSlateResourceHandle Res = FSlateApplication::Get().GetRenderer()->GetResourceHandle(*WhiteBrush());
		const FSlateRenderTransform& Xf = Geo.GetAccumulatedRenderTransform();
		const FColor Vc = Col.ToFColor(true);
		TArray<FSlateVertex> V;
		TArray<SlateIndex> I;
		for (const FVector2f& P : Pts) { V.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(Xf, P, FVector2f(0.5f, 0.5f), Vc)); }
		for (int32 k = 1; k + 1 < Pts.Num(); ++k) { I.Append({ SlateIndex(0), SlateIndex(k), SlateIndex(k + 1) }); }
		FSlateDrawElement::MakeCustomVerts(Out, Layer, Res, V, I, nullptr, 0, 0);
	}

	/** 색 판 위 글자 — 왼쪽 위가 아니라 가운데 기준. 판 크기를 돌려줌. */
	FVector2f Pill(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo, const FString& Str, const FVector2f& C,
		const FSlateFontInfo& F, const FLinearColor& Back, const FLinearColor& InkC)
	{
		static const FSlateBrush Round = RoundedBrush(FLinearColor::White, 8.f);
		const FVector2f Sz = MeasureText(Str, F) + FVector2f(18.f, 6.f);
		FSlateDrawElement::MakeBox(Out, Layer, PaintAt(Geo, C - Sz * 0.5f + FVector2f(0.f, 2.f), Sz), &Round, ESlateDrawEffect::None, FLinearColor(0.f, 0.f, 0.f, 0.25f));
		FSlateDrawElement::MakeBox(Out, Layer, PaintAt(Geo, C - Sz * 0.5f, Sz), &Round, ESlateDrawEffect::None, Back);
		Text(Out, Layer + 1, Geo, Str, C, F, InkC, 0.5f, 0.5f);
		return Sz;
	}

	/** 색 판 위 글자색 — 네온처럼 밝은 판에는 어두운 글자 (D-70) */
	FLinearColor InkOn(const FLinearColor& Back) { return Back.GetLuminance() > 0.45f ? FPGRoleMarks::DarkColor() : FLinearColor::White; }

	/** 흰 글자를 얹는 핀·이름판 색 */
	FLinearColor Solid(const FLinearColor& C) { return FLinearColor(C.R * 0.9f, C.G * 0.9f, C.B * 0.9f, C.A); }
	/** 어두운 바탕에서 읽히게 흰색을 섞은 글자색 */
	FLinearColor Pale(const FLinearColor& C, float K = 0.3f) { return FMath::Lerp(C, FLinearColor(1.f, 1.f, 1.f, C.A), K); }
	FLinearColor Strategic() { return Hex(TEXT("FFD84A")); }   // 거점 노랑
}

TSharedRef<SWidget> UFPGFullMapWidget::RebuildWidget()
{
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		WidgetTree->RootWidget = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("FullMapRoot"));
	}
	return Super::RebuildWidget();
}

// ─────────────────────────────────────────────────────────────
// 보기 · 좌표
// ─────────────────────────────────────────────────────────────

void UFPGFullMapWidget::Layout(const FVector2f& InSize)
{
	Size = InSize;
	MapSize.Y = FMath::Max(320.f, Size.Y - TopBand - BottomBand);
	// 지도 바탕이 있으면 맵 모양 그대로 — 가장자리에 빈 여백이 남지 않게
	float Aspect = 1.45f;
	if (HasCarto()) { const FVector2D H = Blockout->GetMapHalfExtent(); if (H.X > 0.0) { Aspect = FMath::Clamp(float(H.Y / H.X), 0.9f, 1.45f); } }
	MapSize.X = FMath::Clamp(Size.X - 2.f * SideMin, 320.f, MapSize.Y * Aspect);
	MapPos = FVector2f((Size.X - MapSize.X) * 0.5f, TopBand);
}

bool UFPGFullMapWidget::InMap(const FVector2f& P) const
{
	return P.X >= MapPos.X && P.Y >= MapPos.Y && P.X <= MapPos.X + MapSize.X && P.Y <= MapPos.Y + MapSize.Y;
}

FVector2f UFPGFullMapWidget::ToMap(const FVector& W) const
{
	return MapCenterPx() + FVector2f(float((W.Y - ViewCenter.Y) * PxPerCm), float(-(W.X - ViewCenter.X) * PxPerCm));
}

FVector UFPGFullMapWidget::ToWorld(const FVector2f& P) const
{
	const FVector2f D = P - MapCenterPx();
	return FVector(ViewCenter.X - D.Y / PxPerCm, ViewCenter.Y + D.X / PxPerCm, 0.0);
}

void UFPGFullMapWidget::FitView()
{
	// 맵 바닥 범위 + 공역 경계. 맵이 없으면(테스트 레벨) 표식이 다 들어오게.
	FBox2D B(ForceInit);
	if (const AFPGMapBlockout* Map = Blockout.Get())
	{
		const FVector C = Map->GetMapCenter();
		const FVector2D H = Map->GetMapHalfExtent();
		if (H.X > 0.0 && H.Y > 0.0) { B += FVector2D(C.X - H.X, C.Y - H.Y); B += FVector2D(C.X + H.X, C.Y + H.Y); }
		FVector BC; double BR = 0.0;
		if (Map->GetBoundary(BC, BR)) { B += FVector2D(BC.X - BR, BC.Y - BR); B += FVector2D(BC.X + BR, BC.Y + BR); }
	}
	const bool bCarto = HasCarto();
	const UFPGHudWidget* H = Hud.Get();
	if (H && !bCarto)   // 지도 바탕이 있으면 맵 범위에 고정, 밖의 표식은 가장자리에
	{
		const FVector S = H->GetMinimapSelf();
		B += FVector2D(S.X, S.Y);
		for (const FFPGMinimapMark& Mk : H->GetMinimapMarks()) { B += FVector2D(Mk.World.X, Mk.World.Y); }
	}
	if (!B.bIsValid) { B = FBox2D(FVector2D(-200000.0), FVector2D(200000.0)); }
	if (!bCarto) { B = B.ExpandBy(FMath::Max(B.GetExtent().GetMax() * 0.04, 40000.0)); }   // 가장자리 여유 · 최소 4 km 폭
	WorldMin = B.Min;
	WorldMax = B.Max;
	ViewCenter = B.GetCenter();
	const FVector2D Ext = B.GetSize();
	const double Kx = MapSize.Y / Ext.X, Ky = MapSize.X / Ext.Y;   // X = 북(세로)
	FitPxPerCm = bCarto ? FMath::Max(Kx, Ky) : FMath::Min(Kx, Ky);
	PxPerCm = FitPxPerCm;
	bFitted = true;
}

void UFPGFullMapWidget::ClampView()
{
	PxPerCm = FMath::Clamp(PxPerCm, FitPxPerCm * 0.8, FitPxPerCm * 12.0);
	FVector2D Half = FVector2D::ZeroVector;
	if (HasCarto())
	{
		// 맵 밖의 빈 종이가 보이지 않게
		PxPerCm = FMath::Max(PxPerCm, FitPxPerCm);
		Half = FVector2D(MapSize.Y, MapSize.X) * 0.5 / PxPerCm;
		Half = Half.ComponentMin((WorldMax - WorldMin) * 0.5);
	}
	ViewCenter.X = FMath::Clamp(ViewCenter.X, WorldMin.X + Half.X, WorldMax.X - Half.X);
	ViewCenter.Y = FMath::Clamp(ViewCenter.Y, WorldMin.Y + Half.Y, WorldMax.Y - Half.Y);
}

// ─────────────────────────────────────────────────────────────
// 틱 · 입력
// ─────────────────────────────────────────────────────────────

void UFPGFullMapWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	Time += InDeltaTime;
	if (!Blockout.IsValid())
	{
		for (TFPGActorIterator<AFPGMapBlockout> It(GetWorld()); It; ++It) { Blockout = *It; break; }
	}
	const FVector2f Now = FVector2f(MyGeometry.GetLocalSize());
	PixelScale = FMath::Max(0.25f, float(MyGeometry.GetAccumulatedLayoutTransform().GetScale()));
	if (!Now.Equals(Size, 0.5f) || !bFitted) { Layout(Now); FitView(); }
	TickCarto();

	// RMB 길게 → 휠
	if (bRmbDown && !bWheelOpen && Time - RmbDownAt > 0.25f) { bWheelOpen = true; bWheelFromKey = false; }

	// 전투 중 피격 → 자동으로 닫힘 (docs/03 C-4)
	const AFPGAircraftPawn* Me = Cast<AFPGAircraftPawn>(GetOwningPlayerPawn());
	const UFPGHealthComponent* H = Me ? Me->GetHealth() : nullptr;
	if (H)
	{
		const float Hp = H->GetCurrentHP();
		UWorld* World = GetWorld();
		const bool bCombat = World && (AFPGMatchDirector::Get(World) || AFPGTeamMatchDirector::Get(World) || AFPGScenarioDirector::Get(World));
		if (bCombat && LastHp >= 0.f && Hp < LastHp - 0.5f && !H->IsDead() && OnRequestClose)
		{
			LastHp = Hp;
			OnRequestClose();
			return;
		}
		LastHp = Hp;
	}
}

FReply UFPGFullMapWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& Ev)
{
	Mouse = FVector2f(InGeometry.AbsoluteToLocal(Ev.GetScreenSpacePosition()));
	if (Ev.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		// 왼쪽 = 끌어서 이동. 사격 입력은 지도가 먹습니다 (docs/03 §3.3 MAP_OPEN 중 LMB 차단).
		bDragging = InMap(Mouse);
		bLmbDown = bDragging;
		DragStartMouse = Mouse;
		DragStartCenter = ViewCenter;
		return FReply::Handled().CaptureMouse(TakeWidget());
	}
	if (Ev.GetEffectingButton() == EKeys::RightMouseButton && InMap(Mouse))
	{
		bRmbDown = true;
		RmbDownAt = Time;
		WheelCenter = Mouse;
		return FReply::Handled().CaptureMouse(TakeWidget());
	}
	return FReply::Handled();
}

FReply UFPGFullMapWidget::NativeOnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& Ev)
{
	Mouse = FVector2f(InGeometry.AbsoluteToLocal(Ev.GetScreenSpacePosition()));
	if (Ev.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		bDragging = false;
		// 끌지 않고 뗐으면 = 클릭 → 추적 비행 목표 (D-72). 손떨림으로 조금 움직인 보기는 되돌립니다.
		if (bLmbDown && (Mouse - DragStartMouse).Size() < 6.f && !bWheelOpen)
		{
			ViewCenter = DragStartCenter;
			GuideAt(DragStartMouse);
		}
		bLmbDown = false;
		return FReply::Handled().ReleaseMouseCapture();
	}
	if (Ev.GetEffectingButton() == EKeys::RightMouseButton && bRmbDown)
	{
		bRmbDown = false;
		if (bWheelOpen && !bWheelFromKey)
		{
			bWheelOpen = false;
			EFPGSignal Kind;
			if (FPGSignalPaint::Pick(Mouse - WheelCenter, Kind)) { SendAt(Kind, WheelCenter); }
		}
		else
		{
			SendAt(EFPGSignal::Ping, WheelCenter);   // 짧은 우클릭 = 기본 핑 (docs/05 §5.4)
		}
		return FReply::Handled().ReleaseMouseCapture();
	}
	return FReply::Handled();
}

FReply UFPGFullMapWidget::NativeOnMouseMove(const FGeometry& InGeometry, const FPointerEvent& Ev)
{
	Mouse = FVector2f(InGeometry.AbsoluteToLocal(Ev.GetScreenSpacePosition()));
	if (bDragging)
	{
		const FVector2f D = Mouse - DragStartMouse;
		ViewCenter = DragStartCenter + FVector2D(D.Y / PxPerCm, -D.X / PxPerCm);
		ClampView();
	}
	// 우클릭한 채로 끌면 바로 휠
	if (bRmbDown && !bWheelOpen && (Mouse - WheelCenter).Size() > FPGSignalPaint::WheelDeadZone * 0.6f)
	{
		bWheelOpen = true;
		bWheelFromKey = false;
	}
	return FReply::Handled();
}

FReply UFPGFullMapWidget::NativeOnMouseWheel(const FGeometry& InGeometry, const FPointerEvent& Ev)
{
	Mouse = FVector2f(InGeometry.AbsoluteToLocal(Ev.GetScreenSpacePosition()));
	// 커서 아래 지점을 고정한 채 확대/축소
	const FVector Before = ToWorld(InMap(Mouse) ? Mouse : MapCenterPx());
	PxPerCm *= FMath::Pow(1.25, double(Ev.GetWheelDelta()));
	ClampView();
	if (InMap(Mouse))
	{
		const FVector After = ToWorld(Mouse);
		ViewCenter += FVector2D(Before.X - After.X, Before.Y - After.Y);
		ClampView();
	}
	return FReply::Handled();
}

void UFPGFullMapWidget::DebugSetView(double Zoom, const FVector2D& CenterCm)
{
	PxPerCm = FitPxPerCm * Zoom;
	ViewCenter = CenterCm;
	ClampView();
}

void UFPGFullMapWidget::BeginKeyWheel()
{
	if (bWheelOpen) { return; }
	bWheelOpen = true;
	bWheelFromKey = true;
	WheelCenter = InMap(Mouse) ? Mouse : MapCenterPx();
}

void UFPGFullMapWidget::EndKeyWheel()
{
	if (!bWheelOpen || !bWheelFromKey) { return; }
	bWheelOpen = false;
	EFPGSignal Kind;
	if (FPGSignalPaint::Pick(Mouse - WheelCenter, Kind)) { SendAt(Kind, WheelCenter); }
	else if ((Mouse - WheelCenter).Size() < 4.f) { SendAt(EFPGSignal::Ping, WheelCenter); }   // G 를 톡 — 기본 핑
}

void UFPGFullMapWidget::QuickSignal(EFPGSignal Kind)
{
	SendAt(Kind, InMap(Mouse) ? Mouse : MapCenterPx());
}

const FFPGMinimapMark* UFPGFullMapWidget::PickMarkAt(const FVector2f& P) const
{
	const UFPGHudWidget* H = Hud.Get();
	if (!H) { return nullptr; }
	const FFPGMinimapMark* Best = nullptr;
	float BestD = 22.f;
	for (const FFPGMinimapMark& Mk : H->GetMinimapMarks())
	{
		if (Mk.Kind != FFPGMinimapMark::EKind::Ally && Mk.Kind != FFPGMinimapMark::EKind::Enemy) { continue; }
		if (Mk.Role.bDead || !Mk.Actor.IsValid()) { continue; }
		const float D = (ToMap(Mk.World) - P).Size();
		if (D < BestD) { BestD = D; Best = &Mk; }
	}
	return Best;
}

AActor* UFPGFullMapWidget::PickActorAt(const FVector2f& P) const
{
	const FFPGMinimapMark* Mk = PickMarkAt(P);
	return Mk ? Mk->Actor.Get() : nullptr;
}

FVector UFPGFullMapWidget::SnapPoint(const FVector2f& P, FString* OutLabel) const
{
	FVector W = ToWorld(P);
	// 고도 (docs/05 §5.4) — 가까운 POI 가 있으면 그 고도로 스냅, 없으면 내 현재 고도
	const APawn* Me = GetOwningPlayerPawn();
	W.Z = Me ? Me->GetActorLocation().Z : 0.0;
	if (OutLabel) { *OutLabel = HasCarto() ? FString::Printf(TEXT("%s 구역"), *SectorName(W)) : FString(TEXT("지정 지점")); }
	if (const AFPGMapBlockout* Map = Blockout.Get())
	{
		TArray<AFPGMapBlockout::FPoiInfo> Pois;
		Map->GetPois(Pois);
		double BestD = 24.0 / PxPerCm;   // 지도에서 24px 안
		for (const AFPGMapBlockout::FPoiInfo& Pt : Pois)
		{
			const double D = FVector::Dist2D(Pt.Center, W);
			if (D < BestD)
			{
				BestD = D;
				W = Pt.Center;
				if (OutLabel) { *OutLabel = PoiName(Pt); }
			}
		}
	}
	return W;
}

void UFPGFullMapWidget::SendAt(EFPGSignal Kind, const FVector2f& P)
{
	if (!OnRequestSignal || !InMap(P)) { return; }
	AActor* Target = PickActorAt(P);
	OnRequestSignal(Kind, SnapPoint(P), Target);
}

void UFPGFullMapWidget::GuideAt(const FVector2f& P)
{
	if (!InMap(P)) { return; }
	AFPGAircraftPawn* Me = Cast<AFPGAircraftPawn>(GetOwningPlayerPawn());
	UFPGFlightGuideComponent* Guide = Me ? Me->GetFlightGuide() : nullptr;
	if (!Guide || !Me->GetHealth() || Me->GetHealth()->IsDead()) { return; }
	if (const AFPGTeamMatchDirector* D = AFPGTeamMatchDirector::Get(GetWorld())) { if (D->IsSpectator()) { return; } }

	// 내 기체 표식 = 해제
	if ((ToMap(Me->GetActorLocation()) - P).Size() < 18.f)
	{
		Guide->Cancel(Guide->IsActive() ? FString(TEXT("추적 비행 해제")) : FString());
		return;
	}
	if (const FFPGMinimapMark* Mk = PickMarkAt(P))
	{
		AActor* Target = Mk->Actor.Get();
		if (Target && Target != Me)
		{
			const bool bEnemy = Mk->Kind == FFPGMinimapMark::EKind::Enemy;
			Guide->GuideFollow(Target, Mk->Label, bEnemy);
			return;
		}
	}
	FString Label;
	const FVector W = SnapPoint(P, &Label);
	Guide->GuideToPoint(W, Label);
}

// ─────────────────────────────────────────────────────────────
// 지도 바탕 그림 (D-69)
// ─────────────────────────────────────────────────────────────

FBox2D UFPGFullMapWidget::ViewRectM() const
{
	const FVector2D C = ViewCenter / M;
	const FVector2D Half(MapSize.Y * 0.5 / PxPerCm / M, MapSize.X * 0.5 / PxPerCm / M);
	return FBox2D(C - Half, C + Half);
}

void UFPGFullMapWidget::StartCartoJob(const FBox2D& RectM, double Mpp, bool bOverview)
{
	TSharedPtr<FCartoJob> Job = MakeShared<FCartoJob>();
	Job->Scene = Blockout->GetCartoScene();
	Job->W = FMath::Clamp(FMath::CeilToInt32(RectM.GetSize().Y / Mpp), 16, 4096);
	Job->H = FMath::Clamp(FMath::CeilToInt32(RectM.GetSize().X / Mpp), 16, 4096);
	Job->RectM = RectM;
	Job->bOverview = bOverview;
	CartoJob = Job;
	Async(EAsyncExecution::ThreadPool, [Job]()
	{
		FPGMapCarto::Render(*Job->Scene, Job->RectM, Job->W, Job->H, Job->Pixels);
		Job->bDone = true;
	});
}

void UFPGFullMapWidget::TickCarto()
{
	if (!HasCarto()) { return; }
	AFPGMapBlockout* Map = Blockout.Get();
	if (Labels.Num() == 0) { Map->GetMapLabels(Labels); }

	auto Bind = [](FCartoTile& T, UTexture2D* Tex, const FBox2D& RectM)
	{
		T.Brush = FSlateBrush();
		T.Brush.DrawAs = ESlateBrushDrawType::Image;
		T.Brush.SetResourceObject(Tex);
		T.Brush.ImageSize = FVector2f(float(Tex->GetSizeX()), float(Tex->GetSizeY()));
		T.RectM = RectM;
		T.Mpp = RectM.GetSize().Y / FMath::Max(1, Tex->GetSizeX());
	};
	auto Upload = [](UTexture2D* Reuse, const FCartoJob& Job) -> UTexture2D*
	{
		UTexture2D* Tex = Reuse;
		if (!Tex || Tex->GetSizeX() != Job.W || Tex->GetSizeY() != Job.H)
		{
			Tex = UTexture2D::CreateTransient(Job.W, Job.H, PF_B8G8R8A8);
			if (!Tex) { return nullptr; }
			Tex->SRGB = true;
			Tex->Filter = TF_Bilinear;
			Tex->AddressX = Tex->AddressY = TA_Clamp;
			Tex->NeverStream = true;
		}
		FTexture2DMipMap& Mip = Tex->GetPlatformData()->Mips[0];
		const int64 Bytes = int64(Job.W) * Job.H * sizeof(FColor);
		Mip.BulkData.Lock(LOCK_READ_WRITE);
		FMemory::Memcpy(Mip.BulkData.Realloc(Bytes), Job.Pixels.GetData(), Bytes);
		Mip.BulkData.Unlock();
		Tex->UpdateResource();
		return Tex;
	};

	if (!Overview.RectM.bIsValid && Map->CartoOverview) { Bind(Overview, Map->CartoOverview, Map->CartoOverviewM); }

	if (CartoJob && CartoJob->bDone)
	{
		if (CartoJob->bOverview)
		{
			if (UTexture2D* Tex = Upload(nullptr, *CartoJob)) { Map->CartoOverview = Tex; Map->CartoOverviewM = CartoJob->RectM; Bind(Overview, Tex, CartoJob->RectM); }
		}
		else
		{
			const int32 Back = DetailFront == 0 ? 1 : 0;
			if (UTexture2D* Tex = Upload(DetailTex[Back], *CartoJob)) { DetailTex[Back] = Tex; Bind(Detail[Back], Tex, CartoJob->RectM); DetailFront = Back; }
		}
		CartoJob.Reset();
	}
	if (CartoJob) { return; }

	const FBox2D View = ViewRectM();
	const double Mpp = 1.0 / (PxPerCm * M * PixelScale);   // 화면 픽셀 하나 = m
	if (!Overview.RectM.bIsValid)
	{
		StartCartoJob(FBox2D(WorldMin / M, WorldMax / M), 1.0 / (FitPxPerCm * M * PixelScale), true);
		return;
	}
	auto Sharp = [&](const FCartoTile& T)
	{
		return T.RectM.bIsValid && T.Mpp < Mpp * 1.03 && T.Mpp > Mpp * 0.8
			&& T.RectM.ExpandBy(Mpp * 2.0).IsInside(View.Min) && T.RectM.ExpandBy(Mpp * 2.0).IsInside(View.Max);
	};
	if (Sharp(Overview) || (DetailFront >= 0 && Sharp(Detail[DetailFront]))) { return; }
	StartCartoJob(View.ExpandBy(View.GetSize() * 0.12), Mpp, false);   // 조금 넓게 — 살짝 끌 때는 다시 그리지 않게
}

void UFPGFullMapWidget::PaintCarto(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const
{
	Box(Out, Layer, Geo, MapPos, MapSize, Hex(TEXT("171B17")));
	auto Draw = [&](const FCartoTile& T, int32 L)
	{
		if (!T.RectM.bIsValid || !T.Brush.GetResourceObject()) { return; }
		const FVector2f TL = ToMap(FVector(T.RectM.Max.X * M, T.RectM.Min.Y * M, 0.0)), BR = ToMap(FVector(T.RectM.Min.X * M, T.RectM.Max.Y * M, 0.0));
		FSlateDrawElement::MakeBox(Out, L, PaintAt(Geo, TL, BR - TL), &T.Brush, ESlateDrawEffect::None, FLinearColor::White);
	};
	Draw(Overview, Layer + 1);
	// 전체로 되돌아왔으면 전체 그림이 더 또렷합니다
	if (DetailFront >= 0 && Detail[DetailFront].Mpp < Overview.Mpp * 0.97) { Draw(Detail[DetailFront], Layer + 2); }
}

bool UFPGFullMapWidget::Claim(const FVector2f& Center, const FVector2f& Extent, bool bForce) const
{
	const FBox2f Bx(Center - Extent, Center + Extent);
	// 지도 밖으로 잘리는 이름은 쓰지 않습니다
	if (!bForce && (!InMap(Center - Extent) || !InMap(Center + Extent))) { return false; }
	if (!bForce) { for (const FBox2f& T : Taken) { if (T.Intersect(Bx)) { return false; } } }
	Taken.Add(Bx);
	return true;
}

void UFPGFullMapWidget::PaintLabels(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const
{
	const double Zoom = PxPerCm / FMath::Max(FitPxPerCm, 1e-12);
	static const double MinZoom[] = { 0.0, 0.0, 1.5, 2.6 };
	// 중요한 것부터 자리를 잡습니다
	static const FName Order[] = { TEXT("Sight"), TEXT("Water"), TEXT("Peak"), TEXT("District"), TEXT("Town"), TEXT("Park"), TEXT("Road"), TEXT("Bridge") };
	for (const FName& Type : Order)
	{
		for (int32 Rank = 0; Rank <= 3; ++Rank)
		{
			if (Zoom < MinZoom[Rank]) { break; }
			for (const AFPGMapBlockout::FMapLabel& L : Labels)
			{
				if (L.Type != Type || L.Rank != Rank) { continue; }
				FVector2f C = ToMap(L.World);
				// 산 이름·남산타워 — 입체 지도에서 솟아오른 봉우리 자리에 (D-70)
				if (Type == TEXT("Peak") || Type == TEXT("Sight")) { C.Y -= float(FPGMapCarto::GroundLiftM(*Blockout->GetCartoScene(), FVector2D(L.World) / M) * M * PxPerCm); }
				if (!InMap(C)) { continue; }
				FSlateFontInfo F = Halo(Font(20.f));
				FLinearColor Col = Hex(TEXT("D8D4C6"));
				if (Type == TEXT("District"))     { F = Halo(Font(25.f, "Bold"), 2.f); F.LetterSpacing = 120; Col = Hex(TEXT("F6F3E8")); }
				else if (Type == TEXT("Town"))    { F = Halo(Font(20.f, Rank <= 1 ? "Bold" : "Regular")); }
				else if (Type == TEXT("Water"))   { F = Halo(Font(26.f, "Bold"), 1.f); F.LetterSpacing = 300; Col = Hex(TEXT("8FC3CF")); }
				else if (Type == TEXT("Peak"))    { Col = Hex(TEXT("EADFB8")); F = Halo(Font(20.f, "Bold")); }
				else if (Type == TEXT("Park"))    { Col = Hex(TEXT("B7CB95")); }
				else if (Type == TEXT("Sight"))   { Col = Hex(TEXT("FFEBA6")); F = Halo(Font(20.f, "Bold")); }
				else if (Type == TEXT("Road") || Type == TEXT("Bridge")) { Col = Hex(TEXT("CFC7AE")); }

				const FVector2f Sz = MeasureText(L.Text, F);
				const float Rad = FMath::DegreesToRadians(L.AngleDeg);
				const FVector2f Ext(FMath::Abs(FMath::Cos(Rad)) * Sz.X * 0.5f + FMath::Abs(FMath::Sin(Rad)) * Sz.Y * 0.5f + 5.f,
					FMath::Abs(FMath::Sin(Rad)) * Sz.X * 0.5f + FMath::Abs(FMath::Cos(Rad)) * Sz.Y * 0.5f + 2.f);

				if (Type == TEXT("Sight") || Type == TEXT("Peak"))
				{
					// 아이콘 + 이름 (아래 → 위 순으로 빈 쪽)
					if (!Claim(C, FVector2f(8.f, 8.f))) { continue; }
					if (Type == TEXT("Peak")) { Fill(Out, Layer, Geo, { C + FVector2f(0, -8), C + FVector2f(8, 6), C + FVector2f(-8, 6) }, Col); }
					else
					{
						// 거점 — 옅은 노란 원 안에 마름모
						const FLinearColor Y = Strategic();
						FPGSignalPaint::Disc(Out, Layer, Geo, C, 20.f, FLinearColor(Y.R, Y.G, Y.B, 0.2f));
						Circle(Out, Layer, Geo, C, 20.f, FLinearColor(Y.R, Y.G, Y.B, 0.55f), 1.5f, 32);
						Fill(Out, Layer + 1, Geo, { C + FVector2f(0, -8), C + FVector2f(8, 0), C + FVector2f(0, 8), C + FVector2f(-8, 0) }, Hex(TEXT("12150F")));
						Fill(Out, Layer + 2, Geo, { C + FVector2f(0, -5), C + FVector2f(5, 0), C + FVector2f(0, 5), C + FVector2f(-5, 0) }, Y);
					}
					for (const float Dy : { 30.f, -30.f })
					{
						if (Claim(C + FVector2f(0.f, Dy), Ext)) { Text(Out, Layer + 2, Geo, L.Text, C + FVector2f(0.f, Dy), F, Col, 0.5f, 0.5f); break; }
					}
					continue;
				}
				if (!Claim(C, Ext)) { continue; }
				if (L.AngleDeg != 0.f) { TextRotated(Out, Layer + 2, Geo, L.Text, C, F, Col, L.AngleDeg); }
				else { Text(Out, Layer + 2, Geo, L.Text, C, F, Col, 0.5f, 0.5f); }
			}
		}
	}
}

void UFPGFullMapWidget::PaintPois(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const
{
	const APawn* Me = GetOwningPlayerPawn();
	const double MyZ = Me ? Me->GetActorLocation().Z : 0.0;
	TArray<AFPGMapBlockout::FPoiInfo> Pois;
	Blockout->GetPois(Pois);
	for (const AFPGMapBlockout::FPoiInfo& Pt : Pois)
	{
		const FVector2f C = ToMap(Pt.Center);
		if (!InMap(C)) { continue; }
		const FLinearColor Col = Pt.Type == TEXT("WeaponShop") ? Hex(TEXT("D9483B")) : (Pt.Type == TEXT("AircraftStore") ? Hex(TEXT("2F6FD6")) : Hex(TEXT("1E9E62")));
		const FLinearColor Y = Strategic();
		FPGSignalPaint::Disc(Out, Layer, Geo, C, 34.f, FLinearColor(Y.R, Y.G, Y.B, 0.24f));
		Circle(Out, Layer, Geo, C, 34.f, FLinearColor(Y.R, Y.G, Y.B, 0.8f), 2.f, 40);
		FPGSignalPaint::Disc(Out, Layer, Geo, C, 15.f, FLinearColor::White);
		FPGSignalPaint::Disc(Out, Layer + 1, Geo, C, 13.f, Col);
		auto P = [&](float X, float Y) { return C + FVector2f(X, Y); };
		if (Pt.Type == TEXT("WeaponShop"))         // 조준점
		{
			Circle(Out, Layer + 2, Geo, C, 5.f, FLinearColor::White, 2.f, 16);
			Line(Out, Layer + 2, Geo, P(-8, 0), P(8, 0), FLinearColor::White, 1.5f);
			Line(Out, Layer + 2, Geo, P(0, -8), P(0, 8), FLinearColor::White, 1.5f);
		}
		else if (Pt.Type == TEXT("AircraftStore")) // 비행기
		{
			Fill(Out, Layer + 2, Geo, { P(0, -8), P(2, -1), P(8, 3), P(2, 3), P(2, 6), P(-2, 6), P(-2, 3), P(-8, 3), P(-2, -1) }, FLinearColor::White);
		}
		else                                       // 수리 십자
		{
			Box(Out, Layer + 2, Geo, P(-2, -7), FVector2f(4, 14), FLinearColor::White);
			Box(Out, Layer + 2, Geo, P(-7, -2), FVector2f(14, 4), FLinearColor::White);
		}
		Claim(C, FVector2f(16.f, 16.f), true);
		// 이름 + 고도 (내 고도와 차이) — 오른쪽이 좁으면 왼쪽에
		const double Rel = (Pt.Center.Z - MyZ) / M;
		const FString Name = PoiName(Pt);
		const FString Alt = FString::Printf(TEXT("%s m %s%s"), *FString::FormatAsNumber(FMath::RoundToInt(Pt.Center.Z / M)), Rel >= 0.0 ? TEXT("▲") : TEXT("▼"), *FString::FormatAsNumber(FMath::RoundToInt(FMath::Abs(Rel))));
		const FSlateFontInfo Nf = Halo(Font(20.f, "Bold")), Af = Halo(Numeric(16.f));
		const float W = FMath::Max(MeasureText(Name, Nf).X, MeasureText(Alt, Af).X);
		const bool bLeft = C.X + 42.f + W > MapPos.X + MapSize.X - 8.f;
		const float X = bLeft ? C.X - 40.f : C.X + 40.f;
		Text(Out, Layer + 2, Geo, Name, FVector2f(X, C.Y + 1.f), Nf, Ink(), bLeft ? 1.f : 0.f, 1.f);
		Text(Out, Layer + 2, Geo, Alt, FVector2f(X, C.Y), Af, Hex(TEXT("D8D4C6")), bLeft ? 1.f : 0.f, 0.f);
		Claim(FVector2f(bLeft ? X - W * 0.5f : X + W * 0.5f, C.Y), FVector2f(W * 0.5f + 4.f, 24.f), true);
	}
}

void UFPGFullMapWidget::PaintBase(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer, const FVector2f& C, const FFPGMinimapMark& Mk, bool bEdge) const
{
	const bool bTarget = Mk.Kind == FFPGMinimapMark::EKind::TargetBase;
	const AFPGTeamMatchDirector* D = AFPGTeamMatchDirector::Get(GetWorld());
	FString Name = Mk.Label;
	if (D && !D->IsSpectator()) { Name = bTarget ? TEXT("적군 본부") : TEXT("아군 본부"); }
	else if (!D && !bTarget) { Name = TEXT("아군 본부"); }
	const FLinearColor Col = Solid(Mk.Color), InkC = InkOn(Col);
	const bool bRoles = Hud.IsValid() && Hud->GetMinimapSelfRole().Role != EFPGMarkRole::None;

	const FVector2f To = ToMap(Mk.World);
	if (bEdge)
	{
		// 지도 밖 — 핀 대신 가장자리 칩: 방향 화살표 + 이름 + 거리 (거기 있는 것처럼 보이지 않게)
		const FVector2f Dir = (To - C).GetSafeNormal();
		const float Ang = FMath::RadiansToDegrees(FMath::Atan2(Dir.X, -Dir.Y));
		FPGSignalPaint::Disc(Out, Layer + 2, Geo, C, 20.f, FLinearColor::White);
		FPGSignalPaint::Disc(Out, Layer + 3, Geo, C, 17.f, Col);
		auto E = [&](float X, float Y) { return C + Rotate(FVector2f(X, Y), Ang); };
		Fill(Out, Layer + 4, Geo, { E(0, 4), E(-9, 8), E(0, -12), E(9, 8) }, InkC);
		const double Cm = Hud.IsValid() ? FVector::Dist2D(Hud->GetMinimapSelf(), Mk.World) : 0.0;
		const FVector2f Sz = Pill(Out, Layer + 3, Geo, FString::Printf(TEXT("%s  %s"), *Name, *Meters(Cm)), C + FVector2f(0.f, 36.f), Font(20.f, "Bold"), Col, InkC);
		Claim(C + FVector2f(0.f, 14.f), FVector2f(Sz.X * 0.5f, 38.f), true);
		return;
	}

	// 바닥 파동 — 지도에서 먼저 눈에 띄게
	const float T = FMath::Frac(Time * 0.5f);
	FPGSignalPaint::Disc(Out, Layer, Geo, C, 30.f, FLinearColor(Col.R, Col.G, Col.B, 0.16f));
	Circle(Out, Layer, Geo, C, 16.f + 30.f * T, FLinearColor(Col.R, Col.G, Col.B, 0.8f * (1.f - T)), 2.5f, 40);

	// 핀 — 뾰족한 끝이 본부 위치
	const FVector2f H = C + FVector2f(0.f, -36.f);
	auto P = [&](float X, float Y) { return H + FVector2f(X, Y); };
	Fill(Out, Layer + 1, Geo, { C + FVector2f(0, 3), P(-19, 11), P(19, 11) }, FLinearColor::White);
	FPGSignalPaint::Disc(Out, Layer + 1, Geo, H, 25.f, FLinearColor::White);
	Fill(Out, Layer + 2, Geo, { C, P(-15, 12), P(15, 12) }, Col);
	FPGSignalPaint::Disc(Out, Layer + 2, Geo, H, 22.f, Col);
	if (bRoles)    // 성채 (역할 마크 시안, D-70) — 목표 본부는 도는 점선 고리까지
	{
		FPGRoleMarks::Castle(Out, Layer + 3, Geo, H + FVector2f(0.f, 1.f), 1.2f, InkC, Col);
		if (bTarget) { FPGRoleMarks::DashRing(Out, Layer + 1, Geo, H, 30.f, Col, 3.f, Time * 0.8f); }
	}
	else if (bTarget)   // 과녁
	{
		Circle(Out, Layer + 3, Geo, H, 12.f, FLinearColor::White, 2.5f, 28);
		Circle(Out, Layer + 3, Geo, H, 6.f, FLinearColor::White, 2.5f, 20);
		FPGSignalPaint::Disc(Out, Layer + 3, Geo, H, 2.f, FLinearColor::White);
	}
	else           // 깃발
	{
		Line(Out, Layer + 3, Geo, P(-7, -13), P(-7, 13), FLinearColor::White, 3.f);
		Fill(Out, Layer + 3, Geo, { P(-6, -13), P(11, -7), P(-6, 0) }, FLinearColor::White);
	}
	Claim(C + FVector2f(0.f, -30.f), FVector2f(28.f, 34.f), true);

	const FVector2f NameC = C + FVector2f(0.f, 22.f);
	const FVector2f Sz = Pill(Out, Layer + 3, Geo, Name, NameC, Font(22.f, "Bold"), Col, InkC);
	Claim(NameC, Sz * 0.5f + FVector2f(2.f, 2.f), true);
	// 어느 건물인지 — 1 km 안의 명소 이름
	const AFPGMapBlockout::FMapLabel* Near = nullptr;
	double Best = 100000.0;
	for (const AFPGMapBlockout::FMapLabel& L : Labels)
	{
		const double Dd = FVector::Dist2D(L.World, Mk.World);
		if (L.Type == TEXT("Sight") && Dd < Best) { Best = Dd; Near = &L; }
	}
	if (Near)
	{
		const FSlateFontInfo F = Halo(Font(20.f, "Bold"));
		const FVector2f Ext = MeasureText(Near->Text, F) * 0.5f;
		FVector2f Nc = NameC + FVector2f(0.f, Sz.Y * 0.5f + 14.f);
		// 왼쪽 아래 축척 판에 가리지 않게
		if (Nc.Y + Ext.Y > MapPos.Y + MapSize.Y - 50.f) { Nc.X = FMath::Max(Nc.X, MapPos.X + 256.f + Ext.X); }
		Text(Out, Layer + 3, Geo, Near->Text, Nc, F, Pale(Col, 0.45f), 0.5f, 0.5f);
		Claim(Nc, Ext, true);
	}
}

// ─────────────────────────────────────────────────────────────
// 그리기
// ─────────────────────────────────────────────────────────────

int32 UFPGFullMapWidget::NativePaint(const FPaintArgs& Args, const FGeometry& Geo,
	const FSlateRect& MyCullingRect, FSlateWindowElementList& Out,
	int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	int32 Layer = Super::NativePaint(Args, Geo, MyCullingRect, Out, LayerId, InWidgetStyle, bParentEnabled);
	if (!bFitted) { return Layer; }

	const bool bCarto = HasCarto();
	if (!bCarto) { PaintBackground(Geo, Out, ++Layer); }
	Layer += 2;

	// 지도 안쪽만 그리도록 자름
	const FVector2f AbsTL = FVector2f(Geo.LocalToAbsolute(FVector2D(MapPos)));
	const FVector2f AbsBR = FVector2f(Geo.LocalToAbsolute(FVector2D(MapPos + MapSize)));
	Out.PushClip(FSlateClippingZone(FSlateRect(AbsTL.X, AbsTL.Y, AbsBR.X, AbsBR.Y)));
	Taken.Reset();
	Taken.Add(FBox2f(FVector2f(MapPos.X + MapSize.X - 66.f, MapPos.Y), FVector2f(MapPos.X + MapSize.X, MapPos.Y + 90.f)));   // 나침반
	if (bCarto)
	{
		Taken.Add(FBox2f(MapPos, MapPos + FVector2f(MapSize.X, RulerW)));   // 격자 이름 띠
		Taken.Add(FBox2f(MapPos, MapPos + FVector2f(RulerW, MapSize.Y)));
	}
	Taken.Add(FBox2f(FVector2f(MapPos.X, MapPos.Y + MapSize.Y - 50.f), FVector2f(MapPos.X + 250.f, MapPos.Y + MapSize.Y)));   // 축척
	if (bCarto) { PaintCarto(Geo, Out, Layer); Layer += 3; }
	PaintTerrain(Geo, Out, Layer);   Layer += 3;
	PaintRadar(Geo, Out, Layer);     Layer += 2;
	const int32 LabelLayer = Layer;  // 지명은 표식 아래에 그리지만, 자리는 표식이 먼저 잡습니다
	Layer += 4;
	if (bCarto) { PaintPois(Geo, Out, Layer); Layer += 3; }
	PaintMarks(Geo, Out, Layer);     Layer += 10;
	PaintGuide(Geo, Out, Layer);     Layer += 4;   // 추적 비행 목표 (D-72) — 표식 위에
	if (bCarto) { PaintLabels(Geo, Out, LabelLayer); PaintGridRuler(Geo, Out, LabelLayer + 3); }
	Out.PopClip();
	if (bCarto)
	{
		const FVector2f A = MapPos, B = MapPos + MapSize;
		Poly(Out, Layer, Geo, { A, FVector2f(B.X, A.Y), B, FVector2f(A.X, B.Y), A }, Hex(TEXT("061222"), 0.9f), 4.f);
	}

	PaintPanels(Geo, Out, Layer);
	return Layer + 10;
}

void UFPGFullMapWidget::PaintBackground(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const
{
	const AFPGMapBlockout* Map = Blockout.Get();
	const bool bSpace = Map && Map->IsSpaceMap();
	const FLinearColor DeepC = bSpace ? Hex(TEXT("05030F"), 0.82f) : Hex(TEXT("061222"), 0.80f);
	const FLinearColor Thin = bSpace ? Hex(TEXT("05030F"), 0.28f) : Hex(TEXT("061222"), 0.26f);

	// docs/03 C-4 — 화면 중앙 30% 는 옅게 (전방 시야 유지). 지도 사각형에서 그 구멍만 빼고 진하게 칠합니다.
	const FVector2f HoleSize = Size * 0.3f;
	const FVector2f HoleTL = (Size - HoleSize) * 0.5f;
	const float L = MapPos.X, T = MapPos.Y, R = MapPos.X + MapSize.X, B = MapPos.Y + MapSize.Y;
	const float HL = FMath::Clamp(HoleTL.X, L, R), HR = FMath::Clamp(HoleTL.X + HoleSize.X, L, R);
	const float HT = FMath::Clamp(HoleTL.Y, T, B), HB = FMath::Clamp(HoleTL.Y + HoleSize.Y, T, B);
	Box(Out, Layer, Geo, FVector2f(L, T), FVector2f(MapSize.X, HT - T), DeepC);
	Box(Out, Layer, Geo, FVector2f(L, HB), FVector2f(MapSize.X, B - HB), DeepC);
	Box(Out, Layer, Geo, FVector2f(L, HT), FVector2f(HL - L, HB - HT), DeepC);
	Box(Out, Layer, Geo, FVector2f(HR, HT), FVector2f(R - HR, HB - HT), DeepC);
	Box(Out, Layer, Geo, FVector2f(HL, HT), FVector2f(HR - HL, HB - HT), Thin);
	Poly(Out, Layer + 1, Geo, { FVector2f(L, T), FVector2f(R, T), FVector2f(R, B), FVector2f(L, B), FVector2f(L, T) }, Hex(TEXT("FFFFFF"), 0.3f), 2.f);
}

FString UFPGFullMapWidget::SectorName(const FVector& W) const
{
	const int32 Col = FMath::Max(0, FMath::FloorToInt32((W.Y - WorldMin.Y) / SectorCm)), Row = FMath::Max(0, FMath::FloorToInt32((WorldMax.X - W.X) / SectorCm));
	return FString::Printf(TEXT("%c%d"), TEXT('A') + Col % 26, Row + 1);
}

void UFPGFullMapWidget::PaintGridRuler(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const
{
	const FLinearColor Band = Hex(TEXT("0B0F0C"), 0.72f);
	Box(Out, Layer, Geo, MapPos, FVector2f(MapSize.X, RulerW), Band);
	Box(Out, Layer, Geo, MapPos + FVector2f(0.f, RulerW), FVector2f(RulerW, MapSize.Y - RulerW), Band);
	const FVector TL = ToWorld(MapPos), BR = ToWorld(MapPos + MapSize);
	// 칸에서 지금 보이는 부분의 가운데에 — 확대해도 이름이 남게
	auto Mid = [](float A, float B, float Lo, float Hi, float& Out) { A = FMath::Max(A, Lo); B = FMath::Min(B, Hi); Out = (A + B) * 0.5f; return B - A > 22.f; };
	float At = 0.f;
	for (int32 i = FMath::Max(0, FMath::FloorToInt32((TL.Y - WorldMin.Y) / SectorCm)); WorldMin.Y + i * SectorCm < FMath::Min(BR.Y, WorldMax.Y); ++i)
	{
		const double Y0 = WorldMin.Y + i * SectorCm;
		if (Mid(ToMap(FVector(0, Y0, 0)).X, ToMap(FVector(0, Y0 + SectorCm, 0)).X, MapPos.X + RulerW, MapPos.X + MapSize.X, At))
		{
			Text(Out, Layer, Geo, FString::Printf(TEXT("%c"), TEXT('A') + i % 26), FVector2f(At, MapPos.Y + RulerW * 0.5f), Numeric(18.f), Hex(TEXT("E8E4D0")), 0.5f, 0.5f);
		}
	}
	for (int32 i = FMath::Max(0, FMath::FloorToInt32((WorldMax.X - TL.X) / SectorCm)); WorldMax.X - i * SectorCm > FMath::Max(BR.X, WorldMin.X); ++i)
	{
		const double X0 = WorldMax.X - i * SectorCm;
		if (Mid(ToMap(FVector(X0, 0, 0)).Y, ToMap(FVector(X0 - SectorCm, 0, 0)).Y, MapPos.Y + RulerW, MapPos.Y + MapSize.Y, At))
		{
			Text(Out, Layer, Geo, FString::FromInt(i + 1), FVector2f(MapPos.X + RulerW * 0.5f, At), Numeric(18.f), Hex(TEXT("E8E4D0")), 0.5f, 0.5f);
		}
	}
}

void UFPGFullMapWidget::PaintTerrain(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const
{
	const AFPGMapBlockout* Map = Blockout.Get();
	const bool bCarto = HasCarto();
	if (bCarto)
	{
		// 작전 격자 — 5 km 칸은 또렷하게, 확대하면 1 km 칸을 옅게
		const FVector TL = ToWorld(MapPos), BR = ToWorld(MapPos + MapSize);
		auto Grid = [&](double Step, const FLinearColor& Col, float W)
		{
			for (double X = WorldMax.X - FMath::CeilToDouble((WorldMax.X - BR.X) / Step) * Step; X <= TL.X; X += Step)
			{
				const float Y = ToMap(FVector(X, 0, 0)).Y;
				Line(Out, Layer, Geo, FVector2f(MapPos.X, Y), FVector2f(MapPos.X + MapSize.X, Y), Col, W);
			}
			for (double Yw = WorldMin.Y + FMath::FloorToDouble((TL.Y - WorldMin.Y) / Step) * Step; Yw <= BR.Y; Yw += Step)
			{
				const float X = ToMap(FVector(0, Yw, 0)).X;
				Line(Out, Layer, Geo, FVector2f(X, MapPos.Y), FVector2f(X, MapPos.Y + MapSize.Y), Col, W);
			}
		};
		if (100000.0 * PxPerCm >= 60.0) { Grid(100000.0, Hex(TEXT("9FD6C4"), 0.1f), 1.f); }
		Grid(SectorCm, Hex(TEXT("9FD6C4"), 0.28f), 1.5f);   // 흰 길과 헷갈리지 않게 청록
	}
	else {
	// 격자 — 칸이 70px 이상 되는 가장 작은 단위
	static const double Steps[] = { 50000.0, 100000.0, 200000.0, 500000.0, 1000000.0, 2000000.0, 5000000.0 };
	double Step = Steps[UE_ARRAY_COUNT(Steps) - 1];
	for (const double S : Steps) { if (S * PxPerCm >= 70.0) { Step = S; break; } }
	const FVector TL = ToWorld(MapPos), BR = ToWorld(MapPos + MapSize);
	const FLinearColor GridC = Hex(TEXT("FFFFFF"), 0.07f);
	for (double X = FMath::FloorToDouble(BR.X / Step) * Step; X <= TL.X; X += Step)
	{
		const float Y = ToMap(FVector(X, 0, 0)).Y;
		Line(Out, Layer, Geo, FVector2f(MapPos.X, Y), FVector2f(MapPos.X + MapSize.X, Y), GridC, 1.f);
	}
	for (double Yw = FMath::FloorToDouble(TL.Y / Step) * Step; Yw <= BR.Y; Yw += Step)
	{
		const float X = ToMap(FVector(0, Yw, 0)).X;
		Line(Out, Layer, Geo, FVector2f(X, MapPos.Y), FVector2f(X, MapPos.Y + MapSize.Y), GridC, 1.f);
	}
	}

	if (!Map) { return; }

	// 공역 경계
	FVector BC; double BRad = 0.0;
	if (!AFPGTeamMatchDirector::Get(GetWorld()) && Map->GetBoundary(BC, BRad))   // 팀전은 맵 전체를 씁니다 (D-69)
	{
		Circle(Out, Layer + 1, Geo, ToMap(BC), float(BRad * PxPerCm), Boost(), 2.5f, 96);
	}

	// 경로 (레이스 코스·하늘길) — 밝은 지도에서는 전투 중에 필요 없는 선이라 뺍니다
	UWorld* World = GetWorld();
	const bool bCombat = World && (AFPGMatchDirector::Get(World) || AFPGTeamMatchDirector::Get(World) || AFPGScenarioDirector::Get(World));
	TArray<TArray<FVector>> Routes;
	if (!bCarto || !bCombat) { Map->GetRoutePaths(Routes); }
	for (const TArray<FVector>& Path : Routes)
	{
		TArray<FVector2f> Pts;
		for (const FVector& P : Path) { Pts.Add(ToMap(P)); }
		Poly(Out, Layer + 1, Geo, MoveTemp(Pts), bCarto ? Hex(TEXT("D9483B"), 0.75f) : Hex(TEXT("BFD8EE"), 0.35f), bCarto ? 3.f : 2.f);
	}
	if (bCarto) { return; }   // 랜드마크·POI 는 PaintLabels · PaintPois 가

	// 랜드마크 — 작은 마름모
	for (const TPair<FVector, double>& Lm : Map->GetLandmarkSpots())
	{
		const FVector2f C = ToMap(Lm.Key);
		Poly(Out, Layer + 1, Geo, { C + FVector2f(0, -6), C + FVector2f(6, 0), C + FVector2f(0, 6), C + FVector2f(-6, 0), C + FVector2f(0, -6) }, Hex(TEXT("FFFFFF"), 0.4f), 1.5f);
	}

	// POI — 이름 + 고도 (docs/05 §5.2: 절대 고도와 상대 고도, 위 = 청 · 같은 층 = 백 · 아래 = 황)
	const APawn* Me = GetOwningPlayerPawn();
	const double MyZ = Me ? Me->GetActorLocation().Z : 0.0;
	TArray<AFPGMapBlockout::FPoiInfo> Pois;
	Map->GetPois(Pois);
	for (const AFPGMapBlockout::FPoiInfo& Pt : Pois)
	{
		const FVector2f C = ToMap(Pt.Center);
		Circle(Out, Layer + 2, Geo, C, 9.f, Poi(), 3.f, 20);
		Box(Out, Layer + 2, Geo, C - FVector2f(3.f, 3.f), FVector2f(6.f, 6.f), Poi());
		const double Rel = (Pt.Center.Z - MyZ) / M;
		const FLinearColor RelC = Rel > 300.0 ? Boost() : (Rel < -300.0 ? HpDamaged() : Ink());
		Text(Out, Layer + 2, Geo, PoiName(Pt), C + FVector2f(14.f, -2.f), Font(20.f, "Bold"), Ink(), 0.f, 1.f);
		Text(Out, Layer + 2, Geo, FString::Printf(TEXT("%d m  %s%d"), FMath::RoundToInt(Pt.Center.Z / M), Rel >= 0.0 ? TEXT("▲") : TEXT("▼"), FMath::RoundToInt(FMath::Abs(Rel))),
			C + FVector2f(14.f, 0.f), Numeric(17.f), RelC, 0.f, 0.f);
	}
}

void UFPGFullMapWidget::PaintRadar(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const
{
	// 팀 레이더 범위 (D-40 역할 탐지 반경) — 이 원들 안에 들어온 적만 지도·미니맵에 뜹니다.
	const AFPGTeamMatchDirector* D = AFPGTeamMatchDirector::Get(GetWorld());
	if (!D || !D->HasRoles()) { return; }
	const int32 MyTeam = D->GetPlayerTeam();
	const FLinearColor C = FPGRoleMarks::AllyColor();   // 역할 마크와 같은 편 색 (D-70)
	for (const AFPGTeamMatchDirector::FMember& Mb : D->GetMembers())
	{
		const AFPGAircraftPawn* P = Mb.Pawn.Get();
		if (!P || !Mb.bAlive || Mb.Team != MyTeam || Mb.DetectRangeCm >= 999999.f) { continue; }
		const FVector2f Ctr = ToMap(P->GetActorLocation());
		const float R = float(Mb.DetectRangeCm * PxPerCm);
		FPGSignalPaint::Disc(Out, Layer, Geo, Ctr, R, FLinearColor(C.R, C.G, C.B, HasCarto() ? 0.025f : 0.06f));
		Circle(Out, Layer + 1, Geo, Ctr, R, FLinearColor(C.R, C.G, C.B, HasCarto() ? 0.45f : 0.35f), 1.5f, 72);
	}
}

void UFPGFullMapWidget::PaintMarks(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const
{
	const UFPGHudWidget* H = Hud.Get();
	if (!H) { return; }
	const FVector2f Ctr = MapCenterPx();
	const bool bCarto = HasCarto();
	const FVector2f Half = MapSize * 0.5f - FVector2f(14.f, 14.f);
	auto ClampEdge = [&](FVector2f P, bool& bEdge)
	{
		const FVector2f D = P - Ctr;
		const float K = FMath::Max(FMath::Abs(D.X) / Half.X, FMath::Abs(D.Y) / Half.Y);
		bEdge = K > 1.f;
		return bEdge ? Ctr + D / K : P;
	};

	if (bCarto) { bool bE = false; Claim(ClampEdge(ToMap(H->GetMinimapSelf()), bE) + FVector2f(0.f, 12.f), FVector2f(26.f, 40.f), true); }   // 내 자리 먼저

	// 본부부터 — 이름판 자리를 먼저 잡아 아군 이름이 겹치지 않게
	TArray<const FFPGMinimapMark*> Ordered;
	auto IsBase = [](const FFPGMinimapMark& Mk) { return Mk.Kind == FFPGMinimapMark::EKind::Base || Mk.Kind == FFPGMinimapMark::EKind::TargetBase; };
	for (const FFPGMinimapMark& Mk : H->GetMinimapMarks()) { if (IsBase(Mk)) { Ordered.Add(&Mk); } }
	for (const FFPGMinimapMark& Mk : H->GetMinimapMarks()) { if (!IsBase(Mk)) { Ordered.Add(&Mk); } }
	for (const FFPGMinimapMark* MkPtr : Ordered)
	{
		const FFPGMinimapMark& Mk = *MkPtr;
		bool bEdge = false;
		const FVector2f C = ClampEdge(ToMap(Mk.World), bEdge);
		switch (Mk.Kind)
		{
		case FFPGMinimapMark::EKind::Base:
		case FFPGMinimapMark::EKind::TargetBase:
		{
			if (bCarto)
			{
				// 핀이 위로 솟고 이름판이 아래로 내려가므로 가장자리에서 조금 더 안쪽에
				FVector2f In(FMath::Clamp(C.X, MapPos.X + 110.f, MapPos.X + MapSize.X - 110.f), FMath::Clamp(C.Y, MapPos.Y + RulerW + 26.f, MapPos.Y + MapSize.Y - 62.f));
				if (In.X < MapPos.X + 360.f) { In.Y = FMath::Min(In.Y, MapPos.Y + MapSize.Y - 112.f); }   // 축척 판을 피해
				PaintBase(Geo, Out, Layer, bEdge ? In : C, Mk, bEdge);
				break;
			}
			const bool bTarget = Mk.Kind == FFPGMinimapMark::EKind::TargetBase;
			const float Pulse = bTarget ? 0.6f + 0.4f * FMath::Abs(FMath::Sin(Time * 3.f)) : 1.f;
			const FLinearColor Col(Mk.Color.R, Mk.Color.G, Mk.Color.B, Pulse);
			Circle(Out, Layer, Geo, C, 16.f, Col, 3.f, 28);
			if (bTarget) { Circle(Out, Layer, Geo, C, 5.f, Col, 3.f, 10); } else { Box(Out, Layer, Geo, C - FVector2f(5.f, 5.f), FVector2f(10.f, 10.f), Col); }
			if (!Mk.Label.IsEmpty()) { Text(Out, Layer + 1, Geo, Mk.Label, C + FVector2f(0.f, 22.f), Font(20.f, "Bold"), Mk.Color, 0.5f, 0.f); }
			break;
		}
		case FFPGMinimapMark::EKind::Ally:
		case FFPGMinimapMark::EKind::Enemy:
		{
			const bool bAlly = Mk.Kind == FFPGMinimapMark::EKind::Ally;
			if (bEdge && bAlly) { break; }
			if (Mk.Role.Role != EFPGMarkRole::None)   // 역할 마크 (D-70)
			{
				const float Sc = (bAlly ? 1.5f : 1.4f) * (bEdge ? 0.8f : 1.f);
				FPGRoleMarks::Mark(Out, Layer + (Mk.Role.bDead ? 1 : 4), Geo, C, Sc, Mk.Role, Mk.Color, Mk.YawDeg, Time, false, 0.88f);
				Claim(C, FVector2f(13.f, 13.f) * Sc, true);
				if (!Mk.Label.IsEmpty())
				{
					const FSlateFontInfo F = Halo(Font(20.f, "Bold"));
					const FVector2f Ext = MeasureText(Mk.Label, F) * 0.5f;
					for (const float Dy : { 33.f, -33.f }) { if (Claim(C + FVector2f(0.f, Dy), Ext)) { Text(Out, Layer + 6, Geo, Mk.Label, C + FVector2f(0.f, Dy), F, Pale(Mk.Color), 0.5f, 0.5f); break; } }
				}
				break;
			}
			auto B = [&](float X, float Y) { return C + Rotate(FVector2f(X, Y), Mk.YawDeg); };
			const float S = bAlly ? 1.1f : 1.f;
			if (bCarto)
			{
				// 흰 테두리 + 채운 화살촉 — 밝은 지도 위에서 또렷하게
				const FLinearColor Col = Solid(Mk.Color);
				Poly(Out, Layer + 4, Geo, { B(0, -12 * S), B(10 * S, 10 * S), B(0, 5 * S), B(-10 * S, 10 * S), B(0, -12 * S) }, FLinearColor::White, 6.f);
				Fill(Out, Layer + 5, Geo, { B(0, 5 * S), B(-10 * S, 10 * S), B(0, -12 * S), B(10 * S, 10 * S) }, Col);
				Claim(C, FVector2f(14.f, 14.f), true);
				// 이름 — 뭉쳐 날 때 글자가 겹치면 뺍니다 (이름은 왼쪽 아군 목록에도 있음)
				const FSlateFontInfo F = Halo(Font(20.f, "Bold"));
				const FVector2f Ext = MeasureText(Mk.Label, F) * 0.5f;
				if (!Mk.Label.IsEmpty()) { for (const float Dy : { 26.f, -26.f }) { if (Claim(C + FVector2f(0.f, Dy), Ext)) { Text(Out, Layer + 5, Geo, Mk.Label, C + FVector2f(0.f, Dy), F, Pale(Col), 0.5f, 0.5f); break; } } }
				break;
			}
			Poly(Out, Layer + 1, Geo, { B(0, -11 * S), B(9 * S, 9 * S), B(-9 * S, 9 * S), B(0, -11 * S) }, Mk.Color, 3.f);
			if (!Mk.Label.IsEmpty()) { Text(Out, Layer + 1, Geo, Mk.Label, C + FVector2f(0.f, 16.f), Font(20.f), Mk.Color, 0.5f, 0.f); }
			break;
		}
		}
	}

	// 팀 신호
	const AFPGAircraftPawn* Me = Cast<AFPGAircraftPawn>(GetOwningPlayerPawn());
	if (const UFPGSignalSubsystem* Sig = UFPGSignalSubsystem::Get(this))
	{
		TArray<FFPGSignal> Visible;
		Sig->GetVisibleSignals(Me, Visible);
		const float WorldNow = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f;
		for (const FFPGSignal& S : Visible)
		{
			bool bEdge = false;
			const FVector2f C = ClampEdge(ToMap(S.GetLocation()), bEdge);
			const float Age = WorldNow - S.StartTime;
			const float Fade = FMath::Clamp(S.EndTime - WorldNow, 0.25f, 1.f);
			if (Age < 1.2f) { Circle(Out, Layer + 2, Geo, C, 16.f + Age * 40.f, FLinearColor(S.Color.R, S.Color.G, S.Color.B, 1.f - Age / 1.2f), 2.5f, 32); }
			FPGSignalPaint::Marker(Out, Layer + 2, Geo, C, 16.f, S.Kind, S.Color, Fade);
			if (bCarto) { Pill(Out, Layer + 4, Geo, S.SenderName, C + FVector2f(0.f, -32.f), Font(20.f, "Bold"), Hex(TEXT("061222"), 0.85f * Fade), FLinearColor(S.Color.R, S.Color.G, S.Color.B, Fade)); Claim(C + FVector2f(0.f, -16.f), FVector2f(34.f, 34.f), true); }
			else { Text(Out, Layer + 4, Geo, S.SenderName, C + FVector2f(0.f, -22.f), Font(20.f, "Bold"), FLinearColor(S.Color.R, S.Color.G, S.Color.B, Fade), 0.5f, 1.f); }
		}
	}

	// 나 — 기수 방향 화살표
	const FVector Self = H->GetMinimapSelf();
	bool bEdge = false;
	const FVector2f C = ClampEdge(ToMap(Self), bEdge);
	const float Yaw = H->GetHeadingDeg();
	auto A = [&](float X, float Y) { return C + Rotate(FVector2f(X, Y), Yaw); };
	if (H->GetMinimapSelfRole().Role != EFPGMarkRole::None)
	{
		const FLinearColor Col = H->GetMinimapSelfColor();
		FPGRoleMarks::Mark(Out, Layer + 5, Geo, C, 1.5f, H->GetMinimapSelfRole(), Col, Yaw, Time, true, 0.9f);
		// 격추 뒤에는 보고 있는 아군이 가운데 — "나" 대신 그 이름
		FString SelfName = TEXT("나");
		if (const AFPGTeamMatchDirector* D = AFPGTeamMatchDirector::Get(GetWorld()))
		{
			const TArray<AFPGTeamMatchDirector::FMember>& Ms = D->GetMembers();
			if (D->GetSpectateTarget()) { for (int32 i = 0; i < Ms.Num(); ++i) { if (Ms[i].Pawn.Get() == D->GetSpectateTarget() && i != D->GetPlayerIndex()) { SelfName = Ms[i].Name; } } }
		}
		Pill(Out, Layer + 8, Geo, SelfName, C + FVector2f(0.f, 50.f), Font(20.f, "Bold"), Col, InkOn(Col));
		Claim(C + FVector2f(0.f, 10.f), FVector2f(34.f, 52.f), true);
		return;
	}
	if (bCarto)
	{
		// 나 — 구글 지도의 파란 점처럼, 흰 원판 + 내 팀 색 화살표
		const FLinearColor Col = H->GetMinimapSelfColor().A > 0.f ? Solid(H->GetMinimapSelfColor()) : Hex(TEXT("1A73E8"));
		FPGSignalPaint::Disc(Out, Layer + 6, Geo, C, 34.f, FLinearColor(Col.R, Col.G, Col.B, 0.2f));
		FPGSignalPaint::Disc(Out, Layer + 6, Geo, C, 22.f, Col);
		FPGSignalPaint::Disc(Out, Layer + 7, Geo, C, 19.f, FLinearColor::White);
		Fill(Out, Layer + 8, Geo, { A(0, 6), A(-10, 11), A(0, -14), A(10, 11) }, Col);
		Pill(Out, Layer + 8, Geo, TEXT("나"), C + FVector2f(0.f, 36.f), Font(20.f, "Bold"), Col, FLinearColor::White);
		Claim(C + FVector2f(0.f, 10.f), FVector2f(24.f, 38.f), true);
		return;
	}
	const FLinearColor SelfCol = H->GetMinimapSelfColor().A > 0.f ? H->GetMinimapSelfColor() : Ink();
	FPGSignalPaint::Disc(Out, Layer + 4, Geo, C, 20.f, Hex(TEXT("000814"), 0.45f));
	Poly(Out, Layer + 5, Geo, { A(0, -18), A(13, 13), A(0, 7), A(-13, 13), A(0, -18) }, SelfCol, 3.5f);
	Text(Out, Layer + 5, Geo, TEXT("나"), C + FVector2f(0.f, 22.f), Font(20.f, "Bold"), Ink(), 0.5f, 0.f);
}

void UFPGFullMapWidget::PaintGuide(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const
{
	// 추적 비행 (D-72) — 내 기체에서 목표까지 점선 + 목표 표시 (지점 = 조준 십자 원 · 기체 = 도는 고리)
	const AFPGAircraftPawn* Me = Cast<AFPGAircraftPawn>(GetOwningPlayerPawn());
	const UFPGFlightGuideComponent* G = Me ? Me->GetFlightGuide() : nullptr;
	if (!G || !G->IsActive()) { return; }

	const FLinearColor C = G->IsFollowingEnemy() ? Lock() : Hex(TEXT("4FD8FF"));
	const FLinearColor Dark = Hex(TEXT("061222"), 0.85f);
	const FVector2f From = ToMap(Me->GetActorLocation());
	const FVector2f To = ToMap(G->GetGoalLocation());

	// 점선 — 14px 선 · 10px 빈칸, 시간에 따라 목표 쪽으로 흐름
	const FVector2f D = To - From;
	const float Len = D.Size();
	if (Len > 30.f)
	{
		const FVector2f Dir = D / Len;
		const float Offset = FMath::Fmod(Time * 40.f, 24.f);
		for (float T = 16.f + Offset; T < Len - 16.f; T += 24.f)
		{
			const FVector2f A = From + Dir * T, B = From + Dir * FMath::Min(T + 14.f, Len - 16.f);
			Line(Out, Layer, Geo, A, B, Dark, 5.f);
			Line(Out, Layer + 1, Geo, A, B, C, 2.5f);
		}
	}

	if (G->GetMode() == EFPGGuideMode::Follow)
	{
		// 따라가는 기체 둘레를 도는 고리 네 조각
		const float R = 20.f;
		const float Spin = Time * 2.f;
		for (int32 i = 0; i < 4; ++i)
		{
			TArray<FVector2f> Arc;
			const float A0 = Spin + i * HALF_PI;
			for (int32 k = 0; k <= 6; ++k)
			{
				const float A = A0 + k * (HALF_PI * 0.6f / 6.f);
				Arc.Add(To + FVector2f(FMath::Cos(A), FMath::Sin(A)) * R);
			}
			Poly(Out, Layer + 2, Geo, Arc, Dark, 6.f);
			Poly(Out, Layer + 3, Geo, MoveTemp(Arc), C, 3.f);
		}
	}
	else
	{
		// 지점 — 십자 원, 도착하면 선회 원(반경)을 옅게
		const float Pulse = 1.f + 0.12f * FMath::Sin(Time * 5.f);
		Circle(Out, Layer + 2, Geo, To, 14.f * Pulse, Dark, 6.f, 32);
		Circle(Out, Layer + 3, Geo, To, 14.f * Pulse, C, 3.f, 32);
		const FVector2f Ticks[] = { FVector2f(1, 0), FVector2f(-1, 0), FVector2f(0, 1), FVector2f(0, -1) };
		for (const FVector2f& K : Ticks)
		{
			Line(Out, Layer + 2, Geo, To + K * 8.f, To + K * 24.f, Dark, 5.f);
			Line(Out, Layer + 3, Geo, To + K * 8.f, To + K * 24.f, C, 2.5f);
		}
		if (G->HasArrived())
		{
			const float OrbitPx = float(FPGItems::Combat(this, TEXT("GUIDE_ORBIT_RADIUS_M"), 700.f) * M * PxPerCm);
			if (OrbitPx > 20.f) { Circle(Out, Layer + 1, Geo, To, OrbitPx, FLinearColor(C.R, C.G, C.B, 0.45f), 2.f, 64); }
		}
	}
	// 이름판 — 지명보다 먼저 자리를 잡아 겹치지 않게 (지명은 이 뒤에 그려짐)
	const FVector2f LabelC = To + FVector2f(0.f, -38.f);
	const FVector2f LabelSz = Pill(Out, Layer + 3, Geo, G->GetLabel(), LabelC, Font(18.f, "Bold"), Dark, C);
	Claim(LabelC, LabelSz * 0.5f + FVector2f(4.f, 2.f), true);
	Claim(To, FVector2f(26.f, 26.f), true);
}

void UFPGFullMapWidget::PaintPanels(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const
{
	const UFPGHudWidget* H = Hud.Get();
	const AFPGMapBlockout* Map = Blockout.Get();
	static const FSlateBrush Plate_ = RoundedBrush(Hex(TEXT("061222"), 0.94f), 14.f, Hex(TEXT("FFFFFF"), 0.16f), 1.f);   // 아래 비행 HUD 가 비치지 않게
	static const FSlateBrush HelpPlate_ = RoundedBrush(Hex(TEXT("061222"), 0.94f), 10.f);

	const bool bCarto = HasCarto();
	const FString MapTitle = Map ? FPGUi::MapName(Map->GetMapId()).ToString() : FString(TEXT("—"));

	// ── 도움말 (아래 부스트 막대와 겹치지 않게 어두운 띠 위에) ──
	{
		const FVector2f HelpC(Size.X * 0.5f, MapPos.Y + MapSize.Y + 34.f);
		RoundBox(Out, Layer, Geo, HelpC - FVector2f(MapSize.X * 0.5f, 20.f), FVector2f(MapSize.X, 40.f), HelpPlate_);
	}
	Text(Out, Layer + 1, Geo, TEXT("클릭  추적 비행     우클릭  핑     우클릭 길게 · G 홀드  신호 휠     휠  확대     드래그  이동     M · Esc  닫기"),
		FVector2f(Size.X * 0.5f, MapPos.Y + MapSize.Y + 34.f), Font(20.f), InkSub(), 0.5f, 0.5f);

	// ── 축척 막대 (지도 좌하단) ──
	{
		static const double Bars[] = { 10000.0, 20000.0, 50000.0, 100000.0, 200000.0, 500000.0, 1000000.0, 2000000.0 };
		double Len = Bars[0];
		for (const double B : Bars) { if (B * PxPerCm <= 160.0) { Len = B; } }
		const FVector2f P0 = MapPos + FVector2f(bCarto ? RulerW + 22.f : 18.f, MapSize.Y - 26.f);
		const float W = float(Len * PxPerCm);
		const FLinearColor C = Ink();
		static const FSlateBrush Paper_ = RoundedBrush(Hex(TEXT("0B0F0C"), 0.8f), 6.f);
		const FString LenText = Meters(Len);
		if (bCarto) { RoundBox(Out, Layer, Geo, P0 + FVector2f(-12.f, -17.f), FVector2f(W + MeasureText(LenText, Numeric(17.f)).X + 32.f, 32.f), Paper_); }
		Line(Out, Layer + 1, Geo, P0, P0 + FVector2f(W, 0.f), C, 2.f);
		Line(Out, Layer + 1, Geo, P0 + FVector2f(0.f, -6.f), P0 + FVector2f(0.f, 2.f), C, 2.f);
		Line(Out, Layer + 1, Geo, P0 + FVector2f(W, -6.f), P0 + FVector2f(W, 2.f), C, 2.f);
		Text(Out, Layer + 1, Geo, LenText, P0 + FVector2f(W + 8.f, 0.f), Numeric(17.f), C, 0.f, 0.5f);
		// 북쪽 표시
		const FVector2f N = MapPos + FVector2f(MapSize.X - 38.f, bCarto ? RulerW + 36.f : 40.f);
		if (bCarto)
		{
			FPGSignalPaint::Disc(Out, Layer, Geo, N, 24.f, Hex(TEXT("0B0F0C"), 0.8f));
			Fill(Out, Layer + 1, Geo, { N + FVector2f(0, -18), N + FVector2f(6, -4), N + FVector2f(-6, -4) }, Hex(TEXT("FF5A4A")));
			Text(Out, Layer + 1, Geo, TEXT("N"), N + FVector2f(0.f, 7.f), Numeric(18.f), C, 0.5f, 0.5f);
		}
		else
		{
			Poly(Out, Layer, Geo, { N + FVector2f(0, -14), N + FVector2f(8, 8), N + FVector2f(0, 3), N + FVector2f(-8, 8), N + FVector2f(0, -14) }, Ink(), 2.f);
			Text(Out, Layer, Geo, TEXT("N"), N + FVector2f(0.f, 14.f), Numeric(18.f), Ink(), 0.5f, 0.f);
		}
	}

	// ── 경고 — 비행 HUD 를 숨기는 동안 록온·조준 경고는 지도 위쪽에 그대로 (D-69) ──
	if (H)
	{
		FLinearColor WarnC = Lock();
		const FString Warn = H->GetWarningText(WarnC);
		if (!Warn.IsEmpty()) { Pill(Out, Layer + 2, Geo, Warn, FVector2f(Size.X * 0.5f, MapPos.Y + 34.f), Font(26.f, "Bold"), Hex(TEXT("061222"), 0.94f), WarnC); }
	}

	// ── 추적 비행 상태 (D-72) — 경고 아래 ──
	if (const AFPGAircraftPawn* Me = Cast<AFPGAircraftPawn>(GetOwningPlayerPawn()))
	{
		if (const UFPGFlightGuideComponent* G = Me->GetFlightGuide())
		{
			const FVector2f At(Size.X * 0.5f, MapPos.Y + 82.f);
			if (G->IsActive())
			{
				const FLinearColor C = G->IsFollowingEnemy() ? Lock() : Hex(TEXT("4FD8FF"));
				Pill(Out, Layer + 2, Geo, G->GetStatusLine() + TEXT("     조종 키 · 내 기체 클릭  해제"), At, Font(20.f, "Bold"), Hex(TEXT("061222"), 0.94f), C);
			}
			else if (!G->GetNotice().IsEmpty() && G->GetWorldTime() - G->GetNoticeTime() < 2.5f)
			{
				Pill(Out, Layer + 2, Geo, G->GetNotice(), At, Font(20.f, "Bold"), Hex(TEXT("061222"), 0.94f), InkSub());
			}
		}
	}

	// ── 커서 지점까지 거리 ──
	if (H && InMap(Mouse) && !bWheelOpen)
	{
		const FVector W = ToWorld(Mouse);
		const FVector S = H->GetMinimapSelf();
		const FString Dist = Meters(FVector::Dist2D(W, S));
		if (bCarto) { Pill(Out, Layer + 1, Geo, FString::Printf(TEXT("%s  %s"), *SectorName(W), *Dist), Mouse + FVector2f(52.f, 30.f), Numeric(18.f), Hex(TEXT("061222"), 0.85f), Ink()); }
		else { Text(Out, Layer, Geo, Dist, Mouse + FVector2f(16.f, 16.f), Numeric(18.f), InkSub(), 0.f, 0.f); }
	}

	// ── 왼쪽: 맵 이름 · 내 상태 · 아군 목록 (docs/05 §5.4) ──
	const float PanelW = FMath::Min(320.f, MapPos.X - Edge - 24.f);
	if (PanelW > 180.f)
	{
		const FVector2f T0(MapPos.X - 24.f - PanelW, PanelTop);
		constexpr float StatusH = 190.f;
		RoundBox(Out, Layer, Geo, T0, FVector2f(PanelW, StatusH), Plate_);
		Text(Out, Layer + 1, Geo, MapTitle, T0 + FVector2f(20.f, 34.f), Font(30.f, "Bold"), Ink(), 0.f, 0.5f);
		Text(Out, Layer + 1, Geo, FString::Printf(TEXT("×%.1f"), PxPerCm / FMath::Max(FitPxPerCm, 1e-12)), T0 + FVector2f(PanelW - 20.f, 34.f), Numeric(22.f), InkSub(), 1.f, 0.5f);
		if (H)
		{
			// 비행 HUD 대신 — 지도를 보면서도 추락하지 않게
			Text(Out, Layer + 1, Geo, TEXT("속도"), T0 + FVector2f(20.f, 78.f), Font(20.f), InkSub(), 0.f, 0.5f);
			Text(Out, Layer + 1, Geo, FString::Printf(TEXT("%s km/h"), *FString::FormatAsNumber(FMath::RoundToInt(H->GetSpeedKmh()))), T0 + FVector2f(PanelW - 20.f, 78.f), Numeric(24.f), Ink(), 1.f, 0.5f);
			Text(Out, Layer + 1, Geo, TEXT("고도"), T0 + FVector2f(20.f, 110.f), Font(20.f), InkSub(), 0.f, 0.5f);
			const float Alt = H->GetAltitudeM();
			Text(Out, Layer + 1, Geo, FString::Printf(TEXT("%s m"), *FString::FormatAsNumber(FMath::RoundToInt(Alt))), T0 + FVector2f(PanelW - 20.f, 110.f), Numeric(24.f), Alt < 300.f ? HpCritical() : Ink(), 1.f, 0.5f);
			const AFPGAircraftPawn* Me = Cast<AFPGAircraftPawn>(GetOwningPlayerPawn());
			if (const UFPGHealthComponent* Hc = Me ? Me->GetHealth() : nullptr)
			{
				const float R = Hc->GetHealthRatio();
				Text(Out, Layer + 1, Geo, TEXT("HP"), T0 + FVector2f(20.f, 142.f), Font(20.f), InkSub(), 0.f, 0.5f);
				Text(Out, Layer + 1, Geo, FString::Printf(TEXT("%d"), FMath::CeilToInt(Hc->GetCurrentHP())), T0 + FVector2f(PanelW - 20.f, 142.f), Numeric(24.f), Ink(), 1.f, 0.5f);
				Box(Out, Layer + 1, Geo, T0 + FVector2f(20.f, 164.f), FVector2f(PanelW - 40.f, 7.f), Hex(TEXT("FFFFFF"), 0.15f));
				Box(Out, Layer + 2, Geo, T0 + FVector2f(20.f, 164.f), FVector2f((PanelW - 40.f) * R, 7.f), R > 0.6f ? HpHealthy() : (R > 0.3f ? HpDamaged() : HpCritical()));
			}
		}

		TArray<TTuple<FString, float, bool, FLinearColor, EFPGMarkRole>> Rows;   // 이름 · HP 비율 · 살아 있음 · 색 · 역할
		if (const AFPGTeamMatchDirector* D = AFPGTeamMatchDirector::Get(GetWorld()))
		{
			for (const AFPGTeamMatchDirector::FMember& Mb : D->GetMembers())
			{
				if (Mb.Team != D->GetPlayerTeam()) { continue; }
				const AFPGAircraftPawn* P = Mb.Pawn.Get();
				const float Hp = (P && P->GetHealth()) ? P->GetHealth()->GetHealthRatio() : 0.f;
				Rows.Emplace(Mb.bPlayer ? FString::Printf(TEXT("%s (나)"), *Mb.Name) : Mb.Name, Hp, Mb.bAlive, D->HasRoles() ? (D->IsSpectator() ? D->GetTeamColor(Mb.Team) : FPGRoleMarks::AllyColor()) : D->GetTeamColor(Mb.Team), FPGRoleMarks::FromId(Mb.RoleId));
			}
		}
		else if (H)
		{
			for (const FFPGMinimapMark& Mk : H->GetMinimapMarks())
			{
				if (Mk.Kind != FFPGMinimapMark::EKind::Ally || Mk.Label.IsEmpty()) { continue; }
				const AFPGAircraftPawn* P = Cast<AFPGAircraftPawn>(Mk.Actor.Get());
				Rows.Emplace(Mk.Label, (P && P->GetHealth()) ? P->GetHealth()->GetHealthRatio() : 1.f, true, Mk.Color, EFPGMarkRole::None);
			}
		}
		if (Rows.Num() > 0)
		{
			const FVector2f P0(MapPos.X - 24.f - PanelW, PanelTop + StatusH + 14.f);
			const float RowH = 46.f;
			RoundBox(Out, Layer, Geo, P0, FVector2f(PanelW, 64.f + RowH * Rows.Num()), Plate_);
			Text(Out, Layer + 1, Geo, TEXT("아군"), P0 + FVector2f(20.f, 30.f), Font(22.f, "Bold"), InkSub(), 0.f, 0.5f);
			for (int32 i = 0; i < Rows.Num(); ++i)
			{
				const FVector2f R0 = P0 + FVector2f(20.f, 60.f + RowH * i);
				const bool bAlive = Rows[i].Get<2>();
				const FLinearColor Col = Rows[i].Get<3>();
				if (Rows[i].Get<4>() != EFPGMarkRole::None) { FPGRoleMarks::Icon(Out, Layer + 1, Geo, R0 + FVector2f(3.f, 14.f), 0.95f, Rows[i].Get<4>(), bAlive ? Col : FPGRoleMarks::DeadColor()); }
				else { Box(Out, Layer + 1, Geo, R0 + FVector2f(0.f, 6.f), FVector2f(8.f, 8.f), bAlive ? Col : Hex(TEXT("8A96A8"))); }
				Text(Out, Layer + 1, Geo, Rows[i].Get<0>(), R0 + FVector2f(18.f, 10.f), Font(20.f, "Bold"), bAlive ? Ink() : Hex(TEXT("8A96A8")), 0.f, 0.5f);
				const float BarW = PanelW - 40.f;
				Box(Out, Layer + 1, Geo, R0 + FVector2f(18.f, 26.f), FVector2f(BarW - 18.f, 5.f), Hex(TEXT("FFFFFF"), 0.15f));
				if (bAlive)
				{
					const float Hp = Rows[i].Get<1>();
					Box(Out, Layer + 2, Geo, R0 + FVector2f(18.f, 26.f), FVector2f((BarW - 18.f) * Hp, 5.f), Hp > 0.6f ? HpHealthy() : (Hp > 0.3f ? HpDamaged() : HpCritical()));
				}
				else
				{
					Text(Out, Layer + 2, Geo, TEXT("✕"), R0 + FVector2f(BarW, 10.f), Font(20.f, "Bold"), HpCritical(), 1.f, 0.5f);
				}
			}
		}
	}

	// ── 왼쪽 아래: 전투 역할 기호 (D-70) ──
	if (H && H->GetMinimapSelfRole().Role != EFPGMarkRole::None && PanelW > 180.f)
	{
		static const TPair<EFPGMarkRole, const TCHAR*> Roles[] = {
			{ EFPGMarkRole::Sentinel, TEXT("정찰") }, { EFPGMarkRole::Wraith, TEXT("암살") }, { EFPGMarkRole::Hailstorm, TEXT("폭격") },
			{ EFPGMarkRole::Vanguard, TEXT("선봉") }, { EFPGMarkRole::Aegis, TEXT("요격") }, { EFPGMarkRole::Unknown, TEXT("미확인 적") } };
		const bool bSpec = AFPGTeamMatchDirector::Get(GetWorld()) && AFPGTeamMatchDirector::Get(GetWorld())->IsSpectator();
		constexpr float RowH = 42.f, PanelH = 64.f + RowH * 3 + (40.f);
		const FVector2f P0(MapPos.X - 24.f - PanelW, MapPos.Y + MapSize.Y - PanelH);
		RoundBox(Out, Layer, Geo, P0, FVector2f(PanelW, PanelH), Plate_);
		Text(Out, Layer + 1, Geo, TEXT("전투 역할"), P0 + FVector2f(20.f, 30.f), Font(22.f, "Bold"), InkSub(), 0.f, 0.5f);
		for (int32 i = 0; i < int32(UE_ARRAY_COUNT(Roles)); ++i)
		{
			const bool bUnknown = Roles[i].Key == EFPGMarkRole::Unknown;
			const FVector2f R0 = P0 + FVector2f(36.f + (i % 2) * PanelW * 0.45f, 72.f + RowH * (i / 2));
			FPGRoleMarks::Icon(Out, Layer + 1, Geo, R0, 1.2f, Roles[i].Key, bUnknown ? FPGRoleMarks::EnemyColor() : (bSpec ? Ink() : FPGRoleMarks::AllyColor()));
			Text(Out, Layer + 1, Geo, Roles[i].Value, R0 + FVector2f(24.f, 0.f), Font(20.f), Ink(), 0.f, 0.5f);
		}
		const FVector2f K0 = P0 + FVector2f(28.f, PanelH - 24.f);
		const AFPGTeamMatchDirector* D = AFPGTeamMatchDirector::Get(GetWorld());
		const FLinearColor CA = bSpec ? D->GetTeamColor(0) : FPGRoleMarks::AllyColor(), CE = bSpec ? D->GetTeamColor(1) : FPGRoleMarks::EnemyColor();
		const TPair<FLinearColor, FString> Sides[] = { { CA, bSpec ? D->GetTeamName(0).ToString() : FString(TEXT("아군")) }, { CE, bSpec ? D->GetTeamName(1).ToString() : FString(TEXT("적")) }, { FPGRoleMarks::DeadColor(), TEXT("격추") } };
		for (int32 i = 0; i < 3; ++i)
		{
			FPGSignalPaint::Disc(Out, Layer + 1, Geo, K0 + FVector2f(i * 88.f, 0.f), 6.f, Sides[i].Key);
			Text(Out, Layer + 1, Geo, Sides[i].Value, K0 + FVector2f(i * 88.f + 14.f, 0.f), Font(20.f), InkSub(), 0.f, 0.5f);
		}
	}

	// ── 오른쪽: 신호 범례 ──
	const float RightX = MapPos.X + MapSize.X + 24.f;
	const float RightW = FMath::Min(320.f, Size.X - RightX - Edge);
	if (RightW > 180.f)
	{
		const FVector2f P0(RightX, PanelTop);
		struct FLegend { EFPGSignal Kind; const TCHAR* Dir; };
		const FLegend Items[] = {
			{ EFPGSignal::Ping, TEXT("우클릭") }, { EFPGSignal::Attack, TEXT("휠 ↑") }, { EFPGSignal::OnMyWay, TEXT("휠 →") },
			{ EFPGSignal::Assist, TEXT("휠 ↓") }, { EFPGSignal::Danger, TEXT("휠 ←") },
		};
		const float RowH = 44.f;
		RoundBox(Out, Layer, Geo, P0, FVector2f(RightW, 64.f + RowH * UE_ARRAY_COUNT(Items) + 40.f), Plate_);
		Text(Out, Layer + 1, Geo, TEXT("신호"), P0 + FVector2f(20.f, 30.f), Font(22.f, "Bold"), InkSub(), 0.f, 0.5f);
		const FLinearColor Mine = (H && H->GetMinimapSelfColor().A > 0.f) ? H->GetMinimapSelfColor() : Select();
		for (int32 i = 0; i < int32(UE_ARRAY_COUNT(Items)); ++i)
		{
			const FVector2f R0 = P0 + FVector2f(36.f, 74.f + RowH * i);
			FPGSignalPaint::Marker(Out, Layer + 1, Geo, R0, 15.f, Items[i].Kind, FPGSignals::KindColor(Items[i].Kind, Mine));
			Text(Out, Layer + 2, Geo, FPGSignals::Label(Items[i].Kind).ToString(), R0 + FVector2f(26.f, 0.f), Font(20.f, "Bold"), Ink(), 0.f, 0.5f);
			Text(Out, Layer + 2, Geo, Items[i].Dir, P0 + FVector2f(RightW - 20.f, 74.f + RowH * i), Font(20.f), InkSub(), 1.f, 0.5f);
		}
		const bool bTeam = AFPGTeamMatchDirector::Get(GetWorld()) || AFPGScenarioDirector::Get(GetWorld());
		Text(Out, Layer + 1, Geo, bTeam ? TEXT("아군 전원에게 보입니다") : TEXT("나에게만 보입니다 (개인전)"),
			P0 + FVector2f(20.f, 74.f + RowH * UE_ARRAY_COUNT(Items) + 6.f), Font(20.f), InkSub(), 0.f, 0.5f);
	}

	// ── 오른쪽 아래: 지도 기호 (D-69) ──
	if (bCarto && RightW > 180.f)
	{
		struct FKeyRow { const TCHAR* Hex_; const TCHAR* Name; bool bLine; };
		static const FKeyRow CityKeys[] = {
			{ TEXT("EFE9D8"), TEXT("큰길 · 다리"), true }, { TEXT("DDBF8E"), TEXT("강변도로"), true },
			{ TEXT("4C6038"), TEXT("산 · 공원"), false }, { TEXT("8C887C"), TEXT("시가지"), false }, { TEXT("FFD84A"), TEXT("주요 거점"), false },
			{ TEXT("1E9E62"), TEXT("정비소"), false }, { TEXT("D9483B"), TEXT("무기점"), false }, { TEXT("2F6FD6"), TEXT("비행기 마켓"), false } };
		static const FKeyRow SavannaKeys[] = {
			{ TEXT("A58459"), TEXT("절벽"), true }, { TEXT("1F5263"), TEXT("호수 · 강"), false }, { TEXT("927C60"), TEXT("산"), false },
			{ TEXT("1E9E62"), TEXT("정비소"), false }, { TEXT("D9483B"), TEXT("무기점"), false }, { TEXT("2F6FD6"), TEXT("비행기 마켓"), false } };
		static const FKeyRow SpaceKeys[] = {
			{ TEXT("9C97A8"), TEXT("소행성대"), false },
			{ TEXT("1E9E62"), TEXT("정비소"), false }, { TEXT("D9483B"), TEXT("무기점"), false }, { TEXT("2F6FD6"), TEXT("비행기 마켓"), false } };
		const FPGMapCarto::ETheme Theme = Blockout->GetCartoScene()->Theme;
		const TArrayView<const FKeyRow> Keys = Theme == FPGMapCarto::ETheme::Space ? MakeArrayView(SpaceKeys) : (Theme == FPGMapCarto::ETheme::Savanna ? MakeArrayView(SavannaKeys) : MakeArrayView(CityKeys));
		const float RowH = 36.f;
		const FVector2f K0(RightX, PanelTop + 64.f + 44.f * 5 + 40.f + 14.f);
		RoundBox(Out, Layer, Geo, K0, FVector2f(RightW, 64.f + RowH * Keys.Num()), Plate_);
		Text(Out, Layer + 1, Geo, TEXT("지도 기호"), K0 + FVector2f(20.f, 30.f), Font(22.f, "Bold"), InkSub(), 0.f, 0.5f);
		for (int32 i = 0; i < Keys.Num(); ++i)
		{
			const FVector2f R0 = K0 + FVector2f(36.f, 70.f + RowH * i);
			const FLinearColor Kc = Hex(Keys[i].Hex_);
			if (i >= Keys.Num() - 3) { FPGSignalPaint::Disc(Out, Layer + 1, Geo, R0, 10.f, Kc); }
			else { const FVector2f Sz(26.f, Keys[i].bLine ? 8.f : 18.f); Box(Out, Layer + 1, Geo, R0 - Sz * 0.5f, Sz, Kc); }
			Text(Out, Layer + 1, Geo, Keys[i].Name, R0 + FVector2f(26.f, 0.f), Font(20.f), Ink(), 0.f, 0.5f);
		}
	}

	// ── 신호 휠 ──
	if (bWheelOpen)
	{
		const FLinearColor Mine = (H && H->GetMinimapSelfColor().A > 0.f) ? H->GetMinimapSelfColor() : Select();
		FPGSignalPaint::Wheel(Out, Layer + 4, Geo, WheelCenter, Mouse - WheelCenter, Mine, TEXT("취소"));
	}
}

#undef LOCTEXT_NAMESPACE
