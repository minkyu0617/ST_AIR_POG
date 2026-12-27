#include "UI/FPGTeamScreens.h"

#include "UI/FPGHUD.h"
#include "UI/FPGHudWidget.h"
#include "UI/FPGMenuWidget.h"
#include "UI/FPGRoleMarks.h"
#include "Gameplay/FPGLoadoutComponent.h"
#include "Core/Services/FPGDataRegistry.h"
#include "Core/Types/FPGDataRowTypes.h"
#include "Flight/FPGAircraftPawn.h"
#include "Gameplay/FPGAllyView.h"
#include "Gameplay/FPGItemRules.h"
#include "Gameplay/FPGKillTally.h"
#include "Gameplay/FPGMatchFlow.h"
#include "Gameplay/FPGMatchStats.h"
#include "Gameplay/FPGTeamMatchDirector.h"
#include "Items/FPGItemVisuals.h"
#include "Modes/FPGFrontEndGameMode.h"
#include "Net/FPGRoomSubsystem.h"

#include "Blueprint/WidgetTree.h"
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
#include "Components/UniformGridPanel.h"
#include "Components/UniformGridSlot.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/WidgetSwitcher.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Misc/CommandLine.h"

#define LOCTEXT_NAMESPACE "FPGTeamScreens"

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

	FText StatName(FPGTeamBattle::EStat S)
	{
		switch (S)
		{
		case FPGTeamBattle::EStat::Distance: return LOCTEXT("S_Dist", "주행거리");
		case FPGTeamBattle::EStat::Damage:   return LOCTEXT("S_Dmg", "딜");
		case FPGTeamBattle::EStat::Evades:   return LOCTEXT("S_Evade", "회피");
		case FPGTeamBattle::EStat::Defense:  return LOCTEXT("S_Def", "방어");
		case FPGTeamBattle::EStat::Assists:  return LOCTEXT("S_Assist", "도움");
		case FPGTeamBattle::EStat::Kills:    return LOCTEXT("S_Kill", "처치");
		default: return FText::GetEmpty();
		}
	}

	FText StatHint(FPGTeamBattle::EStat S)
	{
		switch (S)
		{
		case FPGTeamBattle::EStat::Distance: return LOCTEXT("H_Dist", "비행한 거리 (km)");
		case FPGTeamBattle::EStat::Damage:   return LOCTEXT("H_Dmg", "상대에게 준 피해");
		case FPGTeamBattle::EStat::Evades:   return LOCTEXT("H_Evade", "락온·조준 경고를 맞지 않고 벗어난 횟수");
		case FPGTeamBattle::EStat::Defense:  return LOCTEXT("H_Def", "차폐로 막은 피해 + 우리 거점 근처 처치 ×100");
		case FPGTeamBattle::EStat::Assists:  return LOCTEXT("H_Assist", "격추되기 10초 전 안에 그 상대가 받은 피해의 25% 이상을 준 횟수 (격추한 사람 제외)");
		case FPGTeamBattle::EStat::Kills:    return LOCTEXT("H_Kill", "직접 격추한 수");
		default: return FText::GetEmpty();
		}
	}

	FText StatText(FPGTeamBattle::EStat S, float V)
	{
		FNumberFormattingOptions O;
		O.MaximumFractionalDigits = S == FPGTeamBattle::EStat::Distance ? 1 : 0;
		O.MinimumFractionalDigits = O.MaximumFractionalDigits;
		return FText::AsNumber(S == FPGTeamBattle::EStat::Distance ? V / 1000.f : V, &O);
	}

	FText PilotCallsign(const UObject* Ctx, FName PilotId)
	{
		const UFPGDataRegistry* Reg = FPGItems::Registry(Ctx);
		const FFPGPilotRow* Row = Reg ? Reg->FindPilot(PilotId) : nullptr;
		return FText::FromString(Row ? Row->Callsign : PilotId.ToString().Replace(TEXT("PILOT_"), TEXT("")));
	}
}

// ─────────────────────────────────────────────────────────────
// 경기 중 판 정보
// ─────────────────────────────────────────────────────────────

namespace
{
	/** 아군 시점 창 크기 (px, 16:9) — UX 상수. */
	constexpr float AllyFeedW = 480.f;
	constexpr float AllyFeedH = 270.f;

	/** "KAI · 정찰" — 참가자 이름 + 역할 짧은 이름. */
	FString AllyLabel(const UObject* Ctx, const AFPGTeamMatchDirector::FMember& Mb)
	{
		const UFPGDataRegistry* Reg = FPGItems::Registry(Ctx);
		const FFPGTeamRoleRow* Role = Reg && !Mb.RoleId.IsNone() ? Reg->FindTeamRole(Mb.RoleId) : nullptr;
		return Role ? FString::Printf(TEXT("%s · %s"), *Mb.Name, *Role->Short) : Mb.Name;
	}
}

AFPGTeamMatchDirector* UFPGTeamHudWidget::Director() const
{
	return AFPGTeamMatchDirector::Get(GetWorld());
}

