#include "UI/FPGLoadingWidget.h"

#include "UI/FPGHudStyle.h"

#include "Blueprint/WidgetTree.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/ScaleBox.h"
#include "Engine/Texture2D.h"
#include "UI/FPGFuelGaugePaint.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Rendering/DrawElements.h"
#include "Core/Services/FPGDataRegistry.h"
#include "Core/Types/FPGDataRowTypes.h"
#include "Engine/GameInstance.h"
#include "Misc/Paths.h"

#define LOCTEXT_NAMESPACE "FPGLoading"

namespace
{
	/**
	 * 한글 표시 폰트 (D-59) — Content/Fonts 의 TTF 를 직접 읽음(SIL OFL 1.1, Content/Fonts/README.md).
	 * 파일이 없으면 기본 폰트 Bold. 크기는 디자인 px (Font() 와 같은 0.75 환산).
	 */
	FSlateFontInfo DisplayFont(const TCHAR* File, float Px)
	{
		const FString Path = FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir() / TEXT("Fonts") / File);
		if (FPaths::FileExists(Path))
		{
			PRAGMA_DISABLE_DEPRECATION_WARNINGS
			return FSlateFontInfo(Path, FMath::RoundToInt(Px * 0.75f));
			PRAGMA_ENABLE_DEPRECATION_WARNINGS
		}
		return FCoreStyle::GetDefaultFontStyle("Bold", FMath::RoundToInt(Px * 0.75f));
	}
	const TCHAR* EpisodeFontFile = TEXT("BlackHanSans-Regular.ttf");   // 에피소드 제목 — 굵은 제목체
	const TCHAR* SeasonFontFile  = TEXT("NotoSansKR-Bold.ttf");        // 시즌 제목
}

using namespace FPGHud;

namespace
{
	/** 화면 가장자리 여백 — HUD 와 같은 48px. */
	constexpr float EdgeMargin = 48.f;
	/** 지평선 높이 (화면 높이 비율). 아래쪽 정보 블록과 겹치지 않게 약간 위. */
	constexpr float HorizonRatio = 0.56f;
	/** 팁 교체 주기 (초). 읽는 속도 기준 — 한 줄 30자 안팎이면 5초면 충분. */
	constexpr float TipSeconds = 5.5f;

	FSlateBrush RoundedBrush(const FLinearColor& Fill, float Radius,
		const FLinearColor& Outline = FLinearColor::Transparent, float OutlineWidth = 0.f)
	{
		FSlateRoundedBoxBrush Brush(Fill, Radius);
		Brush.OutlineSettings.Color = FSlateColor(Outline);
		Brush.OutlineSettings.Width = OutlineWidth;
		return Brush;
	}

