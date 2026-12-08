#include "UI/FPGScenarioScreens.h"

#include "UI/FPGHUD.h"
#include "UI/FPGHudWidget.h"
#include "UI/FPGMenuWidget.h"
#include "Core/Services/FPGDataRegistry.h"
#include "Core/Services/FPGProfileSave.h"
#include "Core/Services/FPGProfileSubsystem.h"
#include "Core/Types/FPGDataRowTypes.h"
#include "Flight/FPGAircraftPawn.h"
#include "Gameplay/FPGItemRules.h"
#include "Gameplay/FPGScenario.h"
#include "Gameplay/FPGScenarioDirector.h"
#include "Modes/FPGFrontEndGameMode.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ProgressBar.h"
#include "Components/ScrollBox.h"
#include "Components/ScrollBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/Spacer.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"

#define LOCTEXT_NAMESPACE "FPGScenarioScreens"

using namespace FPGHud;
using namespace FPGUi;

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

	const UFPGDataRegistry* Reg(const UObject* Ctx) { return FPGItems::Registry(Ctx); }

	FLinearColor CastColor(const FFPGScenarioCastRow* Cast)
	{
		return (Cast && Cast->Color.Len() == 6) ? Hex(*Cast->Color) : InkSub();
	}

	/** 프로필에서 고른 소속 부대와 라이벌 (D-44). 아직 안 골랐으면 첫 행(HAWKS). */
	FPGScenario::FFactions MyFactions(const UObject* Ctx)
	{
		const UFPGDataRegistry* R = FPGItems::Registry(Ctx);
		const UFPGProfileSubsystem* Prof = UFPGProfileSubsystem::Get(Ctx);
		return R ? FPGScenario::ResolveFactions(*R, Prof ? Prof->GetScenarioFaction() : NAME_None) : FPGScenario::FFactions();
	}

	/** 시나리오 문구의 {ALLY}·{RIVAL} 토큰을 고른 부대로 바꿈. */
	FString Fx(const UObject* Ctx, const FString& Text) { return FPGScenario::ApplyFactions(Text, MyFactions(Ctx)); }

	/** "Season 1, Episode 2" — 사용자 요청으로 막·미션 대신 영어 표기 (D-47) */
	FText MissionCode(const FFPGScenarioRow& R)
	{
		return FText::Format(LOCTEXT("MissionCode", "Season {0}, Episode {1}"), FText::AsNumber(R.Act), FText::AsNumber(R.Order));
	}

	/** 목표 한 줄 설명 (브리핑·결과 화면). */
	FText ObjectiveLine(const FFPGScenarioRow& R)
	{
		switch (FPGScenario::ParseObjective(R.Objective))
		{
		case EFPGScenarioObjective::Destroy: return FText::Format(LOCTEXT("ObjLineDestroy", "적기 전부 격추 · 제한 {0}"), Clock(R.TimeLimitSec));
		case EFPGScenarioObjective::Survive: return FText::Format(LOCTEXT("ObjLineSurvive", "{0} 동안 살아남기"), Clock(R.SurviveSec));
		case EFPGScenarioObjective::Boss:    return FText::Format(LOCTEXT("ObjLineBoss", "에이스 격추 · 제한 {0}"), Clock(R.TimeLimitSec));
		case EFPGScenarioObjective::Reach:   return FText::Format(LOCTEXT("ObjLineReach", "링 {0}개를 순서대로 통과해 적 거점 골인 · 제한 {1}"), FText::AsNumber(R.RingCount), Clock(R.TimeLimitSec));
		case EFPGScenarioObjective::Defend:  return FText::Format(LOCTEXT("ObjLineDefend", "{0} 동안 우리 거점 지키기 (적이 닿으면 거점 체력이 깎임)"), Clock(R.SurviveSec));
		default: return FText::GetEmpty();
		}
	}

	/** "진급 — 소위 · 훈장 — 조종사 날개 기장" (둘 다 없으면 빈 글자). */
	FText AwardLine(const FFPGScenarioRow& R)
	{
		TArray<FText> Parts;
		if (!R.Rank.IsEmpty())  { Parts.Add(FText::Format(LOCTEXT("AwardRank", "진급 — {0}"), FText::FromString(R.Rank))); }
		if (!R.Medal.IsEmpty()) { Parts.Add(FText::Format(LOCTEXT("AwardMedal", "훈장 — {0}"), FText::FromString(R.Medal))); }
		return FText::Join(LOCTEXT("AwardSep", "   ·   "), Parts);
	}

	/** 주인공 잭의 지금 계급 — 깬 미션 가운데 마지막으로 계급을 준 미션 (없으면 훈련병). */
	FText CurrentRank(const UObject* Ctx, const TArray<FName>& Missions)
	{
		const UFPGProfileSubsystem* Prof = UFPGProfileSubsystem::Get(Ctx);
		const UFPGDataRegistry* R = Reg(Ctx);
		FString Rank = TEXT("훈련병");
		for (const FName& Id : Missions)
		{
			const FFPGScenarioRow* Row = R ? R->FindScenario(Id) : nullptr;
			if (Row && !Row->Rank.IsEmpty() && Prof && Prof->IsScenarioCleared(Id)) { Rank = Row->Rank; }
		}
		return FText::FromString(Rank);
	}
}

// ─────────────────────────────────────────────────────────────
// 홈 화면 — 시나리오 페이지
// ─────────────────────────────────────────────────────────────

FName UFPGScenarioMenuWidget::DefaultMission() const
{
	const UFPGProfileSubsystem* Prof = UFPGProfileSubsystem::Get(this);
	if (Prof && Prof->GetProfile() && Missions.Contains(Prof->GetProfile()->LastScenarioMission) && Prof->IsScenarioUnlocked(Prof->GetProfile()->LastScenarioMission))
	{
		return Prof->GetProfile()->LastScenarioMission;
	}
	for (const FName& Id : Missions)
	{
		if (Prof && Prof->IsScenarioUnlocked(Id) && !Prof->IsScenarioCleared(Id)) { return Id; }
	}
	return Missions.Num() ? Missions[0] : NAME_None;
}

void UFPGScenarioMenuWidget::SelectMission(FName MissionId)
{
	if (Missions.Contains(MissionId)) { Selected = MissionId; RebuildBriefing(); }
}

