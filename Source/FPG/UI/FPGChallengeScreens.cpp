#include "UI/FPGChallengeScreens.h"

#include "UI/FPGHUD.h"
#include "UI/FPGHudWidget.h"
#include "UI/FPGMenuWidget.h"
#include "Core/Services/FPGChallengeRecords.h"
#include "Core/Services/FPGDataRegistry.h"
#include "Core/Services/FPGProfileSave.h"
#include "Core/Services/FPGProfileSubsystem.h"
#include "Flight/FPGAircraftPawn.h"
#include "Gameplay/FPGChallengeDirector.h"
#include "Gameplay/FPGItemRules.h"
#include "Gameplay/FPGReplayDirector.h"
#include "Items/FPGItemVisuals.h"
#include "Modes/FPGFrontEndGameMode.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/ProgressBar.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/Spacer.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"

#define LOCTEXT_NAMESPACE "FPGChallengeScreens"

using namespace FPGHud;
using namespace FPGUi;
using FPGChallenge::EPeriod;

namespace
{
	UCanvasPanelSlot* FillSlot(UCanvasPanel* Root, UWidget* W)
	{
		UCanvasPanelSlot* S = Root->AddChildToCanvas(W);
		S->SetAnchors(FAnchors(0.f, 0.f, 1.f, 1.f));
		S->SetOffsets(FMargin(0.f));
		return S;
	}

	UCanvasPanelSlot* Pin(UCanvasPanel* Root, UWidget* W, const FVector2D& Anchor, const FVector2D& Offset = FVector2D::ZeroVector)
	{
		UCanvasPanelSlot* S = Root->AddChildToCanvas(W);
		S->SetAnchors(FAnchors(Anchor.X, Anchor.Y));
		S->SetAlignment(Anchor);
		S->SetPosition(Offset);
		S->SetAutoSize(true);
		return S;
	}

	/** 생존 시간 — "3:12.4" (기록은 0.1초까지 보여 줌). */
	FText SurviveClock(float Sec)
	{
		const float S = FMath::Max(0.f, Sec);
		const int32 Min = FMath::FloorToInt(S / 60.f);
		const float Rest = S - Min * 60.f;
		return FText::FromString(FString::Printf(TEXT("%d:%04.1f"), Min, Rest));
	}

	FText RunDate(const FFPGChallengeRun& R, int32 OffsetH)
	{
		const FDateTime L = R.PlayedAtUtc + FTimespan::FromHours(OffsetH);
		return FText::FromString(FString::Printf(TEXT("%04d.%02d.%02d %02d:%02d"), L.GetYear(), L.GetMonth(), L.GetDay(), L.GetHour(), L.GetMinute()));
	}

	int32 OffsetHours(const UObject* Ctx)
	{
		const UFPGChallengeSubsystem* S = UFPGChallengeSubsystem::Get(Ctx);
		return S ? S->GetUtcOffsetHours() : 9;
	}
}

// ─────────────────────────────────────────────────────────────
// 홈 화면 — 개인 모드 · 챌린지 탭
// ─────────────────────────────────────────────────────────────

