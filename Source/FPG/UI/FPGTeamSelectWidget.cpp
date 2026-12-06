#include "UI/FPGTeamSelectWidget.h"

#include "Core/Services/FPGDataRegistry.h"
#include "Core/Services/FPGProfileSubsystem.h"
#include "Core/Services/FPGProfileSave.h"
#include "Core/Types/FPGDataRowTypes.h"
#include "Gameplay/FPGTeamBattle.h"
#include "Items/FPGItemVisuals.h"
#include "Net/FPGRoomSubsystem.h"
#include "Pilots/FPGPilotAppearance.h"
#include "Pilots/FPGPilotStudio.h"
#include "UI/FPGPilotPreview.h"
#include "UI/FPGMenuWidget.h"
#include "Components/ProgressBar.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/ScaleBox.h"
#include "Components/SizeBox.h"
#include "Components/Spacer.h"
#include "Components/TextBlock.h"
#include "Components/UniformGridPanel.h"
#include "Components/UniformGridSlot.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"

#define LOCTEXT_NAMESPACE "FPGTeamSelect"

using namespace FPGHud;
using namespace FPGUi;

namespace
{
	const UFPGDataRegistry* Reg(const UObject* Ctx)
	{
		const UWorld* W = Ctx ? Ctx->GetWorld() : nullptr;
		const UGameInstance* GI = W ? W->GetGameInstance() : nullptr;
		return GI ? GI->GetSubsystem<UFPGDataRegistry>() : nullptr;
	}

	FLinearColor TeamColorOf(const UObject* Ctx, int32 Team)
	{
		const UFPGDataRegistry* R = Reg(Ctx);
		return R ? R->GetTeamColor(Team) : (Team == 0 ? Hex(TEXT("E0463A")) : Hex(TEXT("2F7BE0")));
	}

	FText TeamNameOf(const UObject* Ctx, int32 Team)
	{
		const UFPGDataRegistry* R = Reg(Ctx);
		const FString L = R ? R->GetTeamLabel(Team) : FString();
		return FText::FromString(!L.IsEmpty() ? L : (Team == 0 ? FString(TEXT("RED")) : FString(TEXT("BLUE"))));
	}

	FText PilotCallsign(const UObject* Ctx, FName Id)
	{
		const UFPGDataRegistry* R = Reg(Ctx);
		const FFPGPilotRow* Row = R ? R->FindPilot(Id) : nullptr;
		return Row ? FText::FromString(Row->Callsign) : (Id.IsNone() ? FText::FromString(TEXT("—")) : FText::FromName(Id));
	}

	FText GradeName(EItemGrade G)
	{
		switch (G)
		{
		case EItemGrade::Common:    return LOCTEXT("G_Common", "일반");
		case EItemGrade::Rare:      return LOCTEXT("G_Rare", "희귀");
		case EItemGrade::Epic:      return LOCTEXT("G_Epic", "영웅");
		case EItemGrade::Legendary: return LOCTEXT("G_Legend", "전설");
		default:                    return FText::GetEmpty();
		}
	}
}

UFPGRoomSubsystem* UFPGTeamSelectWidget::Room() const { return UFPGRoomSubsystem::Get(this); }

const FFPGRoomPlayer* UFPGTeamSelectWidget::Me() const
{
	const UFPGRoomSubsystem* R = Room();
	return R ? R->FindPlayer(R->GetLocalId()) : nullptr;
}

bool UFPGTeamSelectWidget::CanEdit() const
{
	const UFPGRoomSubsystem* R = Room();
	const FFPGRoomPlayer* P = Me();
	return R && P && R->GetState().Lock == EFPGRoomLock::Selecting && !P->bPicked;
}

void UFPGTeamSelectWidget::SetActive(bool bInActive)
{
	if (bActive == bInActive) { return; }
	bActive = bInActive;
	StudioShown.Reset();
	if (AFPGPilotStudio* S = Preview ? Preview->GetStudio() : nullptr) { S->SetLive(bActive); }
}

void UFPGTeamSelectWidget::NativeDestruct()
{
	SetActive(false);
	Super::NativeDestruct();
}

