#include "UI/FPGLobbyWidget.h"

#include "Core/Services/FPGDataRegistry.h"
#include "Core/Services/FPGProfileSubsystem.h"
#include "Modes/FPGFrontEndGameMode.h"
#include "Net/FPGRoomSubsystem.h"
#include "UI/FPGMenuWidget.h"
#include "UI/FPGTeamSelectWidget.h"
#include "Gameplay/FPGTeamBattle.h"
#include "World/FPGMapLayout.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/Spacer.h"
#include "Components/TextBlock.h"
#include "Components/UniformGridPanel.h"
#include "Components/UniformGridSlot.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/WidgetSwitcher.h"

#define LOCTEXT_NAMESPACE "FPGLobby"

using namespace FPGHud;
using namespace FPGUi;

namespace
{
	// docs/09 §9.3 토스트 사양 (UX 값 — 밸런스 수치 아님)
	constexpr float ToastWidth = 420.f;
	constexpr float ToastSec = 3.5f;
	constexpr float ToastImportantSec = 5.f;
	constexpr float ToastFadeSec = 0.4f;
	constexpr int32 ToastMax = 3;

	const FName LobbyModes[] = { TEXT("SpeedSolo"), TEXT("SpeedTeam"), TEXT("BattleFFA"), TEXT("BattleTeam") };

	// 팀 색·표기 — DT_Team (D-35). 기체 강조색·이름표와 같은 값.
	const UFPGDataRegistry* RegistryOf(const UObject* Ctx)
	{
		const UWorld* W = Ctx ? Ctx->GetWorld() : nullptr;
		const UGameInstance* GI = W ? W->GetGameInstance() : nullptr;
		return GI ? GI->GetSubsystem<UFPGDataRegistry>() : nullptr;
	}
	FLinearColor TeamColor(const UObject* Ctx, int32 Team)
	{
		const UFPGDataRegistry* Reg = RegistryOf(Ctx);
		return Reg ? Reg->GetTeamColor(Team) : FLinearColor::Gray;
	}
	FText TeamLabel(const UObject* Ctx, int32 Team)
	{
		const UFPGDataRegistry* Reg = RegistryOf(Ctx);
		return FText::FromString(Reg ? Reg->GetTeamLabel(Team) : FString::Printf(TEXT("T%d"), Team + 1));
	}
}

UFPGRoomSubsystem* UFPGLobbyWidget::Room() const
{
	return UFPGRoomSubsystem::Get(this);
}

bool UFPGLobbyWidget::CanEditSettings() const
{
	const UFPGRoomSubsystem* R = Room();
	return R && R->IsLocalHost() && R->GetState().Lock == EFPGRoomLock::Open;
}

void UFPGLobbyWidget::NativeConstruct()
{
	Super::NativeConstruct();
	if (UFPGRoomSubsystem* R = Room())
	{
		ToastHandle = R->OnToast.AddUObject(this, &UFPGLobbyWidget::HandleToast);
		StartHandle = R->OnStartMatch.AddUObject(this, &UFPGLobbyWidget::HandleStartMatch);
	}
}

void UFPGLobbyWidget::NativeDestruct()
{
	if (TeamSelect && TeamSelect->IsInViewport()) { TeamSelect->RemoveFromParent(); }
	if (UFPGRoomSubsystem* R = Room())
	{
		R->OnToast.Remove(ToastHandle);
		R->OnStartMatch.Remove(StartHandle);
	}
	Super::NativeDestruct();
}

// ─────────────────────────────────────────────────────────────

void UFPGLobbyWidget::BuildTree()
{
	UWidgetTree* T = WidgetTree;
	{
		TMap<FName, FPGMapLayout::FMapData> Maps;
		TArray<FString> Errors;
		FPGMapLayout::LoadAll(FPGMapLayout::GetDefaultCsvPath(), Maps, Errors);
		TArray<const FPGMapLayout::FMapData*> Sorted;
		for (const TPair<FName, FPGMapLayout::FMapData>& P : Maps) { Sorted.Add(&P.Value); }
		Sorted.Sort([](const FPGMapLayout::FMapData& A, const FPGMapLayout::FMapData& B) { return A.Seed < B.Seed; });
		for (const FPGMapLayout::FMapData* M : Sorted)
		{
			FString Label;
			for (const FFPGMapLayoutRow& R : M->Rows)
			{
				if (R.Kind == FPGMapLayout::KindMeta && !R.Label.IsEmpty()) { Label = R.Label; break; }
			}
			MapIds.Add(M->MapId);
			MapLabels.Add(Label);
			MapColors.Add(M->GroundColor);
		}
	}

	UCanvasPanel* Root = T->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("LobbyRoot"));
	T->RootWidget = Root;

	StateSwitcher = T->ConstructWidget<UWidgetSwitcher>();
	StateSwitcher->AddChild(BuildBrowser());
	StateSwitcher->AddChild(BuildRoom());
	// 팀전 출격 준비 = 전투기 선택 화면 (D-37 · D-40) — 방이 Selecting 이면 뷰포트 위에 화면 전체로 띄웁니다 (NativeTick).
	// 홈 메뉴의 탐색 줄·조종사 카드까지 덮어야 해서 이 페이지 안이 아니라 뷰포트에 올립니다. 이 자리는 빈 칸.
	TeamSelect = CreateWidget<UFPGTeamSelectWidget>(this, UFPGTeamSelectWidget::StaticClass());
	// 관전자(D-62)는 선택 화면 대신 이 자리에서 두 팀이 고르는 상황을 봅니다.
	StateSwitcher->AddChild(BuildSpectatorWait());
	{
		UCanvasPanelSlot* S = Root->AddChildToCanvas(StateSwitcher);
		S->SetAnchors(FAnchors(0.f, 0.f, 1.f, 1.f));
		S->SetOffsets(FMargin(0.f));
	}
	// 토스트 — docs/09 §9.3 은 "상단 중앙"이지만 방 로비 위쪽은 방 이름·코드·잠금 줄이라 가립니다.
	// 로비에서는 참가자 목록 아래 빈 곳(하단 중앙, 버튼 줄 위)에 쌓습니다 (D-30).
	ToastBox = T->ConstructWidget<UVerticalBox>();
	{
		UCanvasPanelSlot* S = Root->AddChildToCanvas(ToastBox);
		S->SetAnchors(FAnchors(0.5f, 1.f));
		S->SetAlignment(FVector2D(0.5f, 1.f));
		S->SetPosition(FVector2D(0.f, -96.f));
		S->SetAutoSize(true);
	}
}

