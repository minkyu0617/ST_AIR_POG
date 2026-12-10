#include "UI/FPGTeamSelectWidget.h"
#include "Core/Audio/FPGSounds.h"

#include "Core/Services/FPGDataRegistry.h"
#include "Core/Services/FPGProfileSubsystem.h"
#include "Core/Services/FPGProfileSave.h"
#include "Core/Types/FPGDataRowTypes.h"
#include "Flight/FPGAircraftPortraits.h"
#include "Gameplay/FPGTeamBattle.h"
#include "Items/FPGItemPhotoBooth.h"
#include "Items/FPGItemVisuals.h"
#include "Net/FPGRoomSubsystem.h"
#include "Pilots/FPGPilotAppearance.h"
#include "Pilots/FPGPilotStudio.h"
#include "UI/FPGPilotPreview.h"
#include "UI/FPGMenuWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Brushes/SlateColorBrush.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/EditableTextBox.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ScaleBox.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/Spacer.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/WidgetSwitcher.h"
#include "Components/WrapBox.h"
#include "Components/WrapBoxSlot.h"
#include "Engine/GameInstance.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"

#define LOCTEXT_NAMESPACE "FPGTeamSelect"

using namespace FPGHud;
using namespace FPGUi;

namespace
{
	// ── 이 화면 전용 색 (시각 스타일 — P5 대상 아님) ──
	FLinearColor Gold(float A = 1.f)  { return Hex(TEXT("D8B46A"), A); }
	FLinearColor TitleInk()           { return Hex(TEXT("F0E6D2")); }
	FLinearColor Backdrop()           { return Hex(TEXT("060B14")); }
	FLinearColor Mute()               { return Hex(TEXT("8FA3B8")); }

	constexpr float ColumnW = 440.f;
	constexpr float SlotH = 116.f;
	constexpr float CircleD = 84.f;
	constexpr float CenterW = 900.f;
	constexpr float TileW = 132.f;
	constexpr float PortraitPx = 118.f;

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

	FLinearColor RoleColor(const FFPGTeamRoleRow* Row)
	{
		return (Row && Row->Color.Len() == 6) ? Hex(*Row->Color) : Gold();
	}

	/** 원형 칸·버튼 안의 두 글자 약칭 — "정찰" */
	FText RoleGlyph(const FFPGTeamRoleRow* Row)
	{
		return FText::FromString(Row && !Row->Short.IsEmpty() ? Row->Short : FString(TEXT("?")));
	}

	/** "센티널 (정찰기)" */
	FText RoleTitle(const FFPGTeamRoleRow* Row, bool bHidden = false)
	{
		if (bHidden) { return LOCTEXT("RoleHidden", "역할 비공개"); }
		if (!Row) { return LOCTEXT("RoleNone", "역할 없음"); }
		return FText::FromString(Row->DisplayName);
	}

	/** 수치 열을 짧은 문구로 — "탐지 50 km · 부분 스텔스 탐지 · 골인 가능 · 전용 무기 …" (DT_TeamRole · DT_Item) */
	FText RoleStats(const FFPGTeamRoleRow* Row)
	{
		if (!Row) { return FText::GetEmpty(); }
		TArray<FText> Parts;
		Parts.Add(FText::Format(LOCTEXT("StDetect", "탐지 {0} km"), FText::AsNumber(Row->DetectRangeM / 1000.f)));
		if (Row->Stealth == TEXT("Full")) { Parts.Add(LOCTEXT("StStealthFull", "완전 스텔스")); }
		else if (Row->Stealth == TEXT("Partial"))
		{
			Parts.Add(Row->RevealNearEnemyBaseM > 0.f
				? FText::Format(LOCTEXT("StStealthPart", "스텔스 (상대 정찰기 범위·상대 거점 {0} km 안에선 드러남)"), FText::AsNumber(Row->RevealNearEnemyBaseM / 1000.f))
				: LOCTEXT("StStealthPart0", "스텔스 (상대 정찰기에게는 드러남)"));
		}
		if (Row->SeesPartialStealth) { Parts.Add(LOCTEXT("StSees", "선봉기 스텔스 탐지")); }
		if (Row->CanCapture) { Parts.Add(LOCTEXT("StCapture", "거점 골인 가능")); }
		if (!Row->RoleItem.IsNone()) { Parts.Add(FText::Format(LOCTEXT("StItem", "전용 무기: {0}"), FPGItemVisuals::GetDisplayName(Row->RoleItem))); }
		return FText::Join(LOCTEXT("StSep", "  ·  "), Parts);
	}

	/** 텍스처 그림 브러시 — 흰 색조 (기존 브러시 색이 곱해지지 않게 새로 만듭니다). */
	FSlateBrush TexBrush(UObject* Tex, float W, float H)
	{
		FSlateBrush B;
		B.SetResourceObject(Tex);
		B.ImageSize = FVector2D(W, H);
		B.TintColor = FSlateColor(FLinearColor::White);
		return B;
	}

	UImage* Solid(UWidgetTree* T, const FLinearColor& C)
	{
		UImage* I = T->ConstructWidget<UImage>();
		I->SetBrush(FSlateColorBrush(FLinearColor::White));
		I->SetColorAndOpacity(C);
		return I;
	}