void UFPGScenarioMenuWidget::BuildTree()
{
	UWidgetTree* T = WidgetTree;
	const UFPGDataRegistry* R = Reg(this);
	Missions = R ? R->GetScenarioIds() : TArray<FName>();
	Selected = DefaultMission();

	UOverlay* Root = T->ConstructWidget<UOverlay>(UOverlay::StaticClass(), TEXT("ScenarioRoot"));
	T->RootWidget = Root;
	UVerticalBox* Page = T->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("ScenarioPage"));
	MainPage = Page;
	if (UOverlaySlot* OS = Root->AddChildToOverlay(Page)) { OS->SetHorizontalAlignment(HAlign_Fill); OS->SetVerticalAlignment(VAlign_Fill); }
	FactionPage = BuildFactionPicker();
	if (UOverlaySlot* OS = Root->AddChildToOverlay(FactionPage)) { OS->SetHorizontalAlignment(HAlign_Fill); OS->SetVerticalAlignment(VAlign_Fill); }

	// 제목 줄 — 시나리오 · 소속 부대 · [부대 변경]
	UHorizontalBox* Head = T->ConstructWidget<UHorizontalBox>();
	Head->AddChildToHorizontalBox(MakeText(T, LOCTEXT("Title", "시나리오"), Font(44.f, "Bold"), Ink()))->SetVerticalAlignment(VAlign_Center);
	Head->AddChildToHorizontalBox(MakeDynText([this]()
	{
		const FPGScenario::FFactions F = MyFactions(this);
		return (F.Ally && F.Rival) ? FText::Format(LOCTEXT("FactionNow", "소속 {0}  ·  라이벌 {1}"), FText::FromString(F.Ally->Unit), FText::FromString(F.Rival->Unit)) : FText::GetEmpty();
	}, Font(22.f, "Bold"), Select()))->SetPadding(FMargin(28.f, 10.f, 0.f, 0.f));
	Head->AddChildToHorizontalBox(T->ConstructWidget<USpacer>())->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	Head->AddChildToHorizontalBox(MakeTextButton(LOCTEXT("ChangeFaction", "부대 변경"), [this]() { bPickingFaction = true; }, EButtonKind::Normal, 20.f))
		->SetVerticalAlignment(VAlign_Center);
	Page->AddChildToVerticalBox(Head);
	Page->AddChildToVerticalBox(MakeDynText([this]()
	{
		const UFPGProfileSubsystem* Prof = UFPGProfileSubsystem::Get(this);
		const int32 Cleared = Prof ? Prof->GetClearedScenarios().Num() : 0;
		return FText::Format(LOCTEXT("Sub", "주인공 잭 · {2}   |   Season 1~3 · {0} Episodes · 클리어 {1} / {0} — 앞 에피소드를 깨면 다음 에피소드가 열립니다"),
			FText::AsNumber(Missions.Num()), FText::AsNumber(Cleared), CurrentRank(this, Missions));
	}, Font(20.f), InkSub()))->SetPadding(FMargin(0.f, 0.f, 0.f, 18.f));

	UHorizontalBox* Split = T->ConstructWidget<UHorizontalBox>();
	Page->AddChildToVerticalBox(Split)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));

	// ── 왼쪽: 막·미션 목록 ──
	{
		UScrollBox* Scroll = T->ConstructWidget<UScrollBox>();
		int32 LastAct = -1;
		for (const FName& Id : Missions)
		{
			const FFPGScenarioRow* Row = R ? R->FindScenario(Id) : nullptr;
			if (!Row) { continue; }
			if (Row->Act != LastAct)
			{
				LastAct = Row->Act;
				UTextBlock* ActHead = MakeText(T, FText::Format(LOCTEXT("ActHead", "Season {0} · {1}"), FText::AsNumber(Row->Act), FText::FromString(Row->ActTitle)), Font(22.f, "Bold"), Select());
				Scroll->AddChild(ActHead);
				if (UScrollBoxSlot* S = Cast<UScrollBoxSlot>(ActHead->Slot)) { S->SetPadding(FMargin(4.f, Scroll->GetChildrenCount() > 1 ? 14.f : 0.f, 0.f, 6.f)); }
			}
			UHorizontalBox* H = T->ConstructWidget<UHorizontalBox>();
			H->AddChildToHorizontalBox(MakeText(T, FText::FromString(FString::Printf(TEXT("%02d"), Row->Order)), Numeric(20.f), InkSub()))
				->SetPadding(FMargin(0.f, 2.f, 14.f, 0.f));
			H->AddChildToHorizontalBox(MakeDynText([this, Id, Title = Row->Title]()
			{
				const UFPGProfileSubsystem* Prof = UFPGProfileSubsystem::Get(this);
				const bool bOpen = Prof && Prof->IsScenarioUnlocked(Id);
				return bOpen ? FText::FromString(Title) : LOCTEXT("Locked", "잠김");
			}, Font(22.f, "Bold"), Ink()))->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			H->AddChildToHorizontalBox(MakeDynText([this, Id]()
			{
				const UFPGProfileSubsystem* Prof = UFPGProfileSubsystem::Get(this);
				if (Prof && Prof->IsScenarioCleared(Id)) { return LOCTEXT("ClearMark", "클리어"); }
				return (Prof && Prof->IsScenarioUnlocked(Id)) ? LOCTEXT("NewMark", "NEW") : FText::GetEmpty();
			}, Font(16.f, "Bold"), Climb()))->SetVerticalAlignment(VAlign_Center);
			UWidget* B = MakeButton(H, [this, Id]() { SelectMission(Id); }, [this, Id]() { return Selected == Id; }, nullptr, EButtonKind::Normal, FMargin(16.f, 9.f));
			Scroll->AddChild(B);
			if (UScrollBoxSlot* S = Cast<UScrollBoxSlot>(B->Slot)) { S->SetPadding(FMargin(0.f, 0.f, 8.f, 6.f)); }
		}
		Split->AddChildToHorizontalBox(Sized(T, Scroll, 430.f, 0.f));
	}

	// ── 오른쪽: 브리핑 ──
	{
		UVerticalBox* V = T->ConstructWidget<UVerticalBox>();
		auto Row = [this]() -> const FFPGScenarioRow* { const UFPGDataRegistry* RR = Reg(this); return RR ? RR->FindScenario(Selected) : nullptr; };
		V->AddChildToVerticalBox(MakeDynText([Row]()
		{
			const FFPGScenarioRow* M = Row();
			return M ? FText::Format(LOCTEXT("DetailCode", "{0}  ·  {1}  ·  {2}"), MissionCode(*M), MapName(M->MapId), FPGScenario::ObjectiveName(FPGScenario::ParseObjective(M->Objective))) : FText::GetEmpty();
		}, Font(20.f, "Bold"), Select()));
		V->AddChildToVerticalBox(MakeDynText([this, Row]()
		{
			const FFPGScenarioRow* M = Row();
			const UFPGProfileSubsystem* Prof = UFPGProfileSubsystem::Get(this);
			if (!M) { return FText::GetEmpty(); }
			return (Prof && Prof->IsScenarioUnlocked(Selected)) ? FText::FromString(M->Title) : LOCTEXT("LockedTitle", "잠긴 미션");
		}, Font(40.f, "Bold"), Ink()));
		UTextBlock* Sum = MakeDynText([this, Row]()
		{
			const FFPGScenarioRow* M = Row();
			const UFPGProfileSubsystem* Prof = UFPGProfileSubsystem::Get(this);
			if (!M) { return FText::GetEmpty(); }
			if (!Prof || !Prof->IsScenarioUnlocked(Selected)) { return LOCTEXT("LockedHint", "바로 앞 미션을 깨면 열립니다."); }
			return FText::FromString(Fx(this, M->Summary));
		}, Font(21.f, "Medium"), InkSub());
		Sum->SetAutoWrapText(true);
		V->AddChildToVerticalBox(Sum)->SetPadding(FMargin(0.f, 2.f, 0.f, 10.f));

		// 목표 · 목숨 · 윙맨
		UTextBlock* Facts = MakeDynText([this, Row]()
		{
			const FFPGScenarioRow* M = Row();
			const UFPGDataRegistry* RR = Reg(this);
			if (!M || !RR) { return FText::GetEmpty(); }
			TArray<FText> Wing;
			for (const FName& C : FPGScenario::ParseIdList(M->Wingmen))
			{
				if (const FFPGScenarioCastRow* Cast = RR->FindScenarioCast(C)) { Wing.Add(FText::FromString(Cast->Callsign)); }
			}
			const FText FactText = FText::Format(LOCTEXT("Facts", "목표 — {0}\n목숨 {1} · 윙맨 {2}"), ObjectiveLine(*M), FText::AsNumber(M->Lives),
				Wing.Num() ? FText::Join(LOCTEXT("WingSep", " · "), Wing) : LOCTEXT("NoWing", "없음 (단독)"));
			const FText Award = AwardLine(*M);
			return Award.IsEmpty() ? FactText : FText::Format(LOCTEXT("FactsAward", "{0}\n{1}"), FactText, Award);
		}, Font(19.f, "Medium"), Ink());
		Facts->SetAutoWrapText(true);
		V->AddChildToVerticalBox(MakePlate(T, Facts, FMargin(16.f, 10.f), PlateDeep(), 10.f))->SetPadding(FMargin(0.f, 0.f, 0.f, 10.f));

		// 브리핑 대사 (미션이 바뀌면 다시 채움)
		V->AddChildToVerticalBox(MakeText(T, LOCTEXT("BriefHead", "브리핑"), Font(20.f, "Bold"), Select()))->SetPadding(FMargin(0.f, 0.f, 0.f, 4.f));
		UScrollBox* BriefScroll = T->ConstructWidget<UScrollBox>();
		BriefingBox = T->ConstructWidget<UVerticalBox>();
		BriefScroll->AddChild(BriefingBox);
		V->AddChildToVerticalBox(BriefScroll)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));

		// 기록 · 보상 · 출격
		UHorizontalBox* Foot = T->ConstructWidget<UHorizontalBox>();
		UTextBlock* Rec = MakeDynText([this, Row]()
		{
			const FFPGScenarioRow* M = Row();
			const UFPGProfileSubsystem* Prof = UFPGProfileSubsystem::Get(this);
			if (!M || !Prof) { return FText::GetEmpty(); }
			if (const FFPGScenarioRecord* Rr = Prof->GetScenarioRecord(Selected))
			{
				return FText::Format(LOCTEXT("Record", "클리어 {0}회 · 최고 기록 {1} · 최다 격추 {2}"), FText::AsNumber(Rr->Clears), Clock(Rr->BestTimeSec), FText::AsNumber(Rr->BestKills));
			}
			return FText::Format(LOCTEXT("FirstReward", "첫 클리어 보상  +{0} XP · +{1} Sky Coin"), FText::AsNumber(M->FirstClearXp), FText::AsNumber(M->FirstClearCoin));
		}, Font(20.f, "Medium"), Boost());
		Foot->AddChildToHorizontalBox(Rec)->SetVerticalAlignment(VAlign_Center);
		Foot->AddChildToHorizontalBox(T->ConstructWidget<USpacer>())->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		Foot->AddChildToHorizontalBox(MakeTextButton(LOCTEXT("Launch", "출격"), [this]()
		{
			const UFPGProfileSubsystem* Prof = UFPGProfileSubsystem::Get(this);
			if (Prof && Prof->IsScenarioUnlocked(Selected)) { AFPGFrontEndGameMode::LaunchScenario(this, Selected); }
		}, EButtonKind::Primary, 30.f, [this]()
		{
			const UFPGProfileSubsystem* Prof = UFPGProfileSubsystem::Get(this);
			return Prof && Prof->IsScenarioUnlocked(Selected);
		}));
		V->AddChildToVerticalBox(Foot)->SetPadding(FMargin(0.f, 12.f, 0.f, 0.f));

		UHorizontalBoxSlot* S = Split->AddChildToHorizontalBox(V);
		S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		S->SetPadding(FMargin(28.f, 0.f, 0.f, 0.f));
	}
	RebuildBriefing();
}