UWidget* UFPGLobbyWidget::BuildBrowser()
{
	UWidgetTree* T = WidgetTree;
	UVerticalBox* V = T->ConstructWidget<UVerticalBox>();
	V->AddChildToVerticalBox(MakeText(T, LOCTEXT("BrowserTitle", "멀티플레이"), Font(44.f, "Bold"), Ink()));
	V->AddChildToVerticalBox(MakeText(T, LOCTEXT("BrowserSub", "방 목록 · 방 만들기 · 코드로 입장  (docs/09 §9.1)"), Font(22.f), InkSub()))
		->SetPadding(FMargin(0.f, 2.f, 0.f, 24.f));

	UHorizontalBox* H = T->ConstructWidget<UHorizontalBox>();
	auto Add = [&](UWidget* W) { H->AddChildToHorizontalBox(W)->SetPadding(FMargin(0.f, 0.f, 14.f, 0.f)); };
	Add(MakeTextButton(LOCTEXT("Create", "방 만들기 (봇과 함께)"), [this]() { CreateRoom(); }, EButtonKind::Primary, 26.f));
	Add(MakeTextButton(LOCTEXT("Quick", "빠른 시작"), []() {}, EButtonKind::Normal, 26.f, []() { return false; }));
	Add(MakeTextButton(LOCTEXT("Code", "코드로 입장"), []() {}, EButtonKind::Normal, 26.f, []() { return false; }));
	V->AddChildToVerticalBox(H);

	// 빈 방 목록
	UVerticalBox* Empty = T->ConstructWidget<UVerticalBox>();
	Empty->AddChildToVerticalBox(MakeText(T, LOCTEXT("ListHead", "공개 방"), Font(24.f, "Bold"), Ink()));
	UTextBlock* Note = MakeText(T, LOCTEXT("ListEmpty",
		"온라인 방 목록 · 빠른 시작 · 코드 입장은 Steam 로비 연동(M3) 뒤에 열립니다.\n"
		"지금은 \"방 만들기\"로 봇과 함께 방 로비 흐름(준비 · 설정 잠금 · 게임 시작)을 그대로 써 볼 수 있습니다."),
		Font(22.f), InkSub());
	Note->SetAutoWrapText(true);
	Empty->AddChildToVerticalBox(Note)->SetPadding(FMargin(0.f, 10.f, 0.f, 0.f));
	V->AddChildToVerticalBox(MakePlate(T, Empty, FMargin(28.f, 22.f), PlateDeep()))->SetPadding(FMargin(0.f, 28.f, 0.f, 0.f));
	return V;
}

