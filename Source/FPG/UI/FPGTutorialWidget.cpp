#include "UI/FPGTutorialWidget.h"

#include "Core/Services/FPGProfileSubsystem.h"
#include "Flight/FPGAircraftPawn.h"
#include "Flight/FPGInputHandler.h"
#include "Flight/FlightTypes.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/ProgressBar.h"
#include "Components/SizeBox.h"
#include "Components/Spacer.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"

#define LOCTEXT_NAMESPACE "FPGTutorial"

using namespace FPGHud;
using namespace FPGUi;

namespace
{
	bool Has(uint8 Flags, EFPGInputFlags F) { return (Flags & static_cast<uint8>(F)) != 0; }
}

void UFPGTutorialWidget::BuildTree()
{
	const FFPGKeyBindings K;
	auto Key = [](const FKey& Key) { return Key.GetDisplayName(false); };
	Steps = {
		{ EStep::Thrust, LOCTEXT("T1", "가속"), LOCTEXT("B1", "누르고 있으면 빨라집니다. 떼면 순항 속도로 돌아옵니다."), Key(K.Thrust), 1.0f },
		{ EStep::Roll, LOCTEXT("T2", "기울여 선회"), LOCTEXT("B2", "기체를 기울이면 그쪽으로 돕니다. 많이 기울일수록 급하게 돕니다."),
			FText::Format(LOCTEXT("K2", "{0} / {1}"), Key(K.RollLeft), Key(K.RollRight)), 1.2f },
		{ EStep::Vector, LOCTEXT("T3", "벡터 기동"), LOCTEXT("B3", "누른 채로 방향키를 쓰면 기수를 들고 내립니다. 상승·하강은 이걸로."),
			FText::Format(LOCTEXT("K3", "{0} + {1}/{2}"), Key(K.Vector), Key(K.Thrust), Key(K.Brake)), 1.0f },
		{ EStep::Boost, LOCTEXT("T4", "부스트"), LOCTEXT("B4", "짧게 크게 빨라집니다. 쓰고 나면 잠시 충전해야 합니다."), Key(K.Boost), 0.3f },
		{ EStep::Fire, LOCTEXT("T5", "사격"), LOCTEXT("B5", "기총은 무한입니다. 고른 아이템도 같은 버튼으로 씁니다."), Key(K.Fire), 0.4f },
		{ EStep::Item, LOCTEXT("T6", "아이템 바꾸기"), LOCTEXT("B6", "슬롯을 차례로 고릅니다. 마우스 휠·1~3 으로도 고를 수 있습니다."), Key(K.CycleItem), 0.f },
	};
	if (bBattle)
	{
		Steps.Add({ EStep::Shop, LOCTEXT("T7", "코인과 무기점"), LOCTEXT("B7", "하늘의 코인을 지나가며 모으고, 무기점 근처에서 숫자키로 무기를 삽니다. 코인은 이 판이 끝나면 사라집니다."),
			LOCTEXT("K7", "1 ~ 4"), 7.f });
	}
	Steps.Add({ EStep::Done, LOCTEXT("T8", "준비 완료"), LOCTEXT("B8", "즐거운 비행 되세요! 일시정지 → 조작법에서 다시 볼 수 있습니다."), FText::FromString(TEXT("ESC")), 3.5f });

	UWidgetTree* T = WidgetTree;
	UCanvasPanel* Root = T->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("TutorialRoot"));
	T->RootWidget = Root;

	UVerticalBox* V = T->ConstructWidget<UVerticalBox>();
	UHorizontalBox* Top = T->ConstructWidget<UHorizontalBox>();
	Top->AddChildToHorizontalBox(MakeText(T, LOCTEXT("Head", "조작 익히기"), Font(20.f, "Bold"), Climb()))->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	Top->AddChildToHorizontalBox(MakeDynText([this]()
	{
		return FText::Format(LOCTEXT("Count", "{0} / {1}"), FText::AsNumber(FMath::Min(Index + 1, Steps.Num())), FText::AsNumber(Steps.Num()));
	}, Font(20.f, "Bold"), InkSub()));
	V->AddChildToVerticalBox(Top);

	UHorizontalBox* TitleRow = T->ConstructWidget<UHorizontalBox>();
	TitleRow->AddChildToHorizontalBox(MakeDynText([this]() { return Steps.IsValidIndex(Index) ? Steps[Index].Title : FText::GetEmpty(); },
		Font(34.f, "Bold"), Ink()))->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	UTextBlock* KeyT = MakeDynText([this]() { return Steps.IsValidIndex(Index) ? Steps[Index].Keys : FText::GetEmpty(); }, Font(24.f, "Bold"), Ink());
	TitleRow->AddChildToHorizontalBox(MakePlate(T, KeyT, FMargin(12.f, 2.f), Plate(), 6.f, Hex(TEXT("FFFFFF"), 0.8f), 1.5f))
		->SetVerticalAlignment(VAlign_Center);
	V->AddChildToVerticalBox(TitleRow)->SetPadding(FMargin(0.f, 4.f, 0.f, 6.f));

	UTextBlock* Body = MakeDynText([this]() { return Steps.IsValidIndex(Index) ? Steps[Index].Body : FText::GetEmpty(); }, Font(20.f), InkSub());
	Body->SetAutoWrapText(true);
	V->AddChildToVerticalBox(Body);
	V->AddChildToVerticalBox(Sized(T, MakeDynBar([this]() { return Progress; }, Climb(), 6.f), 0.f, 6.f))->SetPadding(FMargin(0.f, 12.f, 0.f, 10.f));
	UTextBlock* Hint = MakeText(T, LOCTEXT("SkipHint", "Enter 넘기기 · Backspace 끄기"), Font(20.f), Hex(TEXT("9FB7CF")));
	Hint->SetAutoWrapText(true);
	V->AddChildToVerticalBox(Hint);

	UCanvasPanelSlot* S = Root->AddChildToCanvas(Sized(T, MakeGlass(T, V, FMargin(22.f, 16.f, 22.f, 16.f), Climb(), 14.f), 372.f, 0.f));
	S->SetAnchors(FAnchors(1.f, 0.36f));
	S->SetAlignment(FVector2D(1.f, 0.f));
	S->SetPosition(FVector2D(-40.f, 0.f));
	S->SetAutoSize(true);
	SetVisibility(ESlateVisibility::HitTestInvisible);
}

