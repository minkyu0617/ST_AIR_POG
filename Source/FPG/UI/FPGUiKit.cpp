#include "UI/FPGUiKit.h"

#include "UI/FPGMenuWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Components/BackgroundBlur.h"
#include "Components/Border.h"
#include "Components/ButtonSlot.h"
#include "Components/Image.h"
#include "Components/ProgressBar.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Internationalization/StringTableRegistry.h"
#include "Misc/Paths.h"

#define LOCTEXT_NAMESPACE "FPGUi"

using namespace FPGHud;

namespace FPGUi
{
	FLinearColor TextOnPrimary() { return Hex(TEXT("0B1A2C")); }

	FSlateBrush RoundedBrush(const FLinearColor& Fill, float R, const FLinearColor& Outline, float OutlineWidth)
	{
		FSlateRoundedBoxBrush Brush(Fill, R);
		Brush.OutlineSettings.Color = FSlateColor(Outline);
		Brush.OutlineSettings.Width = OutlineWidth;
		return Brush;
	}

	UTextBlock* MakeText(UWidgetTree* Tree, const FText& Text, const FSlateFontInfo& InFont, const FLinearColor& Color)
	{
		UTextBlock* W = Tree->ConstructWidget<UTextBlock>();
		W->SetText(Text);
		W->SetFont(InFont);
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

	UBorder* MakePlate(UWidgetTree* Tree, UWidget* Content, const FMargin& Padding,
		const FLinearColor& Fill, float R, const FLinearColor& Outline, float OutlineWidth)
	{
		UBorder* B = Tree->ConstructWidget<UBorder>();
		B->SetBrush(RoundedBrush(Fill, R, Outline, OutlineWidth));
		B->SetPadding(Padding);
		B->SetContent(Content);
		return B;
	}

	UWidget* MakeGlass(UWidgetTree* Tree, UWidget* Content, const FMargin& Padding, const FLinearColor& Accent, float R)
	{
		UVerticalBox* V = Tree->ConstructWidget<UVerticalBox>();
		if (Accent.A > 0.f)
		{
			UImage* Bar = Tree->ConstructWidget<UImage>();
			Bar->SetBrush(RoundedBrush(Accent, 1.5f));
			UVerticalBoxSlot* BS = V->AddChildToVerticalBox(Sized(Tree, Bar, 48.f, 3.f));
			BS->SetHorizontalAlignment(HAlign_Left);
			BS->SetPadding(FMargin(0.f, 0.f, 0.f, 12.f));
		}
		UVerticalBoxSlot* CS = V->AddChildToVerticalBox(Content);
		CS->SetSize(FSlateChildSize(ESlateSizeRule::Fill));

		UBorder* B = Tree->ConstructWidget<UBorder>();
		B->SetBrush(RoundedBrush(Hex(TEXT("061222"), 0.58f), R, Hex(TEXT("FFFFFF"), 0.16f), 1.f));
		B->SetPadding(Padding);
		B->SetContent(V);

		UBackgroundBlur* Blur = Tree->ConstructWidget<UBackgroundBlur>();
		Blur->SetBlurStrength(8.f);
		Blur->SetCornerRadius(FVector4(R, R, R, R));
		Blur->SetPadding(FMargin(0.f));
		Blur->SetContent(B);
		return Blur;
	}

	UBorder* MakeKeycap(UWidgetTree* Tree, const FText& Label)
	{
		UTextBlock* T = MakeText(Tree, Label, Font(20.f, "Bold"), Ink());
		UBorder* B = MakePlate(Tree, T, FMargin(10.f, 2.f), Plate(), 6.f, Hex(TEXT("FFFFFF"), 0.8f), 1.5f);
		B->SetHorizontalAlignment(HAlign_Center);
		return B;
	}

	FButtonStyle MakeButtonStyle(bool bSelected, int32 Kind)
	{
		FButtonStyle S;
		if (Kind == 2)
		{
			// 타일 — 각진 테두리. 고르면 금색 굵은 테, 올리면 금색 옅은 테 (D-40)
			const FLinearColor Gold = Hex(TEXT("D8B46A"));
			const float R = 2.f;
			if (bSelected)
			{
				S.SetNormal(RoundedBrush(Hex(TEXT("D8B46A"), 0.10f), R, Gold, 3.f));
				S.SetHovered(RoundedBrush(Hex(TEXT("D8B46A"), 0.18f), R, Hex(TEXT("F3D898")), 3.f));
				S.SetPressed(RoundedBrush(Hex(TEXT("D8B46A"), 0.24f), R, Gold, 3.f));
				S.SetDisabled(RoundedBrush(Hex(TEXT("D8B46A"), 0.08f), R, Hex(TEXT("D8B46A"), 0.7f), 3.f));
			}
			else
			{
				S.SetNormal(RoundedBrush(FLinearColor::Transparent, R, Hex(TEXT("D8B46A"), 0.22f), 1.f));
				S.SetHovered(RoundedBrush(Hex(TEXT("FFFFFF"), 0.06f), R, Hex(TEXT("D8B46A"), 0.85f), 2.f));
				S.SetPressed(RoundedBrush(Hex(TEXT("FFFFFF"), 0.10f), R, Gold, 2.f));
				S.SetDisabled(RoundedBrush(Hex(TEXT("000000"), 0.35f), R, Hex(TEXT("FFFFFF"), 0.06f), 1.f));
			}
		}
		else if (Kind == 1)
		{
			S.SetNormal(RoundedBrush(Select(), Radius));
			S.SetHovered(RoundedBrush(Hex(TEXT("FFD36E")), Radius, Hex(TEXT("FFFFFF"), 0.9f), 2.f));
			S.SetPressed(RoundedBrush(Hex(TEXT("E0A52A")), Radius));
			S.SetDisabled(RoundedBrush(Hex(TEXT("5A6472"), 0.55f), Radius));
		}
		else if (bSelected)
		{
			S.SetNormal(RoundedBrush(Hex(TEXT("FFC23D"), 0.16f), Radius, Select(), 2.f));
			S.SetHovered(RoundedBrush(Hex(TEXT("FFC23D"), 0.26f), Radius, Select(), 2.f));
			S.SetPressed(RoundedBrush(Hex(TEXT("FFC23D"), 0.34f), Radius, Select(), 2.f));
			S.SetDisabled(RoundedBrush(Hex(TEXT("FFC23D"), 0.08f), Radius, Hex(TEXT("FFC23D"), 0.4f), 2.f));
		}
		else
		{
			S.SetNormal(RoundedBrush(Hex(TEXT("0A1A2E"), 0.55f), Radius, PlateEdge(), 1.f));
			S.SetHovered(RoundedBrush(Hex(TEXT("1B3A5C"), 0.78f), Radius, Hex(TEXT("FFFFFF"), 0.42f), 1.f));
			S.SetPressed(RoundedBrush(Hex(TEXT("0B2440"), 0.92f), Radius, Hex(TEXT("FFFFFF"), 0.42f), 1.f));
			S.SetDisabled(RoundedBrush(Hex(TEXT("0A1A2E"), 0.32f), Radius, Hex(TEXT("FFFFFF"), 0.06f), 1.f));
		}
		S.SetNormalPadding(FMargin(0.f));
		S.SetPressedPadding(FMargin(0.f));
		return S;
	}

	UWidget* MakeScrim(UWidgetTree* Tree, const FLinearColor& Color)
	{
		UBorder* B = Tree->ConstructWidget<UBorder>();
		B->SetBrush(FSlateColorBrush(FLinearColor::White));
		B->SetBrushColor(Color);
		return B;
	}

	FText ModeName(FName Id)
	{
		if (Id == TEXT("SingleEndurance")) { return LOCTEXT("Mode_SingleEndurance", "거리 도전"); }
		if (Id == TEXT("SpeedSolo"))       { return LOCTEXT("Mode_SpeedSolo", "스피드 · 개인전"); }
		if (Id == TEXT("SpeedTeam"))       { return LOCTEXT("Mode_SpeedTeam", "스피드 · 팀전"); }
		if (Id == TEXT("BattleFFA"))       { return LOCTEXT("Mode_BattleFFA", "전투 · 개인전"); }
		if (Id == TEXT("BattleTeam"))      { return LOCTEXT("Mode_BattleTeam", "전투 · 팀전"); }
		if (Id == TEXT("Scenario"))        { return LOCTEXT("Mode_Scenario", "시나리오"); }
		return FText::FromName(Id);
	}

	FText MapName(FName Id, const FString& Label)
	{
		if (Id == TEXT("MAP_NEW_YORK")) { return LOCTEXT("Map_NY", "뉴욕"); }
		if (Id == TEXT("MAP_LONDON"))   { return LOCTEXT("Map_LDN", "런던"); }
		if (Id == TEXT("MAP_SHANGHAI")) { return LOCTEXT("Map_SH", "상하이"); }
		if (Id == TEXT("MAP_KENYA"))    { return LOCTEXT("Map_KE", "케냐"); }
		if (Id == TEXT("MAP_SEOUL"))    { return LOCTEXT("Map_SEL", "서울"); }
		if (Id == TEXT("MAP_SPACE"))    { return LOCTEXT("Map_SPC", "우주"); }
		return Label.IsEmpty() ? FText::FromName(Id) : FText::FromString(Label);
	}

	FText AircraftName(FName Id)
	{
		FString S = Id.ToString();
		S.RemoveFromStart(TEXT("AIRCRAFT_"));
		S = S.Left(1).ToUpper() + S.Mid(1).ToLower();
		return FText::FromString(S);
	}

	FText Clock(float Seconds)
	{
		const int32 Sec = FMath::Max(0, FMath::RoundToInt(Seconds));
		return FText::FromString(FString::Printf(TEXT("%d:%02d"), Sec / 60, Sec % 60));
	}

	FText Str(const TCHAR* Key)
	{
		if (!FStringTableRegistry::Get().FindStringTable(StringTableId).IsValid())
		{
			// LOCTABLE_FROMFILE_GAME 과 같음 — 경로는 Content/ 기준.
			FStringTableRegistry::Get().Internal_LocTableFromFile(StringTableId, StringTableId,
				TEXT("Strings/FPGStrings.csv"), FPaths::ProjectContentDir());
		}
		return FText::FromStringTable(StringTableId, Key);
	}
}

// ─────────────────────────────────────────────────────────────

TSharedRef<SWidget> UFPGScreenWidget::RebuildWidget()
{
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		BuildTree();
	}
	return Super::RebuildWidget();
}

void UFPGScreenWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	RefreshDynamic();
}

UFPGMenuButton* UFPGScreenWidget::MakeButton(UWidget* Content, TFunction<void()> OnClick,
	TFunction<bool()> IsSelected, TFunction<bool()> IsEnabled, EButtonKind Kind, const FMargin& ContentPadding)
{
	UFPGMenuButton* B = WidgetTree->ConstructWidget<UFPGMenuButton>();
	B->SetStyle(FPGUi::MakeButtonStyle(false, static_cast<int32>(Kind)));
	if (UButtonSlot* S = Cast<UButtonSlot>(B->AddChild(Content)))
	{
		S->SetPadding(ContentPadding);
		S->SetHorizontalAlignment(HAlign_Fill);
		S->SetVerticalAlignment(VAlign_Fill);
	}
	TWeakObjectPtr<UFPGScreenWidget> WeakThis(this);
	B->Bind([WeakThis, OnClick]()
	{
		if (OnClick) { OnClick(); }
		if (WeakThis.IsValid()) { WeakThis->RefreshDynamic(); }
	});

	FSelectable Sel;
	Sel.Button = B;
	Sel.IsSelected = MoveTemp(IsSelected);
	Sel.IsEnabled = MoveTemp(IsEnabled);
	Sel.Kind = Kind;
	Selectables.Add(MoveTemp(Sel));
	return B;
}

