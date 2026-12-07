#include "UI/FPGHudWidget.h"

#include "UI/FPGHudStyle.h"
#include "Combat/FPGHealthComponent.h"
#include "Flight/FPGAircraftPawn.h"
#include "Flight/FPGInputHandler.h"
#include "Flight/FlightMovementComponent.h"
#include "Gameplay/FPGItemRules.h"
#include "Gameplay/FPGLoadoutComponent.h"
#include "Gameplay/FPGMatchDirector.h"
#include "Gameplay/FPGMatchStats.h"
#include "Gameplay/FPGPickupField.h"
#include "Core/Services/FPGDataRegistry.h"
#include "Items/FPGItemPhotoBooth.h"
#include "Items/FPGItemVisuals.h"

#include "Blueprint/WidgetTree.h"
#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Components/BackgroundBlur.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ProgressBar.h"
#include "Components/SizeBox.h"
#include "Components/Spacer.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Framework/Application/SlateApplication.h"
#include "Fonts/FontMeasure.h"
#include "GameFramework/PlayerController.h"
#include "Rendering/DrawElements.h"

#define LOCTEXT_NAMESPACE "FPGHud"

using namespace FPGHud;

namespace
{
	using namespace FPGHud;

	/** 1 UU = 1 cm → u/s × 0.036 = km/h (D-16) */
	constexpr float UUPerSecToKmh = 0.036f;

	/** 화면 가장자리 여백 — 디자인 48px. */
	constexpr float EdgeMargin = 48.f;
	constexpr float AltPanelInnerWidth = 224.f;   // 고도·코인 패널 안쪽 폭 — 두 패널 가장자리를 맞춥니다

	// 미니맵·고도 테이프 (디자인 좌하단)
	constexpr float MinimapSize = 260.f;
	constexpr float TapeGap = 14.f;
	constexpr float TapeWidth = 64.f;
	constexpr float TapePxPerMeter = 0.5f;   // 50px = 100m

	// 인공수평선
	constexpr float PitchPxPerDeg = 8.f;      // 10° = 80px
	constexpr float RollArcRadius = 240.f;

	// 아이템 슬롯
	constexpr float SlotSize = 120.f;
	constexpr float SlotSizeSelected = 132.f;

	FSlateBrush RoundedBrush(const FLinearColor& Fill, float Radius,
		const FLinearColor& Outline = FLinearColor::Transparent, float OutlineWidth = 0.f)
	{
		FSlateRoundedBoxBrush Brush(Fill, Radius);
		Brush.OutlineSettings.Color = FSlateColor(Outline);
		Brush.OutlineSettings.Width = OutlineWidth;
		return Brush;
	}

	UTextBlock* MakeText(UWidgetTree* Tree, const FText& Text, const FSlateFontInfo& Font, const FLinearColor& Color)
	{
		UTextBlock* W = Tree->ConstructWidget<UTextBlock>();
		W->SetText(Text);
		W->SetFont(Font);
		W->SetColorAndOpacity(FSlateColor(Color));
		// 얕은 그림자 — 흰 구름·석양 위에서도 숫자 윤곽이 남습니다.
		W->SetShadowOffset(FVector2D(0.f, 1.5f));
		W->SetShadowColorAndOpacity(Hex(TEXT("000814"), 0.45f));
		return W;
	}

	USizeBox* Sized(UWidgetTree* Tree, UWidget* Content, float Width, float Height)
	{
		USizeBox* S = Tree->ConstructWidget<USizeBox>();
		if (Width > 0.f)  { S->SetWidthOverride(Width); }
		if (Height > 0.f) { S->SetHeightOverride(Height); }
		S->SetContent(Content);
		return S;
	}

	UBorder* MakePlate(UWidgetTree* Tree, UWidget* Content, const FMargin& Padding,
		const FLinearColor& Fill = Plate(), float Radius = 10.f,
		const FLinearColor& Outline = PlateEdge(), float OutlineWidth = 1.f)
	{
		UBorder* B = Tree->ConstructWidget<UBorder>();
		B->SetBrush(RoundedBrush(Fill, Radius, Outline, OutlineWidth));
		B->SetPadding(Padding);
		B->SetContent(Content);
		return B;
	}

	/**
	 * 유리 패널 (2026-12-02 HUD 다듬기) — 뒤 화면을 흐리게 깔고 판은 더 투명하게, 위쪽에 짧은 강조선.
	 * 고정 패널(고도·거리·속도)에만 씁니다. 켜고 끄는 패널은 흐림 상자만 남는 문제가 있어 MakePlate 그대로.
	 */
	UWidget* MakeGlassPlate(UWidgetTree* Tree, UWidget* Content, const FMargin& Padding, const FLinearColor& Accent, float Radius = 14.f)
	{
		UVerticalBox* V = Tree->ConstructWidget<UVerticalBox>();
		if (Accent.A > 0.f)
		{
			UImage* Bar = Tree->ConstructWidget<UImage>();
			Bar->SetBrush(RoundedBrush(Accent, 1.5f));
			UVerticalBoxSlot* BS = V->AddChildToVerticalBox(Sized(Tree, Bar, 36.f, 3.f));
			BS->SetHorizontalAlignment(HAlign_Left);
			BS->SetPadding(FMargin(0.f, 0.f, 0.f, 8.f));
		}
		V->AddChildToVerticalBox(Content);

		UBorder* B = Tree->ConstructWidget<UBorder>();
		B->SetBrush(RoundedBrush(Hex(TEXT("061222"), 0.38f), Radius, Hex(TEXT("FFFFFF"), 0.16f), 1.f));
		B->SetPadding(Padding);
		B->SetContent(V);

		UBackgroundBlur* Blur = Tree->ConstructWidget<UBackgroundBlur>();
		Blur->SetBlurStrength(6.f);
		Blur->SetCornerRadius(FVector4(Radius, Radius, Radius, Radius));
		Blur->SetPadding(FMargin(0.f));
		Blur->SetContent(B);
		return Blur;
	}

	/** 키캡 — 키보드/패드 표시. */
	UBorder* MakeKeycap(UWidgetTree* Tree, const FText& Label)
	{
		UTextBlock* T = MakeText(Tree, Label, Font(20.f, "Bold"), Ink());
		UBorder* B = MakePlate(Tree, T, FMargin(8.f, 1.f), Plate(), 6.f, Hex(TEXT("FFFFFF"), 0.8f), 1.5f);
		B->SetHorizontalAlignment(HAlign_Center);
		return B;
	}

	UProgressBar* MakeBar(UWidgetTree* Tree, const FLinearColor& Fill, float Radius)
	{
		UProgressBar* Bar = Tree->ConstructWidget<UProgressBar>();
		FProgressBarStyle Style;
		Style.SetBackgroundImage(RoundedBrush(PlateDeep(), Radius, Hex(TEXT("FFFFFF"), 0.22f), 1.f));
		Style.SetFillImage(RoundedBrush(FLinearColor::White, Radius));
		Style.SetMarqueeImage(FSlateNoResource());
		Bar->SetWidgetStyle(Style);
		Bar->SetFillColorAndOpacity(Fill);
		Bar->SetPercent(0.f);
		return Bar;
	}

	UCanvasPanelSlot* Place(UCanvasPanel* Canvas, UWidget* W, const FVector2D& Anchor, const FVector2D& Offset)
	{
		UCanvasPanelSlot* S = Canvas->AddChildToCanvas(W);
		S->SetAnchors(FAnchors(Anchor.X, Anchor.Y));
		S->SetAlignment(Anchor);
		S->SetPosition(Offset);
		S->SetAutoSize(true);
		return S;
	}

	FText KeyLabel(const FKey& Key)
	{
		return Key.GetDisplayName(false);
	}

	FText Km(double Km)
	{
		FNumberFormattingOptions Opt;
		Opt.MinimumFractionalDigits = 1;
		Opt.MaximumFractionalDigits = 1;
		return FText::Format(LOCTEXT("KmFmt", "{0} km"), FText::AsNumber(Km, &Opt));
	}

	// ── 페인트 도우미 ──────────────────────────────────────
	const FSlateBrush* WhiteBrush()
	{
		static const FSlateColorBrush Brush(FLinearColor::White);
		return &Brush;
	}

	FPaintGeometry PaintAt(const FGeometry& Geo, const FVector2f& Pos, const FVector2f& Size)
	{
		return Geo.ToPaintGeometry(Size, FSlateLayoutTransform(Pos));
	}

	void Line(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo,
		const FVector2f& A, const FVector2f& B, const FLinearColor& Color, float Thickness)
	{
		TArray<FVector2f> Pts = { A, B };
		FSlateDrawElement::MakeLines(Out, Layer, Geo.ToPaintGeometry(), MoveTemp(Pts),
			ESlateDrawEffect::None, Color, true, Thickness);
	}

	void Poly(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo,
		TArray<FVector2f> Pts, const FLinearColor& Color, float Thickness)
	{
		FSlateDrawElement::MakeLines(Out, Layer, Geo.ToPaintGeometry(), MoveTemp(Pts),
			ESlateDrawEffect::None, Color, true, Thickness);
	}

	void Circle(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo,
		const FVector2f& C, float R, const FLinearColor& Color, float Thickness, int32 Segments = 48)
	{
		TArray<FVector2f> Pts;
		Pts.Reserve(Segments + 1);
		for (int32 i = 0; i <= Segments; ++i)
		{
			const float A = 2.f * PI * i / Segments;
			Pts.Add(C + FVector2f(FMath::Cos(A), FMath::Sin(A)) * R);
		}
		Poly(Out, Layer, Geo, MoveTemp(Pts), Color, Thickness);
	}

	void Box(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo,
		const FVector2f& Pos, const FVector2f& Size, const FLinearColor& Color)
	{
		FSlateDrawElement::MakeBox(Out, Layer, PaintAt(Geo, Pos, Size), WhiteBrush(), ESlateDrawEffect::None, Color);
	}

	FVector2f MeasureText(const FString& Str, const FSlateFontInfo& FontInfo)
	{
		if (!FSlateApplication::IsInitialized()) { return FVector2f::ZeroVector; }
		const TSharedRef<FSlateFontMeasure> Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
		return FVector2f(Measure->Measure(Str, FontInfo));
	}

	void Text(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo, const FString& Str,
		const FVector2f& Pos, const FSlateFontInfo& FontInfo, const FLinearColor& Color, float AlignX = 0.f, float AlignY = 0.f)
	{
		const FVector2f Size = MeasureText(Str, FontInfo);
		const FVector2f TopLeft = Pos - FVector2f(Size.X * AlignX, Size.Y * AlignY);
		FSlateDrawElement::MakeText(Out, Layer, PaintAt(Geo, TopLeft, Size + FVector2f(4.f, 4.f)), Str, FontInfo,
			ESlateDrawEffect::None, Color);
	}