void UFPGChallengeMenuWidget::BuildTree()
{
	UWidgetTree* T = WidgetTree;
	UFPGChallengeSubsystem* Rec = UFPGChallengeSubsystem::Get(this);
	Period = Rec ? Rec->LastViewedPeriod : EPeriod::Week;
	Key = Rec ? Rec->CurrentPeriodKey(Period) : FString();

	UHorizontalBox* Root = T->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("ChallengeRoot"));
	T->RootWidget = Root;

	// ── 왼쪽: 규칙 · 내 기록 · 출격 ──
	{
		UVerticalBox* V = T->ConstructWidget<UVerticalBox>();
		V->AddChildToVerticalBox(MakeText(T, LOCTEXT("Title", "챌린지"), Font(44.f, "Bold"), Ink()));
		UTextBlock* Rules = MakeText(T, LOCTEXT("Rules",
			"목숨 1개. 적이 끝없이 몰려오고 시간이 갈수록 수·체력·속도가 오릅니다.\n격추하거나 피해서 가장 오래 살아남으십시오. 격추 3회마다 아이템 보급, 가끔 에이스가 나타납니다."),
			Font(20.f, "Medium"), InkSub());
		Rules->SetAutoWrapText(true);
		V->AddChildToVerticalBox(Rules)->SetPadding(FMargin(0.f, 4.f, 0.f, 16.f));

		auto Stat = [&](const FText& Label, TFunction<FText()> Value, const FLinearColor& C)
		{
			UVerticalBox* S = T->ConstructWidget<UVerticalBox>();
			S->AddChildToVerticalBox(MakeText(T, Label, Font(18.f, "Medium"), InkSub()));
			S->AddChildToVerticalBox(MakeDynText(MoveTemp(Value), Numeric(34.f), C));
			return MakePlate(T, S, FMargin(16.f, 10.f), PlateDeep(), 10.f);
		};
		UHorizontalBox* Stats = T->ConstructWidget<UHorizontalBox>();
		Stats->AddChildToHorizontalBox(Stat(LOCTEXT("Best", "개인 최고"), [this]()
		{
			const UFPGChallengeSubsystem* R = UFPGChallengeSubsystem::Get(this);
			const FFPGChallengeRun* B = R ? R->GetPersonalBest() : nullptr;
			return B ? SurviveClock(B->SurviveSec) : LOCTEXT("NoBest", "—");
		}, Record()))->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		Stats->AddChildToHorizontalBox(Stat(LOCTEXT("BestKills", "그때 격추"), [this]()
		{
			const UFPGChallengeSubsystem* R = UFPGChallengeSubsystem::Get(this);
			const FFPGChallengeRun* B = R ? R->GetPersonalBest() : nullptr;
			return B ? FText::AsNumber(B->Kills) : LOCTEXT("NoBest2", "—");
		}, Ink()))->SetPadding(FMargin(10.f, 0.f, 0.f, 0.f));
		Stats->AddChildToHorizontalBox(Stat(LOCTEXT("Plays", "도전"), [this]()
		{
			const UFPGChallengeSubsystem* R = UFPGChallengeSubsystem::Get(this);
			return FText::AsNumber(R ? R->GetLocalRuns().Num() : 0);
		}, Ink()))->SetPadding(FMargin(10.f, 0.f, 0.f, 0.f));
		V->AddChildToVerticalBox(Stats);

		V->AddChildToVerticalBox(MakeText(T, LOCTEXT("Recent", "최근 기록"), Font(20.f, "Bold"), Select()))->SetPadding(FMargin(0.f, 18.f, 0.f, 6.f));
		UScrollBox* RecentScroll = T->ConstructWidget<UScrollBox>();
		RecentBox = T->ConstructWidget<UVerticalBox>();
		RecentScroll->AddChild(RecentBox);
		V->AddChildToVerticalBox(RecentScroll)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));

		UTextBlock* Where = MakeDynText([this]()
		{
			const UFPGProfileSubsystem* P = UFPGProfileSubsystem::Get(this);
			const FName Air = P ? P->GetProfile()->AircraftId : NAME_None;
			const FName Map = UFPGChallengeSubsystem::ChallengeMapId();
			return FText::Format(LOCTEXT("Where", "맵 {0} · 기체 {1} (개인 설정에서 바꿈)"), MapName(Map), AircraftName(Air));
		}, Font(19.f, "Medium"), InkSub());
		V->AddChildToVerticalBox(Where)->SetPadding(FMargin(0.f, 10.f, 0.f, 8.f));
		V->AddChildToVerticalBox(MakeTextButton(LOCTEXT("Launch", "챌린지 출격"), [this]() { AFPGFrontEndGameMode::LaunchChallenge(this); }, EButtonKind::Primary, 30.f));
		Root->AddChildToHorizontalBox(Sized(T, V, 560.f, 0.f));
	}

	// ── 오른쪽: 순위표 · 명예의 전당 ──
	{
		UVerticalBox* V = T->ConstructWidget<UVerticalBox>();
		UHorizontalBox* Head = T->ConstructWidget<UHorizontalBox>();
		Head->AddChildToHorizontalBox(MakeText(T, LOCTEXT("Board", "명예의 전당"), Font(34.f, "Bold"), Ink()))->SetVerticalAlignment(VAlign_Center);
		Head->AddChildToHorizontalBox(T->ConstructWidget<USpacer>())->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		Head->AddChildToHorizontalBox(MakeDynText([this]()
		{
			const UFPGChallengeSubsystem* R = UFPGChallengeSubsystem::Get(this);
			if (!R) { return FText::GetEmpty(); }
			return R->Backend().IsOnline() ? FText::Format(LOCTEXT("SrcOnline", "{0} · 모든 사용자"), R->Backend().GetDisplayName())
				: FText::Format(LOCTEXT("SrcLocal", "{0} 기준 (서버 연결 전)"), R->Backend().GetDisplayName());
		}, Font(18.f, "Medium"), InkSub()))->SetVerticalAlignment(VAlign_Center);
		V->AddChildToVerticalBox(Head);

		// 기간 탭
		UHorizontalBox* Tabs = T->ConstructWidget<UHorizontalBox>();
		for (int32 p = 0; p < FPGChallenge::NumPeriods; ++p)
		{
			const EPeriod P = static_cast<EPeriod>(p);
			UTextBlock* L = MakeText(T, FPGChallenge::PeriodName(P), Font(22.f, "Bold"), Ink());
			L->SetJustification(ETextJustify::Center);
			Tabs->AddChildToHorizontalBox(MakeButton(L, [this, P]() { SetPeriod(P); }, [this, P]() { return Period == P; }, nullptr, EButtonKind::Normal, FMargin(24.f, 8.f)))
				->SetPadding(FMargin(0.f, 0.f, 8.f, 0.f));
		}
		V->AddChildToVerticalBox(Tabs)->SetPadding(FMargin(0.f, 10.f, 0.f, 8.f));

		// 기간 넘기기 ‹ 2026년 51주차 ›
		UHorizontalBox* Nav = T->ConstructWidget<UHorizontalBox>();
		Nav->AddChildToHorizontalBox(MakeTextButton(FText::FromString(TEXT("‹")), [this]() { ShiftKey(-1); }, EButtonKind::Normal, 26.f,
			[this]() { return Period != EPeriod::AllTime; }));
		UTextBlock* KeyText = MakeDynText([this]()
		{
			const UFPGChallengeSubsystem* R = UFPGChallengeSubsystem::Get(this);
			const bool bNow = R && R->CurrentPeriodKey(Period) == Key;
			const FText Label = FPGChallenge::PeriodLabel(Period, Key);
			return (bNow && Period != EPeriod::AllTime) ? FText::Format(LOCTEXT("KeyNow", "{0} (지금)"), Label) : Label;
		}, Font(24.f, "Bold"), Select());
		KeyText->SetJustification(ETextJustify::Center);
		Nav->AddChildToHorizontalBox(Sized(T, KeyText, 320.f, 0.f))->SetVerticalAlignment(VAlign_Center);
		Nav->AddChildToHorizontalBox(MakeTextButton(FText::FromString(TEXT("›")), [this]() { ShiftKey(+1); }, EButtonKind::Normal, 26.f, [this]()
		{
			const UFPGChallengeSubsystem* R = UFPGChallengeSubsystem::Get(this);
			return Period != EPeriod::AllTime && R && R->CurrentPeriodKey(Period) != Key;   // 미래 기간은 없음
		}));
		V->AddChildToVerticalBox(Nav)->SetPadding(FMargin(0.f, 0.f, 0.f, 8.f));

		// 머리줄
		{
			UHorizontalBox* H = T->ConstructWidget<UHorizontalBox>();
			auto Col = [&](const FText& Label, float W)
			{
				UHorizontalBoxSlot* S = H->AddChildToHorizontalBox(Sized(T, MakeText(T, Label, Font(17.f, "Bold"), InkSub()), W, 0.f));
				if (W <= 0.f) { S->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); }
			};
			Col(LOCTEXT("CRank", "순위"), 50.f);
			Col(LOCTEXT("CName", "조종사"), 0.f);
			Col(LOCTEXT("CTime", "생존"), 100.f);
			Col(LOCTEXT("CKills", "격추"), 60.f);
			Col(LOCTEXT("CDate", "날짜"), 170.f);
			Col(LOCTEXT("CReplay", "영상"), 130.f);
			V->AddChildToVerticalBox(H)->SetPadding(FMargin(14.f, 0.f, 14.f, 4.f));
		}
		UScrollBox* Scroll = T->ConstructWidget<UScrollBox>();
		RowsBox = T->ConstructWidget<UVerticalBox>();
		Scroll->AddChild(RowsBox);
		V->AddChildToVerticalBox(Scroll)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));

		UTextBlock* Foot = MakeText(T, LOCTEXT("HallFoot", "기간마다 Top 10 안에 든 기록은 명예의 전당에 남고, 그 판의 리플레이를 누구나 볼 수 있습니다."), Font(17.f, "Medium"), InkSub());
		Foot->SetAutoWrapText(true);
		V->AddChildToVerticalBox(Foot)->SetPadding(FMargin(0.f, 8.f, 0.f, 0.f));

		UHorizontalBoxSlot* S = Root->AddChildToHorizontalBox(V);
		S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		S->SetPadding(FMargin(32.f, 0.f, 0.f, 0.f));
	}
	RefreshBoard(true);
	RebuildRecent();
}