UWidget* UFPGLobbyWidget::BuildRoom()
{
	UWidgetTree* T = WidgetTree;
	UVerticalBox* V = T->ConstructWidget<UVerticalBox>();

	// ── 머리줄: 나가기 · 방 이름 · 코드 · 잠금 ──
	{
		UHorizontalBox* H = T->ConstructWidget<UHorizontalBox>();
		H->AddChildToHorizontalBox(MakeTextButton(LOCTEXT("Leave", "◀ 나가기"), [this]()
		{
			if (UFPGRoomSubsystem* R = Room()) { R->LeaveRoom(); }
			Toasts.Reset();
			RebuildToasts();
		}, EButtonKind::Normal, 22.f, [this]() { const UFPGRoomSubsystem* R = Room(); return R && R->GetState().Lock != EFPGRoomLock::Starting; }))
			->SetVerticalAlignment(VAlign_Center);
		UVerticalBox* Name = T->ConstructWidget<UVerticalBox>();
		Name->AddChildToVerticalBox(MakeDynText([this]()
		{
			const UFPGRoomSubsystem* R = Room();
			return R ? FText::FromString(R->GetState().RoomName) : FText::GetEmpty();
		}, Font(34.f, "Bold"), Ink()));
		Name->AddChildToVerticalBox(MakeDynText([this]()
		{
			const UFPGRoomSubsystem* R = Room();
			if (!R) { return FText::GetEmpty(); }
			const FText Spec = R->GetState().ModeId == FPGTeamBattle::ModeId()
				? FText::Format(LOCTEXT("CodeSpec", "  ·  관전 {0}/{1}"), FText::AsNumber(R->GetState().Spectators.Num()), FText::AsNumber(UFPGRoomSubsystem::MaxSpectators))
				: FText::GetEmpty();
			return FText::Format(LOCTEXT("CodeLine", "코드 {0}  ·  {1}/{2}명{3}  ·  오프라인 연습 방 (M3 전)"),
				FText::FromString(R->GetState().Code), FText::AsNumber(R->GetState().Players.Num()), FText::AsNumber(UFPGRoomSubsystem::MaxPlayers), Spec);
		}, Font(20.f), InkSub()));
		UHorizontalBoxSlot* NS = H->AddChildToHorizontalBox(Name);
		NS->SetPadding(FMargin(20.f, 0.f, 0.f, 0.f));
		NS->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		NS->SetVerticalAlignment(VAlign_Center);
		UTextBlock* LockText = MakeDynText([this]()
		{
			const UFPGRoomSubsystem* R = Room();
			if (!R) { return FText::GetEmpty(); }
			switch (R->GetState().Lock)
			{
			case EFPGRoomLock::Open:     return LOCTEXT("LockOpen", "OPEN · 설정 변경 가능");
			case EFPGRoomLock::Locked:   return LOCTEXT("LockLocked", "LOCKED · 전원 준비 완료");
			case EFPGRoomLock::Starting: return FText::Format(LOCTEXT("LockStarting", "STARTING · {0}초"), FText::AsNumber(FMath::CeilToInt(R->GetState().StartIn)));
			default:                     return LOCTEXT("LockInGame", "IN GAME");
			}
		}, Font(22.f, "Bold"), Select());
		H->AddChildToHorizontalBox(MakePlate(T, LockText, FMargin(18.f, 10.f), PlateDeep()))->SetVerticalAlignment(VAlign_Center);
		V->AddChildToVerticalBox(H)->SetPadding(FMargin(0.f, 0.f, 0.f, 22.f));
	}

	// ── 가운데: 맵 · 모드 ──
	{
		UHorizontalBox* H = T->ConstructWidget<UHorizontalBox>();

		// 맵 — 지면 색 띠 + 이름 + ‹ ›
		UVerticalBox* MapCol = T->ConstructWidget<UVerticalBox>();
		MapCol->AddChildToVerticalBox(MakeText(T, LOCTEXT("MapHead", "맵"), Font(20.f, "Medium"), InkSub()));
		UBorder* Swatch = T->ConstructWidget<UBorder>();
		Swatch->SetBrush(RoundedBrush(FLinearColor::White, 10.f));
		Swatch->SetBrushColor(FLinearColor::White);
		UTextBlock* MapLabel = MakeDynText([this]()
		{
			const UFPGRoomSubsystem* R = Room();
			if (!R) { return FText::GetEmpty(); }
			const int32 i = MapIds.IndexOfByKey(R->GetState().MapId);
			return MapName(R->GetState().MapId, MapLabels.IsValidIndex(i) ? MapLabels[i] : FString());
		}, Font(40.f, "Bold"), Ink());
		Swatch->SetContent(MapLabel);
		Swatch->SetPadding(FMargin(24.f, 30.f));
		MapCol->AddChildToVerticalBox(Swatch)->SetPadding(FMargin(0.f, 6.f, 0.f, 10.f));
		{
			UHorizontalBox* Step = T->ConstructWidget<UHorizontalBox>();
			auto Arrow = [&](const TCHAR* Label, int32 Dir)
			{
				UHorizontalBoxSlot* S = Step->AddChildToHorizontalBox(MakeTextButton(FText::FromString(Label), [this, Dir]() { StepMap(Dir); },
					EButtonKind::Normal, 24.f, [this]() { return CanEditSettings(); }));
				S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
				S->SetPadding(FMargin(0.f, 0.f, Dir < 0 ? 10.f : 0.f, 0.f));
			};
			Arrow(TEXT("‹  이전 맵"), -1);
			Arrow(TEXT("다음 맵  ›"), +1);
			MapCol->AddChildToVerticalBox(Step);
		}
		Swatches.Add(Swatch);
		UHorizontalBoxSlot* MS = H->AddChildToHorizontalBox(Sized(T, MapCol, 520.f, 0.f));
		MS->SetPadding(FMargin(0.f, 0.f, 28.f, 0.f));

		// 모드 2×2
		UVerticalBox* ModeCol = T->ConstructWidget<UVerticalBox>();
		ModeCol->AddChildToVerticalBox(MakeText(T, LOCTEXT("ModeHead", "게임 모드  (방장만 · OPEN 일 때만)"), Font(20.f, "Medium"), InkSub()));
		UUniformGridPanel* Grid = T->ConstructWidget<UUniformGridPanel>();
		Grid->SetSlotPadding(FMargin(5.f));
		for (int32 i = 0; i < UE_ARRAY_COUNT(LobbyModes); ++i)
		{
			const FName Id = LobbyModes[i];
			UVerticalBox* B = T->ConstructWidget<UVerticalBox>();
			UTextBlock* L = MakeText(T, ModeName(Id), Font(24.f, "Bold"), Ink());
			L->SetJustification(ETextJustify::Center);
			B->AddChildToVerticalBox(L);
			UTextBlock* Sub = MakeText(T, UFPGRoomSubsystem::IsModeLaunchable(Id) ? LOCTEXT("ModeReady", "지금 플레이 가능")
				: LOCTEXT("ModeSoon", "규칙 준비 중"), Font(20.f), UFPGRoomSubsystem::IsModeLaunchable(Id) ? Climb() : InkSub());
			Sub->SetJustification(ETextJustify::Center);
			B->AddChildToVerticalBox(Sub);
			UWidget* Btn = MakeButton(B, [this, Id]()
			{
				if (UFPGRoomSubsystem* R = Room()) { R->RequestChangeMode(R->GetLocalId(), Id, R->GetState().SettingsVersion); }
			}, [this, Id]() { const UFPGRoomSubsystem* R = Room(); return R && R->GetState().ModeId == Id; },
				[this]() { return CanEditSettings(); }, EButtonKind::Normal, FMargin(16.f, 14.f));
			UUniformGridSlot* GS = Grid->AddChildToUniformGrid(Btn, i / 2, i % 2);
			GS->SetHorizontalAlignment(HAlign_Fill);
			GS->SetVerticalAlignment(VAlign_Fill);
		}
		ModeCol->AddChildToVerticalBox(Grid)->SetPadding(FMargin(-5.f, 4.f, -5.f, 0.f));
		UTextBlock* LockNote = MakeDynText([this]()
		{
			const UFPGRoomSubsystem* R = Room();
			if (!R) { return FText::GetEmpty(); }
			if (!R->IsLocalHost()) { return LOCTEXT("NoteGuest", "방장만 바꿀 수 있습니다."); }
			if (R->GetState().Lock == EFPGRoomLock::Locked) { return LOCTEXT("NoteLocked", "전원 준비 완료 — 설정을 바꾸려면 준비를 해제하세요."); }
			if (R->GetState().Lock == EFPGRoomLock::Starting) { return LOCTEXT("NoteStarting", "시작 중에는 바꿀 수 없습니다."); }
			return LOCTEXT("NoteOpen", "설정을 바꾸면 모두의 준비가 해제됩니다.");
		}, Font(20.f), InkSub());
		LockNote->SetAutoWrapText(true);
		ModeCol->AddChildToVerticalBox(LockNote)->SetPadding(FMargin(0.f, 8.f, 0.f, 0.f));
		UHorizontalBoxSlot* CS = H->AddChildToHorizontalBox(ModeCol);
		CS->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		V->AddChildToVerticalBox(H)->SetPadding(FMargin(0.f, 0.f, 0.f, 20.f));
	}

	// ── 참가자 ──
	{
		V->AddChildToVerticalBox(MakeText(T, LOCTEXT("PlayersHead", "참가자"), Font(20.f, "Medium"), InkSub()))
			->SetPadding(FMargin(0.f, 0.f, 0.f, 6.f));
		UUniformGridPanel* Grid = T->ConstructWidget<UUniformGridPanel>();
		Grid->SetSlotPadding(FMargin(4.f));
		for (int32 i = 0; i < UFPGRoomSubsystem::MaxPlayers; ++i)
		{
			UUniformGridSlot* GS = Grid->AddChildToUniformGrid(BuildPlayerRow(i), i / 2, i % 2);
			GS->SetHorizontalAlignment(HAlign_Fill);
			GS->SetVerticalAlignment(VAlign_Top);
		}
		UVerticalBoxSlot* S = V->AddChildToVerticalBox(Grid);
		S->SetPadding(FMargin(-4.f, 0.f, -4.f, 0.f));
		S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		S->SetVerticalAlignment(VAlign_Top);
	}

	// ── 관전석 (D-62) — 팀전에만, 최대 4명 ──
	{
		SpectatorRow = BuildSpectatorRow();
		V->AddChildToVerticalBox(SpectatorRow)->SetPadding(FMargin(0.f, 8.f, 0.f, 0.f));
	}

	// ── 아래: 봇 · 준비 · 시작 ──
	{
		UHorizontalBox* H = T->ConstructWidget<UHorizontalBox>();
		auto HostOpen = [this]() { return CanEditSettings(); };
		H->AddChildToHorizontalBox(MakeTextButton(LOCTEXT("AddBot", "봇 추가"), [this]()
		{
			if (UFPGRoomSubsystem* R = Room()) { R->RequestAddBot(R->GetLocalId(), R->GetState().SettingsVersion); }
		}, EButtonKind::Normal, 22.f, [this]() { const UFPGRoomSubsystem* R = Room(); return CanEditSettings() && R->GetState().Players.Num() < UFPGRoomSubsystem::MaxPlayers; }))
			->SetPadding(FMargin(0.f, 0.f, 10.f, 0.f));
		H->AddChildToHorizontalBox(MakeTextButton(LOCTEXT("RemoveBot", "봇 빼기"), [this]()
		{
			if (UFPGRoomSubsystem* R = Room()) { R->RequestRemoveBot(R->GetLocalId(), R->GetState().SettingsVersion); }
		}, EButtonKind::Normal, 22.f, [this]() { const UFPGRoomSubsystem* R = Room(); return CanEditSettings() && R->NumBots() > 0; }));

		UTextBlock* Hint = MakeDynText([this]()
		{
			const UFPGRoomSubsystem* R = Room();
			if (!R) { return FText::GetEmpty(); }
			const FFPGRoomState& S = R->GetState();
			if (S.Lock == EFPGRoomLock::Starting) { return FText::Format(LOCTEXT("HintStarting", "{0}초 후 시작…"), FText::AsNumber(FMath::CeilToInt(S.StartIn))); }
			if (R->IsLocalSpectator()) { return LOCTEXT("HintSpectator", "관전석에 있습니다 — 선수 전원이 준비하면 출격 준비 뒤 경기를 관전합니다"); }
			if (!UFPGRoomSubsystem::IsModeLaunchable(S.ModeId)) { return LOCTEXT("HintMode", "이 모드는 아직 규칙이 없어 시작할 수 없습니다 (전투 · 개인전만 가능)"); }
			if (S.Players.Num() < 2) { return LOCTEXT("HintMin", "최소 2명이 있어야 시작합니다"); }
			if (S.ModeId == FPGTeamBattle::ModeId())
			{
				if (!R->IsTeamFull()) { return FText::Format(LOCTEXT("HintTeamFull", "5:5 팀전 — 두 팀이 {0}명씩 차야 합니다 (봇 추가)"), FText::AsNumber(R->GetTeamSize())); }
				return LOCTEXT("HintTeam", "전원이 준비하면 바로 출격 준비 화면(1분)으로 넘어갑니다");
			}
			if (S.Lock == EFPGRoomLock::Locked) { return R->IsLocalHost() ? LOCTEXT("HintGo", "전원 준비 완료 — 게임을 시작하세요") : LOCTEXT("HintWaitHost", "방장이 시작하기를 기다립니다"); }
			return LOCTEXT("HintReady", "전원이 준비하면 방장이 시작할 수 있습니다");
		}, Font(20.f), InkSub());
		Hint->SetJustification(ETextJustify::Right);
		Hint->SetAutoWrapText(true);
		UHorizontalBoxSlot* HS = H->AddChildToHorizontalBox(Hint);
		HS->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		HS->SetVerticalAlignment(VAlign_Center);
		HS->SetPadding(FMargin(20.f, 0.f, 20.f, 0.f));

		// 준비 토글 — 선택 상태 = 준비함
		UTextBlock* ReadyLabel = MakeDynText([this]()
		{
			const UFPGRoomSubsystem* R = Room();
			const FFPGRoomPlayer* Me = R ? R->FindPlayer(R->GetLocalId()) : nullptr;
			if (R && R->IsLocalSpectator()) { return LOCTEXT("ReadySpec", "관전 중"); }
			return (Me && Me->bReady) ? LOCTEXT("Unready", "준비 해제") : LOCTEXT("Ready", "준 비");
		}, Font(28.f, "Bold"), Ink());
		ReadyLabel->SetJustification(ETextJustify::Center);
		H->AddChildToHorizontalBox(Sized(T, MakeButton(ReadyLabel, [this]()
		{
			UFPGRoomSubsystem* R = Room();
			const FFPGRoomPlayer* Me = R ? R->FindPlayer(R->GetLocalId()) : nullptr;
			if (Me) { R->RequestSetReady(R->GetLocalId(), !Me->bReady, R->GetState().SettingsVersion); }
		}, [this]()
		{
			const UFPGRoomSubsystem* R = Room();
			const FFPGRoomPlayer* Me = R ? R->FindPlayer(R->GetLocalId()) : nullptr;
			return Me && Me->bReady;
		}, [this]() { const UFPGRoomSubsystem* R = Room(); return R && R->GetState().Lock != EFPGRoomLock::Starting && !R->IsLocalSpectator(); },
			EButtonKind::Normal, FMargin(28.f, 14.f)), 220.f, 0.f))->SetPadding(FMargin(0.f, 0.f, 12.f, 0.f));

		// 게임 시작 / 취소 (방장)
		UTextBlock* StartLabel = MakeDynText([this]()
		{
			const UFPGRoomSubsystem* R = Room();
			return (R && R->GetState().Lock == EFPGRoomLock::Starting) ? LOCTEXT("Cancel", "취소") : LOCTEXT("Start", "게임 시작  ›");
		}, Font(30.f, "Bold"), TextOnPrimary());
		StartLabel->SetShadowColorAndOpacity(FLinearColor::Transparent);
		StartLabel->SetJustification(ETextJustify::Center);
		H->AddChildToHorizontalBox(Sized(T, MakeButton(StartLabel, [this]()
		{
			UFPGRoomSubsystem* R = Room();
			if (!R) { return; }
			if (R->GetState().Lock == EFPGRoomLock::Starting) { R->RequestCancelStart(R->GetLocalId()); }
			else { R->RequestStart(R->GetLocalId()); }
		}, nullptr, [this]()
		{
			const UFPGRoomSubsystem* R = Room();
			if (!R || !R->IsLocalHost()) { return false; }
			const FFPGRoomState& S = R->GetState();
			return S.Lock == EFPGRoomLock::Starting || (S.Lock == EFPGRoomLock::Locked && UFPGRoomSubsystem::IsModeLaunchable(S.ModeId));
		}, EButtonKind::Primary, FMargin(28.f, 14.f)), 280.f, 0.f));
		V->AddChildToVerticalBox(H)->SetPadding(FMargin(0.f, 18.f, 0.f, 0.f));
	}
	return V;
}

