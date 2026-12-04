#include "UI/FPGTitleWidget.h"

#include "UI/FPGMenuWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"

#define LOCTEXT_NAMESPACE "FPGTitle"

using namespace FPGHud;
using namespace FPGUi;

void UFPGTitleWidget::BuildTree()
{
	UWidgetTree* T = WidgetTree;
	UCanvasPanel* Root = T->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("TitleRoot"));
	T->RootWidget = Root;

	// 홈 화면과 같은 새벽 하늘 — 타이틀에서 홈으로 넘어갈 때 배경이 끊기지 않습니다.
	{
		UFPGMenuBackdrop* Backdrop = CreateWidget<UFPGMenuBackdrop>(this, UFPGMenuBackdrop::StaticClass());
		UCanvasPanelSlot* S = Root->AddChildToCanvas(Backdrop);
		S->SetAnchors(FAnchors(0.f, 0.f, 1.f, 1.f));
		S->SetOffsets(FMargin(0.f));
	}

	UVerticalBox* V = T->ConstructWidget<UVerticalBox>();
	Content = V;
	{
		// 강조선 — HUD 유리 패널의 위쪽 선과 같은 색
		UBorder* Bar = T->ConstructWidget<UBorder>();
		Bar->SetBrush(RoundedBrush(Record(), 2.f));
		UVerticalBoxSlot* BS = V->AddChildToVerticalBox(Sized(T, Bar, 96.f, 6.f));
		BS->SetPadding(FMargin(6.f, 0.f, 0.f, 18.f));
		BS->SetHorizontalAlignment(HAlign_Left);
	}
	UTextBlock* Title = MakeText(T, GameTitle(), Numeric(120.f), Ink());
	Title->SetAutoWrapText(true);
	Title->SetLineHeightPercentage(0.88f);
	Title->SetShadowOffset(FVector2D(0.f, 3.f));
	V->AddChildToVerticalBox(Title);
	V->AddChildToVerticalBox(MakeText(T, Str(TEXT("GAME_TAGLINE")), Font(30.f, "Medium"), Record()))
		->SetPadding(FMargin(6.f, 18.f, 0.f, 0.f));
	{
		UCanvasPanelSlot* S = Root->AddChildToCanvas(Sized(T, V, 1500.f, 0.f));
		S->SetAnchors(FAnchors(0.f, 0.42f));
		S->SetAlignment(FVector2D(0.f, 0.5f));
		S->SetPosition(FVector2D(120.f, 0.f));
		S->SetAutoSize(true);
	}

	// "아무 키나 누르세요" — 화면 아래 가운데, 천천히 깜빡임
	{
		UTextBlock* P = MakeText(T, Str(TEXT("PRESS_ANY_KEY")), Font(30.f, "Bold"), Ink());
		P->SetJustification(ETextJustify::Center);
		// 구름 위에 놓이므로 유리 대신 진한 판 — 밝은 배경에서도 읽히게
		Prompt = MakePlate(T, P, FMargin(44.f, 16.f), Hex(TEXT("061222"), 0.82f), 30.f, Hex(TEXT("FFC23D"), 0.6f), 1.5f);
		UCanvasPanelSlot* S = Root->AddChildToCanvas(Prompt);
		S->SetAnchors(FAnchors(0.5f, 1.f));
		S->SetAlignment(FVector2D(0.5f, 1.f));
		S->SetPosition(FVector2D(0.f, -140.f));
		S->SetAutoSize(true);
	}
	// 오른쪽 아래 — 빌드 표시 (스크린샷이 어느 단계인지 알 수 있게)
	{
		UTextBlock* B = MakeText(T, LOCTEXT("Build", "개발 빌드 · M1 수직 슬라이스"), Font(20.f), InkSub());
		UCanvasPanelSlot* S = Root->AddChildToCanvas(B);
		S->SetAnchors(FAnchors(1.f, 1.f));
		S->SetAlignment(FVector2D(1.f, 1.f));
		S->SetPosition(FVector2D(-48.f, -36.f));
		S->SetAutoSize(true);
	}
}

void UFPGTitleWidget::NativeConstruct()
{
	Super::NativeConstruct();
	SetIsFocusable(true);
}

void UFPGTitleWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	Time += InDeltaTime;
	if (Prompt)
	{
		// 1.6초 주기로 0.6 ~ 1.0
		Prompt->SetRenderOpacity(0.8f + 0.2f * FMath::Cos(Time * UE_TWO_PI / 1.6f));
	}
	if (FadeLeft >= 0.f)
	{
		FadeLeft -= InDeltaTime;
		SetRenderOpacity(FMath::Clamp(FadeLeft / FadeSec, 0.f, 1.f));
		if (FadeLeft <= 0.f)
		{
			FadeLeft = -1.f;
			TFunction<void()> Fn = MoveTemp(OnContinue);
			OnContinue = nullptr;
			if (Fn) { Fn(); }
		}
	}
}

void UFPGTitleWidget::Continue()
{
	if (FadeLeft >= 0.f || !OnContinue) { return; }
	FadeLeft = FadeSec;
}

FReply UFPGTitleWidget::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	Continue();
	return FReply::Handled();
}

FReply UFPGTitleWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	Continue();
	return FReply::Handled();
}

#undef LOCTEXT_NAMESPACE