void UFPGChallengeMenuWidget::SetPeriodForCapture(EPeriod InPeriod) { SetPeriod(InPeriod); }

void UFPGChallengeMenuWidget::SetPeriod(EPeriod InPeriod)
{
	Period = InPeriod;
	if (UFPGChallengeSubsystem* Rec = UFPGChallengeSubsystem::Get(this))
	{
		Rec->LastViewedPeriod = Period;
		Key = Rec->CurrentPeriodKey(Period);
	}
	RefreshBoard(true);
}

void UFPGChallengeMenuWidget::ShiftKey(int32 Delta)
{
	const FString Next = FPGChallenge::ShiftPeriodKey(Period, Key, Delta);
	if (!Next.IsEmpty()) { Key = Next; RefreshBoard(true); }
}

void UFPGChallengeMenuWidget::RefreshBoard(bool bForce)
{
	UFPGChallengeSubsystem* Rec = UFPGChallengeSubsystem::Get(this);
	if (!Rec) { return; }
	const int32 Count = Rec->GetLocalRuns().Num();
	if (!bForce && ShownKey == Key && ShownPeriod == static_cast<int32>(Period) && ShownRunCount == Count) { return; }
	ShownKey = Key;
	ShownPeriod = static_cast<int32>(Period);
	ShownRunCount = Count;
	TWeakObjectPtr<UFPGChallengeMenuWidget> WeakThis(this);
	const FString AskedKey = Key;
	const EPeriod AskedPeriod = Period;
	Rec->Backend().QueryTop(Period, Key, FPGChallenge::HallSize, [WeakThis, AskedKey, AskedPeriod](const TArray<FFPGChallengeRun>& Top)
	{
		// 서버 응답이 늦게 오면 그사이 바뀐 기간은 버림
		if (!WeakThis.IsValid() || WeakThis->Key != AskedKey || WeakThis->Period != AskedPeriod) { return; }
		WeakThis->Board = Top;
		WeakThis->RebuildRows();
	});
}