UFPGMenuButton* UFPGScreenWidget::MakeTextButton(const FText& Label, TFunction<void()> OnClick, EButtonKind Kind,
	float FontPx, TFunction<bool()> IsEnabled)
{
	const bool bPrimary = Kind == EButtonKind::Primary;
	UTextBlock* T = FPGUi::MakeText(WidgetTree, Label, Font(FontPx, "Bold"), bPrimary ? FPGUi::TextOnPrimary() : Ink());
	if (bPrimary) { T->SetShadowColorAndOpacity(FLinearColor::Transparent); }
	T->SetJustification(ETextJustify::Center);
	return MakeButton(T, MoveTemp(OnClick), nullptr, MoveTemp(IsEnabled), Kind, FMargin(28.f, 14.f));
}

UTextBlock* UFPGScreenWidget::MakeDynText(TFunction<FText()> Getter, const FSlateFontInfo& InFont, const FLinearColor& Color)
{
	UTextBlock* W = FPGUi::MakeText(WidgetTree, FText::GetEmpty(), InFont, Color);
	DynTexts.Add({ W, MoveTemp(Getter) });
	return W;
}

UProgressBar* UFPGScreenWidget::MakeDynBar(TFunction<float()> Getter, const FLinearColor& Fill, float Height)
{
	UProgressBar* Bar = WidgetTree->ConstructWidget<UProgressBar>();
	FProgressBarStyle Style;
	Style.SetBackgroundImage(FPGUi::RoundedBrush(PlateDeep(), Height * 0.5f, Hex(TEXT("FFFFFF"), 0.22f), 1.f));
	Style.SetFillImage(FPGUi::RoundedBrush(FLinearColor::White, Height * 0.5f));
	Style.SetMarqueeImage(FSlateNoResource());
	Bar->SetWidgetStyle(Style);
	Bar->SetFillColorAndOpacity(Fill);
	DynBars.Add({ Bar, MoveTemp(Getter) });
	return Bar;
}

void UFPGScreenWidget::RefreshDynamic()
{
	for (FDynText& D : DynTexts) { if (D.Widget && D.Get) { D.Widget->SetText(D.Get()); } }
	for (FDynBar& B : DynBars)   { if (B.Widget && B.Get) { B.Widget->SetPercent(B.Get()); } }
	for (FSelectable& S : Selectables)
	{
		if (!S.Button) { continue; }
		const bool bSel = S.IsSelected ? S.IsSelected() : false;
		const bool bEn = S.IsEnabled ? S.IsEnabled() : true;
		const int8 State = (bSel ? 1 : 0) | (bEn ? 2 : 0);
		if (State == S.LastState) { continue; }
		S.LastState = State;
		S.Button->SetStyle(FPGUi::MakeButtonStyle(bSel, static_cast<int32>(S.Kind)));
		S.Button->SetIsEnabled(bEn);
		S.Button->SetRenderOpacity(bEn ? 1.f : 0.45f);
	}
}

#undef LOCTEXT_NAMESPACE