	UTextBlock* MakeText(UWidgetTree* Tree, const FText& Text, const FSlateFontInfo& FontInfo, const FLinearColor& Color)
	{
		UTextBlock* W = Tree->ConstructWidget<UTextBlock>();
		W->SetText(Text);
		W->SetFont(FontInfo);
		W->SetColorAndOpacity(FSlateColor(Color));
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

	void Lines(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo,
		TArray<FVector2f> Pts, const FLinearColor& Color, float Thickness)
	{
		FSlateDrawElement::MakeLines(Out, Layer, Geo.ToPaintGeometry(), MoveTemp(Pts),
			ESlateDrawEffect::None, Color, true, Thickness);
	}

	void Arc(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo, const FVector2f& C, float R,
		float StartRad, float SweepRad, const FLinearColor& Color, float Thickness, int32 Segments = 40)
	{
		TArray<FVector2f> Pts;
		Pts.Reserve(Segments + 1);
		for (int32 i = 0; i <= Segments; ++i)
		{
			const float A = StartRad + SweepRad * i / Segments;
			Pts.Add(C + FVector2f(FMath::Cos(A), FMath::Sin(A)) * R);
		}
		Lines(Out, Layer, Geo, MoveTemp(Pts), Color, Thickness);
	}
}

// ─────────────────────────────────────────────────────────────
// 표시 데이터
// ─────────────────────────────────────────────────────────────

FText UFPGLoadingWidget::GetMapDisplayName(FName InMapId)
{
	// D-17 예약 ID. 맵이 늘면 여기와 문자열 테이블(M2)에 추가합니다.
	if (InMapId == TEXT("MAP_SEOUL"))    { return LOCTEXT("MapSeoul", "서울"); }
	if (InMapId == TEXT("MAP_NEW_YORK")) { return LOCTEXT("MapNewYork", "뉴욕"); }
	if (InMapId == TEXT("MAP_LONDON"))   { return LOCTEXT("MapLondon", "런던"); }
	if (InMapId == TEXT("MAP_SHANGHAI")) { return LOCTEXT("MapShanghai", "상하이"); }
	if (InMapId == TEXT("MAP_KENYA"))    { return LOCTEXT("MapKenya", "케냐"); }
	if (InMapId == TEXT("MAP_SPACE"))    { return LOCTEXT("MapSpace", "우주"); }
	if (InMapId.IsNone())                { return LOCTEXT("MapNone", "출격 준비"); }
	return FText::FromName(InMapId);
}

FText UFPGLoadingWidget::GetMapSubtitle(FName InMapId)
{
	if (InMapId == TEXT("MAP_SEOUL"))    { return LOCTEXT("SubSeoul", "SEOUL · 한강을 따라 도심 상공으로"); }
	if (InMapId == TEXT("MAP_NEW_YORK")) { return LOCTEXT("SubNewYork", "NEW YORK · 마천루 사이 허드슨 강"); }
	if (InMapId == TEXT("MAP_LONDON"))   { return LOCTEXT("SubLondon", "LONDON · 템스 강의 굽이를 따라"); }
	if (InMapId == TEXT("MAP_SHANGHAI")) { return LOCTEXT("SubShanghai", "SHANGHAI · 황푸 강 양안의 스카이라인"); }
	if (InMapId == TEXT("MAP_KENYA"))    { return LOCTEXT("SubKenya", "KENYA · 대지구대와 사바나"); }
	if (InMapId == TEXT("MAP_SPACE"))    { return LOCTEXT("SubSpace", "SPACE · 소행성대를 가르는 궤도 전투"); }
	return LOCTEXT("SubNone", "활주로에서 구름 위로");
}

const TArray<FText>& UFPGLoadingWidget::GetTips()
{
	// 조작 사양은 D-02~D-04(아이템 Q · 대칭 롤 · 자동 스로틀) 기준. 키가 바뀌면 같이 고칩니다.
	static const TArray<FText> Tips = {
		LOCTEXT("Tip0", "아이템은 Q 로 사용합니다. 슬롯을 순환해 상황에 맞는 무기를 고르세요."),
		LOCTEXT("Tip1", "스로틀은 자동입니다. 속도보다 진로에 집중하세요."),
		LOCTEXT("Tip2", "구름 위 플랫폼에 정박하면 상점과 정비소를 이용할 수 있습니다."),
		LOCTEXT("Tip3", "부스트는 쓰고 나면 재충전 시간이 필요합니다. 결정적인 순간에 아껴 두세요."),
		LOCTEXT("Tip4", "HP 가 '심각' 이 되면 화면 가장자리가 붉게 물듭니다. 정비소를 찾으세요."),
		LOCTEXT("Tip5", "코인을 모아 더 좋은 기체로 바꿀 수 있습니다. 기체 성능의 총합은 모두 같습니다."),
		LOCTEXT("Tip6", "경고가 뜨면 급선회로 회피하세요. 직선 비행은 좋은 표적입니다."),
		LOCTEXT("Tip7", "미니맵은 기본이 기수 방향 정렬입니다. 북쪽 고정으로도 바꿀 수 있습니다."),
	};
	return Tips;
}

// ─────────────────────────────────────────────────────────────
// 트리 구성
// ─────────────────────────────────────────────────────────────

TSharedRef<SWidget> UFPGLoadingWidget::RebuildWidget()
{
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		BuildTree();
	}
	return Super::RebuildWidget();
}

