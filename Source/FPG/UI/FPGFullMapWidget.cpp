#include "UI/FPGFullMapWidget.h"

#include "UI/FPGHudPaint.h"
#include "UI/FPGHudStyle.h"
#include "UI/FPGHudWidget.h"
#include "UI/FPGSignalPaint.h"
#include "UI/FPGUiKit.h"
#include "Combat/FPGHealthComponent.h"
#include "Core/FPGActorIterator.h"
#include "Flight/FPGAircraftPawn.h"
#include "Gameplay/FPGMatchDirector.h"
#include "Gameplay/FPGScenarioDirector.h"
#include "Gameplay/FPGTeamMatchDirector.h"
#include "World/FPGMapBlockout.h"

#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Input/Reply.h"

#define LOCTEXT_NAMESPACE "FPGFullMap"

using namespace FPGHud;
using namespace FPGHudPaint;

namespace
{
	constexpr float Edge = 48.f;
	constexpr float TopBand = 96.f;     // 제목 줄
	constexpr float BottomBand = 84.f;  // 도움말 줄
	constexpr float SideMin = 360.f;    // 좌우 패널 최소 폭
	constexpr double M = 100.0;         // cm → m

	FString Meters(double Cm)
	{
		const double Mtr = Cm / M;
		return Mtr >= 1000.0 ? FString::Printf(TEXT("%.1f km"), Mtr / 1000.0) : FString::Printf(TEXT("%d m"), FMath::RoundToInt(Mtr));
	}

	FString PoiName(const AFPGMapBlockout::FPoiInfo& P)
	{
		if (!P.Label.IsEmpty()) { return P.Label; }
		if (P.Type == TEXT("WeaponShop")) { return TEXT("무기점"); }
		if (P.Type == TEXT("RepairBay")) { return TEXT("정비소"); }
		if (P.Type == TEXT("AircraftStore")) { return TEXT("비행기 마켓"); }
		return P.Type.ToString();
	}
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
	MapSide = FMath::Max(320.f, FMath::Min(Size.Y - TopBand - BottomBand, Size.X - 2.f * SideMin));
	MapPos = FVector2f((Size.X - MapSide) * 0.5f, TopBand + (Size.Y - TopBand - BottomBand - MapSide) * 0.5f);
}

bool UFPGFullMapWidget::InMap(const FVector2f& P) const
{
	return P.X >= MapPos.X && P.Y >= MapPos.Y && P.X <= MapPos.X + MapSide && P.Y <= MapPos.Y + MapSide;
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
	if (const UFPGHudWidget* H = Hud.Get())
	{
		const FVector S = H->GetMinimapSelf();
		B += FVector2D(S.X, S.Y);
		for (const FFPGMinimapMark& Mk : H->GetMinimapMarks()) { B += FVector2D(Mk.World.X, Mk.World.Y); }
	}
	if (!B.bIsValid) { B = FBox2D(FVector2D(-200000.0), FVector2D(200000.0)); }
	B = B.ExpandBy(FMath::Max(B.GetExtent().GetMax() * 0.04, 40000.0));   // 가장자리 여유 · 최소 4 km 폭
	WorldMin = B.Min;
	WorldMax = B.Max;
	ViewCenter = B.GetCenter();
	const FVector2D Ext = B.GetSize();
	FitPxPerCm = MapSide / FMath::Max(Ext.X, Ext.Y);
	PxPerCm = FitPxPerCm;
	bFitted = true;
}