	/** 가는 금색 선 */
	UWidget* Line(UWidgetTree* T, float W, float H, float Alpha = 0.45f)
	{
		return Sized(T, Solid(T, Gold(Alpha)), W, H);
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

// ─────────────────────────────────────────────────────────────
// 상태 읽기
// ─────────────────────────────────────────────────────────────

UFPGRoomSubsystem* UFPGTeamSelectWidget::Room() const { return UFPGRoomSubsystem::Get(this); }

const FFPGRoomPlayer* UFPGTeamSelectWidget::Me() const
{
	const UFPGRoomSubsystem* R = Room();
	return R ? R->FindPlayer(R->GetLocalId()) : nullptr;
}

const FFPGRoomPlayer* UFPGTeamSelectWidget::NthOfTeam(int32 Team, int32 k) const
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

FName UFPGTeamSelectWidget::RoleOf(const FFPGRoomPlayer* P) const
{
	return P ? P->RoleId : NAME_None;
}

int32 UFPGTeamSelectWidget::MyTeam() const
{
	const FFPGRoomPlayer* P = Me();
	return P ? P->Team : 0;
}

bool UFPGTeamSelectWidget::CanEdit() const
{
	const UFPGRoomSubsystem* R = Room();
	const FFPGRoomPlayer* P = Me();
	return R && P && R->GetState().Lock == EFPGRoomLock::Selecting && !P->bPicked;
}

FSlateBrush UFPGTeamSelectWidget::CircleBrush(UObject* Texture, float Size, const FLinearColor& Outline, float OutlineWidth) const
{
	FSlateBrush B;
	B.DrawAs = ESlateBrushDrawType::RoundedBox;
	B.SetResourceObject(Texture);
	B.ImageSize = FVector2D(Size, Size);
	B.TintColor = FSlateColor(Texture ? FLinearColor::White : Hex(TEXT("0E1C2E")));
	B.OutlineSettings = FSlateBrushOutlineSettings(FVector4(Size * 0.5f, Size * 0.5f, Size * 0.5f, Size * 0.5f), FSlateColor(Outline), OutlineWidth);
	B.OutlineSettings.RoundingType = ESlateBrushRoundingType::HalfHeightRadius;
	return B;
}

// ─────────────────────────────────────────────────────────────
// 요청
// ─────────────────────────────────────────────────────────────

void UFPGTeamSelectWidget::SetActive(bool bInActive)
{
	if (bActive == bInActive) { return; }
	bActive = bInActive;
	StudioShown.Reset();
	HeroShown = NAME_None;
	if (bActive)
	{
		// 새로 열릴 때마다 처음 상태로 — 전투기 격자
		ItemSlotEditing = -1;
		// 출격 준비 화면이 열리는 순간 — 전투기 HUD 타깃 스캔 (docs/18 UI 스캔 ③)
		FPGSounds::Play2D(this, EFPGSfx::UI_Scan_HUD, 1.f, 1.f, /*bUI=*/true);
	}
	if (AFPGPilotStudio* S = Preview ? Preview->GetStudio() : nullptr) { S->SetLive(bActive); }
}

void UFPGTeamSelectWidget::NativeDestruct()
{
	SetActive(false);
	Super::NativeDestruct();
}

void UFPGTeamSelectWidget::PickItemInto(int32 ItemSlot, FName ItemId)
{
	UFPGRoomSubsystem* R = Room();
	const FFPGRoomPlayer* P = Me();
	if (!R || !P || !CanEdit() || ItemSlot < 0) { return; }
	TArray<FName> Items = P->Items;
	const int32 Existing = Items.IndexOfByKey(ItemId);
	if (Items.IsValidIndex(ItemSlot))
	{
		// 다른 칸에 이미 있으면 두 칸을 맞바꿉니다 (같은 아이템 둘은 규칙 위반).
		if (Existing != INDEX_NONE && Existing != ItemSlot) { Items[Existing] = Items[ItemSlot]; }
		Items[ItemSlot] = ItemId;
	}
	else if (Existing == INDEX_NONE)
	{
		Items.Add(ItemId);
	}
	R->RequestSetPick(R->GetLocalId(), NAME_None, NAME_None, Items);
}

void UFPGTeamSelectWidget::StepPilot(int32 Dir)
{
	UFPGRoomSubsystem* R = Room();
	const FFPGRoomPlayer* P = Me();
	const UFPGProfileSubsystem* Prof = UFPGProfileSubsystem::Get(this);
	if (!R || !P || !CanEdit() || PilotIds.Num() == 0) { return; }
	int32 i = FMath::Max(0, PilotIds.IndexOfByKey(P->PilotId));
	for (int32 n = 0; n < PilotIds.Num(); ++n)
	{
		i = (i + Dir + PilotIds.Num()) % PilotIds.Num();
		if (!Prof || Prof->IsPilotUnlocked(PilotIds[i])) { break; }
	}
	R->RequestSetPick(R->GetLocalId(), PilotIds[i], NAME_None, {});
}

void UFPGTeamSelectWidget::OnSearchChanged(const FText& Text)
{
	SearchText = Text.ToString().TrimStartAndEnd();
	const UFPGDataRegistry* R = Reg(this);
	for (const TPair<FName, TObjectPtr<UWidget>>& T : AircraftTiles)
	{
		if (!T.Value) { continue; }
		bool bShow = SearchText.IsEmpty();
		if (!bShow)
		{
			// 영문 이름(Falcon)·ID 둘 다 찾습니다. 한글 기체 이름은 아직 없음 (TODO(M2): 문자열 테이블 NameKey).
			bShow = AircraftName(T.Key).ToString().Contains(SearchText) || T.Key.ToString().Contains(SearchText);
			(void)R;
		}
		T.Value->SetVisibility(bShow ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}
}

// ─────────────────────────────────────────────────────────────
// 트리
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

	UCanvasPanel* Root = T->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("TeamSelectRoot"));
	T->RootWidget = Root;
	auto Place = [Root](UWidget* W, const FAnchors& A, const FVector2D& Align, const FVector2D& Pos, const FVector2D& Size)
	{
		UCanvasPanelSlot* S = Root->AddChildToCanvas(W);
		S->SetAnchors(A);
		S->SetAlignment(Align);
		S->SetPosition(Pos);
		if (Size.X > 0.f) { S->SetSize(Size); } else { S->SetAutoSize(true); }
		return S;
	};

	// ── 배경: 짙은 남색 · 가운데 원형 빛 · 금색 고리 · 고른 기체 대표 그림 ──
	{
		UCanvasPanelSlot* S = Root->AddChildToCanvas(Solid(T, Backdrop()));
		S->SetAnchors(FAnchors(0.f, 0.f, 1.f, 1.f));
		S->SetOffsets(FMargin(0.f));

		UImage* Glow = T->ConstructWidget<UImage>();
		Glow->SetBrush(RoundedBrush(Hex(TEXT("17304F"), 0.55f), 560.f));
		Place(Glow, FAnchors(0.5f, 0.5f), FVector2D(0.5f, 0.5f), FVector2D(0.f, -30.f), FVector2D(1120.f, 1120.f));

		HeroImage = T->ConstructWidget<UImage>();
		HeroImage->SetRenderOpacity(0.38f);
		HeroImage->SetVisibility(ESlateVisibility::HitTestInvisible);
		Place(HeroImage, FAnchors(0.5f, 0.5f), FVector2D(0.5f, 0.5f), FVector2D(0.f, -40.f), FVector2D(1500.f, 750.f));

		UImage* Ring = T->ConstructWidget<UImage>();
		Ring->SetBrush(RoundedBrush(FLinearColor::Transparent, 470.f, Gold(0.22f), 2.f));
		Ring->SetVisibility(ESlateVisibility::HitTestInvisible);
		Place(Ring, FAnchors(0.5f, 0.5f), FVector2D(0.5f, 0.5f), FVector2D(0.f, -40.f), FVector2D(940.f, 940.f));

		// 양옆 기둥 — 팀 목록 뒤를 조금 더 어둡게
		UImage* L = Solid(T, Hex(TEXT("02060C"), 0.55f));
		UCanvasPanelSlot* LS = Root->AddChildToCanvas(L);
		LS->SetAnchors(FAnchors(0.f, 0.f, 0.f, 1.f));
		LS->SetOffsets(FMargin(0.f, 0.f, ColumnW + 56.f, 0.f));
		UImage* Rr = Solid(T, Hex(TEXT("02060C"), 0.55f));
		UCanvasPanelSlot* RS = Root->AddChildToCanvas(Rr);
		RS->SetAnchors(FAnchors(1.f, 0.f, 1.f, 1.f));
		RS->SetAlignment(FVector2D(1.f, 0.f));
		RS->SetOffsets(FMargin(0.f, 0.f, ColumnW + 56.f, 0.f));
	}

	Place(BuildHeader(), FAnchors(0.5f, 0.f), FVector2D(0.5f, 0.f), FVector2D(0.f, 14.f), FVector2D::ZeroVector);

	// 왼쪽 위 — 모드 · 우리 팀
	{
		UVerticalBox* V = T->ConstructWidget<UVerticalBox>();
		V->AddChildToVerticalBox(MakeText(T, LOCTEXT("ModeLine", "5 : 5 팀전  ·  7판 4선승"), Font(20.f), Mute()));
		V->AddChildToVerticalBox(MakeDynText([this]()
		{
			return FText::Format(LOCTEXT("MyTeamLine", "{0} 팀  —  우리 팀"), TeamNameOf(this, MyTeam()));
		}, Font(24.f, "Bold"), Ink()));
		UTextBlock* TeamText = Cast<UTextBlock>(V->GetChildAt(1));
		Updaters.Add([this, TeamText]() { if (TeamText) { TeamText->SetColorAndOpacity(FSlateColor(TeamColorOf(this, MyTeam()))); } });
		Place(V, FAnchors(0.f, 0.f), FVector2D(0.f, 0.f), FVector2D(32.f, 22.f), FVector2D::ZeroVector);
	}
	// 오른쪽 위 — 확정 수
	{
		UVerticalBox* V = T->ConstructWidget<UVerticalBox>();
		UTextBlock* A = MakeDynText([this]()
		{
			const UFPGRoomSubsystem* R = Room();
			int32 Done = 0, All = 0;
			if (R) { for (const FFPGRoomPlayer& X : R->GetState().Players) { Done += X.bPicked ? 1 : 0; ++All; } }
			return FText::Format(LOCTEXT("DoneLine", "확정  {0} / {1}"), FText::AsNumber(Done), FText::AsNumber(All));
		}, Font(24.f, "Bold"), TitleInk());
		A->SetJustification(ETextJustify::Right);
		V->AddChildToVerticalBox(A)->SetHorizontalAlignment(HAlign_Right);
		UTextBlock* B = MakeText(T, LOCTEXT("DoneSub", "모두 확정하면 바로 출격합니다"), Font(20.f), Mute());
		B->SetJustification(ETextJustify::Right);
		V->AddChildToVerticalBox(B)->SetHorizontalAlignment(HAlign_Right);
		Place(V, FAnchors(1.f, 0.f), FVector2D(1.f, 0.f), FVector2D(-32.f, 22.f), FVector2D::ZeroVector);
	}

	Place(BuildTeamColumn(true), FAnchors(0.f, 0.f), FVector2D(0.f, 0.f), FVector2D(28.f, 110.f), FVector2D(ColumnW, SlotH * 5.f + 8.f));
	Place(BuildTeamColumn(false), FAnchors(1.f, 0.f), FVector2D(1.f, 0.f), FVector2D(-28.f, 110.f), FVector2D(ColumnW, SlotH * 5.f + 8.f));
	Place(BuildCenter(), FAnchors(0.5f, 0.f), FVector2D(0.5f, 0.f), FVector2D(0.f, 104.f), FVector2D(CenterW, 740.f));
	Place(BuildBottomBar(), FAnchors(0.5f, 1.f), FVector2D(0.5f, 1.f), FVector2D(0.f, -18.f), FVector2D(1040.f, 200.f));

	// 왼쪽 아래 — 안내 (챔피언 선택 화면의 채팅 자리)
	{
		UTextBlock* Hint = MakeDynText([this]()
		{
			const UFPGRoomSubsystem* Rm = Room();
			const FFPGRoomPlayer* P = Me();
			if (!Rm || !P) { return FText::GetEmpty(); }
			if (P->bPicked) { return LOCTEXT("HintWait", "확정했습니다. 모두 확정하면 바로 출격합니다."); }
			return LOCTEXT("HintPick", "시간이 끝나면 지금 고른 대로 출격합니다. 경기 중엔 아이템만 판 사이에 바꿀 수 있습니다.");
		}, Font(20.f), InkSub());
		Hint->SetAutoWrapText(true);
		Place(MakePlate(T, Hint, FMargin(16.f, 12.f), Hex(TEXT("02060C"), 0.75f), 2.f, Gold(0.30f), 1.f),
			FAnchors(0.f, 1.f), FVector2D(0.f, 1.f), FVector2D(28.f, -24.f), FVector2D(396.f, 132.f));
	}
}

UWidget* UFPGTeamSelectWidget::BuildHeader()
{
	UWidgetTree* T = WidgetTree;
	UHorizontalBox* H = T->ConstructWidget<UHorizontalBox>();
	H->AddChildToHorizontalBox(Line(T, 300.f, 2.f))->SetVerticalAlignment(VAlign_Center);
	UVerticalBox* V = T->ConstructWidget<UVerticalBox>();
	UTextBlock* Title = MakeDynText([this]()
	{
		const FFPGRoomPlayer* P = Me();
		return (P && P->bPicked) ? LOCTEXT("TitleDone", "출격 대기 중") : LOCTEXT("Title", "역할과 전투기를 고르세요!");
	}, Font(32.f, "Bold"), TitleInk());
	Title->SetJustification(ETextJustify::Center);
	V->AddChildToVerticalBox(Title)->SetHorizontalAlignment(HAlign_Center);
	UTextBlock* Num = MakeDynText([this]()
	{
		const UFPGRoomSubsystem* R = Room();
		return R ? FText::AsNumber(FMath::Max(0, FMath::CeilToInt(R->GetState().SelectIn))) : FText::GetEmpty();
	}, Numeric(46.f), Ink());
	Num->SetJustification(ETextJustify::Center);
	V->AddChildToVerticalBox(Num)->SetHorizontalAlignment(HAlign_Center);
	Updaters.Add([this, Num]()
	{
		// 10초 아래면 주황
		const UFPGRoomSubsystem* R = Room();
		const bool bLow = R && R->GetState().SelectIn <= 10.f;
		Num->SetColorAndOpacity(FSlateColor(bLow ? Lock() : Ink()));
	});
	H->AddChildToHorizontalBox(V)->SetPadding(FMargin(28.f, 0.f));
	H->AddChildToHorizontalBox(Line(T, 300.f, 2.f))->SetVerticalAlignment(VAlign_Center);
	return H;
}

UWidget* UFPGTeamSelectWidget::BuildTeamColumn(bool bMine)
{
	UWidgetTree* T = WidgetTree;
	UVerticalBox* V = T->ConstructWidget<UVerticalBox>();
	V->AddChildToVerticalBox(Line(T, ColumnW, 1.f, 0.30f));
	for (int32 k = 0; k < 5; ++k)
	{
		V->AddChildToVerticalBox(Sized(T, BuildSlot(bMine, k), ColumnW, SlotH - 1.f));
		V->AddChildToVerticalBox(Line(T, ColumnW, 1.f, 0.30f));
	}
	return V;
}

UWidget* UFPGTeamSelectWidget::BuildSlot(bool bMine, int32 k)
{
	UWidgetTree* T = WidgetTree;
	auto Who = [this, bMine, k]() -> const FFPGRoomPlayer*
	{
		const int32 Team = bMine ? MyTeam() : (MyTeam() == 0 ? 1 : 0);
		return NthOfTeam(Team, k);
	};
	// 이 자리 참가자의 역할 (RequestSetRole 로 바뀜)
	// 상대 팀 역할은 숨깁니다 (D-40 — 상대 역할을 보고 카운터 픽하지 못하게). 상대 칸은 "?" · "역할 비공개"
	auto RoleRow = [this, Who, bMine]() -> const FFPGTeamRoleRow*
	{
		if (!bMine) { return nullptr; }
		const UFPGDataRegistry* R = Reg(this);
		const FFPGRoomPlayer* P = Who();
		return (R && P) ? R->FindTeamRole(P->RoleId) : nullptr;
	};

	UHorizontalBox* H = T->ConstructWidget<UHorizontalBox>();

	// 역할 색 띠 (바깥쪽)
	UImage* Bar = Solid(T, FLinearColor::Transparent);
	UWidget* BarBox = Sized(T, Bar, 4.f, CircleD);

	// 원형 초상 — 고른 기체(상대는 확정 후), 아니면 역할 아이콘
	UOverlay* Circle = T->ConstructWidget<UOverlay>();
	UImage* Face = T->ConstructWidget<UImage>();
	Face->SetBrush(CircleBrush(nullptr, CircleD, Gold(0.5f), 2.f));
	Circle->AddChildToOverlay(Sized(T, Face, CircleD, CircleD));
	UTextBlock* Glyph = MakeDynText([RoleRow]() { return RoleGlyph(RoleRow()); }, Font(26.f, "Bold"), Gold());
	UOverlaySlot* GS = Circle->AddChildToOverlay(Glyph);
	GS->SetHorizontalAlignment(HAlign_Center);
	GS->SetVerticalAlignment(VAlign_Center);

	// 글자 — 상태(금색) · 역할 · 이름
	UVerticalBox* Txt = T->ConstructWidget<UVerticalBox>();
	const ETextJustify::Type J = bMine ? ETextJustify::Left : ETextJustify::Right;
	const EHorizontalAlignment HA = bMine ? HAlign_Left : HAlign_Right;
	UTextBlock* Status = MakeDynText([this, Who, bMine]()
	{
		const FFPGRoomPlayer* P = Who();
		if (!P) { return FText::GetEmpty(); }
		const bool bMe = Room() && P->Id == Room()->GetLocalId();
		if (P->bPicked) { return bMe ? LOCTEXT("StMeDone", "확정 — 출격 대기") : LOCTEXT("StDone", "확정"); }
		return bMe ? LOCTEXT("StMePick", "전투기 선택 중") : (bMine ? LOCTEXT("StAllyPick", "고르는 중") : LOCTEXT("StEnemyPick", "고르는 중…"));
	}, Font(20.f, "Bold"), Gold());
	Status->SetJustification(J);
	Txt->AddChildToVerticalBox(Status)->SetHorizontalAlignment(HA);
	UTextBlock* RoleT = MakeDynText([RoleRow, bMine]() { return RoleTitle(RoleRow(), !bMine); }, Font(24.f, "Bold"), Ink());
	RoleT->SetJustification(J);
	Txt->AddChildToVerticalBox(RoleT)->SetHorizontalAlignment(HA);
	UTextBlock* Name = MakeDynText([this, Who, bMine]()
	{
		const FFPGRoomPlayer* P = Who();
		if (!P) { return LOCTEXT("Empty", "빈 자리"); }
		const bool bMe = Room() && P->Id == Room()->GetLocalId();
		const FString Nick = P->Nickname.IsEmpty() ? FString(TEXT("PILOT")) : P->Nickname;
		// 상대 팀이 무엇을 고르는지는 확정 전까지 숨깁니다 (카운터 픽 방지).
		if (!bMine && !P->bPicked) { return FText::FromString(Nick); }
		return FText::Format(LOCTEXT("SlotName", "{0}{1}  ·  {2}"), FText::FromString(Nick),
			bMe ? LOCTEXT("MeTag", " (나)") : FText::GetEmpty(), AircraftName(P->AircraftId));
	}, Font(20.f), Mute());
	Name->SetJustification(J);
	Txt->AddChildToVerticalBox(Name)->SetHorizontalAlignment(HA);
	Txt->SetClipping(EWidgetClipping::ClipToBounds);

	UTextBlock* Check = MakeText(T, LOCTEXT("Check", "✔"), Font(26.f, "Bold"), Climb());

	auto AddH = [H](UWidget* W, const FMargin& Pad, bool bFill = false)
	{
		UHorizontalBoxSlot* S = H->AddChildToHorizontalBox(W);
		S->SetVerticalAlignment(VAlign_Center);
		S->SetPadding(Pad);
		if (bFill) { S->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); }
	};
	if (bMine)
	{
		AddH(BarBox, FMargin(0.f, 0.f, 12.f, 0.f));
		AddH(Circle, FMargin(0.f, 0.f, 16.f, 0.f));
		AddH(Txt, FMargin(0.f), true);
		AddH(Check, FMargin(8.f, 0.f, 12.f, 0.f));
	}
	else
	{
		AddH(Check, FMargin(12.f, 0.f, 8.f, 0.f));
		AddH(Txt, FMargin(0.f), true);
		AddH(Circle, FMargin(16.f, 0.f, 0.f, 0.f));
		AddH(BarBox, FMargin(12.f, 0.f, 0.f, 0.f));
	}