UWidget* UFPGLobbyWidget::BuildPlayerRow(int32 SeatIndex)
{
	UWidgetTree* T = WidgetTree;
	UHorizontalBox* H = T->ConstructWidget<UHorizontalBox>();

	FRowWidgets Row;
	Row.Team = MakeText(T, FText::GetEmpty(), Font(20.f, "Bold"), Ink());
	H->AddChildToHorizontalBox(Sized(T, Row.Team, 64.f, 0.f))->SetVerticalAlignment(VAlign_Center);

	UVerticalBox* Who = T->ConstructWidget<UVerticalBox>();
	Who->AddChildToVerticalBox(MakeDynText([this, SeatIndex]()
	{
		const UFPGRoomSubsystem* R = Room();
		if (!R || !R->GetState().Players.IsValidIndex(SeatIndex)) { return LOCTEXT("EmptySeat", "＋ 빈 자리"); }
		const FFPGRoomPlayer& P = R->GetState().Players[SeatIndex];
		const bool bHost = P.Id == R->GetState().HostId;
		return FText::FromString(FString::Printf(TEXT("%s%s%s%s"), bHost ? TEXT("♛ ") : TEXT(""),
			P.SquadronTag.IsEmpty() ? TEXT("") : *FString::Printf(TEXT("[%s] "), *P.SquadronTag), *P.Nickname,
			P.Id == R->GetLocalId() ? TEXT("  (나)") : TEXT("")));
	}, Font(24.f, "Bold"), Ink()));
	Who->AddChildToVerticalBox(MakeDynText([this, SeatIndex]()
	{
		const UFPGRoomSubsystem* R = Room();
		if (!R || !R->GetState().Players.IsValidIndex(SeatIndex)) { return FText::GetEmpty(); }
		const FFPGRoomPlayer& P = R->GetState().Players[SeatIndex];
		return P.Id == R->GetLocalId()
			? FText::Format(LOCTEXT("RowMe", "{0}  ·  로컬"), AircraftName(P.AircraftId))
			: FText::Format(LOCTEXT("RowOther", "{0}  ·  {1}ms{2}"), AircraftName(P.AircraftId), FText::AsNumber(P.PingMs),
				P.bBot ? LOCTEXT("RowBot", "  ·  봇") : FText::GetEmpty());
	}, Font(20.f), InkSub()));
	UHorizontalBoxSlot* WS = H->AddChildToHorizontalBox(Who);
	WS->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	WS->SetVerticalAlignment(VAlign_Center);

	Row.Status = MakeText(T, FText::GetEmpty(), Font(22.f, "Bold"), InkSub());
	Row.Status->SetJustification(ETextJustify::Right);
	H->AddChildToHorizontalBox(Sized(T, Row.Status, 110.f, 0.f))->SetVerticalAlignment(VAlign_Center);

	UBorder* Plate = MakePlate(T, H, FMargin(18.f, 10.f), PlateDeep());
	Row.Root = Plate;
	Rows.Add(Row);
	return Plate;
}