bool UFPGTutorialWidget::KeyEdge(const FKey& Key, bool& bWasDown) const
{
	const APlayerController* PC = GetOwningPlayer();
	const bool bDown = PC && PC->IsInputKeyDown(Key);
	const bool bEdge = bDown && !bWasDown;
	bWasDown = bDown;
	return bEdge;
}

void UFPGTutorialWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	if (bFinished || !Steps.IsValidIndex(Index) || UGameplayStatics::IsGamePaused(this)) { return; }

	const FFPGKeyBindings K;
	if (KeyEdge(EKeys::BackSpace, bPrevBack)) { Finish(true); return; }
	if (KeyEdge(EKeys::Enter, bPrevEnter)) { Advance(); return; }
	const bool bCycled = KeyEdge(K.CycleItem, bPrevCycle);

	const APlayerController* PC = GetOwningPlayer();
	const AFPGAircraftPawn* Pawn = PC ? Cast<AFPGAircraftPawn>(PC->GetPawn()) : nullptr;
	const uint8 F = Pawn ? Pawn->GetLastInputFlags() : 0;
	const FStep& Step = Steps[Index];
	StepTime += InDeltaTime;

	bool bDoing = false;
	switch (Step.Kind)
	{
	case EStep::Thrust: bDoing = Has(F, EFPGInputFlags::Thrust); break;
	case EStep::Roll:   bDoing = Has(F, EFPGInputFlags::RollLeft) || Has(F, EFPGInputFlags::RollRight); break;
	case EStep::Vector: bDoing = Has(F, EFPGInputFlags::Vector) && (Has(F, EFPGInputFlags::Thrust) || Has(F, EFPGInputFlags::Brake)); break;
	case EStep::Boost:  bDoing = Has(F, EFPGInputFlags::Boost); break;
	case EStep::Fire:   bDoing = Has(F, EFPGInputFlags::Fire); break;
	case EStep::Item:   if (bCycled) { Progress = 1.f; } break;
	case EStep::Shop:
	case EStep::Done:   bDoing = true; break;   // 읽는 시간
	}
	if (bDoing && Step.Need > 0.f) { Progress = FMath::Min(1.f, Progress + InDeltaTime / Step.Need); }

	// 다 채운 뒤 0.35 초 보여 주고 넘어갑니다 (막대가 차는 걸 봐야 "됐다"는 느낌이 남).
	if (Progress >= 1.f)
	{
		DoneFor += InDeltaTime;
		if (DoneFor >= 0.35f) { Advance(); }
	}
}

void UFPGTutorialWidget::Advance()
{
	Progress = 0.f;
	StepTime = 0.f;
	DoneFor = 0.f;
	if (++Index >= Steps.Num()) { Finish(false); }
}

void UFPGTutorialWidget::JumpToStep(int32 InIndex)
{
	Index = FMath::Clamp(InIndex, 0, FMath::Max(0, Steps.Num() - 1));
	Progress = 0.45f;
	StepTime = 0.f;
}

void UFPGTutorialWidget::Finish(bool bSkipped)
{
	bFinished = true;
	if (UFPGProfileSubsystem* P = UFPGProfileSubsystem::Get(this))
	{
		P->GetProfile()->bTutorialDone = true;
		P->Save();
	}
	UE_LOG(LogTemp, Log, TEXT("FPG: 튜토리얼 %s (%d/%d 단계)"), bSkipped ? TEXT("건너뜀") : TEXT("완료"), Index, Steps.Num());
	RemoveFromParent();
}

#undef LOCTEXT_NAMESPACE