void UFPGChallengeMenuWidget::RebuildRows()
{
	if (!RowsBox || !WidgetTree) { return; }
	UWidgetTree* T = WidgetTree;
	RowsBox->ClearChildren();
	if (Board.Num() == 0)
	{
		RowsBox->AddChildToVerticalBox(MakeText(T, LOCTEXT("Empty", "이 기간에는 아직 기록이 없습니다. 첫 기록의 주인이 되어 보십시오."), Font(20.f, "Medium"), InkSub()))
			->SetPadding(FMargin(14.f, 12.f));
		return;
	}
	const int32 Off = OffsetHours(this);
	for (int32 i = 0; i < Board.Num(); ++i)
	{
		const FFPGChallengeRun& R = Board[i];
		const UFPGChallengeSubsystem* Rec = UFPGChallengeSubsystem::Get(this);
		const bool bMine = Rec && Rec->IsMine(R);
		UHorizontalBox* H = T->ConstructWidget<UHorizontalBox>();
		const FLinearColor RankC = i == 0 ? Select() : (i < 3 ? Record() : Ink());
		H->AddChildToHorizontalBox(Sized(T, MakeText(T, FText::AsNumber(i + 1), Numeric(26.f), RankC), 50.f, 0.f))->SetVerticalAlignment(VAlign_Center);
		UVerticalBox* NameCol = T->ConstructWidget<UVerticalBox>();
		NameCol->AddChildToVerticalBox(MakeText(T, FText::FromString(R.PlayerName), Font(22.f, "Bold"), bMine ? Climb() : Ink()));
		NameCol->AddChildToVerticalBox(MakeText(T, FText::Format(LOCTEXT("RowSub", "{0} · 위협 {1}단계"), AircraftName(R.AircraftId), FText::AsNumber(R.MaxThreat)), Font(15.f), InkSub()));
		NameCol->SetClipping(EWidgetClipping::ClipToBounds);   // 긴 이름·기체 이름이 생존 칸을 덮지 않게 (로컬 확인 2026-12-18)
		UHorizontalBoxSlot* NameSlot = H->AddChildToHorizontalBox(NameCol);
		NameSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		NameSlot->SetPadding(FMargin(0.f, 0.f, 8.f, 0.f));
		H->AddChildToHorizontalBox(Sized(T, MakeText(T, SurviveClock(R.SurviveSec), Numeric(24.f), Ink()), 100.f, 0.f))->SetVerticalAlignment(VAlign_Center);
		H->AddChildToHorizontalBox(Sized(T, MakeText(T, FText::AsNumber(R.Kills), Numeric(24.f), Ink()), 60.f, 0.f))->SetVerticalAlignment(VAlign_Center);
		H->AddChildToHorizontalBox(Sized(T, MakeText(T, RunDate(R, Off), Font(16.f, "Medium"), InkSub()), 170.f, 0.f))->SetVerticalAlignment(VAlign_Center);
		const FFPGChallengeRun Copy = R;
		UWidget* Play = R.ReplayFile.IsEmpty()
			? static_cast<UWidget*>(MakeText(T, LOCTEXT("NoReplay", "—"), Font(18.f), InkSub()))
			: static_cast<UWidget*>(MakeTextButton(LOCTEXT("Play", "▶ 리플레이"), [this, Copy]() { AFPGFrontEndGameMode::LaunchReplay(this, Copy); }, EButtonKind::Normal, 18.f));
		H->AddChildToHorizontalBox(Sized(T, Play, 130.f, 0.f))->SetVerticalAlignment(VAlign_Center);
		RowsBox->AddChildToVerticalBox(MakePlate(T, H, FMargin(14.f, 6.f), i < 3 ? Hex(TEXT("2A2108"), 0.55f) : PlateDeep(), 10.f))->SetPadding(FMargin(0.f, 0.f, 0.f, 6.f));
	}
}

void UFPGChallengeMenuWidget::RebuildRecent()
{
	const UFPGChallengeSubsystem* Rec = UFPGChallengeSubsystem::Get(this);
	if (!RecentBox || !WidgetTree || !Rec) { return; }
	const TArray<FFPGChallengeRun>& Runs = Rec->GetLocalRuns();
	if (RecentShownCount == Runs.Num()) { return; }
	RecentShownCount = Runs.Num();
	RecentBox->ClearChildren();
	UWidgetTree* T = WidgetTree;
	if (Runs.Num() == 0)
	{
		RecentBox->AddChildToVerticalBox(MakeText(T, LOCTEXT("NoRuns", "아직 도전 기록이 없습니다."), Font(19.f, "Medium"), InkSub()));
		return;
	}
	TArray<FFPGChallengeRun> Sorted = Runs;
	Sorted.Sort([](const FFPGChallengeRun& A, const FFPGChallengeRun& B) { return A.PlayedAtUtc > B.PlayedAtUtc; });
	const int32 Off = OffsetHours(this);
	for (int32 i = 0; i < Sorted.Num() && i < 8; ++i)
	{
		const FFPGChallengeRun R = Sorted[i];
		UHorizontalBox* H = T->ConstructWidget<UHorizontalBox>();
		H->AddChildToHorizontalBox(Sized(T, MakeText(T, SurviveClock(R.SurviveSec), Numeric(22.f), Ink()), 110.f, 0.f))->SetVerticalAlignment(VAlign_Center);
		UHorizontalBoxSlot* LineSlot = H->AddChildToHorizontalBox(MakeText(T, FText::Format(LOCTEXT("RecentRow", "격추 {0} · {1}"), FText::AsNumber(R.Kills), RunDate(R, Off)), Font(17.f, "Medium"), InkSub()));
		LineSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		LineSlot->SetVerticalAlignment(VAlign_Center);   // 시간 숫자와 같은 줄 높이 (로컬 확인 2026-12-18)
		if (!R.ReplayFile.IsEmpty())
		{
			H->AddChildToHorizontalBox(MakeTextButton(LOCTEXT("PlayMine", "▶"), [this, R]() { AFPGFrontEndGameMode::LaunchReplay(this, R); }, EButtonKind::Normal, 18.f));
		}
		RecentBox->AddChildToVerticalBox(H)->SetPadding(FMargin(0.f, 2.f));
	}
}

void UFPGChallengeMenuWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	RefreshBoard(false);
	RebuildRecent();
}

// ─────────────────────────────────────────────────────────────
// 경기 중 화면
// ─────────────────────────────────────────────────────────────