UWidget* UFPGLobbyWidget::BuildSpectatorRow()
{
	UWidgetTree* T = WidgetTree;
	UHorizontalBox* H = T->ConstructWidget<UHorizontalBox>();
	H->AddChildToHorizontalBox(Sized(T, MakeDynText([this]()
	{
		const UFPGRoomSubsystem* R = Room();
		return FText::Format(LOCTEXT("SpecHead", "관전석 {0}/{1}"), FText::AsNumber(R ? R->GetState().Spectators.Num() : 0), FText::AsNumber(UFPGRoomSubsystem::MaxSpectators));
	}, Font(20.f, "Bold"), InkSub()), 130.f, 0.f))->SetVerticalAlignment(VAlign_Center);
	for (int32 i = 0; i < UFPGRoomSubsystem::MaxSpectators; ++i)
	{
		UTextBlock* Name = MakeDynText([this, i]()
		{
			const UFPGRoomSubsystem* R = Room();
			if (!R || !R->GetState().Spectators.IsValidIndex(i)) { return LOCTEXT("SpecEmpty", "빈 관전석"); }
			const FFPGRoomSpectator& S = R->GetState().Spectators[i];
			const bool bHost = S.Id == R->GetState().HostId;
			return FText::FromString(FString::Printf(TEXT("%s%s%s"), bHost ? TEXT("♛ ") : TEXT(""), *S.Nickname, S.Id == R->GetLocalId() ? TEXT(" (나)") : TEXT("")));
		}, Font(20.f, "Bold"), Ink());
		Name->SetJustification(ETextJustify::Center);
		UBorder* Seat = MakePlate(T, Name, FMargin(12.f, 8.f), PlateDeep());
		SpectatorSeats.Add(Seat);
		UHorizontalBoxSlot* HS = H->AddChildToHorizontalBox(Seat);
		HS->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		HS->SetPadding(FMargin(0.f, 0.f, 8.f, 0.f));
	}
	// 나: 관전하기 ↔ 선수로 참가
	UTextBlock* Toggle = MakeDynText([this]()
	{
		const UFPGRoomSubsystem* R = Room();
		return (R && R->IsLocalSpectator()) ? LOCTEXT("SpecPlay", "선수로 참가") : LOCTEXT("SpecGo", "관전하기");
	}, Font(22.f, "Bold"), Ink());
	Toggle->SetJustification(ETextJustify::Center);
	H->AddChildToHorizontalBox(Sized(T, MakeButton(Toggle, [this]()
	{
		UFPGRoomSubsystem* R = Room();
		if (!R) { return; }
		if (R->IsLocalSpectator()) { R->RequestPlay(R->GetLocalId()); }
		else { R->RequestSpectate(R->GetLocalId()); }
	}, [this]() { const UFPGRoomSubsystem* R = Room(); return R && R->IsLocalSpectator(); }, [this]()
	{
		const UFPGRoomSubsystem* R = Room();
		if (!R || R->GetState().Lock != EFPGRoomLock::Open) { return false; }
		return R->IsLocalSpectator() || R->GetState().Spectators.Num() < UFPGRoomSubsystem::MaxSpectators;
	}, EButtonKind::Normal, FMargin(16.f, 8.f)), 170.f, 0.f))->SetPadding(FMargin(4.f, 0.f, 8.f, 0.f));
	// 방장: 가짜 관전자 넣기·빼기 (오프라인 스텁 — M3 에서는 실제 입장)
	H->AddChildToHorizontalBox(MakeTextButton(LOCTEXT("SpecAdd", "＋"), [this]()
	{
		if (UFPGRoomSubsystem* R = Room()) { R->RequestAddSpectatorBot(R->GetLocalId(), R->GetState().SettingsVersion); }
	}, EButtonKind::Normal, 22.f, [this]() { const UFPGRoomSubsystem* R = Room(); return CanEditSettings() && R->GetState().Spectators.Num() < UFPGRoomSubsystem::MaxSpectators; }))
		->SetPadding(FMargin(0.f, 0.f, 6.f, 0.f));
	H->AddChildToHorizontalBox(MakeTextButton(LOCTEXT("SpecRemove", "－"), [this]()
	{
		if (UFPGRoomSubsystem* R = Room()) { R->RequestRemoveSpectatorBot(R->GetLocalId(), R->GetState().SettingsVersion); }
	}, EButtonKind::Normal, 22.f, [this]()
	{
		const UFPGRoomSubsystem* R = Room();
		return CanEditSettings() && R->GetState().Spectators.ContainsByPredicate([](const FFPGRoomSpectator& S) { return S.bBot; });
	}));
	return H;
}