	UBorder* Bg = MakePlate(T, H, FMargin(0.f), FLinearColor::Transparent, 0.f, FLinearColor::Transparent, 0.f);
	Bg->SetVerticalAlignment(VAlign_Center);

	// 매 틱: 초상 그림 · 확정 표시 · 내 자리 강조
	struct FCache { UObject* Tex = nullptr; bool bPicked = false; bool bMe = false; bool bInit = false; };
	TSharedPtr<FCache> Cache = MakeShared<FCache>();
	Updaters.Add([this, Who, RoleRow, bMine, Face, Glyph, Check, Bar, Bg, Cache]()
	{
		const FLinearColor RC = RoleColor(RoleRow());
		Glyph->SetColorAndOpacity(FSlateColor(RC));
		Bar->SetColorAndOpacity(RoleRow() ? RC : FLinearColor::Transparent);
		const FFPGRoomPlayer* P = Who();
		const bool bMe = P && Room() && P->Id == Room()->GetLocalId();
		const bool bPicked = P && P->bPicked;
		UObject* Tex = nullptr;
		const bool bShowPick = P && !P->AircraftId.IsNone() && (bMine || P->bPicked);
		if (bShowPick && bActive)
		{
			if (AFPGAircraftPortraits* S = AFPGAircraftPortraits::Get(GetWorld())) { Tex = S->GetPortrait(P->AircraftId); }
		}
		Check->SetVisibility(bPicked ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
		if (Cache->bInit && Cache->Tex == Tex && Cache->bPicked == bPicked && Cache->bMe == bMe) { return; }
		Cache->bInit = true; Cache->Tex = Tex; Cache->bPicked = bPicked; Cache->bMe = bMe;
		Face->SetBrush(CircleBrush(Tex, CircleD, bMe ? Gold() : (bPicked ? Gold(0.8f) : Gold(0.35f)), bMe ? 3.f : 2.f));
		Face->SetRenderOpacity((Tex && !bPicked && !bMe) ? 0.6f : 1.f);
		Glyph->SetVisibility(Tex ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
		Bg->SetBrush(RoundedBrush(bMe ? Gold(0.12f) : FLinearColor::Transparent, 0.f));
	});
	return Bg;
}

UWidget* UFPGTeamSelectWidget::BuildCenter()
{
	UWidgetTree* T = WidgetTree;
	UVerticalBox* V = T->ConstructWidget<UVerticalBox>();

	// ── 역할 아이콘 줄 · 검색 ──
	{
		UHorizontalBox* H = T->ConstructWidget<UHorizontalBox>();
		const UFPGDataRegistry* R = Reg(this);
		H->AddChildToHorizontalBox(MakeText(T, LOCTEXT("RolesLabel", "역할"), Font(22.f, "Bold"), TitleInk()))
			->SetVerticalAlignment(VAlign_Center);
		if (R)
		{
			for (const FName& RoleId : R->GetTeamRoleIds())
			{
				const FFPGTeamRoleRow* Row = R->FindTeamRole(RoleId);
				// 역할 버튼 — 약칭(색) + 콜사인. 누르면 그 역할로 (팀원이 사람이거나 확정했으면 못 고름)
				UVerticalBox* Bx = T->ConstructWidget<UVerticalBox>();
				UTextBlock* G = MakeText(T, RoleGlyph(Row), Font(22.f, "Bold"), RoleColor(Row));
				G->SetJustification(ETextJustify::Center);
				Bx->AddChildToVerticalBox(G)->SetHorizontalAlignment(HAlign_Center);
				UTextBlock* Cs = MakeText(T, FText::FromString(Row ? Row->Callsign : FString()), Font(20.f), Mute());
				Cs->SetJustification(ETextJustify::Center);
				Bx->AddChildToVerticalBox(Cs)->SetHorizontalAlignment(HAlign_Center);
				UWidget* B = MakeButton(Bx, [this, RoleId]()
				{
					if (UFPGRoomSubsystem* Rm = Room()) { Rm->RequestSetRole(Rm->GetLocalId(), RoleId); }
				}, [this, RoleId]() { return RoleOf(Me()) == RoleId; },
					[this, RoleId]() { return CanEdit() && (RoleOf(Me()) == RoleId || !IsRoleLocked(RoleId)); }, EButtonKind::Tile, FMargin(0.f, 3.f));
				B->SetToolTipText(Row ? FText::Format(LOCTEXT("RoleTip", "{0}\n{1}"), RoleTitle(Row), FText::FromString(Row->Summary)) : FText::GetEmpty());
				H->AddChildToHorizontalBox(Sized(T, B, 116.f, 62.f))->SetPadding(FMargin(8.f, 0.f, 0.f, 0.f));
			}
		}
		H->AddChildToHorizontalBox(T->ConstructWidget<USpacer>())->SetSize(FSlateChildSize(ESlateSizeRule::Fill));

		UEditableTextBox* Box = T->ConstructWidget<UEditableTextBox>();
		FEditableTextBoxStyle St = FCoreStyle::Get().GetWidgetStyle<FEditableTextBoxStyle>("NormalEditableTextBox");
		St.SetBackgroundImageNormal(RoundedBrush(Hex(TEXT("02060C"), 0.85f), 2.f, Gold(0.35f), 1.f));
		St.SetBackgroundImageHovered(RoundedBrush(Hex(TEXT("02060C"), 0.90f), 2.f, Gold(0.7f), 1.f));
		St.SetBackgroundImageFocused(RoundedBrush(Hex(TEXT("02060C"), 0.95f), 2.f, Gold(), 1.5f));
		St.SetBackgroundImageReadOnly(RoundedBrush(Hex(TEXT("02060C"), 0.5f), 2.f));
		St.SetFont(Font(20.f));
		St.SetForegroundColor(FSlateColor(Ink()));
		St.SetFocusedForegroundColor(FSlateColor(Ink()));
		St.SetBackgroundColor(FSlateColor(FLinearColor::White));
		St.SetPadding(FMargin(14.f, 8.f));
		Box->SetWidgetStyle(St);
		Box->SetHintText(LOCTEXT("Search", "⌕  검색"));
		Box->OnTextChanged.AddDynamic(this, &UFPGTeamSelectWidget::OnSearchChanged);
		H->AddChildToHorizontalBox(Sized(T, Box, 196.f, 46.f))->SetVerticalAlignment(VAlign_Center);
		V->AddChildToVerticalBox(H)->SetPadding(FMargin(0.f, 0.f, 0.f, 10.f));
	}
	V->AddChildToVerticalBox(Line(T, CenterW, 1.f, 0.35f))->SetPadding(FMargin(0.f, 0.f, 0.f, 16.f));

	CenterSwitch = T->ConstructWidget<UWidgetSwitcher>();
	CenterSwitch->AddChild(BuildAircraftGrid());
	CenterSwitch->AddChild(BuildItemGrid());
	V->AddChildToVerticalBox(CenterSwitch)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	Updaters.Add([this]() { if (CenterSwitch) { CenterSwitch->SetActiveWidgetIndex(ItemSlotEditing >= 0 ? 1 : 0); } });

	V->AddChildToVerticalBox(BuildRoleCard())->SetPadding(FMargin(0.f, 12.f, 0.f, 0.f));
	return V;
}

UWidget* UFPGTeamSelectWidget::BuildAircraftGrid()
{
	UWidgetTree* T = WidgetTree;
	UScrollBox* Scroll = T->ConstructWidget<UScrollBox>();
	UWrapBox* Wrap = T->ConstructWidget<UWrapBox>();
	Wrap->SetInnerSlotPadding(FVector2D(14.f, 14.f));
	Wrap->SetHorizontalAlignment(HAlign_Center);
	const UFPGDataRegistry* R = Reg(this);
	const UFPGProfileSubsystem* Prof = UFPGProfileSubsystem::Get(this);
	for (const FName& Id : AircraftIds)
	{
		const bool bOpen = !Prof || Prof->IsAircraftUnlocked(Id);
		const FFPGAircraftRow* Row = R ? R->FindAircraft(Id) : nullptr;

		UVerticalBox* C = T->ConstructWidget<UVerticalBox>();
		UOverlay* Pic = T->ConstructWidget<UOverlay>();
		UImage* Img = T->ConstructWidget<UImage>();
		Img->SetBrush(FSlateColorBrush(Hex(TEXT("0E1C2E"))));
		Pic->AddChildToOverlay(Sized(T, Img, PortraitPx, PortraitPx));
		if (!bOpen)
		{
			UOverlaySlot* SS = Pic->AddChildToOverlay(Solid(T, Hex(TEXT("000000"), 0.6f)));
			SS->SetHorizontalAlignment(HAlign_Fill);
			SS->SetVerticalAlignment(VAlign_Fill);
			UTextBlock* Lk = MakeText(T, FText::Format(LOCTEXT("AirLock", "잠김\nLv.{0}"), FText::AsNumber(Prof ? Prof->GetUnlockLevel(Id) : 0)), Font(20.f, "Bold"), InkSub());
			Lk->SetJustification(ETextJustify::Center);
			UOverlaySlot* LS = Pic->AddChildToOverlay(Lk);
			LS->SetHorizontalAlignment(HAlign_Center);
			LS->SetVerticalAlignment(VAlign_Center);
		}
		C->AddChildToVerticalBox(Pic)->SetHorizontalAlignment(HAlign_Center);
		UTextBlock* Nm = MakeText(T, AircraftName(Id), Font(20.f, "Bold"), bOpen ? TitleInk() : Mute());
		Nm->SetJustification(ETextJustify::Center);
		C->AddChildToVerticalBox(Nm)->SetHorizontalAlignment(HAlign_Center);
		UTextBlock* Sub = MakeText(T, FText::Format(LOCTEXT("AirHp", "HP {0}"), FText::AsNumber(Row ? FMath::RoundToInt(Row->BaseHP) : 0)), Font(20.f), Mute());
		Sub->SetJustification(ETextJustify::Center);
		C->AddChildToVerticalBox(Sub)->SetHorizontalAlignment(HAlign_Center);

		UWidget* B = MakeButton(C, [this, Id]()
		{
			if (UFPGRoomSubsystem* Rm = Room()) { Rm->RequestSetPick(Rm->GetLocalId(), NAME_None, Id, {}); }
		}, [this, Id]() { const FFPGRoomPlayer* P = Me(); return P && P->AircraftId == Id; },
			[this, bOpen]() { return bOpen && CanEdit(); }, EButtonKind::Tile, FMargin(6.f, 6.f, 6.f, 4.f));
		UWidget* Tile = Sized(T, B, TileW, 0.f);
		Wrap->AddChildToWrapBox(Tile);
		AircraftTiles.Add({ Id, Tile });

		TSharedPtr<UObject*> Shown = MakeShared<UObject*>(nullptr);
		Updaters.Add([this, Id, Img, Shown]()
		{
			if (*Shown || !bActive) { return; }
			AFPGAircraftPortraits* S = AFPGAircraftPortraits::Get(GetWorld());
			UTextureRenderTarget2D* RT = S ? S->GetPortrait(Id) : nullptr;
			if (!RT) { return; }
			*Shown = RT;
			Img->SetBrush(TexBrush(RT, PortraitPx, PortraitPx));
		});
	}
	Scroll->AddChild(Wrap);
	return Scroll;
}

UWidget* UFPGTeamSelectWidget::BuildItemGrid()
{
	UWidgetTree* T = WidgetTree;
	UVerticalBox* V = T->ConstructWidget<UVerticalBox>();
	{
		UHorizontalBox* H = T->ConstructWidget<UHorizontalBox>();
		UTextBlock* Head = MakeDynText([this]()
		{
			return FText::Format(LOCTEXT("ItemHead", "최초 아이템 {0}번 칸 — 넣을 아이템을 고르세요"), FText::AsNumber(ItemSlotEditing + 1));
		}, Font(24.f, "Bold"), TitleInk());
		H->AddChildToHorizontalBox(Head)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		UTextBlock* BackT = MakeText(T, LOCTEXT("BackToAir", "‹  전투기 고르기"), Font(20.f, "Bold"), Gold());
		H->AddChildToHorizontalBox(MakeButton(BackT, [this]() { ItemSlotEditing = -1; }, nullptr, nullptr, EButtonKind::Tile, FMargin(14.f, 6.f)))
			->SetVerticalAlignment(VAlign_Center);
		V->AddChildToVerticalBox(H)->SetPadding(FMargin(0.f, 0.f, 0.f, 12.f));
	}
	UScrollBox* Scroll = T->ConstructWidget<UScrollBox>();
	UWrapBox* Wrap = T->ConstructWidget<UWrapBox>();
	Wrap->SetInnerSlotPadding(FVector2D(14.f, 14.f));
	Wrap->SetHorizontalAlignment(HAlign_Center);
	const UFPGDataRegistry* R = Reg(this);
	for (const FName& Id : ItemIds)
	{
		const FFPGItemRow* Row = R ? R->FindItem(Id) : nullptr;
		UVerticalBox* C = T->ConstructWidget<UVerticalBox>();
		UImage* Img = T->ConstructWidget<UImage>();
		Img->SetBrush(FSlateColorBrush(Hex(TEXT("0E1C2E"))));
		C->AddChildToVerticalBox(Sized(T, Img, 88.f, 88.f))->SetHorizontalAlignment(HAlign_Center);
		UTextBlock* Nm = MakeText(T, FPGItemVisuals::GetDisplayName(Id), Font(20.f, "Bold"), TitleInk());
		Nm->SetJustification(ETextJustify::Center);
		C->AddChildToVerticalBox(Nm)->SetHorizontalAlignment(HAlign_Center);
		UTextBlock* Sub = MakeText(T, Row ? FText::Format(LOCTEXT("ItemSub", "{0} · {1}발"), GradeName(Row->Grade), FText::AsNumber(Row->Ammo)) : FText::GetEmpty(),
			Font(20.f), Row ? FPGItemVisuals::GradeColor(Row->Grade) : Mute());
		Sub->SetJustification(ETextJustify::Center);
		C->AddChildToVerticalBox(Sub)->SetHorizontalAlignment(HAlign_Center);
		C->SetClipping(EWidgetClipping::ClipToBounds);
		UWidget* B = MakeButton(C, [this, Id]()
		{
			PickItemInto(ItemSlotEditing, Id);
			ItemSlotEditing = -1;
		}, [this, Id]()
		{
			const FFPGRoomPlayer* P = Me();
			return P && P->Items.IsValidIndex(ItemSlotEditing) && P->Items[ItemSlotEditing] == Id;
		}, [this]() { return CanEdit(); }, EButtonKind::Tile, FMargin(6.f));
		Wrap->AddChildToWrapBox(Sized(T, B, 150.f, 0.f));

		TSharedPtr<bool> bDone = MakeShared<bool>(false);
		Updaters.Add([this, Id, Img, bDone]()
		{
			if (*bDone || !bActive || ItemSlotEditing < 0) { return; }
			AFPGItemPhotoBooth* Booth = AFPGItemPhotoBooth::Get(GetWorld());
			UTexture* Tex = Booth ? Booth->GetThumbnail(Id) : nullptr;
			if (!Tex) { return; }
			*bDone = true;
			Img->SetBrush(TexBrush(Tex, 88.f, 88.f));
		});
	}
	Scroll->AddChild(Wrap);
	V->AddChildToVerticalBox(Scroll)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	return V;
}

UWidget* UFPGTeamSelectWidget::BuildRoleCard()
{
	UWidgetTree* T = WidgetTree;
	UHorizontalBox* H = T->ConstructWidget<UHorizontalBox>();
	auto Row = [this]() -> const FFPGTeamRoleRow*
	{
		const UFPGDataRegistry* R = Reg(this);
		return R ? R->FindTeamRole(RoleOf(Me())) : nullptr;
	};

	UOverlay* Icon = T->ConstructWidget<UOverlay>();
	UImage* Disc = T->ConstructWidget<UImage>();
	Disc->SetBrush(CircleBrush(nullptr, 72.f, Gold(0.6f), 2.f));
	Icon->AddChildToOverlay(Sized(T, Disc, 72.f, 72.f));
	UTextBlock* G = MakeDynText([Row]() { return RoleGlyph(Row()); }, Font(32.f, "Bold"), Gold());
	UOverlaySlot* GS = Icon->AddChildToOverlay(G);
	GS->SetHorizontalAlignment(HAlign_Center);
	GS->SetVerticalAlignment(VAlign_Center);
	Updaters.Add([G, Row]() { G->SetColorAndOpacity(FSlateColor(RoleColor(Row()))); });
	H->AddChildToHorizontalBox(Icon)->SetVerticalAlignment(VAlign_Center);

	UVerticalBox* V = T->ConstructWidget<UVerticalBox>();
	V->AddChildToVerticalBox(MakeDynText([this, Row]()
	{
		return FText::Format(LOCTEXT("CardTitle", "내 역할  —  {0}"), RoleTitle(Row()));
	}, Font(24.f, "Bold"), TitleInk()));
	UTextBlock* Sum = MakeDynText([Row]() { const FFPGTeamRoleRow* R = Row(); return R ? FText::FromString(R->Summary) : FText::GetEmpty(); }, Font(20.f), InkSub());
	Sum->SetAutoWrapText(true);
	V->AddChildToVerticalBox(Sum);
	UTextBlock* Stats = MakeDynText([Row]() { return RoleStats(Row()); }, Font(20.f, "Bold"), Gold());
	Stats->SetAutoWrapText(true);
	V->AddChildToVerticalBox(Stats)->SetPadding(FMargin(0.f, 2.f, 0.f, 0.f));
	UHorizontalBoxSlot* VS = H->AddChildToHorizontalBox(V);
	VS->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	VS->SetPadding(FMargin(18.f, 0.f, 0.f, 0.f));
	VS->SetVerticalAlignment(VAlign_Center);

	return MakePlate(T, H, FMargin(18.f, 12.f), Hex(TEXT("02060C"), 0.80f), 2.f, Gold(0.30f), 1.f);
}

UWidget* UFPGTeamSelectWidget::BuildBottomBar()
{
	UWidgetTree* T = WidgetTree;
	UHorizontalBox* H = T->ConstructWidget<UHorizontalBox>();
	const UFPGDataRegistry* R = Reg(this);

	// ── 조종사 3D 미리보기 ──
	{
		Preview = CreateWidget<UFPGPilotPreview>(this, UFPGPilotPreview::StaticClass());
		if (AFPGPilotStudio* Studio = AFPGPilotStudio::Get(GetWorld())) { Preview->SetStudio(Studio); }
		UScaleBox* Fit = T->ConstructWidget<UScaleBox>();
		Fit->SetStretch(EStretch::ScaleToFit);
		Fit->AddChild(Preview);
		H->AddChildToHorizontalBox(Sized(T, MakePlate(T, Fit, FMargin(2.f), Hex(TEXT("0D1A2B")), 2.f, Gold(0.5f), 1.f), 124.f, 186.f))
			->SetVerticalAlignment(VAlign_Center);
	}

	// ── 조종사 고르기 · 고른 기체 (드롭다운 두 줄 자리) ──
	{
		UVerticalBox* V = T->ConstructWidget<UVerticalBox>();
		auto Label = [&](const FText& L) { V->AddChildToVerticalBox(MakeText(T, L, Font(20.f), Mute()))->SetPadding(FMargin(2.f, 0.f, 0.f, 2.f)); };

		Label(LOCTEXT("PilotLabel", "조종사  (외형만 — 능력치 없음)"));
		{
			UHorizontalBox* Cy = T->ConstructWidget<UHorizontalBox>();
			UTextBlock* Lt = MakeText(T, LOCTEXT("Prev", "‹"), Font(26.f, "Bold"), Gold());
			Lt->SetJustification(ETextJustify::Center);
			Cy->AddChildToHorizontalBox(Sized(T, MakeButton(Lt, [this]() { StepPilot(-1); }, nullptr, [this]() { return CanEdit(); }, EButtonKind::Tile, FMargin(0.f)), 40.f, 44.f));
			UTextBlock* Pn = MakeDynText([this]()
			{
				const FFPGRoomPlayer* P = Me();
				const UFPGDataRegistry* Rg = Reg(this);
				const FFPGPilotRow* Row = (P && Rg) ? Rg->FindPilot(P->PilotId) : nullptr;
				return Row ? FText::Format(LOCTEXT("PilotName", "{0}  ·  {1}"), FText::FromString(Row->Callsign), FText::FromString(Row->DisplayName)) : LOCTEXT("PilotNone", "—");
			}, Font(22.f, "Bold"), TitleInk());
			Pn->SetJustification(ETextJustify::Center);
			Pn->SetClipping(EWidgetClipping::ClipToBounds);
			UHorizontalBoxSlot* PS = Cy->AddChildToHorizontalBox(MakePlate(T, Pn, FMargin(10.f, 8.f), Hex(TEXT("02060C"), 0.85f), 2.f, Gold(0.35f), 1.f));
			PS->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			PS->SetPadding(FMargin(6.f, 0.f));
			UTextBlock* Rt = MakeText(T, LOCTEXT("Next", "›"), Font(26.f, "Bold"), Gold());
			Rt->SetJustification(ETextJustify::Center);
			Cy->AddChildToHorizontalBox(Sized(T, MakeButton(Rt, [this]() { StepPilot(1); }, nullptr, [this]() { return CanEdit(); }, EButtonKind::Tile, FMargin(0.f)), 40.f, 44.f));
			V->AddChildToVerticalBox(Cy)->SetPadding(FMargin(0.f, 0.f, 0.f, 10.f));
		}

		Label(LOCTEXT("AirLabel", "전투기  (스탯 합계 100 — 역할만 다름)"));
		{
			UTextBlock* At = MakeDynText([this, R]()
			{
				const FFPGRoomPlayer* P = Me();
				const FFPGAircraftRow* Row = (P && R) ? R->FindAircraft(P->AircraftId) : nullptr;
				if (!Row) { return LOCTEXT("AirNone", "—"); }
				return FText::Format(LOCTEXT("AirLine", "{0}  ·  속도 {2}  ·  선회 {3}  ·  내구 {4}"), AircraftName(P->AircraftId),
					FText::AsNumber(FMath::RoundToInt(Row->BaseHP)), FText::AsNumber(Row->Speed), FText::AsNumber(Row->Turn), FText::AsNumber(Row->Durability));
			}, Font(20.f, "Bold"), TitleInk());
			At->SetClipping(EWidgetClipping::ClipToBounds);
			V->AddChildToVerticalBox(MakePlate(T, At, FMargin(12.f, 9.f), Hex(TEXT("02060C"), 0.85f), 2.f, Gold(0.35f), 1.f));
		}
		UHorizontalBoxSlot* S = H->AddChildToHorizontalBox(Sized(T, V, 400.f, 0.f));
		S->SetVerticalAlignment(VAlign_Center);
		S->SetPadding(FMargin(20.f, 0.f, 20.f, 0.f));
	}

	// ── 최초 아이템 칸 (챔피언 선택 화면의 주문 칸 자리) ──
	{
		UVerticalBox* V = T->ConstructWidget<UVerticalBox>();
		V->AddChildToVerticalBox(MakeText(T, FText::Format(LOCTEXT("ItemsLabel", "최초 아이템 {0}개"), FText::AsNumber(ItemCount)), Font(20.f), Mute()))
			->SetPadding(FMargin(2.f, 0.f, 0.f, 4.f));
		UHorizontalBox* Row = T->ConstructWidget<UHorizontalBox>();
		for (int32 s = 0; s < ItemCount; ++s)
		{
			UVerticalBox* C = T->ConstructWidget<UVerticalBox>();
			UImage* Img = T->ConstructWidget<UImage>();
			Img->SetBrush(FSlateColorBrush(Hex(TEXT("0E1C2E"))));
			C->AddChildToVerticalBox(Sized(T, Img, 64.f, 64.f))->SetHorizontalAlignment(HAlign_Center);
			UTextBlock* Nm = MakeDynText([this, s]()
			{
				const FFPGRoomPlayer* P = Me();
				return (P && P->Items.IsValidIndex(s)) ? FPGItemVisuals::GetDisplayName(P->Items[s]) : LOCTEXT("ItemEmpty", "비어 있음");
			}, Font(20.f), TitleInk());
			Nm->SetJustification(ETextJustify::Center);
			C->AddChildToVerticalBox(Nm)->SetHorizontalAlignment(HAlign_Center);
			C->SetClipping(EWidgetClipping::ClipToBounds);
			UWidget* B = MakeButton(C, [this, s]() { ItemSlotEditing = (ItemSlotEditing == s) ? -1 : s; },
				[this, s]() { return ItemSlotEditing == s; }, [this]() { return CanEdit(); }, EButtonKind::Tile, FMargin(4.f));
			Row->AddChildToHorizontalBox(Sized(T, B, 118.f, 108.f))->SetPadding(FMargin(0.f, 0.f, 8.f, 0.f));

			TSharedPtr<FName> Shown = MakeShared<FName>();
			Updaters.Add([this, s, Img, Shown]()
			{
				const FFPGRoomPlayer* P = Me();
				const FName Id = (P && P->Items.IsValidIndex(s)) ? P->Items[s] : NAME_None;
				if (Id == *Shown || !bActive) { return; }
				*Shown = Id;
				AFPGItemPhotoBooth* Booth = Id.IsNone() ? nullptr : AFPGItemPhotoBooth::Get(GetWorld());
				if (UTexture* Tex = Booth ? Booth->GetThumbnail(Id) : nullptr)
				{
					Img->SetBrush(TexBrush(Tex, 64.f, 64.f));
				}
				else
				{
					Img->SetBrush(FSlateColorBrush(Hex(TEXT("0E1C2E"))));
				}
			});
		}
		V->AddChildToVerticalBox(Row);
		H->AddChildToHorizontalBox(V)->SetVerticalAlignment(VAlign_Center);
	}

	H->AddChildToHorizontalBox(T->ConstructWidget<USpacer>())->SetSize(FSlateChildSize(ESlateSizeRule::Fill));

	// ── 확정 ──
	{
		UTextBlock* Lbl = MakeDynText([this]()
		{
			const FFPGRoomPlayer* P = Me();
			return (P && P->bPicked) ? LOCTEXT("Confirmed", "확정됨") : LOCTEXT("Confirm", "확정");
		}, Font(30.f, "Bold"), TextOnPrimary());
		Lbl->SetShadowColorAndOpacity(FLinearColor::Transparent);
		Lbl->SetJustification(ETextJustify::Center);
		UWidget* B = MakeButton(Lbl, [this]()
		{
			ItemSlotEditing = -1;
			if (UFPGRoomSubsystem* Rm = Room()) { Rm->RequestConfirmPick(Rm->GetLocalId()); }
		}, nullptr, [this]() { return CanEdit(); }, EButtonKind::Primary, FMargin(20.f, 14.f));
		H->AddChildToHorizontalBox(Sized(T, B, 210.f, 76.f))->SetVerticalAlignment(VAlign_Center);
	}
	return H;
}

// ─────────────────────────────────────────────────────────────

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
	if (!CanEdit()) { ItemSlotEditing = -1; }

	// 고른 기체 대표 그림 (가운데 배경)
	const FFPGRoomPlayer* P = Me();
	if (bActive && HeroImage && P && !P->AircraftId.IsNone() && P->AircraftId != HeroShown)
	{
		if (AFPGAircraftPortraits* S = AFPGAircraftPortraits::Get(GetWorld()))
		{
			if (UTextureRenderTarget2D* RT = S->ShowHero(P->AircraftId))
			{
				HeroShown = P->AircraftId;
				HeroImage->SetBrush(TexBrush(RT, 1500.f, 750.f));
			}
		}
	}
	for (const TFunction<void()>& U : Updaters) { U(); }
}

#undef LOCTEXT_NAMESPACE