void UFPGTeamSelectWidget::ToggleItem(FName ItemId)
{
	UFPGRoomSubsystem* R = Room();
	const FFPGRoomPlayer* P = Me();
	if (!R || !P || !CanEdit()) { return; }
	TArray<FName> Items = P->Items;
	if (Items.Contains(ItemId))
	{
		// 하나만 빼면 묶음이 규칙(정확히 N개)에 안 맞으므로, 뺀 자리는 다음에 고르는 것으로 바꿔 넣습니다.
		PendingRemove = ItemId;
		return;
	}
	if (!PendingRemove.IsNone() && Items.Contains(PendingRemove))
	{
		Items[Items.IndexOfByKey(PendingRemove)] = ItemId;
	}
	else
	{
		// 가장 오래 고른 것을 밀어내고 새것을 뒤에 — 클릭 두 번이면 원하는 두 개가 됩니다.
		if (Items.Num() >= ItemCount && Items.Num() > 0) { Items.RemoveAt(0); }
		Items.Add(ItemId);
	}
	PendingRemove = NAME_None;
	R->RequestSetPick(R->GetLocalId(), NAME_None, NAME_None, Items);
}

// ─────────────────────────────────────────────────────────────

void UFPGTeamSelectWidget::BuildTree()
{
	UWidgetTree* T = WidgetTree;
	if (const UFPGDataRegistry* R = Reg(this))
	{
		PilotIds = R->GetPilotIds();
		for (const FName& Id : R->GetAircraftIds())
		{
			const FFPGAircraftRow* Row = R->FindAircraft(Id);
			if (Row && Row->Tier != TEXT("Premium")) { AircraftIds.Add(Id); }
		}
		ItemIds = FPGTeamBattle::SelectableItems(*R);
		const FFPGModeRow* Mode = R->FindMode(FPGTeamBattle::ModeId());
		ItemCount = Mode && Mode->StartItemCount > 0 ? Mode->StartItemCount : 2;
	}

	UVerticalBox* V = T->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("TeamSelectRoot"));
	T->RootWidget = V;

	// ── 머리줄: 제목 · 남은 시간 ──
	{
		UHorizontalBox* H = T->ConstructWidget<UHorizontalBox>();
		UVerticalBox* Title = T->ConstructWidget<UVerticalBox>();
		Title->AddChildToVerticalBox(MakeText(T, LOCTEXT("Title", "출격 준비"), Font(40.f, "Bold"), Ink()));
		UTextBlock* Sub = MakeText(T, FText::Format(LOCTEXT("Sub", "5 : 5 팀전 · 7판 4선승 · 리스폰 없음 — 조종사 · 전투기 · 최초 아이템 {0}개. 경기 중에는 바꿀 수 없고, 아이템만 판 사이에 바꿀 수 있습니다."),
			FText::AsNumber(ItemCount)), Font(20.f), InkSub());
		Sub->SetAutoWrapText(true);
		Title->AddChildToVerticalBox(Sub);
		H->AddChildToHorizontalBox(Title)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		UVerticalBox* ClockBox = T->ConstructWidget<UVerticalBox>();
		UTextBlock* Num = MakeDynText([this]()
		{
			const UFPGRoomSubsystem* R = Room();
			return R ? FPGUi::Clock(FMath::Max(0.f, R->GetState().SelectIn)) : FText::GetEmpty();
		}, Numeric(56.f), Select());
		Num->SetJustification(ETextJustify::Right);
		ClockBox->AddChildToVerticalBox(Num);
		ClockBox->AddChildToVerticalBox(Sized(T, MakeDynBar([this]()
		{
			const UFPGRoomSubsystem* R = Room();
			return (R && R->GetState().SelectTotal > 0.f) ? FMath::Clamp(R->GetState().SelectIn / R->GetState().SelectTotal, 0.f, 1.f) : 0.f;
		}, Select(), 8.f), 220.f, 8.f));
		H->AddChildToHorizontalBox(ClockBox)->SetVerticalAlignment(VAlign_Center);
		V->AddChildToVerticalBox(H)->SetPadding(FMargin(0.f, 0.f, 0.f, 16.f));
	}

	// ── 본문: 레드 · 고르기 · 블루 ──
	{
		UHorizontalBox* H = T->ConstructWidget<UHorizontalBox>();
		H->AddChildToHorizontalBox(Sized(T, BuildRoster(0), 250.f, 0.f))->SetPadding(FMargin(0.f, 0.f, 12.f, 0.f));
		UHorizontalBoxSlot* C = H->AddChildToHorizontalBox(BuildPickers());
		C->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		H->AddChildToHorizontalBox(Sized(T, BuildRoster(1), 250.f, 0.f))->SetPadding(FMargin(12.f, 0.f, 0.f, 0.f));
		UVerticalBoxSlot* S = V->AddChildToVerticalBox(H);
		S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	}
}