UWidget* UFPGLobbyWidget::BuildSpectatorWait()
{
	// 관전자의 출격 준비 시간 (D-62) — 선택 화면 대신 두 팀이 고르는 상황만 봅니다.
	UWidgetTree* T = WidgetTree;
	UVerticalBox* V = T->ConstructWidget<UVerticalBox>();
	V->AddChildToVerticalBox(MakeText(T, LOCTEXT("SpecWaitTitle", "관전 — 출격 준비 중"), Font(44.f, "Bold"), Ink()));
	V->AddChildToVerticalBox(MakeDynText([this]()
	{
		const UFPGRoomSubsystem* R = Room();
		return R ? FText::Format(LOCTEXT("SpecWaitSub", "선수들이 조종사 · 전투기 · 아이템을 고르고 있습니다 — {0}초 뒤 경기를 관전합니다"),
			FText::AsNumber(FMath::CeilToInt(R->GetState().SelectIn))) : FText::GetEmpty();
	}, Font(22.f), InkSub()))->SetPadding(FMargin(0.f, 2.f, 0.f, 20.f));
	UHorizontalBox* Cols = T->ConstructWidget<UHorizontalBox>();
	for (int32 Team = 0; Team < 2; ++Team)
	{
		UTextBlock* List = MakeDynText([this, Team]()
		{
			const UFPGRoomSubsystem* R = Room();
			if (!R) { return FText::GetEmpty(); }
			FString S = TeamLabel(this, Team).ToString() + TEXT("\n");
			for (const FFPGRoomPlayer& P : R->GetState().Players)
			{
				if (P.Team != Team) { continue; }
				S += FString::Printf(TEXT("\n%s  %s  %s"), P.bPicked ? TEXT("✔") : TEXT("…"), *P.Nickname, *AircraftName(P.AircraftId).ToString());
			}
			return FText::FromString(S);
		}, Font(24.f, "Bold"), Ink());
		List->SetColorAndOpacity(FSlateColor(TeamColor(this, Team)));
		UHorizontalBoxSlot* CS = Cols->AddChildToHorizontalBox(MakePlate(T, List, FMargin(24.f, 16.f), PlateDeep(), 12.f, TeamColor(this, Team), 1.5f));
		CS->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		CS->SetPadding(FMargin(0.f, 0.f, Team == 0 ? 16.f : 0.f, 0.f));
	}
	V->AddChildToVerticalBox(Cols);
	return V;
}

