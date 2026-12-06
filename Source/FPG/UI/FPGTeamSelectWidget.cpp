#include "UI/FPGTeamSelectWidget.h"

#include "Core/Services/FPGDataRegistry.h"
#include "Core/Services/FPGProfileSubsystem.h"
#include "Core/Services/FPGProfileSave.h"
#include "Core/Types/FPGDataRowTypes.h"
#include "Gameplay/FPGTeamBattle.h"
#include "Items/FPGItemPhotoBooth.h"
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
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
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

	const FFPGTeamRoleRow* RoleRow(const UObject* Ctx, FName Id)
	{
		const UFPGDataRegistry* R = Reg(Ctx);
		return (R && !Id.IsNone()) ? R->FindTeamRole(Id) : nullptr;
	}

	FLinearColor RoleColor(const UObject* Ctx, FName Id, const FLinearColor& Fallback = InkSub())
	{
		const FFPGTeamRoleRow* Row = RoleRow(Ctx, Id);
		return (Row && !Row->Color.IsEmpty()) ? Hex(*Row->Color) : Fallback;
	}

	/** 화면 배경 — 짙은 남색. 강조는 금색 (확정 버튼·내 칸 테두리). */
	FLinearColor BgDeep() { return Hex(TEXT("050B14"), 0.94f); }
	FLinearColor Gold()   { return Hex(TEXT("C8A45A")); }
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

bool UFPGTeamSelectWidget::IsRoleLocked(FName RoleId) const
{
	const UFPGRoomSubsystem* R = Room();
	const FFPGRoomPlayer* P = Me();
	if (!R || !P) { return true; }
	for (const FFPGRoomPlayer& X : R->GetState().Players)
	{
		if (&X != P && X.Team == P->Team && X.RoleId == RoleId && (!X.bBot || X.bPicked)) { return true; }
	}
	return false;
}

const FFPGRoomPlayer* UFPGTeamSelectWidget::NthOf(bool bMine, int32 k) const
{
	const UFPGRoomSubsystem* R = Room();
	const FFPGRoomPlayer* P = Me();
	if (!R) { return nullptr; }
	const int32 Team = P ? (bMine ? P->Team : 1 - P->Team) : (bMine ? 0 : 1);
	int32 n = 0;
	for (const FFPGRoomPlayer& X : R->GetState().Players)
	{
		if (X.Team != Team) { continue; }
		if (n++ == k) { return &X; }
	}
	return nullptr;
}