UWidget* UFPGTeamSelectWidget::BuildRoster(int32 Team)
{
	UWidgetTree* T = WidgetTree;
	UVerticalBox* V = T->ConstructWidget<UVerticalBox>();
	const FLinearColor TC = TeamColorOf(this, Team);
	V->AddChildToVerticalBox(MakeDynText([this, Team]()
	{
		const UFPGRoomSubsystem* R = Room();
		const FFPGRoomPlayer* P = Me();
		const bool bMine = P && P->Team == Team;
		return FText::Format(LOCTEXT("RosterHead", "{0}{1}"), TeamNameOf(this, Team), bMine ? LOCTEXT("RosterMine", "  · 우리 팀") : FText::GetEmpty());
	}, Font(26.f, "Bold"), TC))->SetPadding(FMargin(4.f, 0.f, 0.f, 8.f));

	const int32 Size = Room() ? Room()->GetTeamSize() : 5;
	for (int32 k = 0; k < Size; ++k)
	{
		auto Nth = [this, Team, k]() -> const FFPGRoomPlayer*
		{
			const UFPGRoomSubsystem* R = Room();
			if (!R) { return nullptr; }
			int32 n = 0;
			for (const FFPGRoomPlayer& P : R->GetState().Players)
			{
				if (P.Team != Team) { continue; }
				if (n++ == k) { return &P; }
			}
			return nullptr;
		};
		UHorizontalBox* Row = T->ConstructWidget<UHorizontalBox>();
		UVerticalBox* Who = T->ConstructWidget<UVerticalBox>();
		Who->AddChildToVerticalBox(MakeDynText([this, Nth]()
		{
			const FFPGRoomPlayer* P = Nth();
			if (!P) { return LOCTEXT("Empty", "—"); }
			const bool bMe = Room() && P->Id == Room()->GetLocalId();
			return FText::FromString(FString::Printf(TEXT("%s%s"), *P->Nickname, bMe ? TEXT("  (나)") : TEXT("")));
		}, Font(22.f, "Bold"), Ink()));
		Who->AddChildToVerticalBox(MakeDynText([this, Nth]()
		{
			const FFPGRoomPlayer* P = Nth();
			if (!P) { return FText::GetEmpty(); }
			// 상대 팀이 무엇을 고르는지는 확정 전까지 숨깁니다 (카운터 픽 방지).
			const FFPGRoomPlayer* Mine = Me();
			if (Mine && P->Team != Mine->Team && !P->bPicked) { return LOCTEXT("Hidden", "고르는 중…"); }
			return FText::Format(LOCTEXT("RosterPick", "{0} · {1}"), PilotCallsign(this, P->PilotId), AircraftName(P->AircraftId));
		}, Font(18.f), InkSub()));
		Who->SetClipping(EWidgetClipping::ClipToBounds);
		Row->AddChildToHorizontalBox(Who)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		UTextBlock* St = MakeDynText([Nth]()
		{
			const FFPGRoomPlayer* P = Nth();
			return (P && P->bPicked) ? LOCTEXT("Picked", "✔ 확정") : FText::GetEmpty();
		}, Font(18.f, "Bold"), Climb());
		Row->AddChildToHorizontalBox(St)->SetVerticalAlignment(VAlign_Center);
		V->AddChildToVerticalBox(MakePlate(T, Row, FMargin(14.f, 8.f), PlateDeep(), 10.f, TC * FLinearColor(1, 1, 1, 0.55f), 1.5f))
			->SetPadding(FMargin(0.f, 0.f, 0.f, 6.f));
	}
	return V;
}