// ─────────────────────────────────────────────────────────────

void UFPGLobbyWidget::CreateRoom()
{
	UFPGRoomSubsystem* R = Room();
	if (!R || R->IsInRoom()) { return; }
	const UFPGProfileSubsystem* P = UFPGProfileSubsystem::Get(this);
	const UFPGProfileSave* S = P ? P->GetProfile() : nullptr;
	const FString Nick = (S && !S->PilotName.IsEmpty()) ? S->PilotName : FString(TEXT("PILOT"));
	const FName Map = (S && MapIds.Contains(S->LastMapId)) ? S->LastMapId : (MapIds.Num() > 0 ? MapIds[0] : FName(TEXT("MAP_SEOUL")));
	R->CreateLocalRoom(TEXT("local"), Nick, S ? S->AircraftId : FName(TEXT("AIRCRAFT_FALCON")), TEXT("BattleFFA"), Map,
		S ? FMath::Clamp(S->BotCount, 1, UFPGRoomSubsystem::MaxPlayers - 1) : 3);
}

void UFPGLobbyWidget::DemoChangeMap()
{
	StepMap(+1);
}

void UFPGLobbyWidget::StepMap(int32 Dir)
{
	UFPGRoomSubsystem* R = Room();
	if (!R || MapIds.Num() == 0) { return; }
	const int32 i = MapIds.IndexOfByKey(R->GetState().MapId);
	const FName Next = MapIds[(FMath::Max(i, 0) + Dir + MapIds.Num()) % MapIds.Num()];
	R->RequestChangeMap(R->GetLocalId(), Next, R->GetState().SettingsVersion);
}

void UFPGLobbyWidget::HandleStartMatch()
{
	const UFPGRoomSubsystem* R = Room();
	if (!R) { return; }
	if (UFPGGameFlowSubsystem* Flow = UFPGGameFlowSubsystem::Get(this)) { Flow->bLaunchedFromLobby = true; }
	AFPGFrontEndGameMode::LaunchMatchWith(this, R->GetState().ModeId, R->GetState().MapId, R->NumBots());
}

void UFPGLobbyWidget::HandleToast(const FFPGRoomToast& In)
{
	FToastEntry E;
	E.Type = In.Type;
	E.Title = In.Title;
	E.Color = In.Color;
	if (In.Type == TEXT("MAP_CHANGED") || In.Type == TEXT("MODE_CHANGED"))
	{
		auto Label = [this, &In](FName Id)
		{
			if (In.Type == TEXT("MODE_CHANGED")) { return ModeName(Id); }
			const int32 i = MapIds.IndexOfByKey(Id);
			return MapName(Id, MapLabels.IsValidIndex(i) ? MapLabels[i] : FString());
		};
		E.Body = FText::Format(LOCTEXT("ToastChange", "{0} → {1}\n준비 상태가 해제되었습니다"), Label(In.Before), Label(In.After));
	}
	else
	{
		E.Body = In.Body;
	}
	const bool bImportant = In.Type == TEXT("READY_REJECTED") || In.Type == TEXT("KICKED");
	E.TimeLeft = bImportant ? ToastImportantSec : ToastSec;

	// 같은 유형은 새로 쌓지 않고 갱신 + 타이머 리셋 (docs/09 §9.3)
	if (FToastEntry* Same = Toasts.FindByPredicate([&E](const FToastEntry& X) { return X.Type == E.Type; }))
	{
		*Same = E;
	}
	else
	{
		Toasts.Add(E);
		while (Toasts.Num() > ToastMax) { Toasts.RemoveAt(0); }
	}
	RebuildToasts();
}