	/** 화면 좌표(y 아래) 기준 회전. Deg 양수 = 시계 방향. */
	FVector2f Rotate(const FVector2f& V, float Deg)
	{
		const float R = FMath::DegreesToRadians(Deg);
		const float C = FMath::Cos(R), S = FMath::Sin(R);
		return FVector2f(V.X * C - V.Y * S, V.X * S + V.Y * C);
	}
}

// ─────────────────────────────────────────────────────────────
// 트리 구성
// ─────────────────────────────────────────────────────────────

TSharedRef<SWidget> UFPGHudWidget::RebuildWidget()
{
	// 블루프린트 없이 C++ 로만 만든 UserWidget 은 트리가 비어 있습니다.
	// Super::RebuildWidget 이 RootWidget 을 감싸기 전에 채워 둡니다.
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		BuildTree();
	}
	return Super::RebuildWidget();
}

void UFPGHudWidget::BuildTree()
{
	UWidgetTree* T = WidgetTree;
	const FFPGKeyBindings Keys;

	UCanvasPanel* Root = T->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("HudRoot"));
	T->RootWidget = Root;

	// ── 좌상단: 고도 ─────────────────────────────────────
	{
		UVerticalBox* V = T->ConstructWidget<UVerticalBox>();
		V->AddChildToVerticalBox(MakeText(T, LOCTEXT("Altitude", "고도"), Font(20.f, "Medium"), InkSub()));

		UHorizontalBox* Row = T->ConstructWidget<UHorizontalBox>();
		AltitudeText = MakeText(T, FText::AsNumber(0), Numeric(64.f), Ink());
		Row->AddChildToHorizontalBox(AltitudeText)->SetVerticalAlignment(VAlign_Bottom);
		UHorizontalBoxSlot* Unit = Row->AddChildToHorizontalBox(MakeText(T, LOCTEXT("M", "m"), Numeric(26.f), InkSub()));
		Unit->SetVerticalAlignment(VAlign_Bottom);
		Unit->SetPadding(FMargin(8.f, 0.f, 0.f, 8.f));
		V->AddChildToVerticalBox(Row);

		ClimbText = MakeText(T, FText::GetEmpty(), Font(20.f), Climb());
		V->AddChildToVerticalBox(ClimbText);

		USizeBox* MinW = T->ConstructWidget<USizeBox>();
		MinW->SetWidthOverride(AltPanelInnerWidth);
		MinW->SetContent(V);
		Place(Root, MakeGlassPlate(T, MinW, FMargin(20.f, 14.f, 20.f, 12.f), Climb()), FVector2D(0, 0), FVector2D(EdgeMargin, 40.f));
	}

	// ── 상단 중앙: 비행 거리 / 최고 기록 ─────────────────
	{
		UVerticalBox* V = T->ConstructWidget<UVerticalBox>();
		UHorizontalBox* Cols = T->ConstructWidget<UHorizontalBox>();

		UVerticalBox* Left = T->ConstructWidget<UVerticalBox>();
		Left->AddChildToVerticalBox(MakeText(T, LOCTEXT("Distance", "비행 거리"), Font(20.f, "Medium"), InkSub()));
		DistanceText = MakeText(T, Km(0.0), Numeric(44.f), Ink());
		Left->AddChildToVerticalBox(DistanceText);
		Cols->AddChildToHorizontalBox(Left)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));

		UVerticalBox* Right = T->ConstructWidget<UVerticalBox>();
		Right->AddChildToVerticalBox(MakeText(T, LOCTEXT("Best", "최고 기록"), Font(20.f, "Medium"), InkSub()))
			->SetHorizontalAlignment(HAlign_Right);
		BestText = MakeText(T, LOCTEXT("NoRecord", "—"), Numeric(44.f), Record());
		Right->AddChildToVerticalBox(BestText)->SetHorizontalAlignment(HAlign_Right);
		Cols->AddChildToHorizontalBox(Right)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));

		V->AddChildToVerticalBox(Cols);
		RecordBar = MakeBar(T, Record(), 3.f);
		V->AddChildToVerticalBox(Sized(T, RecordBar, 0.f, 6.f))->SetPadding(FMargin(0.f, 10.f, 0.f, 0.f));

		DistancePanel = Sized(T, MakeGlassPlate(T, V, FMargin(24.f, 14.f, 24.f, 16.f), Record()), 440.f, 0.f);
		DistancePanel->SetVisibility(bDistancePanelHidden ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
		Place(Root, DistancePanel, FVector2D(0.5, 0), FVector2D(0.f, 40.f));
	}

	// ── 우상단: 일시정지 힌트 ────────────────────────────
	{
		UHorizontalBox* H = T->ConstructWidget<UHorizontalBox>();
		H->AddChildToHorizontalBox(MakeKeycap(T, KeyLabel(EKeys::Escape)))->SetVerticalAlignment(VAlign_Center);
		UHorizontalBoxSlot* S = H->AddChildToHorizontalBox(MakeText(T, LOCTEXT("Pause", "일시정지"), Font(20.f), Hex(TEXT("DCEAF7"))));
		S->SetPadding(FMargin(10.f, 0.f, 0.f, 0.f));
		S->SetVerticalAlignment(VAlign_Center);
		Place(Root, MakeGlassPlate(T, H, FMargin(16.f, 10.f), FLinearColor::Transparent, 10.f),
			FVector2D(1, 0), FVector2D(-EdgeMargin, 40.f));
	}

	// ── 우하단: 속도 ─────────────────────────────────────
	{
		UVerticalBox* V = T->ConstructWidget<UVerticalBox>();
		V->AddChildToVerticalBox(MakeText(T, LOCTEXT("Speed", "속도"), Font(20.f, "Medium"), InkSub()))
			->SetHorizontalAlignment(HAlign_Right);

		UHorizontalBox* Row = T->ConstructWidget<UHorizontalBox>();
		SpeedText = MakeText(T, FText::AsNumber(0), Numeric(80.f), Ink());
		Row->AddChildToHorizontalBox(SpeedText)->SetVerticalAlignment(VAlign_Bottom);
		UHorizontalBoxSlot* Unit = Row->AddChildToHorizontalBox(MakeText(T, LOCTEXT("Kmh", "km/h"), Numeric(26.f), InkSub()));
		Unit->SetVerticalAlignment(VAlign_Bottom);
		Unit->SetPadding(FMargin(8.f, 0.f, 0.f, 10.f));
		V->AddChildToVerticalBox(Row)->SetHorizontalAlignment(HAlign_Right);

		UHorizontalBox* Fire = T->ConstructWidget<UHorizontalBox>();
		Fire->AddChildToHorizontalBox(MakeKeycap(T, KeyLabel(Keys.Fire)));
		UHorizontalBoxSlot* FS = Fire->AddChildToHorizontalBox(MakeText(T, LOCTEXT("Fire", "발사"), Font(20.f), Hex(TEXT("DCEAF7"))));
		FS->SetPadding(FMargin(8.f, 0.f, 0.f, 0.f));
		FS->SetVerticalAlignment(VAlign_Center);
		V->AddChildToVerticalBox(Fire)->SetHorizontalAlignment(HAlign_Right);

		USizeBox* MinW = T->ConstructWidget<USizeBox>();
		MinW->SetMinDesiredWidth(240.f);
		MinW->SetContent(V);
		UWidget* SpeedPlate = MakeGlassPlate(T, MinW, FMargin(24.f, 14.f, 24.f, 14.f), Boost());
		Place(Root, SpeedPlate, FVector2D(1, 1), FVector2D(-EdgeMargin, -EdgeMargin));
	}

	// ── 하단 중앙: 아이템 슬롯 · HP · 부스트 ─────────────
	{
		UVerticalBox* V = T->ConstructWidget<UVerticalBox>();

		// 슬롯 줄
		UHorizontalBox* SlotRow = T->ConstructWidget<UHorizontalBox>();
		{
			UVerticalBox* Cycle = T->ConstructWidget<UVerticalBox>();
			Cycle->AddChildToVerticalBox(MakeKeycap(T, KeyLabel(Keys.CycleItem)))->SetHorizontalAlignment(HAlign_Center);
			Cycle->AddChildToVerticalBox(MakeText(T, LOCTEXT("Cycle", "순환"), Font(20.f), Hex(TEXT("DCEAF7"))))
				->SetHorizontalAlignment(HAlign_Center);
			UHorizontalBoxSlot* CS = SlotRow->AddChildToHorizontalBox(Cycle);
			CS->SetVerticalAlignment(VAlign_Bottom);
			CS->SetPadding(FMargin(0.f, 0.f, 16.f, 0.f));
		}
		for (int32 i = 0; i < NumSlots; ++i)
		{
			UOverlay* O = T->ConstructWidget<UOverlay>();

			// 아이템 썸네일 (게임 안 사진 부스 렌더) — 슬롯 위쪽
			UImage* Icon = T->ConstructWidget<UImage>();
			Icon->SetVisibility(ESlateVisibility::Collapsed);
			UOverlaySlot* IcS = O->AddChildToOverlay(Icon);
			IcS->SetHorizontalAlignment(HAlign_Center);
			IcS->SetVerticalAlignment(VAlign_Top);
			IcS->SetPadding(FMargin(0.f, 6.f, 0.f, 0.f));

			// 등급 띠 — 하단 5px (색약 대응: 색 + 위치)
			UImage* GradeBar = T->ConstructWidget<UImage>();
			GradeBar->SetBrush(FSlateColorBrush(FLinearColor::White));
			GradeBar->SetDesiredSizeOverride(FVector2D(1.f, 5.f));
			GradeBar->SetVisibility(ESlateVisibility::Collapsed);
			UOverlaySlot* GbS = O->AddChildToOverlay(GradeBar);
			GbS->SetHorizontalAlignment(HAlign_Fill);
			GbS->SetVerticalAlignment(VAlign_Bottom);
			GbS->SetPadding(FMargin(3.f, 0.f, 3.f, 2.f));

			// 쿨다운 음영 — 아래에서부터 남은 비율만큼
			USizeBox* Shade = T->ConstructWidget<USizeBox>();
			UBorder* ShadeFill = T->ConstructWidget<UBorder>();
			ShadeFill->SetBrush(RoundedBrush(PlateDeep(), 10.f));
			Shade->SetContent(ShadeFill);
			Shade->SetHeightOverride(0.f);
			UOverlaySlot* SS = O->AddChildToOverlay(Shade);
			SS->SetHorizontalAlignment(HAlign_Fill);
			SS->SetVerticalAlignment(VAlign_Bottom);

			UOverlaySlot* IdxS = O->AddChildToOverlay(MakeText(T, FText::AsNumber(i + 1), Font(20.f), Hex(TEXT("FFFFFF"), 0.6f)));
			IdxS->SetPadding(FMargin(8.f, 2.f));

			UTextBlock* Count = MakeText(T, FText::GetEmpty(), Font(20.f, "Bold"), Ink());
			UOverlaySlot* CntS = O->AddChildToOverlay(Count);
			CntS->SetHorizontalAlignment(HAlign_Right);
			CntS->SetPadding(FMargin(8.f, 2.f));

			UTextBlock* Name = MakeText(T, FText::GetEmpty(), Font(20.f, "Medium"), Ink());
			Name->SetJustification(ETextJustify::Center);
			Name->SetAutoWrapText(true);
			UOverlaySlot* NS = O->AddChildToOverlay(Name);
			NS->SetHorizontalAlignment(HAlign_Center);
			NS->SetVerticalAlignment(VAlign_Center);
			NS->SetPadding(FMargin(6.f, 24.f, 6.f, 6.f));

			UTextBlock* Cd = MakeText(T, FText::GetEmpty(), Numeric(28.f), Ink());
			UOverlaySlot* CdS = O->AddChildToOverlay(Cd);
			CdS->SetHorizontalAlignment(HAlign_Center);
			CdS->SetVerticalAlignment(VAlign_Center);

			UBorder* Frame = MakePlate(T, O, FMargin(0.f), Plate(), 12.f);
			USizeBox* Box = Sized(T, Frame, SlotSize, SlotSize);

			UHorizontalBoxSlot* BS = SlotRow->AddChildToHorizontalBox(Box);
			BS->SetVerticalAlignment(VAlign_Bottom);
			BS->SetPadding(FMargin(i == 0 ? 0.f : 10.f, 0.f, 0.f, 0.f));

			SlotBoxes.Add(Box);
			SlotBorders.Add(Frame);
			SlotNameTexts.Add(Name);
			SlotCountTexts.Add(Count);
			SlotCooldownTexts.Add(Cd);
			SlotCooldownShades.Add(Shade);
			SlotIcons.Add(Icon);
			SlotGradeBars.Add(GradeBar);
		}
		V->AddChildToVerticalBox(SlotRow)->SetHorizontalAlignment(HAlign_Center);

		SlotSelectedText = MakeText(T, FText::GetEmpty(), Font(20.f, "Bold"), Select());
		UVerticalBoxSlot* SelS = V->AddChildToVerticalBox(SlotSelectedText);
		SelS->SetHorizontalAlignment(HAlign_Center);
		SelS->SetPadding(FMargin(0.f, 6.f, 0.f, 0.f));

		// HP
		UHorizontalBox* HpHead = T->ConstructWidget<UHorizontalBox>();
		HpHead->AddChildToHorizontalBox(MakeText(T, LOCTEXT("HP", "HP"), Numeric(22.f), Ink()))->SetVerticalAlignment(VAlign_Bottom);
		HpStateText = MakeText(T, FText::GetEmpty(), Font(20.f, "Bold"), Climb());
		UHorizontalBoxSlot* StS = HpHead->AddChildToHorizontalBox(HpStateText);
		StS->SetPadding(FMargin(10.f, 0.f, 0.f, 0.f));
		StS->SetVerticalAlignment(VAlign_Bottom);
		HpHead->AddChildToHorizontalBox(T->ConstructWidget<USpacer>())->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		HpValueText = MakeText(T, FText::GetEmpty(), Numeric(26.f), Ink());
		HpHead->AddChildToHorizontalBox(HpValueText)->SetVerticalAlignment(VAlign_Bottom);
		V->AddChildToVerticalBox(HpHead)->SetPadding(FMargin(0.f, 10.f, 0.f, 6.f));

		UOverlay* HpOverlay = T->ConstructWidget<UOverlay>();
		HpBar = MakeBar(T, HpHealthy(), 4.f);
		{
			// 오버레이 슬롯 기본값은 VAlign_Top — 진행 바는 원하는 높이가 0이라 그대로 두면 사라집니다.
			UOverlaySlot* BarSlot = HpOverlay->AddChildToOverlay(HpBar);
			BarSlot->SetHorizontalAlignment(HAlign_Fill);
			BarSlot->SetVerticalAlignment(VAlign_Fill);
		}
		{
			// 30·60 경계 눈금 — docs/02 §2.5 기본값 기준의 시각 보조선입니다.
			// 실제 판정은 HealthComponent(DT_Health)가 합니다.
			UHorizontalBox* Ticks = T->ConstructWidget<UHorizontalBox>();
			auto AddGap = [&](float Weight)
			{
				FSlateChildSize Fill(ESlateSizeRule::Fill);
				Fill.Value = Weight;
				Ticks->AddChildToHorizontalBox(T->ConstructWidget<USpacer>())->SetSize(Fill);
			};
			auto AddTick = [&]()
			{
				UImage* Tick = T->ConstructWidget<UImage>();
				Tick->SetBrush(FSlateColorBrush(FLinearColor::White));
				Tick->SetColorAndOpacity(Hex(TEXT("061222"), 0.85f));
				Ticks->AddChildToHorizontalBox(Sized(T, Tick, 2.f, 0.f));
			};
			AddGap(30.f); AddTick(); AddGap(30.f); AddTick(); AddGap(40.f);
			UOverlaySlot* TS = HpOverlay->AddChildToOverlay(Ticks);
			TS->SetHorizontalAlignment(HAlign_Fill);
			TS->SetVerticalAlignment(VAlign_Fill);
		}
		V->AddChildToVerticalBox(Sized(T, HpOverlay, 0.f, 18.f));

		HpPenaltyText = MakeText(T, FText::GetEmpty(), Font(20.f), HpDamaged());
		V->AddChildToVerticalBox(HpPenaltyText)->SetPadding(FMargin(0.f, 6.f, 0.f, 0.f));

		// 부스트
		UHorizontalBox* BoostRow = T->ConstructWidget<UHorizontalBox>();
		BoostRow->AddChildToHorizontalBox(MakeKeycap(T, KeyLabel(Keys.Boost)))->SetVerticalAlignment(VAlign_Center);
		UHorizontalBoxSlot* BL = BoostRow->AddChildToHorizontalBox(MakeText(T, LOCTEXT("Boost", "부스트"), Font(20.f, "Medium"), Ink()));
		BL->SetPadding(FMargin(12.f, 0.f));
		BL->SetVerticalAlignment(VAlign_Center);
		BoostBar = MakeBar(T, Boost(), 5.f);
		UHorizontalBoxSlot* BB = BoostRow->AddChildToHorizontalBox(Sized(T, BoostBar, 0.f, 10.f));
		BB->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		BB->SetVerticalAlignment(VAlign_Center);
		BoostValueText = MakeText(T, FText::GetEmpty(), Numeric(22.f), Ink());
		UHorizontalBoxSlot* BV = BoostRow->AddChildToHorizontalBox(Sized(T, BoostValueText, 64.f, 0.f));
		BV->SetPadding(FMargin(12.f, 0.f, 0.f, 0.f));
		BV->SetVerticalAlignment(VAlign_Center);
		V->AddChildToVerticalBox(BoostRow)->SetPadding(FMargin(0.f, 12.f, 0.f, 0.f));

		Place(Root, Sized(T, V, 600.f, 0.f), FVector2D(0.5, 1), FVector2D(0.f, -EdgeMargin));
	}

	// ── 아이템전 (docs/06 §6.9) — 모두 화면 가장자리. 중앙 60% 는 비웁니다 (docs/09 §9.4) ──
	{
		// 좌상단 고도 아래: 코인 · 경기 정보
		UVerticalBox* V = T->ConstructWidget<UVerticalBox>();
		UHorizontalBox* Row = T->ConstructWidget<UHorizontalBox>();
		// 동전 아이콘 — 디자인 캔버스 "코인" 보드의 HUD 표기 (금색 원 + 밝은 테두리)
		CoinIcon = T->ConstructWidget<UImage>();
		CoinIcon->SetBrush(RoundedBrush(Hex(TEXT("FFC23D")), 13.f, Hex(TEXT("FFE39A")), 3.f));
		CoinIcon->SetDesiredSizeOverride(FVector2D(26.f, 26.f));
		UHorizontalBoxSlot* IcS = Row->AddChildToHorizontalBox(Sized(T, CoinIcon, 26.f, 26.f));
		IcS->SetVerticalAlignment(VAlign_Center);
		IcS->SetPadding(FMargin(0.f, 0.f, 10.f, 0.f));
		Row->AddChildToHorizontalBox(MakeText(T, LOCTEXT("Coin", "코인"), Font(20.f, "Medium"), InkSub()))->SetVerticalAlignment(VAlign_Center);
		CreditsText = MakeText(T, FText::GetEmpty(), Numeric(30.f), Select());
		Row->AddChildToHorizontalBox(CreditsText)->SetPadding(FMargin(12.f, 0.f, 0.f, 0.f));
		CoinGainText = MakeText(T, FText::GetEmpty(), Numeric(24.f), Hex(TEXT("FFE39A")));
		UHorizontalBoxSlot* GS = Row->AddChildToHorizontalBox(CoinGainText);
		GS->SetPadding(FMargin(8.f, 0.f, 0.f, 0.f));
		GS->SetVerticalAlignment(VAlign_Center);
		V->AddChildToVerticalBox(Row);
		MatchText = MakeText(T, FText::GetEmpty(), Font(20.f), InkSub());
		V->AddChildToVerticalBox(MatchText);
		USizeBox* CoinW = T->ConstructWidget<USizeBox>();
		CoinW->SetMinDesiredWidth(AltPanelInnerWidth);   // 고도 패널과 가장자리 맞춤, 긴 줄은 늘어남
		CoinW->SetContent(V);
		CreditsPlate = MakePlate(T, CoinW, FMargin(20.f, 10.f, 20.f, 10.f), Hex(TEXT("061222"), 0.5f), 14.f, Hex(TEXT("FFC23D"), 0.35f), 1.f);
		CreditsPlate->SetVisibility(ESlateVisibility::Collapsed);
		Place(Root, CreditsPlate, FVector2D(0, 0), FVector2D(EdgeMargin, 214.f));   // 고도 패널(높이 ~161) 아래 12px

		// 좌측: 내 알림 (획득·구매·사용)
		ToastText = MakeText(T, FText::GetEmpty(), Font(20.f, "Medium"), Ink());
		ToastPlate = MakePlate(T, ToastText, FMargin(16.f, 8.f), PlateDeep(), 12.f, Hex(TEXT("FFFFFF"), 0.12f), 1.f);
		ToastPlate->SetVisibility(ESlateVisibility::Collapsed);
		Place(Root, ToastPlate, FVector2D(0, 0), FVector2D(EdgeMargin, 318.f));

		// 우상단: 킬 피드
		KillFeedText = MakeText(T, FText::GetEmpty(), Font(20.f, "Medium"), Ink());
		KillFeedText->SetJustification(ETextJustify::Right);
		KillPlate = MakePlate(T, KillFeedText, FMargin(16.f, 8.f), PlateDeep(), 12.f, Hex(TEXT("FFFFFF"), 0.12f), 1.f);
		KillPlate->SetVisibility(ESlateVisibility::Collapsed);
		Place(Root, KillPlate, FVector2D(1, 0), FVector2D(-EdgeMargin, 104.f));

		// 상단 중앙: 피격 경고 (W1 락온 · W2 조준 · W3 범위) · 봉인 · 차폐
		WarnText = MakeText(T, FText::GetEmpty(), Font(26.f, "Bold"), Lock());
		WarnText->SetJustification(ETextJustify::Center);
		WarnPlate = MakePlate(T, WarnText, FMargin(20.f, 6.f), PlateDeep(), 8.f, Lock(), 2.f);
		WarnPlate->SetVisibility(ESlateVisibility::Collapsed);
		Place(Root, WarnPlate, FVector2D(0.5, 0), FVector2D(0.f, 160.f));

		// 우측 중앙: 무기점 · 정비소
		UVerticalBox* SV = T->ConstructWidget<UVerticalBox>();
		ShopTitle = MakeText(T, FText::GetEmpty(), Font(24.f, "Bold"), Ink());
		SV->AddChildToVerticalBox(ShopTitle)->SetPadding(FMargin(0.f, 0.f, 0.f, 6.f));
		for (int32 i = 0; i < 5; ++i)
		{
			UTextBlock* Line = MakeText(T, FText::GetEmpty(), Font(20.f, "Medium"), Ink());
			SV->AddChildToVerticalBox(Line)->SetPadding(FMargin(0.f, 2.f));
			ShopLines.Add(Line);
		}
		ShopPlate = MakePlate(T, SV, FMargin(20.f, 14.f), PlateDeep(), 12.f, Poi(), 2.f);
		ShopPlate->SetVisibility(ESlateVisibility::Collapsed);
		Place(Root, Sized(T, ShopPlate, 380.f, 0.f), FVector2D(1, 0.5), FVector2D(-EdgeMargin, -40.f));
	}

	RefreshSlots();
}