UWidget* UFPGTeamSelectWidget::BuildPickers()
{
	UWidgetTree* T = WidgetTree;
	UHorizontalBox* H = T->ConstructWidget<UHorizontalBox>();

	// ── 3D 미리보기 (홈 조종사 탭과 같은 스튜디오) ──
	{
		UVerticalBox* PV = T->ConstructWidget<UVerticalBox>();
		Preview = CreateWidget<UFPGPilotPreview>(this, UFPGPilotPreview::StaticClass());
		if (AFPGPilotStudio* Studio = AFPGPilotStudio::Get(GetWorld())) { Preview->SetStudio(Studio); }
		UScaleBox* Fit = T->ConstructWidget<UScaleBox>();
		Fit->SetStretch(EStretch::ScaleToFit);
		Fit->AddChild(Preview);
		UVerticalBoxSlot* S = PV->AddChildToVerticalBox(Fit);
		S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		S->SetHorizontalAlignment(HAlign_Center);
		PV->AddChildToVerticalBox(MakeDynText([this]()
		{
			const FFPGRoomPlayer* P = Me();
			const UFPGDataRegistry* R = Reg(this);
			const FFPGPilotRow* Row = (P && R) ? R->FindPilot(P->PilotId) : nullptr;
			return Row ? FText::Format(LOCTEXT("PvName", "{0} · {1}"), FText::FromString(Row->Callsign), FText::FromString(Row->DisplayName)) : FText::GetEmpty();
		}, Font(22.f, "Bold"), Ink()))->SetHorizontalAlignment(HAlign_Center);
		H->AddChildToHorizontalBox(Sized(T, MakePlate(T, PV, FMargin(10.f), Hex(TEXT("0A1A2E"), 0.40f), 14.f, Hex(TEXT("FFFFFF"), 0.08f)), 220.f, 0.f))
			->SetPadding(FMargin(0.f, 0.f, 12.f, 0.f));
	}

	UVerticalBox* V = T->ConstructWidget<UVerticalBox>();
	const UFPGDataRegistry* R = Reg(this);
	const UFPGProfileSubsystem* Prof = UFPGProfileSubsystem::Get(this);

	auto Section = [&](const FText& Label)
	{
		V->AddChildToVerticalBox(MakeText(T, Label, Font(20.f, "Medium"), InkSub()))->SetPadding(FMargin(2.f, 0.f, 0.f, 4.f));
	};

	// 조종사 (4 × 2)
	Section(LOCTEXT("SecPilot", "조종사  (외형만 — 능력치 없음)"));
	{
		UUniformGridPanel* G = T->ConstructWidget<UUniformGridPanel>();
		G->SetSlotPadding(FMargin(0.f, 0.f, 6.f, 6.f));
		for (int32 i = 0; i < PilotIds.Num(); ++i)
		{
			const FName Id = PilotIds[i];
			const FFPGPilotRow* Row = R ? R->FindPilot(Id) : nullptr;
			const bool bOpen = !Prof || Prof->IsPilotUnlocked(Id);
			UVerticalBox* C = T->ConstructWidget<UVerticalBox>();
			C->AddChildToVerticalBox(MakeText(T, FText::FromString(Row ? Row->Callsign : Id.ToString()), Font(20.f, "Bold"),
				Row ? FPGPilotAppearance::ParseGearColor(Row->SignatureColor, Ink(), Ink()) : Ink()));
			C->AddChildToVerticalBox(MakeText(T, bOpen ? FText::FromString(Row ? Row->DisplayName : FString())
				: FText::Format(LOCTEXT("PilotLock", "잠김 Lv.{0}"), FText::AsNumber(Row ? Row->UnlockLevel : 0)), Font(18.f), InkSub()));
			C->SetClipping(EWidgetClipping::ClipToBounds);
			UWidget* B = MakeButton(C, [this, Id]()
			{
				if (UFPGRoomSubsystem* Rm = Room()) { Rm->RequestSetPick(Rm->GetLocalId(), Id, NAME_None, {}); }
			}, [this, Id]() { const FFPGRoomPlayer* P = Me(); return P && P->PilotId == Id; },
				[this, bOpen]() { return bOpen && CanEdit(); }, EButtonKind::Normal, FMargin(10.f, 6.f));
			G->AddChildToUniformGrid(B, i / 4, i % 4)->SetHorizontalAlignment(HAlign_Fill);
		}
		V->AddChildToVerticalBox(G)->SetPadding(FMargin(0.f, 0.f, 0.f, 10.f));
	}

	// 전투기 (4 열)
	Section(LOCTEXT("SecAircraft", "전투기  (스탯 합계 100 — 역할만 다름)"));
	{
		UUniformGridPanel* G = T->ConstructWidget<UUniformGridPanel>();
		G->SetSlotPadding(FMargin(0.f, 0.f, 6.f, 6.f));
		for (int32 i = 0; i < AircraftIds.Num(); ++i)
		{
			const FName Id = AircraftIds[i];
			const FFPGAircraftRow* Row = R ? R->FindAircraft(Id) : nullptr;
			const bool bOpen = !Prof || Prof->IsAircraftUnlocked(Id);
			UVerticalBox* C = T->ConstructWidget<UVerticalBox>();
			C->AddChildToVerticalBox(MakeText(T, AircraftName(Id), Font(20.f, "Bold"), Ink()));
			C->AddChildToVerticalBox(MakeText(T, bOpen
				? FText::Format(LOCTEXT("AirSub", "HP {0}"), FText::AsNumber(Row ? FMath::RoundToInt(Row->BaseHP) : 0))
				: FText::Format(LOCTEXT("AirLock", "잠김 Lv.{0}"), FText::AsNumber(Prof ? Prof->GetUnlockLevel(Id) : 0)), Font(18.f), InkSub()));
			C->SetClipping(EWidgetClipping::ClipToBounds);
			UWidget* B = MakeButton(C, [this, Id]()
			{
				if (UFPGRoomSubsystem* Rm = Room()) { Rm->RequestSetPick(Rm->GetLocalId(), NAME_None, Id, {}); }
			}, [this, Id]() { const FFPGRoomPlayer* P = Me(); return P && P->AircraftId == Id; },
				[this, bOpen]() { return bOpen && CanEdit(); }, EButtonKind::Normal, FMargin(10.f, 6.f));
			G->AddChildToUniformGrid(B, i / 4, i % 4)->SetHorizontalAlignment(HAlign_Fill);
		}
		V->AddChildToVerticalBox(G)->SetPadding(FMargin(0.f, 0.f, 0.f, 10.f));
	}

	// 아이템 (4 열) — 두 개를 고르면 가장 먼저 고른 것이 빠집니다
	V->AddChildToVerticalBox(MakeDynText([this]()
	{
		return FText::Format(LOCTEXT("SecItems", "최초 아이템 {0}개  ·  고른 것: {1}"), FText::AsNumber(ItemCount), [this]()
		{
			const FFPGRoomPlayer* P = Me();
			TArray<FText> Names;
			if (P) { for (const FName& Id : P->Items) { Names.Add(FPGItemVisuals::GetDisplayName(Id)); } }
			return Names.Num() ? FText::Join(LOCTEXT("ItemSep", " + "), Names) : LOCTEXT("ItemNone", "없음");
		}());
	}, Font(20.f, "Medium"), InkSub()))->SetPadding(FMargin(2.f, 0.f, 0.f, 4.f));
	{
		UUniformGridPanel* G = T->ConstructWidget<UUniformGridPanel>();
		G->SetSlotPadding(FMargin(0.f, 0.f, 6.f, 6.f));
		for (int32 i = 0; i < ItemIds.Num(); ++i)
		{
			const FName Id = ItemIds[i];
			const FFPGItemRow* Row = R ? R->FindItem(Id) : nullptr;
			UVerticalBox* C = T->ConstructWidget<UVerticalBox>();
			C->AddChildToVerticalBox(MakeText(T, FPGItemVisuals::GetDisplayName(Id), Font(18.f, "Bold"), Ink()));
			C->AddChildToVerticalBox(MakeText(T, Row ? FText::Format(LOCTEXT("ItemSub", "{0} · {1}발"), GradeName(Row->Grade),
				FText::AsNumber(Row->Ammo)) : FText::GetEmpty(), Font(18.f), Row ? FPGItemVisuals::GradeColor(Row->Grade) : InkSub()));
			C->SetClipping(EWidgetClipping::ClipToBounds);
			UWidget* B = MakeButton(C, [this, Id]() { ToggleItem(Id); },
				[this, Id]() { const FFPGRoomPlayer* P = Me(); return (P && P->Items.Contains(Id)) || PendingRemove == Id; },
				[this]() { return CanEdit(); }, EButtonKind::Normal, FMargin(8.f, 5.f));
			G->AddChildToUniformGrid(B, i / 4, i % 4)->SetHorizontalAlignment(HAlign_Fill);
		}
		V->AddChildToVerticalBox(G);
	}

	V->AddChildToVerticalBox(T->ConstructWidget<USpacer>())->SetSize(FSlateChildSize(ESlateSizeRule::Fill));

	// 확정
	{
		UHorizontalBox* B = T->ConstructWidget<UHorizontalBox>();
		UTextBlock* Hint = MakeDynText([this]()
		{
			const UFPGRoomSubsystem* Rm = Room();
			const FFPGRoomPlayer* P = Me();
			if (!Rm || !P) { return FText::GetEmpty(); }
			int32 Done = 0;
			for (const FFPGRoomPlayer& X : Rm->GetState().Players) { Done += X.bPicked ? 1 : 0; }
			return P->bPicked
				? FText::Format(LOCTEXT("HintWait", "확정했습니다 — 다른 조종사를 기다리는 중 ({0}/{1}). 모두 확정하면 바로 출격합니다."), FText::AsNumber(Done), FText::AsNumber(Rm->GetState().Players.Num()))
				: LOCTEXT("HintPick", "시간이 끝나면 지금 고른 대로 출격합니다.");
		}, Font(20.f), InkSub());
		Hint->SetAutoWrapText(true);
		B->AddChildToHorizontalBox(Hint)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		UTextBlock* Lbl = MakeDynText([this]()
		{
			const FFPGRoomPlayer* P = Me();
			return (P && P->bPicked) ? LOCTEXT("Confirmed", "확정됨") : LOCTEXT("Confirm", "확정  ›");
		}, Font(28.f, "Bold"), TextOnPrimary());
		Lbl->SetShadowColorAndOpacity(FLinearColor::Transparent);
		Lbl->SetJustification(ETextJustify::Center);
		B->AddChildToHorizontalBox(Sized(T, MakeButton(Lbl, [this]()
		{
			if (UFPGRoomSubsystem* Rm = Room()) { Rm->RequestConfirmPick(Rm->GetLocalId()); }
		}, nullptr, [this]() { return CanEdit(); }, EButtonKind::Primary, FMargin(28.f, 12.f)), 260.f, 0.f))->SetVerticalAlignment(VAlign_Center);
		V->AddChildToVerticalBox(B)->SetPadding(FMargin(0.f, 10.f, 0.f, 0.f));
	}

	H->AddChildToHorizontalBox(V)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	return H;
}