void UFPGScenarioMenuWidget::RebuildBriefing()
{
	if (!BriefingBox || !WidgetTree) { return; }
	const UFPGProfileSubsystem* Prof = UFPGProfileSubsystem::Get(this);
	const bool bOpen = Prof && Prof->IsScenarioUnlocked(Selected);
	const FName Key = bOpen ? Selected : NAME_None;
	const FName FactionKey = Prof ? Prof->GetScenarioFaction() : NAME_None;
	if (BriefingShown == Key && BriefingFaction == FactionKey && BriefingBox->GetChildrenCount() > 0) { return; }
	BriefingShown = Key;
	BriefingFaction = FactionKey;
	BriefingBox->ClearChildren();
	const UFPGDataRegistry* R = Reg(this);
	if (!R || !bOpen)
	{
		BriefingBox->AddChildToVerticalBox(MakeText(WidgetTree, LOCTEXT("BriefLocked", "— 기밀 —"), Font(20.f, "Medium"), InkSub()));
		return;
	}
	const FString Me = Prof && Prof->GetProfile() ? Prof->GetProfile()->PilotName : FString();
	for (const FFPGScenarioLineRow* L : R->GetScenarioLines(Selected, TEXT("Briefing")))
	{
		const FFPGScenarioCastRow* Cast = R->FindScenarioCast(L->Speaker);
		UHorizontalBox* H = WidgetTree->ConstructWidget<UHorizontalBox>();
		const FString Who = Cast ? Cast->Callsign : L->Speaker.ToString();  // 잭은 LANCER (D-43)
		H->AddChildToHorizontalBox(Sized(WidgetTree, MakeText(WidgetTree, FText::FromString(Who), Font(19.f, "Bold"), CastColor(Cast)), 150.f, 0.f));
		UTextBlock* Line = MakeText(WidgetTree, FText::FromString(Fx(this, FPGScenario::FormatLine(L->Text, Me))), Font(19.f), Ink());
		Line->SetAutoWrapText(true);
		H->AddChildToHorizontalBox(Line)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		BriefingBox->AddChildToVerticalBox(H)->SetPadding(FMargin(0.f, 3.f));
	}
}

void UFPGScenarioMenuWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	// 소속 부대를 아직 안 골랐거나 [부대 변경] 중이면 선택 화면 (D-44)
	const UFPGProfileSubsystem* Prof = UFPGProfileSubsystem::Get(this);
	const bool bPick = bPickingFaction || !Prof || Prof->GetScenarioFaction().IsNone();
	if (MainPage)    { MainPage->SetVisibility(bPick ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible); }
	if (FactionPage) { FactionPage->SetVisibility(bPick ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed); }
	RebuildBriefing();   // 해금 상태·부대가 바뀐 경우 (같으면 아무것도 안 함)
}

void UFPGScenarioMenuWidget::ChooseFaction(FName FactionId)
{
	if (UFPGProfileSubsystem* Prof = UFPGProfileSubsystem::Get(this)) { Prof->SetScenarioFaction(FactionId); }
	bPickingFaction = false;
}

UWidget* UFPGScenarioMenuWidget::BuildFactionPicker()
{
	UWidgetTree* T = WidgetTree;
	const UFPGDataRegistry* R = Reg(this);
	UVerticalBox* V = T->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("FactionPicker"));
	V->AddChildToVerticalBox(MakeText(T, LOCTEXT("PickTitle", "지원 부대 선택"), Font(44.f, "Bold"), Ink()));
	UTextBlock* Sub = MakeText(T, LOCTEXT("PickSub", "잭이 자원할 공군 특수부대를 고르십시오. 고른 부대가 잭의 소속이 되고, 다른 부대가 Season 1 의 적(라이벌)이 됩니다.\n나중에 [부대 변경]으로 바꿀 수 있고, 진행 기록은 그대로 남습니다."), Font(21.f), InkSub());
	Sub->SetAutoWrapText(true);
	V->AddChildToVerticalBox(Sub)->SetPadding(FMargin(0.f, 4.f, 0.f, 28.f));

	UHorizontalBox* Cards = T->ConstructWidget<UHorizontalBox>();
	const TArray<FName> Ids = R ? R->GetScenarioFactionIds() : TArray<FName>();
	for (const FName& Id : Ids)
	{
		const FFPGScenarioFactionRow* F = R->FindScenarioFaction(Id);
		if (!F) { continue; }
		const FPGScenario::FFactions Pair = FPGScenario::ResolveFactions(*R, Id);
		const FLinearColor Accent = F->Color.Len() == 6 ? Hex(*F->Color) : Select();
		UVerticalBox* Card = T->ConstructWidget<UVerticalBox>();
		Card->AddChildToVerticalBox(MakeText(T, FText::FromString(F->Unit), Font(56.f, "Bold"), Accent));
		Card->AddChildToVerticalBox(MakeText(T, FText::Format(LOCTEXT("PickNation", "{0} · {1} 부대"), FText::FromString(F->Nation), FText::FromString(F->Bird)), Font(24.f, "Bold"), Ink()))
			->SetPadding(FMargin(0.f, 0.f, 0.f, 12.f));
		UTextBlock* Sum = MakeText(T, FText::FromString(F->Summary), Font(20.f), InkSub());
		Sum->SetAutoWrapText(true);
		Card->AddChildToVerticalBox(Sum)->SetPadding(FMargin(0.f, 0.f, 0.f, 16.f));
		Card->AddChildToVerticalBox(MakeText(T, FText::Format(LOCTEXT("PickRival", "Season 1 의 적 — {0}"), FText::FromString(Pair.Rival ? Pair.Rival->Unit : FString())), Font(20.f, "Bold"), HpCritical()));
		Card->AddChildToVerticalBox(MakeDynText([this, Id]()
		{
			const UFPGProfileSubsystem* Prof = UFPGProfileSubsystem::Get(this);
			return (Prof && Prof->GetScenarioFaction() == Id) ? LOCTEXT("PickNowMark", "지금 소속") : FText::GetEmpty();
		}, Font(18.f, "Bold"), Climb()))->SetPadding(FMargin(0.f, 8.f, 0.f, 0.f));
		UWidget* B = MakeButton(Sized(T, Card, 520.f, 0.f), [this, Id]() { ChooseFaction(Id); },
			[this, Id]() { const UFPGProfileSubsystem* Prof = UFPGProfileSubsystem::Get(this); return Prof && Prof->GetScenarioFaction() == Id; },
			nullptr, EButtonKind::Normal, FMargin(32.f, 26.f));
		Cards->AddChildToHorizontalBox(B)->SetPadding(FMargin(0.f, 0.f, 28.f, 0.f));
	}
	V->AddChildToVerticalBox(Cards);
	return V;
}

// ─────────────────────────────────────────────────────────────
// 미션 중 — 목표 · 무전 · 컷신
// ─────────────────────────────────────────────────────────────

AFPGScenarioDirector* UFPGScenarioHudWidget::Director() const
{
	return AFPGScenarioDirector::Get(GetWorld());
}