void UFPGFullMapWidget::ClampView()
{
	PxPerCm = FMath::Clamp(PxPerCm, FitPxPerCm * 0.8, FitPxPerCm * 12.0);
	ViewCenter.X = FMath::Clamp(ViewCenter.X, WorldMin.X, WorldMax.X);
	ViewCenter.Y = FMath::Clamp(ViewCenter.Y, WorldMin.Y, WorldMax.Y);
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
	if (!Now.Equals(Size, 0.5f) || !bFitted) { Layout(Now); FitView(); }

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

AActor* UFPGFullMapWidget::PickActorAt(const FVector2f& P) const
{
	const UFPGHudWidget* H = Hud.Get();
	if (!H) { return nullptr; }
	AActor* Best = nullptr;
	float BestD = 22.f;
	for (const FFPGMinimapMark& Mk : H->GetMinimapMarks())
	{
		if (Mk.Kind != FFPGMinimapMark::EKind::Ally && Mk.Kind != FFPGMinimapMark::EKind::Enemy) { continue; }
		const float D = (ToMap(Mk.World) - P).Size();
		if (D < BestD && Mk.Actor.IsValid()) { BestD = D; Best = Mk.Actor.Get(); }
	}
	return Best;
}

void UFPGFullMapWidget::SendAt(EFPGSignal Kind, const FVector2f& P)
{
	if (!OnRequestSignal || !InMap(P)) { return; }
	AActor* Target = PickActorAt(P);
	FVector W = ToWorld(P);
	// 고도 (docs/05 §5.4) — 가까운 POI 가 있으면 그 고도로 스냅, 없으면 내 현재 고도
	const APawn* Me = GetOwningPlayerPawn();
	W.Z = Me ? Me->GetActorLocation().Z : 0.0;
	if (const AFPGMapBlockout* Map = Blockout.Get())
	{
		TArray<AFPGMapBlockout::FPoiInfo> Pois;
		Map->GetPois(Pois);
		double BestD = 24.0 / PxPerCm;   // 지도에서 24px 안
		for (const AFPGMapBlockout::FPoiInfo& Pt : Pois)
		{
			const double D = FVector::Dist2D(Pt.Center, W);
			if (D < BestD) { BestD = D; W = Pt.Center; }
		}
	}
	OnRequestSignal(Kind, W, Target);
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

	PaintBackground(Geo, Out, ++Layer);
	Layer += 2;

	// 지도 안쪽만 그리도록 자름
	const FVector2f AbsTL = FVector2f(Geo.LocalToAbsolute(FVector2D(MapPos)));
	const FVector2f AbsBR = FVector2f(Geo.LocalToAbsolute(FVector2D(MapPos + FVector2f(MapSide, MapSide))));
	Out.PushClip(FSlateClippingZone(FSlateRect(AbsTL.X, AbsTL.Y, AbsBR.X, AbsBR.Y)));
	PaintTerrain(Geo, Out, Layer);   Layer += 3;
	PaintRadar(Geo, Out, Layer);     Layer += 2;
	PaintMarks(Geo, Out, Layer);     Layer += 6;
	Out.PopClip();

	PaintPanels(Geo, Out, Layer);
	return Layer + 10;
}

void UFPGFullMapWidget::PaintBackground(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const
{
	const AFPGMapBlockout* Map = Blockout.Get();
	const bool bSpace = Map && Map->IsSpaceMap();
	const FLinearColor Deep = bSpace ? Hex(TEXT("05030F"), 0.82f) : Hex(TEXT("061222"), 0.80f);
	const FLinearColor Thin = bSpace ? Hex(TEXT("05030F"), 0.28f) : Hex(TEXT("061222"), 0.26f);

	// docs/03 C-4 — 화면 중앙 30% 는 옅게 (전방 시야 유지). 지도 사각형에서 그 구멍만 빼고 진하게 칠합니다.
	const FVector2f HoleSize = Size * 0.3f;
	const FVector2f HoleTL = (Size - HoleSize) * 0.5f;
	const float L = MapPos.X, T = MapPos.Y, R = MapPos.X + MapSide, B = MapPos.Y + MapSide;
	const float HL = FMath::Clamp(HoleTL.X, L, R), HR = FMath::Clamp(HoleTL.X + HoleSize.X, L, R);
	const float HT = FMath::Clamp(HoleTL.Y, T, B), HB = FMath::Clamp(HoleTL.Y + HoleSize.Y, T, B);
	Box(Out, Layer, Geo, FVector2f(L, T), FVector2f(MapSide, HT - T), Deep);
	Box(Out, Layer, Geo, FVector2f(L, HB), FVector2f(MapSide, B - HB), Deep);
	Box(Out, Layer, Geo, FVector2f(L, HT), FVector2f(HL - L, HB - HT), Deep);
	Box(Out, Layer, Geo, FVector2f(HR, HT), FVector2f(R - HR, HB - HT), Deep);
	Box(Out, Layer, Geo, FVector2f(HL, HT), FVector2f(HR - HL, HB - HT), Thin);
	Poly(Out, Layer + 1, Geo, { FVector2f(L, T), FVector2f(R, T), FVector2f(R, B), FVector2f(L, B), FVector2f(L, T) }, Hex(TEXT("FFFFFF"), 0.3f), 2.f);
}

void UFPGFullMapWidget::PaintTerrain(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const
{
	// 격자 — 칸이 70px 이상 되는 가장 작은 단위
	static const double Steps[] = { 50000.0, 100000.0, 200000.0, 500000.0, 1000000.0, 2000000.0, 5000000.0 };
	double Step = Steps[UE_ARRAY_COUNT(Steps) - 1];
	for (const double S : Steps) { if (S * PxPerCm >= 70.0) { Step = S; break; } }
	const FVector TL = ToWorld(MapPos), BR = ToWorld(MapPos + FVector2f(MapSide, MapSide));
	const FLinearColor GridC = Hex(TEXT("FFFFFF"), 0.07f);
	for (double X = FMath::FloorToDouble(BR.X / Step) * Step; X <= TL.X; X += Step)
	{
		const float Y = ToMap(FVector(X, 0, 0)).Y;
		Line(Out, Layer, Geo, FVector2f(MapPos.X, Y), FVector2f(MapPos.X + MapSide, Y), GridC, 1.f);
	}
	for (double Yw = FMath::FloorToDouble(TL.Y / Step) * Step; Yw <= BR.Y; Yw += Step)
	{
		const float X = ToMap(FVector(0, Yw, 0)).X;
		Line(Out, Layer, Geo, FVector2f(X, MapPos.Y), FVector2f(X, MapPos.Y + MapSide), GridC, 1.f);
	}

	const AFPGMapBlockout* Map = Blockout.Get();
	if (!Map) { return; }

	// 공역 경계
	FVector BC; double BRad = 0.0;
	if (Map->GetBoundary(BC, BRad))
	{
		Circle(Out, Layer + 1, Geo, ToMap(BC), float(BRad * PxPerCm), Boost(), 2.5f, 96);
	}

	// 경로 (레이스 코스·하늘길)
	TArray<TArray<FVector>> Routes;
	Map->GetRoutePaths(Routes);
	for (const TArray<FVector>& Path : Routes)
	{
		TArray<FVector2f> Pts;
		for (const FVector& P : Path) { Pts.Add(ToMap(P)); }
		Poly(Out, Layer + 1, Geo, MoveTemp(Pts), Hex(TEXT("BFD8EE"), 0.35f), 2.f);
	}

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
	const FLinearColor C = D->GetTeamColor(MyTeam);
	for (const AFPGTeamMatchDirector::FMember& Mb : D->GetMembers())
	{
		const AFPGAircraftPawn* P = Mb.Pawn.Get();
		if (!P || !Mb.bAlive || Mb.Team != MyTeam || Mb.DetectRangeCm >= 999999.f) { continue; }
		const FVector2f Ctr = ToMap(P->GetActorLocation());
		const float R = float(Mb.DetectRangeCm * PxPerCm);
		FPGSignalPaint::Disc(Out, Layer, Geo, Ctr, R, FLinearColor(C.R, C.G, C.B, 0.06f));
		Circle(Out, Layer + 1, Geo, Ctr, R, FLinearColor(C.R, C.G, C.B, 0.35f), 1.5f, 72);
	}
}

void UFPGFullMapWidget::PaintMarks(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const
{
	const UFPGHudWidget* H = Hud.Get();
	if (!H) { return; }
	const FVector2f Ctr = MapCenterPx();
	const float Half = MapSide * 0.5f - 14.f;
	auto ClampEdge = [&](FVector2f P, bool& bEdge)
	{
		const FVector2f D = P - Ctr;
		const float K = FMath::Max(FMath::Abs(D.X), FMath::Abs(D.Y)) / Half;
		bEdge = K > 1.f;
		return bEdge ? Ctr + D / K : P;
	};

	for (const FFPGMinimapMark& Mk : H->GetMinimapMarks())
	{
		bool bEdge = false;
		const FVector2f C = ClampEdge(ToMap(Mk.World), bEdge);
		switch (Mk.Kind)
		{
		case FFPGMinimapMark::EKind::Base:
		case FFPGMinimapMark::EKind::TargetBase:
		{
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
			auto B = [&](float X, float Y) { return C + Rotate(FVector2f(X, Y), Mk.YawDeg); };
			const float S = bAlly ? 1.1f : 1.f;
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
			Text(Out, Layer + 4, Geo, S.SenderName, C + FVector2f(0.f, -22.f), Font(20.f, "Bold"), FLinearColor(S.Color.R, S.Color.G, S.Color.B, Fade), 0.5f, 1.f);
		}
	}

	// 나 — 기수 방향 화살표
	const FVector Self = H->GetMinimapSelf();
	bool bEdge = false;
	const FVector2f C = ClampEdge(ToMap(Self), bEdge);
	const float Yaw = H->GetHeadingDeg();
	auto A = [&](float X, float Y) { return C + Rotate(FVector2f(X, Y), Yaw); };
	const FLinearColor SelfCol = H->GetMinimapSelfColor().A > 0.f ? H->GetMinimapSelfColor() : Ink();
	FPGSignalPaint::Disc(Out, Layer + 4, Geo, C, 20.f, Hex(TEXT("000814"), 0.45f));
	Poly(Out, Layer + 5, Geo, { A(0, -18), A(13, 13), A(0, 7), A(-13, 13), A(0, -18) }, SelfCol, 3.5f);
	Text(Out, Layer + 5, Geo, TEXT("나"), C + FVector2f(0.f, 22.f), Font(20.f, "Bold"), Ink(), 0.5f, 0.f);
}

void UFPGFullMapWidget::PaintPanels(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const
{
	const UFPGHudWidget* H = Hud.Get();
	const AFPGMapBlockout* Map = Blockout.Get();
	static const FSlateBrush Plate_ = RoundedBrush(Hex(TEXT("061222"), 0.94f), 14.f, Hex(TEXT("FFFFFF"), 0.16f), 1.f);   // 아래 비행 HUD 가 비치지 않게
	static const FSlateBrush HelpPlate_ = RoundedBrush(Hex(TEXT("061222"), 0.94f), 10.f);

	// ── 제목 ──
	const FString MapTitle = Map ? FPGUi::MapName(Map->GetMapId()).ToString() : FString(TEXT("—"));
	Text(Out, Layer, Geo, TEXT("MAP"), FVector2f(MapPos.X, TopBand - 40.f), Numeric(30.f), Select(), 0.f, 0.5f);
	Text(Out, Layer, Geo, MapTitle, FVector2f(MapPos.X + 92.f, TopBand - 40.f), Font(28.f, "Bold"), Ink(), 0.f, 0.5f);
	Text(Out, Layer, Geo, FString::Printf(TEXT("×%.1f"), PxPerCm / FMath::Max(FitPxPerCm, 1e-9)),
		FVector2f(MapPos.X + MapSide, TopBand - 40.f), Numeric(22.f), InkSub(), 1.f, 0.5f);

	// ── 도움말 (아래 부스트 막대와 겹치지 않게 어두운 띠 위에) ──
	{
		const FVector2f HelpC(Size.X * 0.5f, MapPos.Y + MapSide + 34.f);
		RoundBox(Out, Layer, Geo, HelpC - FVector2f(FMath::Min(MapSide, Size.X) * 0.5f, 20.f), FVector2f(FMath::Min(MapSide, Size.X), 40.f), HelpPlate_);
	}
	Text(Out, Layer + 1, Geo, TEXT("우클릭  핑     우클릭 길게 · G 홀드  신호 휠     휠  확대     왼쪽 드래그  이동     M · Esc  닫기"),
		FVector2f(Size.X * 0.5f, MapPos.Y + MapSide + 34.f), Font(20.f), InkSub(), 0.5f, 0.5f);

	// ── 축척 막대 (지도 좌하단) ──
	{
		static const double Bars[] = { 10000.0, 20000.0, 50000.0, 100000.0, 200000.0, 500000.0, 1000000.0, 2000000.0 };
		double Len = Bars[0];
		for (const double B : Bars) { if (B * PxPerCm <= 160.0) { Len = B; } }
		const FVector2f P0 = MapPos + FVector2f(18.f, MapSide - 22.f);
		const float W = float(Len * PxPerCm);
		Line(Out, Layer, Geo, P0, P0 + FVector2f(W, 0.f), Ink(), 2.f);
		Line(Out, Layer, Geo, P0 + FVector2f(0.f, -6.f), P0 + FVector2f(0.f, 2.f), Ink(), 2.f);
		Line(Out, Layer, Geo, P0 + FVector2f(W, -6.f), P0 + FVector2f(W, 2.f), Ink(), 2.f);
		Text(Out, Layer, Geo, Meters(Len), P0 + FVector2f(W + 8.f, 0.f), Numeric(17.f), Ink(), 0.f, 0.5f);
		// 북쪽 표시
		const FVector2f N = MapPos + FVector2f(MapSide - 26.f, 30.f);
		Poly(Out, Layer, Geo, { N + FVector2f(0, -14), N + FVector2f(8, 8), N + FVector2f(0, 3), N + FVector2f(-8, 8), N + FVector2f(0, -14) }, Ink(), 2.f);
		Text(Out, Layer, Geo, TEXT("N"), N + FVector2f(0.f, 14.f), Numeric(18.f), Ink(), 0.5f, 0.f);
	}

	// ── 커서 지점까지 거리 ──
	if (H && InMap(Mouse) && !bWheelOpen)
	{
		const FVector W = ToWorld(Mouse);
		const FVector S = H->GetMinimapSelf();
		Text(Out, Layer, Geo, Meters(FVector::Dist2D(W, S)), Mouse + FVector2f(16.f, 16.f), Numeric(18.f), InkSub(), 0.f, 0.f);
	}

	// ── 왼쪽: 아군 목록 (docs/05 §5.4) ──
	const float PanelW = FMath::Min(320.f, MapPos.X - Edge - 24.f);
	if (PanelW > 180.f)
	{
		TArray<TTuple<FString, float, bool, FLinearColor>> Rows;   // 이름 · HP 비율 · 살아 있음 · 색
		if (const AFPGTeamMatchDirector* D = AFPGTeamMatchDirector::Get(GetWorld()))
		{
			for (const AFPGTeamMatchDirector::FMember& Mb : D->GetMembers())
			{
				if (Mb.Team != D->GetPlayerTeam()) { continue; }
				const AFPGAircraftPawn* P = Mb.Pawn.Get();
				const float Hp = (P && P->GetHealth()) ? P->GetHealth()->GetHealthRatio() : 0.f;
				Rows.Emplace(Mb.bPlayer ? FString::Printf(TEXT("%s (나)"), *Mb.Name) : Mb.Name, Hp, Mb.bAlive, D->GetTeamColor(Mb.Team));
			}
		}
		else if (H)
		{
			for (const FFPGMinimapMark& Mk : H->GetMinimapMarks())
			{
				if (Mk.Kind != FFPGMinimapMark::EKind::Ally || Mk.Label.IsEmpty()) { continue; }
				const AFPGAircraftPawn* P = Cast<AFPGAircraftPawn>(Mk.Actor.Get());
				Rows.Emplace(Mk.Label, (P && P->GetHealth()) ? P->GetHealth()->GetHealthRatio() : 1.f, true, Mk.Color);
			}
		}
		if (Rows.Num() > 0)
		{
			const FVector2f P0(MapPos.X - 24.f - PanelW, MapPos.Y);
			const float RowH = 46.f;
			RoundBox(Out, Layer, Geo, P0, FVector2f(PanelW, 64.f + RowH * Rows.Num()), Plate_);
			Text(Out, Layer + 1, Geo, TEXT("아군"), P0 + FVector2f(20.f, 30.f), Font(22.f, "Bold"), InkSub(), 0.f, 0.5f);
			for (int32 i = 0; i < Rows.Num(); ++i)
			{
				const FVector2f R0 = P0 + FVector2f(20.f, 60.f + RowH * i);
				const bool bAlive = Rows[i].Get<2>();
				const FLinearColor Col = Rows[i].Get<3>();
				Box(Out, Layer + 1, Geo, R0 + FVector2f(0.f, 6.f), FVector2f(8.f, 8.f), bAlive ? Col : Hex(TEXT("8A96A8")));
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

	// ── 오른쪽: 신호 범례 ──
	const float RightX = MapPos.X + MapSide + 24.f;
	const float RightW = FMath::Min(320.f, Size.X - RightX - Edge);
	if (RightW > 180.f)
	{
		const FVector2f P0(RightX, MapPos.Y);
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

	// ── 신호 휠 ──
	if (bWheelOpen)
	{
		const FLinearColor Mine = (H && H->GetMinimapSelfColor().A > 0.f) ? H->GetMinimapSelfColor() : Select();
		FPGSignalPaint::Wheel(Out, Layer + 4, Geo, WheelCenter, Mouse - WheelCenter, Mine, TEXT("취소"));
	}
}

#undef LOCTEXT_NAMESPACE