void UFPGLoadingWidget::BuildTree()
{
	UWidgetTree* T = WidgetTree;
	UOverlay* Layers = T->ConstructWidget<UOverlay>(UOverlay::StaticClass(), TEXT("Layers"));
	T->RootWidget = Layers;

	// 배경 그림 (D-58) — 타이틀 3번 시안과 같은 새벽 이착륙장. 없으면 예전 벡터 하늘.
	const TCHAR* ArtPath = TEXT("/Game/FPG/UI/Title/T_FPG_TitleArt_DAWN.T_FPG_TitleArt_DAWN");
	UTexture2D* Art = LoadObject<UTexture2D>(nullptr, ArtPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (Art)
	{
		UImage* Img = T->ConstructWidget<UImage>();
		Img->SetBrushFromTexture(Art, /*bMatchSize=*/true);
		ArtImage = Img;
		UScaleBox* Box = T->ConstructWidget<UScaleBox>();
		Box->SetStretch(EStretch::ScaleToFill);
		Box->SetContent(Img);
		UOverlaySlot* AS = Layers->AddChildToOverlay(Box);
		AS->SetHorizontalAlignment(HAlign_Fill);
		AS->SetVerticalAlignment(VAlign_Fill);
	}
	UFPGLoadingBackdrop* Backdrop = T->ConstructWidget<UFPGLoadingBackdrop>(UFPGLoadingBackdrop::StaticClass(), TEXT("Backdrop"));
	Backdrop->bArtMode = Art != nullptr;
	BackdropWidget = Backdrop;
	UOverlaySlot* BS = Layers->AddChildToOverlay(Backdrop);
	BS->SetHorizontalAlignment(HAlign_Fill);
	BS->SetVerticalAlignment(VAlign_Fill);

	UCanvasPanel* Root = T->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("Root"));
	UOverlaySlot* RS = Layers->AddChildToOverlay(Root);
	RS->SetHorizontalAlignment(HAlign_Fill);
	RS->SetVerticalAlignment(VAlign_Fill);

	// ── 좌상단: 단계 표지 ──
	{
		UHorizontalBox* H = T->ConstructWidget<UHorizontalBox>();
		UImage* Accent = T->ConstructWidget<UImage>();
		Accent->SetBrush(RoundedBrush(Boost(), 1.5f));
		UHorizontalBoxSlot* AS = H->AddChildToHorizontalBox(Sized(T, Accent, 4.f, 26.f));
		AS->SetVerticalAlignment(VAlign_Center);
		AS->SetPadding(FMargin(0.f, 0.f, 12.f, 0.f));
		KickerText = MakeText(T, LOCTEXT("Kicker", "출격 준비"), Font(22.f, "Bold"), Ink());
		H->AddChildToHorizontalBox(KickerText)->SetVerticalAlignment(VAlign_Center);

		UCanvasPanelSlot* S = Root->AddChildToCanvas(H);
		S->SetAnchors(FAnchors(0.f, 0.f));
		S->SetAlignment(FVector2D(0.f, 0.f));
		S->SetPosition(FVector2D(EdgeMargin, EdgeMargin));
		S->SetAutoSize(true);
	}

	// ── 위 가운데: 시즌 전환 표지 (D-59) — 평소엔 숨김, SetScenarioMission 이 켬 ──
	{
		SeasonCard = T->ConstructWidget<UVerticalBox>();
		FSlateFontInfo KF = Font(26.f, "Bold");
		KF.LetterSpacing = 500;
		SeasonKicker = MakeText(T, FText::GetEmpty(), KF, Select());
		SeasonCard->AddChildToVerticalBox(SeasonKicker)->SetHorizontalAlignment(HAlign_Center);
		UImage* Rule = T->ConstructWidget<UImage>();
		Rule->SetBrush(RoundedBrush(Select(), 1.f));
		UVerticalBoxSlot* RuleSlot = SeasonCard->AddChildToVerticalBox(Sized(T, Rule, 120.f, 2.f));
		RuleSlot->SetHorizontalAlignment(HAlign_Center);
		RuleSlot->SetPadding(FMargin(0.f, 14.f, 0.f, 14.f));
		FSlateFontInfo TF = DisplayFont(SeasonFontFile, 60.f);
		TF.LetterSpacing = 120;
		SeasonTitle = MakeText(T, FText::GetEmpty(), TF, Ink());
		SeasonTitle->SetShadowOffset(FVector2D(0.f, 3.f));
		SeasonTitle->SetShadowColorAndOpacity(FLinearColor(0.f, 0.f, 0.f, 0.6f));
		SeasonCard->AddChildToVerticalBox(SeasonTitle)->SetHorizontalAlignment(HAlign_Center);
		SeasonCard->SetVisibility(ESlateVisibility::Collapsed);

		UCanvasPanelSlot* S = Root->AddChildToCanvas(SeasonCard);
		S->SetAnchors(FAnchors(0.5f, 0.31f));
		S->SetAlignment(FVector2D(0.5f, 0.f));
		S->SetAutoSize(true);
	}

	// ── 하단: 맵 이름 · 진행 막대 · 팁 (좌우로 늘어남) ──
	{
		UVerticalBox* V = T->ConstructWidget<UVerticalBox>();

		// 에피소드 표지 (D-59) — 시나리오 시즌 전환 로딩에서만 "EPISODE 1"
		{
			FSlateFontInfo EF = Font(24.f, "Bold");
			EF.LetterSpacing = 450;
			EpisodeKicker = MakeText(T, FText::GetEmpty(), EF, Select());
			EpisodeKicker->SetVisibility(ESlateVisibility::Collapsed);
			V->AddChildToVerticalBox(EpisodeKicker)->SetPadding(FMargin(6.f, 0.f, 0.f, 4.f));
		}
		TitleText = MakeText(T, FText::GetEmpty(), Numeric(88.f), Ink());
		V->AddChildToVerticalBox(TitleText);
		SubtitleText = MakeText(T, FText::GetEmpty(), Font(22.f, "Medium"), InkSub());
		V->AddChildToVerticalBox(SubtitleText)->SetPadding(FMargin(4.f, 0.f, 0.f, 28.f));

		// 단계 설명 + 퍼센트
		UHorizontalBox* Row = T->ConstructWidget<UHorizontalBox>();
		{
			FSlateFontInfo LF = Font(22.f, "Bold");
			LF.LetterSpacing = 200;
			UHorizontalBoxSlot* LS = Row->AddChildToHorizontalBox(MakeText(T, LOCTEXT("FuelLabel", "FUEL"), LF, Select()));
			LS->SetVerticalAlignment(VAlign_Bottom);
			LS->SetPadding(FMargin(0.f, 0.f, 16.f, 0.f));
		}
		StageText = MakeText(T, FText::GetEmpty(), Font(20.f, "Medium"), InkSub());
		UHorizontalBoxSlot* SS = Row->AddChildToHorizontalBox(StageText);
		SS->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		SS->SetVerticalAlignment(VAlign_Bottom);
		PercentText = MakeText(T, FText::GetEmpty(), Numeric(30.f), Ink());
		Row->AddChildToHorizontalBox(PercentText)->SetVerticalAlignment(VAlign_Bottom);
		V->AddChildToVerticalBox(Row)->SetPadding(FMargin(0.f, 0.f, 0.f, 10.f));

		// 연료 게이지 로딩바 (D-58) — E [칸 40개] F
		{
			UHorizontalBox* G = T->ConstructWidget<UHorizontalBox>();
			UHorizontalBoxSlot* ES = G->AddChildToHorizontalBox(MakeText(T, LOCTEXT("FuelE", "E"), Font(22.f, "Bold"), InkSub()));
			ES->SetVerticalAlignment(VAlign_Top);
			ES->SetPadding(FMargin(0.f, 3.f, 12.f, 0.f));
			Bar = T->ConstructWidget<UFPGFuelGauge>(UFPGFuelGauge::StaticClass(), TEXT("FuelGauge"));
			UHorizontalBoxSlot* GS = G->AddChildToHorizontalBox(Sized(T, Bar, 0.f, 34.f));
			GS->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			UHorizontalBoxSlot* FS = G->AddChildToHorizontalBox(MakeText(T, LOCTEXT("FuelF", "F"), Font(22.f, "Bold"), InkSub()));
			FS->SetVerticalAlignment(VAlign_Top);
			FS->SetPadding(FMargin(12.f, 3.f, 0.f, 0.f));
			V->AddChildToVerticalBox(G)->SetPadding(FMargin(0.f, 0.f, 0.f, 26.f));
		}

		// 팁 — HUD 판과 같은 반투명 패널, 왼쪽에 강조색 키캡
		UHorizontalBox* TipRow = T->ConstructWidget<UHorizontalBox>();
		UTextBlock* TipLabel = MakeText(T, LOCTEXT("TipLabel", "TIP"), Font(20.f, "Bold"), Hex(TEXT("061222")));
		UBorder* TipCap = T->ConstructWidget<UBorder>();
		TipCap->SetBrush(RoundedBrush(Select(), 6.f));
		TipCap->SetPadding(FMargin(10.f, 2.f));
		TipCap->SetContent(TipLabel);
		UHorizontalBoxSlot* CS = TipRow->AddChildToHorizontalBox(TipCap);
		CS->SetVerticalAlignment(VAlign_Center);
		CS->SetPadding(FMargin(0.f, 0.f, 16.f, 0.f));
		TipText = MakeText(T, FText::GetEmpty(), Font(22.f), Ink());
		TipText->SetAutoWrapText(true);
		UHorizontalBoxSlot* TS = TipRow->AddChildToHorizontalBox(TipText);
		TS->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		TS->SetVerticalAlignment(VAlign_Center);

		UBorder* TipPlate = T->ConstructWidget<UBorder>();
		TipPlate->SetBrush(RoundedBrush(Plate(), 12.f, PlateEdge(), 1.f));
		TipPlate->SetPadding(FMargin(18.f, 14.f));
		TipPlate->SetContent(TipRow);
		V->AddChildToVerticalBox(TipPlate);

		UCanvasPanelSlot* S = Root->AddChildToCanvas(V);
		S->SetAnchors(FAnchors(0.f, 1.f, 1.f, 1.f));
		S->SetAlignment(FVector2D(0.f, 1.f));
		S->SetAutoSize(true);
		S->SetOffsets(FMargin(EdgeMargin, -EdgeMargin, EdgeMargin, 0.f));
	}

	ApplyMapText();
	TipIndex = FMath::RandRange(0, GetTips().Num() - 1);
	ShowTip(TipIndex);
	SetProgress(Target, Stage);
}