void UFPGTeamSelectWidget::SetActive(bool bInActive)
{
	if (bActive == bInActive) { return; }
	bActive = bInActive;
	StudioShown.Reset();
	if (AFPGPilotStudio* S = Preview ? Preview->GetStudio() : nullptr) { S->SetLive(bActive); }
	if (bActive) { for (FThumb& Th : Thumbs) { Th.Shown = NAME_None; } }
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
		PendingRemove = (PendingRemove == ItemId) ? NAME_None : ItemId;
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

UImage* UFPGTeamSelectWidget::MakeThumb(TFunction<FName()> Getter, float W, float H)
{
	UImage* Img = WidgetTree->ConstructWidget<UImage>();
	Img->SetDesiredSizeOverride(FVector2D(W, H));
	Img->SetColorAndOpacity(FLinearColor(1, 1, 1, 0));   // 사진이 붙기 전엔 투명
	FThumb Th;
	Th.Image = Img;
	Th.Get = MoveTemp(Getter);
	Thumbs.Add(MoveTemp(Th));
	return Img;
}

void UFPGTeamSelectWidget::RefreshThumbs()
{
	AFPGItemPhotoBooth* Booth = nullptr;
	for (FThumb& Th : Thumbs)
	{
		if (!Th.Image) { continue; }
		const FName Id = Th.Get ? Th.Get() : NAME_None;
		if (Id == Th.Shown) { continue; }
		Th.Shown = Id;
		if (Id.IsNone()) { Th.Image->SetColorAndOpacity(FLinearColor(1, 1, 1, 0)); continue; }
		if (!Booth) { Booth = AFPGItemPhotoBooth::Get(GetWorld()); }
		if (!Booth) { Th.Shown = NAME_None; return; }
		if (UTexture* Tex = Booth->GetThumbnail(Id))
		{
			Th.Image->SetBrushResourceObject(Tex);
			Th.Image->SetColorAndOpacity(FLinearColor::White);
		}
	}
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
		RoleIds = R->GetTeamRoleIds();
		const FFPGModeRow* Mode = R->FindMode(FPGTeamBattle::ModeId());
		ItemCount = Mode && Mode->StartItemCount > 0 ? Mode->StartItemCount : 2;
	}

	UOverlay* Root = T->ConstructWidget<UOverlay>(UOverlay::StaticClass(), TEXT("TeamSelectRoot"));
	T->RootWidget = Root;
	{
		UBorder* Bg = T->ConstructWidget<UBorder>();
		Bg->SetBrush(RoundedBrush(BgDeep(), 0.f));
		UOverlaySlot* S = Root->AddChildToOverlay(Bg);
		S->SetHorizontalAlignment(HAlign_Fill);
		S->SetVerticalAlignment(VAlign_Fill);
	}

	UVerticalBox* V = T->ConstructWidget<UVerticalBox>();
	{
		UOverlaySlot* S = Root->AddChildToOverlay(V);
		S->SetHorizontalAlignment(HAlign_Fill);
		S->SetVerticalAlignment(VAlign_Fill);
		S->SetPadding(FMargin(28.f, 18.f));
	}

	// ── 머리줄: 왼쪽 제목 · 가운데 큰 시계 · 오른쪽 규칙 ──
	{
		UHorizontalBox* H = T->ConstructWidget<UHorizontalBox>();
		UVerticalBox* Title = T->ConstructWidget<UVerticalBox>();
		Title->AddChildToVerticalBox(MakeText(T, LOCTEXT("Title", "출격 준비"), Font(36.f, "Bold"), Ink()));
		Title->AddChildToVerticalBox(MakeDynText([this]()
		{
			const FFPGRoomPlayer* P = Me();
			return P ? FText::Format(LOCTEXT("TeamTag", "{0} 팀"), TeamNameOf(this, P->Team)) : FText::GetEmpty();
		}, Font(20.f, "Bold"), InkSub()));
		if (UTextBlock* TeamLine = Cast<UTextBlock>(Title->GetChildAt(1)))
		{
			TickHooks.Add([this, TeamLine]() { if (const FFPGRoomPlayer* P = Me()) { TeamLine->SetColorAndOpacity(TeamColorOf(this, P->Team)); } });
		}
		H->AddChildToHorizontalBox(Sized(T, Title, 360.f, 0.f));

		UVerticalBox* Mid = T->ConstructWidget<UVerticalBox>();
		UTextBlock* Head = MakeDynText([this]()
		{
			const FFPGRoomPlayer* P = Me();
			if (P && P->bPicked) { return LOCTEXT("HeadWait", "확정 완료 — 팀원을 기다리는 중"); }
			return LOCTEXT("HeadPick", "역할과 전투기를 고르세요");
		}, Font(22.f, "Bold"), Gold());
		Head->SetJustification(ETextJustify::Center);
		Mid->AddChildToVerticalBox(Head)->SetHorizontalAlignment(HAlign_Center);
		UTextBlock* Num = MakeDynText([this]()
		{
			const UFPGRoomSubsystem* R = Room();
			return R ? FText::AsNumber(FMath::CeilToInt(FMath::Max(0.f, R->GetState().SelectIn))) : FText::GetEmpty();
		}, Numeric(64.f), Ink());
		Num->SetJustification(ETextJustify::Center);
		Mid->AddChildToVerticalBox(Num)->SetHorizontalAlignment(HAlign_Center);
		Mid->AddChildToVerticalBox(Sized(T, MakeDynBar([this]()
		{
			const UFPGRoomSubsystem* R = Room();
			return (R && R->GetState().SelectTotal > 0.f) ? FMath::Clamp(R->GetState().SelectIn / R->GetState().SelectTotal, 0.f, 1.f) : 0.f;
		}, Gold(), 4.f), 520.f, 4.f))->SetHorizontalAlignment(HAlign_Center);
		H->AddChildToHorizontalBox(Mid)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));

		UTextBlock* Rule = MakeText(T, FText::Format(LOCTEXT("Rule", "5 : 5 팀전 · 7판 4선승 · 리스폰 없음\n전투기·조종사·역할은 경기 내내 고정 · 아이템 {0}개만 판 사이 변경"),
			FText::AsNumber(ItemCount)), Font(17.f), InkSub());
		Rule->SetJustification(ETextJustify::Right);
		H->AddChildToHorizontalBox(Sized(T, Rule, 360.f, 0.f))->SetVerticalAlignment(VAlign_Top);
		V->AddChildToVerticalBox(H)->SetPadding(FMargin(0.f, 0.f, 0.f, 12.f));
	}

	// ── 본문: 우리 팀 · 가운데 · 상대 팀 ──
	{
		UHorizontalBox* H = T->ConstructWidget<UHorizontalBox>();
		H->AddChildToHorizontalBox(Sized(T, BuildTeamColumn(true), 360.f, 0.f))->SetPadding(FMargin(0.f, 0.f, 20.f, 0.f));
		H->AddChildToHorizontalBox(BuildCenter())->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		H->AddChildToHorizontalBox(Sized(T, BuildTeamColumn(false), 300.f, 0.f))->SetPadding(FMargin(20.f, 0.f, 0.f, 0.f));
		V->AddChildToVerticalBox(H)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	}
}