void UFPGTeamHudWidget::BuildTree()
{
	UWidgetTree* T = WidgetTree;
	UCanvasPanel* Root = T->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("TeamHudRoot"));
	T->RootWidget = Root;

	// ── 위 가운데: RED 점수 · 판/시계 · BLUE 점수, 아래 생존 점 ──
	{
		UHorizontalBox* H = T->ConstructWidget<UHorizontalBox>();
		auto TeamBox = [&](int32 Team)
		{
			UVerticalBox* V = T->ConstructWidget<UVerticalBox>();
			UTextBlock* Score = MakeDynText([this, Team]()
			{
				const AFPGTeamMatchDirector* D = Director();
				return D ? FText::Format(LOCTEXT("TeamScore", "{0}  {1}"), D->GetTeamName(Team), FText::AsNumber(D->GetSeries().Wins[Team])) : FText::GetEmpty();
			}, Numeric(38.f), Ink());
			Score->SetJustification(Team == 0 ? ETextJustify::Right : ETextJustify::Left);
			V->AddChildToVerticalBox(Score)->SetHorizontalAlignment(Team == 0 ? HAlign_Right : HAlign_Left);
			UTextBlock* Alive = MakeDynText([this, Team]()
			{
				const AFPGTeamMatchDirector* D = Director();
				if (!D) { return FText::GetEmpty(); }
				FString S;
				for (const AFPGTeamMatchDirector::FMember& Mb : D->GetMembers())
				{
					if (Mb.Team == Team) { S += Mb.bAlive ? TEXT("● ") : TEXT("○ "); }
				}
				return FText::FromString(S.TrimEnd());
			}, Font(20.f, "Bold"), Ink());
			Alive->SetJustification(Team == 0 ? ETextJustify::Right : ETextJustify::Left);
			V->AddChildToVerticalBox(Alive)->SetHorizontalAlignment(Team == 0 ? HAlign_Right : HAlign_Left);
			const AFPGTeamMatchDirector* D = Director();
			const FLinearColor C = D ? D->GetTeamColor(Team) : (Team == 0 ? Hex(TEXT("E0463A")) : Hex(TEXT("2F7BE0")));
			return MakePlate(T, Sized(T, V, 230.f, 0.f), FMargin(18.f, 8.f), FLinearColor(C.R, C.G, C.B, 0.55f), 12.f, C, 1.5f);
		};
		H->AddChildToHorizontalBox(TeamBox(0))->SetVerticalAlignment(VAlign_Center);
		UVerticalBox* Mid = T->ConstructWidget<UVerticalBox>();
		UTextBlock* Round = MakeDynText([this]()
		{
			const AFPGTeamMatchDirector* D = Director();
			return D ? FText::Format(LOCTEXT("RoundNo", "{0}판 · {1}선승"), FText::AsNumber(D->GetRoundNumber()), FText::AsNumber(D->GetSeries().RoundsToWin)) : FText::GetEmpty();
		}, Font(20.f, "Bold"), InkSub());
		Round->SetJustification(ETextJustify::Center);
		Mid->AddChildToVerticalBox(Round)->SetHorizontalAlignment(HAlign_Center);
		UTextBlock* ClockText = MakeDynText([this]()
		{
			const AFPGTeamMatchDirector* D = Director();
			return D ? Clock(D->GetPhaseRemaining()) : FText::GetEmpty();
		}, Numeric(40.f), Ink());
		ClockText->SetJustification(ETextJustify::Center);
		Mid->AddChildToVerticalBox(ClockText)->SetHorizontalAlignment(HAlign_Center);
		H->AddChildToHorizontalBox(MakePlate(T, Sized(T, Mid, 170.f, 0.f), FMargin(10.f, 6.f), PlateDeep(), 12.f))->SetPadding(FMargin(10.f, 0.f));
		H->AddChildToHorizontalBox(TeamBox(1))->SetVerticalAlignment(VAlign_Center);
		Pin(Root, H, FVector2D(0.5f, 0.f), FVector2D(0.f, 18.f));
	}

	// ── 판 결과 배너 (판 사이) ──
	{
		UVerticalBox* V = T->ConstructWidget<UVerticalBox>();
		UTextBlock* Title = MakeDynText([this]()
		{
			const AFPGTeamMatchDirector* D = Director();
			return D ? D->GetRoundBanner() : FText::GetEmpty();
		}, Font(36.f, "Bold"), Select());
		Title->SetJustification(ETextJustify::Center);
		V->AddChildToVerticalBox(Title)->SetHorizontalAlignment(HAlign_Center);
		UTextBlock* Sub = MakeDynText([this]()
		{
			const AFPGTeamMatchDirector* D = Director();
			if (!D) { return FText::GetEmpty(); }
			if (D->GetSeries().IsOver()) { return LOCTEXT("SeriesOver", "경기 종료 — 승리 팀 축하 비행으로 이어집니다"); }
			return FText::Format(LOCTEXT("NextIn", "다음 판까지 {0}초 — 지금만 아이템을 바꿀 수 있습니다"), FText::AsNumber(FMath::CeilToInt(D->GetPhaseRemaining())));
		}, Font(22.f, "Medium"), Ink());
		Sub->SetJustification(ETextJustify::Center);
		V->AddChildToVerticalBox(Sub)->SetHorizontalAlignment(HAlign_Center);
		BannerPanel = MakePlate(T, V, FMargin(36.f, 16.f), PlateDeep(), 14.f, Select(), 1.5f);
		Pin(Root, BannerPanel, FVector2D(0.5f, 0.24f));
	}

	// ── 판 사이 아이템 바꾸기 ──
	{
		UVerticalBox* V = T->ConstructWidget<UVerticalBox>();
		V->AddChildToVerticalBox(MakeDynText([this]()
		{
			const AFPGTeamMatchDirector* D = Director();
			const int32 N = D ? D->GetStartItemCount() : 2;
			TArray<FText> Names;
			for (const FName& Id : Picks) { Names.Add(FPGItemVisuals::GetDisplayName(Id)); }
			return FText::Format(LOCTEXT("PickTitle", "다음 판 아이템 {0}개 — 지금: {1}"), FText::AsNumber(N),
				Names.Num() ? FText::Join(LOCTEXT("PickSep", " · "), Names) : LOCTEXT("PickNone", "없음"));
		}, Font(22.f, "Bold"), Ink()))->SetPadding(FMargin(0.f, 0.f, 0.f, 10.f));
		UUniformGridPanel* Grid = T->ConstructWidget<UUniformGridPanel>();
		Grid->SetSlotPadding(FMargin(4.f));
		TArray<FName> Pool;
		if (const UFPGDataRegistry* Reg = FPGItems::Registry(this)) { Pool = FPGTeamBattle::SelectableItems(*Reg); }
		for (int32 i = 0; i < Pool.Num(); ++i)
		{
			const FName Id = Pool[i];
			UTextBlock* Label = MakeText(T, FPGItemVisuals::GetDisplayName(Id), Font(18.f, "Medium"), Ink());
			Label->SetJustification(ETextJustify::Center);
			UWidget* B = MakeButton(Sized(T, Label, 150.f, 0.f), [this, Id]() { TogglePick(Id); },
				[this, Id]() { return Picks.Contains(Id); }, nullptr, EButtonKind::Normal, FMargin(8.f, 8.f));
			Grid->AddChildToUniformGrid(B, i / 5, i % 5);
		}
		V->AddChildToVerticalBox(Grid);
		V->AddChildToVerticalBox(MakeText(T, LOCTEXT("PickHint", "누르면 가장 먼저 고른 것과 바뀝니다. 판이 시작되면 바꿀 수 없습니다."), Font(18.f), InkSub()))
			->SetPadding(FMargin(0.f, 10.f, 0.f, 0.f));
		ItemPanel = MakeGlass(T, V, FMargin(28.f, 20.f), Select(), 16.f);
		Pin(Root, ItemPanel, FVector2D(0.5f, 0.86f), FVector2D(-110.f, 0.f));   // 오른쪽 아래 무장 칸(1번 슬롯)을 덮지 않게 왼쪽으로
	}

	// ── 내 역할 (D-40) — 왼쪽 위: 역할 이름 · 탐지 · 무장 ──
	{
		UVerticalBox* V = T->ConstructWidget<UVerticalBox>();
		UTextBlock* Name = MakeDynText([this]()
		{
			const FFPGTeamRoleRow* R = MyRole();
			return R ? FText::Format(LOCTEXT("MyRole", "{0} · {1}"), FText::FromString(R->Short), FText::FromString(R->Callsign)) : FText::GetEmpty();
		}, Font(24.f, "Bold"), Ink());
		V->AddChildToVerticalBox(Name);
		UTextBlock* Info = MakeDynText([this]()
		{
			const FFPGTeamRoleRow* R = MyRole();
			if (!R) { return FText::GetEmpty(); }
			FText Stealth = FText::GetEmpty();
			if (R->Stealth == TEXT("Full"))    { Stealth = LOCTEXT("StFull", " · 스텔스 (어떤 탐지에도 안 잡힘)"); }
			if (R->Stealth == TEXT("Partial")) { Stealth = LOCTEXT("StPart", " · 스텔스 (상대 정찰기·상대 거점 근처에선 잡힘)"); }
			const FText Weapon = R->RoleItem.IsNone() ? LOCTEXT("RoleGun", "기관총") : FText::Format(LOCTEXT("RoleWeapon", "{0} (역할 슬롯)"), FPGItemVisuals::GetDisplayName(R->RoleItem));
			return FText::Format(LOCTEXT("RoleInfo", "탐지 {0} km{1}\n무장 {2}{3}"), FText::AsNumber(FMath::RoundToInt(R->DetectRangeM / 1000.f)), Stealth, Weapon,
				R->CanCapture ? LOCTEXT("RoleCap", " · 상대 거점에 들어가면 승리") : FText::GetEmpty());
		}, Font(17.f), InkSub());
		V->AddChildToVerticalBox(Info);
		RolePanel = MakePlate(T, V, FMargin(16.f, 8.f), PlateDeep(), 10.f);
		TickHooks.Add([this, Name]()
		{
			const FFPGTeamRoleRow* R = MyRole();
			if (RolePanel) { RolePanel->SetVisibility(R ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed); }
			if (R && !R->Color.IsEmpty())
			{
				const FLinearColor C = Hex(*R->Color);
				Name->SetColorAndOpacity(C);
				RolePanel->SetBrush(RoundedBrush(PlateDeep(), 10.f, C * FLinearColor(1, 1, 1, 0.7f), 1.5f));
			}
		});
		Pin(Root, RolePanel, FVector2D(0.f, 0.f), FVector2D(48.f, 30.f));   // 왼쪽 위 — D-51: 왼쪽 가운데는 속도 테이프 자리, 팀전엔 코인 판이 없음
	}

	// ── 관전 ──
	{
		UVerticalBox* V = T->ConstructWidget<UVerticalBox>();
		UTextBlock* Spec = MakeDynText([this]()
		{
			const AFPGTeamMatchDirector* D = Director();
			const AFPGAircraftPawn* P = D ? D->GetSpectateTarget() : nullptr;
			const FString Name = P && P->Tags.Num() ? P->Tags[0].ToString() : FString(TEXT("-"));
			if (D && D->IsSpectator())
			{
				// 관전자 (D-62) — 누구를 보고 있는지 팀 이름과 함께
				const int32 i = D->GetSpectateIndex();
				const AFPGTeamMatchDirector::FMember* Mb = D->GetMembers().IsValidIndex(i) ? &D->GetMembers()[i] : nullptr;
				const FFPGTeamRoleRow* Role = nullptr;
				if (const UFPGDataRegistry* Reg = FPGItems::Registry(this); Reg && Mb && !Mb->RoleId.IsNone()) { Role = Reg->FindTeamRole(Mb->RoleId); }
				return FText::Format(LOCTEXT("Spectator", "관전 중 · {0} {1}{2}"), Mb ? D->GetTeamName(Mb->Team) : FText::GetEmpty(),
					FText::FromString(Mb ? Mb->Name : Name), Role ? FText::Format(LOCTEXT("SpecRole", " · {0}"), FText::FromString(Role->Short)) : FText::GetEmpty());
			}
			return FText::Format(LOCTEXT("Spectate", "격추됨 — 아군 {0} 관전 중 · 다음 판에 다시 출격합니다"), FText::FromString(Name));
		}, Font(22.f, "Bold"), Ink());
		Spec->SetJustification(ETextJustify::Center);
		V->AddChildToVerticalBox(Spec)->SetHorizontalAlignment(HAlign_Center);
		UTextBlock* Keys = MakeDynText([this]()
		{
			const AFPGTeamMatchDirector* D = Director();
			if (!D || !D->IsSpectator()) { return FText::GetEmpty(); }
			return FText::Format(LOCTEXT("SpecKeys", "← → 기체 바꾸기  ·  ↑ ↓ 상대 팀으로  ·  관전석 {0}/{1}"),
				FText::AsNumber(D->GetSpectatorCount()), FText::AsNumber(UFPGRoomSubsystem::MaxSpectators));
		}, Font(18.f), InkSub());
		Keys->SetJustification(ETextJustify::Center);
		V->AddChildToVerticalBox(Keys)->SetHorizontalAlignment(HAlign_Center);
		SpectatePanel = MakePlate(T, V, FMargin(24.f, 10.f), PlateDeep(), 12.f);
		SpectateBorder = Cast<UBorder>(SpectatePanel);
		SpectateKeys = Keys;
		Pin(Root, SpectatePanel, FVector2D(0.5f, 0.70f));
	}

	// ── 아군 시점 (D-63) — 오른쪽 가운데 작은 창(숫자 키로 연 아군 시점). 번호는 왼쪽 아군 현황(D-53) 칸에 ──
	{
		UVerticalBox* Col = T->ConstructWidget<UVerticalBox>();

		// 창: 제목 줄 + 렌더 타깃 그림 (+ 격추됨)
		UVerticalBox* FeedV = T->ConstructWidget<UVerticalBox>();
		UTextBlock* FeedTitle = MakeDynText([this]()
		{
			const AFPGTeamMatchDirector* D = Director();
			const AFPGAllyView* AV = AFPGAllyView::Get(GetWorld());
			if (!D || !AV || !AV->IsShowing()) { return FText::GetEmpty(); }
			const TArray<int32> Slots = D->GetAllySlots();
			const int32 Slot = AV->GetSlot();
			const AFPGTeamMatchDirector::FMember* Mb = Slots.IsValidIndex(Slot - 1) ? &D->GetMembers()[Slots[Slot - 1]] : nullptr;
			return FText::Format(LOCTEXT("AllyFeedTitle", "{0}  {1} 시점   ·   {0} 다시 누르면 닫기"),
				FText::AsNumber(Slot), FText::FromString(Mb ? AllyLabel(this, *Mb) : FString(TEXT("-"))));
		}, Font(17.f, "Bold"), Ink());
		FeedV->AddChildToVerticalBox(FeedTitle)->SetPadding(FMargin(2.f, 0.f, 2.f, 6.f));
		UOverlay* Ov = T->ConstructWidget<UOverlay>();
		AllyFeedImage = T->ConstructWidget<UImage>();
		AllyFeedImage->SetColorAndOpacity(FLinearColor::White);
		Ov->AddChildToOverlay(Sized(T, AllyFeedImage, AllyFeedW, AllyFeedH));
		UTextBlock* Down = MakeText(T, LOCTEXT("AllyDown", "격추됨"), Font(34.f, "Bold"), Hex(TEXT("FF6A5C")));
		Down->SetJustification(ETextJustify::Center);
		AllyDownText = MakePlate(T, Down, FMargin(22.f, 8.f), PlateDeep(), 10.f);
		if (UOverlaySlot* OS = Ov->AddChildToOverlay(AllyDownText)) { OS->SetHorizontalAlignment(HAlign_Center); OS->SetVerticalAlignment(VAlign_Center); }
		FeedV->AddChildToVerticalBox(Ov);
		AllyFeedPanel = MakePlate(T, FeedV, FMargin(10.f, 8.f, 10.f, 10.f), PlateDeep(), 12.f);
		Col->AddChildToVerticalBox(AllyFeedPanel)->SetHorizontalAlignment(HAlign_Right);

		AllyColumn = Col;
		// 오른쪽 가운데 — 위는 처치 알림, 아래 오른쪽은 속도계
		Pin(Root, AllyColumn, FVector2D(1.f, 0.5f), FVector2D(-32.f, -30.f));
	}
}