void UFPGLoadingWidget::SetMapId(FName InMapId)
{
	MapId = InMapId;
	ApplyMapText();
}

void UFPGLoadingWidget::ApplyMapText()
{
	if (TitleText)    { TitleText->SetText(GetMapDisplayName(MapId)); }
	if (SubtitleText) { SubtitleText->SetText(GetMapSubtitle(MapId)); }
	if (KickerText)
	{
		KickerText->SetText(MapId.IsNone() ? LOCTEXT("KickerBoot", "시스템 점검") : LOCTEXT("Kicker", "출격 준비"));
	}
}

void UFPGLoadingWidget::SetScenarioMission(FName MissionId)
{
	if (MissionId.IsNone()) { return; }
	if (!WidgetTree || !WidgetTree->RootWidget) { BuildTree(); }
	const UGameInstance* GI = GetGameInstance();
	const UFPGDataRegistry* Reg = GI ? GI->GetSubsystem<UFPGDataRegistry>() : nullptr;
	const FFPGScenarioRow* Row = Reg ? Reg->FindScenario(MissionId) : nullptr;
	if (!Row || Row->LoadingArt.IsEmpty()) { return; }

	// 그림 — 타이틀 시안과 같은 텍스처 (/Game/FPG/UI/Title/T_FPG_TitleArt_<LoadingArt>)
	const FString Name = FString(TEXT("T_FPG_TitleArt_")) + Row->LoadingArt.ToUpper();
	const FString Path = FString::Printf(TEXT("/Game/FPG/UI/Title/%s.%s"), *Name, *Name);
	if (UTexture2D* Art = LoadObject<UTexture2D>(nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet))
	{
		if (ArtImage) { ArtImage->SetBrushFromTexture(Art, /*bMatchSize=*/true); }
	}

	// 시즌 표지 — "SEASON 3" / 「그분이 오기 전에」
	if (SeasonKicker) { SeasonKicker->SetText(FText::Format(LOCTEXT("SeasonKicker", "SEASON {0}"), FText::AsNumber(Row->Act))); }
	if (SeasonTitle)  { SeasonTitle->SetText(FText::FromString(Row->ActTitle)); }
	if (SeasonCard)   { SeasonCard->SetVisibility(ESlateVisibility::HitTestInvisible); }

	// 아래 = 에피소드 — 금색 "EPISODE 1" + 굵은 제목체 큰 이름. 시즌·맵 이름은 위 표지에 있으니 부제는 숨김
	if (EpisodeKicker)
	{
		EpisodeKicker->SetText(FText::Format(LOCTEXT("EpisodeKicker", "EPISODE {0}"), FText::AsNumber(Row->Order)));
		EpisodeKicker->SetVisibility(ESlateVisibility::HitTestInvisible);
	}
	if (TitleText)
	{
		FSlateFontInfo F = DisplayFont(EpisodeFontFile, 132.f);
		F.LetterSpacing = 60;
		TitleText->SetFont(F);
		TitleText->SetText(FText::FromString(Row->Title));
		TitleText->SetShadowOffset(FVector2D(0.f, 4.f));
		TitleText->SetShadowColorAndOpacity(FLinearColor(0.f, 0.f, 0.f, 0.65f));
	}
	if (SubtitleText) { SubtitleText->SetText(FText::GetEmpty()); }   // 빈 줄로 남겨 게이지와 간격 유지
	// 왼쪽 위 단계 표지는 숨김 — 시즌 표지가 위 가운데에 있음 (사용자 요청)
	if (KickerText && KickerText->GetParent()) { KickerText->GetParent()->SetVisibility(ESlateVisibility::Collapsed); }
}

