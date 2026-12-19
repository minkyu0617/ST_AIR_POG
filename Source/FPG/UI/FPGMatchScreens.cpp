#include "UI/FPGMatchScreens.h"

#include "UI/FPGHUD.h"
#include "UI/FPGHudWidget.h"
#include "UI/FPGMenuWidget.h"
#include "Core/Services/FPGDataRegistry.h"
#include "Core/Services/FPGProfileSubsystem.h"
#include "Flight/FPGInputHandler.h"
#include "Gameplay/FPGKillTally.h"
#include "Gameplay/FPGMatchFlow.h"
#include "Modes/FPGFrontEndGameMode.h"
#include "Core/FPGActorIterator.h"
#include "Flight/FPGAircraftPawn.h"
#include "World/FPGMapBlockout.h"
#include "GameFramework/GameModeBase.h"
#include "Kismet/GameplayStatics.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/ProgressBar.h"
#include "Components/SizeBox.h"
#include "Components/Spacer.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/WidgetSwitcher.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/CommandLine.h"

#define LOCTEXT_NAMESPACE "FPGMatchScreens"

using namespace FPGHud;
using namespace FPGUi;

namespace
{
	/** 뒤로·닫기 버튼 — 내려가는 취소음 (docs/18 UI). */
	UFPGMenuButton* BackButton(UFPGMenuButton* B)
	{
		if (B) { B->SetClickSound(EFPGSfx::UI_Back); }
		return B;
	}

	UCanvasPanelSlot* Fill(UCanvasPanel* Root, UWidget* W)
	{
		UCanvasPanelSlot* S = Root->AddChildToCanvas(W);
		S->SetAnchors(FAnchors(0.f, 0.f, 1.f, 1.f));
		S->SetOffsets(FMargin(0.f));
		return S;
	}

	UCanvasPanelSlot* Center(UCanvasPanel* Root, UWidget* W, const FVector2D& Anchor = FVector2D(0.5, 0.5), const FVector2D& Offset = FVector2D::ZeroVector)
	{
		UCanvasPanelSlot* S = Root->AddChildToCanvas(W);
		S->SetAnchors(FAnchors(Anchor.X, Anchor.Y));
		S->SetAlignment(Anchor);
		S->SetPosition(Offset);
		S->SetAutoSize(true);
		return S;
	}

	FText RankText(int32 Rank) { return FText::Format(LOCTEXT("RankFmt", "{0}위"), FText::AsNumber(Rank)); }

	FText XpLineLabel(FName Id)
	{
		if (Id == TEXT("COMPLETE"))  { return LOCTEXT("Xp_Complete", "경기 완료"); }
		if (Id == TEXT("WIN"))       { return LOCTEXT("Xp_Win", "1위"); }
		if (Id == TEXT("KILLS"))     { return LOCTEXT("Xp_Kills", "격추"); }
		if (Id == TEXT("DISTANCE"))  { return LOCTEXT("Xp_Dist", "비행 거리"); }
		if (Id == TEXT("RECORD"))    { return LOCTEXT("Xp_Record", "신기록"); }
		if (Id == TEXT("DAILY_WIN")) { return LOCTEXT("Xp_Daily", "오늘 첫 승리"); }
		if (Id == TEXT("MISSION"))   { return LOCTEXT("Xp_Mission", "미션 첫 클리어"); }
		return FText::FromName(Id);
	}
}

// ─────────────────────────────────────────────────────────────
// 카운트다운
// ─────────────────────────────────────────────────────────────

void UFPGCountdownWidget::BuildTree()
{
	UWidgetTree* T = WidgetTree;
	UCanvasPanel* Root = T->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("CountdownRoot"));
	T->RootWidget = Root;

	UVerticalBox* V = T->ConstructWidget<UVerticalBox>();
	Number = MakeText(T, FText::GetEmpty(), Numeric(220.f), Ink());
	Number->SetJustification(ETextJustify::Center);
	Number->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
	Number->SetShadowOffset(FVector2D(0.f, 4.f));
	V->AddChildToVerticalBox(Number)->SetHorizontalAlignment(HAlign_Center);
	Subtitle = MakeText(T, FText::GetEmpty(), Font(26.f, "Bold"), Record());
	Subtitle->SetJustification(ETextJustify::Center);
	V->AddChildToVerticalBox(Subtitle)->SetHorizontalAlignment(HAlign_Center);
	Center(Root, V, FVector2D(0.5, 0.42));
	SetVisibility(ESlateVisibility::HitTestInvisible);
}

void UFPGCountdownWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	const UFPGMatchFlowSubsystem* Flow = UFPGMatchFlowSubsystem::Get(this);
	const UWorld* World = GetWorld();
	if (!Flow || !World || !Number) { return; }

	if (Flow->GetPhase() == EFPGMatchPhase::Countdown)
	{
		const float Left = Flow->GetCountdownRemaining();
		const int32 N = FMath::Max(1, FMath::CeilToInt(Left));
		const float Frac = Left - FMath::FloorToFloat(Left - KINDA_SMALL_NUMBER);   // 1 → 0 (숫자마다)
		Number->SetText(FText::AsNumber(N));
		Number->SetColorAndOpacity(FSlateColor(N == 1 ? Select() : Ink()));
		// 숫자가 바뀔 때 1.35 배에서 줄어듦
		Number->SetRenderScale(FVector2D(1.f + 0.35f * FMath::Clamp((Frac - 0.7f) / 0.3f, 0.f, 1.f)));
		Number->SetRenderOpacity(1.f);
		Subtitle->SetText(Flow->GetCountdownSubtitle());
		Subtitle->SetRenderOpacity(1.f);
		return;
	}

	const float Since = World->GetTimeSeconds() - Flow->GetPlayingSince();
	if (Flow->GetPhase() == EFPGMatchPhase::Playing && Since >= 0.f && Since < 0.8f)
	{
		Number->SetText(LOCTEXT("Go", "GO!"));
		Number->SetColorAndOpacity(FSlateColor(Poi()));
		Number->SetRenderScale(FVector2D(1.f + 0.6f * Since));
		Number->SetRenderOpacity(1.f - Since / 0.8f);
		Subtitle->SetRenderOpacity(0.f);
		return;
	}
	Number->SetRenderOpacity(0.f);
	Subtitle->SetRenderOpacity(0.f);
}

// ─────────────────────────────────────────────────────────────
// 일시정지
// ─────────────────────────────────────────────────────────────

void UFPGPauseWidget::NativeConstruct()
{
	Super::NativeConstruct();
	FPGSounds::Play2D(this, EFPGSfx::UI_Panel_Open_HUD, 1.f, 1.f, /*bUI=*/true);   // 창 열기 (docs/18 UI)
}

void UFPGPauseWidget::BuildTree()
{
	UWidgetTree* T = WidgetTree;
	UCanvasPanel* Root = T->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("PauseRoot"));
	T->RootWidget = Root;
	Fill(Root, MakeScrim(T, Hex(TEXT("030914"), 0.55f)));

	UVerticalBox* V = T->ConstructWidget<UVerticalBox>();
	V->AddChildToVerticalBox(MakeText(T, LOCTEXT("PauseTitle", "일시정지"), Font(48.f, "Bold"), Ink()));
	V->AddChildToVerticalBox(MakeDynText([this]()
	{
		// 지금 경기의 실제 값 — 프로필(마지막 고른 값)이 아니라 월드에서 읽습니다.
		const UWorld* World = GetWorld();
		const AGameModeBase* GM = World ? World->GetAuthGameMode() : nullptr;
		const FString Mode = GM ? UGameplayStatics::ParseOption(GM->OptionsString, TEXT("FPGPlayMode")) : FString();
		FName Map = NAME_None;
		for (TFPGActorIterator<AFPGMapBlockout> It(const_cast<UWorld*>(World)); It; ++It) { Map = It->GetMapId(); break; }
		const APlayerController* PC = GetOwningPlayer();
		const AFPGAircraftPawn* Pawn = PC ? Cast<AFPGAircraftPawn>(PC->GetPawn()) : nullptr;
		TArray<FText> Parts;
		Parts.Add(Mode.IsEmpty() ? LOCTEXT("FreeFlight", "자유 비행") : ModeName(FName(*Mode)));
		if (!Map.IsNone()) { Parts.Add(MapName(Map)); }
		if (Pawn) { Parts.Add(AircraftName(Pawn->GetAircraftId())); }
		return FText::Join(LOCTEXT("Dot", " · "), Parts);
	}, Font(20.f), InkSub()))->SetPadding(FMargin(0.f, 0.f, 0.f, 24.f));

	Pages = T->ConstructWidget<UWidgetSwitcher>();
	Pages->AddChild(BuildMain());
	Pages->AddChild(BuildSettings());
	Pages->AddChild(BuildControls());
	V->AddChildToVerticalBox(Pages);

	UWidget* Panel = Sized(T, MakeGlass(T, V, FMargin(40.f, 32.f, 40.f, 36.f), Select()), 620.f, 0.f);
	Center(Root, Panel, FVector2D(0.f, 0.5f), FVector2D(96.f, 0.f));

}