void UFPGChallengeHudWidget::BuildTree()
{
	UWidgetTree* T = WidgetTree;
	UCanvasPanel* Root = T->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("ChallengeHudRoot"));
	T->RootWidget = Root;
	auto D = [this]() { return AFPGChallengeDirector::Get(GetWorld()); };

	// 위 가운데 판 — 생존 시간 크게, 아래 격추 · 위협 · 적 · 최고 기록까지
	// 방위 테이프(HeadingTapeBaseY 196, 숫자는 그 위 약 40)를 가리지 않게 머리글을 시간 옆에 붙여 세 줄로 (로컬 확인 2026-12-18)
	{
		UVerticalBox* V = T->ConstructWidget<UVerticalBox>();
		UHorizontalBox* Row = T->ConstructWidget<UHorizontalBox>();
		UTextBlock* Head = MakeText(T, LOCTEXT("HudHead", "CHALLENGE · 생존"), Font(15.f, "Bold"), InkSub());
		UHorizontalBoxSlot* HS = Row->AddChildToHorizontalBox(Head);
		HS->SetVerticalAlignment(VAlign_Center);
		HS->SetPadding(FMargin(0.f, 0.f, 14.f, 0.f));
		UTextBlock* Time = MakeDynText([D]() { const AFPGChallengeDirector* X = D(); return SurviveClock(X ? X->GetElapsed() : 0.f); }, Numeric(40.f), Ink());
		Row->AddChildToHorizontalBox(Time)->SetVerticalAlignment(VAlign_Center);
		V->AddChildToVerticalBox(Row)->SetHorizontalAlignment(HAlign_Center);
		UTextBlock* Sub = MakeDynText([D]()
		{
			const AFPGChallengeDirector* X = D();
			if (!X) { return FText::GetEmpty(); }
			return FText::Format(LOCTEXT("HudSub", "격추 {0}   ·   위협 {1}단계   ·   적 {2}"), FText::AsNumber(X->GetKills()), FText::AsNumber(X->GetThreat().Level), FText::AsNumber(X->GetEnemiesAlive()));
		}, Font(18.f, "Bold"), Ink());
		Sub->SetJustification(ETextJustify::Center);
		V->AddChildToVerticalBox(Sub)->SetHorizontalAlignment(HAlign_Center);
		UTextBlock* Best = MakeDynText([D]()
		{
			const AFPGChallengeDirector* X = D();
			if (!X) { return FText::GetEmpty(); }
			const float Now = X->GetElapsed();
			const float Best = X->GetBestAtStart();
			if (Best <= 0.f) { return LOCTEXT("HudFirst", "첫 기록 도전"); }
			if (Now > Best) { return LOCTEXT("HudNewBest", "개인 최고 갱신 중!"); }
			return FText::Format(LOCTEXT("HudToBest", "개인 최고 {0} 까지 {1}"), SurviveClock(Best), Clock(Best - Now));
		}, Font(16.f, "Medium"), Record());
		Best->SetJustification(ETextJustify::Center);
		V->AddChildToVerticalBox(Best)->SetHorizontalAlignment(HAlign_Center);
		Panel = MakeGlass(T, Sized(T, V, 440.f, 0.f), FMargin(20.f, 4.f, 20.f, 6.f), Record(), 14.f);
		Pin(Root, Panel, FVector2D(0.5f, 0.f), FVector2D(0.f, 18.f));
	}
	// 위협 상승 알림
	{
		UTextBlock* Txt = MakeDynText([D]()
		{
			const AFPGChallengeDirector* X = D();
			return X ? FText::Format(LOCTEXT("ThreatUp", "위협 {0}단계 — 적이 늘어나고 단단해집니다"), FText::AsNumber(X->GetThreat().Level)) : FText::GetEmpty();
		}, Font(24.f, "Bold"), Ink());
		ThreatToast = MakePlate(T, Txt, FMargin(24.f, 10.f), PlateDeep(), 12.f, HpCritical(), 1.5f);
		Pin(Root, ThreatToast, FVector2D(0.5f, 0.f), FVector2D(0.f, 190.f));
	}
	// 보급 알림
	{
		UTextBlock* Txt = MakeDynText([D]()
		{
			const AFPGChallengeDirector* X = D();
			float At = 0.f;
			const FName Id = X ? X->GetLastSupply(At) : NAME_None;
			return FText::Format(LOCTEXT("Supply", "보급 — {0}"), FPGItemVisuals::GetDisplayName(Id));
		}, Font(22.f, "Bold"), Climb());
		SupplyToast = MakePlate(T, Txt, FMargin(22.f, 8.f), PlateDeep(), 12.f, Climb(), 1.5f);
		Pin(Root, SupplyToast, FVector2D(0.5f, 0.f), FVector2D(0.f, 250.f));
	}
}

void UFPGChallengeHudWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	const AFPGChallengeDirector* D = AFPGChallengeDirector::Get(GetWorld());
	using EStage = AFPGChallengeDirector::EStage;
	if (!D || D->GetStage() == EStage::Finished) { SetVisibility(ESlateVisibility::Collapsed); return; }
	SetVisibility(ESlateVisibility::HitTestInvisible);
	const float Now = GetWorld()->GetTimeSeconds();
	if (ThreatToast) { ThreatToast->SetVisibility(Now - D->GetThreatUpAt() < 2.5f ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed); }
	float SupplyAt = -100.f;
	D->GetLastSupply(SupplyAt);
	if (SupplyToast) { SupplyToast->SetVisibility(Now - SupplyAt < 2.5f ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed); }
	FeedMinimap();
}