void UFPGScenarioHudWidget::BuildTree()
{
	UWidgetTree* T = WidgetTree;
	UCanvasPanel* Root = T->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("ScenarioHudRoot"));
	T->RootWidget = Root;

	// ── 컷신 막 (위·아래) ──
	{
		const FLinearColor Bar = Hex(TEXT("000000"), 0.92f);
		UBorder* Top = MakePlate(T, T->ConstructWidget<USpacer>(), FMargin(0.f), Bar, 0.f, FLinearColor::Transparent, 0.f);
		UCanvasPanelSlot* S = Root->AddChildToCanvas(Top);
		S->SetAnchors(FAnchors(0.f, 0.f, 1.f, 0.f));
		S->SetOffsets(FMargin(0.f, 0.f, 0.f, 130.f));
		LetterTop = Top;

		UVerticalBox* V = T->ConstructWidget<UVerticalBox>();
		UTextBlock* Who = MakeDynText([this]()
		{
			const AFPGScenarioDirector* D = Director();
			bool bLb = false;
			const AFPGScenarioDirector::FLine* L = D ? D->GetCurrentLine(bLb) : nullptr;
			if (!L) { return FText::GetEmpty(); }
			return L->Speaker.IsEmpty() ? FText::GetEmpty() : FText::Format(LOCTEXT("LbWho", "{0}   {1}"), FText::FromString(L->Speaker), FText::FromString(L->SpeakerName));
		}, Font(22.f, "Bold"), Select());
		Who->SetJustification(ETextJustify::Center);
		V->AddChildToVerticalBox(Who)->SetHorizontalAlignment(HAlign_Center);
		UTextBlock* Text = MakeDynText([this]()
		{
			const AFPGScenarioDirector* D = Director();
			bool bLb = false;
			const AFPGScenarioDirector::FLine* L = D ? D->GetCurrentLine(bLb) : nullptr;
			if (!L) { return FText::GetEmpty(); }
			// 타자 효과 — 줄 앞부분(45%) 동안 글자가 차오름
			const int32 N = FMath::CeilToInt(L->Text.Len() * D->GetLineProgress());
			return FText::FromString(L->Text.Left(N));
		}, Font(28.f, "Medium"), Ink());
		Text->SetJustification(ETextJustify::Center);
		Text->SetAutoWrapText(true);
		V->AddChildToVerticalBox(Sized(T, Text, 1300.f, 0.f))->SetHorizontalAlignment(HAlign_Center);
		UTextBlock* Hint = MakeText(T, LOCTEXT("LbHint", "Enter 다음 대사   ·   Backspace 건너뛰기"), Font(16.f), InkSub());
		Hint->SetJustification(ETextJustify::Center);
		V->AddChildToVerticalBox(Hint)->SetHorizontalAlignment(HAlign_Center);
		LetterText = V;
		UBorder* Bottom = MakePlate(T, V, FMargin(40.f, 18.f), Bar, 0.f, FLinearColor::Transparent, 0.f);
		Bottom->SetHorizontalAlignment(HAlign_Center);
		Bottom->SetVerticalAlignment(VAlign_Center);
		UCanvasPanelSlot* S2 = Root->AddChildToCanvas(Bottom);
		S2->SetAnchors(FAnchors(0.f, 1.f, 1.f, 1.f));
		S2->SetOffsets(FMargin(0.f, -230.f, 0.f, 230.f));
		LetterBottom = Bottom;
	}

	// ── 도입 제목 카드 (D-46) — 영화 첫머리처럼 왼쪽 아래 1/3 지점 ──
	{
		UVerticalBox* V = T->ConstructWidget<UVerticalBox>();
		UTextBlock* Head = MakeDynText([this]()
		{
			const AFPGScenarioDirector* D = Director();
			const FFPGScenarioRow* M = D ? D->GetMission() : nullptr;
			return M ? FText::Format(LOCTEXT("CardHead", "{0}  ·  {1}"), MissionCode(*M), MapName(M->MapId)) : FText::GetEmpty();
		}, Font(22.f, "Bold"), Select());
		V->AddChildToVerticalBox(Head);
		UTextBlock* Title = MakeDynText([this]()
		{
			const AFPGScenarioDirector* D = Director();
			const FFPGScenarioRow* M = D ? D->GetMission() : nullptr;
			return M ? FText::FromString(M->Title) : FText::GetEmpty();
		}, Font(60.f, "Bold"), Ink());
		V->AddChildToVerticalBox(Title);
		V->AddChildToVerticalBox(Sized(T, MakePlate(T, T->ConstructWidget<USpacer>(), FMargin(0.f), Select(), 0.f, FLinearColor::Transparent, 0.f), 220.f, 3.f))
			->SetPadding(FMargin(0.f, 6.f, 0.f, 0.f));
		TitleCard = V;
		Pin(Root, V, FVector2D(0.f, 0.f), FVector2D(110.f, 0.f))->SetAnchors(FAnchors(0.f, 0.58f));
	}

	// ── 목표 판 (위 가운데) ──
	{
		UVerticalBox* V = T->ConstructWidget<UVerticalBox>();
		UTextBlock* Head = MakeDynText([this]()
		{
			const AFPGScenarioDirector* D = Director();
			const FFPGScenarioRow* M = D ? D->GetMission() : nullptr;
			return M ? FText::Format(LOCTEXT("HudHead", "{0}  {1}  ·  {2}"), MissionCode(*M), FText::FromString(M->Title), FPGScenario::ObjectiveName(D->GetObjective())) : FText::GetEmpty();
		}, Font(19.f, "Bold"), Select());
		Head->SetJustification(ETextJustify::Center);
		V->AddChildToVerticalBox(Head)->SetHorizontalAlignment(HAlign_Center);
		UTextBlock* Prog = MakeDynText([this]()
		{
			const AFPGScenarioDirector* D = Director();
			return D ? D->GetProgressText() : FText::GetEmpty();
		}, Numeric(30.f), Ink());
		Prog->SetJustification(ETextJustify::Center);
		V->AddChildToVerticalBox(Prog)->SetHorizontalAlignment(HAlign_Center);
		V->AddChildToVerticalBox(Sized(T, MakeDynBar([this]()
		{
			const AFPGScenarioDirector* D = Director();
			return D ? D->GetProgress() : 0.f;
		}, Select(), 8.f), 360.f, 8.f))->SetPadding(FMargin(0.f, 4.f));
		UTextBlock* Sub = MakeDynText([this]()
		{
			const AFPGScenarioDirector* D = Director();
			if (!D) { return FText::GetEmpty(); }
			FString Hearts;
			for (int32 i = 0; i < D->GetLivesLeft(); ++i) { Hearts += TEXT("● "); }
			const bool bTimed = D->GetObjective() == EFPGScenarioObjective::Survive || D->GetObjective() == EFPGScenarioObjective::Defend;
			const float Left = D->GetTimeLeft();
			const FText Time = (!bTimed && Left >= 0.f) ? FText::Format(LOCTEXT("HudTime", "  ·  제한 {0}"), Clock(Left)) : FText::GetEmpty();
			return FText::Format(LOCTEXT("HudSub", "목숨 {0}{1}"), FText::FromString(Hearts.TrimEnd()), Time);
		}, Font(18.f, "Medium"), InkSub());
		Sub->SetJustification(ETextJustify::Center);
		V->AddChildToVerticalBox(Sub)->SetHorizontalAlignment(HAlign_Center);
		ObjectivePanel = MakePlate(T, Sized(T, V, 420.f, 0.f), FMargin(18.f, 8.f), PlateDeep(), 12.f, Select(), 1.f);
		Pin(Root, ObjectivePanel, FVector2D(0.5f, 0.f), FVector2D(0.f, 18.f));
	}

	// ── 무전 자막 (아래 가운데, 아이템 슬롯 위) ──
	{
		UHorizontalBox* H = T->ConstructWidget<UHorizontalBox>();
		UVerticalBox* WhoBox = T->ConstructWidget<UVerticalBox>();
		UTextBlock* Who = MakeDynText([this]()
		{
			const AFPGScenarioDirector* D = Director();
			bool bLb = false;
			const AFPGScenarioDirector::FLine* L = D ? D->GetCurrentLine(bLb) : nullptr;
			return L ? FText::FromString(L->Speaker) : FText::GetEmpty();
		}, Font(22.f, "Bold"), Ink());
		WhoBox->AddChildToVerticalBox(Who);
		UTextBlock* WhoTitle = MakeDynText([this]()
		{
			const AFPGScenarioDirector* D = Director();
			bool bLb = false;
			const AFPGScenarioDirector::FLine* L = D ? D->GetCurrentLine(bLb) : nullptr;
			return L ? FText::FromString(L->SpeakerName) : FText::GetEmpty();
		}, Font(15.f), InkSub());
		WhoTitle->SetAutoWrapText(true);   // 긴 직함("자유 연합 조기경보기 관제")이 대사 칸으로 넘치지 않게
		WhoBox->AddChildToVerticalBox(WhoTitle);
		H->AddChildToHorizontalBox(Sized(T, WhoBox, 210.f, 0.f))->SetVerticalAlignment(VAlign_Center);
		H->AddChildToHorizontalBox(Sized(T, T->ConstructWidget<USpacer>(), 18.f, 0.f));
		UTextBlock* Text = MakeDynText([this]()
		{
			const AFPGScenarioDirector* D = Director();
			bool bLb = false;
			const AFPGScenarioDirector::FLine* L = D ? D->GetCurrentLine(bLb) : nullptr;
			if (!L) { return FText::GetEmpty(); }
			const int32 N = FMath::CeilToInt(L->Text.Len() * D->GetLineProgress());
			return FText::FromString(L->Text.Left(N));
		}, Font(23.f, "Medium"), Ink());
		Text->SetAutoWrapText(true);
		H->AddChildToHorizontalBox(Sized(T, Text, 742.f, 0.f))->SetVerticalAlignment(VAlign_Center);
		UBorder* Panel = MakePlate(T, H, FMargin(20.f, 12.f), PlateDeep(), 12.f);
		// 화자 색 테두리 (매 틱)
		CommsPanel = Panel;
		Pin(Root, Panel, FVector2D(0.5f, 1.f), FVector2D(0.f, -200.f));   // HP·경고(아래 가운데) 위 — D-51: 무장 칸은 오른쪽 아래로
		Who->SetColorAndOpacity(Ink());
	}

	// ── 부활 대기 ──
	{
		UTextBlock* Txt = MakeDynText([this]()
		{
			const AFPGScenarioDirector* D = Director();
			const float In = D ? D->GetRespawnIn() : -1.f;
			return FText::Format(LOCTEXT("Respawn", "격추됨 — {0}초 뒤 다시 출격 (남은 목숨 {1})"), FText::AsNumber(FMath::CeilToInt(FMath::Max(0.f, In))),
				FText::AsNumber(D ? D->GetLivesLeft() : 0));
		}, Font(24.f, "Bold"), Ink());
		RespawnPanel = MakePlate(T, Txt, FMargin(26.f, 12.f), PlateDeep(), 12.f, HpCritical(), 1.5f);
		Pin(Root, RespawnPanel, FVector2D(0.5f, 0.4f));
	}
}