UWidget* UFPGTeamSelectWidget::BuildTeamColumn(bool bMine)
{
	UWidgetTree* T = WidgetTree;
	UVerticalBox* V = T->ConstructWidget<UVerticalBox>();
	const int32 Size = Room() ? Room()->GetTeamSize() : 5;

	V->AddChildToVerticalBox(MakeText(T, bMine ? LOCTEXT("MyTeam", "우리 팀") : LOCTEXT("EnemyTeam", "상대 팀"), Font(20.f, "Bold"),
		bMine ? Ink() : InkSub()))->SetPadding(FMargin(4.f, 0.f, 0.f, 8.f));

	for (int32 k = 0; k < Size; ++k)
	{
		auto Nth = [this, bMine, k]() { return NthOf(bMine, k); };
		UHorizontalBox* Row = T->ConstructWidget<UHorizontalBox>();

		if (bMine)
		{
			// 역할 색 띠
			UBorder* Stripe = T->ConstructWidget<UBorder>();
			Stripe->SetBrush(RoundedBrush(FLinearColor::White, 3.f));
			Row->AddChildToHorizontalBox(Sized(T, Stripe, 6.f, 0.f))->SetPadding(FMargin(0.f, 0.f, 10.f, 0.f));
			// 매 틱 색만 바꿉니다 — 동적 글자와 같은 방식으로 역할 색을 읽어 옵니다.
			TickHooks.Add([this, Nth, Stripe]()
			{
				const FFPGRoomPlayer* P = Nth();
				Stripe->SetBrushColor(P ? RoleColor(this, P->RoleId) : PlateEdge());
			});

			// 전투기 초상 (MOBA 화면의 챔피언 초상 자리)
			UImage* Img = MakeThumb([Nth]() { const FFPGRoomPlayer* P = Nth(); return P ? P->AircraftId : NAME_None; }, 128.f, 90.f);
			Row->AddChildToHorizontalBox(MakePlate(T, Sized(T, Img, 128.f, 90.f), FMargin(0.f), Hex(TEXT("0B1626")), 8.f, PlateEdge(), 1.f))
				->SetPadding(FMargin(0.f, 0.f, 12.f, 0.f));

			UVerticalBox* Who = T->ConstructWidget<UVerticalBox>();
			Who->AddChildToVerticalBox(MakeDynText([this, Nth]()
			{
				const FFPGRoomPlayer* P = Nth();
				const FFPGTeamRoleRow* R = P ? RoleRow(this, P->RoleId) : nullptr;
				return R ? FText::FromString(FString::Printf(TEXT("%s · %s"), *R->Short, *R->Callsign)) : LOCTEXT("NoRole", "역할 고르는 중");
			}, Font(17.f, "Bold"), InkSub()));
			// 역할 줄 색은 매 틱 역할 색으로
			if (UTextBlock* RoleLine = Cast<UTextBlock>(Who->GetChildAt(0)))
			{
				TickHooks.Add([this, Nth, RoleLine]()
				{
					const FFPGRoomPlayer* P = Nth();
					RoleLine->SetColorAndOpacity(P ? RoleColor(this, P->RoleId) : InkSub());
				});
			}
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
				return FText::Format(LOCTEXT("RosterPick", "{0} · {1}"), AircraftName(P->AircraftId), PilotCallsign(this, P->PilotId));
			}, Font(17.f), InkSub()));
			Who->AddChildToVerticalBox(MakeDynText([Nth]()
			{
				const FFPGRoomPlayer* P = Nth();
				return (P && P->bPicked) ? LOCTEXT("Picked", "✔ 확정") : LOCTEXT("Picking", "고르는 중…");
			}, Font(16.f, "Bold"), Climb()));
			Who->SetClipping(EWidgetClipping::ClipToBounds);
			Row->AddChildToHorizontalBox(Who)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));

			// 내 칸은 금색 테두리
			const bool bFirst = k == 0;
			UBorder* Plate = MakePlate(T, Row, FMargin(10.f, 8.f), PlateDeep(), 10.f, PlateEdge(), 1.f);
			TickHooks.Add([this, Nth, Plate, LastMe = int8(-1)]() mutable
			{
				const FFPGRoomPlayer* P = Nth();
				const int8 bMe = (P && Room() && P->Id == Room()->GetLocalId()) ? 1 : 0;
				if (bMe == LastMe) { return; }
				LastMe = bMe;
				Plate->SetBrush(RoundedBrush(bMe ? Hex(TEXT("1A2436"), 0.92f) : PlateDeep(), 10.f, bMe ? Gold() : PlateEdge(), bMe ? 2.f : 1.f));
			});
			UVerticalBoxSlot* S = V->AddChildToVerticalBox(Plate);
			S->SetPadding(FMargin(0.f, bFirst ? 0.f : 8.f, 0.f, 0.f));
		}
		else
		{
			// 상대 팀 — 역할은 숨기고, 전투기는 확정한 뒤에만 보입니다 (카운터 픽 방지).
			UImage* Img = MakeThumb([this, Nth]() { const FFPGRoomPlayer* P = Nth(); return (P && P->bPicked) ? P->AircraftId : NAME_None; }, 84.f, 59.f);
			UOverlay* Pic = T->ConstructWidget<UOverlay>();
			UTextBlock* Q = MakeText(T, FText::FromString(TEXT("?")), Font(30.f, "Bold"), Hex(TEXT("FFFFFF"), 0.25f));
			UOverlaySlot* QS = Pic->AddChildToOverlay(Q);
			QS->SetHorizontalAlignment(HAlign_Center);
			QS->SetVerticalAlignment(VAlign_Center);
			Pic->AddChildToOverlay(Img);
			Row->AddChildToHorizontalBox(MakePlate(T, Sized(T, Pic, 84.f, 59.f), FMargin(0.f), Hex(TEXT("0B1626")), 6.f, PlateEdge(), 1.f))
				->SetPadding(FMargin(0.f, 0.f, 10.f, 0.f));
			UVerticalBox* Who = T->ConstructWidget<UVerticalBox>();
			Who->AddChildToVerticalBox(MakeDynText([Nth]()
			{
				const FFPGRoomPlayer* P = Nth();
				return P ? FText::FromString(P->Nickname) : LOCTEXT("Empty2", "—");
			}, Font(19.f, "Bold"), Ink()));
			Who->AddChildToVerticalBox(MakeDynText([Nth]()
			{
				const FFPGRoomPlayer* P = Nth();
				if (!P) { return FText::GetEmpty(); }
				return P->bPicked ? FText::Format(LOCTEXT("EnemyPick", "✔ {0}"), AircraftName(P->AircraftId)) : LOCTEXT("Hidden", "고르는 중…");
			}, Font(16.f), InkSub()));
			Who->SetClipping(EWidgetClipping::ClipToBounds);
			Row->AddChildToHorizontalBox(Who)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			Row->AddChildToHorizontalBox(T->ConstructWidget<USpacer>());
			const FLinearColor TC = TeamColorOf(this, Me() ? 1 - Me()->Team : 1);
			V->AddChildToVerticalBox(MakePlate(T, Row, FMargin(8.f, 6.f), PlateDeep(), 8.f, TC * FLinearColor(1, 1, 1, 0.45f), 1.f))
				->SetPadding(FMargin(0.f, k == 0 ? 0.f : 6.f, 0.f, 0.f));
		}
	}

	if (!bMine)
	{
		// 조종사 3D 미리보기 (홈 조종사 탭과 같은 스튜디오) — 상대 팀 아래 빈 자리
		UVerticalBox* PV = T->ConstructWidget<UVerticalBox>();
		Preview = CreateWidget<UFPGPilotPreview>(this, UFPGPilotPreview::StaticClass());
		if (AFPGPilotStudio* Studio = AFPGPilotStudio::Get(GetWorld())) { Preview->SetStudio(Studio); }
		UScaleBox* Fit = T->ConstructWidget<UScaleBox>();
		Fit->SetStretch(EStretch::ScaleToFit);
		Fit->AddChild(Preview);
		UVerticalBoxSlot* S = PV->AddChildToVerticalBox(Fit);
		S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		S->SetHorizontalAlignment(HAlign_Center);
		UTextBlock* Name = MakeDynText([this]()
		{
			const FFPGRoomPlayer* P = Me();
			const UFPGDataRegistry* R = Reg(this);
			const FFPGPilotRow* Row = (P && R) ? R->FindPilot(P->PilotId) : nullptr;
			return Row ? FText::Format(LOCTEXT("PvName", "{0} · {1}"), FText::FromString(Row->Callsign), FText::FromString(Row->DisplayName)) : FText::GetEmpty();
		}, Font(20.f, "Bold"), Ink());
		Name->SetJustification(ETextJustify::Center);
		PV->AddChildToVerticalBox(Name)->SetHorizontalAlignment(HAlign_Center);
		UVerticalBoxSlot* PS = V->AddChildToVerticalBox(MakePlate(T, PV, FMargin(8.f), Hex(TEXT("0A1A2E"), 0.40f), 12.f, Hex(TEXT("FFFFFF"), 0.08f)));
		PS->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		PS->SetPadding(FMargin(0.f, 14.f, 0.f, 0.f));
	}
	return V;
}