void UFPGChallengeHudWidget::FeedMinimap()
{
	const AFPGChallengeDirector* D = AFPGChallengeDirector::Get(GetWorld());
	APlayerController* PC = GetOwningPlayer();
	AFPGHUD* Hud = PC ? Cast<AFPGHUD>(PC->GetHUD()) : nullptr;
	UFPGHudWidget* HudW = Hud ? Hud->GetHudWidget() : nullptr;
	const AFPGAircraftPawn* Me = D ? D->GetPlayer() : nullptr;
	const UFPGDataRegistry* R = FPGItems::Registry(this);
	if (!HudW || !Me || !R) { return; }
	TArray<AFPGChallengeDirector::FMark> Live;
	D->GetMarks(Live);
	TArray<FFPGMinimapMark> Marks;
	for (const AFPGChallengeDirector::FMark& A : Live)
	{
		FFPGMinimapMark& K = Marks.AddDefaulted_GetRef();
		K.Kind = FFPGMinimapMark::EKind::Enemy;
		K.World = A.Location;
		K.YawDeg = A.Yaw;
		K.Color = A.bAce ? Select() : R->GetTeamColor(0);
		K.Actor = A.Pawn;
		K.bClampToEdge = true;   // 멀어도 방향은 보여 줌 (피할 때 필요)
	}
	HudW->SetMinimapMarks(MoveTemp(Marks), Me->GetActorLocation(), 4000.f, R->GetTeamColor(1));
}

// ─────────────────────────────────────────────────────────────
// 결과
// ─────────────────────────────────────────────────────────────