bool UFPGScenarioHudWidget::KeyEdge(const FKey& Key, bool& bWasDown) const
{
	const APlayerController* PC = GetOwningPlayer();
	const bool bDown = PC && PC->IsInputKeyDown(Key);
	const bool bEdge = bDown && !bWasDown;
	bWasDown = bDown;
	return bEdge;
}

void UFPGScenarioHudWidget::FeedMinimap(AFPGScenarioDirector* D)
{
	APlayerController* PC = GetOwningPlayer();
	AFPGHUD* Hud = PC ? Cast<AFPGHUD>(PC->GetHUD()) : nullptr;
	UFPGHudWidget* HudW = Hud ? Hud->GetHudWidget() : nullptr;
	const AFPGAircraftPawn* Me = D->GetPlayer();
	const FFPGScenarioRow* M = D->GetMission();
	const UFPGDataRegistry* R = Reg(this);
	if (!HudW || !Me || !M || !R) { return; }
	const FLinearColor AllyC = R->GetTeamColor(M->AllyTeam);
	const FLinearColor EnemyC = R->GetTeamColor(M->EnemyTeam);

	TArray<FFPGMinimapMark> Marks;
	TArray<AFPGScenarioDirector::FMark> Live;
	D->GetMarks(Live);
	for (const AFPGScenarioDirector::FMark& A : Live)
	{
		FFPGMinimapMark& K = Marks.AddDefaulted_GetRef();
		K.Kind = A.bAlly ? FFPGMinimapMark::EKind::Ally : FFPGMinimapMark::EKind::Enemy;
		K.World = A.Location;
		K.YawDeg = A.Yaw;
		K.Color = A.bBoss ? Select() : (A.bAlly ? AllyC : EnemyC);
		K.Label = A.bAlly ? A.Name : FString();   // 미니맵은 앞글자만, 전체 지도(M)는 이름 전체 (D-50)
		K.Actor = A.Pawn;
		K.bClampToEdge = !A.bAlly;   // 적은 멀어도 방향을 보여 줌 (PvE 안내)
	}
	{
		FFPGMinimapMark& K = Marks.AddDefaulted_GetRef();
		K.Kind = FFPGMinimapMark::EKind::Base;
		K.World = D->GetBaseCenter(true);
		K.Color = AllyC;
		K.Label = TEXT("우리 거점");
		K.bClampToEdge = true;
	}
	FVector Ring;
	if (D->GetNextRing(Ring))
	{
		FFPGMinimapMark& K = Marks.AddDefaulted_GetRef();
		K.Kind = FFPGMinimapMark::EKind::TargetBase;
		K.World = Ring;
		K.Color = Select();
		K.Label = TEXT("다음 링");
		K.bClampToEdge = true;
	}
	HudW->SetMinimapMarks(MoveTemp(Marks), Me->GetActorLocation(), 4000.f, AllyC);

	// 왼쪽 아군 현황 (D-53) — 윙맨. 격추된 윙맨도 칸을 남깁니다.
	TArray<AFPGScenarioDirector::FAllyView> Allies;
	D->GetAllies(Allies);
	TArray<FFPGHudMate> Mates;
	for (const AFPGScenarioDirector::FAllyView& A : Allies)
	{
		FFPGHudMate& Mt = Mates.AddDefaulted_GetRef();
		Mt.Name = A.Name;
		Mt.Badge = A.Name.Left(1);
		Mt.BadgeColor = AllyC;
		Mt.bAlive = A.bAlive;
		if (A.bAlive) { UFPGHudWidget::FillMateFromPawn(Mt, A.Pawn.Get(), Me->GetActorLocation()); }
	}
	HudW->SetTeamRoster(MoveTemp(Mates));
}

void UFPGScenarioHudWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	AFPGScenarioDirector* D = Director();
	if (!D) { SetVisibility(ESlateVisibility::Collapsed); return; }
	using EStage = AFPGScenarioDirector::EStage;
	const EStage St = D->GetStage();
	if (St == EStage::Finished) { SetVisibility(ESlateVisibility::Collapsed); return; }
	SetVisibility(ESlateVisibility::SelfHitTestInvisible);

	bool bLetterbox = false;
	const AFPGScenarioDirector::FLine* Line = D->GetCurrentLine(bLetterbox);
	bLetterbox = bLetterbox && Line;
	const ESlateVisibility Show = ESlateVisibility::HitTestInvisible;
	// 영화식 연출 (D-46) — 막은 Cinema(0~1)만큼 화면 안으로 밀려 들어오고, 게임 화면으로 갈 때 밀려 나감
	const float Cine = D->GetCinema();
	const bool bBars = Cine > 0.001f;
	const float Ease = Cine * Cine * (3.f - 2.f * Cine);
	if (LetterTop)
	{
		LetterTop->SetVisibility(bBars ? Show : ESlateVisibility::Collapsed);
		if (UCanvasPanelSlot* S = Cast<UCanvasPanelSlot>(LetterTop->Slot)) { S->SetOffsets(FMargin(0.f, -130.f * (1.f - Ease), 0.f, 130.f)); }
	}
	if (LetterBottom)
	{
		LetterBottom->SetVisibility(bBars ? Show : ESlateVisibility::Collapsed);
		if (UCanvasPanelSlot* S = Cast<UCanvasPanelSlot>(LetterBottom->Slot)) { S->SetOffsets(FMargin(0.f, -230.f * Ease, 0.f, 230.f)); }
	}
	if (LetterText) { LetterText->SetRenderOpacity(bLetterbox ? 1.f : 0.f); }
	if (TitleCard)
	{
		const float Card = D->GetTitleCard();
		TitleCard->SetVisibility(Card > 0.f ? Show : ESlateVisibility::Collapsed);
		TitleCard->SetRenderOpacity(Card);
	}
	const bool bGameView = !bLetterbox && Cine < 0.5f;
	if (CommsPanel)     { CommsPanel->SetVisibility(bGameView && Line ? Show : ESlateVisibility::Collapsed); }
	if (ObjectivePanel)
	{
		ObjectivePanel->SetVisibility(bGameView && St != EStage::Intro ? Show : ESlateVisibility::Collapsed);
		ObjectivePanel->SetRenderOpacity(1.f - Cine);
	}
	if (RespawnPanel)   { RespawnPanel->SetVisibility(D->GetRespawnIn() >= 0.f && St == EStage::Playing ? Show : ESlateVisibility::Collapsed); }
	if (Line && CommsPanel)
	{
		if (UBorder* B = Cast<UBorder>(CommsPanel.Get())) { B->SetBrush(RoundedBrush(PlateDeep(), 12.f, Line->Color * FLinearColor(1, 1, 1, 0.8f), 1.5f)); }
	}

	// 컷신 중에는 비행 HUD 를 접어 두고, 게임 화면으로 넘어올 때 서서히 살아나게 (D-46)
	APlayerController* PC = GetOwningPlayer();
	AFPGHUD* Hud = PC ? Cast<AFPGHUD>(PC->GetHUD()) : nullptr;
	if (UFPGHudWidget* HudW = Hud ? Hud->GetHudWidget() : nullptr)
	{
		const bool bHide = Cine >= 0.99f;
		if (bHide != bHudHidden)
		{
			bHudHidden = bHide;
			HudW->SetVisibility(bHide ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible);
		}
		HudW->SetRenderOpacity(1.f - Ease);
	}

	// 입력 — Enter / 패드 A 다음 줄, Backspace 컷신 건너뛰기
	const bool bEnter = KeyEdge(EKeys::Enter, bPrevEnter);
	const bool bPadA = KeyEdge(EKeys::Gamepad_FaceButton_Bottom, bPrevPadA);
	const bool bBack = KeyEdge(EKeys::BackSpace, bPrevBack);
	if (Line && !D->IsTestMode())
	{
		if (bBack) { D->SkipScene(); }
		else if (bEnter || (bPadA && bLetterbox)) { D->SkipLine(); }
	}

	FeedMinimap(D);
}

// ─────────────────────────────────────────────────────────────
// 결과
// ─────────────────────────────────────────────────────────────