// ─────────────────────────────────────────────────────────────
// 외부 API
// ─────────────────────────────────────────────────────────────

void UFPGHudWidget::SetItemSlots(const TArray<FFPGHudSlotView>& InSlots, int32 InSelectedIndex)
{
	Slots = InSlots;
	SelectedSlot = InSelectedIndex;
	RefreshSlots();
}

void UFPGHudWidget::SetLockOn(bool bInLocked, float InDistanceMeters)
{
	bLockOn = bInLocked;
	LockDistanceM = InDistanceMeters;
}

void UFPGHudWidget::SetBestRecordKm(float InBestKm)
{
	BestKm = InBestKm;
}

void UFPGHudWidget::SetDistancePanelVisible(bool bVisible)
{
	bDistancePanelHidden = !bVisible;
	if (DistancePanel) { DistancePanel->SetVisibility(bVisible ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed); }
}

void UFPGHudWidget::ResetDistance()
{
	DistanceCm = 0.0;
	TrackedPawn.Reset();
}

void UFPGHudWidget::RefreshSlots()
{
	if (SlotBorders.Num() != NumSlots) { return; }

	FText SelectedName;
	for (int32 i = 0; i < NumSlots; ++i)
	{
		const FFPGHudSlotView View = Slots.IsValidIndex(i) ? Slots[i] : FFPGHudSlotView();
		const bool bSelected = (i == SelectedSlot) && !View.bEmpty;
		const bool bCooling = !View.bEmpty && View.CooldownRatio > 0.f;
		const float Size = bSelected ? SlotSizeSelected : SlotSize;

		SlotBoxes[i]->SetWidthOverride(Size);
		SlotBoxes[i]->SetHeightOverride(Size);

		// 썸네일이 있으면 이름은 아래로 내리고 작게 둡니다.
		UTexture* IconTex = View.bEmpty ? nullptr : View.Icon.Get();
		if (SlotIcons.IsValidIndex(i))
		{
			if (IconTex)
			{
				const float W = Size - 12.f;
				SlotIcons[i]->SetBrushResourceObject(IconTex);
				SlotIcons[i]->SetDesiredSizeOverride(FVector2D(W, W * 0.7f));
				SlotIcons[i]->SetColorAndOpacity(bCooling ? FLinearColor(0.55f, 0.55f, 0.55f, 0.75f) : FLinearColor::White);
				SlotIcons[i]->SetVisibility(ESlateVisibility::HitTestInvisible);
			}
			else
			{
				SlotIcons[i]->SetVisibility(ESlateVisibility::Collapsed);
			}
		}
		if (SlotGradeBars.IsValidIndex(i))
		{
			const bool bBar = !View.bEmpty && View.GradeColor.A > 0.f;
			SlotGradeBars[i]->SetColorAndOpacity(View.GradeColor);
			SlotGradeBars[i]->SetVisibility(bBar ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		}
		if (UOverlaySlot* NameSlot = Cast<UOverlaySlot>(SlotNameTexts[i]->Slot))
		{
			NameSlot->SetVerticalAlignment(IconTex ? VAlign_Bottom : VAlign_Center);
			NameSlot->SetPadding(IconTex ? FMargin(4.f, 0.f, 4.f, 9.f) : FMargin(6.f, 24.f, 6.f, 6.f));
		}
		SlotNameTexts[i]->SetAutoWrapText(!IconTex);
		SlotNameTexts[i]->SetShadowOffset(FVector2D(0.f, 1.f));
		SlotNameTexts[i]->SetShadowColorAndOpacity(FLinearColor(0.f, 0.f, 0.f, IconTex ? 0.9f : 0.f));

		if (View.bEmpty)
		{
			SlotBorders[i]->SetBrush(RoundedBrush(Hex(TEXT("061222"), 0.22f), 12.f, Hex(TEXT("FFFFFF"), 0.18f), 1.f));
			SlotNameTexts[i]->SetText(LOCTEXT("EmptySlot", "비어 있음"));
			SlotNameTexts[i]->SetColorAndOpacity(FSlateColor(Hex(TEXT("FFFFFF"), 0.65f)));
			SlotCountTexts[i]->SetText(FText::GetEmpty());
		}
		else
		{
			SlotBorders[i]->SetBrush(bSelected
				? RoundedBrush(PlateDeep(), 12.f, Select(), 3.f)
				: RoundedBrush(Hex(TEXT("061222"), 0.5f), 12.f, Hex(TEXT("FFFFFF"), 0.2f), 1.f));
			SlotNameTexts[i]->SetText(View.Name);
			SlotNameTexts[i]->SetColorAndOpacity(FSlateColor(bCooling ? Hex(TEXT("FFFFFF"), 0.6f) : Ink()));
			SlotCountTexts[i]->SetText(View.Count < 0 ? FText::FromString(TEXT("∞")) : FText::AsNumber(View.Count));
			SlotCountTexts[i]->SetColorAndOpacity(FSlateColor(bSelected ? Select() : Ink()));
		}

		SlotCooldownShades[i]->SetHeightOverride(bCooling ? Size * FMath::Clamp(View.CooldownRatio, 0.f, 1.f) : 0.f);
		SlotCooldownTexts[i]->SetText(bCooling
			? FText::Format(LOCTEXT("CdFmt", "{0}s"), FText::AsNumber(FMath::RoundToFloat(View.CooldownSeconds * 10.f) / 10.f))
			: FText::GetEmpty());

		if (bSelected) { SelectedName = View.Name; }
	}
	SlotSelectedText->SetText(SelectedName);
}

// ─────────────────────────────────────────────────────────────
// 매 프레임 갱신
// ─────────────────────────────────────────────────────────────

UFlightMovementComponent* UFPGHudWidget::GetMovement() const
{
	const AFPGAircraftPawn* Aircraft = Cast<AFPGAircraftPawn>(GetOwningPlayerPawn());
	return Aircraft ? Aircraft->GetFlightMovement() : nullptr;
}

UFPGHealthComponent* UFPGHudWidget::GetHealthComp() const
{
	const AFPGAircraftPawn* Aircraft = Cast<AFPGAircraftPawn>(GetOwningPlayerPawn());
	return Aircraft ? Aircraft->GetHealth() : nullptr;
}

void UFPGHudWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	PaintTime += InDeltaTime;

	const UFlightMovementComponent* Movement = GetMovement();
	if (!Movement || !AltitudeText) { return; }

	const FFPGMoveState State = Movement->GetStateSnapshot();
	const FFPGFlightParams Params = Movement->GetEffectiveParams();

	// ── 비행 거리 (표시 전용) ──
	APawn* Pawn = GetOwningPlayerPawn();
	if (TrackedPawn.Get() != Pawn)
	{
		TrackedPawn = Pawn;
		LastPawnLocation = State.Location;
		DistanceCm = 0.0;
	}
	const double Step = FVector::Dist(State.Location, LastPawnLocation);
	// 순간이동(FPG.ResetAircraft 등)은 거리로 치지 않습니다.
	if (Step <= FMath::Max(Params.BoostSpeed, 1.f) * InDeltaTime * 2.f + 1.f)
	{
		DistanceCm += Step;
	}
	LastPawnLocation = State.Location;

	// ── 고도 · 승강률 ──
	CachedAltitudeM = Movement->GetAltitudeMeters();
	AltitudeText->SetText(FText::AsNumber(FMath::RoundToInt(CachedAltitudeM)));

	const float ClimbMs = State.Velocity.Z / 100.f;
	if (FMath::Abs(ClimbMs) < 0.5f)
	{
		ClimbText->SetText(LOCTEXT("Level", "수평"));
		ClimbText->SetColorAndOpacity(FSlateColor(InkSub()));
	}
	else
	{
		ClimbText->SetText(FText::Format(ClimbMs > 0.f ? LOCTEXT("ClimbUp", "상승 +{0} m/s") : LOCTEXT("ClimbDown", "하강 −{0} m/s"),
			FText::AsNumber(FMath::RoundToInt(FMath::Abs(ClimbMs)))));
		ClimbText->SetColorAndOpacity(FSlateColor(ClimbMs > 0.f ? Climb() : InkSub()));
	}

	// ── 거리 · 최고 기록 ──
	const double DistKm = DistanceCm / 100000.0;
	DistanceText->SetText(Km(DistKm));
	if (BestKm > 0.f)
	{
		BestText->SetText(Km(BestKm));
		RecordBar->SetVisibility(ESlateVisibility::HitTestInvisible);
		RecordBar->SetPercent(FMath::Clamp(static_cast<float>(DistKm / BestKm), 0.f, 1.f));
	}
	else
	{
		BestText->SetText(LOCTEXT("NoRecord", "—"));
		RecordBar->SetVisibility(ESlateVisibility::Hidden);
	}

	// ── 속도 ──
	SpeedText->SetText(FText::AsNumber(FMath::RoundToInt(Movement->GetSpeed() * UUPerSecToKmh)));

	// ── HP ──
	bCachedCritical = false;
	if (const UFPGHealthComponent* Health = GetHealthComp())
	{
		const EDamageState Damage = Health->GetDamageState();
		FLinearColor Fill = HpHealthy(), TextColor = Climb();
		FText Label = LOCTEXT("Healthy", "정상");
		switch (Damage)
		{
		case EDamageState::Damaged:  Fill = HpDamaged();  TextColor = Select();             Label = LOCTEXT("Damaged", "손상"); break;
		case EDamageState::Critical: Fill = HpCritical(); TextColor = Hex(TEXT("FF7A88")); Label = LOCTEXT("Critical", "심각"); break;
		case EDamageState::Dead:     Fill = HpCritical(); TextColor = Hex(TEXT("FF7A88")); Label = LOCTEXT("Dead", "격추"); break;
		default: break;
		}
		bCachedCritical = (Damage == EDamageState::Critical);

		// 심각 구간은 깜빡여서 색을 못 보는 사람도 알아챌 수 있게 합니다.
		if (bCachedCritical)
		{
			Fill.A = 0.65f + 0.35f * FMath::Sin(PaintTime * 6.f);
		}

		HpStateText->SetText(Label);
		HpStateText->SetColorAndOpacity(FSlateColor(TextColor));
		HpValueText->SetText(FText::Format(LOCTEXT("HpFmt", "{0} / {1}"),
			FText::AsNumber(FMath::CeilToInt(Health->GetCurrentHP())), FText::AsNumber(FMath::RoundToInt(Health->GetMaxHP()))));
		HpBar->SetPercent(Health->GetHealthRatio());
		HpBar->SetFillColorAndOpacity(Fill);

		// 패널티 문구 — 수치는 실제 적용 중인 배율(DT_Health)에서 계산합니다. (P5)
		TArray<FString> Parts;
		const FFPGFlightModifiers& Mods = Movement->GetModifiers();
		if (Mods.MaxSpeedMult < 1.f)
		{
			Parts.Add(FString::Printf(TEXT("최고 속도 −%d%%"), FMath::RoundToInt((1.f - Mods.MaxSpeedMult) * 100.f)));
		}
		if (Mods.TurnRateMult < 1.f)
		{
			Parts.Add(FString::Printf(TEXT("선회 −%d%%"), FMath::RoundToInt((1.f - Mods.TurnRateMult) * 100.f)));
		}
		if (bCachedCritical)
		{
			Parts.Add(TEXT("정비소를 찾으세요"));
		}
		if (Health->IsInvulnerable())
		{
			Parts.Add(FString::Printf(TEXT("무적 %.1fs"), Health->GetInvulnerableRemaining()));
		}

		if (Parts.Num() > 0)
		{
			HpPenaltyText->SetVisibility(ESlateVisibility::HitTestInvisible);
			HpPenaltyText->SetText(FText::FromString(FString::Join(Parts, TEXT(" · "))));
			HpPenaltyText->SetColorAndOpacity(FSlateColor(Damage == EDamageState::Healthy ? Boost() : TextColor));
		}
		else
		{
			HpPenaltyText->SetVisibility(ESlateVisibility::Collapsed);
		}
	}

	// ── 부스트 ──
	const float BoostLeft = Movement->GetBoostRemaining();
	const float BoostCd = Movement->GetBoostCooldownRemaining();
	if (BoostLeft > 0.f)
	{
		BoostBar->SetPercent(BoostLeft / FMath::Max(Params.BoostDuration, 0.01f));
		BoostBar->SetFillColorAndOpacity(Boost());
		BoostValueText->SetText(FText::Format(LOCTEXT("SecFmt", "{0}s"), FText::AsNumber(FMath::RoundToFloat(BoostLeft * 10.f) / 10.f)));
	}
	else if (BoostCd > 0.f)
	{
		BoostBar->SetPercent(1.f - BoostCd / FMath::Max(Params.BoostCooldown, 0.01f));
		BoostBar->SetFillColorAndOpacity(Hex(TEXT("8A96A8")));
		BoostValueText->SetText(FText::Format(LOCTEXT("SecFmt", "{0}s"), FText::AsNumber(FMath::RoundToFloat(BoostCd * 10.f) / 10.f)));
	}
	else
	{
		BoostBar->SetPercent(1.f);
		BoostBar->SetFillColorAndOpacity(Boost());
		BoostValueText->SetText(LOCTEXT("BoostReady", "준비"));
	}

	// ── 자세 (페인트용) ──
	const FRotator Attitude = State.Rotation.Rotator();
	CachedRollDeg = Attitude.Roll;
	CachedPitchDeg = Attitude.Pitch;
	CachedYawDeg = Attitude.Yaw;

	UpdateItemHud();
}