UWidget* UFPGPauseWidget::BuildMain()
{
	UWidgetTree* T = WidgetTree;
	UVerticalBox* V = T->ConstructWidget<UVerticalBox>();
	auto Add = [&](UWidget* W) { V->AddChildToVerticalBox(W)->SetPadding(FMargin(0.f, 0.f, 0.f, 12.f)); };

	Add(BackButton(MakeTextButton(LOCTEXT("Resume", "계속하기"), [this]() { if (OnResume) { OnResume(); } }, EButtonKind::Primary, 30.f)));
	Add(MakeTextButton(LOCTEXT("Restart", "다시 시작"), [this]() { AFPGFrontEndGameMode::Relaunch(this); }));
	Add(MakeTextButton(LOCTEXT("Settings", "설정"), [this]() { ShowPage(1); }));
	Add(MakeTextButton(LOCTEXT("Controls", "조작법"), [this]() { ShowPage(2); }));

	// 홈으로 · 게임 종료 — 실수로 판을 잃지 않게 한 번 더 확인합니다.
	auto Confirmable = [&](int32 Id, const FText& Label, const FText& Confirm, TFunction<void()> Act)
	{
		UTextBlock* L = MakeDynText([this, Id, Label, Confirm]() { return ConfirmAction == Id ? Confirm : Label; }, Font(26.f, "Bold"), Ink());
		L->SetJustification(ETextJustify::Center);
		Add(MakeButton(L, [this, Id, Act]()
		{
			if (ConfirmAction == Id) { Act(); }
			else { ConfirmAction = Id; }
		}, [this, Id]() { return ConfirmAction == Id; }, nullptr, EButtonKind::Normal, FMargin(28.f, 14.f)));
	};
	Confirmable(1, LOCTEXT("Home", "홈으로"), LOCTEXT("HomeConfirm", "한 번 더 누르면 경기를 포기하고 홈으로"),
		[this]()
		{
			const UFPGGameFlowSubsystem* Flow = UFPGGameFlowSubsystem::Get(this);
			AFPGFrontEndGameMode::OpenHome(this, Flow && Flow->bLaunchedFromLobby);
		});
	Confirmable(2, LOCTEXT("Quit", "게임 종료"), LOCTEXT("QuitConfirm", "한 번 더 누르면 게임을 끕니다"),
		[this]() { UKismetSystemLibrary::QuitGame(this, GetOwningPlayer(), EQuitPreference::Quit, false); });

	UTextBlock* Note = MakeText(T, LOCTEXT("PauseNote", "싱글에서는 게임이 멈춥니다. 멀티(M3)에서는 경기가 계속 진행됩니다."), Font(20.f), InkSub());
	Note->SetAutoWrapText(true);
	V->AddChildToVerticalBox(Note)->SetPadding(FMargin(0.f, 8.f, 0.f, 0.f));
	return V;
}

UWidget* UFPGPauseWidget::MakeStepper(const FText& Label, TFunction<FText()> Value, TFunction<void(int32)> OnStep)
{
	UWidgetTree* T = WidgetTree;
	UHorizontalBox* Row = T->ConstructWidget<UHorizontalBox>();
	UHorizontalBoxSlot* LS = Row->AddChildToHorizontalBox(MakeText(T, Label, Font(24.f, "Medium"), Ink()));
	LS->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	LS->SetVerticalAlignment(VAlign_Center);
	auto Arrow = [&](const TCHAR* Glyph, int32 Dir)
	{
		UTextBlock* A = MakeText(T, FText::FromString(Glyph), Font(30.f, "Bold"), Ink());
		A->SetJustification(ETextJustify::Center);
		UFPGMenuButton* B = MakeButton(A, [this, OnStep, Dir]() { OnStep(Dir); SaveSettings(); }, nullptr, nullptr,
			EButtonKind::Normal, FMargin(0.f, 2.f));
		B->SetClickSound(EFPGSfx::UI_Toggle);   // 설정 변경음 (docs/18 UI)
		return Sized(T, B, 52.f, 52.f);
	};
	Row->AddChildToHorizontalBox(Arrow(TEXT("‹"), -1))->SetVerticalAlignment(VAlign_Center);
	UTextBlock* V = MakeDynText(MoveTemp(Value), Font(24.f, "Bold"), Ink());
	V->SetJustification(ETextJustify::Center);
	Row->AddChildToHorizontalBox(Sized(T, V, 170.f, 0.f))->SetVerticalAlignment(VAlign_Center);
	Row->AddChildToHorizontalBox(Arrow(TEXT("›"), +1))->SetVerticalAlignment(VAlign_Center);
	UVerticalBox* Wrap = T->ConstructWidget<UVerticalBox>();
	Wrap->AddChildToVerticalBox(MakePlate(T, Row, FMargin(20.f, 8.f, 10.f, 8.f), Hex(TEXT("0A1A2E"), 0.40f), 10.f, Hex(TEXT("FFFFFF"), 0.08f)))
		->SetPadding(FMargin(0.f, 0.f, 0.f, 8.f));
	return Wrap;
}