UWidget* UFPGTeamSelectWidget::BuildRoleRow()
{
	UWidgetTree* T = WidgetTree;
	UVerticalBox* V = T->ConstructWidget<UVerticalBox>();
	UHorizontalBox* H = T->ConstructWidget<UHorizontalBox>();
	for (int32 i = 0; i < RoleIds.Num(); ++i)
	{
		const FName Id = RoleIds[i];
		const FFPGTeamRoleRow* Row = RoleRow(this, Id);
		const FLinearColor C = RoleColor(this, Id);
		UVerticalBox* Cell = T->ConstructWidget<UVerticalBox>();
		UTextBlock* Short = MakeText(T, FText::FromString(Row ? Row->Short : Id.ToString()), Font(24.f, "Bold"), C);
		Short->SetJustification(ETextJustify::Center);
		Cell->AddChildToVerticalBox(Short)->SetHorizontalAlignment(HAlign_Center);
		UTextBlock* Cs = MakeText(T, FText::FromString(Row ? Row->Callsign : FString()), Font(16.f, "Medium"), InkSub());
		Cs->SetJustification(ETextJustify::Center);
		Cell->AddChildToVerticalBox(Cs)->SetHorizontalAlignment(HAlign_Center);
		Cell->AddChildToVerticalBox(MakeDynText([this, Id]()
		{
			const UFPGRoomSubsystem* R = Room();
			const FFPGRoomPlayer* P = Me();
			if (!R || !P) { return FText::GetEmpty(); }
			if (P->RoleId == Id) { return LOCTEXT("RoleMine", "내 역할"); }
			for (const FFPGRoomPlayer& X : R->GetState().Players)
			{
				if (X.Team == P->Team && X.RoleId == Id) { return FText::FromString(X.Nickname); }
			}
			return FText::GetEmpty();
		}, Font(14.f), InkSub()))->SetHorizontalAlignment(HAlign_Center);
		UWidget* B = MakeButton(Cell, [this, Id]()
		{
			if (UFPGRoomSubsystem* Rm = Room()) { Rm->RequestSetRole(Rm->GetLocalId(), Id); }
		}, [this, Id]() { const FFPGRoomPlayer* P = Me(); return P && P->RoleId == Id; },
			[this, Id]() { return CanEdit() && !IsRoleLocked(Id); }, EButtonKind::Normal, FMargin(8.f, 6.f));
		UHorizontalBoxSlot* S = H->AddChildToHorizontalBox(B);
		S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		S->SetPadding(FMargin(i == 0 ? 0.f : 8.f, 0.f, 0.f, 0.f));
	}
	V->AddChildToVerticalBox(H);

	// 고른 역할 설명
	UTextBlock* Desc = MakeDynText([this]()
	{
		const FFPGRoomPlayer* P = Me();
		const FFPGTeamRoleRow* R = P ? RoleRow(this, P->RoleId) : nullptr;
		if (!R) { return FText::GetEmpty(); }
		const FText Weapon = R->RoleItem.IsNone() ? LOCTEXT("NoWeapon", "기관총") : FText::Format(LOCTEXT("Weapon", "{0} + 기관총"), FPGItemVisuals::GetDisplayName(R->RoleItem));
		return FText::Format(LOCTEXT("RoleDesc", "{0}  —  {1}   ·   무장: {2}"), FText::FromString(R->DisplayName), FText::FromString(R->Summary), Weapon);
	}, Font(18.f), Ink());
	Desc->SetAutoWrapText(true);
	V->AddChildToVerticalBox(Desc)->SetPadding(FMargin(4.f, 8.f, 0.f, 0.f));
	return V;
}