int32 UFPGHudWidget::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry,
	const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements,
	int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	int32 Layer = Super::NativePaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled);

	if (bCachedCritical) { PaintCriticalFrame(AllottedGeometry, OutDrawElements, ++Layer); }
	if (bShowSafeZone)   { PaintSafeZone(AllottedGeometry, OutDrawElements, ++Layer); }

	if (GetMovement())
	{
		PaintAttitude(AllottedGeometry, OutDrawElements, ++Layer);
		PaintMinimap(AllottedGeometry, OutDrawElements, ++Layer);
		Layer += 4;
		PaintAltitudeTape(AllottedGeometry, OutDrawElements, Layer);
		Layer += 2;
	}
	PaintReticle(AllottedGeometry, OutDrawElements, ++Layer);
	return Layer + 1;
}

void UFPGHudWidget::PaintReticle(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const
{
	const FVector2f C = FVector2f(Geo.GetLocalSize()) * 0.5f;

	if (!bLockOn)
	{
		const FLinearColor W = Ink();
		Circle(Out, Layer, Geo, C, 20.f, W, 2.5f);
		Box(Out, Layer, Geo, C - FVector2f(2.5f, 2.5f), FVector2f(5.f, 5.f), W);
		Line(Out, Layer, Geo, C + FVector2f(0, -32), C + FVector2f(0, -24), W, 2.5f);
		Line(Out, Layer, Geo, C + FVector2f(0, 24),  C + FVector2f(0, 32),  W, 2.5f);
		Line(Out, Layer, Geo, C + FVector2f(-32, 0), C + FVector2f(-24, 0), W, 2.5f);
		Line(Out, Layer, Geo, C + FVector2f(24, 0),  C + FVector2f(32, 0),  W, 2.5f);
		return;
	}

	// 락온 — 모서리 브래킷 160px
	const FLinearColor L = Lock();
	const float H = 76.f, K = 30.f;
	for (int32 Sx = -1; Sx <= 1; Sx += 2)
	{
		for (int32 Sy = -1; Sy <= 1; Sy += 2)
		{
			const FVector2f Corner = C + FVector2f(Sx * H, Sy * H);
			Poly(Out, Layer, Geo, { Corner - FVector2f(0, Sy * K), Corner, Corner - FVector2f(Sx * K, 0) }, L, 4.f);
		}
	}
	Circle(Out, Layer, Geo, C, 20.f, L, 2.5f);
	Box(Out, Layer, Geo, C - FVector2f(3.f, 3.f), FVector2f(6.f, 6.f), L);
	Text(Out, Layer, Geo, TEXT("LOCK"), C + FVector2f(88.f, -76.f), Numeric(24.f), L);
	Text(Out, Layer, Geo, FString::Printf(TEXT("%.1f km"), LockDistanceM / 1000.f), C + FVector2f(88.f, -48.f), Numeric(22.f), Ink());
}

void UFPGHudWidget::PaintAttitude(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const
{
	const FVector2f C = FVector2f(Geo.GetLocalSize()) * 0.5f;
	const FLinearColor W = Ink();
	const FLinearColor Dim = Hex(TEXT("FFFFFF"), 0.55f);

	// 롤 아크 (고정) — 위쪽 ±60°
	auto ArcPoint = [&](float Deg, float R) { return C + FVector2f(FMath::Sin(FMath::DegreesToRadians(Deg)), -FMath::Cos(FMath::DegreesToRadians(Deg))) * R; };
	{
		TArray<FVector2f> Arc;
		for (int32 d = -60; d <= 60; d += 4) { Arc.Add(ArcPoint(static_cast<float>(d), RollArcRadius)); }
		Poly(Out, Layer, Geo, MoveTemp(Arc), Dim, 2.f);

		const float TickDegs[] = { 0.f, 10.f, -10.f, 20.f, -20.f, 30.f, -30.f, 45.f, -45.f, 60.f, -60.f };
		for (const float D : TickDegs)
		{
			const bool bMajor = (FMath::Abs(D) == 0.f || FMath::Abs(D) == 30.f || FMath::Abs(D) == 60.f);
			Line(Out, Layer, Geo, ArcPoint(D, RollArcRadius), ArcPoint(D, RollArcRadius + (bMajor ? 20.f : 12.f)), W, 2.5f);
		}
	}

	// 회전하는 수평선 — 기체가 오른쪽으로 기울면 수평선은 반시계로 돕니다.
	const float ScreenRot = -CachedRollDeg;
	auto P = [&](float X, float Y) { return C + Rotate(FVector2f(X, Y), ScreenRot); };

	// 롤 포인터
	{
		const FVector2f Tip = C + Rotate(FVector2f(0.f, -(RollArcRadius - 4.f)), ScreenRot);
		const FVector2f L = C + Rotate(FVector2f(-9.f, -(RollArcRadius - 20.f)), ScreenRot);
		const FVector2f R = C + Rotate(FVector2f(9.f, -(RollArcRadius - 20.f)), ScreenRot);
		Poly(Out, Layer, Geo, { Tip, R, L, Tip }, W, 3.f);
	}

	const float HorizonY = FMath::Clamp(CachedPitchDeg * PitchPxPerDeg, -200.f, 200.f);
	Line(Out, Layer, Geo, P(-300.f, HorizonY), P(-90.f, HorizonY), W, 3.f);
	Line(Out, Layer, Geo, P(90.f, HorizonY),   P(300.f, HorizonY), W, 3.f);

	// 피치 사다리 ±10°
	for (const float LadderDeg : { 10.f, -10.f })
	{
		const float Y = (CachedPitchDeg - LadderDeg) * PitchPxPerDeg;
		if (FMath::Abs(Y) > 220.f) { continue; }
		for (float X = 70.f; X < 130.f; X += 18.f)
		{
			Line(Out, Layer, Geo, P(-X, Y), P(-(X + 10.f), Y), Dim, 2.f);
			Line(Out, Layer, Geo, P(X, Y),  P(X + 10.f, Y),    Dim, 2.f);
		}
		const FString Label = FString::Printf(TEXT("%d"), static_cast<int32>(LadderDeg));
		Text(Out, Layer, Geo, Label, P(-142.f, Y), Numeric(20.f), Dim, 1.f, 0.5f);
		Text(Out, Layer, Geo, Label, P(142.f, Y),  Numeric(20.f), Dim, 0.f, 0.5f);
	}
}

void UFPGHudWidget::PaintMinimap(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const
{
	const FVector2f Size = FVector2f(Geo.GetLocalSize());
	const float R = MinimapSize * 0.5f;
	const FVector2f M(EdgeMargin + R, Size.Y - EdgeMargin - R);

	static const FSlateBrush Disc = RoundedBrush(Hex(TEXT("061222"), 0.62f), R, Hex(TEXT("FFFFFF"), 0.22f), 2.f);
	// MakeBox 는 브러시의 TintColor 를 자동으로 곱하지 않습니다 — 직접 넘겨야 합니다.
	// (빠뜨리면 흰 원으로 그려집니다. 2026-12-01 자동 촬영 테스트에서 발견)
	FSlateDrawElement::MakeBox(Out, Layer, PaintAt(Geo, M - FVector2f(R, R), FVector2f(MinimapSize, MinimapSize)), &Disc,
		ESlateDrawEffect::None, Disc.TintColor.GetSpecifiedColor());

	const FLinearColor Grid = Hex(TEXT("FFFFFF"), 0.14f);
	Circle(Out, Layer + 1, Geo, M, 42.f, Grid, 1.5f);
	Circle(Out, Layer + 1, Geo, M, 86.f, Grid, 1.5f);
	Line(Out, Layer + 1, Geo, M + FVector2f(0, -R + 4.f), M + FVector2f(0, R - 4.f), Grid, 1.5f);
	Line(Out, Layer + 1, Geo, M + FVector2f(-R + 4.f, 0), M + FVector2f(R - 4.f, 0), Grid, 1.5f);

	// docs/05 §5.3 — 기본은 기수 정렬(heading-up), North-up 은 옵션.
	// 북쪽 = 월드 +X (M1 임시 규약 — 맵 데이터에 방위가 생기면 교체). Yaw 양수 = 화면 시계 방향.
	const float MapRot = bMinimapNorthUp ? 0.f : -CachedYawDeg;
	const FVector2f NorthPos = M + Rotate(FVector2f(0.f, -R + 24.f), MapRot);
	Text(Out, Layer + 1, Geo, TEXT("N"), NorthPos, Numeric(20.f), Ink(), 0.5f, 0.5f);

	// 플레이어 화살표 — 기수 정렬이면 항상 위, North-up 이면 기수 방향으로 회전
	const float ArrowRot = bMinimapNorthUp ? CachedYawDeg : 0.f;
	auto A = [&](float X, float Y) { return M + Rotate(FVector2f(X, Y), ArrowRot); };
	// 팀전 표식 (D-37) — 아군은 팀 색 삼각형 + 콜사인 앞글자, 거점은 고리(우리) · 과녁(목표). 내 화살표보다 아래 층.
	const float Usable = R - 14.f;
	for (const FFPGMinimapMark& Mk : MinimapMarks)
	{
		const FVector D = (Mk.World - MinimapSelf) / 100.f;        // m — 북 = +X, 동 = +Y
		FVector2f P(float(D.Y), float(-D.X));
		P *= Usable / MinimapRangeM;
		const float Len = P.Size();
		bool bEdge = false;
		if (Len > Usable)
		{
			if (!Mk.bClampToEdge) { continue; }
			P *= Usable / Len;
			bEdge = true;
		}
		const FVector2f C = M + Rotate(P, MapRot);
		switch (Mk.Kind)
		{
		case FFPGMinimapMark::EKind::Ally:
		case FFPGMinimapMark::EKind::Enemy:
		{
			const float Rot = MapRot + Mk.YawDeg;
			auto B = [&](float X, float Y) { return C + Rotate(FVector2f(X, Y), Rot); };
			const bool bAlly = Mk.Kind == FFPGMinimapMark::EKind::Ally;
			const float S = bAlly ? 1.f : 0.75f;
			Poly(Out, Layer + 2, Geo, { B(0, -10 * S), B(8 * S, 8 * S), B(-8 * S, 8 * S), B(0, -10 * S) }, Mk.Color, bAlly ? 3.f : 2.f);
			if (bAlly && !Mk.Label.IsEmpty())
			{
				Text(Out, Layer + 2, Geo, Mk.Label.Left(1), C + FVector2f(0.f, 15.f), Numeric(16.f), Mk.Color, 0.5f, 0.5f);
			}
			break;
		}
		case FFPGMinimapMark::EKind::Base:
		case FFPGMinimapMark::EKind::TargetBase:
		{
			const float Pulse = Mk.Kind == FFPGMinimapMark::EKind::TargetBase ? 0.6f + 0.4f * FMath::Abs(FMath::Sin(PaintTime * 3.f)) : 1.f;
			const FLinearColor Col(Mk.Color.R, Mk.Color.G, Mk.Color.B, Pulse);
			Circle(Out, Layer + 2, Geo, C, bEdge ? 8.f : 11.f, Col, 3.f, 20);
			if (Mk.Kind == FFPGMinimapMark::EKind::TargetBase)
			{
				Circle(Out, Layer + 2, Geo, C, 3.f, Col, 3.f, 8);
			}
			else
			{
				Box(Out, Layer + 2, Geo, C - FVector2f(4.f, 4.f), FVector2f(8.f, 8.f), Col);
			}
			break;
		}
		}
	}

	const FLinearColor SelfCol = MinimapSelfColor.A > 0.f ? MinimapSelfColor : Ink();
	Poly(Out, Layer + 3, Geo, { A(0, -16), A(12, 12), A(0, 6), A(-12, 12), A(0, -16) }, SelfCol, 3.f);
}

void UFPGHudWidget::PaintAltitudeTape(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const
{
	const FVector2f Size = FVector2f(Geo.GetLocalSize());
	const FVector2f Pos(EdgeMargin + MinimapSize + TapeGap, Size.Y - EdgeMargin - MinimapSize);
	const FVector2f TapeSize(TapeWidth, MinimapSize);
	const float CenterY = Pos.Y + TapeSize.Y * 0.5f;

	static const FSlateBrush Bg = RoundedBrush(Plate(), 8.f, PlateEdge(), 1.f);
	FSlateDrawElement::MakeBox(Out, Layer, PaintAt(Geo, Pos, TapeSize), &Bg,
		ESlateDrawEffect::None, Bg.TintColor.GetSpecifiedColor());

	// 50m 간격 눈금, 100m 마다 라벨
	const float Alt = CachedAltitudeM;
	const float RangeM = (TapeSize.Y * 0.5f - 6.f) / TapePxPerMeter;
	const int32 First = FMath::CeilToInt((Alt - RangeM) / 50.f);
	const int32 Last = FMath::FloorToInt((Alt + RangeM) / 50.f);
	const FLinearColor TickColor = Hex(TEXT("FFFFFF"), 0.6f);
	for (int32 i = First; i <= Last; ++i)
	{
		const float M = i * 50.f;
		const float Y = CenterY - (M - Alt) * TapePxPerMeter;
		if (FMath::Abs(Y - CenterY) < 22.f) { continue; }   // 현재값 박스 자리
		const bool bMajor = (i % 2 == 0);
		Line(Out, Layer + 1, Geo, FVector2f(Pos.X + TapeSize.X - (bMajor ? 20.f : 12.f), Y), FVector2f(Pos.X + TapeSize.X, Y), TickColor, 2.f);
		if (bMajor && Y - 10.f > Pos.Y && Y + 10.f < Pos.Y + TapeSize.Y)
		{
			const FString Label = M >= 1000.f ? FString::Printf(TEXT("%.1fk"), M / 1000.f) : FString::Printf(TEXT("%d"), FMath::RoundToInt(M));
			Text(Out, Layer + 1, Geo, Label, FVector2f(Pos.X + 6.f, Y), Numeric(20.f), Hex(TEXT("FFFFFF"), 0.7f), 0.f, 0.5f);
		}
	}

	// 현재값 박스
	Box(Out, Layer + 1, Geo, FVector2f(Pos.X, CenterY - 18.f), FVector2f(TapeSize.X, 36.f), Ink());
	Text(Out, Layer + 1, Geo, FString::Printf(TEXT("%d"), FMath::RoundToInt(Alt)), FVector2f(Pos.X + TapeSize.X * 0.5f, CenterY),
		Numeric(22.f), Hex(TEXT("08121F")), 0.5f, 0.5f);
}

void UFPGHudWidget::PaintCriticalFrame(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const
{
	// 화면 가장자리 적색 비네트 — 3겹으로 안쪽으로 옅어집니다.
	const FVector2f S = FVector2f(Geo.GetLocalSize());
	const float Pulse = 0.75f + 0.25f * FMath::Sin(PaintTime * 4.f);
	const float Band = 14.f;
	for (int32 i = 0; i < 3; ++i)
	{
		const FLinearColor Col = Hex(TEXT("FF3C50"), (0.30f - i * 0.09f) * Pulse);
		const float O = i * Band;
		Box(Out, Layer, Geo, FVector2f(O, O), FVector2f(S.X - 2 * O, Band), Col);                    // 위
		Box(Out, Layer, Geo, FVector2f(O, S.Y - O - Band), FVector2f(S.X - 2 * O, Band), Col);       // 아래
		Box(Out, Layer, Geo, FVector2f(O, O + Band), FVector2f(Band, S.Y - 2 * O - 2 * Band), Col);  // 왼쪽
		Box(Out, Layer, Geo, FVector2f(S.X - O - Band, O + Band), FVector2f(Band, S.Y - 2 * O - 2 * Band), Col); // 오른쪽
	}
}

void UFPGHudWidget::PaintSafeZone(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const
{
	// docs/09 §9.4 — 중앙 60% 금지 영역. 개발 중 레이아웃 점검용.
	const FVector2f S = FVector2f(Geo.GetLocalSize());
	const FVector2f Min = S * 0.2f, Max = S * 0.8f;
	const FLinearColor Col = Hex(TEXT("FFFFFF"), 0.45f);
	auto Dashed = [&](FVector2f A, FVector2f B)
	{
		const float Len = (B - A).Size();
		const FVector2f Dir = (B - A) / FMath::Max(Len, 1.f);
		for (float t = 0.f; t < Len; t += 18.f)
		{
			Line(Out, Layer, Geo, A + Dir * t, A + Dir * FMath::Min(t + 10.f, Len), Col, 2.f);
		}
	};
	Dashed(Min, FVector2f(Max.X, Min.Y));
	Dashed(FVector2f(Max.X, Min.Y), Max);
	Dashed(Max, FVector2f(Min.X, Max.Y));
	Dashed(FVector2f(Min.X, Max.Y), Min);
	Text(Out, Layer, Geo, TEXT("중앙 60% — HUD 금지 영역 (조준점·수평선만 허용)"), Min + FVector2f(12.f, 10.f), Font(20.f, "Medium"), Col);
}

// ─────────────────────────────────────────────────────────────
// 아이템전 표시 (docs/06 §6.9)
// ─────────────────────────────────────────────────────────────

void UFPGHudWidget::UpdateItemHud()
{
	AFPGAircraftPawn* Pawn = Cast<AFPGAircraftPawn>(GetOwningPlayerPawn());
	UFPGLoadoutComponent* L = Pawn ? Pawn->GetLoadout() : nullptr;
	UWorld* World = GetWorld();
	if (!Pawn || !L || !World || !CreditsText) { return; }
	const float Now = World->GetTimeSeconds();

	// ── 슬롯 — 로드아웃 그대로 ──
	if (!bDemoSlots)
	{
		AFPGItemPhotoBooth* Booth = CachedBooth.Get();
		if (!Booth) { Booth = AFPGItemPhotoBooth::Get(World); CachedBooth = Booth; }
		TArray<FFPGHudSlotView> Views;
		for (int32 i = 0; i < UFPGLoadoutComponent::NumSlots; ++i)
		{
			const FFPGSlotState& S = L->GetSlots()[i];
			FFPGHudSlotView V;
			V.bEmpty = S.IsEmpty();
			if (!V.bEmpty)
			{
				V.Name = FPGItemVisuals::GetDisplayName(S.ItemId);
				V.Count = S.Ammo;
				if (S.ChargeUntil >= 0.f)
				{
					V.CooldownRatio = 1.f;
					V.CooldownSeconds = FMath::Max(0.f, S.ChargeUntil - Now);
				}
				else if (S.CooldownTotal >= 0.5f && S.CooldownUntil > Now)
				{
					V.CooldownRatio = (S.CooldownUntil - Now) / S.CooldownTotal;
					V.CooldownSeconds = S.CooldownUntil - Now;
				}
				if (Booth)
				{
					V.Icon = Booth->GetThumbnail(S.ItemId);
					V.GradeColor = Booth->GetGradeColor(S.ItemId);
				}
			}
			Views.Add(V);
		}
		SetItemSlots(Views, L->GetSelected());
	}

	// ── 락온 괄호 ──
	if (AActor* Lock = L->GetLockTarget()) { SetLockOn(true, FVector::Dist(Lock->GetActorLocation(), Pawn->GetActorLocation()) / 100.f); }
	else { SetLockOn(false); }

	// ── 코인 · 경기 ──
	// 액터 검색은 0.5 초마다만 (2026-12-03) — 매 프레임 TActorIterator 를 만들다가 그 생성자 안에서
	// 간헐 접근 위반 크래시가 났습니다 (FActorIteratorState, 상하이·케냐 자동 촬영). 찾은 것은 약한 포인터로 기억합니다.
	if (Now >= NextActorLookup || (!CachedDirector.IsValid() && !CachedField.IsValid() && NextActorLookup == 0.f))
	{
		NextActorLookup = Now + 0.5f;
		if (!CachedDirector.IsValid()) { CachedDirector = AFPGMatchDirector::Get(World); }
		if (!CachedField.IsValid()) { CachedField = AFPGPickupField::Get(World); }
	}
	AFPGMatchDirector* Director = CachedDirector.Get();
	AFPGPickupField* Field = CachedField.Get();
	const bool bItemMode = Director || Field;
	CreditsPlate->SetVisibility(bItemMode ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	CreditsText->SetText(FText::AsNumber(L->GetCredits()));
	// 획득 순간 숫자 옆 +N (0.8 초) — 연달아 먹으면 합산
	if (LastCredits >= 0 && L->GetCredits() > LastCredits)
	{
		GainAmount = (Now < GainUntil ? GainAmount : 0) + (L->GetCredits() - LastCredits);
		GainUntil = Now + 0.8f;
	}
	LastCredits = L->GetCredits();
	CoinGainText->SetText(Now < GainUntil ? FText::FromString(FString::Printf(TEXT("+%d"), GainAmount)) : FText::GetEmpty());
	CoinGainText->SetRenderOpacity(Now < GainUntil ? FMath::Clamp((GainUntil - Now) / 0.3f, 0.f, 1.f) : 0.f);
	// 동전 아이콘이 톡 튐 — 획득 직후 0.25 초 동안 1.4 배에서 줄어듦
	if (CoinIcon)
	{
		const float Since = 0.8f - (GainUntil - Now);
		const float Pop = (Now < GainUntil && Since < 0.25f) ? 1.f + 0.4f * (1.f - Since / 0.25f) : 1.f;
		CoinIcon->SetRenderScale(FVector2D(Pop));
		CoinGainText->SetRenderTranslation(FVector2D(0.f, Now < GainUntil ? -12.f * FMath::Clamp(Since / 0.8f, 0.f, 1.f) : 0.f));
	}
	if (Director)
	{
		const int32 T = FMath::CeilToInt(Director->GetTimeLeft());
		MatchText->SetText(Director->IsLabRunning()
			? FText::FromString(Director->GetBanner())
			: FText::FromString(FString::Printf(TEXT("%s · 생존 %d · 목숨 %d · %d:%02d"), *Pawn->GetAircraftId().ToString().Replace(TEXT("AIRCRAFT_"), TEXT("")),
				Director->GetAliveCount(), Director->GetLivesLeft(Pawn), T / 60, T % 60)));
	}
	else
	{
		MatchText->SetText(FText::GetEmpty());
	}

	// ── 알림 · 킬 피드 ──
	if (UFPGMatchStats* Stats = UFPGMatchStats::Get(World))
	{
		const TArray<FString> Mine = Stats->RecentFor(Pawn, 3.5, 4);
		ToastText->SetText(FText::FromString(FString::Join(Mine, TEXT("\n"))));
		ToastPlate->SetVisibility(Mine.Num() > 0 ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);

		const TArray<FString> Kills = Stats->RecentKills(6.0, 4);
		KillFeedText->SetText(FText::FromString(FString::Join(Kills, TEXT("\n"))));
		KillPlate->SetVisibility(Kills.Num() > 0 ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}

	// ── 경고 ──
	{
		const EFPGWarn W = L->GetWarnings();
		FString Text;
		FLinearColor Color = Lock();
		if (EnumHasAnyFlags(W, EFPGWarn::Aim))       { Text = TEXT("⚠ 조준 경고 — 회피하거나 차폐"); Color = HpCritical(); }
		else if (EnumHasAnyFlags(W, EFPGWarn::Lock)) { Text = TEXT("⚠ 미사일·드론 접근 — 플레어"); Color = Lock(); }
		else if (EnumHasAnyFlags(W, EFPGWarn::Area)) { Text = TEXT("⚠ EMP 범위 — 400 m 밖으로"); Color = Hex(TEXT("B57BFF")); }
		else if (L->IsSealed())                      { Text = TEXT("EMP 봉인 — 부스트·아이템 사용 불가"); Color = Hex(TEXT("B57BFF")); }
		else if (Pawn->GetHealth() && Pawn->GetHealth()->IsShielded()) { Text = TEXT("차폐 필드 — 공격 불가"); Color = Boost(); }
		else if (L->IsBlinded())                     { Text = TEXT("연막 — 락온 불가"); Color = InkSub(); }
		WarnText->SetText(FText::FromString(Text));
		WarnText->SetColorAndOpacity(FSlateColor(Color));
		WarnPlate->SetVisibility(Text.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}

	// ── 무기점 · 정비소 ──
	const FFPGDockView Dock = Field ? Field->GetDockView(Pawn) : FFPGDockView();
	const FName Offer = L->GetAircraftOffer();
	ShopPlate->SetVisibility((Dock.bInZone || !Offer.IsNone()) ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	const UFPGDataRegistry* AReg = FPGItems::Registry(this);
	auto TierName = [](FName Tier) { return Tier == TEXT("Premium") ? TEXT("프리미엄") : (Tier == TEXT("Upper") ? TEXT("상위") : TEXT("기본")); };
	auto TierColor = [this](FName Tier) { return Tier == TEXT("Premium") ? Hex(TEXT("F2A93B")) : (Tier == TEXT("Upper") ? Hex(TEXT("4D8DFF")) : Ink()); };
	if (!Dock.bInZone && !Offer.IsNone())
	{
		// 기체 랜덤박스 제안 (07 §7.8)
		const FFPGAircraftRow* R = AReg ? AReg->FindAircraft(Offer) : nullptr;
		ShopTitle->SetText(FText::FromString(TEXT("기체 랜덤박스")));
		for (UTextBlock* Line : ShopLines) { Line->SetText(FText::GetEmpty()); }
		ShopLines[0]->SetText(FText::FromString(FString::Printf(TEXT("%s  (%s)"), *Offer.ToString().Replace(TEXT("AIRCRAFT_"), TEXT("")), R ? TierName(R->Tier) : TEXT(""))));
		ShopLines[0]->SetColorAndOpacity(FSlateColor(R ? TierColor(R->Tier) : Ink()));
		ShopLines[1]->SetText(FText::FromString(R && !R->Perks.IsEmpty() ? R->Perks.Replace(TEXT(";"), TEXT(" · ")) : FString(TEXT("특수 성능 없음"))));
		ShopLines[1]->SetColorAndOpacity(FSlateColor(InkSub()));
		ShopLines[2]->SetText(FText::FromString(FString::Printf(TEXT("[F] 탑승   %.0f초"), FMath::CeilToFloat(L->GetAircraftOfferRemaining()))));
		ShopLines[2]->SetColorAndOpacity(FSlateColor(Select()));
	}
	else if (Dock.bInZone && Dock.Type == TEXT("AircraftStore"))
	{
		ShopTitle->SetText(FText::FromString(TEXT("비행기 마켓")));
		for (UTextBlock* Line : ShopLines) { Line->SetText(FText::GetEmpty()); Line->SetColorAndOpacity(FSlateColor(Ink())); }
		if (!Dock.bDocked)
		{
			ShopLines[0]->SetText(FText::FromString(Dock.bTooFast ? FString(TEXT("속도를 줄이세요 — 720 km/h 이하")) : FString::Printf(TEXT("정박 중 %d%%"), FMath::RoundToInt(Dock.Progress * 100.f))));
			ShopLines[0]->SetColorAndOpacity(FSlateColor(Dock.bTooFast ? HpDamaged() : Poi()));
		}
		else
		{
			for (int32 i = 0; i < Dock.Offers.Num() && i < 3; ++i)
			{
				const FFPGAircraftRow* R = AReg ? AReg->FindAircraft(Dock.Offers[i]) : nullptr;
				FLinearColor C = R ? TierColor(R->Tier) : Ink();
				C.A = Dock.Prices[i] <= L->GetCredits() ? 1.f : 0.4f;
				ShopLines[i]->SetText(FText::FromString(FString::Printf(TEXT("[%d]  %s  %s   %d"), i + 1,
					*Dock.Offers[i].ToString().Replace(TEXT("AIRCRAFT_"), TEXT("")), R ? TierName(R->Tier) : TEXT(""), Dock.Prices[i])));
				ShopLines[i]->SetColorAndOpacity(FSlateColor(C));
			}
			ShopLines[4]->SetText(FText::FromString(FString::Printf(TEXT("1~3 교체 · 현재 %s · 코인 %d"), *Pawn->GetAircraftId().ToString().Replace(TEXT("AIRCRAFT_"), TEXT("")), L->GetCredits())));
			ShopLines[4]->SetColorAndOpacity(FSlateColor(InkSub()));
		}
	}
	else if (Dock.bInZone)
	{
		const bool bShop = Dock.Type == TEXT("WeaponShop");
		ShopTitle->SetText(FText::FromString(bShop ? TEXT("무기점") : TEXT("정비소")));
		for (UTextBlock* Line : ShopLines) { Line->SetText(FText::GetEmpty()); Line->SetColorAndOpacity(FSlateColor(Ink())); }
		if (!Dock.bDocked)
		{
			ShopLines[0]->SetText(FText::FromString(Dock.bTooFast
				? FString(TEXT("속도를 줄이세요 — 720 km/h 이하"))
				: FString::Printf(TEXT("정박 중 %d%%"), FMath::RoundToInt(Dock.Progress * 100.f))));
			ShopLines[0]->SetColorAndOpacity(FSlateColor(Dock.bTooFast ? HpDamaged() : Poi()));
		}
		else if (bShop)
		{
			const UFPGDataRegistry* Reg = FPGItems::Registry(this);
			for (int32 i = 0; i < Dock.Offers.Num() && i < 4; ++i)
			{
				const FFPGItemRow* Row = Reg ? Reg->FindItem(Dock.Offers[i]) : nullptr;
				const bool bAfford = Dock.Prices[i] <= L->GetCredits();
				ShopLines[i]->SetText(FText::FromString(FString::Printf(TEXT("[%d]  %s   %d"), i + 1,
					*FPGItemVisuals::GetDisplayName(Dock.Offers[i]).ToString(), Dock.Prices[i])));
				FLinearColor C = Row ? FPGItemVisuals::GradeColor(Row->Grade) : Ink();
				if (Row && Row->Grade == EItemGrade::Common) { C = Ink(); }
				C.A = bAfford ? 1.f : 0.4f;
				ShopLines[i]->SetColorAndOpacity(FSlateColor(C));
			}
			ShopLines[4]->SetText(FText::FromString(FString::Printf(TEXT("1~4 구매 · 보유 코인 %d"), L->GetCredits())));
			ShopLines[4]->SetColorAndOpacity(FSlateColor(InkSub()));
		}
		else
		{
			const bool bFull = Pawn->GetHealth() && Pawn->GetHealth()->GetCurrentHP() >= Pawn->GetHealth()->GetMaxHP();
			ShopLines[0]->SetText(FText::FromString(bFull ? TEXT("수리 완료 — HP 가득") : FString::Printf(TEXT("수리비 %d — 코인 부족"), Dock.RepairCost)));
			ShopLines[0]->SetColorAndOpacity(FSlateColor(bFull ? Poi() : HpDamaged()));
		}
	}
}

// ─────────────────────────────────────────────────────────────
// 조종석 틀 (D-44)
// ─────────────────────────────────────────────────────────────

TSharedRef<SWidget> UFPGCockpitFrameWidget::RebuildWidget()
{
	// 그리기만 하는 빈 화면 — 루트 캔버스 하나 (UFPGHudWidget 과 같은 방식)
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		WidgetTree->RootWidget = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("CockpitRoot"));
	}
	return Super::RebuildWidget();
}

void UFPGCockpitFrameWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	PaintTime += InDeltaTime;

	const APlayerController* PC = GetOwningPlayer();
	const AFPGAircraftPawn* Me = PC ? Cast<AFPGAircraftPawn>(PC->GetPawn()) : nullptr;
	const UFPGHudWidget* Hud = HudWidget.Get();
	bShow = Me && Me->IsCockpitCameraActive()
		&& PC->GetViewTarget() == Me                 // 아군 화면 보기 등으로 다른 기체를 보는 중이면 숨김
		&& (!Hud || Hud->IsVisible());

	// 피격 흔들림 — HP 가 줄면 잠깐 (표시만, P3)
	const UFPGHealthComponent* H = Me ? Me->GetHealth() : nullptr;
	const float Hp = H ? H->GetCurrentHP() : -1.f;
	if (LastHp >= 0.f && Hp >= 0.f && Hp < LastHp) { Shake = FMath::Min(1.f, Shake + (LastHp - Hp) / 30.f); }
	LastHp = Hp;
	Shake = FMath::Max(0.f, Shake - InDeltaTime * 3.f);
}

int32 UFPGCockpitFrameWidget::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry,
	const FSlateRect& MyCullingRect, FSlateWindowElementList& Out,
	int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	int32 Layer = Super::NativePaint(Args, AllottedGeometry, MyCullingRect, Out, LayerId, InWidgetStyle, bParentEnabled);
	if (!bShow) { return Layer; }

	const FGeometry& Geo = AllottedGeometry;
	const FVector2f Size(Geo.GetLocalSize());
	const float W = Size.X, H = Size.Y;
	if (W <= 1.f || H <= 1.f) { return Layer; }

	// 피격 흔들림 — 틀 전체를 몇 px 흔듭니다
	const FVector2f J = Shake > 0.f
		? FVector2f(FMath::Sin(PaintTime * 61.f), FMath::Cos(PaintTime * 47.f)) * (Shake * 6.f)
		: FVector2f::ZeroVector;

	const FLinearColor Frame = Hex(TEXT("0B1118"), 0.96f);
	const FLinearColor FrameEdge = Hex(TEXT("FFFFFF"), 0.10f);
	const FLinearColor Dash = Hex(TEXT("0A0F16"), 0.94f);
	const FLinearColor DashLip = Hex(TEXT("3A4654"), 0.90f);
	const FLinearColor GlassEdge = Hex(TEXT("BFD8EE"), 0.20f);
	const FLinearColor GlassFill = Hex(TEXT("8FF0C8"), 0.03f);

	// ── 계기판 (글레어 실드) — 아래 20% 안, 가운데가 살짝 솟은 곡선 ──
	// 위 가장자리 y(x): 가장자리 0.86H → 가운데 0.80H
	auto DashTop = [&](float X) { const float U = 2.f * X / W - 1.f; return H * (0.80f + 0.06f * U * U); };
	{
		++Layer;
		constexpr int32 Strips = 96;
		const float StripW = W / Strips;
		for (int32 i = 0; i < Strips; ++i)
		{
			const float X0 = i * StripW;
			const float Top = FMath::Min(DashTop(X0), DashTop(X0 + StripW));
			Box(Out, Layer, Geo, FVector2f(X0, Top) + J, FVector2f(StripW + 1.f, H - Top + 8.f), Dash);
		}
		++Layer;
		TArray<FVector2f> Lip;
		for (int32 i = 0; i <= 48; ++i) { const float X = W * i / 48.f; Lip.Add(FVector2f(X, DashTop(X)) + J); }
		Poly(Out, Layer, Geo, Lip, DashLip, 3.f);
		// 계기판 이음선 — 가운데 계기 칸을 나누는 가는 선 두 줄
		for (const float Fx : { 0.36f, 0.64f })
		{
			const float X = W * Fx;
			Line(Out, Layer, Geo, FVector2f(X, DashTop(X) + 6.f) + J, FVector2f(X, H) + J, FrameEdge, 1.5f);
		}
	}

	// ── 앞유리 틀 — 좌우 기둥(화면 20% 밖) + 위쪽 아치 ──
	{
		++Layer;
		const float PillarW = FMath::Max(14.f, W * 0.012f);
		for (const int32 Side : { -1, 1 })
		{
			const float BaseX = Side < 0 ? W * 0.07f : W * 0.93f;
			const float TopX  = Side < 0 ? W * 0.185f : W * 0.815f;
			const FVector2f A(BaseX, DashTop(BaseX) + 4.f), B(TopX, -4.f);
			Line(Out, Layer, Geo, A + J, B + J, Frame, PillarW);
			// 안쪽 가장자리 반사광
			const FVector2f In(Side < 0 ? PillarW * 0.5f : -PillarW * 0.5f, 0.f);
			Line(Out, Layer + 1, Geo, A + In + J, B + In + J, FrameEdge, 1.5f);
		}
		// 위쪽 아치 — 가운데가 위 4% 까지만 내려옴
		TArray<FVector2f> Arch;
		for (int32 i = 0; i <= 32; ++i)
		{
			const float U = i / 32.f;
			const float X = FMath::Lerp(W * 0.185f, W * 0.815f, U);
			const float Y = H * 0.04f * FMath::Sin(PI * U) - 4.f;
			Arch.Add(FVector2f(X, Y) + J);
		}
		Poly(Out, Layer, Geo, Arch, Frame, PillarW * 0.8f);
		++Layer;
	}

	// ── HUD 유리 (컴바이너) — 거의 투명한 판 + 테두리, 계기판 위 받침대 두 개 ──
	{
		++Layer;
		const FVector2f C = Size * 0.5f;
		const FVector2f GlassMin = C + FVector2f(-W * 0.11f, -H * 0.18f);
		const FVector2f GlassMax = C + FVector2f(W * 0.11f, H * 0.14f);
		Box(Out, Layer, Geo, GlassMin + J, GlassMax - GlassMin, GlassFill);
		Poly(Out, Layer + 1, Geo, { GlassMin + J, FVector2f(GlassMax.X, GlassMin.Y) + J, GlassMax + J, FVector2f(GlassMin.X, GlassMax.Y) + J, GlassMin + J }, GlassEdge, 2.f);
		for (const float Sx : { -1.f, 1.f })
		{
			const float X = C.X + Sx * W * 0.075f;
			Line(Out, Layer, Geo, FVector2f(X, GlassMax.Y) + J, FVector2f(X, DashTop(X) + 2.f) + J, Frame, 6.f);
		}
		Layer += 2;
	}
	return Layer;
}

#undef LOCTEXT_NAMESPACE