void UFPGLoadingWidget::ShowTip(int32 Index)
{
	const TArray<FText>& Tips = GetTips();
	if (TipText && Tips.Num() > 0) { TipText->SetText(Tips[Index % Tips.Num()]); }
}

void UFPGLoadingWidget::SetProgress(float InTarget, const FText& InStage)
{
	// 뒤로 가지 않습니다 — 단계가 바뀌며 목표가 잠깐 낮아져도 막대는 멈춰 있을 뿐.
	Target = FMath::Max(Target, FMath::Clamp(InTarget, 0.f, 1.f));
	Stage = InStage;
	if (StageText) { StageText->SetText(Stage); }
}

void UFPGLoadingWidget::StartFadeOut(float Seconds)
{
	if (bFading) { return; }
	bFading = true;
	FadeElapsed = 0.f;
	FadeDuration = FMath::Max(Seconds, 0.01f);
	Target = 1.f;
}

// ─────────────────────────────────────────────────────────────
// 갱신
// ─────────────────────────────────────────────────────────────

void UFPGLoadingWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	// 맵 생성 프레임은 수 초짜리 한 프레임이라 dt 가 큽니다. 애니메이션이 튀지 않게 자릅니다.
	const float Dt = FMath::Min(InDeltaTime, 0.1f);

	Displayed = FMath::FInterpTo(Displayed, Target, Dt, 6.f);
	if (Target - Displayed < 0.002f) { Displayed = Target; }
	if (Bar) { Bar->Fill = Displayed; }
	if (PercentText)
	{
		PercentText->SetText(FText::Format(LOCTEXT("PctFmt", "{0}%"), FText::AsNumber(FMath::FloorToInt(Displayed * 100.f))));
	}

	TipElapsed += Dt;
	if (TipElapsed >= TipSeconds)
	{
		TipElapsed = 0.f;
		ShowTip(++TipIndex);
	}

	if (bFading)
	{
		FadeElapsed += Dt;
		SetRenderOpacity(1.f - FMath::Clamp(FadeElapsed / FadeDuration, 0.f, 1.f));
	}
}

