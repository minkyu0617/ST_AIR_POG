#include "UI/FPGHudWidget.h"

#include "UI/FPGHudStyle.h"
#include "UI/FPGHudPaint.h"
#include "UI/FPGRoleMarks.h"
#include "UI/FPGSignalPaint.h"
#include "Core/Audio/FPGSounds.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "GameFramework/PlayerInput.h"
#include "Combat/FPGHealthComponent.h"
#include "Flight/FPGAircraftPawn.h"
#include "Flight/FPGInputHandler.h"
#include "Flight/FlightMovementComponent.h"
#include "Gameplay/FPGFlightGuide.h"
#include "Gameplay/FPGDroneCarrier.h"
#include "Gameplay/FPGDroneCam.h"
#include "Gameplay/FPGItemRules.h"
#include "Gameplay/FPGLoadoutComponent.h"
#include "Gameplay/FPGMatchDirector.h"
#include "Gameplay/FPGMatchStats.h"
#include "Gameplay/FPGPickupField.h"
#include "Gameplay/FPGTeamMatchDirector.h"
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
#include "Engine/TextureRenderTarget2D.h"
#include "Framework/Application/SlateApplication.h"
#include "Fonts/FontMeasure.h"
#include "GameFramework/PlayerController.h"
#include "Rendering/DrawElements.h"

#define LOCTEXT_NAMESPACE "FPGHud"

using namespace FPGHud;
using namespace FPGHudPaint;

namespace
{
	using namespace FPGHud;

	/** 1 UU = 1 cm → u/s × 0.036 = km/h (D-16) */
	constexpr float UUPerSecToKmh = 0.036f;

	/** 화면 가장자리 여백 — 디자인 48px. */
	constexpr float EdgeMargin = 48.f;
	constexpr float AltPanelInnerWidth = 224.f;   // 코인 패널 안쪽 폭

	// 미니맵 (좌하단). D-51 — 옆 고도 테이프는 오른쪽 계기 테이프로 옮겼습니다.
	constexpr float MinimapSize = 260.f;

	// 속도·고도 수치 (D-55) — 상단 가운데 판(비행 거리·점수판·미션 목표) 양옆. 큰 숫자 세로 가운데 y.
	constexpr float TopReadoutY = 50.f;
	constexpr float TopReadoutGap = 30.f;   // 가운데 판 가장자리와 숫자 사이

	// 아군 현황 (D-53) — 왼쪽 가장자리, 속도 테이프 바깥
	constexpr float RosterCardWidth = 214.f;
	constexpr float RosterCardHeight = 54.f;
	constexpr float RosterCardGap = 8.f;
	constexpr uint64 RosterStaleFrames = 10;

	// 방위 테이프 (위 가운데, 목표판·점수판 아래)
	constexpr float HeadingTapeWidth = 600.f;
	constexpr float HeadingTapeSpanDeg = 100.f;
	constexpr float HeadingTapeBaseY = 196.f;

	// 인공수평선
	constexpr float PitchPxPerDeg = 9.6f;     // 10° = 96px
	constexpr float RollArcRadius = 250.f;   // 위쪽 방위 테이프와 겹치지 않게

	// 아이템 슬롯 (D-51 — 오른쪽 아래 무장 칸, 크기 고정 · 선택은 테두리)
	constexpr float SlotSize = 116.f;
	constexpr float SlotSizeSelected = 116.f;

	/** 키 안내(Esc·발사·순환)는 출격 뒤 이만큼 보였다가 옅어집니다 (초). */
	constexpr float HintFullSeconds = 10.f;
	constexpr float HintDimOpacity = 0.35f;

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

	// D-51 계기형 HUD — 고도·속도는 NativePaint 의 계기 테이프(중앙 60% 경계 양옆)로 옮겼습니다.
	//   왼쪽 위 고도 판 · 오른쪽 아래 속도 판 · 미니맵 옆 고도 테이프는 없앴습니다 (같은 값이 두 번 나오던 문제).