UWidget* UFPGPauseWidget::BuildSettings()
{
	UWidgetTree* T = WidgetTree;
	UVerticalBox* V = T->ConstructWidget<UVerticalBox>();
	auto Settings = [this]() -> FFPGUserSettings*
	{
		UFPGProfileSubsystem* P = UFPGProfileSubsystem::Get(this);
		return P ? &P->GetProfile()->Settings : nullptr;
	};
	auto Pct = [](float V) { return FText::Format(LOCTEXT("PctFmt", "{0}%"), FText::AsNumber(FMath::RoundToInt(V * 100.f))); };
	auto Vol = [&](const FText& Label, float FFPGUserSettings::* Field)
	{
		V->AddChildToVerticalBox(MakeStepper(Label,
			[Settings, Pct, Field]() { FFPGUserSettings* S = Settings(); return S ? Pct(S->*Field) : FText::GetEmpty(); },
			[Settings, Field](int32 Dir) { if (FFPGUserSettings* S = Settings()) { S->*Field = FMath::Clamp(FMath::RoundToFloat((S->*Field + Dir * 0.1f) * 10.f) / 10.f, 0.f, 1.f); } }));
	};
	Vol(LOCTEXT("S_Master", "마스터 볼륨"), &FFPGUserSettings::MasterVolume);
	Vol(LOCTEXT("S_Music", "음악"), &FFPGUserSettings::MusicVolume);
	Vol(LOCTEXT("S_Sfx", "효과음"), &FFPGUserSettings::SfxVolume);
	auto Toggle = [&](const FText& Label, bool FFPGUserSettings::* Field, const FText& OnT, const FText& OffT)
	{
		V->AddChildToVerticalBox(MakeStepper(Label,
			[Settings, Field, OnT, OffT]() { FFPGUserSettings* S = Settings(); return S && S->*Field ? OnT : OffT; },
			[Settings, Field](int32) { if (FFPGUserSettings* S = Settings()) { S->*Field = !(S->*Field); } }));
	};
	Toggle(LOCTEXT("S_Blur", "모션 블러"), &FFPGUserSettings::bMotionBlur, LOCTEXT("On", "켬"), LOCTEXT("Off", "끔"));
	Toggle(LOCTEXT("S_Minimap", "미니맵 방향"), &FFPGUserSettings::bMinimapNorthUp, LOCTEXT("NorthUp", "북쪽 고정"), LOCTEXT("HeadingUp", "기수 정렬"));
	Toggle(LOCTEXT("S_View", "시점"), &FFPGUserSettings::bCockpitView, LOCTEXT("ViewCockpit", "조종석 (1인칭)"), LOCTEXT("ViewChase", "추적 (3인칭)"));

	UTextBlock* Note = MakeText(T, LOCTEXT("SettingsNote", "그래픽 품질·해상도는 홈 화면 → 환경 설정에서 바꿉니다."), Font(20.f), InkSub());
	Note->SetAutoWrapText(true);
	V->AddChildToVerticalBox(Note)->SetPadding(FMargin(0.f, 4.f, 0.f, 16.f));
	V->AddChildToVerticalBox(BackButton(MakeTextButton(LOCTEXT("Back", "뒤로"), [this]() { ShowPage(0); })));
	return V;
}