void UFPGChallengeResultsWidget::BuildTree()
{
	UWidgetTree* T = WidgetTree;
	UCanvasPanel* Root = T->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("ChallengeResultsRoot"));
	T->RootWidget = Root;
	FillSlot(Root, MakeScrim(T, Hex(TEXT("030914"), 0.66f)));

	const AFPGChallengeDirector* D = AFPGChallengeDirector::Get(GetWorld());
	UVerticalBox* V = T->ConstructWidget<UVerticalBox>();
	if (!D)
	{
		V->AddChildToVerticalBox(MakeText(T, LOCTEXT("NoDir", "기록 정보가 없습니다."), Font(30.f, "Bold"), Ink()));
		V->AddChildToVerticalBox(MakeTextButton(LOCTEXT("Home0", "홈으로"), [this]() { ToBoard(); }, EButtonKind::Primary, 28.f));
		Pin(Root, MakeGlass(T, V, FMargin(44.f, 32.f), Select(), 20.f), FVector2D(0.5f, 0.5f));
		return;
	}
	const AFPGChallengeDirector::FOutcome& O = D->GetOutcome();
	const FFPGChallengeSubmitResult& S = O.Submit;

	// 머리
	{
		UHorizontalBox* H = T->ConstructWidget<UHorizontalBox>();
		H->AddChildToHorizontalBox(MakeText(T, S.bPersonalBest ? LOCTEXT("NewBest", "개인 최고 기록!") : LOCTEXT("Over", "챌린지 종료"),
			Font(56.f, "Bold"), S.bPersonalBest ? Record() : Ink()))->SetVerticalAlignment(VAlign_Bottom);
		UVerticalBox* Side = T->ConstructWidget<UVerticalBox>();
		Side->AddChildToVerticalBox(MakeText(T, O.Reason, Font(24.f, "Bold"), HpCritical()));
		Side->AddChildToVerticalBox(MakeText(T, FText::Format(LOCTEXT("ResSub", "{0} · {1} · 위협 {2}단계까지"), MapName(O.Run.MapId), AircraftName(O.Run.AircraftId), FText::AsNumber(O.Run.MaxThreat)),
			Font(19.f, "Medium"), InkSub()));
		H->AddChildToHorizontalBox(Side)->SetPadding(FMargin(28.f, 0.f, 0.f, 8.f));
		V->AddChildToVerticalBox(H)->SetPadding(FMargin(0.f, 0.f, 0.f, 16.f));
	}
	// 기록
	{
		UHorizontalBox* H = T->ConstructWidget<UHorizontalBox>();
		auto Stat = [&](const FText& Label, const FText& Value, const FLinearColor& C, float W)
		{
			UVerticalBox* SV = T->ConstructWidget<UVerticalBox>();
			SV->AddChildToVerticalBox(MakeText(T, Label, Font(18.f, "Medium"), InkSub()));
			SV->AddChildToVerticalBox(MakeText(T, Value, Numeric(40.f), C));
			H->AddChildToHorizontalBox(MakePlate(T, Sized(T, SV, W, 0.f), FMargin(18.f, 10.f), PlateDeep(), 10.f))->SetPadding(FMargin(0.f, 0.f, 12.f, 0.f));
		};
		Stat(LOCTEXT("StTime", "생존 시간"), SurviveClock(O.Run.SurviveSec), Ink(), 240.f);
		Stat(LOCTEXT("StKills", "격추"), FText::AsNumber(O.Run.Kills), Ink(), 140.f);
		Stat(S.bPersonalBest ? LOCTEXT("StPrevBest", "이전 최고") : LOCTEXT("StBest", "개인 최고"),
			S.PrevBestSec > 0.f ? SurviveClock(S.PrevBestSec) : LOCTEXT("StNone", "—"), S.bPersonalBest ? InkSub() : Record(), 240.f);
		V->AddChildToVerticalBox(H);
	}
	// 순위 — 주간 · 월간 · 연간 · 전체
	{
		V->AddChildToVerticalBox(MakeText(T, S.bOk ? FText::Format(LOCTEXT("RankHead", "순위 — {0}"), S.Source) : LOCTEXT("RankFail", "순위 — 기록을 제출하지 못했습니다"),
			Font(20.f, "Bold"), Select()))->SetPadding(FMargin(0.f, 18.f, 0.f, 6.f));
		UHorizontalBox* H = T->ConstructWidget<UHorizontalBox>();
		for (int32 p = 0; p < FPGChallenge::NumPeriods && S.bOk; ++p)
		{
			const EPeriod P = static_cast<EPeriod>(p);
			UVerticalBox* C = T->ConstructWidget<UVerticalBox>();
			C->AddChildToVerticalBox(MakeText(T, FText::Format(LOCTEXT("RankLabel", "{0} · {1}"), FPGChallenge::PeriodName(P), FPGChallenge::PeriodLabel(P, S.PeriodKey[p])), Font(16.f, "Medium"), InkSub()));
			C->AddChildToVerticalBox(MakeText(T, FText::Format(LOCTEXT("RankVal", "{0}위"), FText::AsNumber(S.Rank[p])), Numeric(34.f), S.bHall[p] ? Select() : Ink()));
			C->AddChildToVerticalBox(MakeText(T, S.bHall[p] ? LOCTEXT("Hall", "명예의 전당 Top 10") : FText::Format(LOCTEXT("OfTotal", "{0}개 기록 중"), FText::AsNumber(S.Total[p])),
				Font(16.f, "Bold"), S.bHall[p] ? Select() : InkSub()));
			UHorizontalBoxSlot* Sl = H->AddChildToHorizontalBox(MakePlate(T, C, FMargin(16.f, 8.f), S.bHall[p] ? Hex(TEXT("2A2108"), 0.7f) : PlateDeep(), 10.f,
				S.bHall[p] ? Select() : PlateEdge(), S.bHall[p] ? 1.5f : 1.f));
			Sl->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			Sl->SetPadding(FMargin(0.f, 0.f, 10.f, 0.f));
		}
		V->AddChildToVerticalBox(H);
		if (S.AnyHall())
		{
			V->AddChildToVerticalBox(MakeText(T, LOCTEXT("HallNote", "명예의 전당에 올랐습니다 — 이 판의 리플레이가 순위표에 공개됩니다."), Font(20.f, "Bold"), Select()))
				->SetPadding(FMargin(0.f, 14.f, 0.f, 0.f));
		}
	}
	// 보상
	{
		const FText Line = O.bHasRewards ? FText::Format(LOCTEXT("Reward", "+{0} XP   ·   +{1} Sky Coin"), FText::AsNumber(O.Rewards.TotalXp), FText::AsNumber(O.Rewards.SkyCoin))
			: LOCTEXT("NoReward", "자동 테스트 — 보상·기록을 저장하지 않습니다.");
		V->AddChildToVerticalBox(MakeText(T, Line, O.bHasRewards ? Numeric(26.f) : Font(20.f), O.bHasRewards ? Boost() : InkSub()))->SetPadding(FMargin(0.f, 14.f, 0.f, 0.f));
	}
	// 버튼
	{
		UHorizontalBox* H = T->ConstructWidget<UHorizontalBox>();
		H->AddChildToHorizontalBox(MakeTextButton(LOCTEXT("ToBoard", "순위표"), [this]() { ToBoard(); }, EButtonKind::Normal, 26.f));
		if (O.bReplaySaved)
		{
			const FFPGChallengeRun Run = O.Run;
			H->AddChildToHorizontalBox(MakeTextButton(LOCTEXT("Watch", "리플레이 보기"), [this, Run]()
			{
				if (!bLeaving) { bLeaving = true; AFPGFrontEndGameMode::LaunchReplay(this, Run); }
			}, EButtonKind::Normal, 26.f))->SetPadding(FMargin(12.f, 0.f, 0.f, 0.f));
		}
		H->AddChildToHorizontalBox(T->ConstructWidget<USpacer>())->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		H->AddChildToHorizontalBox(MakeTextButton(LOCTEXT("Retry", "다시 도전"), [this]()
		{
			if (!bLeaving) { bLeaving = true; AFPGFrontEndGameMode::LaunchChallenge(this); }
		}, EButtonKind::Primary, 28.f));
		V->AddChildToVerticalBox(H)->SetPadding(FMargin(0.f, 24.f, 0.f, 0.f));
	}
	Pin(Root, Sized(T, MakeGlass(T, V, FMargin(44.f, 32.f), S.AnyHall() ? Select() : Record(), 20.f), 1160.f, 0.f), FVector2D(0.5f, 0.5f));
}

void UFPGChallengeResultsWidget::ToBoard()
{
	if (bLeaving) { return; }
	bLeaving = true;
	AFPGFrontEndGameMode::OpenChallengeHome(this);
}

FReply UFPGChallengeResultsWidget::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	const FKey Key = InKeyEvent.GetKey();
	if (Key == EKeys::Escape || Key == EKeys::Gamepad_FaceButton_Right) { ToBoard(); return FReply::Handled(); }
	return Super::NativeOnKeyDown(InGeometry, InKeyEvent);
}

// ─────────────────────────────────────────────────────────────
// 리플레이 재생 화면
// ─────────────────────────────────────────────────────────────