void UFPGTeamHudWidget::SyncAllyView(AFPGTeamMatchDirector* D)
{
	using EPhase = AFPGTeamMatchDirector::EPhase;
	const bool bShowColumn = D->GetPhase() == EPhase::Round && !D->IsSpectator() && D->GetAllySlots().Num() > 0
		&& D->GetMembers().IsValidIndex(D->GetPlayerIndex()) && D->GetMembers()[D->GetPlayerIndex()].bAlive;
	if (AllyColumn) { AllyColumn->SetVisibility(bShowColumn ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed); }
	if (!bShowColumn || !AllyFeedPanel) { return; }

	const AFPGAllyView* AV = AFPGAllyView::Get(GetWorld());
	const bool bFeed = AV && AV->IsShowing() && AV->GetRenderTarget();
	AllyFeedPanel->SetVisibility(bFeed ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	if (!bFeed) { return; }
	if (AllyFeedTexture != AV->GetRenderTarget())
	{
		AllyFeedTexture = AV->GetRenderTarget();
		FSlateBrush B;
		B.SetResourceObject(AllyFeedTexture);
		B.ImageSize = FVector2D(AllyFeedW, AllyFeedH);
		B.TintColor = FSlateColor(FLinearColor::White);
		AllyFeedImage->SetBrush(B);
	}
	if (AllyDownText) { AllyDownText->SetVisibility(AV->IsTargetDown() ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed); }
	// 창 테두리 = 우리 팀 색
	const FLinearColor C = D->GetTeamColor(D->GetPlayerTeam());
	if (!C.Equals(AllyEdge)) { AllyEdge = C; AllyFeedPanel->SetBrush(RoundedBrush(PlateDeep(), 12.f, C, 2.f)); }
}

void UFPGTeamHudWidget::TogglePick(FName ItemId)
{
	AFPGTeamMatchDirector* D = Director();
	if (!D) { return; }
	const int32 N = D->GetStartItemCount();
	if (Picks.Contains(ItemId)) { return; }   // 이미 든 것 — 다른 것을 누르면 가장 오래된 것과 바뀜
	TArray<FName> Next = Picks;
	if (Next.Num() >= N) { Next.RemoveAt(0); }
	Next.Add(ItemId);
	if (Next.Num() < N || D->RequestSetItems(D->GetPlayerIndex(), Next)) { Picks = Next; }
}

void UFPGTeamHudWidget::SyncIntermission(AFPGTeamMatchDirector* D)
{
	const bool bInter = D->GetPhase() == AFPGTeamMatchDirector::EPhase::Intermission;
	const bool bWant = bInter && !D->GetSeries().IsOver() && D->GetMembers().IsValidIndex(D->GetPlayerIndex());
	if (bWant && PickRound != D->GetSeries().RoundsPlayed)
	{
		PickRound = D->GetSeries().RoundsPlayed;
		Picks = D->GetMembers()[D->GetPlayerIndex()].Items;
	}
	if (bWant == bPicking) { return; }
	bPicking = bWant;
	// 판 사이에만 마우스로 고를 수 있게 — 판이 시작되면 비행 조작으로 돌려 놓음
	if (APlayerController* PC = GetOwningPlayer())
	{
		if (bPicking)
		{
			FInputModeGameAndUI Mode;
			Mode.SetHideCursorDuringCapture(false);
			Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
			PC->SetInputMode(Mode);
			PC->SetShowMouseCursor(true);
		}
		else
		{
			PC->SetInputMode(FInputModeGameOnly());
			PC->SetShowMouseCursor(false);
		}
	}
}

namespace
{
	/** 참가자 → 역할 마크 상태 (D-70). bFriend = 우리 편 또는 관전 — 충전·스텔스까지 압니다. */
	FFPGRoleMarkState RoleState(const AFPGTeamMatchDirector::FMember& Mb, bool bFriend)
	{
		FFPGRoleMarkState St;
		St.Role = FPGRoleMarks::FromId(Mb.RoleId);
		St.bDead = !Mb.bAlive;
		if (!bFriend || St.bDead) { return St; }
		St.bStealth = Mb.Stealth > 0;
		const AFPGAircraftPawn* P = Mb.Pawn.Get();
		const UFPGLoadoutComponent* L = P ? P->GetLoadout() : nullptr;
		if (L && !Mb.RoleItem.IsNone())
		{
			const float Now = P->GetWorld()->GetTimeSeconds();
			for (const FFPGSlotState& S : L->GetSlots())
			{
				if (S.ItemId == Mb.RoleItem && S.CooldownTotal > 0.f && S.CooldownUntil > Now) { St.Recharge = FMath::Clamp(1.f - (S.CooldownUntil - Now) / S.CooldownTotal, 0.f, 1.f); }
			}
		}
		return St;
	}
}

void UFPGTeamHudWidget::FeedMinimap(AFPGTeamMatchDirector* D)
{
	APlayerController* PC = GetOwningPlayer();
	AFPGHUD* Hud = PC ? Cast<AFPGHUD>(PC->GetHUD()) : nullptr;
	UFPGHudWidget* HudW = Hud ? Hud->GetHudWidget() : nullptr;
	if (!HudW) { return; }
	if (D->IsSpectator()) { FeedSpectatorMinimap(D, HudW); return; }
	const int32 MyTeam = D->GetPlayerTeam();
	const AActor* Viewed = D->GetSpectateTarget();
	if (!Viewed && D->GetMembers().IsValidIndex(D->GetPlayerIndex())) { Viewed = D->GetMembers()[D->GetPlayerIndex()].Pawn.Get(); }
	if (!Viewed) { return; }

	// 역할이 있으면 시안 색 (아군 네온 · 적 빨강, D-70), 없으면 예전 팀 색
	const bool bRoles = D->HasRoles();
	const FLinearColor AllyCol = bRoles ? FPGRoleMarks::AllyColor() : D->GetTeamColor(MyTeam);
	TArray<FFPGMinimapMark> Marks;
	for (const AFPGTeamMatchDirector::FMember& Mb : D->GetMembers())
	{
		const AFPGAircraftPawn* P = Mb.Pawn.Get();
		// 격추된 아군은 판이 끝날 때까지 마지막 자리에 회색으로 (D-70)
		if ((!P && Mb.bAlive) || (!Mb.bAlive && !bRoles) || Mb.Team != MyTeam || (P && P == Viewed)) { continue; }
		FFPGMinimapMark& K = Marks.AddDefaulted_GetRef();
		if (!Mb.bAlive)
		{
			K.World = Mb.LastLocation;
			K.Role = RoleState(Mb, true);
			K.Color = FPGRoleMarks::DeadColor();
			continue;
		}
		K.Kind = FFPGMinimapMark::EKind::Ally;
		K.World = P->GetActorLocation();
		K.YawDeg = P->GetActorRotation().Yaw;
		K.Color = AllyCol;
		if (bRoles) { K.Role = RoleState(Mb, true); }
		K.Label = Mb.Name;   // 미니맵은 앞글자만, 전체 지도(M)는 이름 전체 (D-50)
		K.Actor = const_cast<AFPGAircraftPawn*>(P);
	}
	// 탐지된 적 (D-40) — 우리 팀 레이더(역할 탐지 반경·스텔스)에 잡힌 적만
	if (D->HasRoles())
	{
		const TArray<AFPGTeamMatchDirector::FMember>& Ms = D->GetMembers();
		for (int32 i = 0; i < Ms.Num(); ++i)
		{
			const AFPGAircraftPawn* P = Ms[i].Pawn.Get();
			if (Ms[i].Team == MyTeam) { continue; }
			if (!Ms[i].bAlive)
			{
				// 격추된 적 — 격추 직전에 지도에 떠 있던 적만 (안 보이던 적의 격추 자리는 알려 주지 않음)
				if (!SeenEnemies.Contains(i)) { continue; }
				FFPGMinimapMark& K = Marks.AddDefaulted_GetRef();
				K.Kind = FFPGMinimapMark::EKind::Enemy;
				K.World = Ms[i].LastLocation;
				K.Role = RoleState(Ms[i], false);
				if (!SeenEnemies[i]) { K.Role.Role = EFPGMarkRole::Unknown; }
				K.Color = FPGRoleMarks::DeadColor();
				continue;
			}
			SeenEnemies.Remove(i);
			if (!P || !D->IsMemberVisibleTo(MyTeam, i)) { continue; }
			SeenEnemies.Add(i, D->IsMemberIdentifiedBy(MyTeam, i));
			FFPGMinimapMark& K = Marks.AddDefaulted_GetRef();
			K.Kind = FFPGMinimapMark::EKind::Enemy;
			K.World = P->GetActorLocation();
			K.YawDeg = P->GetActorRotation().Yaw;
			K.Color = FPGRoleMarks::EnemyColor();
			K.Role = RoleState(Ms[i], false);
			if (!D->IsMemberIdentifiedBy(MyTeam, i)) { K.Role.Role = EFPGMarkRole::Unknown; }
			K.Role.bHeading = D->IsMemberInSightOf(MyTeam, i);
			K.Role.bRevealed = Ms[i].Stealth == 1 && D->IsMemberIdentifiedBy(MyTeam, i);
			K.bClampToEdge = true;
			K.Actor = const_cast<AFPGAircraftPawn*>(P);
		}
	}
	for (int32 Team = 0; Team < FPGTeamBattle::NumTeams; ++Team)
	{
		FVector C; double R; FString Label;
		if (!D->GetBase(Team, C, R, Label)) { continue; }
		FFPGMinimapMark& K = Marks.AddDefaulted_GetRef();
		K.Kind = Team == MyTeam ? FFPGMinimapMark::EKind::Base : FFPGMinimapMark::EKind::TargetBase;
		K.World = C;
		K.Color = !bRoles ? D->GetTeamColor(Team) : (Team == MyTeam ? AllyCol : FPGRoleMarks::EnemyColor());
		K.Label = Team == MyTeam ? FString(TEXT("우리 거점")) : FString(TEXT("목표"));
		K.bClampToEdge = true;
	}
	FFPGRoleMarkState SelfRole;
	if (bRoles) { for (const AFPGTeamMatchDirector::FMember& Mb : D->GetMembers()) { if (Mb.Pawn.Get() == Viewed) { SelfRole = RoleState(Mb, true); SelfRole.bDead = false; } } }
	HudW->SetMinimapMarks(MoveTemp(Marks), Viewed->GetActorLocation(), 4000.f, AllyCol, SelfRole);

	// 왼쪽 아군 현황 (D-53) — 나를 뺀 우리 팀, 역할 약칭·색 (역할이 없으면 이름 앞글자·팀 색)
	const UFPGDataRegistry* Reg = FPGItems::Registry(this);
	const AFPGAircraftPawn* MyPawn = D->GetMembers().IsValidIndex(D->GetPlayerIndex()) ? D->GetMembers()[D->GetPlayerIndex()].Pawn.Get() : nullptr;
	const FVector From = Viewed->GetActorLocation();
	TArray<FFPGHudMate> Mates;
	// 아군 시점 번호(D-63) — 칸 순서 = 숫자 키 1~4 (GetAllySlots 와 같은 순서). 작은 창으로 보는 아군도 테두리 강조
	const int32 ViewedSlot = D->GetViewedAllySlot();
	int32 SlotNo = 0;
	for (int32 i = 0; i < D->GetMembers().Num(); ++i)
	{
		const AFPGTeamMatchDirector::FMember& Mb = D->GetMembers()[i];
		if (Mb.Team != MyTeam || i == D->GetPlayerIndex()) { continue; }
		++SlotNo;
		FFPGHudMate& Mt = Mates.AddDefaulted_GetRef();
		Mt.Name = Mb.Name;
		Mt.ViewKey = SlotNo <= 4 ? SlotNo : 0;
		Mt.BadgeColor = D->GetTeamColor(MyTeam);
		Mt.Badge = Mb.Name.Left(1);
		if (const FFPGTeamRoleRow* Role = (Reg && !Mb.RoleId.IsNone()) ? Reg->FindTeamRole(Mb.RoleId) : nullptr)
		{
			if (!Role->Short.IsEmpty()) { Mt.Badge = Role->Short; }
			if (!Role->Color.IsEmpty()) { Mt.BadgeColor = Hex(*Role->Color); }
		}
		Mt.bAlive = Mb.bAlive;
		Mt.bFocus = (Mb.Pawn.Get() == Viewed && Viewed != MyPawn) || (ViewedSlot == SlotNo && Mb.bAlive);
		if (Mb.bAlive) { UFPGHudWidget::FillMateFromPawn(Mt, Mb.Pawn.Get(), From); }
		if (Mt.bFocus) { Mt.DistanceM = -1.f; }
	}
	HudW->SetTeamRoster(MoveTemp(Mates));
}

void UFPGTeamHudWidget::FeedSpectatorMinimap(AFPGTeamMatchDirector* D, UFPGHudWidget* HudW)
{
	// 관전 지도 (D-62, 사용자 요구 2026-12-07) — 아군/적 대신 레드/블루 팀 색.
	//   두 팀 모두 같은 표식(채운 삼각형 + 콜사인 앞글자), 스텔스 기체도 그대로 보임(숨김은 선수 지도에만),
	//   거점 둘 다 같은 고리, 관전 대상이 지도 가운데(화살표 = 그 팀 색).
	AFPGAircraftPawn* Viewed = D->GetSpectateTarget();
	HudW->SetViewPawnOverride(Viewed);
	if (!Viewed) { return; }
	const int32 ViewedIdx = D->GetSpectateIndex();
	const int32 ViewedTeam = D->GetMembers().IsValidIndex(ViewedIdx) ? D->GetMembers()[ViewedIdx].Team : 0;

	FFPGRoleMarkState SelfRole;
	if (D->HasRoles() && D->GetMembers().IsValidIndex(ViewedIdx)) { SelfRole = RoleState(D->GetMembers()[ViewedIdx], true); SelfRole.bDead = false; }
	TArray<FFPGMinimapMark> Marks;
	for (const AFPGTeamMatchDirector::FMember& Mb : D->GetMembers())
	{
		const AFPGAircraftPawn* P = Mb.Pawn.Get();
		if ((!P && Mb.bAlive) || (!Mb.bAlive && !D->HasRoles()) || (P && P == Viewed)) { continue; }
		FFPGMinimapMark& K = Marks.AddDefaulted_GetRef();
		if (D->HasRoles()) { K.Role = RoleState(Mb, true); }
		if (!Mb.bAlive) { K.World = Mb.LastLocation; K.Color = FPGRoleMarks::DeadColor(); continue; }
		K.Kind = FFPGMinimapMark::EKind::Ally;   // 채운 표식 — 관전자에게는 적이 없음
		K.World = P->GetActorLocation();
		K.YawDeg = P->GetActorRotation().Yaw;
		K.Color = D->GetTeamColor(Mb.Team);
		K.Label = Mb.Name;                        // 미니맵은 앞글자만, 전체 지도(M)는 이름 전체 (D-50)
		K.Actor = const_cast<AFPGAircraftPawn*>(P);
		K.bClampToEdge = true;                    // 멀리 있는 기체도 테두리에 방향 표시
	}
	for (int32 Team = 0; Team < FPGTeamBattle::NumTeams; ++Team)
	{
		FVector C; double R; FString Label;
		if (!D->GetBase(Team, C, R, Label)) { continue; }
		FFPGMinimapMark& K = Marks.AddDefaulted_GetRef();
		K.Kind = FFPGMinimapMark::EKind::Base;
		K.World = C;
		K.Color = D->GetTeamColor(Team);
		K.Label = D->GetTeamName(Team).ToString();
		K.bClampToEdge = true;
	}
	HudW->SetMinimapMarks(MoveTemp(Marks), Viewed->GetActorLocation(), 4000.f, D->GetTeamColor(ViewedTeam), SelfRole);

	// 왼쪽 현황 (D-53) — 관전자는 보고 있는 기체의 팀 5칸, 보고 있는 칸 강조
	const UFPGDataRegistry* Reg = FPGItems::Registry(this);
	const FVector From = Viewed->GetActorLocation();
	TArray<FFPGHudMate> Mates;
	for (const AFPGTeamMatchDirector::FMember& Mb : D->GetMembers())
	{
		if (Mb.Team != ViewedTeam) { continue; }
		FFPGHudMate& Mt = Mates.AddDefaulted_GetRef();
		Mt.Name = Mb.Name;
		Mt.BadgeColor = D->GetTeamColor(ViewedTeam);
		Mt.Badge = Mb.Name.Left(1);
		if (const FFPGTeamRoleRow* Role = (Reg && !Mb.RoleId.IsNone()) ? Reg->FindTeamRole(Mb.RoleId) : nullptr)
		{
			if (!Role->Short.IsEmpty()) { Mt.Badge = Role->Short; }
			if (!Role->Color.IsEmpty()) { Mt.BadgeColor = Hex(*Role->Color); }
		}
		Mt.bAlive = Mb.bAlive;
		Mt.bFocus = Mb.Pawn.Get() == Viewed;
		if (Mb.bAlive) { UFPGHudWidget::FillMateFromPawn(Mt, Mb.Pawn.Get(), From); }
		if (Mt.bFocus) { Mt.DistanceM = -1.f; }
	}
	HudW->SetTeamRoster(MoveTemp(Mates), D->GetTeamName(ViewedTeam).ToString());   // 머리글 "BLUE 5/5" (관전자에게 아군은 없음)
}

void UFPGTeamHudWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	AFPGTeamMatchDirector* D = Director();
	if (!D) { return; }
	using EPhase = AFPGTeamMatchDirector::EPhase;
	const EPhase Ph = D->GetPhase();
	const bool bCeremony = Ph == EPhase::Ceremony || Ph == EPhase::Finished;
	SetVisibility(bCeremony ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible);
	if (bCeremony)
	{
		if (bPicking) { bPicking = false; if (APlayerController* PC = GetOwningPlayer()) { PC->SetInputMode(FInputModeGameOnly()); PC->SetShowMouseCursor(false); } }
		return;
	}
	SyncIntermission(D);
	if (BannerPanel) { BannerPanel->SetVisibility(Ph == EPhase::Intermission ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed); }
	if (ItemPanel) { ItemPanel->SetVisibility(bPicking ? ESlateVisibility::Visible : ESlateVisibility::Collapsed); }
	const bool bDead = D->GetMembers().IsValidIndex(D->GetPlayerIndex()) && !D->GetMembers()[D->GetPlayerIndex()].bAlive && D->GetSpectateTarget();
	// 관전자는 판 사이에도 표시 (판 결과 배너와 겹치지 않는 아래쪽)
	const bool bSpectator = D->IsSpectator() && D->GetSpectateTarget();
	if (SpectatePanel) { SpectatePanel->SetVisibility((bDead && Ph == EPhase::Round) || bSpectator ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed); }
	if (SpectateKeys) { SpectateKeys->SetVisibility(bSpectator ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed); }
	if (SpectateBorder && bSpectator)
	{
		// 테두리 = 보고 있는 기체의 팀 색
		const int32 i = D->GetSpectateIndex();
		const int32 Team = D->GetMembers().IsValidIndex(i) ? D->GetMembers()[i].Team : 0;
		const FLinearColor C = D->GetTeamColor(Team);
		if (!C.Equals(SpectateEdge)) { SpectateEdge = C; SpectateBorder->SetBrush(RoundedBrush(PlateDeep(), 12.f, C, 2.f)); }
	}
	FeedMinimap(D);
	SyncAllyView(D);
	for (TFunction<void()>& F : TickHooks) { F(); }
}