void UFPGTeamSelectWidget::SyncStudio()
{
	AFPGPilotStudio* Studio = Preview ? Preview->GetStudio() : nullptr;
	if (!Studio && Preview && bActive)
	{
		Studio = AFPGPilotStudio::Get(GetWorld());
		if (Studio) { Preview->SetStudio(Studio); }
	}
	const FFPGRoomPlayer* P = Me();
	const UFPGProfileSubsystem* Prof = UFPGProfileSubsystem::Get(this);
	if (!Studio || !P || P->PilotId.IsNone() || !bActive) { return; }
	Studio->SetLive(true);
	const FFPGPilotOutfit O = Prof ? Prof->GetOutfit(P->PilotId) : FFPGPilotOutfit();
	const FString Key = FString::Printf(TEXT("%s|%s|%s"), *P->PilotId.ToString(), *O.HelmetId.ToString(), *O.SuitId.ToString());
	if (Key == StudioShown) { return; }
	StudioShown = Key;
	Studio->ShowPilot(P->PilotId, O);
	// 렌더 타깃은 첫 ShowPilot 에서 만들어집니다 — 그 전에 붙였다면 그림 크기(32 px 기본)가 그대로라 다시 붙입니다.
	Preview->SetStudio(Studio);
}

void UFPGTeamSelectWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	SyncStudio();
}

#undef LOCTEXT_NAMESPACE