void UFPGReplayHudWidget::BuildTree()
{
	UWidgetTree* T = WidgetTree;
	UCanvasPanel* Root = T->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("ReplayHudRoot"));
	T->RootWidget = Root;
	auto D = [this]() { return AFPGReplayDirector::Get(GetWorld()); };

	// 위 — 누구의 기록인지
	{
		UVerticalBox* V = T->ConstructWidget<UVerticalBox>();
		UTextBlock* Head = MakeDynText([D]()
		{
			const AFPGReplayDirector* X = D();
			if (!X) { return FText::GetEmpty(); }
			const FFPGChallengeRun& R = X->GetReplay().Run;
			return FText::Format(LOCTEXT("RplHead", "▶ 리플레이 · {0} · {1}"), FText::FromString(R.PlayerName), AircraftName(R.AircraftId));
		}, Font(26.f, "Bold"), Ink());
		Head->SetJustification(ETextJustify::Center);
		V->AddChildToVerticalBox(Head)->SetHorizontalAlignment(HAlign_Center);
		UTextBlock* Sub = MakeDynText([D]()
		{
			const AFPGReplayDirector* X = D();
			if (!X) { return FText::GetEmpty(); }
			const FFPGChallengeRun& R = X->GetReplay().Run;
			return FText::Format(LOCTEXT("RplSub", "기록 {0} · 격추 {1}   |   지금 격추 {2} · 적 {3}"), SurviveClock(R.SurviveSec), FText::AsNumber(R.Kills),
				FText::AsNumber(X->GetKillsSoFar()), FText::AsNumber(X->GetEnemiesAt()));
		}, Font(19.f, "Medium"), InkSub());
		Sub->SetJustification(ETextJustify::Center);
		V->AddChildToVerticalBox(Sub)->SetHorizontalAlignment(HAlign_Center);
		Pin(Root, MakeGlass(T, V, FMargin(24.f, 8.f), Select(), 14.f), FVector2D(0.5f, 0.f), FVector2D(0.f, 18.f));
	}
	// 아래 — 시간 막대 · 배속 · 조작
	{
		UVerticalBox* V = T->ConstructWidget<UVerticalBox>();
		UHorizontalBox* H = T->ConstructWidget<UHorizontalBox>();
		H->AddChildToHorizontalBox(MakeDynText([D]()
		{
			const AFPGReplayDirector* X = D();
			return X ? FText::Format(LOCTEXT("RplTime", "{0} / {1}"), SurviveClock(X->GetTime()), SurviveClock(X->GetDuration())) : FText::GetEmpty();
		}, Numeric(24.f), Ink()))->SetVerticalAlignment(VAlign_Center);
		H->AddChildToHorizontalBox(T->ConstructWidget<USpacer>())->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		H->AddChildToHorizontalBox(MakeDynText([D]()
		{
			const AFPGReplayDirector* X = D();
			if (!X) { return FText::GetEmpty(); }
			const FText Spd = FText::FromString(FString::Printf(TEXT("×%g"), X->GetSpeed()));
			return X->IsPaused() ? FText::Format(LOCTEXT("RplPaused", "일시정지 · {0}"), Spd) : Spd;
		}, Font(22.f, "Bold"), Select()))->SetVerticalAlignment(VAlign_Center);
		V->AddChildToVerticalBox(H);
		V->AddChildToVerticalBox(Sized(T, MakeDynBar([D]()
		{
			const AFPGReplayDirector* X = D();
			return X && X->GetDuration() > 0.f ? X->GetTime() / X->GetDuration() : 0.f;
		}, Select(), 8.f), 0.f, 8.f))->SetPadding(FMargin(0.f, 6.f));
		V->AddChildToVerticalBox(MakeText(T, LOCTEXT("RplKeys", "Space 일시정지 · ←/→ 10초 · ↑/↓ 배속 · R 처음부터 · Esc 메뉴(홈으로)"), Font(17.f, "Medium"), InkSub()));
		Pin(Root, Sized(T, MakeGlass(T, V, FMargin(24.f, 10.f), FLinearColor::Transparent, 14.f), 900.f, 0.f), FVector2D(0.5f, 1.f), FVector2D(0.f, -28.f));
	}
	// 끝
	{
		UTextBlock* Txt = MakeText(T, LOCTEXT("RplEnd", "리플레이 끝 — R 다시 보기 · Esc 메뉴"), Font(28.f, "Bold"), Ink());
		EndPanel = MakePlate(T, Txt, FMargin(28.f, 14.f), PlateDeep(), 12.f, Select(), 1.5f);
		Pin(Root, EndPanel, FVector2D(0.5f, 0.45f));
	}
}

bool UFPGReplayHudWidget::KeyEdge(const FKey& Key, bool& bWasDown) const
{
	const APlayerController* PC = GetOwningPlayer();
	const bool bDown = PC && PC->IsInputKeyDown(Key);
	const bool bEdge = bDown && !bWasDown;
	bWasDown = bDown;
	return bEdge;
}

void UFPGReplayHudWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	AFPGReplayDirector* D = AFPGReplayDirector::Get(GetWorld());
	if (!D) { SetVisibility(ESlateVisibility::Collapsed); return; }
	SetVisibility(ESlateVisibility::HitTestInvisible);
	if (EndPanel) { EndPanel->SetVisibility(D->IsEnded() ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed); }

	if (KeyEdge(EKeys::SpaceBar, bPrevSpace)) { D->TogglePause(); }
	if (KeyEdge(EKeys::Left, bPrevLeft)) { D->Seek(-10.f); }
	if (KeyEdge(EKeys::Right, bPrevRight)) { D->Seek(+10.f); }
	if (KeyEdge(EKeys::Up, bPrevUp)) { D->StepSpeed(+1); }
	if (KeyEdge(EKeys::Down, bPrevDown)) { D->StepSpeed(-1); }
	if (KeyEdge(EKeys::R, bPrevR)) { D->Restart(); }
}

#undef LOCTEXT_NAMESPACE