const FFPGTeamRoleRow* UFPGTeamHudWidget::MyRole() const
{
	const AFPGTeamMatchDirector* D = Director();
	if (!D || !D->GetMembers().IsValidIndex(D->GetPlayerIndex())) { return nullptr; }
	const FName Id = D->GetMembers()[D->GetPlayerIndex()].RoleId;
	const UFPGDataRegistry* Reg = FPGItems::Registry(this);
	return (Reg && !Id.IsNone()) ? Reg->FindTeamRole(Id) : nullptr;
}

// ─────────────────────────────────────────────────────────────
// 결과 — 요약 · 스탯보기
// ─────────────────────────────────────────────────────────────

void UFPGTeamResultsWidget::BuildTree()
{
	bTest = FParse::Param(FCommandLine::Get(), TEXT("FPGTeamTest"));
	UWidgetTree* T = WidgetTree;
	UCanvasPanel* Root = T->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("TeamResultsRoot"));
	T->RootWidget = Root;
	FillSlot(Root, MakeScrim(T, Hex(TEXT("030914"), 0.66f)));

	AFPGTeamMatchDirector* D = AFPGTeamMatchDirector::Get(GetWorld());
	Pages = T->ConstructWidget<UWidgetSwitcher>();
	if (D)
	{
		Pages->AddChild(BuildSummary(D));
		Pages->AddChild(BuildStats(D));
	}
	Pin(Root, Sized(T, MakeGlass(T, Pages, FMargin(44.f, 32.f), Select(), 20.f), 1400.f, 0.f), FVector2D(0.5f, 0.5f));
}