// ─────────────────────────────────────────────────────────────
// 배경
// ─────────────────────────────────────────────────────────────

void UFPGLoadingBackdrop::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	PaintTime += FMath::Min(InDeltaTime, 0.1f);
}

int32 UFPGLoadingBackdrop::NativePaint(const FPaintArgs& Args, const FGeometry& Geo,
	const FSlateRect& MyCullingRect, FSlateWindowElementList& Out,
	int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	const FVector2f Size = FVector2f(Geo.GetLocalSize());
	const float W = Size.X, H = Size.Y;
	const float HorizonY = H * HorizonRatio;
	const float Opacity = InWidgetStyle.GetColorAndOpacityTint().A;
	auto A = [Opacity](FLinearColor C) { C.A *= Opacity; return C; };

	// 그림 배경(D-58)이 깔려 있으면 하늘·격자·기체는 그리지 않고 스피너·아래 어둡게만
	if (!bArtMode)
	{
		// ── 하늘 → 지평선 빛 → 지면 (세로 그라데이션) ──
		{
			TArray<FSlateGradientStop> Stops;
			Stops.Add(FSlateGradientStop(FVector2D(0.f, 0.f),             A(Hex(TEXT("040C18")))));
			Stops.Add(FSlateGradientStop(FVector2D(0.f, HorizonY * 0.7f), A(Hex(TEXT("0D2742")))));
			Stops.Add(FSlateGradientStop(FVector2D(0.f, HorizonY - 1.f),  A(Hex(TEXT("2A6E9C")))));
			Stops.Add(FSlateGradientStop(FVector2D(0.f, HorizonY),        A(Hex(TEXT("0A2036")))));
			Stops.Add(FSlateGradientStop(FVector2D(0.f, H),               A(Hex(TEXT("030911")))));
			FSlateDrawElement::MakeGradient(Out, LayerId, Geo.ToPaintGeometry(), MoveTemp(Stops), Orient_Horizontal);
		}
		++LayerId;

		// ── 지평선 아래 원근 격자 — 앞으로 흘러와 "날고 있는" 느낌 ──
		{
			const FVector2f Vanish(W * 0.5f, HorizonY);
			const FLinearColor GridColor = Boost();
			// 방사선
			for (int32 i = -14; i <= 14; ++i)
			{
				const FVector2f Bottom(W * 0.5f + i * W * 0.11f, H);
				FLinearColor C = GridColor;
				C.A = 0.16f;
				Lines(Out, LayerId, Geo, { Vanish, Bottom }, A(C), 1.f);
			}
			// 가로선 — t² 로 원근감, 지평선 가까이는 흐리게
			constexpr int32 NumRows = 14;
			const float Scroll = FMath::Fractional(PaintTime * 0.35f);
			for (int32 k = 0; k < NumRows; ++k)
			{
				const float t = (k + Scroll) / NumRows;
				const float Y = HorizonY + (H - HorizonY) * t * t;
				FLinearColor C = GridColor;
				C.A = 0.22f * t;
				Lines(Out, LayerId, Geo, { FVector2f(0.f, Y), FVector2f(W, Y) }, A(C), 1.f);
			}
			// 지평선 자체
			FLinearColor HC = Hex(TEXT("8FD8FF"));
			HC.A = 0.55f;
			Lines(Out, LayerId, Geo, { FVector2f(0.f, HorizonY), FVector2f(W, HorizonY) }, A(HC), 1.5f);
		}
		++LayerId;

		// ── 기체 실루엣 (위에서 본 삼각익) — 화면 오른쪽 위에서 살짝 흔들림 ──
		{
			const float S = H / 1080.f;
			const FVector2f C(W * 0.70f, HorizonY * 0.62f + FMath::Sin(PaintTime * 1.6f) * 8.f * S);
			const float Bank = FMath::Sin(PaintTime * 0.8f) * 6.f;
			auto P = [&C, S, Bank](float X, float Y)
			{
				const float R = FMath::DegreesToRadians(Bank);
				const FVector2f V(X * S, Y * S);
				return C + FVector2f(V.X * FMath::Cos(R) - V.Y * FMath::Sin(R), V.X * FMath::Sin(R) + V.Y * FMath::Cos(R));
			};
			// 기수가 오른쪽(진행 방향). 동체 + 삼각 주익 + 수평 꼬리날개.
			TArray<FVector2f> Body = {
				P(110.f, 0.f), P(40.f, -10.f), P(-10.f, -78.f), P(-34.f, -78.f), P(-22.f, -12.f),
				P(-70.f, -12.f), P(-86.f, -36.f), P(-100.f, -36.f), P(-92.f, 0.f),
				P(-100.f, 36.f), P(-86.f, 36.f), P(-70.f, 12.f), P(-22.f, 12.f),
				P(-34.f, 78.f), P(-10.f, 78.f), P(40.f, 10.f), P(110.f, 0.f) };
			Lines(Out, LayerId, Geo, MoveTemp(Body), A(Ink()), 2.f);

			// 뒤로 흐르는 속도선
			for (int32 i = 0; i < 6; ++i)
			{
				const float Phase = FMath::Fractional(PaintTime * 0.9f + i * 0.37f);
				const float Y = (i - 2.5f) * 22.f;
				const float X0 = -120.f - Phase * 320.f;
				FLinearColor LC = Hex(TEXT("BFD8EE"));
				LC.A = 0.5f * (1.f - Phase);
				Lines(Out, LayerId, Geo, { P(X0, Y), P(X0 - 90.f, Y) }, A(LC), 1.5f);
			}
		}
		++LayerId;

	}

	// ── 우상단 스피너 — 진행이 멈춘 것처럼 보이는 구간(셰이더 컴파일)에도 살아 있음을 알림 ──
	{
		const FVector2f C(W - EdgeMargin - 18.f, EdgeMargin + 13.f);
		FLinearColor Ring = Ink();
		Ring.A = 0.15f;
		Arc(Out, LayerId, Geo, C, 16.f, 0.f, 2.f * PI, A(Ring), 3.f);
		Arc(Out, LayerId, Geo, C, 16.f, PaintTime * 5.f, PI * 0.6f, A(Boost()), 3.f, 16);
	}
	++LayerId;

	// ── 그림 배경일 때 위쪽도 살짝 어둡게 — 왼쪽 위 "출격 준비"·스피너가 밝은 하늘에서 읽히게 ──
	if (bArtMode)
	{
		TArray<FSlateGradientStop> Stops;
		Stops.Add(FSlateGradientStop(FVector2D(0.f, 0.f),      A(Hex(TEXT("030911"), 0.55f))));
		Stops.Add(FSlateGradientStop(FVector2D(0.f, H * 0.16f), A(Hex(TEXT("030911"), 0.f))));
		FSlateDrawElement::MakeGradient(Out, LayerId,
			Geo.ToPaintGeometry(FVector2f(W, H * 0.16f), FSlateLayoutTransform(FVector2f(0.f, 0.f))),
			MoveTemp(Stops), Orient_Horizontal);
	}

	// ── 아래 정보 블록 뒤 어둡게 (텍스트 대비) ──
	{
		const float Top = H * (bArtMode ? 0.45f : 0.62f);
		TArray<FSlateGradientStop> Stops;
		Stops.Add(FSlateGradientStop(FVector2D(0.f, 0.f),     A(Hex(TEXT("030911"), 0.f))));
		Stops.Add(FSlateGradientStop(FVector2D(0.f, H - Top), A(Hex(TEXT("030911"), bArtMode ? 0.86f : 0.75f))));
		FSlateDrawElement::MakeGradient(Out, LayerId,
			Geo.ToPaintGeometry(FVector2f(W, H - Top), FSlateLayoutTransform(FVector2f(0.f, Top))),
			MoveTemp(Stops), Orient_Horizontal);
	}
	++LayerId;

	return Super::NativePaint(Args, Geo, MyCullingRect, Out, LayerId, InWidgetStyle, bParentEnabled);
}

// ─────────────────────────────────────────────────────────────
// 연료 게이지 (D-58)
// ─────────────────────────────────────────────────────────────

void UFPGFuelGauge::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	PaintTime += FMath::Min(InDeltaTime, 0.1f);
}

int32 UFPGFuelGauge::NativePaint(const FPaintArgs& Args, const FGeometry& Geo,
	const FSlateRect& MyCullingRect, FSlateWindowElementList& Out,
	int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	LayerId = FPGFuel::Paint(Out, LayerId, Geo, Fill, PaintTime, InWidgetStyle.GetColorAndOpacityTint().A);
	return Super::NativePaint(Args, Geo, MyCullingRect, Out, LayerId, InWidgetStyle, bParentEnabled);
}

#undef LOCTEXT_NAMESPACE