UWidget* UFPGTeamSelectWidget::BuildCenter()
{
	UWidgetTree* T = WidgetTree;
	UVerticalBox* V = T->ConstructWidget<UVerticalBox>();
	const UFPGDataRegistry* R = Reg(this);
	const UFPGProfileSubsystem* Prof = UFPGProfileSubsystem::Get(this);

	if (RoleIds.Num() > 0)
	{
		V->AddChildToVerticalBox(MakeText(T, LOCTEXT("SecRole", "역할  —  팀마다 한 명씩"), Font(18.f, "Medium"), InkSub()))->SetPadding(FMargin(2.f, 0.f, 0.f, 6.f));
		V->AddChildToVerticalBox(BuildRoleRow())->SetPadding(FMargin(0.f, 0.f, 0.f, 14.f));
	}

	// 전투기 초상 격자 (5 열)
	V->AddChildToVerticalBox(MakeText(T, LOCTEXT("SecAircraft", "전투기  —  스탯 합계 100, 생김새와 성향만 다름"), Font(18.f, "Medium"), InkSub()))->SetPadding(FMargin(2.f, 0.f, 0.f, 6.f));
	{
		UUniformGridPanel* G = T->ConstructWidget<UUniformGridPanel>();
		G->SetSlotPadding(FMargin(0.f, 0.f, 8.f, 8.f));
		const int32 Cols = 5;
		for (int32 i = 0; i < AircraftIds.Num(); ++i)
		{
			const FName Id = AircraftIds[i];
			const bool bOpen = !Prof || Prof->IsAircraftUnlocked(Id);
			UVerticalBox* C = T->ConstructWidget<UVerticalBox>();
			UOverlay* Pic = T->ConstructWidget<UOverlay>();
			Pic->AddChildToOverlay(MakeThumb([Id]() { return Id; }, 176.f, 123.f));
			if (!bOpen)
			{
				UTextBlock* Lock = MakeText(T, FText::Format(LOCTEXT("AirLock", "잠김 Lv.{0}"), FText::AsNumber(Prof ? Prof->GetUnlockLevel(Id) : 0)), Font(18.f, "Bold"), Ink());
				UOverlaySlot* LS = Pic->AddChildToOverlay(MakePlate(T, Lock, FMargin(8.f, 2.f), Hex(TEXT("000000"), 0.6f), 6.f));
				LS->SetHorizontalAlignment(HAlign_Center);
				LS->SetVerticalAlignment(VAlign_Center);
			}
			C->AddChildToVerticalBox(Sized(T, Pic, 176.f, 123.f));
			UTextBlock* Nm = MakeText(T, AircraftName(Id), Font(18.f, "Bold"), Ink());
			Nm->SetJustification(ETextJustify::Center);
			C->AddChildToVerticalBox(Nm)->SetHorizontalAlignment(HAlign_Center);
			UWidget* B = MakeButton(C, [this, Id]()
			{
				if (UFPGRoomSubsystem* Rm = Room()) { Rm->RequestSetPick(Rm->GetLocalId(), NAME_None, Id, {}); }
			}, [this, Id]() { const FFPGRoomPlayer* P = Me(); return P && P->AircraftId == Id; },
				[this, bOpen]() { return bOpen && CanEdit(); }, EButtonKind::Normal, FMargin(4.f, 4.f));
			G->AddChildToUniformGrid(B, i / Cols, i % Cols)->SetHorizontalAlignment(HAlign_Center);
		}
		UVerticalBoxSlot* S = V->AddChildToVerticalBox(G);
		S->SetHorizontalAlignment(HAlign_Center);
	}

	V->AddChildToVerticalBox(T->ConstructWidget<USpacer>())->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	V->AddChildToVerticalBox(BuildBottomBar())->SetPadding(FMargin(0.f, 10.f, 0.f, 0.f));
	return V;
}