UWidget* UFPGTeamResultsWidget::BuildSummary(AFPGTeamMatchDirector* D)
{
	UWidgetTree* T = WidgetTree;
	UVerticalBox* V = T->ConstructWidget<UVerticalBox>();
	const int32 W = D->GetMatchWinner();
	const int32 Mine = D->GetPlayerTeam();
	const bool bWin = W == Mine;
	const bool bSpec = D->IsSpectator();
	const FPGTeamBattle::FSeries& S = D->GetSeries();

	// 머리 — 관전자는 승패 대신 이긴 팀 (D-62)
	{
		UHorizontalBox* H = T->ConstructWidget<UHorizontalBox>();
		const FText Head = W < 0 ? LOCTEXT("Draw", "무승부")
			: bSpec ? FText::Format(LOCTEXT("SpecWin", "{0} 승리"), D->GetTeamName(W))
			: (bWin ? LOCTEXT("Win", "승리!") : LOCTEXT("Lose", "패배"));
		const FLinearColor HeadCol = W < 0 ? Ink() : bSpec ? D->GetTeamColor(W) : (bWin ? Select() : InkSub());
		H->AddChildToHorizontalBox(MakeText(T, Head, Font(64.f, "Bold"), HeadCol))->SetVerticalAlignment(VAlign_Bottom);
		UVerticalBox* Side = T->ConstructWidget<UVerticalBox>();
		Side->AddChildToVerticalBox(MakeText(T, FText::Format(LOCTEXT("Score", "{0} {1} : {2} {3}"), D->GetTeamName(0), FText::AsNumber(S.Wins[0]),
			FText::AsNumber(S.Wins[1]), D->GetTeamName(1)), Numeric(40.f), Ink()));
		const UFPGMatchFlowSubsystem* Flow = UFPGMatchFlowSubsystem::Get(this);
		const FFPGMatchResult Empty;
		const FFPGMatchResult& R = Flow ? Flow->GetResult() : Empty;
		Side->AddChildToVerticalBox(MakeText(T, FText::Format(LOCTEXT("Sub", "{4}:{4} 팀전 · {0} · 치른 판 {1} (무승부 재대결 {2}) · {3}"),
			MapName(R.MapId), FText::AsNumber(S.RoundsPlayed), FText::AsNumber(S.Draws), Clock(R.DurationSec), FText::AsNumber(D->GetTeamSize())), Font(20.f, "Medium"), InkSub()));
		H->AddChildToHorizontalBox(Side)->SetPadding(FMargin(28.f, 0.f, 0.f, 8.f));
		V->AddChildToVerticalBox(H)->SetPadding(FMargin(0.f, 0.f, 0.f, 14.f));
	}

	// MVP
	const int32 Mvp = D->GetMvpIndex();
	if (D->GetMembers().IsValidIndex(Mvp))
	{
		const AFPGTeamMatchDirector::FMember& M = D->GetMembers()[Mvp];
		V->AddChildToVerticalBox(MakePlate(T, MakeText(T, FText::Format(LOCTEXT("Mvp", "MVP  {0} · {1} · {2}   처치 {3} · 도움 {4} · 골인 {5}"),
			FText::FromString(M.Name), PilotCallsign(this, M.PilotId), AircraftName(M.AircraftId), FText::AsNumber(M.Stats.Kills),
			FText::AsNumber(M.Stats.Assists), FText::AsNumber(M.Stats.Captures)), Font(22.f, "Bold"), Select()),
			FMargin(18.f, 10.f), Hex(TEXT("FFC23D"), 0.12f), 10.f, Select(), 1.5f))->SetPadding(FMargin(0.f, 0.f, 0.f, 14.f));
	}

	// 팀별 전적표 (D-73) — 팀마다 머리줄(처치/격추당함/도움 합 · 피해 합) + 한 사람 한 줄:
	//   역할 · 조종사(이름 · 콜사인 · 기체) · 처치/격추당함/도움 · KDA · 피해(막대) · 골인 · 최고 연속 격추
	//   경기 중 스코어보드(Tab, UFPGCombatFeedWidget)와 같은 값·같은 순서(K / D / A).
	{
		const UFPGDataRegistry* Reg = FPGItems::Registry(this);
		const UFPGMatchStats* MS = UFPGMatchStats::Get(this);
		float MaxDmg = 1.f;
		for (const AFPGTeamMatchDirector::FMember& M : D->GetMembers()) { MaxDmg = FMath::Max(MaxDmg, M.Stats.Damage); }

		auto NumText = [&](const FText& Text, const FSlateFontInfo& F, const FLinearColor& C, ETextJustify::Type J)
		{
			UTextBlock* B = MakeText(T, Text, F, C);
			B->SetJustification(J);
			return B;
		};
		auto AddCell = [](UHorizontalBox* H, UWidget* Wd)
		{
			UHorizontalBoxSlot* Sl = H->AddChildToHorizontalBox(Wd);
			Sl->SetVerticalAlignment(VAlign_Center);
			return Sl;
		};
		auto FillGap = [&](UHorizontalBox* H) { AddCell(H, T->ConstructWidget<USpacer>())->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); };
		/** 처치(흰) / 격추당함(빨강) / 도움(민트) — 가운데 맞춤 */
		auto KdaBox = [&](int32 K, int32 Dd, int32 A)
		{
			UHorizontalBox* H = T->ConstructWidget<UHorizontalBox>();
			FillGap(H);
			AddCell(H, MakeText(T, FText::AsNumber(K), Font(22.f, "Bold"), Ink()));
			AddCell(H, MakeText(T, FText::FromString(TEXT(" / ")), Font(20.f), InkSub()));
			AddCell(H, MakeText(T, FText::AsNumber(Dd), Font(22.f, "Bold"), Hex(TEXT("FF6A5C"))));
			AddCell(H, MakeText(T, FText::FromString(TEXT(" / ")), Font(20.f), InkSub()));
			AddCell(H, MakeText(T, FText::AsNumber(A), Font(22.f, "Bold"), HpHealthy()));
			FillGap(H);
			return H;
		};
		// 열 너비 (px) — 역할 · K/D/A · KDA · 피해 · 골인 · 연속
		constexpr float WRole = 96.f, WKda = 170.f, WRatio = 110.f, WDmg = 230.f, WCap = 70.f, WBadge = 100.f;

		// 열 이름 (한 번)
		{
			UHorizontalBox* H = T->ConstructWidget<UHorizontalBox>();
			AddCell(H, Sized(T, MakeText(T, LOCTEXT("C_Role", "역할"), Font(18.f), InkSub()), WRole, 0.f));
			AddCell(H, MakeText(T, LOCTEXT("C_Pilot", "조종사 · 콜사인 · 기체"), Font(18.f), InkSub()))->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			AddCell(H, Sized(T, NumText(LOCTEXT("C_KDA", "K / D / A"), Font(18.f), InkSub(), ETextJustify::Center), WKda + 30.f, 0.f));
			AddCell(H, Sized(T, NumText(LOCTEXT("C_Ratio", "KDA"), Font(18.f), InkSub(), ETextJustify::Center), WRatio - 30.f, 0.f));
			AddCell(H, Sized(T, NumText(LOCTEXT("C_Dmg", "피해"), Font(18.f), InkSub(), ETextJustify::Right), WDmg, 0.f));
			AddCell(H, Sized(T, NumText(LOCTEXT("C_Cap", "골인"), Font(18.f), InkSub(), ETextJustify::Center), WCap, 0.f));
			AddCell(H, Sized(T, NumText(LOCTEXT("C_Badge", "최고 연속"), Font(18.f), InkSub(), ETextJustify::Center), WBadge, 0.f));
			V->AddChildToVerticalBox(H)->SetPadding(FMargin(14.f, 0.f, 14.f, 4.f));
		}

		// 내 편 먼저 (관전자는 이긴 편 먼저)
		const int32 First = bSpec ? FMath::Max(W, 0) : Mine;
		for (const int32 Team : { First, 1 - First })
		{
			const FLinearColor C = D->GetTeamColor(Team);
			int32 SK = 0, SD = 0, SA = 0; float SDmg = 0.f;
			for (const AFPGTeamMatchDirector::FMember& M : D->GetMembers())
			{
				if (M.Team == Team) { SK += M.Stats.Kills; SD += M.Stats.Deaths; SA += M.Stats.Assists; SDmg += M.Stats.Damage; }
			}
			// 머리줄 — 팀 색 띠 · 이름 · 승리 · 합계
			{
				UHorizontalBox* H = T->ConstructWidget<UHorizontalBox>();
				UImage* Bar = T->ConstructWidget<UImage>();
				Bar->SetBrush(RoundedBrush(C, 2.f));
				AddCell(H, Sized(T, Bar, 6.f, 30.f))->SetPadding(FMargin(0.f, 0.f, 12.f, 0.f));
				AddCell(H, MakeText(T, FText::Format(LOCTEXT("TeamHead", "{0}{1}"), D->GetTeamName(Team),
					Team == W ? LOCTEXT("TeamWon", "  · 승리") : FText::GetEmpty()), Font(26.f, "Bold"), C));
				FillGap(H);
				AddCell(H, MakeText(T, FText::Format(LOCTEXT("TeamSum", "처치 {0}  ·  격추당함 {1}  ·  도움 {2}  ·  피해 {3}"), FText::AsNumber(SK), FText::AsNumber(SD),
					FText::AsNumber(SA), FText::AsNumber(FMath::RoundToInt(SDmg))), Font(20.f, "Medium"), InkSub()));
				V->AddChildToVerticalBox(H)->SetPadding(FMargin(0.f, 8.f, 0.f, 6.f));
			}
			for (int32 i = 0; i < D->GetMembers().Num(); ++i)
			{
				const AFPGTeamMatchDirector::FMember& M = D->GetMembers()[i];
				if (M.Team != Team) { continue; }
				UHorizontalBox* Row = T->ConstructWidget<UHorizontalBox>();
				// 역할 칩
				const FFPGTeamRoleRow* Role = (Reg && !M.RoleId.IsNone()) ? Reg->FindTeamRole(M.RoleId) : nullptr;
				{
					const FLinearColor RC = Role && !Role->Color.IsEmpty() ? Hex(*Role->Color) : InkSub();
					UTextBlock* RT = MakeText(T, Role ? FText::FromString(Role->Short) : FText::FromString(TEXT("—")), Font(20.f, "Bold"), RC);
					RT->SetJustification(ETextJustify::Center);
					AddCell(Row, Sized(T, MakePlate(T, RT, FMargin(6.f, 2.f), FLinearColor(RC.R, RC.G, RC.B, 0.14f), 6.f, FLinearColor(RC.R, RC.G, RC.B, 0.6f), 1.f), WRole - 14.f, 0.f))
						->SetPadding(FMargin(0.f, 0.f, 14.f, 0.f));
				}
				// 조종사 — 이름 (굵게) · 콜사인 · 기체 · MVP
				{
					UHorizontalBox* NB = T->ConstructWidget<UHorizontalBox>();
					AddCell(NB, MakeText(T, FText::FromString(M.Name), Font(22.f, "Bold"), M.bPlayer ? Select() : Ink()));
					AddCell(NB, MakeText(T, FText::Format(LOCTEXT("PilotAir", "   {0} · {1}"), PilotCallsign(this, M.PilotId), AircraftName(M.AircraftId)), Font(20.f), InkSub()));
					if (i == Mvp)
					{
						AddCell(NB, MakePlate(T, MakeText(T, LOCTEXT("MvpTag", "MVP"), Font(18.f, "Bold"), Hex(TEXT("061222"))), FMargin(8.f, 0.f), Select(), 4.f))
							->SetPadding(FMargin(12.f, 0.f, 0.f, 0.f));
					}
					AddCell(Row, NB)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
				}
				AddCell(Row, Sized(T, KdaBox(M.Stats.Kills, M.Stats.Deaths, M.Stats.Assists), WKda, 0.f))->SetPadding(FMargin(15.f, 0.f));
				{
					FNumberFormattingOptions O; O.MinimumFractionalDigits = 1; O.MaximumFractionalDigits = 1;
					AddCell(Row, Sized(T, NumText(FText::Format(LOCTEXT("Ratio", "{0}"), FText::AsNumber(FPGKillTally::KdaRatio(M.Stats.Kills, M.Stats.Deaths, M.Stats.Assists), &O)),
						Font(20.f, "Medium"), InkSub(), ETextJustify::Center), WRatio - 30.f, 0.f));
				}
				// 피해 — 숫자 + 막대 (전체 최고 대비)
				{
					UVerticalBox* DB = T->ConstructWidget<UVerticalBox>();
					DB->AddChildToVerticalBox(NumText(FText::AsNumber(FMath::RoundToInt(M.Stats.Damage)), Font(20.f, "Bold"), Ink(), ETextJustify::Right));
					const float Frac = M.Stats.Damage / MaxDmg;
					DB->AddChildToVerticalBox(MakeDynBar([Frac]() { return Frac; }, Hex(TEXT("FF8A1F")), 5.f))->SetPadding(FMargin(60.f, 3.f, 0.f, 0.f));
					AddCell(Row, Sized(T, DB, WDmg, 0.f));
				}
				AddCell(Row, Sized(T, NumText(FText::AsNumber(M.Stats.Captures), Font(20.f, "Bold"), M.Stats.Captures > 0 ? Select() : Ink(), ETextJustify::Center), WCap, 0.f));
				{
					const FText Badge = MS ? FPGKillTally::BadgeName(MS->GetTally(M.Pawn.Get()).BestMulti) : FText::GetEmpty();
					AddCell(Row, Sized(T, NumText(Badge.IsEmpty() ? FText::FromString(TEXT("—")) : Badge, Font(20.f, "Bold"), Badge.IsEmpty() ? InkSub() : Select(), ETextJustify::Center), WBadge, 0.f));
				}
				V->AddChildToVerticalBox(MakePlate(T, Row, FMargin(14.f, 5.f), M.bPlayer ? Hex(TEXT("FFC23D"), 0.12f) : FLinearColor(C.R, C.G, C.B, 0.12f), 8.f,
					M.bPlayer ? Select() : Hex(TEXT("FFFFFF"), 0.08f)))->SetPadding(FMargin(0.f, 0.f, 0.f, 4.f));
			}
		}
		V->AddChildToVerticalBox(MakeText(T, LOCTEXT("KdaLegend", "K 처치 · D 격추당함 · A 도움   ·   KDA = (처치 + 도움) ÷ 격추당함   ·   피해 = 상대에게 준 피해"), Font(16.f), InkSub()))
			->SetHorizontalAlignment(HAlign_Right);
	}

	// 보상
	{
		const UFPGMatchFlowSubsystem* Flow = UFPGMatchFlowSubsystem::Get(this);
		const bool bReward = Flow && Flow->GetResult().bHasRewards;
		const FText Line = bReward
			? FText::Format(LOCTEXT("Reward", "+{0} XP   ·   +{1} Sky Coin"), FText::AsNumber(Flow->GetResult().Rewards.TotalXp), FText::AsNumber(Flow->GetResult().Rewards.SkyCoin))
			: LOCTEXT("NoReward", "자동 테스트 경기 — 보상을 지급하지 않습니다.");
		V->AddChildToVerticalBox(MakeText(T, Line, bReward ? Numeric(30.f) : Font(20.f), bReward ? Boost() : InkSub()))->SetPadding(FMargin(0.f, 16.f, 0.f, 0.f));
	}

	// 버튼 — 종료하기 · 스탯보기
	{
		UHorizontalBox* H = T->ConstructWidget<UHorizontalBox>();
		H->AddChildToHorizontalBox(T->ConstructWidget<USpacer>())->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		H->AddChildToHorizontalBox(MakeTextButton(LOCTEXT("Quit", "종료하기"), [this]() { GoBack(); }, EButtonKind::Normal, 28.f));
		H->AddChildToHorizontalBox(MakeTextButton(LOCTEXT("Stats", "스탯보기"), [this]() { if (Pages) { Pages->SetActiveWidgetIndex(1); } }, EButtonKind::Primary, 28.f))
			->SetPadding(FMargin(14.f, 0.f, 0.f, 0.f));
		V->AddChildToVerticalBox(H)->SetPadding(FMargin(0.f, 22.f, 0.f, 0.f));
	}
	return V;
}