void UFPGLobbyWidget::RebuildToasts()
{
	if (!ToastBox) { return; }
	ToastBox->ClearChildren();
	UWidgetTree* T = WidgetTree;
	for (const FToastEntry& E : Toasts)
	{
		UVerticalBox* V = T->ConstructWidget<UVerticalBox>();
		V->AddChildToVerticalBox(MakeText(T, E.Title, Font(22.f, "Bold"), E.Color));
		if (!E.Body.IsEmpty())
		{
			UTextBlock* B = MakeText(T, E.Body, Font(20.f), Ink());
			B->SetAutoWrapText(true);
			V->AddChildToVerticalBox(B);
		}
		ToastBox->AddChildToVerticalBox(Sized(T, MakeGlass(T, V, FMargin(20.f, 12.f), E.Color, 14.f), ToastWidth, 0.f))
			->SetPadding(FMargin(0.f, 0.f, 0.f, 8.f));
	}
}

void UFPGLobbyWidget::UpdateRows()
{
	const UFPGRoomSubsystem* R = Room();
	if (!R) { return; }
	const FFPGRoomState& S = R->GetState();
	const bool bTeam = UFPGRoomSubsystem::IsTeamMode(S.ModeId);
	// 빈 자리는 2칸까지만 보여 줌 (10칸 전부는 너무 비어 보임)
	const int32 Visible = FMath::Min(UFPGRoomSubsystem::MaxPlayers, FMath::Max(4, S.Players.Num() + 2 - (S.Players.Num() % 2)));
	for (int32 i = 0; i < Rows.Num(); ++i)
	{
		FRowWidgets& Row = Rows[i];
		if (!Row.Root) { continue; }
		Row.Root->SetVisibility(i < Visible ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
		const bool bHas = S.Players.IsValidIndex(i);
		Row.Root->SetRenderOpacity(bHas ? 1.f : 0.5f);
		if (!bHas) { Row.Status->SetText(FText::GetEmpty()); Row.Team->SetText(FText::GetEmpty()); continue; }
		const FFPGRoomPlayer& P = S.Players[i];
		Row.Status->SetText(P.bReady ? LOCTEXT("StReady", "✔ 준비") : LOCTEXT("StWait", "대기"));
		Row.Status->SetColorAndOpacity(FSlateColor(P.bReady ? Climb() : InkSub()));
		Row.Team->SetText(bTeam ? TeamLabel(this, P.Team) : FText::FromString(FString::Printf(TEXT("%02d"), i + 1)));
		Row.Team->SetColorAndOpacity(FSlateColor(bTeam ? TeamColor(this, P.Team) : InkSub()));
	}
}

void UFPGLobbyWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	const UFPGRoomSubsystem* R = Room();
	const bool bSelecting = R && R->IsInRoom() && R->GetState().Lock == EFPGRoomLock::Selecting;
	const bool bPicker = bSelecting && !R->IsLocalSpectator();   // 관전자는 고를 것이 없음 (D-62)
	if (StateSwitcher) { StateSwitcher->SetActiveWidgetIndex(bSelecting ? 2 : (R && R->IsInRoom() ? 1 : 0)); }
	if (TeamSelect)
	{
		TeamSelect->SetActive(bPicker);
		if (bPicker && !TeamSelect->IsInViewport()) { TeamSelect->AddToViewport(50); }
		else if (!bPicker && TeamSelect->IsInViewport()) { TeamSelect->RemoveFromParent(); }
	}
	// 관전석 줄 — 팀전 방에서만
	if (SpectatorRow)
	{
		const bool bTeamBattle = R && R->IsInRoom() && R->GetState().ModeId == FPGTeamBattle::ModeId();
		SpectatorRow->SetVisibility(bTeamBattle ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
		for (int32 i = 0; i < SpectatorSeats.Num(); ++i)
		{
			if (SpectatorSeats[i]) { SpectatorSeats[i]->SetRenderOpacity(R && R->GetState().Spectators.IsValidIndex(i) ? 1.f : 0.45f); }
		}
	}

	// 맵 색 띠
	if (R && R->IsInRoom())
	{
		const int32 i = MapIds.IndexOfByKey(R->GetState().MapId);
		const FLinearColor C = MapColors.IsValidIndex(i) ? MapColors[i] : PlateDeep();
		for (UBorder* B : Swatches) { if (B) { B->SetBrushColor(FLinearColor(C.R, C.G, C.B, 0.85f)); } }
	}
	UpdateRows();

	// 토스트 수명 — 마지막 0.4초 페이드
	bool bRemoved = false;
	for (int32 i = Toasts.Num() - 1; i >= 0; --i)
	{
		Toasts[i].TimeLeft -= InDeltaTime;
		if (Toasts[i].TimeLeft <= 0.f) { Toasts.RemoveAt(i); bRemoved = true; }
	}
	if (bRemoved) { RebuildToasts(); }
	else if (ToastBox)
	{
		for (int32 i = 0; i < Toasts.Num() && i < ToastBox->GetChildrenCount(); ++i)
		{
			ToastBox->GetChildAt(i)->SetRenderOpacity(FMath::Clamp(Toasts[i].TimeLeft / ToastFadeSec, 0.f, 1.f));
		}
	}
}

#undef LOCTEXT_NAMESPACE