UWidget* UFPGTeamSelectWidget::BuildBottomBar()
{
	UWidgetTree* T = WidgetTree;
	const UFPGDataRegistry* R = Reg(this);
	const UFPGProfileSubsystem* Prof = UFPGProfileSubsystem::Get(this);
	UVerticalBox* Outer = T->ConstructWidget<UVerticalBox>();
	UHorizontalBox* H = T->ConstructWidget<UHorizontalBox>();

	// ── 아이템 N칸 (MOBA 화면의 소환사 주문 자리) — 칸을 누르면 바꿀 자리로 표시 ──
	{
		UVerticalBox* Box = T->ConstructWidget<UVerticalBox>();
		Box->AddChildToVerticalBox(MakeText(T, FText::Format(LOCTEXT("SecItems", "최초 아이템 {0}"), FText::AsNumber(ItemCount)), Font(16.f, "Medium"), InkSub()))
			->SetPadding(FMargin(2.f, 0.f, 0.f, 4.f));
		UHorizontalBox* Slots = T->ConstructWidget<UHorizontalBox>();
		for (int32 s = 0; s < ItemCount; ++s)
		{
			auto ItemAt = [this, s]() { const FFPGRoomPlayer* P = Me(); return (P && P->Items.IsValidIndex(s)) ? P->Items[s] : FName(NAME_None); };
			UVerticalBox* C = T->ConstructWidget<UVerticalBox>();
			C->AddChildToVerticalBox(Sized(T, MakeThumb(ItemAt, 96.f, 67.f), 96.f, 67.f));
			UTextBlock* Nm = MakeDynText([ItemAt]() { const FName Id = ItemAt(); return Id.IsNone() ? FText::GetEmpty() : FPGItemVisuals::GetDisplayName(Id); }, Font(14.f, "Bold"), Ink());
			Nm->SetJustification(ETextJustify::Center);
			C->AddChildToVerticalBox(Sized(T, Nm, 96.f, 0.f));
			UWidget* B = MakeButton(C, [this, ItemAt]()
			{
				const FName Id = ItemAt();
				if (!Id.IsNone() && CanEdit()) { PendingRemove = (PendingRemove == Id) ? NAME_None : Id; }
			}, [this, ItemAt]() { return !PendingRemove.IsNone() && PendingRemove == ItemAt(); },
				[this]() { return CanEdit(); }, EButtonKind::Normal, FMargin(4.f));
			Slots->AddChildToHorizontalBox(B)->SetPadding(FMargin(s == 0 ? 0.f : 6.f, 0.f, 0.f, 0.f));
		}
		Box->AddChildToVerticalBox(Slots);
		H->AddChildToHorizontalBox(Box)->SetPadding(FMargin(0.f, 0.f, 14.f, 0.f));
	}

	// ── 아이템 고르기 (작은 초상 격자) ──
	{
		UVerticalBox* Box = T->ConstructWidget<UVerticalBox>();
		Box->AddChildToVerticalBox(MakeDynText([this]()
		{
			return PendingRemove.IsNone() ? LOCTEXT("ItemHint", "아이템 — 누르면 가장 먼저 고른 것과 바뀝니다")
				: FText::Format(LOCTEXT("ItemSwap", "{0} 자리에 넣을 아이템을 고르세요"), FPGItemVisuals::GetDisplayName(PendingRemove));
		}, Font(16.f, "Medium"), InkSub()))->SetPadding(FMargin(2.f, 0.f, 0.f, 4.f));
		UUniformGridPanel* G = T->ConstructWidget<UUniformGridPanel>();
		G->SetSlotPadding(FMargin(0.f, 0.f, 4.f, 4.f));
		const int32 Cols = 7;
		for (int32 i = 0; i < ItemIds.Num(); ++i)
		{
			const FName Id = ItemIds[i];
			const FFPGItemRow* Row = R ? R->FindItem(Id) : nullptr;
			UVerticalBox* C = T->ConstructWidget<UVerticalBox>();
			C->AddChildToVerticalBox(Sized(T, MakeThumb([Id]() { return Id; }, 60.f, 42.f), 60.f, 42.f))->SetHorizontalAlignment(HAlign_Center);
			UTextBlock* Nm = MakeText(T, FPGItemVisuals::GetDisplayName(Id), Font(12.f, "Bold"), Row ? FPGItemVisuals::GradeColor(Row->Grade) : Ink());
			Nm->SetJustification(ETextJustify::Center);
			C->AddChildToVerticalBox(Sized(T, Nm, 72.f, 0.f));
			C->SetClipping(EWidgetClipping::ClipToBounds);
			UWidget* B = MakeButton(C, [this, Id]() { ToggleItem(Id); },
				[this, Id]() { const FFPGRoomPlayer* P = Me(); return P && P->Items.Contains(Id); },
				[this]() { return CanEdit(); }, EButtonKind::Normal, FMargin(3.f));
			G->AddChildToUniformGrid(B, i / Cols, i % Cols);
		}
		Box->AddChildToVerticalBox(G);
		H->AddChildToHorizontalBox(Box)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	}

	// ── 조종사 (외형만) ──
	{
		UVerticalBox* Box = T->ConstructWidget<UVerticalBox>();
		Box->AddChildToVerticalBox(MakeText(T, LOCTEXT("SecPilot", "조종사 (외형만)"), Font(16.f, "Medium"), InkSub()))->SetPadding(FMargin(2.f, 0.f, 0.f, 4.f));
		UUniformGridPanel* G = T->ConstructWidget<UUniformGridPanel>();
		G->SetSlotPadding(FMargin(0.f, 0.f, 4.f, 4.f));
		for (int32 i = 0; i < PilotIds.Num(); ++i)
		{
			const FName Id = PilotIds[i];
			const FFPGPilotRow* Row = R ? R->FindPilot(Id) : nullptr;
			const bool bOpen = !Prof || Prof->IsPilotUnlocked(Id);
			UTextBlock* Cs = MakeText(T, FText::FromString(Row ? Row->Callsign : Id.ToString()), Font(15.f, "Bold"),
				bOpen ? (Row ? FPGPilotAppearance::ParseGearColor(Row->SignatureColor, Ink(), Ink()) : Ink()) : InkSub());
			Cs->SetJustification(ETextJustify::Center);
			UWidget* B = MakeButton(Sized(T, Cs, 78.f, 0.f), [this, Id]()
			{
				if (UFPGRoomSubsystem* Rm = Room()) { Rm->RequestSetPick(Rm->GetLocalId(), Id, NAME_None, {}); }
			}, [this, Id]() { const FFPGRoomPlayer* P = Me(); return P && P->PilotId == Id; },
				[this, bOpen]() { return bOpen && CanEdit(); }, EButtonKind::Normal, FMargin(4.f, 6.f));
			G->AddChildToUniformGrid(B, i / 4, i % 4);
		}
		Box->AddChildToVerticalBox(G);
		H->AddChildToHorizontalBox(Box)->SetPadding(FMargin(14.f, 0.f, 14.f, 0.f));
	}

	// ── 출격 확정 (MOBA 화면의 확정 버튼 자리) ──
	{
		UVerticalBox* Box = T->ConstructWidget<UVerticalBox>();
		UTextBlock* Lbl = MakeDynText([this]()
		{
			const FFPGRoomPlayer* P = Me();
			return (P && P->bPicked) ? LOCTEXT("Confirmed", "확정됨") : LOCTEXT("Confirm", "출격 확정");
		}, Font(28.f, "Bold"), TextOnPrimary());
		Lbl->SetShadowColorAndOpacity(FLinearColor::Transparent);
		Lbl->SetJustification(ETextJustify::Center);
		Box->AddChildToVerticalBox(Sized(T, MakeButton(Lbl, [this]()
		{
			if (UFPGRoomSubsystem* Rm = Room()) { Rm->RequestConfirmPick(Rm->GetLocalId()); }
		}, nullptr, [this]() { return CanEdit(); }, EButtonKind::Primary, FMargin(24.f, 18.f)), 240.f, 0.f));
		UTextBlock* Hint = MakeDynText([this]()
		{
			const UFPGRoomSubsystem* Rm = Room();
			const FFPGRoomPlayer* P = Me();
			if (!Rm || !P) { return FText::GetEmpty(); }
			int32 Done = 0;
			for (const FFPGRoomPlayer& X : Rm->GetState().Players) { Done += X.bPicked ? 1 : 0; }
			return P->bPicked
				? FText::Format(LOCTEXT("HintWait", "확정 {0}/{1} — 모두 확정하면 바로 출격"), FText::AsNumber(Done), FText::AsNumber(Rm->GetState().Players.Num()))
				: LOCTEXT("HintPick", "시간이 끝나면 지금 고른 대로 출격");
		}, Font(15.f), InkSub());
		Hint->SetAutoWrapText(true);
		Hint->SetJustification(ETextJustify::Center);
		Box->AddChildToVerticalBox(Sized(T, Hint, 240.f, 0.f))->SetPadding(FMargin(0.f, 6.f, 0.f, 0.f));
		H->AddChildToHorizontalBox(Box)->SetVerticalAlignment(VAlign_Center);
	}

	Outer->AddChildToVerticalBox(MakePlate(T, H, FMargin(14.f, 10.f), Hex(TEXT("0A1424"), 0.85f), 12.f, Gold() * FLinearColor(1, 1, 1, 0.35f), 1.f));
	return Outer;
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
	if (bActive) { RefreshThumbs(); }
	for (TFunction<void()>& F : TickHooks) { F(); }
}

#undef LOCTEXT_NAMESPACE