UWidget* UFPGTeamResultsWidget::BuildStats(AFPGTeamMatchDirector* D)
{
	using namespace FPGTeamBattle;
	UWidgetTree* T = WidgetTree;
	UVerticalBox* V = T->ConstructWidget<UVerticalBox>();
	const TArray<AFPGTeamMatchDirector::FMember>& Ms = D->GetMembers();
	const int32 NStat = int32(EStat::Count);

	V->AddChildToVerticalBox(MakeText(T, LOCTEXT("StatsTitle", "경기 스탯 분석"), Font(40.f, "Bold"), Ink()));
	V->AddChildToVerticalBox(MakeText(T, FText::Format(LOCTEXT("StatsSub", "{0}판 동안 쌓은 기록 — 항목 1위는 금색"), FText::AsNumber(D->GetSeries().RoundsPlayed)), Font(20.f), InkSub()))->SetPadding(FMargin(0.f, 0.f, 0.f, 14.f));

	// 전체 표
	{
		UVerticalBox* Table = T->ConstructWidget<UVerticalBox>();
		auto Cell = [&](UHorizontalBox* H, const FText& Text, float Width, const FLinearColor& Color, const char* Weight = "Medium")
		{
			UTextBlock* C = MakeText(T, Text, Font(20.f, Weight), Color);
			if (Width > 0.f) { C->SetJustification(ETextJustify::Right); H->AddChildToHorizontalBox(Sized(T, C, Width, 0.f)); }
			else { H->AddChildToHorizontalBox(C)->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); }
		};
		UHorizontalBox* Head = T->ConstructWidget<UHorizontalBox>();
		Cell(Head, LOCTEXT("C_Name", "조종사"), 0.f, InkSub());
		for (int32 s = 0; s < NStat; ++s) { Cell(Head, StatName(EStat(s)), 120.f, InkSub()); }
		Table->AddChildToVerticalBox(Head)->SetPadding(FMargin(14.f, 0.f, 14.f, 4.f));
		TArray<int32> Leaders;
		for (int32 s = 0; s < NStat; ++s) { Leaders.Add(D->GetStatLeader(EStat(s))); }
		for (int32 i = 0; i < Ms.Num(); ++i)
		{
			const AFPGTeamMatchDirector::FMember& M = Ms[i];
			UHorizontalBox* Row = T->ConstructWidget<UHorizontalBox>();
			const UFPGDataRegistry* RReg = FPGItems::Registry(this);
			const FFPGTeamRoleRow* RoleR = (RReg && !M.RoleId.IsNone()) ? RReg->FindTeamRole(M.RoleId) : nullptr;
			const FText Who = RoleR ? FText::Format(LOCTEXT("C_NameRole", "{0}  ({1} · {2})"), FText::FromString(M.Name), D->GetTeamName(M.Team), FText::FromString(RoleR->Short))
				: FText::Format(LOCTEXT("C_NameV", "{0}  ({1})"), FText::FromString(M.Name), D->GetTeamName(M.Team));
			Cell(Row, Who, 0.f, M.bPlayer ? Select() : D->GetTeamColor(M.Team), "Bold");
			for (int32 s = 0; s < NStat; ++s)
			{
				Cell(Row, StatText(EStat(s), StatValue(M.Stats, EStat(s))), 120.f, Leaders[s] == i ? Select() : Ink(), Leaders[s] == i ? "Bold" : "Medium");
			}
			Table->AddChildToVerticalBox(MakePlate(T, Row, FMargin(14.f, 4.f), M.bPlayer ? Hex(TEXT("FFC23D"), 0.12f) : Hex(TEXT("0A1A2E"), 0.4f), 8.f,
				M.bPlayer ? Select() : Hex(TEXT("FFFFFF"), 0.06f)))->SetPadding(FMargin(0.f, 0.f, 0.f, 3.f));
		}
		V->AddChildToVerticalBox(Table);
	}

	// 내 분석 — 항목별 막대(전체 최고 대비) + 팀 평균 비교
	if (Ms.IsValidIndex(D->GetPlayerIndex()))
	{
		const AFPGTeamMatchDirector::FMember& Me = Ms[D->GetPlayerIndex()];
		UHorizontalBox* Split = T->ConstructWidget<UHorizontalBox>();
		UVerticalBox* Bars = T->ConstructWidget<UVerticalBox>();
		Bars->AddChildToVerticalBox(MakeText(T, LOCTEXT("MyTitle", "내 분석"), Font(26.f, "Bold"), Select()))->SetPadding(FMargin(0.f, 0.f, 0.f, 6.f));
		TArray<TPair<float, EStat>> Ratios;   // 팀 평균 대비
		for (int32 s = 0; s < NStat; ++s)
		{
			const EStat St = EStat(s);
			float Max = 0.f, Sum = 0.f; int32 N = 0;
			for (const AFPGTeamMatchDirector::FMember& M : Ms)
			{
				const float v = StatValue(M.Stats, St);
				Max = FMath::Max(Max, v);
				if (M.Team == Me.Team) { Sum += v; ++N; }
			}
			const float Mine = StatValue(Me.Stats, St);
			const float Avg = N ? Sum / N : 0.f;
			// 팀 전체가 0 인 항목은 견줄 것이 없으므로 한 줄 평에서 뺍니다 (예전엔 1배로 쳐서 "강점: 처치" 라고 칭찬)
			if (Avg > 0.f) { Ratios.Add({ Mine / Avg, St }); }
			UHorizontalBox* Row = T->ConstructWidget<UHorizontalBox>();
			Row->AddChildToHorizontalBox(Sized(T, MakeText(T, StatName(St), Font(20.f, "Bold"), Ink()), 110.f, 0.f))->SetVerticalAlignment(VAlign_Center);
			const float Frac = Max > 0.f ? Mine / Max : 0.f;
			Row->AddChildToHorizontalBox(Sized(T, MakeDynBar([Frac]() { return Frac; }, Mine >= Avg ? Climb() : Boost(), 10.f), 300.f, 10.f))->SetVerticalAlignment(VAlign_Center);
			Row->AddChildToHorizontalBox(MakeText(T, FText::Format(LOCTEXT("MyVal", "  {0}  (팀 평균 {1})"), StatText(St, Mine), StatText(St, Avg)), Font(18.f), InkSub()))
				->SetVerticalAlignment(VAlign_Center);
			Bars->AddChildToVerticalBox(Row)->SetPadding(FMargin(0.f, 3.f));
		}
		Split->AddChildToHorizontalBox(Bars)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));

		// 한 줄 평
		Ratios.Sort([](const TPair<float, EStat>& A, const TPair<float, EStat>& B) { return A.Key > B.Key; });
		UVerticalBox* Notes = T->ConstructWidget<UVerticalBox>();
		Notes->AddChildToVerticalBox(MakeText(T, LOCTEXT("NotesTitle", "한 줄 평"), Font(26.f, "Bold"), Select()))->SetPadding(FMargin(0.f, 0.f, 0.f, 6.f));
		auto Note = [&](const FText& Text, const FLinearColor& C) { UTextBlock* B = MakeText(T, Text, Font(19.f, "Medium"), C); B->SetAutoWrapText(true); Notes->AddChildToVerticalBox(B)->SetPadding(FMargin(0.f, 3.f)); };
		if (Ratios.Num() > 0 && Ratios[0].Key > 0.f)
		{
			Note(FText::Format(LOCTEXT("Best", "강점: {0} — 팀 평균의 {1}배. {2}"), StatName(Ratios[0].Value), FText::AsNumber(FMath::RoundToFloat(Ratios[0].Key * 10.f) / 10.f), StatHint(Ratios[0].Value)), Climb());
		}
		else { Note(LOCTEXT("NoBest", "아직 견줄 기록이 없습니다. 다음 경기에서 쌓아 보세요."), InkSub()); }
		if (Ratios.Num() > 1 && Ratios[1].Key >= 1.f)   // 평균보다 낮은 것은 강점이 아님
		{
			Note(FText::Format(LOCTEXT("Second", "다음 강점: {0} (팀 평균의 {1}배)"), StatName(Ratios[1].Value), FText::AsNumber(FMath::RoundToFloat(Ratios[1].Key * 10.f) / 10.f)), Ink());
		}
		if (Ratios.Num() > 1)
		{
			const EStat Weak = Ratios.Last().Value;
			Note(FText::Format(LOCTEXT("Weak", "보완: {0} — {1}"), StatName(Weak), StatHint(Weak)), Boost());
		}
		Note(FText::Format(LOCTEXT("Rounds", "살아남은 판 {0} · 거점 골인 {1} · 격추당함 {2}"), FText::AsNumber(Me.Stats.RoundsSurvived),
			FText::AsNumber(Me.Stats.Captures), FText::AsNumber(Me.Stats.Deaths)), InkSub());
		Split->AddChildToHorizontalBox(Sized(T, Notes, 520.f, 0.f))->SetPadding(FMargin(24.f, 0.f, 0.f, 0.f));
		V->AddChildToVerticalBox(MakePlate(T, Split, FMargin(20.f, 14.f), Hex(TEXT("0A1A2E"), 0.45f), 12.f))->SetPadding(FMargin(0.f, 14.f, 0.f, 0.f));
	}

	{
		UHorizontalBox* H = T->ConstructWidget<UHorizontalBox>();
		H->AddChildToHorizontalBox(MakeTextButton(LOCTEXT("Back", "‹ 요약"), [this]() { if (Pages) { Pages->SetActiveWidgetIndex(0); } }, EButtonKind::Normal, 26.f));
		H->AddChildToHorizontalBox(T->ConstructWidget<USpacer>())->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		H->AddChildToHorizontalBox(MakeTextButton(LOCTEXT("Quit2", "종료하기"), [this]() { GoBack(); }, EButtonKind::Primary, 26.f));
		V->AddChildToVerticalBox(H)->SetPadding(FMargin(0.f, 18.f, 0.f, 0.f));
	}
	return V;
}

void UFPGTeamResultsWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	Elapsed += InDeltaTime;
	// 자동 테스트 — 요약을 찍은 뒤 스탯보기로 넘김
	if (bTest && Pages && Elapsed > 3.f && Pages->GetActiveWidgetIndex() == 0) { Pages->SetActiveWidgetIndex(1); }
}

void UFPGTeamResultsWidget::GoBack()
{
	if (bLeaving) { return; }
	bLeaving = true;
	const UFPGGameFlowSubsystem* Flow = UFPGGameFlowSubsystem::Get(this);
	AFPGFrontEndGameMode::OpenHome(this, Flow && Flow->bLaunchedFromLobby);
}

FReply UFPGTeamResultsWidget::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	const FKey Key = InKeyEvent.GetKey();
	if (Key == EKeys::Escape || Key == EKeys::Gamepad_FaceButton_Right)
	{
		if (Pages && Pages->GetActiveWidgetIndex() == 1) { Pages->SetActiveWidgetIndex(0); }
		else { GoBack(); }
		return FReply::Handled();
	}
	return Super::NativeOnKeyDown(InGeometry, InKeyEvent);
}

#undef LOCTEXT_NAMESPACE