	// ── 상단 중앙: 비행 거리 / 최고 기록 (개인전만) ─────────
	{
		UVerticalBox* V = T->ConstructWidget<UVerticalBox>();
		UHorizontalBox* Cols = T->ConstructWidget<UHorizontalBox>();

		UVerticalBox* Left = T->ConstructWidget<UVerticalBox>();
		Left->AddChildToVerticalBox(MakeText(T, LOCTEXT("Distance", "비행 거리"), Font(20.f, "Medium"), InkSub()));
		DistanceText = MakeText(T, Km(0.0), Numeric(38.f), Ink());
		Left->AddChildToVerticalBox(DistanceText);
		Cols->AddChildToHorizontalBox(Left)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));

		UVerticalBox* Right = T->ConstructWidget<UVerticalBox>();
		Right->AddChildToVerticalBox(MakeText(T, LOCTEXT("Best", "최고 기록"), Font(20.f, "Medium"), InkSub()))
			->SetHorizontalAlignment(HAlign_Right);
		BestText = MakeText(T, LOCTEXT("NoRecord", "—"), Numeric(38.f), Record());
		Right->AddChildToVerticalBox(BestText)->SetHorizontalAlignment(HAlign_Right);
		Cols->AddChildToHorizontalBox(Right)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));

		V->AddChildToVerticalBox(Cols);
		RecordBar = MakeBar(T, Record(), 3.f);
		V->AddChildToVerticalBox(Sized(T, RecordBar, 0.f, 6.f))->SetPadding(FMargin(0.f, 8.f, 0.f, 0.f));

		// 목표판·점수판과 같은 높이(위 18px)에서 시작 — 그 아래는 방위 테이프 자리
		DistancePanel = Sized(T, MakePlate(T, V, FMargin(24.f, 10.f, 24.f, 12.f), Plate(), 10.f, Hex(TEXT("FFD27A"), 0.45f), 1.f), 440.f, 0.f);
		DistancePanel->SetVisibility(bDistancePanelHidden ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
		Place(Root, DistancePanel, FVector2D(0.5, 0), FVector2D(0.f, 18.f));
	}

	// ── 우상단: 일시정지 힌트 — 출격 뒤 옅어짐 ─────────────
	{
		UHorizontalBox* H = T->ConstructWidget<UHorizontalBox>();
		H->AddChildToHorizontalBox(MakeKeycap(T, KeyLabel(EKeys::Escape)))->SetVerticalAlignment(VAlign_Center);
		UHorizontalBoxSlot* S = H->AddChildToHorizontalBox(MakeText(T, LOCTEXT("Pause", "일시정지"), Font(20.f), Hex(TEXT("DCEAF7"))));
		S->SetPadding(FMargin(10.f, 0.f, 0.f, 0.f));
		S->SetVerticalAlignment(VAlign_Center);
		PauseHint = H;
		Place(Root, H, FVector2D(1, 0), FVector2D(-EdgeMargin, 30.f));
	}

	// ── 하단 중앙: HP 하나만 (주변 시야로 읽히게 조준점 아래) ──
	{
		UVerticalBox* V = T->ConstructWidget<UVerticalBox>();

		UHorizontalBox* HpHead = T->ConstructWidget<UHorizontalBox>();
		HpHead->AddChildToHorizontalBox(MakeText(T, LOCTEXT("HP", "HP"), Numeric(22.f), Ink()))->SetVerticalAlignment(VAlign_Bottom);
		HpStateText = MakeText(T, FText::GetEmpty(), Font(20.f, "Bold"), Climb());
		UHorizontalBoxSlot* StS = HpHead->AddChildToHorizontalBox(HpStateText);
		StS->SetPadding(FMargin(10.f, 0.f, 0.f, 0.f));
		StS->SetVerticalAlignment(VAlign_Bottom);
		// 패널티 문구는 상태 옆 한 줄로 (예: "손상 · 최고 속도 −10%")
		HpPenaltyText = MakeText(T, FText::GetEmpty(), Font(20.f), HpDamaged());
		UHorizontalBoxSlot* PnS = HpHead->AddChildToHorizontalBox(HpPenaltyText);
		PnS->SetPadding(FMargin(10.f, 0.f, 0.f, 0.f));
		PnS->SetVerticalAlignment(VAlign_Bottom);
		HpHead->AddChildToHorizontalBox(T->ConstructWidget<USpacer>())->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		HpValueText = MakeText(T, FText::GetEmpty(), Numeric(24.f), Ink());
		HpHead->AddChildToHorizontalBox(HpValueText)->SetVerticalAlignment(VAlign_Bottom);
		V->AddChildToVerticalBox(HpHead)->SetPadding(FMargin(0.f, 0.f, 0.f, 6.f));

		UOverlay* HpOverlay = T->ConstructWidget<UOverlay>();
		HpBar = MakeBar(T, HpHealthy(), 3.f);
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
		V->AddChildToVerticalBox(Sized(T, HpOverlay, 0.f, 12.f));

		Place(Root, Sized(T, V, 520.f, 0.f), FVector2D(0.5, 1), FVector2D(0.f, -EdgeMargin));
	}

	// ── 우하단: 무장 칸 — 고른 무기 이름 · 키 안내 · 슬롯 4개 ──
	{
		UVerticalBox* V = T->ConstructWidget<UVerticalBox>();

		SlotSelectedText = MakeText(T, FText::GetEmpty(), Font(30.f, "Bold"), Ink());
		V->AddChildToVerticalBox(SlotSelectedText)->SetHorizontalAlignment(HAlign_Right);

		UHorizontalBox* Hint = T->ConstructWidget<UHorizontalBox>();
		Hint->AddChildToHorizontalBox(MakeKeycap(T, KeyLabel(Keys.Fire)))->SetVerticalAlignment(VAlign_Center);
		UHorizontalBoxSlot* FS = Hint->AddChildToHorizontalBox(MakeText(T, LOCTEXT("Fire", "발사"), Font(20.f), Hex(TEXT("DCEAF7"))));
		FS->SetPadding(FMargin(8.f, 0.f, 18.f, 0.f));
		FS->SetVerticalAlignment(VAlign_Center);
		Hint->AddChildToHorizontalBox(MakeKeycap(T, KeyLabel(Keys.CycleItem)))->SetVerticalAlignment(VAlign_Center);
		UHorizontalBoxSlot* CS = Hint->AddChildToHorizontalBox(MakeText(T, LOCTEXT("Cycle", "순환"), Font(20.f), Hex(TEXT("DCEAF7"))));
		CS->SetPadding(FMargin(8.f, 0.f, 0.f, 0.f));
		CS->SetVerticalAlignment(VAlign_Center);
		WeaponHint = Hint;
		V->AddChildToVerticalBox(Hint)->SetHorizontalAlignment(HAlign_Right);

		UHorizontalBox* SlotRow = T->ConstructWidget<UHorizontalBox>();
		for (int32 i = 0; i < NumSlots; ++i)
		{
			UOverlay* O = T->ConstructWidget<UOverlay>();

			// 아이템 썸네일 (게임 안 사진 부스 렌더) — 슬롯 위쪽
			UImage* Icon = T->ConstructWidget<UImage>();
			Icon->SetVisibility(ESlateVisibility::Collapsed);
			UOverlaySlot* IcS = O->AddChildToOverlay(Icon);
			IcS->SetHorizontalAlignment(HAlign_Center);
			IcS->SetVerticalAlignment(VAlign_Top);
			IcS->SetPadding(FMargin(0.f, 22.f, 0.f, 0.f));

			// 등급 띠 — 하단 5px (색약 대응: 색 + 위치)
			UImage* GradeBar = T->ConstructWidget<UImage>();
			GradeBar->SetBrush(FSlateColorBrush(FLinearColor::White));
			GradeBar->SetDesiredSizeOverride(FVector2D(1.f, 4.f));
			GradeBar->SetVisibility(ESlateVisibility::Collapsed);
			UOverlaySlot* GbS = O->AddChildToOverlay(GradeBar);
			GbS->SetHorizontalAlignment(HAlign_Fill);
			GbS->SetVerticalAlignment(VAlign_Bottom);
			GbS->SetPadding(FMargin(3.f, 0.f, 3.f, 2.f));

			// 쿨다운 음영 — 아래에서부터 남은 비율만큼
			USizeBox* Shade = T->ConstructWidget<USizeBox>();
			UBorder* ShadeFill = T->ConstructWidget<UBorder>();
			ShadeFill->SetBrush(RoundedBrush(PlateDeep(), 6.f));
			Shade->SetContent(ShadeFill);
			Shade->SetHeightOverride(0.f);
			UOverlaySlot* SS = O->AddChildToOverlay(Shade);
			SS->SetHorizontalAlignment(HAlign_Fill);
			SS->SetVerticalAlignment(VAlign_Bottom);

			UOverlaySlot* IdxS = O->AddChildToOverlay(MakeText(T, FText::AsNumber(i + 1), Font(20.f), Hex(TEXT("FFFFFF"), 0.6f)));
			IdxS->SetPadding(FMargin(7.f, 0.f));

			UTextBlock* Count = MakeText(T, FText::GetEmpty(), Font(20.f, "Bold"), Ink());
			UOverlaySlot* CntS = O->AddChildToOverlay(Count);
			CntS->SetHorizontalAlignment(HAlign_Right);
			CntS->SetPadding(FMargin(7.f, 0.f));

			UTextBlock* Name = MakeText(T, FText::GetEmpty(), Font(20.f, "Medium"), Ink());
			Name->SetJustification(ETextJustify::Center);
			Name->SetAutoWrapText(true);
			UOverlaySlot* NS = O->AddChildToOverlay(Name);
			NS->SetHorizontalAlignment(HAlign_Center);
			NS->SetVerticalAlignment(VAlign_Center);
			NS->SetPadding(FMargin(6.f, 24.f, 6.f, 6.f));

			UTextBlock* Cd = MakeText(T, FText::GetEmpty(), Numeric(26.f), Ink());
			UOverlaySlot* CdS = O->AddChildToOverlay(Cd);
			CdS->SetHorizontalAlignment(HAlign_Center);
			CdS->SetVerticalAlignment(VAlign_Center);

			UBorder* Frame = MakePlate(T, O, FMargin(0.f), Plate(), 6.f);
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
		V->AddChildToVerticalBox(SlotRow)->SetPadding(FMargin(0.f, 10.f, 0.f, 0.f));

		Place(Root, V, FVector2D(1, 1), FVector2D(-EdgeMargin, -EdgeMargin));
	}

	// ── 아이템전 (docs/06 §6.9) — 모두 화면 가장자리. 중앙 60% 는 비웁니다 (docs/09 §9.4) ──
	{
		// 좌상단: 코인 · 경기 정보 (D-51 — 고도 판이 빠진 자리)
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
		CoinW->SetMinDesiredWidth(AltPanelInnerWidth);   // 긴 줄은 늘어남
		CoinW->SetContent(V);
		CreditsPlate = MakePlate(T, CoinW, FMargin(20.f, 10.f, 20.f, 10.f), Hex(TEXT("061222"), 0.5f), 14.f, Hex(TEXT("FFC23D"), 0.35f), 1.f);
		CreditsPlate->SetVisibility(ESlateVisibility::Collapsed);
		Place(Root, CreditsPlate, FVector2D(0, 0), FVector2D(EdgeMargin, 30.f));

		// 좌측: 내 알림 (획득·구매·사용)
		ToastText = MakeText(T, FText::GetEmpty(), Font(20.f, "Medium"), Ink());
		ToastPlate = MakePlate(T, ToastText, FMargin(16.f, 8.f), PlateDeep(), 12.f, Hex(TEXT("FFFFFF"), 0.12f), 1.f);
		ToastPlate->SetVisibility(ESlateVisibility::Collapsed);
		Place(Root, ToastPlate, FVector2D(0, 0), FVector2D(EdgeMargin, 136.f));   // 코인 판(높이 ~94) 아래

		// 우상단: 킬 피드
		KillFeedText = MakeText(T, FText::GetEmpty(), Font(20.f, "Medium"), Ink());
		KillFeedText->SetJustification(ETextJustify::Right);
		KillPlate = MakePlate(T, KillFeedText, FMargin(16.f, 8.f), PlateDeep(), 12.f, Hex(TEXT("FFFFFF"), 0.12f), 1.f);
		KillPlate->SetVisibility(ESlateVisibility::Collapsed);
		Place(Root, KillPlate, FVector2D(1, 0), FVector2D(-EdgeMargin, 86.f));   // 일시정지 힌트 아래

		// 아래 가운데 HP 위: 피격 경고 (W1 락온 · W2 조준 · W3 범위) · 봉인 · 차폐 — D-51: 위쪽은 방위 테이프 자리
		WarnText = MakeText(T, FText::GetEmpty(), Font(26.f, "Bold"), Lock());
		WarnText->SetJustification(ETextJustify::Center);
		WarnPlate = MakePlate(T, WarnText, FMargin(20.f, 6.f), PlateDeep(), 8.f, Lock(), 2.f);
		WarnPlate->SetVisibility(ESlateVisibility::Collapsed);
		Place(Root, WarnPlate, FVector2D(0.5, 1), FVector2D(0.f, -132.f));

		// 우하단 무장 칸 위: 무기점 · 정비소 (D-51 — 오른쪽 가운데는 고도 테이프 자리)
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
		Place(Root, Sized(T, ShopPlate, 380.f, 0.f), FVector2D(1, 1), FVector2D(-EdgeMargin, -278.f));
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

void UFPGHudWidget::SetDistancePanelVisible(bool bVisible, float InTopCenterHalfWidth)
{
	if (InTopCenterHalfWidth > 0.f) { TopCenterHalfWidth = InTopCenterHalfWidth; }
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
				const float W = Size - 20.f;
				SlotIcons[i]->SetBrushResourceObject(IconTex);
				SlotIcons[i]->SetDesiredSizeOverride(FVector2D(W, W * 0.62f));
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
			NameSlot->SetPadding(IconTex ? FMargin(3.f, 0.f, 3.f, 6.f) : FMargin(6.f, 24.f, 6.f, 6.f));
		}
		SlotNameTexts[i]->SetAutoWrapText(!IconTex);
		SlotNameTexts[i]->SetShadowOffset(FVector2D(0.f, 1.f));
		SlotNameTexts[i]->SetShadowColorAndOpacity(FLinearColor(0.f, 0.f, 0.f, IconTex ? 0.9f : 0.f));

		if (View.bEmpty)
		{
			SlotBorders[i]->SetBrush(RoundedBrush(Hex(TEXT("061222"), 0.22f), 6.f, Hex(TEXT("FFFFFF"), 0.18f), 1.f));
			SlotNameTexts[i]->SetText(LOCTEXT("EmptySlot", "비어 있음"));
			SlotNameTexts[i]->SetColorAndOpacity(FSlateColor(Hex(TEXT("FFFFFF"), 0.65f)));
			SlotCountTexts[i]->SetText(FText::GetEmpty());
		}
		else
		{
			SlotBorders[i]->SetBrush(bSelected
				? RoundedBrush(PlateDeep(), 6.f, Select(), 3.f)
				: RoundedBrush(Hex(TEXT("061222"), 0.5f), 6.f, Hex(TEXT("FFFFFF"), 0.2f), 1.f));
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

APawn* UFPGHudWidget::GetHudPawn() const
{
	if (AFPGAircraftPawn* P = ViewPawnOverride.Get()) { return P; }
	return GetOwningPlayerPawn();
}

UFlightMovementComponent* UFPGHudWidget::GetMovement() const
{
	const AFPGAircraftPawn* Aircraft = Cast<AFPGAircraftPawn>(GetHudPawn());
	return Aircraft ? Aircraft->GetFlightMovement() : nullptr;
}

UFPGHealthComponent* UFPGHudWidget::GetHealthComp() const
{
	const AFPGAircraftPawn* Aircraft = Cast<AFPGAircraftPawn>(GetHudPawn());
	return Aircraft ? Aircraft->GetHealth() : nullptr;
}

void UFPGHudWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	PaintTime += InDeltaTime;
	TickSignals(InDeltaTime);
	TickGuide();
	TickCombat(InDeltaTime);
	TickDrones();

	const UFlightMovementComponent* Movement = GetMovement();
	if (!Movement || !HpBar) { return; }

	const FFPGMoveState State = Movement->GetStateSnapshot();
	const FFPGFlightParams Params = Movement->GetEffectiveParams();

	// ── 비행 거리 (표시 전용) ──
	APawn* Pawn = GetHudPawn();
	if (TrackedPawn.Get() != Pawn)
	{
		TrackedPawn = Pawn;
		LastPawnLocation = State.Location;
		DistanceCm = 0.0;
		SpawnedAt = PaintTime;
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
	CachedClimbMs = State.Velocity.Z / 100.f;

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
	CachedSpeedKmh = Movement->GetSpeed() * UUPerSecToKmh;

	// ── 키 안내 — 출격(기체 바뀜) 뒤 10초 또렷, 그 뒤 옅게 ──
	{
		const float Since = PaintTime - SpawnedAt;
		const float Op = Since < HintFullSeconds ? 1.f : FMath::Lerp(1.f, HintDimOpacity, FMath::Clamp(Since - HintFullSeconds, 0.f, 1.f));
		if (PauseHint)  { PauseHint->SetRenderOpacity(Op); }
		if (WeaponHint) { WeaponHint->SetRenderOpacity(Op); }
	}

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
			HpPenaltyText->SetColorAndOpacity(FSlateColor(Damage == EDamageState::Healthy ? Boost() : TextColor));
			HpPenaltyText->SetText(FText::FromString(TEXT("· ") + FString::Join(Parts, TEXT(" · "))));
		}
		else
		{
			HpPenaltyText->SetVisibility(ESlateVisibility::Collapsed);
		}
	}

	// ── 부스트 ──
	const float BoostLeft = Movement->GetBoostRemaining();
	const float BoostCd = Movement->GetBoostCooldownRemaining();
	// 속도 테이프 아래에 그립니다 (PaintBoost). 값은 읽기만 (P3).
	if (BoostLeft > 0.f)
	{
		CachedBoostRatio = BoostLeft / FMath::Max(Params.BoostDuration, 0.01f);
		CachedBoostState = 1;
		CachedBoostSeconds = BoostLeft;
	}
	else if (BoostCd > 0.f)
	{
		CachedBoostRatio = 1.f - BoostCd / FMath::Max(Params.BoostCooldown, 0.01f);
		CachedBoostState = 2;
		CachedBoostSeconds = BoostCd;
	}
	else
	{
		CachedBoostRatio = 1.f;
		CachedBoostState = 0;
		CachedBoostSeconds = 0.f;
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
	if (bMapOpen) { return LayerId; }   // 전체 지도와 겹치지 않게 (D-69)
	int32 Layer = Super::NativePaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled);

	if (bCachedCritical) { PaintCriticalFrame(AllottedGeometry, OutDrawElements, ++Layer); }
	if (bShowSafeZone)   { PaintSafeZone(AllottedGeometry, OutDrawElements, ++Layer); }

	if (GetMovement())
	{
		PaintAttitude(AllottedGeometry, OutDrawElements, ++Layer);
		PaintMinimap(AllottedGeometry, OutDrawElements, ++Layer);
		Layer += 4;
		if (DroneView.bActive) { PaintDrones(AllottedGeometry, OutDrawElements, Layer); Layer += 4; }
		if (DroneView.bActive && DroneView.bCam) { PaintDroneCam(AllottedGeometry, OutDrawElements, Layer); Layer += 6; }
		PaintGaugeTapes(AllottedGeometry, OutDrawElements, Layer);
		Layer += 6;
		PaintHeadingTape(AllottedGeometry, OutDrawElements, Layer);
		Layer += 3;
	}
	PaintRoster(AllottedGeometry, OutDrawElements, Layer);   // 관전 중에도 보이게 — 비행 여부와 무관
	Layer += 5;
	PaintCombat(AllottedGeometry, OutDrawElements, ++Layer);   // 조준점·록온·경고 (D-54)
	Layer += 8;
	PaintSignals(AllottedGeometry, OutDrawElements, Layer);
	Layer += 8;
	if (GetMovement()) { PaintGuide(AllottedGeometry, OutDrawElements, Layer); }   // 추적 비행 (D-72)
	return Layer + 6;
}

void UFPGHudWidget::SetMapOpen(bool bOpen)
{
	bMapOpen = bOpen;
	// 텍스트·판·슬롯은 UMG 자식이라 따로 숨깁니다. 이 위젯의 틱은 계속 돌아 값(경고·레이더 표식)은 갱신됩니다.
	if (WidgetTree && WidgetTree->RootWidget) { WidgetTree->RootWidget->SetVisibility(bOpen ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible); }
}

FString UFPGHudWidget::GetWarningText(FLinearColor& OutColor) const
{
	if (!WarnText || !WarnPlate || WarnPlate->GetVisibility() == ESlateVisibility::Collapsed) { return FString(); }
	OutColor = WarnText->GetColorAndOpacity().GetSpecifiedColor();
	return WarnText->GetText().ToString();
}

void UFPGHudWidget::PaintAttitude(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const
{
	const FVector2f C = FVector2f(Geo.GetLocalSize()) * 0.5f;
	// D-51 — 계기 선 색 (조준점만 흰색으로 남겨 가장 먼저 눈에 띄게)
	const FLinearColor W = Gauge();
	const FLinearColor Dim = GaugeDim();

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

	const float HorizonY = FMath::Clamp(CachedPitchDeg * PitchPxPerDeg, -220.f, 220.f);
	Line(Out, Layer, Geo, P(-360.f, HorizonY), P(-110.f, HorizonY), W, 3.f);
	Line(Out, Layer, Geo, P(110.f, HorizonY),  P(360.f, HorizonY), W, 3.f);
	// 안쪽 끝을 아래로 꺾어 "수평선"임을 사다리와 구별
	Line(Out, Layer, Geo, P(-110.f, HorizonY), P(-110.f, HorizonY + 12.f), W, 3.f);
	Line(Out, Layer, Geo, P(110.f, HorizonY),  P(110.f, HorizonY + 12.f), W, 3.f);

	// 피치 사다리 ±10° — 위(+)는 실선, 아래(−)는 점선, 끝 꺾임이 수평선 쪽을 가리킴
	for (const float LadderDeg : { 10.f, -10.f })
	{
		const float Y = (CachedPitchDeg - LadderDeg) * PitchPxPerDeg;
		if (FMath::Abs(Y) > 250.f) { continue; }
		if (LadderDeg > 0.f)
		{
			Line(Out, Layer, Geo, P(-84.f, Y), P(-160.f, Y), Dim, 2.f);
			Line(Out, Layer, Geo, P(84.f, Y),  P(160.f, Y),  Dim, 2.f);
		}
		else
		{
			for (float X = 84.f; X < 160.f; X += 20.f)
			{
				Line(Out, Layer, Geo, P(-X, Y), P(-(X + 11.f), Y), Dim, 2.f);
				Line(Out, Layer, Geo, P(X, Y),  P(X + 11.f, Y),    Dim, 2.f);
			}
		}
		const float Hook = LadderDeg > 0.f ? 10.f : -10.f;
		Line(Out, Layer, Geo, P(-84.f, Y), P(-84.f, Y + Hook), Dim, 2.f);
		Line(Out, Layer, Geo, P(84.f, Y),  P(84.f, Y + Hook),  Dim, 2.f);
		const FString Label = FString::Printf(TEXT("%d"), static_cast<int32>(LadderDeg));
		Text(Out, Layer, Geo, Label, P(-178.f, Y), Numeric(20.f), Dim, 1.f, 0.5f);
		Text(Out, Layer, Geo, Label, P(178.f, Y),  Numeric(20.f), Dim, 0.f, 0.5f);
	}
}

void UFPGHudWidget::PaintMinimap(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const
{
	const FVector2f Size = FVector2f(Geo.GetLocalSize());
	const float R = MinimapSize * 0.5f;
	const FVector2f M(EdgeMargin + R, Size.Y - EdgeMargin - R);

	static const FSlateBrush Disc = RoundedBrush(Hex(TEXT("061222"), 0.55f), R, Hex(TEXT("A8F5DC"), 0.45f), 2.f);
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
	// D-51 — 테두리 방위 눈금 (10° 마다, 90° 는 길게). 지도와 함께 돌아 위쪽 눈금이 곧 내 방위.
	for (int32 D = 0; D < 360; D += 10)
	{
		const bool bMajor = (D % 90 == 0);
		const FVector2f Dir = Rotate(FVector2f(0.f, -1.f), MapRot + D);
		Line(Out, Layer + 1, Geo, M + Dir * (R - 1.f), M + Dir * (R - (bMajor ? 13.f : 6.f)), bMajor ? Gauge() : GaugeDim(), 2.f);
	}
	const FVector2f NorthPos = M + Rotate(FVector2f(0.f, -R + 26.f), MapRot);
	Text(Out, Layer + 1, Geo, TEXT("N"), NorthPos, Numeric(20.f), Ink(), 0.5f, 0.5f);
	// 축척 — 테두리가 나타내는 거리
	Text(Out, Layer + 1, Geo, FString::Printf(TEXT("%.0f km"), MinimapRangeM / 1000.f), M + FVector2f(R + 10.f, R - 14.f), Numeric(18.f), GaugeDim(), 0.f, 0.5f);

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
			if (Mk.Role.Role != EFPGMarkRole::None)   // 역할 마크 (D-70)
			{
				FPGRoleMarks::Mark(Out, Layer + 2, Geo, C, (Mk.Kind == FFPGMinimapMark::EKind::Enemy ? 0.88f : 1.f) * (bEdge ? 0.8f : 1.f), Mk.Role, Mk.Color, MapRot + Mk.YawDeg, PaintTime);
				break;
			}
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
			if (MinimapSelfRole.Role != EFPGMarkRole::None)   // 본부 = 성채, 목표 본부는 파동 + 도는 점선 (D-70)
			{
				const bool bTarget = Mk.Kind == FFPGMinimapMark::EKind::TargetBase;
				const float S = bEdge ? 0.8f : 1.f;
				FPGRoleMarks::Dot(Out, Layer + 2, Geo, C, 14.f * S, FPGRoleMarks::DarkColor(0.7f));
				FPGRoleMarks::Castle(Out, Layer + 3, Geo, C + FVector2f(0.f, 1.f), 0.9f * S, Mk.Color, FPGRoleMarks::DarkColor());
				if (bTarget)
				{
					FPGRoleMarks::DashRing(Out, Layer + 3, Geo, C, 16.f * S, Mk.Color, 2.f, PaintTime * 0.8f);
					const float T = FMath::Frac(PaintTime * 0.7f);
					Circle(Out, Layer + 3, Geo, C, (16.f + 8.f * T) * S, Mk.Color.CopyWithNewOpacity(1.f - T), 1.5f, 28);
				}
				break;
			}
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

	// 팀 신호 (D-50) — 범위 밖이면 테두리에 붙여 방향을 보여 줍니다
	for (const FSignalView& V : SignalViews)
	{
		const FVector D = (V.World - MinimapSelf) / 100.f;
		FVector2f P(float(D.Y), float(-D.X));
		P *= Usable / MinimapRangeM;
		if (P.Size() > Usable) { P *= Usable / P.Size(); }
		const float Left = V.Signal.EndTime - PaintTime;
		FPGSignalPaint::Marker(Out, Layer + 2, Geo, M + Rotate(P, MapRot), 11.f, V.Signal.Kind, V.Signal.Color, FMath::Clamp(Left, 0.25f, 1.f));
	}

	// 드론 운용기 (D-76) — 정찰된 적(빨간 마름모 + 퍼지는 고리, 범위 밖이면 테두리) · 내 드론(민트 점)
	{
		auto ToMap = [&](const FVector& World, bool bClamp, bool& bOut) -> FVector2f
		{
			const FVector D = (World - MinimapSelf) / 100.f;
			FVector2f P(float(D.Y), float(-D.X));
			P *= Usable / MinimapRangeM;
			bOut = P.Size() > Usable;
			if (bOut && bClamp) { P *= Usable / P.Size(); }
			return M + Rotate(P, MapRot);
		};
		const FLinearColor SpotCol = HpCritical();
		const float Pulse = FMath::Frac(PaintTime * 1.2f);
		for (const FVector& W : DroneView.Spotted)
		{
			bool bOut = false;
			const FVector2f C = ToMap(W, true, bOut);
			const float S = bOut ? 5.f : 7.f;
			Poly(Out, Layer + 3, Geo, { C + FVector2f(0.f, -S), C + FVector2f(S, 0.f), C + FVector2f(0.f, S), C + FVector2f(-S, 0.f), C + FVector2f(0.f, -S) }, SpotCol, 2.5f);
			if (!bOut) { Circle(Out, Layer + 3, Geo, C, 8.f + 10.f * Pulse, SpotCol.CopyWithNewOpacity(0.8f * (1.f - Pulse)), 1.5f, 20); }
		}
		for (int32 i = 0; i < DroneView.Drones.Num(); ++i)
		{
			bool bOut = false;
			const FVector2f C = ToMap(DroneView.Drones[i], true, bOut);
			const bool bStrike = DroneView.Striking.IsValidIndex(i) && DroneView.Striking[i];
			Box(Out, Layer + 3, Geo, C - FVector2f(3.f, 3.f), FVector2f(6.f, 6.f), bStrike ? Lock() : Gauge());
		}
	}

	// 추적 비행 목표 (D-72) — 가운데에서 목표 쪽 선 + 마름모 (범위 밖이면 테두리에)
	if (GuideView.bActive)
	{
		const FVector D = (GuideView.World - MinimapSelf) / 100.f;
		FVector2f P(float(D.Y), float(-D.X));
		P *= Usable / MinimapRangeM;
		if (P.Size() > Usable) { P *= Usable / P.Size(); }
		const FVector2f G = M + Rotate(P, MapRot);
		Line(Out, Layer + 2, Geo, M, G, FLinearColor(GuideView.Color.R, GuideView.Color.G, GuideView.Color.B, 0.55f), 2.f);
		Poly(Out, Layer + 3, Geo, { G + FVector2f(0.f, -8.f), G + FVector2f(8.f, 0.f), G + FVector2f(0.f, 8.f), G + FVector2f(-8.f, 0.f), G + FVector2f(0.f, -8.f) }, GuideView.Color, 2.5f);
	}

	if (MinimapSelfRole.Role != EFPGMarkRole::None)
	{
		FPGRoleMarks::Mark(Out, Layer + 7, Geo, M, 1.f, MinimapSelfRole, MinimapSelfColor, ArrowRot, PaintTime, true);
		return;
	}
	const FLinearColor SelfCol = MinimapSelfColor.A > 0.f ? MinimapSelfColor : Ink();
	Poly(Out, Layer + 3, Geo, { A(0, -16), A(12, 12), A(0, 6), A(-12, 12), A(0, -16) }, SelfCol, 3.f);
}

namespace
{
	/** 그림자 글자 — 흰 구름·석양 위에서도 계기 숫자 윤곽이 남게 (UMG MakeText 의 그림자와 같은 값). */
	void ShadowText(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo, const FString& Str,
		const FVector2f& Pos, const FSlateFontInfo& FontInfo, const FLinearColor& Color, float AlignX = 0.f, float AlignY = 0.f)
	{
		Text(Out, Layer, Geo, Str, Pos + FVector2f(0.f, 1.5f), FontInfo, FPGHud::Hex(TEXT("000814"), 0.55f * Color.A), AlignX, AlignY);
		Text(Out, Layer + 1, Geo, Str, Pos, FontInfo, Color, AlignX, AlignY);
	}

	/** 사각 테두리 (선 4개). */
	void Frame(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo, const FVector2f& Pos, const FVector2f& Size, const FLinearColor& Color, float Thickness)
	{
		Poly(Out, Layer, Geo, { Pos, Pos + FVector2f(Size.X, 0.f), Pos + Size, Pos + FVector2f(0.f, Size.Y), Pos }, Color, Thickness);
	}

}

void UFPGHudWidget::PaintGaugeTapes(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const
{
	// D-55 — 세로 테이프 대신 상단 비행 거리 판 양옆에 수치만 (대장 예시 이미지, 2026-12-09).
	//   왼쪽: "속도  648" + 아래 "km/h" · 그 아래 부스트 / 오른쪽: "3,500 m" + 아래 "고도" · 그 아래 승강률
	const FVector2f Size = FVector2f(Geo.GetLocalSize());
	const float Cx = Size.X * 0.5f;
	const float Half = FMath::Max(TopCenterHalfWidth, 120.f);
	const float SpdR = Cx - Half - TopReadoutGap;   // 속도 수치 오른쪽 끝
	const float AltL = Cx + Half + TopReadoutGap;   // 고도 수치 왼쪽 끝
	const float NumY = TopReadoutY;                 // 큰 숫자 세로 가운데
	const float SubY = NumY + 34.f;                 // 단위 · 이름 줄

	// 부스트 중엔 속도 숫자를 부스트 색, 낮은 고도(150 m 아래)는 고도 숫자를 경고 색 + 깜빡임
	const FLinearColor SpeedC = CachedBoostState == 1 ? Boost() : Ink();
	FLinearColor AltC = Ink();
	if (CachedAltitudeM < 150.f)
	{
		AltC = HpCritical();
		AltC.A = 0.6f + 0.4f * FMath::Abs(FMath::Sin(PaintTime * 5.f));
	}
	const FSlateFontInfo NumFont = Numeric(52.f);
	const FSlateFontInfo LabelFont = Font(20.f, "Bold");
	const FSlateFontInfo UnitFont = Numeric(20.f);

	// ── 속도 ──
	const FString Spd = FText::AsNumber(FMath::RoundToInt(CachedSpeedKmh)).ToString();
	const float SpdW = MeasureText(Spd, NumFont).X;
	ShadowText(Out, Layer + 1, Geo, Spd, FVector2f(SpdR, NumY), NumFont, SpeedC, 1.f, 0.5f);
	ShadowText(Out, Layer + 1, Geo, TEXT("속도"), FVector2f(SpdR - SpdW - 12.f, NumY - 6.f), LabelFont, Gauge(), 1.f, 0.5f);
	ShadowText(Out, Layer + 1, Geo, TEXT("km/h"), FVector2f(SpdR, SubY), UnitFont, GaugeDim(), 1.f, 0.5f);

	// ── 고도 ──
	const FString Alt = FText::AsNumber(FMath::RoundToInt(CachedAltitudeM)).ToString();
	const float AltW = MeasureText(Alt, NumFont).X;
	ShadowText(Out, Layer + 1, Geo, Alt, FVector2f(AltL, NumY), NumFont, AltC, 0.f, 0.5f);
	ShadowText(Out, Layer + 1, Geo, TEXT("m"), FVector2f(AltL + AltW + 8.f, NumY + 8.f), Numeric(24.f), GaugeDim(), 0.f, 0.5f);
	ShadowText(Out, Layer + 1, Geo, TEXT("고도"), FVector2f(AltL + AltW + 8.f, SubY), LabelFont, Gauge(), 0.f, 0.5f);

	// ── 속도 아래: 부스트 ──
	{
		const float Y = SubY + 30.f;
		const float BarW = 170.f;   // 팀전 왼쪽 위 역할 판과 안 닿게 좁게 — 키 이름도 이 폭 안에
		const float X0 = SpdR - BarW;
		const FString State = CachedBoostState == 0 ? FString(TEXT("준비")) : FString::Printf(TEXT("%.1fs"), CachedBoostSeconds);
		const FSlateFontInfo BoostFont = Font(18.f, "Bold");
		ShadowText(Out, Layer + 1, Geo, TEXT("부스트"), FVector2f(X0, Y), BoostFont, Gauge(), 0.f, 0.5f);
		const float KeyX = X0 + MeasureText(TEXT("부스트"), BoostFont).X + 8.f;
		ShadowText(Out, Layer + 1, Geo, State, FVector2f(SpdR, Y), Numeric(18.f), CachedBoostState == 2 ? InkSub() : Ink(), 1.f, 0.5f);
		const FVector2f BarPos(X0, Y + 16.f), BarSize(BarW, 6.f);
		Box(Out, Layer, Geo, BarPos, BarSize, GaugeBox());
		Box(Out, Layer + 1, Geo, BarPos, FVector2f(BarSize.X * FMath::Clamp(CachedBoostRatio, 0.f, 1.f), BarSize.Y),
			CachedBoostState == 2 ? Hex(TEXT("8A96A8")) : Boost());
		const FFPGKeyBindings Keys;
		// 키 이름은 "부스트" 바로 뒤 — 출격 10초 뒤 다른 키 안내와 함께 옅어짐
		const float HintOp = FMath::Lerp(1.f, HintDimOpacity, FMath::Clamp(PaintTime - SpawnedAt - HintFullSeconds, 0.f, 1.f));
		FLinearColor KeyC = GaugeDim(); KeyC.A *= HintOp;
		ShadowText(Out, Layer + 1, Geo, KeyLabel(Keys.Boost).ToString(), FVector2f(KeyX, Y), Numeric(16.f), KeyC, 0.f, 0.5f);
	}

	// ── 고도 아래: 승강률 ──
	{
		const float Y = SubY + 30.f;
		const float X = AltL;
		if (FMath::Abs(CachedClimbMs) < 0.5f)
		{
			ShadowText(Out, Layer + 1, Geo, TEXT("수평"), FVector2f(X, Y), Font(18.f, "Medium"), InkSub(), 0.f, 0.5f);
		}
		else
		{
			const bool bUp = CachedClimbMs > 0.f;
			const FLinearColor C = bUp ? Climb() : InkSub();
			const float S = bUp ? -1.f : 1.f;
			Poly(Out, Layer + 1, Geo, { FVector2f(X, Y - S * 5.f), FVector2f(X + 8.f, Y + S * 6.f), FVector2f(X + 16.f, Y - S * 5.f) }, C, 2.5f);
			ShadowText(Out, Layer + 1, Geo, FString::Printf(TEXT("%d m/s"), FMath::RoundToInt(FMath::Abs(CachedClimbMs))), FVector2f(X + 26.f, Y), Numeric(18.f), C, 0.f, 0.5f);
		}
	}
}

void UFPGHudWidget::FillMateFromPawn(FFPGHudMate& Mate, const AActor* Pawn, const FVector& From)
{
	const AFPGAircraftPawn* P = Cast<AFPGAircraftPawn>(Pawn);
	const UFPGHealthComponent* Hp = P ? P->GetHealth() : nullptr;
	if (!P || !Hp || Hp->GetDamageState() == EDamageState::Dead)
	{
		Mate.bAlive = false;
		Mate.HpRatio = 0.f;
		return;
	}
	Mate.HpRatio = Hp->GetHealthRatio();
	const EDamageState D = Hp->GetDamageState();
	Mate.DamageLevel = D == EDamageState::Critical ? 2 : (D == EDamageState::Damaged ? 1 : 0);
	Mate.DistanceM = FVector::Dist(P->GetActorLocation(), From) / 100.f;
}

namespace
{
	/** 아군 현황 카드 묶음의 자리 (머리글 제외). 칠하기와 화면 밖 화살표 비키기가 같은 값을 씁니다. */
	FBox2f RosterBox(const FVector2f& Size, int32 N)
	{
		// 중앙 60% 경계 왼쪽 빈자리 — 좁은 화면에선 카드를 줄입니다 (D-55 로 속도 테이프가 위로 올라감)
		const float W = FMath::Clamp(Size.X * 0.2f - 24.f - EdgeMargin, 150.f, RosterCardWidth);
		const float Total = N * RosterCardHeight + (N - 1) * RosterCardGap;
		// 세로 가운데보다 조금 위 — 위 코인/역할 판, 아래 신호 알림(미니맵 위 최대 4줄, 위 끝 ~617px)과 안 겹치게
		const float Y = FMath::Max(260.f, Size.Y * 0.5f - 60.f - Total * 0.5f);
		return FBox2f(FVector2f(EdgeMargin, Y), FVector2f(EdgeMargin + W, Y + Total));
	}
}

void UFPGHudWidget::GetLeftPanelBoxes(const FVector2f& Size, TArray<FBox2f>& Out) const
{
	if (Roster.Num() > 0 && GFrameCounter <= RosterFedFrame + RosterStaleFrames)
	{
		FBox2f B = RosterBox(Size, Roster.Num());
		B.Min.Y -= 30.f;   // 머리글 "아군 3/4"
		Out.Add(B.ExpandBy(6.f));
	}
	Out.Add(FBox2f(FVector2f(EdgeMargin, Size.Y - EdgeMargin - MinimapSize), FVector2f(EdgeMargin + MinimapSize, Size.Y - EdgeMargin)));
}

FVector2f UFPGHudWidget::PullClear(const TArray<FBox2f>& Taken, FVector2f At, const FVector2f& Dir, float R, float LabelBack, const FVector2f& LabelHalf, FBox2f* OutBounds)
{
	FBox2f Bounds;
	for (int32 Step = 0; ; ++Step)
	{
		const FVector2f L = At - Dir * LabelBack;
		Bounds = FBox2f(FVector2f(FMath::Min(At.X - R, L.X - LabelHalf.X), FMath::Min(At.Y - R, L.Y - LabelHalf.Y)),
			FVector2f(FMath::Max(At.X + R, L.X + LabelHalf.X), FMath::Max(At.Y + R, L.Y + LabelHalf.Y)));
		if (Step >= 40 || !Taken.ContainsByPredicate([&Bounds](const FBox2f& B) { return B.Intersect(Bounds); })) { break; }
		At -= Dir * 10.f;
	}
	if (OutBounds) { *OutBounds = Bounds; }
	return At;
}

void UFPGHudWidget::PaintRoster(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const
{
	// 왼쪽 아군 현황 (D-53) — 롤처럼 화면 왼쪽에 팀원 칸을 세로로. 값은 읽기만 합니다 (P3).
	if (Roster.Num() == 0 || GFrameCounter > RosterFedFrame + RosterStaleFrames) { return; }
	const FVector2f Size = FVector2f(Geo.GetLocalSize());
	const int32 N = Roster.Num();
	const FBox2f Panel = RosterBox(Size, N);
	const float W = Panel.GetSize().X;
	const float H = RosterCardHeight;
	float Y = Panel.Min.Y;
	const float X = EdgeMargin;

	// 머리글 "아군 3/4" — 왼쪽에 모아 속도 테이프 제목과 떨어지게
	int32 Alive = 0;
	for (const FFPGHudMate& M : Roster) { Alive += M.bAlive ? 1 : 0; }
	const FSlateFontInfo HeadFont = Font(18.f, "Bold");
	const FString Head = RosterTitle.IsEmpty() ? FString(TEXT("아군")) : RosterTitle;
	ShadowText(Out, Layer + 1, Geo, Head, FVector2f(X + 2.f, Y - 18.f), HeadFont, Gauge(), 0.f, 0.5f);
	ShadowText(Out, Layer + 1, Geo, FString::Printf(TEXT("%d/%d"), Alive, N), FVector2f(X + 2.f + MeasureText(Head, HeadFont).X + 10.f, Y - 18.f),
		Numeric(18.f), GaugeDim(), 0.f, 0.5f);

	const FSlateFontInfo NameFont = Font(18.f, "Bold");
	const FSlateFontInfo SubFont = Numeric(16.f);
	for (const FFPGHudMate& M : Roster)
	{
		const FVector2f P(X, Y);
		Y += H + RosterCardGap;

		// 판 — 관전 중인 기체는 선택 색 테두리, 심각 손상은 붉게 깜빡
		FLinearColor Edge = PlateEdge();
		float EdgeW = 1.f;
		if (M.bFocus) { Edge = Select(); EdgeW = 2.f; }
		else if (M.bAlive && M.DamageLevel >= 2)
		{
			Edge = HpCritical();
			Edge.A = 0.45f + 0.45f * FMath::Abs(FMath::Sin(PaintTime * 5.f));
			EdgeW = 2.f;
		}
		const FSlateBrush Card = RoundedBrush(Hex(TEXT("061222"), M.bAlive ? 0.62f : 0.45f), 8.f, Edge, EdgeW);
		RoundBox(Out, Layer, Geo, P, FVector2f(W, H), Card);

		// 칸 머리 — 역할 색 네모 + 약칭 (죽으면 회색 + X)
		const float B = H - 12.f;
		const FVector2f BP = P + FVector2f(6.f, 6.f);
		const FLinearColor BC = M.bAlive ? FLinearColor(M.BadgeColor.R, M.BadgeColor.G, M.BadgeColor.B, 0.9f) : Hex(TEXT("4A5462"), 0.8f);
		RoundBox(Out, Layer + 1, Geo, BP, FVector2f(B, B), RoundedBrush(BC, 6.f));
		ShadowText(Out, Layer + 2, Geo, M.Badge, BP + FVector2f(B, B) * 0.5f, Font(M.Badge.Len() > 1 ? 15.f : 20.f, "Bold"),
			M.bAlive ? Ink() : InkSub(), 0.5f, 0.5f);
		if (!M.bAlive)
		{
			const FLinearColor XC = HpCritical();
			Line(Out, Layer + 4, Geo, BP + FVector2f(8.f, 8.f), BP + FVector2f(B - 8.f, B - 8.f), XC, 3.f);
			Line(Out, Layer + 4, Geo, BP + FVector2f(B - 8.f, 8.f), BP + FVector2f(8.f, B - 8.f), XC, 3.f);
		}
		// 아군 시점 숫자 키 (D-63) — 칸 머리 왼쪽 위 모서리에 작은 키캡 (이름 칸 폭을 쓰지 않음)
		if (M.ViewKey > 0)
		{
			const float K = 17.f;
			const FVector2f KP = BP - FVector2f(5.f, 5.f);
			RoundBox(Out, Layer + 5, Geo, KP, FVector2f(K, K), RoundedBrush(Hex(TEXT("061222"), 0.92f), 4.f, M.bFocus ? Select() : Ink(), 1.f));
			ShadowText(Out, Layer + 6, Geo, FString::FromInt(M.ViewKey), KP + FVector2f(K, K) * 0.5f, Font(12.f, "Bold"),
				M.bFocus ? Select() : Ink(), 0.5f, 0.5f);
		}

		// 이름 + 거리
		const float Tx = BP.X + B + 10.f;
		const float Right = P.X + W - 10.f;
		FString Dist;
		if (M.bAlive && M.DistanceM >= 0.f)
		{
			Dist = M.DistanceM < 1000.f ? FString::Printf(TEXT("%dm"), FMath::RoundToInt(M.DistanceM)) : FString::Printf(TEXT("%.1fkm"), M.DistanceM / 1000.f);
		}
		const float DistW = Dist.IsEmpty() ? 0.f : MeasureText(Dist, SubFont).X + 8.f;
		FString Name = M.Name;
		while (Name.Len() > 1 && MeasureText(Name, NameFont).X > Right - Tx - DistW) { Name.LeftChopInline(1); }
		const float NameY = P.Y + 17.f;
		FLinearColor NameC = M.bAlive ? Ink() : InkSub();
		if (!M.bAlive) { NameC.A = 0.6f; }
		ShadowText(Out, Layer + 2, Geo, Name, FVector2f(Tx, NameY), NameFont, NameC, 0.f, 0.5f);
		if (!Dist.IsEmpty()) { ShadowText(Out, Layer + 2, Geo, Dist, FVector2f(Right, NameY), SubFont, InkSub(), 1.f, 0.5f); }

		// HP 막대 (죽으면 "격추")
		const FVector2f BarPos(Tx, P.Y + H - 18.f), BarSize(Right - Tx, 8.f);
		if (M.bAlive)
		{
			const FLinearColor Fill = M.DamageLevel >= 2 ? HpCritical() : (M.DamageLevel == 1 ? HpDamaged() : HpHealthy());
			Box(Out, Layer + 1, Geo, BarPos, BarSize, GaugeBox());
			Box(Out, Layer + 2, Geo, BarPos, FVector2f(BarSize.X * FMath::Clamp(M.HpRatio, 0.f, 1.f), BarSize.Y), Fill);
			Frame(Out, Layer + 3, Geo, BarPos, BarSize, Hex(TEXT("FFFFFF"), 0.18f), 1.f);
		}
		else
		{
			ShadowText(Out, Layer + 2, Geo, TEXT("격추"), FVector2f(Tx, BarPos.Y + 4.f), Font(16.f, "Bold"), Hex(TEXT("FF7A88")), 0.f, 0.5f);
		}
	}
}

void UFPGHudWidget::PaintHeadingTape(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const
{
	// 위 가운데 방위 — 북 = 월드 +X, Yaw 양수 = 시계 방향 (미니맵과 같은 M1 임시 규약)
	const FVector2f Size = FVector2f(Geo.GetLocalSize());
	const float Cx = Size.X * 0.5f;
	const float Y = HeadingTapeBaseY;
	const float Heading = FMath::Fmod(CachedYawDeg + 360.f, 360.f);
	const float PxPerDeg = HeadingTapeWidth / HeadingTapeSpanDeg;
	const float Half = HeadingTapeSpanDeg * 0.5f;

	for (int32 D = FMath::CeilToInt((Heading - Half) / 5.f) * 5; D <= Heading + Half; D += 5)
	{
		const float Off = D - Heading;
		const float X = Cx + Off * PxPerDeg;
		const float Fade = FMath::Clamp((Half - FMath::Abs(Off)) / 12.f, 0.f, 1.f);   // 양끝은 옅게
		const bool bMajor = (D % 15 == 0);
		FLinearColor C = bMajor ? Gauge() : GaugeDim();
		C.A *= Fade;
		Line(Out, Layer, Geo, FVector2f(X, Y), FVector2f(X, Y - (bMajor ? 16.f : 9.f)), C, 2.f);
		if (D % 30 == 0)
		{
			const int32 Dd = ((D % 360) + 360) % 360;
			const TCHAR* Cardinal = Dd == 0 ? TEXT("N") : Dd == 90 ? TEXT("E") : Dd == 180 ? TEXT("S") : Dd == 270 ? TEXT("W") : nullptr;
			const FString Label = Cardinal ? FString(Cardinal) : FString::Printf(TEXT("%02d"), Dd / 10);
			FLinearColor Lc = Cardinal ? Ink() : GaugeDim();
			Lc.A *= Fade;
			ShadowText(Out, Layer, Geo, Label, FVector2f(X, Y - 32.f), Numeric(20.f), Lc, 0.5f, 0.5f);
		}
	}

	// 현재 방위 상자 + 위를 가리키는 꺾쇠
	const FVector2f BoxPos(Cx - 38.f, Y + 8.f), BoxSize(76.f, 32.f);
	Box(Out, Layer + 1, Geo, BoxPos, BoxSize, GaugeBox());
	Frame(Out, Layer + 2, Geo, BoxPos, BoxSize, Gauge(), 2.f);
	Poly(Out, Layer + 2, Geo, { FVector2f(Cx - 8.f, Y + 8.f), FVector2f(Cx, Y), FVector2f(Cx + 8.f, Y + 8.f) }, Gauge(), 2.5f);
	ShadowText(Out, Layer + 2, Geo, FString::Printf(TEXT("%03d"), FMath::RoundToInt(Heading) % 360), FVector2f(Cx, Y + 24.f), Numeric(24.f), Ink(), 0.5f, 0.5f);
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
	AFPGAircraftPawn* Pawn = Cast<AFPGAircraftPawn>(GetHudPawn());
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

		// 킬 피드는 전투 알림 화면(UFPGCombatFeedWidget, D-73)이 팀 색·무기·도움과 함께 그립니다 — 옛 글자 판은 숨김
		KillPlate->SetVisibility(ESlateVisibility::Collapsed);
	}

	// ── 경고 ──
	{
		const EFPGWarn W = L->GetWarnings();
		FString Text;
		FLinearColor Color = Lock();
		if (EnumHasAnyFlags(W, EFPGWarn::Aim))       { Text = TEXT("조준 경고 — 회피하거나 차폐"); Color = HpCritical(); }
		else if (EnumHasAnyFlags(W, EFPGWarn::Lock)) { Text = TEXT("록온 당함 — 플레어·연막으로 끊기"); Color = Lock(); }
		else if (EnumHasAnyFlags(W, EFPGWarn::Area)) { Text = TEXT("EMP 범위 — 400 m 밖으로"); Color = Hex(TEXT("B57BFF")); }
		else if (L->IsSealed())                      { Text = TEXT("EMP 봉인 — 부스트·아이템 사용 불가"); Color = Hex(TEXT("B57BFF")); }
		else if (Pawn->GetHealth() && Pawn->GetHealth()->IsShielded()) { Text = TEXT("차폐 필드 — 공격 불가"); Color = Boost(); }
		else if (L->IsBlinded())                     { Text = TEXT("연막 — 락온 불가"); Color = InkSub(); }
		// 긴급 경보 판(D-75)이 떠 있으면 같은 자리의 록온·조준 문구는 그 판이 대신 (겹치지 않게)
		if (Combat.ThreatKind != EFPGThreatKind::None && Combat.ThreatBannerAlpha > 0.01f && EnumHasAnyFlags(W, EFPGWarn::Aim | EFPGWarn::Lock)) { Text.Reset(); }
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
// 팀 신호 (D-50) — 화면 마커 · 방향 화살표 · 알림 · 비행 중 신호 휠
// ─────────────────────────────────────────────────────────────

void UFPGHudWidget::NativeConstruct()
{
	Super::NativeConstruct();
	if (UFPGSignalSubsystem* Sig = UFPGSignalSubsystem::Get(this))
	{
		SignalHandle = Sig->OnSignal.AddUObject(this, &UFPGHudWidget::HandleSignal);
	}
}

void UFPGHudWidget::NativeDestruct()
{
	if (UFPGSignalSubsystem* Sig = UFPGSignalSubsystem::Get(this)) { Sig->OnSignal.Remove(SignalHandle); }
	SignalHandle.Reset();
	Super::NativeDestruct();
}

void UFPGHudWidget::HandleSignal(const FFPGSignal& S)
{
	const AFPGAircraftPawn* Me = Cast<AFPGAircraftPawn>(GetOwningPlayerPawn());
	if (!UFPGSignalSubsystem::IsVisibleTo(S, Me)) { return; }
	PushSignalFeed(FString::Printf(TEXT("%s: %s"), *S.SenderName, *FPGSignals::Label(S.Kind).ToString()), S.Color, S.Kind);
	// 짧은 무전 소리 — 기본 핑은 레이더 삑 (docs/05 §5.4 "짧은 SFX")
	FPGSounds::Play2D(this, S.Kind == EFPGSignal::Ping ? EFPGSfx::UI_Hover_Radar : EFPGSfx::Radio_Squelch, 0.8f);
}

void UFPGHudWidget::PushSignalFeed(const FString& Line, const FLinearColor& Color, EFPGSignal Kind)
{
	SignalFeed.Insert({ Line, Color, Kind, PaintTime }, 0);
	if (SignalFeed.Num() > 4) { SignalFeed.SetNum(4); }
}

void UFPGHudWidget::BeginSignalWheel()
{
	bWheelOpen = true;
	WheelOpenedAt = PaintTime;
	WheelDelta = FVector2f::ZeroVector;
}

bool UFPGHudWidget::EndSignalWheel(EFPGSignal& OutKind)
{
	if (!bWheelOpen) { return false; }
	bWheelOpen = false;
	// 짧게 눌렀다 떼면 기본 핑, 휠을 열고 가운데에서 떼면 취소 (LoL 과 같음)
	if (PaintTime - WheelOpenedAt < 0.22f && WheelDelta.Size() < FPGSignalPaint::WheelDeadZone)
	{
		OutKind = EFPGSignal::Ping;
		return true;
	}
	return FPGSignalPaint::Pick(WheelDelta, OutKind);
}

void UFPGHudWidget::TickSignals(float DeltaTime)
{
	SignalViews.Reset();
	SignalFeed.RemoveAll([this](const FFeedLine& L) { return PaintTime - L.At > 5.f; });

	APlayerController* PC = GetOwningPlayer();
	const AFPGAircraftPawn* Me = Cast<AFPGAircraftPawn>(GetOwningPlayerPawn());
	// 팀전·시나리오가 아니면 미니맵에 기준점을 넣어 주는 쪽이 없습니다 — 내 기체 위치를 씁니다.
	if (!bMinimapFed && Me) { MinimapSelf = Me->GetActorLocation(); }

	if (bWheelOpen && PC)
	{
		float Dx = 0.f, Dy = 0.f;
		PC->GetInputMouseDelta(Dx, Dy);
		// 마우스 축 감도(DefaultInput.ini 0.07)를 걷어내 픽셀 단위로 — 커서가 숨어 있어도 휠이 손을 따라옵니다
		const float Sx = PC->PlayerInput ? FMath::Max(PC->PlayerInput->GetMouseSensitivityX(), 0.001f) : 1.f;
		const float Sy = PC->PlayerInput ? FMath::Max(PC->PlayerInput->GetMouseSensitivityY(), 0.001f) : 1.f;
		WheelDelta += FVector2f(Dx / Sx, -Dy / Sy);
		if (WheelDelta.Size() > FPGSignalPaint::WheelRadius) { WheelDelta = WheelDelta.GetSafeNormal() * FPGSignalPaint::WheelRadius; }
	}

	const UFPGSignalSubsystem* Sig = UFPGSignalSubsystem::Get(this);
	if (!Sig || !PC || !Me) { return; }
	TArray<FFPGSignal> Visible;
	Sig->GetVisibleSignals(Me, Visible);
	if (Visible.Num() == 0) { return; }

	FVector CamLoc; FRotator CamRot;
	PC->GetPlayerViewPoint(CamLoc, CamRot);
	const FVector2f Size = FVector2f(GetCachedGeometry().GetLocalSize());
	for (const FFPGSignal& S : Visible)
	{
		FSignalView& V = SignalViews.AddDefaulted_GetRef();
		V.Signal = S;
		V.World = S.GetLocation();
		V.DistanceM = FVector::Dist(V.World, CamLoc) / 100.f;
		FVector2D Pos;
		const FVector Local = CamRot.UnrotateVector(V.World - CamLoc);   // X 앞 · Y 오른쪽 · Z 위
		if (Local.X > 0.0 && UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(PC, V.World, Pos, false))
		{
			V.Screen = FVector2f(Pos);
			V.bOnScreen = V.Screen.X >= 0.f && V.Screen.Y >= 0.f && V.Screen.X <= Size.X && V.Screen.Y <= Size.Y;
		}
		if (!V.bOnScreen)
		{
			FVector2f Dir(float(Local.Y), float(-Local.Z));
			if (Dir.IsNearlyZero()) { Dir = FVector2f(0.f, 1.f); }
			V.Screen = Dir.GetSafeNormal();
		}
	}
}

void UFPGHudWidget::PaintSignals(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const
{
	const FVector2f Size = FVector2f(Geo.GetLocalSize());
	const FVector2f C = Size * 0.5f;
	TArray<FBox2f> LeftPanels;
	GetLeftPanelBoxes(Size, LeftPanels);

	for (const FSignalView& V : SignalViews)
	{
		const FFPGSignal& S = V.Signal;
		const float Age = PaintTime - S.StartTime;
		const float Fade = FMath::Clamp(S.EndTime - PaintTime, 0.f, 1.f);
		if (Fade <= 0.f) { continue; }
		FLinearColor Col = S.Color; Col.A *= Fade;
		const FString Dist = V.DistanceM >= 1000.f ? FString::Printf(TEXT("%.1f km"), V.DistanceM / 1000.f) : FString::Printf(TEXT("%d m"), FMath::RoundToInt(V.DistanceM));

		if (V.bOnScreen)
		{
			// 생긴 직후 퍼지는 고리 — 눈이 신호를 찾게
			if (Age < 1.2f) { Circle(Out, Layer, Geo, V.Screen, 18.f + Age * 50.f, FLinearColor(Col.R, Col.G, Col.B, Col.A * (1.f - Age / 1.2f)), 2.5f, 36); }
			FPGSignalPaint::Marker(Out, Layer, Geo, V.Screen, 18.f, S.Kind, S.Color, Fade);
			Text(Out, Layer + 2, Geo, FString::Printf(TEXT("%s · %s"), *S.SenderName, *FPGSignals::Label(S.Kind).ToString()),
				V.Screen + FVector2f(0.f, 24.f), Font(20.f, "Bold"), Col, 0.5f, 0.f);
			Text(Out, Layer + 2, Geo, Dist, V.Screen + FVector2f(0.f, 48.f), Numeric(18.f), FLinearColor(1.f, 1.f, 1.f, 0.85f * Fade), 0.5f, 0.f);
		}
		else
		{
			// 화면 밖 — 가장자리 방향 화살표 (docs/05 §5.4: 3초 동안 또렷하게, 그 뒤엔 흐리게 남김)
			const FVector2f Half = C - FVector2f(90.f, 90.f);
			const FVector2f D = V.Screen;
			const float T = FMath::Min(Half.X / FMath::Max(FMath::Abs(D.X), 1e-3f), Half.Y / FMath::Max(FMath::Abs(D.Y), 1e-3f));
			const FVector2f P = PullClear(LeftPanels, C + D * T, D, 30.f, 30.f, FVector2f(34.f, 12.f));
			const float A = Age < 3.f ? 1.f : 0.45f;
			FLinearColor Ac = Col; Ac.A *= A;
			FPGSignalPaint::Marker(Out, Layer, Geo, P, 16.f, S.Kind, S.Color, Fade * A);
			const FVector2f Tip = P + D * 30.f;
			const FVector2f Side(-D.Y, D.X);
			Poly(Out, Layer + 2, Geo, { Tip, P + D * 20.f + Side * 8.f, P + D * 20.f - Side * 8.f, Tip }, Ac, 3.f);
			Text(Out, Layer + 2, Geo, Dist, P - D * 30.f, Numeric(18.f), FLinearColor(1.f, 1.f, 1.f, 0.8f * Fade * A), 0.5f, 0.5f);
		}
	}

	// 알림 — 미니맵 위 (좌하단, 중앙 60% 밖)
	const FVector2f FeedBase(EdgeMargin, Size.Y - EdgeMargin - MinimapSize - 40.f);
	for (int32 i = 0; i < SignalFeed.Num(); ++i)
	{
		const FFeedLine& L = SignalFeed[i];
		const float A = FMath::Clamp(5.f - (PaintTime - L.At), 0.f, 1.f);
		const FVector2f At = FeedBase - FVector2f(0.f, 34.f * i);
		FPGSignalPaint::Marker(Out, Layer + 3, Geo, At + FVector2f(13.f, 0.f), 13.f, L.Kind, L.Color, A);
		Text(Out, Layer + 4, Geo, L.Text, At + FVector2f(34.f, 0.f), Font(20.f, "Bold"), FLinearColor(L.Color.R, L.Color.G, L.Color.B, A), 0.f, 0.5f);
	}

	if (bWheelOpen)
	{
		const FLinearColor Mine = MinimapSelfColor.A > 0.f ? MinimapSelfColor : Select();
		FPGSignalPaint::Wheel(Out, Layer + 4, Geo, C, WheelDelta, Mine, (PaintTime - WheelOpenedAt < 0.22f) ? FString(TEXT("여기")) : FString(TEXT("취소")));
	}
}

// ─────────────────────────────────────────────────────────────
// 추적 비행 (D-72)
// ─────────────────────────────────────────────────────────────

void UFPGHudWidget::TickGuide()
{
	GuideView = FGuideView();
	APlayerController* PC = GetOwningPlayer();
	AFPGAircraftPawn* Me = Cast<AFPGAircraftPawn>(GetOwningPlayerPawn());
	UFPGFlightGuideComponent* G = Me ? Me->GetFlightGuide() : nullptr;
	if (!G || !PC) { return; }
	if (!G->IsActive())
	{
		if (!G->GetNotice().IsEmpty() && G->GetWorldTime() - G->GetNoticeTime() < 2.5f) { GuideView.Notice = G->GetNotice(); }
		return;
	}

	// 적을 따라가는 중이면 — 우리 레이더 표식에 아직 있는지 (사라지면 기체 쪽이 몇 초 뒤 마지막 위치로 바꿈)
	if (const AActor* T = G->GetFollowTarget())
	{
		for (const FFPGMinimapMark& Mk : MinimapMarks)
		{
			if (Mk.Actor.Get() == T && !Mk.Role.bDead) { G->NoteTargetSeen(); break; }
		}
	}
	if (!G->GetNotice().IsEmpty() && G->GetWorldTime() - G->GetNoticeTime() < 2.5f) { GuideView.Notice = G->GetNotice(); }

	GuideView.bActive = true;
	GuideView.World = G->GetGoalLocation();
	GuideView.Color = G->IsFollowingEnemy() ? Lock() : Hex(TEXT("4FD8FF"));
	GuideView.Line = G->GetStatusLine();
	GuideView.Label = G->GetLabel();

	FVector CamLoc; FRotator CamRot;
	PC->GetPlayerViewPoint(CamLoc, CamRot);
	GuideView.DistanceM = FVector::Dist(GuideView.World, Me->GetActorLocation()) / 100.f;
	const FVector2f Size = FVector2f(GetCachedGeometry().GetLocalSize());
	const FVector Local = CamRot.UnrotateVector(GuideView.World - CamLoc);   // X 앞 · Y 오른쪽 · Z 위
	FVector2D Pos;
	if (Local.X > 0.0 && UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(PC, GuideView.World, Pos, false))
	{
		GuideView.Screen = FVector2f(Pos);
		GuideView.bOnScreen = GuideView.Screen.X >= 0.f && GuideView.Screen.Y >= 0.f && GuideView.Screen.X <= Size.X && GuideView.Screen.Y <= Size.Y;
	}
	if (!GuideView.bOnScreen)
	{
		FVector2f Dir(float(Local.Y), float(-Local.Z));
		if (Dir.IsNearlyZero()) { Dir = FVector2f(0.f, 1.f); }
		GuideView.Screen = Dir.GetSafeNormal();
	}
}

void UFPGHudWidget::PaintGuide(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const
{
	const FVector2f Size = FVector2f(Geo.GetLocalSize());
	const FVector2f C = Size * 0.5f;
	static const FSlateBrush Plate_ = RoundedBrush(Hex(TEXT("061222"), 0.82f), 10.f, Hex(TEXT("FFFFFF"), 0.14f), 1.f);
	auto Halo = [](FSlateFontInfo F) { F.OutlineSettings = FFontOutlineSettings(2, Hex(TEXT("000814"), 0.85f)); return F; };
	auto Banner = [&](const FString& Str, const FLinearColor& Ink_, float Y)
	{
		const FSlateFontInfo F = Font(20.f, "Bold");
		const FVector2f Sz = MeasureText(Str, F) + FVector2f(28.f, 12.f);
		RoundBox(Out, Layer, Geo, FVector2f(C.X - Sz.X * 0.5f, Y - Sz.Y * 0.5f), Sz, Plate_);
		Text(Out, Layer + 1, Geo, Str, FVector2f(C.X, Y), F, Ink_, 0.5f, 0.5f);
	};

	// 방위 테이프 아래 한 줄 — 무엇을 하고 있는지 · 어떻게 푸는지
	const float BannerY = HeadingTapeBaseY + 66.f;
	if (!GuideView.bActive)
	{
		if (!GuideView.Notice.IsEmpty()) { Banner(GuideView.Notice, InkSub(), BannerY); }
		return;
	}
	// 알림(도착·놓침)이 있으면 2.5초 동안 그 줄로 바꿔 보여 줌 — 두 줄로 쌓으면 자세계 위를 덮음
	if (!GuideView.Notice.IsEmpty()) { Banner(GuideView.Notice, GuideView.Color, BannerY); }
	else { Banner(GuideView.Line + TEXT("   ·   조종 키로 해제"), GuideView.Color, BannerY); }

	const FLinearColor Col = GuideView.Color;
	const FLinearColor Dark = Hex(TEXT("061222"), 0.6f);
	const FString Dist = GuideView.DistanceM >= 1000.f ? FString::Printf(TEXT("%.1f km"), GuideView.DistanceM / 1000.f) : FString::Printf(TEXT("%d m"), FMath::RoundToInt(GuideView.DistanceM));
	if (GuideView.bOnScreen)
	{
		// 목표 위 마름모 + 이름 · 거리
		const FVector2f P = GuideView.Screen;
		const float R = 14.f + 2.f * FMath::Sin(PaintTime * 5.f);
		const TArray<FVector2f> Dia = { P + FVector2f(0.f, -R), P + FVector2f(R, 0.f), P + FVector2f(0.f, R), P + FVector2f(-R, 0.f), P + FVector2f(0.f, -R) };
		Poly(Out, Layer, Geo, Dia, Dark, 6.f);
		Poly(Out, Layer + 1, Geo, Dia, Col, 3.f);
		// 자세계 원(조준선·수평선 막대·내 기체) 안이면 글자를 원 바깥 오른쪽에 두고 가는 선으로 잇기 — 계기 위에 겹치지 않게
		const bool bNearCenter = (P - C).Size() < RollArcRadius + 10.f;
		const float OutX = C.X + RollArcRadius + 24.f;
		// 수평선 막대(화면 세로 가운데) 높이면 글자를 막대 아래로 비켜 놓음
		const float LabelY = (bNearCenter && FMath::Abs(P.Y - C.Y) < 34.f) ? C.Y + 34.f : P.Y;
		const FVector2f L0 = bNearCenter ? FVector2f(OutX, LabelY - 12.f) : P + FVector2f(0.f, R + 8.f);
		const FVector2f L1 = bNearCenter ? FVector2f(OutX, LabelY + 12.f) : P + FVector2f(0.f, R + 30.f);
		if (bNearCenter) { Line(Out, Layer, Geo, P + FVector2f(R + 2.f, 0.f), FVector2f(OutX - 6.f, LabelY), FLinearColor(Col.R, Col.G, Col.B, 0.5f), 1.5f); }
		const float Ax = bNearCenter ? 0.f : 0.5f, Ay = bNearCenter ? 0.5f : 0.f;
		Text(Out, Layer + 1, Geo, GuideView.Label, L0, Halo(Font(18.f, "Bold")), Col, Ax, Ay);
		Text(Out, Layer + 1, Geo, Dist, L1, Halo(Numeric(18.f)), FLinearColor(1.f, 1.f, 1.f, 0.9f), Ax, Ay);
	}
	else
	{
		// 화면 밖 — 가장자리 화살표 (신호와 같은 방식)
		const FVector2f Half = C - FVector2f(110.f, 110.f);
		const FVector2f D = GuideView.Screen;
		const float T = FMath::Min(Half.X / FMath::Max(FMath::Abs(D.X), 1e-3f), Half.Y / FMath::Max(FMath::Abs(D.Y), 1e-3f));
		const FVector2f P = C + D * T;
		const FVector2f Tip = P + D * 26.f;
		const FVector2f Side(-D.Y, D.X);
		const TArray<FVector2f> Arrow = { Tip, P + Side * 12.f, P - Side * 12.f, Tip };
		Poly(Out, Layer, Geo, Arrow, Dark, 6.f);
		Poly(Out, Layer + 1, Geo, Arrow, Col, 3.f);
		Text(Out, Layer + 1, Geo, Dist, P - D * 26.f, Halo(Numeric(18.f)), FLinearColor(1.f, 1.f, 1.f, 0.9f), 0.5f, 0.5f);
	}
}

// ─────────────────────────────────────────────────────────────
// 조종석 틀 (D-57)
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

// ─────────────────────────────────────────────────────────────
// 드론 운용기 (D-76)
// ─────────────────────────────────────────────────────────────

void UFPGHudWidget::TickDrones()
{
	DroneView.Drones.Reset();
	DroneView.Striking.Reset();
	DroneView.Spotted.Reset();
	DroneView.CamMarks.Reset();
	DroneView.bCam = false;
	const AFPGAircraftPawn* Me = Cast<AFPGAircraftPawn>(GetHudPawn());
	const UFPGDroneCarrierComponent* C = Me ? Me->GetDroneCarrier() : nullptr;
	DroneView.bActive = C && C->IsCarrier();
	if (!DroneView.bActive) { return; }

	DroneView.Alive = C->GetAliveCount();
	DroneView.Capacity = C->GetCapacity();
	DroneView.Mode = static_cast<uint8>(C->GetMode());
	DroneView.RebuildLeft = C->GetRebuildRemaining();
	DroneView.RebuildTotal = FMath::Max(C->GetRebuildTotal(), 0.1f);
	TArray<AFPGWingDrone*> Mine;
	C->GetDrones(Mine);
	for (const AFPGWingDrone* D : Mine)
	{
		DroneView.Drones.Add(D->GetActorLocation());
		DroneView.Striking.Add(D->IsStriking());
	}
	TArray<AActor*> Seen;
	UFPGDroneCarrierComponent::GetSpottedForViewer(Me, Seen);
	for (const AActor* A : Seen) { DroneView.Spotted.Add(A->GetActorLocation()); }

	const float Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f;
	DroneView.Order = C->GetLastOrderText();
	DroneView.OrderAge = Now - C->GetLastOrderAt();
	const FFPGKeyBindings Keys;
	DroneView.ModeKey = Keys.DroneMode.GetDisplayName(false).ToString();
	DroneView.StrikeKey = Keys.DroneStrike.GetDisplayName(false).ToString();
	DroneView.CamKey = Keys.DroneCam.GetDisplayName(false).ToString();

	// ── 드론 카메라 (D-77) — 창이 열려 있으면 그림과 창 위 적 표지 ──
	const AFPGDroneCam* Cam = AFPGDroneCam::Get(GetWorld());
	if (!Cam || !Cam->IsShowing() || Cam->GetCarrier() != C || !Cam->GetRenderTarget()) { return; }
	DroneView.bCam = true;
	DroneView.CamSlot = Cam->GetSlot();
	DroneView.bCamLost = Cam->IsSignalLost();
	DroneView.bCamLostByStrike = Cam->WasLostByStrike();
	const AFPGWingDrone* CamDrone = Cam->GetDrone();
	DroneView.bCamStriking = CamDrone && CamDrone->IsStriking();
	DroneView.CamStrikeDistM = -1.f;
	if (DroneView.bCamStriking && CamDrone->GetStrikeTarget())
	{
		DroneView.CamStrikeDistM = FVector::Dist(CamDrone->GetStrikeTarget()->GetActorLocation(), CamDrone->GetActorLocation()) / 100.f;
	}
	if (DroneCamTexture != Cam->GetRenderTarget())
	{
		DroneCamTexture = Cam->GetRenderTarget();
		DroneCamBrush = FSlateBrush();
		DroneCamBrush.SetResourceObject(DroneCamTexture);
		DroneCamBrush.ImageSize = FVector2D(AFPGDroneCam::FeedWidth, AFPGDroneCam::FeedHeight);
		DroneCamBrush.TintColor = FSlateColor(FLinearColor::White);
	}
	if (DroneView.bCamLost || !Me->GetLoadout()) { return; }

	// 창 위 적 표지 — 우리 편에 보이는(레이더·드론 정찰) 적만, 카메라 시야 안 4 km 까지
	const FVector CamLoc = Cam->GetViewLocation();
	const FRotator CamRot = Cam->GetViewRotation();
	const float TanH = FMath::Tan(FMath::DegreesToRadians(AFPGDroneCam::FeedFov * 0.5f));
	const float TanV = TanH * float(AFPGDroneCam::FeedHeight) / float(AFPGDroneCam::FeedWidth);
	for (AFPGAircraftPawn* E : Me->GetLoadout()->GetEnemies())
	{
		if (!E || E->IsHidden()) { continue; }
		const bool bSeen = AFPGTeamMatchDirector::IsVisibleToTeam(Me, Me->GetTeam(), E) || UFPGDroneCarrierComponent::IsSpottedForViewer(Me, E);
		if (!bSeen) { continue; }
		const FVector Local = CamRot.UnrotateVector(E->GetActorLocation() - CamLoc);
		if (Local.X < 100.f || Local.X > 4000.f * 100.f) { continue; }
		const FVector2f UV(0.5f + 0.5f * float(Local.Y / Local.X) / TanH, 0.5f - 0.5f * float(Local.Z / Local.X) / TanV);
		if (UV.X < 0.f || UV.X > 1.f || UV.Y < 0.f || UV.Y > 1.f) { continue; }
		FDroneView::FCamMark& Mk = DroneView.CamMarks.AddDefaulted_GetRef();
		Mk.UV = UV;
		Mk.DistM = float(Local.Size()) / 100.f;
		Mk.bLook = Cam->GetLookTarget() == E;
	}
}

void UFPGHudWidget::PaintDrones(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const
{
	// 미니맵 오른쪽 위 작은 판 — 드론 칸(살아 있음·돌입 중·재생산 중) · 명령 · 키 안내
	const FVector2f Size = FVector2f(Geo.GetLocalSize());
	const FVector2f Pos(EdgeMargin + MinimapSize + 18.f, Size.Y - EdgeMargin - MinimapSize + 4.f);
	const FVector2f PanelSize(236.f, 104.f);
	static const FSlateBrush PanelBrush = RoundedBrush(GaugeBox(), 10.f, Hex(TEXT("A8F5DC"), 0.30f), 1.f);
	RoundBox(Out, Layer, Geo, Pos, PanelSize, PanelBrush);

	static const TCHAR* ModeNames[] = { TEXT("호위"), TEXT("공격"), TEXT("정찰") };
	const FLinearColor ModeCols[] = { Gauge(), Lock(), Boost() };
	const int32 Mi = FMath::Clamp<int32>(DroneView.Mode, 0, 2);
	Text(Out, Layer + 1, Geo, TEXT("DRONE"), Pos + FVector2f(14.f, 10.f), Numeric(18.f), GaugeDim());
	Text(Out, Layer + 1, Geo, ModeNames[Mi], Pos + FVector2f(PanelSize.X - 14.f, 8.f), Font(20.f, "Bold"), ModeCols[Mi], 1.f, 0.f);

	// 드론 칸 — 채움 = 대기 · 주황 = 자폭 돌입 · 빈 칸 = 재생산 대기 (첫 빈 칸에 진행 막대)
	int32 Striking = 0;
	for (bool b : DroneView.Striking) { Striking += b ? 1 : 0; }
	const int32 Ready = DroneView.Alive - Striking;
	const float PipW = 44.f, PipH = 14.f, Gap = 8.f;
	bool bFirstEmpty = true;
	for (int32 i = 0; i < DroneView.Capacity; ++i)
	{
		const FVector2f P = Pos + FVector2f(14.f + i * (PipW + Gap), 42.f);
		if (i < Ready) { Box(Out, Layer + 1, Geo, P, FVector2f(PipW, PipH), Gauge()); continue; }
		if (i < DroneView.Alive) { Box(Out, Layer + 1, Geo, P, FVector2f(PipW, PipH), Lock()); continue; }
		Poly(Out, Layer + 1, Geo, { P, P + FVector2f(PipW, 0.f), P + FVector2f(PipW, PipH), P + FVector2f(0.f, PipH), P }, GaugeDim(), 1.5f);
		if (bFirstEmpty && DroneView.RebuildLeft > 0.f)
		{
			const float K = FMath::Clamp(1.f - DroneView.RebuildLeft / DroneView.RebuildTotal, 0.f, 1.f);
			Box(Out, Layer + 2, Geo, P + FVector2f(2.f, 2.f), FVector2f((PipW - 4.f) * K, PipH - 4.f), GaugeDim());
			bFirstEmpty = false;
		}
	}
	if (DroneView.RebuildLeft > 0.f)
	{
		Text(Out, Layer + 1, Geo, FString::Printf(TEXT("%.0fs"), FMath::CeilToFloat(DroneView.RebuildLeft)),
			Pos + FVector2f(PanelSize.X - 14.f, 40.f), Numeric(16.f), GaugeDim(), 1.f, 0.f);
	}
	Text(Out, Layer + 1, Geo, FString::Printf(TEXT("[%s] 명령   [%s] 자폭"), *DroneView.ModeKey, *DroneView.StrikeKey),
		Pos + FVector2f(14.f, 70.f), Font(17.f), InkSub());

	// 명령 알림 — 판 위 한 줄, 2.5 초 뒤 사라짐
	if (!DroneView.Order.IsEmpty() && DroneView.OrderAge < 2.5f)
	{
		const float A = FMath::Clamp((2.5f - DroneView.OrderAge) / 0.5f, 0.f, 1.f);
		Text(Out, Layer + 1, Geo, DroneView.Order, Pos + FVector2f(2.f, -30.f), Font(19.f, "Bold"), Ink().CopyWithNewOpacity(A));
	}
}


void UFPGHudWidget::PaintDroneCam(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const
{
	// 오른쪽 가운데 작은 창 — 팀전 아군 시점 창(D-63)과 같은 자리 (둘 중 하나만 열림)
	const FVector2f Size = FVector2f(Geo.GetLocalSize());
	const FVector2f Img(448.f, 252.f);
	const float Pad = 10.f, TitleH = 30.f;
	const FVector2f PanelSize(Img.X + Pad * 2.f, Img.Y + TitleH + Pad * 2.f);
	const FVector2f Pos(Size.X - 32.f - PanelSize.X, Size.Y * 0.5f - 30.f - PanelSize.Y * 0.5f);
	const FVector2f ImgPos = Pos + FVector2f(Pad, Pad + TitleH);
	const float Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f;
	const FLinearColor Hostile = Hex(TEXT("FF5C5C"));

	static const FSlateBrush Panel = RoundedBrush(GaugeBox(), 12.f, Hex(TEXT("A8F5DC"), 0.45f), 2.f);
	static const FSlateBrush PanelStrike = RoundedBrush(GaugeBox(), 12.f, Hex(TEXT("FF8A1F"), 0.85f), 2.f);
	RoundBox(Out, Layer, Geo, Pos, PanelSize, DroneView.bCamStriking ? PanelStrike : Panel);

	// 제목 줄 — 드론 번호 · 명령 / 키 안내
	static const TCHAR* ModeNames[] = { TEXT("호위"), TEXT("공격"), TEXT("정찰") };
	const FString Mode = DroneView.bCamStriking ? FString(TEXT("자폭 돌입")) : FString(ModeNames[FMath::Clamp<int32>(DroneView.Mode, 0, 2)]);
	Text(Out, Layer + 1, Geo, FString::Printf(TEXT("DRONE %d  ·  %s"), DroneView.CamSlot, *Mode), Pos + FVector2f(Pad + 2.f, Pad + 2.f),
		Font(18.f, "Bold"), DroneView.bCamStriking ? Lock() : Gauge());
	Text(Out, Layer + 1, Geo, FString::Printf(TEXT("[%s] 다음 드론 · 끄기"), *DroneView.CamKey), Pos + FVector2f(PanelSize.X - Pad - 2.f, Pad + 4.f),
		Font(15.f), InkSub(), 1.f, 0.f);

	// 촬영 그림
	FSlateDrawElement::MakeBox(Out, Layer + 1, PaintAt(Geo, ImgPos, Img), &DroneCamBrush, ESlateDrawEffect::None, FLinearColor::White);

	if (DroneView.bCamLost)
	{
		// 신호 끊김 — 어둡게 덮고 지지직 줄 + 문구
		Box(Out, Layer + 2, Geo, ImgPos, Img, FLinearColor(0.02f, 0.03f, 0.04f, 0.82f));
		const int32 Seed = int32(Now * 30.f);
		for (int32 i = 0; i < 14; ++i)
		{
			const uint32 H = uint32(Seed * 2654435761u) ^ uint32(i * 40503u);
			const float Y = float(H % 997u) / 997.f * (Img.Y - 3.f);
			const float W = Img.X * (0.25f + float((H >> 10) % 100u) / 140.f);
			const float X = float((H >> 3) % 211u) / 211.f * (Img.X - W);
			Box(Out, Layer + 3, Geo, ImgPos + FVector2f(X, Y), FVector2f(W, 2.f), Hex(TEXT("FFFFFF"), 0.18f));
		}
		const FVector2f C = ImgPos + Img * 0.5f;
		Text(Out, Layer + 4, Geo, TEXT("SIGNAL LOST"), C - FVector2f(0.f, 14.f), Numeric(30.f), Hostile, 0.5f, 0.5f);
		Text(Out, Layer + 4, Geo, DroneView.bCamLostByStrike ? TEXT("신호 끊김 — 자폭") : TEXT("신호 끊김 — 격추"),
			C + FVector2f(0.f, 20.f), Font(18.f, "Bold"), InkSub(), 0.5f, 0.5f);
		return;
	}

	// 카메라 테두리 모서리 · 가운데 십자
	const FLinearColor Frame = Hex(TEXT("FFFFFF"), 0.75f);
	const float L = 22.f, In = 10.f;
	const FVector2f A = ImgPos + FVector2f(In, In), B = ImgPos + Img - FVector2f(In, In);
	Poly(Out, Layer + 2, Geo, { FVector2f(A.X, A.Y + L), A, FVector2f(A.X + L, A.Y) }, Frame, 2.f);
	Poly(Out, Layer + 2, Geo, { FVector2f(B.X - L, A.Y), FVector2f(B.X, A.Y), FVector2f(B.X, A.Y + L) }, Frame, 2.f);
	Poly(Out, Layer + 2, Geo, { FVector2f(A.X, B.Y - L), FVector2f(A.X, B.Y), FVector2f(A.X + L, B.Y) }, Frame, 2.f);
	Poly(Out, Layer + 2, Geo, { FVector2f(B.X - L, B.Y), B, FVector2f(B.X, B.Y - L) }, Frame, 2.f);
	const FVector2f Mid = ImgPos + Img * 0.5f;
	Line(Out, Layer + 2, Geo, Mid - FVector2f(14.f, 0.f), Mid - FVector2f(5.f, 0.f), Frame, 1.5f);
	Line(Out, Layer + 2, Geo, Mid + FVector2f(5.f, 0.f), Mid + FVector2f(14.f, 0.f), Frame, 1.5f);
	Line(Out, Layer + 2, Geo, Mid - FVector2f(0.f, 14.f), Mid - FVector2f(0.f, 5.f), Frame, 1.5f);
	Line(Out, Layer + 2, Geo, Mid + FVector2f(0.f, 5.f), Mid + FVector2f(0.f, 14.f), Frame, 1.5f);

	// REC — 1초 주기 깜빡임
	if (FMath::Fmod(Now, 1.f) < 0.6f) { Box(Out, Layer + 2, Geo, FVector2f(B.X - 58.f, A.Y + 8.f), FVector2f(9.f, 9.f), Hostile); }
	Text(Out, Layer + 2, Geo, TEXT("REC"), FVector2f(B.X - 6.f, A.Y + 4.f), Numeric(15.f), Frame, 1.f, 0.f);

	// 적 표지 — 우리 편에 보이는 적. 카메라가 따라가는 표적은 크게 + TRACK
	for (const FDroneView::FCamMark& Mk : DroneView.CamMarks)
	{
		const FVector2f P = ImgPos + FVector2f(Mk.UV.X * Img.X, Mk.UV.Y * Img.Y);
		const float R = Mk.bLook ? 18.f : 12.f, K = R * 0.55f;
		const FLinearColor Col = Mk.bLook ? (DroneView.bCamStriking ? Lock() : Hostile) : Hostile.CopyWithNewOpacity(0.8f);
		Poly(Out, Layer + 3, Geo, { P + FVector2f(-R, -R + K), P + FVector2f(-R, -R), P + FVector2f(-R + K, -R) }, Col, 2.f);
		Poly(Out, Layer + 3, Geo, { P + FVector2f(R - K, -R), P + FVector2f(R, -R), P + FVector2f(R, -R + K) }, Col, 2.f);
		Poly(Out, Layer + 3, Geo, { P + FVector2f(-R, R - K), P + FVector2f(-R, R), P + FVector2f(-R + K, R) }, Col, 2.f);
		Poly(Out, Layer + 3, Geo, { P + FVector2f(R - K, R), P + FVector2f(R, R), P + FVector2f(R, R - K) }, Col, 2.f);
		const FString Dist = Mk.DistM >= 1000.f ? FString::Printf(TEXT("%.1f km"), Mk.DistM / 1000.f) : FString::Printf(TEXT("%.0f m"), Mk.DistM);
		Text(Out, Layer + 3, Geo, Mk.bLook ? FString::Printf(TEXT("TRACK  %s"), *Dist) : Dist, P + FVector2f(0.f, R + 3.f), Numeric(13.f), Col, 0.5f, 0.f);
	}

	// 자폭 돌입 — 아래 가운데 깜빡이는 줄
	if (DroneView.bCamStriking && FMath::Fmod(Now, 0.5f) < 0.33f)
	{
		const FString S = DroneView.CamStrikeDistM >= 0.f ? FString::Printf(TEXT("IMPACT  %.0f m"), DroneView.CamStrikeDistM) : FString(TEXT("IMPACT"));
		Text(Out, Layer + 3, Geo, S, FVector2f(Mid.X, B.Y - 6.f), Numeric(20.f), Lock(), 0.5f, 1.f);
	}
}

#undef LOCTEXT_NAMESPACE