UWidget* UFPGPauseWidget::BuildControls()
{
	UWidgetTree* T = WidgetTree;
	UVerticalBox* V = T->ConstructWidget<UVerticalBox>();
	const FFPGKeyBindings Keys;
	struct FRow { FText Label; FText Key; };
	const FRow Rows[] = {
		{ LOCTEXT("K_Thrust", "가속 · 감속"), FText::Format(LOCTEXT("KeyPair", "{0} / {1}"), Keys.Thrust.GetDisplayName(false), Keys.Brake.GetDisplayName(false)) },
		{ LOCTEXT("K_Roll", "롤 (기울기)"),   FText::Format(LOCTEXT("KeyPair", "{0} / {1}"), Keys.RollLeft.GetDisplayName(false), Keys.RollRight.GetDisplayName(false)) },
		{ LOCTEXT("K_Vector", "벡터 기동"),   FText::Format(LOCTEXT("KeyVector", "{0} + 방향"), Keys.Vector.GetDisplayName(false)) },
		{ LOCTEXT("K_Boost", "부스트"),       Keys.Boost.GetDisplayName(false) },
		{ LOCTEXT("K_Fire", "무기 · 아이템"), Keys.Fire.GetDisplayName(false) },
		{ LOCTEXT("K_Item", "아이템 변경"),   Keys.CycleItem.GetDisplayName(false) },
		{ LOCTEXT("K_Shop", "무기점 구매"),   LOCTEXT("KeyShop", "1 ~ 4") },
		{ LOCTEXT("K_AllyView", "팀전 아군 시점 (0 닫기)"), LOCTEXT("KeyAllyView", "1 ~ 4") },
		{ LOCTEXT("K_Offer", "기체 제안 수락"), EKeys::F.GetDisplayName(false) },
		{ LOCTEXT("K_View", "시점 전환 (조종석 ↔ 추적)"), Keys.ToggleView.GetDisplayName(false) },
		{ LOCTEXT("K_DroneMode", "드론 명령 (HIVE: 호위 → 공격 → 정찰)"), Keys.DroneMode.GetDisplayName(false) },
		{ LOCTEXT("K_DroneStrike", "드론 자폭 (HIVE: 한 기씩)"), Keys.DroneStrike.GetDisplayName(false) },
		{ LOCTEXT("K_DroneCam", "드론 카메라 (HIVE: 1 → 2 → 3 → 끄기)"), Keys.DroneCam.GetDisplayName(false) },
	};
	for (const FRow& R : Rows)
	{
		UHorizontalBox* H = T->ConstructWidget<UHorizontalBox>();
		UHorizontalBoxSlot* LS = H->AddChildToHorizontalBox(MakeText(T, R.Label, Font(22.f, "Medium"), Ink()));
		LS->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		LS->SetVerticalAlignment(VAlign_Center);
		H->AddChildToHorizontalBox(MakeKeycap(T, R.Key));
		V->AddChildToVerticalBox(MakePlate(T, H, FMargin(18.f, 6.f), Hex(TEXT("0A1A2E"), 0.40f), 10.f, Hex(TEXT("FFFFFF"), 0.08f)))
			->SetPadding(FMargin(0.f, 0.f, 0.f, 6.f));
	}

	// docs/09 §9.7 — "재확인은 설정 > 조작법"
	UTextBlock* TL = MakeDynText([this]()
	{
		const UFPGProfileSubsystem* P = UFPGProfileSubsystem::Get(this);
		return P && !P->GetProfile()->bTutorialDone ? LOCTEXT("TutOn", "튜토리얼: 다음 출격에서 안내함") : LOCTEXT("TutOff", "튜토리얼 다시 보기 (다음 출격부터)");
	}, Font(22.f, "Bold"), Ink());
	TL->SetJustification(ETextJustify::Center);
	V->AddChildToVerticalBox(MakeButton(TL, [this]()
	{
		if (UFPGProfileSubsystem* P = UFPGProfileSubsystem::Get(this))
		{
			P->GetProfile()->bTutorialDone = !P->GetProfile()->bTutorialDone;
			P->Save();
		}
	}))->SetPadding(FMargin(0.f, 10.f, 0.f, 12.f));
	V->AddChildToVerticalBox(BackButton(MakeTextButton(LOCTEXT("Back", "뒤로"), [this]() { ShowPage(0); })));
	return V;
}

void UFPGPauseWidget::SaveSettings()
{
	UFPGProfileSubsystem* P = UFPGProfileSubsystem::Get(this);
	if (!P) { return; }
	P->Save();
	P->ApplyRuntimeSettings();
	const APlayerController* PC = GetOwningPlayer();
	if (const AFPGHUD* Hud = PC ? Cast<AFPGHUD>(PC->GetHUD()) : nullptr)
	{
		if (UFPGHudWidget* W = Hud->GetHudWidget()) { W->SetMinimapNorthUp(P->GetProfile()->Settings.bMinimapNorthUp); }
	}
	// 시점 (D-57) — 일시정지 설정에서 바꾸면 바로 적용
	if (AFPGAircraftPawn* Me = PC ? Cast<AFPGAircraftPawn>(PC->GetPawn()) : nullptr)
	{
		if (Me->IsCockpitView() != P->GetProfile()->Settings.bCockpitView) { Me->SetCockpitView(P->GetProfile()->Settings.bCockpitView); }
	}
}

void UFPGPauseWidget::ShowPage(int32 Index)
{
	PageIndex = FMath::Clamp(Index, 0, 2);
	ConfirmAction = 0;
	if (Pages) { Pages->SetActiveWidgetIndex(PageIndex); }
	RefreshDynamic();
}

FReply UFPGPauseWidget::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	const FKey Key = InKeyEvent.GetKey();
	if (Key == EKeys::Escape || Key == EKeys::Gamepad_FaceButton_Right || Key == EKeys::Gamepad_Special_Right)
	{
		if (PageIndex != 0 || ConfirmAction != 0) { ShowPage(0); }
		else if (OnResume) { OnResume(); }
		return FReply::Handled();
	}
	return Super::NativeOnKeyDown(InGeometry, InKeyEvent);
}

// ─────────────────────────────────────────────────────────────
// 결과
// ─────────────────────────────────────────────────────────────