void UFPGScenarioResultsWidget::BuildTree()
{
	UWidgetTree* T = WidgetTree;
	UCanvasPanel* Root = T->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("ScenarioResultsRoot"));
	T->RootWidget = Root;
	FillSlot(Root, MakeScrim(T, Hex(TEXT("030914"), 0.66f)));

	const AFPGScenarioDirector* D = AFPGScenarioDirector::Get(GetWorld());
	const FFPGScenarioRow* M = D ? D->GetMission() : nullptr;
	const UFPGDataRegistry* R = Reg(this);
	UVerticalBox* V = T->ConstructWidget<UVerticalBox>();
	if (!D || !M || !R)
	{
		V->AddChildToVerticalBox(MakeText(T, LOCTEXT("NoDirector", "미션 정보가 없습니다."), Font(30.f, "Bold"), Ink()));
		V->AddChildToVerticalBox(MakeTextButton(LOCTEXT("ToScenario0", "시나리오로"), [this]() { ToScenario(); }, EButtonKind::Primary, 28.f));
		Pin(Root, MakeGlass(T, V, FMargin(44.f, 32.f), Select(), 20.f), FVector2D(0.5f, 0.5f));
		return;
	}
	const AFPGScenarioDirector::FOutcome& O = D->GetOutcome();
	const FFPGScenarioRow* Next = O.NextMission.IsNone() ? nullptr : R->FindScenario(O.NextMission);

	// 머리
	{
		UHorizontalBox* H = T->ConstructWidget<UHorizontalBox>();
		H->AddChildToHorizontalBox(MakeText(T, O.bSuccess ? LOCTEXT("Success", "미션 성공") : LOCTEXT("Fail", "미션 실패"),
			Font(60.f, "Bold"), O.bSuccess ? Select() : HpCritical()))->SetVerticalAlignment(VAlign_Bottom);
		UVerticalBox* Side = T->ConstructWidget<UVerticalBox>();
		Side->AddChildToVerticalBox(MakeText(T, FText::Format(LOCTEXT("ResTitle", "{0}  {1}"), MissionCode(*M), FText::FromString(M->Title)), Font(30.f, "Bold"), Ink()));
		Side->AddChildToVerticalBox(MakeText(T, FText::Format(LOCTEXT("ResSub", "{0} · {1} · 목숨 {2} 중 {3} 사용"), O.Reason, MapName(M->MapId), FText::AsNumber(M->Lives), FText::AsNumber(O.Deaths)), Font(19.f, "Medium"), InkSub()));
		H->AddChildToHorizontalBox(Side)->SetPadding(FMargin(28.f, 0.f, 0.f, 8.f));
		V->AddChildToVerticalBox(H)->SetPadding(FMargin(0.f, 0.f, 0.f, 18.f));
	}
	// 기록
	{
		UHorizontalBox* H = T->ConstructWidget<UHorizontalBox>();
		auto Stat = [&](const FText& Label, const FText& Value, const FLinearColor& C)
		{
			UVerticalBox* S = T->ConstructWidget<UVerticalBox>();
			S->AddChildToVerticalBox(MakeText(T, Label, Font(18.f, "Medium"), InkSub()));
			S->AddChildToVerticalBox(MakeText(T, Value, Numeric(38.f), C));
			UHorizontalBoxSlot* Sl = H->AddChildToHorizontalBox(MakePlate(T, Sized(T, S, 200.f, 0.f), FMargin(18.f, 10.f), PlateDeep(), 10.f));
			Sl->SetPadding(FMargin(0.f, 0.f, 12.f, 0.f));
		};
		Stat(LOCTEXT("StTime", "걸린 시간"), Clock(O.TimeSec), Ink());
		Stat(LOCTEXT("StKills", "내 격추"), FText::AsNumber(O.Kills), Ink());
		Stat(LOCTEXT("StDeaths", "격추당함"), FText::AsNumber(O.Deaths), O.Deaths ? HpDamaged() : Ink());
		if (O.BestTimeSec > 0.f)
		{
			Stat(O.bNewBestTime ? LOCTEXT("StBestNew", "최고 기록 · 갱신!") : LOCTEXT("StBest", "최고 기록"), Clock(O.BestTimeSec), O.bNewBestTime ? Record() : Ink());
		}
		V->AddChildToVerticalBox(H);
	}
	// 보상 · 해금
	{
		FText RewardLine;
		FLinearColor RewardColor = Boost();
		if (!O.bSuccess)
		{
			RewardLine = LOCTEXT("FailHint", "다시 도전하면 처음부터 시작합니다. 목숨과 시간 제한을 확인하세요.");
			RewardColor = InkSub();
		}
		else if (O.bHasRewards)
		{
			RewardLine = FText::Format(O.bFirstClear ? LOCTEXT("RewardFirst", "첫 클리어!  +{0} XP   ·   +{1} Sky Coin") : LOCTEXT("Reward", "+{0} XP   ·   +{1} Sky Coin"),
				FText::AsNumber(O.Rewards.TotalXp), FText::AsNumber(O.Rewards.SkyCoin));
		}
		else
		{
			RewardLine = LOCTEXT("NoReward", "자동 테스트 — 보상·기록을 저장하지 않습니다.");
			RewardColor = InkSub();
		}
		V->AddChildToVerticalBox(MakeText(T, RewardLine, O.bHasRewards ? Numeric(28.f) : Font(20.f), RewardColor))->SetPadding(FMargin(0.f, 18.f, 0.f, 0.f));
		if (O.bSuccess && Next)
		{
			const bool bActEnd = Next->Act != M->Act;
			const FText Unlock = bActEnd
				? FText::Format(LOCTEXT("ActEnd", "Season {0} 완료 — 다음: Season {1} 「{2}」 · {3}"), FText::AsNumber(M->Act), FText::AsNumber(Next->Act), FText::FromString(Next->ActTitle), FText::FromString(Next->Title))
				: FText::Format(LOCTEXT("NextOpen", "{0}다음 에피소드: {1}"), O.NewlyUnlocked.IsNone() ? FText::GetEmpty() : LOCTEXT("Opened", "열림 — "), FText::FromString(Next->Title));
			V->AddChildToVerticalBox(MakeText(T, Unlock, Font(22.f, "Bold"), Climb()))->SetPadding(FMargin(0.f, 8.f, 0.f, 0.f));
		}
		// 진급 · 훈장 (이야기 보상 — 스탯 없음)
		if (O.bSuccess && !AwardLine(*M).IsEmpty())
		{
			V->AddChildToVerticalBox(MakeText(T, AwardLine(*M), Font(24.f, "Bold"), Record()))->SetPadding(FMargin(0.f, 8.f, 0.f, 0.f));
		}
		else if (O.bSuccess && !Next)
		{
			V->AddChildToVerticalBox(MakeText(T, LOCTEXT("AllDone", "시나리오 완료 — 끝까지 날아 주셔서 고맙습니다."), Font(22.f, "Bold"), Climb()))->SetPadding(FMargin(0.f, 8.f, 0.f, 0.f));
		}
	}
	// 버튼
	{
		UHorizontalBox* H = T->ConstructWidget<UHorizontalBox>();
		H->AddChildToHorizontalBox(MakeTextButton(LOCTEXT("ToScenario", "시나리오로"), [this]() { ToScenario(); }, EButtonKind::Normal, 28.f));
		H->AddChildToHorizontalBox(T->ConstructWidget<USpacer>())->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		const bool bNext = O.bSuccess && Next;
		H->AddChildToHorizontalBox(MakeTextButton(O.bSuccess ? LOCTEXT("Again", "다시 하기") : LOCTEXT("Retry", "다시 도전"),
			[this]() { if (!bLeaving) { bLeaving = true; AFPGFrontEndGameMode::Relaunch(this); } }, bNext ? EButtonKind::Normal : EButtonKind::Primary, 28.f));
		if (bNext)
		{
			const FName NextId = O.NextMission;
			H->AddChildToHorizontalBox(MakeTextButton(LOCTEXT("NextMission", "다음 미션 ▶"),
				[this, NextId]() { if (!bLeaving) { bLeaving = true; AFPGFrontEndGameMode::LaunchScenario(this, NextId); } }, EButtonKind::Primary, 28.f))
				->SetPadding(FMargin(14.f, 0.f, 0.f, 0.f));
		}
		V->AddChildToVerticalBox(H)->SetPadding(FMargin(0.f, 26.f, 0.f, 0.f));
	}
	Pin(Root, Sized(T, MakeGlass(T, V, FMargin(44.f, 32.f), O.bSuccess ? Select() : HpCritical(), 20.f), 1100.f, 0.f), FVector2D(0.5f, 0.5f));
}

void UFPGScenarioResultsWidget::ToScenario()
{
	if (bLeaving) { return; }
	bLeaving = true;
	AFPGFrontEndGameMode::OpenScenarioHome(this);
}

FReply UFPGScenarioResultsWidget::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	const FKey Key = InKeyEvent.GetKey();
	if (Key == EKeys::Escape || Key == EKeys::Gamepad_FaceButton_Right) { ToScenario(); return FReply::Handled(); }
	return Super::NativeOnKeyDown(InGeometry, InKeyEvent);
}

#undef LOCTEXT_NAMESPACE