void UFPGResultsWidget::BuildTree()
{
	bAutoReturn = !FParse::Param(FCommandLine::Get(), TEXT("FPGMatchTest"));

	UWidgetTree* T = WidgetTree;
	UCanvasPanel* Root = T->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("ResultsRoot"));
	T->RootWidget = Root;
	Fill(Root, MakeScrim(T, Hex(TEXT("030914"), 0.62f)));

	const UFPGMatchFlowSubsystem* Flow = UFPGMatchFlowSubsystem::Get(this);
	const FFPGMatchResult Empty;
	const FFPGMatchResult& R = Flow ? Flow->GetResult() : Empty;
	const UFPGGameFlowSubsystem* GameFlow = UFPGGameFlowSubsystem::Get(this);
	const bool bLobby = GameFlow && GameFlow->bLaunchedFromLobby;

	UVerticalBox* V = T->ConstructWidget<UVerticalBox>();

	// ── 머리: 순위 ──
	{
		UHorizontalBox* H = T->ConstructWidget<UHorizontalBox>();
		const bool bWin = R.PlayerRank == 1 && R.Rows.Num() > 1;
		UTextBlock* Rank = MakeText(T, R.PlayerRank > 0 ? RankText(R.PlayerRank) : LOCTEXT("NoRank", "—"), Numeric(96.f), bWin ? Select() : Ink());
		H->AddChildToHorizontalBox(Rank)->SetVerticalAlignment(VAlign_Bottom);
		UVerticalBox* Side = T->ConstructWidget<UVerticalBox>();
		Side->AddChildToVerticalBox(MakeText(T, bWin ? LOCTEXT("Victory", "승리!") : LOCTEXT("MatchOver", "경기 종료"), Font(40.f, "Bold"), bWin ? Select() : Ink()));
		Side->AddChildToVerticalBox(MakeText(T, FText::Format(LOCTEXT("ResultSub", "{0} · {1} · {2} · {3}"),
			MapName(R.MapId), ModeName(R.ModeId), FText::FromString(R.Reason), Clock(R.DurationSec)), Font(22.f, "Medium"), InkSub()));
		H->AddChildToHorizontalBox(Side)->SetPadding(FMargin(28.f, 0.f, 0.f, 14.f));
		V->AddChildToVerticalBox(H)->SetPadding(FMargin(0.f, 0.f, 0.f, 22.f));
	}

	// ── 순위표 ──
	{
		UVerticalBox* Table = T->ConstructWidget<UVerticalBox>();
		auto Cell = [&](UHorizontalBox* H, const FText& Text, float Width, const FLinearColor& Color, bool bRight, const char* Weight = "Medium")
		{
			UTextBlock* C = MakeText(T, Text, Font(22.f, Weight), Color);
			if (bRight) { C->SetJustification(ETextJustify::Right); }
			UHorizontalBoxSlot* S = H->AddChildToHorizontalBox(Width > 0.f ? static_cast<UWidget*>(Sized(T, C, Width, 0.f)) : static_cast<UWidget*>(C));
			if (Width <= 0.f) { S->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); }
			S->SetVerticalAlignment(VAlign_Center);
		};
		{
			UHorizontalBox* H = T->ConstructWidget<UHorizontalBox>();
			Cell(H, LOCTEXT("H_Rank", "순위"), 90.f, InkSub(), false);
			Cell(H, LOCTEXT("H_Name", "조종사"), 0.f, InkSub(), false);
			Cell(H, LOCTEXT("H_Air", "기체"), 140.f, InkSub(), false);
			// D-73 — 경기 중 스코어보드(Tab)와 같은 순서: 처치 · 격추당함 · 도움 · 피해
			Cell(H, LOCTEXT("H_Kills", "처치"), 80.f, InkSub(), true);
			Cell(H, LOCTEXT("H_Deaths", "격추당함"), 120.f, InkSub(), true);
			Cell(H, LOCTEXT("H_Assists", "도움"), 80.f, InkSub(), true);
			Cell(H, LOCTEXT("H_Damage", "피해"), 110.f, InkSub(), true);
			Cell(H, LOCTEXT("H_Best", "최고 연속"), 120.f, InkSub(), true);
			Cell(H, LOCTEXT("H_Lives", "남은 목숨"), 120.f, InkSub(), true);
			Table->AddChildToVerticalBox(H)->SetPadding(FMargin(20.f, 0.f, 20.f, 6.f));
		}
		for (int32 i = 0; i < R.Rows.Num(); ++i)
		{
			const FFPGResultRow& Row = R.Rows[i];
			UHorizontalBox* H = T->ConstructWidget<UHorizontalBox>();
			Cell(H, RankText(i + 1), 90.f, i == 0 ? Select() : Ink(), false, "Bold");
			UImage* Dot = T->ConstructWidget<UImage>();
			Dot->SetBrush(RoundedBrush(Row.Color, 6.f));
			H->AddChildToHorizontalBox(Sized(T, Dot, 12.f, 12.f))->SetVerticalAlignment(VAlign_Center);
			H->AddChildToHorizontalBox(T->ConstructWidget<USpacer>())->SetPadding(FMargin(6.f, 0.f));
			FText Name = FText::FromString(Row.Name);
			if (Row.bEliminated) { Name = FText::Format(LOCTEXT("Eliminated", "{0}  (탈락)"), Name); }
			Cell(H, Name, 0.f, Row.bIsPlayer ? Select() : Ink(), false, Row.bIsPlayer ? "Bold" : "Medium");
			Cell(H, AircraftName(Row.AircraftId), 140.f, InkSub(), false);
			Cell(H, FText::AsNumber(Row.Kills), 80.f, Ink(), true, "Bold");
			Cell(H, FText::AsNumber(Row.Deaths), 120.f, Hex(TEXT("FF6A5C")), true, "Bold");
			Cell(H, FText::AsNumber(Row.Assists), 80.f, HpHealthy(), true, "Bold");
			Cell(H, FText::AsNumber(FMath::RoundToInt(Row.Damage)), 110.f, Ink(), true);
			{
				const FText Badge = FPGKillTally::BadgeName(Row.BestMulti);
				Cell(H, Badge.IsEmpty() ? FText::FromString(TEXT("—")) : Badge, 120.f, Badge.IsEmpty() ? InkSub() : Select(), true, "Bold");
			}
			Cell(H, FText::AsNumber(Row.LivesLeft), 120.f, Ink(), true);
			const FLinearColor Fill = Row.bIsPlayer ? Hex(TEXT("FFC23D"), 0.14f) : Hex(TEXT("0A1A2E"), 0.40f);
			const FLinearColor Edge = Row.bIsPlayer ? Select() : Hex(TEXT("FFFFFF"), 0.08f);
			Table->AddChildToVerticalBox(MakePlate(T, H, FMargin(20.f, 8.f), Fill, 10.f, Edge, Row.bIsPlayer ? 1.5f : 1.f))
				->SetPadding(FMargin(0.f, 0.f, 0.f, 6.f));
		}
		V->AddChildToVerticalBox(Table);
	}

	// ── 보상 (docs/09 §9.6 · docs/07) ──
	if (R.bHasRewards)
	{
		const FFPGMatchRewards& W = R.Rewards;
		UHorizontalBox* H = T->ConstructWidget<UHorizontalBox>();

		UVerticalBox* Left = T->ConstructWidget<UVerticalBox>();
		UHorizontalBox* Gains = T->ConstructWidget<UHorizontalBox>();
		Gains->AddChildToHorizontalBox(MakeText(T, FText::Format(LOCTEXT("XpGain", "+{0} XP"), FText::AsNumber(W.TotalXp)), Numeric(44.f), Boost()));
		Gains->AddChildToHorizontalBox(MakeText(T, FText::Format(LOCTEXT("CoinGain", "+{0} Sky Coin"), FText::AsNumber(W.SkyCoin)), Numeric(44.f), Record()))
			->SetPadding(FMargin(36.f, 0.f, 0.f, 0.f));
		Left->AddChildToVerticalBox(Gains);
		TArray<FText> Parts;
		for (const TPair<FName, int32>& L : W.XpLines)
		{
			Parts.Add(FText::Format(LOCTEXT("XpLine", "{0} +{1}"), XpLineLabel(L.Key), FText::AsNumber(L.Value)));
		}
		Left->AddChildToVerticalBox(MakeText(T, FText::Join(LOCTEXT("Sep", " · "), Parts), Font(20.f), InkSub()))->SetPadding(FMargin(0.f, 2.f, 0.f, 10.f));

		// 레벨 막대 — 보상 반영 후 값
		Left->AddChildToVerticalBox(MakeDynText([this, W]()
		{
			const UFPGProfileSubsystem* P = UFPGProfileSubsystem::Get(this);
			int64 Into = 0, Need = 0;
			if (P) { P->GetLevelProgress(Into, Need); }
			const FText Lv = W.LevelAfter > W.LevelBefore
				? FText::Format(LOCTEXT("LvUp", "레벨 업!  Lv.{0} → Lv.{1}"), FText::AsNumber(W.LevelBefore), FText::AsNumber(W.LevelAfter))
				: FText::Format(LOCTEXT("Lv", "Lv.{0}"), FText::AsNumber(W.LevelAfter));
			return Need > 0 ? FText::Format(LOCTEXT("LvNext", "{0}   ·   다음 레벨까지 {1} XP"), Lv, FText::AsNumber(Need - Into))
				: FText::Format(LOCTEXT("LvMax", "{0}   ·   최고 레벨"), Lv);
		}, Font(22.f, "Bold"), W.LevelAfter > W.LevelBefore ? Climb() : Ink()));
		Left->AddChildToVerticalBox(Sized(T, MakeDynBar([this]()
		{
			const UFPGProfileSubsystem* P = UFPGProfileSubsystem::Get(this);
			int64 Into = 0, Need = 0;
			return P ? P->GetLevelProgress(Into, Need) : 0.f;
		}, Boost(), 8.f), 640.f, 8.f))->SetPadding(FMargin(0.f, 8.f, 0.f, 0.f));

		TArray<FText> Unlocks;
		for (const FName Id : W.UnlockedAircraft) { Unlocks.Add(FText::Format(LOCTEXT("UnlockAir", "기체 {0}"), AircraftName(Id))); }
		if (W.UnlockedModules.Num() > 0) { Unlocks.Add(FText::Format(LOCTEXT("UnlockMod", "부품 {0}종 (상점은 M2)"), FText::AsNumber(W.UnlockedModules.Num()))); }
		if (Unlocks.Num() > 0)
		{
			Left->AddChildToVerticalBox(MakeText(T, FText::Format(LOCTEXT("Unlocked", "새로 해금: {0}"), FText::Join(LOCTEXT("Sep2", ", "), Unlocks)),
				Font(22.f, "Bold"), Poi()))->SetPadding(FMargin(0.f, 10.f, 0.f, 0.f));
		}
		H->AddChildToHorizontalBox(Left);
		V->AddChildToVerticalBox(MakePlate(T, H, FMargin(24.f, 16.f), Hex(TEXT("0A1A2E"), 0.45f), 12.f, Hex(TEXT("FFFFFF"), 0.10f)))
			->SetPadding(FMargin(0.f, 18.f, 0.f, 0.f));
	}
	else
	{
		V->AddChildToVerticalBox(MakeText(T, LOCTEXT("NoReward", "자동 테스트 경기 — 보상을 지급하지 않습니다."), Font(20.f), InkSub()))
			->SetPadding(FMargin(0.f, 14.f, 0.f, 0.f));
	}

	// ── 버튼 ──
	{
		UHorizontalBox* H = T->ConstructWidget<UHorizontalBox>();
		H->AddChildToHorizontalBox(MakeDynText([this, bLobby]()
		{
			if (!bAutoReturn) { return FText::GetEmpty(); }
			const int32 Left = FMath::Max(0, FMath::CeilToInt(AutoReturnSec - Elapsed));
			return FText::Format(bLobby ? LOCTEXT("AutoLobby", "{0}초 후 자동으로 로비로") : LOCTEXT("AutoHome", "{0}초 후 자동으로 홈으로"), FText::AsNumber(Left));
		}, Font(20.f), InkSub()))->SetVerticalAlignment(VAlign_Center);
		H->AddChildToHorizontalBox(T->ConstructWidget<USpacer>())->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		H->AddChildToHorizontalBox(MakeTextButton(LOCTEXT("Rematch", "다시 하기"), [this]() { Rematch(); }, EButtonKind::Normal, 28.f));
		H->AddChildToHorizontalBox(MakeTextButton(bLobby ? LOCTEXT("ToLobby", "로비로") : LOCTEXT("ToHome", "홈으로"),
			[this]() { GoBack(); }, EButtonKind::Primary, 28.f))->SetPadding(FMargin(14.f, 0.f, 0.f, 0.f));
		V->AddChildToVerticalBox(H)->SetPadding(FMargin(0.f, 24.f, 0.f, 0.f));
	}

	Center(Root, Sized(T, MakeGlass(T, V, FMargin(48.f, 36.f, 48.f, 36.f), Select(), 20.f), 1240.f, 0.f));
}

void UFPGResultsWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	Elapsed += InDeltaTime;
	if (bAutoReturn && !bLeaving && Elapsed >= AutoReturnSec) { GoBack(); }
}

void UFPGResultsWidget::GoBack()
{
	if (bLeaving) { return; }
	bLeaving = true;
	const UFPGGameFlowSubsystem* Flow = UFPGGameFlowSubsystem::Get(this);
	AFPGFrontEndGameMode::OpenHome(this, Flow && Flow->bLaunchedFromLobby);
}

void UFPGResultsWidget::Rematch()
{
	if (bLeaving) { return; }
	bLeaving = true;
	AFPGFrontEndGameMode::Relaunch(this);
}

FReply UFPGResultsWidget::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	const FKey Key = InKeyEvent.GetKey();
	if (Key == EKeys::Escape || Key == EKeys::Gamepad_FaceButton_Right) { GoBack(); return FReply::Handled(); }
	if (Key == EKeys::R) { Rematch(); return FReply::Handled(); }
	return Super::NativeOnKeyDown(InGeometry, InKeyEvent);
}

#undef LOCTEXT_NAMESPACE
