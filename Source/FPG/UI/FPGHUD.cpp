#include "UI/FPGHUD.h"

#include "Blueprint/UserWidget.h"
#include "GameFramework/PlayerController.h"
#include "UI/FPGHudWidget.h"
#include "UI/FPGCombatFeed.h"
#include "UI/FPGFullMapWidget.h"
#include "Gameplay/FPGSignals.h"
#include "Gameplay/FPGLoadoutComponent.h"
#include "Flight/FPGAircraftPawn.h"
#include "Core/Audio/FPGSounds.h"
#include "Gameplay/FPGItemRules.h"
#include "Gameplay/FPGBotPilotComponent.h"
#include "Gameplay/FPGFlightGuide.h"
#include "Combat/FPGHealthComponent.h"
#include "Core/FPGActorIterator.h"
#include "UI/FPGTeamScreens.h"
#include "Gameplay/FPGTeamMatchDirector.h"
#include "Gameplay/FPGScenarioDirector.h"
#include "UI/FPGScenarioScreens.h"
#include "UI/FPGChallengeScreens.h"
#include "Gameplay/FPGChallengeDirector.h"
#include "Core/Services/FPGProfileSubsystem.h"
#include "Modes/FPGFrontEndGameMode.h"
#include "Items/FPGItemPhotoBooth.h"
#include "Items/FPGItemVisuals.h"
#include "Gameplay/FPGMatchDirector.h"
#include "Gameplay/FPGMatchFlow.h"
#include "UI/FPGLoadingScreen.h"
#include "UI/FPGMatchScreens.h"
#include "UI/FPGTutorialWidget.h"

#include "Containers/Ticker.h"
#include "Engine/GameInstance.h"
#include "GameFramework/GameModeBase.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

#include "CanvasItem.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Texture.h"

AFPGHUD::AFPGHUD()
{
	// 실제 HUD 가 생겼으므로 계측 오버레이는 필요할 때만 켭니다.
	bVisible = false;
}

void AFPGHUD::BeginPlay()
{
	Super::BeginPlay();

	APlayerController* PC = GetOwningPlayerController();
	if (!PC || !PC->IsLocalController()) { return; }

	HudWidget = CreateWidget<UFPGHudWidget>(PC, UFPGHudWidget::StaticClass(), TEXT("FPGHud"));
	if (HudWidget)
	{
		// 입력을 가로채지 않도록 — 비행 조작은 전부 PlayerController 가 받습니다.
		HudWidget->SetVisibility(ESlateVisibility::HitTestInvisible);
		HudWidget->AddToViewport(0);

		// 조종석 틀 (D-57) — HUD 아래에 깔림. 조종석 시점일 때만 그립니다.
		CockpitFrame = CreateWidget<UFPGCockpitFrameWidget>(PC, UFPGCockpitFrameWidget::StaticClass(), TEXT("FPGCockpitFrame"));
		if (CockpitFrame)
		{
			CockpitFrame->SetHudWidget(HudWidget);
			CockpitFrame->SetVisibility(ESlateVisibility::HitTestInvisible);
			CockpitFrame->AddToViewport(-1);
		}

		// 전투 알림 (D-73) — 팀전 판 정보(5) 위, 카운트다운(20)·전체 지도(30) 아래
		CombatFeedWidget = CreateWidget<UFPGCombatFeedWidget>(PC, UFPGCombatFeedWidget::StaticClass(), TEXT("FPGCombatFeed"));
		if (CombatFeedWidget)
		{
			CombatFeedWidget->SetHudWidget(HudWidget);
			CombatFeedWidget->SetVisibility(ESlateVisibility::HitTestInvisible);
			CombatFeedWidget->AddToViewport(8);
		}

		// 홈 화면 환경 설정 → 조작 → 미니맵 방향 (docs/05 §5.3)
		if (const UFPGProfileSubsystem* Profiles = UFPGProfileSubsystem::Get(this))
		{
			HudWidget->SetMinimapNorthUp(Profiles->GetProfile()->Settings.bMinimapNorthUp);
		}
	}

	// 경기 흐름 화면 (docs/09 §9.1) — 카운트다운 · 튜토리얼 · 결과
	if (UFPGMatchFlowSubsystem* Flow = UFPGMatchFlowSubsystem::Get(this))
	{
		Flow->OnCountdownStarted.AddUObject(this, &AFPGHUD::ShowCountdown);
		Flow->OnPlaying.AddUObject(this, &AFPGHUD::ShowTutorialIfNeeded);
		Flow->OnFinished.AddUObject(this, &AFPGHUD::ShowResults);
	}

#if !UE_BUILD_SHIPPING
	if (FParse::Param(FCommandLine::Get(), TEXT("FPGFlowShot"))) { FPGFlowShot(); }
	if (FParse::Param(FCommandLine::Get(), TEXT("FPGMapShot"))) { StartMapShot(); }
	if (FParse::Param(FCommandLine::Get(), TEXT("FPGGuideShot"))) { StartGuideShot(); }
#endif
}

void AFPGHUD::SetUiFocus(UUserWidget* Focus)
{
	APlayerController* PC = GetOwningPlayerController();
	if (!PC) { return; }
	if (Focus)
	{
		FInputModeUIOnly Mode;
		Mode.SetWidgetToFocus(Focus->TakeWidget());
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

void AFPGHUD::ShowTeamHud()
{
	APlayerController* PC = GetOwningPlayerController();
	if (HudWidget) { HudWidget->SetDistancePanelVisible(false, 370.f); }   // 같은 자리에 팀 점수판 (팀 칸 266 ×2 + 가운데 190 ≈ 740px)
	if (TeamHudWidget || !PC) { return; }
	TeamHudWidget = CreateWidget<UFPGTeamHudWidget>(PC, UFPGTeamHudWidget::StaticClass(), TEXT("FPGTeamHud"));
	if (TeamHudWidget) { TeamHudWidget->AddToViewport(5); }
}

void AFPGHUD::ShowScenarioHud()
{
	APlayerController* PC = GetOwningPlayerController();
	if (ScenarioHudWidget || !PC) { return; }
	if (HudWidget) { HudWidget->SetDistancePanelVisible(false, 230.f); }   // 같은 자리에 미션 목표 판 (폭 약 456px)
	ScenarioHudWidget = CreateWidget<UFPGScenarioHudWidget>(PC, UFPGScenarioHudWidget::StaticClass(), TEXT("FPGScenarioHud"));
	if (ScenarioHudWidget) { ScenarioHudWidget->AddToViewport(5); }
}

void AFPGHUD::ShowChallengeHud()
{
	APlayerController* PC = GetOwningPlayerController();
	if (ChallengeHudWidget || !PC) { return; }
	if (HudWidget) { HudWidget->SetDistancePanelVisible(false, 250.f); }   // 같은 자리에 생존 시간 판 (폭 약 480px)
	ChallengeHudWidget = CreateWidget<UFPGChallengeHudWidget>(PC, UFPGChallengeHudWidget::StaticClass(), TEXT("FPGChallengeHud"));
	if (ChallengeHudWidget) { ChallengeHudWidget->AddToViewport(5); }
}

void AFPGHUD::ShowReplayHud()
{
	APlayerController* PC = GetOwningPlayerController();
	if (ReplayHudWidget || !PC) { return; }
	if (HudWidget) { HudWidget->SetVisibility(ESlateVisibility::Collapsed); }
	if (CombatFeedWidget) { CombatFeedWidget->SetVisibility(ESlateVisibility::Collapsed); }
	ReplayHudWidget = CreateWidget<UFPGReplayHudWidget>(PC, UFPGReplayHudWidget::StaticClass(), TEXT("FPGReplayHud"));
	if (ReplayHudWidget) { ReplayHudWidget->AddToViewport(5); }
}

void AFPGHUD::ShowCountdown()
{
	APlayerController* PC = GetOwningPlayerController();
	if (CountdownWidget || !PC) { return; }
	CountdownWidget = CreateWidget<UFPGCountdownWidget>(PC, UFPGCountdownWidget::StaticClass(), TEXT("FPGCountdown"));
	if (CountdownWidget) { CountdownWidget->AddToViewport(20); }
}

void AFPGHUD::ShowTutorialIfNeeded()
{
	APlayerController* PC = GetOwningPlayerController();
	const UFPGProfileSubsystem* Profiles = UFPGProfileSubsystem::Get(this);
	if (TutorialWidget || !PC || !Profiles) { return; }
	const bool bForce = FParse::Param(FCommandLine::Get(), TEXT("FPGFlowShot"));
	// 관전자는 조종하지 않으니 비행 튜토리얼이 필요 없습니다 (D-62)
	if (const AFPGTeamMatchDirector* TD = AFPGTeamMatchDirector::Get(GetWorld()); TD && TD->IsSpectator()) { return; }
	// 시나리오는 도입 컷신이 같은 키(Enter·Backspace)를 씁니다 — 조작 연습은 출격 메뉴 쪽에서 (D-42)
	const AGameModeBase* GM = GetWorld() ? GetWorld()->GetAuthGameMode() : nullptr;
	if (GM && UGameplayStatics::ParseOption(GM->OptionsString, TEXT("FPGPlayMode")) == FPGScenario::ModeId()) { return; }
	if (!bForce && (Profiles->GetProfile()->bTutorialDone || FParse::Param(FCommandLine::Get(), TEXT("FPGMatchTest")) || FParse::Param(FCommandLine::Get(), TEXT("FPGTeamTest")))) { return; }

	TutorialWidget = CreateWidget<UFPGTutorialWidget>(PC, UFPGTutorialWidget::StaticClass(), TEXT("FPGTutorial"));
	if (TutorialWidget)
	{
		TutorialWidget->bBattle = AFPGMatchDirector::Get(GetWorld()) != nullptr || AFPGTeamMatchDirector::Get(GetWorld()) != nullptr;
		TutorialWidget->AddToViewport(15);
	}
}

void AFPGHUD::ShowResults()
{
	APlayerController* PC = GetOwningPlayerController();
	if (ResultsWidget || !PC) { return; }
	CloseFullMap();
	if (PauseWidget) { PauseWidget->RemoveFromParent(); PauseWidget = nullptr; }
	if (TutorialWidget) { TutorialWidget->RemoveFromParent(); TutorialWidget = nullptr; }
	if (HudWidget) { HudWidget->SetVisibility(ESlateVisibility::Collapsed); }

	if (TeamHudWidget) { TeamHudWidget->RemoveFromParent(); TeamHudWidget = nullptr; }
	// 팀전은 요약 + 스탯보기 결과 화면 (D-37)
	if (ScenarioHudWidget) { ScenarioHudWidget->RemoveFromParent(); ScenarioHudWidget = nullptr; }
	if (ChallengeHudWidget) { ChallengeHudWidget->RemoveFromParent(); ChallengeHudWidget = nullptr; }
	if (AFPGChallengeDirector::Get(GetWorld()))
	{
		// 챌린지 — 생존 시간 · 주/월/년 순위 · 명예의 전당 (D-74)
		ResultsWidget = CreateWidget<UFPGChallengeResultsWidget>(PC, UFPGChallengeResultsWidget::StaticClass(), TEXT("FPGChallengeResults"));
	}
	else if (AFPGScenarioDirector::Get(GetWorld()))
	{
		// 시나리오 — 성공·실패 · 기록 · 첫 클리어 보상 · 다음 미션 (D-42)
		ResultsWidget = CreateWidget<UFPGScenarioResultsWidget>(PC, UFPGScenarioResultsWidget::StaticClass(), TEXT("FPGScenarioResults"));
	}
	else if (AFPGTeamMatchDirector::Get(GetWorld()))
	{
		ResultsWidget = CreateWidget<UFPGTeamResultsWidget>(PC, UFPGTeamResultsWidget::StaticClass(), TEXT("FPGTeamResults"));
	}
	else
	{
		ResultsWidget = CreateWidget<UFPGResultsWidget>(PC, UFPGResultsWidget::StaticClass(), TEXT("FPGResults"));
	}
	if (ResultsWidget)
	{
		ResultsWidget->AddToViewport(60);
		SetUiFocus(ResultsWidget);
	}
	// 끝난 판 뒤에서 봇이 계속 싸우지 않게 멈춥니다. 자동 테스트는 종료 타이머(월드 시간)가 돌아야 해서 예외.
	if (!FParse::Param(FCommandLine::Get(), TEXT("FPGMatchTest")) && !FParse::Param(FCommandLine::Get(), TEXT("FPGTeamTest"))
		&& !FParse::Param(FCommandLine::Get(), TEXT("FPGScenarioTest")) && !FParse::Param(FCommandLine::Get(), TEXT("FPGChallengeTest")))
	{
		UGameplayStatics::SetGamePaused(this, true);
	}
}

void AFPGHUD::TogglePauseMenu()
{
	APlayerController* PC = GetOwningPlayerController();
	if (!PC || ResultsWidget) { return; }
	const UGameInstance* GI = GetGameInstance();
	const UFPGLoadingScreenSubsystem* Loading = GI ? GI->GetSubsystem<UFPGLoadingScreenSubsystem>() : nullptr;
	if (Loading && Loading->IsActive()) { return; }
	CloseFullMap();

	if (PauseWidget)
	{
		PauseWidget->RemoveFromParent();
		PauseWidget = nullptr;
		if (HudWidget && !ReplayHudWidget) { HudWidget->SetVisibility(ESlateVisibility::HitTestInvisible); }   // 리플레이는 비행 HUD 없음
		if (TutorialWidget) { TutorialWidget->SetVisibility(ESlateVisibility::HitTestInvisible); }
		// M3: 멀티에서는 SetGamePaused 를 부르지 않습니다 (메뉴만 닫힘).
		UGameplayStatics::SetGamePaused(this, false);
		SetUiFocus(nullptr);
		return;
	}

	PauseWidget = CreateWidget<UFPGPauseWidget>(PC, UFPGPauseWidget::StaticClass(), TEXT("FPGPause"));
	if (!PauseWidget) { return; }
	TWeakObjectPtr<AFPGHUD> WeakThis(this);
	PauseWidget->OnResume = [WeakThis]() { if (WeakThis.IsValid()) { WeakThis->TogglePauseMenu(); } };
	PauseWidget->AddToViewport(50);
	// 메뉴 뒤를 깨끗하게 — HUD·튜토리얼은 잠시 숨깁니다.
	if (HudWidget) { HudWidget->SetVisibility(ESlateVisibility::Collapsed); }
	if (TutorialWidget) { TutorialWidget->SetVisibility(ESlateVisibility::Collapsed); }
	UGameplayStatics::SetGamePaused(this, true);
	SetUiFocus(PauseWidget);
}

// ── 개발용 촬영: 카운트다운 → 튜토리얼 → 일시정지 3쪽 → 결과 ─────────────
// 월드가 멈춘 동안에도 진행해야 하므로 코어 틱(FTSTicker)으로 돌립니다.

void AFPGHUD::FPGFlowShot()
{
	FlowShotStep = 0;
	TWeakObjectPtr<AFPGHUD> WeakThis(this);
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakThis](float)
	{
		if (!WeakThis.IsValid()) { return false; }
		WeakThis->TakeFlowShot();
		return WeakThis.IsValid() && WeakThis->FlowShotStep >= 0;
	}), 0.25f);
}

void AFPGHUD::TakeFlowShot()
{
	UWorld* World = GetWorld();
	UFPGMatchFlowSubsystem* Flow = UFPGMatchFlowSubsystem::Get(this);
	if (!World || !Flow) { return; }

	static double WaitUntil = 0.0;
	const double Now = FPlatformTime::Seconds();
	if (Now < WaitUntil) { return; }

	auto Shot = [](const TCHAR* Name)
	{
		const FString Path = FPaths::Combine(FPaths::ScreenShotDir(), FString::Printf(TEXT("FPG_Flow_%s.png"), Name));
		FScreenshotRequest::RequestScreenshot(Path, /*bShowUI=*/true, /*bAddFilenameSuffix=*/false);
		UE_LOG(LogTemp, Display, TEXT("FPGFlowShot: %s"), *Path);
	};
	auto Wait = [Now](double Sec) { WaitUntil = Now + Sec; };

	switch (FlowShotStep)
	{
	case 0: if (Flow->GetPhase() == EFPGMatchPhase::Countdown && Flow->GetCountdownRemaining() < 2.2f) { Shot(TEXT("1_countdown")); ++FlowShotStep; } break;
	case 1: if (Flow->GetPhase() == EFPGMatchPhase::Playing) { Wait(2.0); ++FlowShotStep; } break;
	case 2: if (TutorialWidget) { TutorialWidget->JumpToStep(2); } Wait(0.6); ++FlowShotStep; break;
	case 3: Shot(TEXT("2_tutorial")); Wait(0.5); ++FlowShotStep; break;
	case 4: TogglePauseMenu(); Wait(1.0); ++FlowShotStep; break;
	case 5: Shot(TEXT("3_pause")); Wait(0.5); ++FlowShotStep; break;
	case 6: if (PauseWidget) { PauseWidget->ShowPage(1); } Wait(0.6); ++FlowShotStep; break;
	case 7: Shot(TEXT("4_pause_settings")); Wait(0.5); ++FlowShotStep; break;
	case 8: if (PauseWidget) { PauseWidget->ShowPage(2); } Wait(0.6); ++FlowShotStep; break;
	case 9: Shot(TEXT("5_pause_controls")); Wait(0.5); ++FlowShotStep; break;
	case 10: TogglePauseMenu(); Wait(6.0); ++FlowShotStep; break;
	case 11:
		if (AFPGMatchDirector* D = AFPGMatchDirector::Get(World)) { D->DevEndMatch(); }
		Wait(1.5); ++FlowShotStep; break;
	case 12: Shot(TEXT("6_results")); Wait(1.5); ++FlowShotStep; break;
	default:
		FlowShotStep = -1;
		if (FParse::Param(FCommandLine::Get(), TEXT("FPGFlowShot"))) { FPlatformMisc::RequestExit(false, TEXT("FPGFlowShot")); }
		break;
	}
}

void AFPGHUD::FPGHome()
{
	AFPGFrontEndGameMode::OpenHome(this);
}

void AFPGHUD::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (FullMapWidget) { FullMapWidget->RemoveFromParent(); FullMapWidget = nullptr; }
	if (CombatFeedWidget) { CombatFeedWidget->RemoveFromParent(); CombatFeedWidget = nullptr; }
	if (CockpitFrame)
	{
		CockpitFrame->RemoveFromParent();
		CockpitFrame = nullptr;
	}
	if (HudWidget)
	{
		HudWidget->RemoveFromParent();
		HudWidget = nullptr;
	}
	Super::EndPlay(EndPlayReason);
}

void AFPGHUD::FPGToggleHud()
{
	if (!HudWidget) { return; }
	HudWidget->SetVisibility(HudWidget->IsVisible() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
}

void AFPGHUD::FPGToggleSafeZone()
{
	if (HudWidget) { HudWidget->SetShowSafeZone(!HudWidget->IsShowingSafeZone()); }
}

void AFPGHUD::FPGToggleNorthUp()
{
	if (HudWidget) { HudWidget->SetMinimapNorthUp(!HudWidget->IsMinimapNorthUp()); }
}

void AFPGHUD::FPGDemoItems()
{
	AFPGItemPhotoBooth* Booth = AFPGItemPhotoBooth::Get(GetWorld());
	if (!HudWidget || !Booth) { return; }

	auto Make = [Booth](FName Id, int32 Count, float CdRatio = 0.f, float CdSeconds = 0.f)
	{
		FFPGHudSlotView V;
		V.bEmpty = false;
		V.Name = FPGItemVisuals::GetDisplayName(Id);
		V.Count = Count;
		V.CooldownRatio = CdRatio;
		V.CooldownSeconds = CdSeconds;
		V.Icon = Booth->GetThumbnail(Id);
		V.GradeColor = Booth->GetGradeColor(Id);
		return V;
	};

	// 탄수는 DT_Item 의 Ammo 와 같은 값으로 둡니다 (표시 예시일 뿐 판정에 쓰이지 않음).
	TArray<FFPGHudSlotView> Demo;
	Demo.Add(Make(TEXT("ITEM_VULCAN"), -1));
	Demo.Add(Make(TEXT("ITEM_GUIDED_MISSILE"), 3));
	Demo.Add(Make(TEXT("ITEM_ROCKET_POD"), 2, 0.47f, 1.4f));
	Demo.Add(FFPGHudSlotView());
	HudWidget->SetDemoSlots(true);
	HudWidget->SetItemSlots(Demo, 1);
}

void AFPGHUD::FPGShowThumbs()
{
	bShowThumbs = !bShowThumbs;
	if (bShowThumbs)
	{
		if (AFPGItemPhotoBooth* Booth = AFPGItemPhotoBooth::Get(GetWorld()))
		{
			for (const FName Id : FPGItemVisuals::AllVisualIds()) { Booth->GetThumbnail(Id); }
		}
	}
}

void AFPGHUD::DrawHUD()
{
	Super::DrawHUD();
	if (!bShowThumbs || !Canvas) { return; }

	AFPGItemPhotoBooth* Booth = AFPGItemPhotoBooth::Get(GetWorld());
	if (!Booth) { return; }

	// 6열 격자 — 화면 중앙에 크게. 개발용이라 중앙 60% 규칙과 무관합니다.
	const TArray<FName>& Ids = FPGItemVisuals::AllVisualIds();
	constexpr int32 Cols = 6;
	const float Scale = Canvas->ClipY / 1080.f;
	const float W = 260.f * Scale, H = W * 0.7f, Gap = 14.f * Scale, Label = 30.f * Scale;
	const int32 Rows = (Ids.Num() + Cols - 1) / Cols;
	const float X0 = (Canvas->ClipX - (Cols * W + (Cols - 1) * Gap)) * 0.5f;
	const float Y0 = (Canvas->ClipY - (Rows * (H + Label) + (Rows - 1) * Gap)) * 0.5f;

	FCanvasTileItem Bg(FVector2D(X0 - 24 * Scale, Y0 - 24 * Scale),
		FVector2D(Cols * W + (Cols - 1) * Gap + 48 * Scale, Rows * (H + Label) + (Rows - 1) * Gap + 48 * Scale),
		FPGItemVisuals::Hex(TEXT("0B1A2C")));
	Bg.BlendMode = SE_BLEND_Translucent;
	Canvas->DrawItem(Bg);

	for (int32 i = 0; i < Ids.Num(); ++i)
	{
		const float X = X0 + (i % Cols) * (W + Gap);
		const float Y = Y0 + (i / Cols) * (H + Label + Gap);
		if (UTexture* Tex = Booth->GetThumbnail(Ids[i]))
		{
			FCanvasTileItem Tile(FVector2D(X, Y), Tex->GetResource(), FVector2D(W, H), FLinearColor::White);
			Tile.BlendMode = SE_BLEND_Opaque;
			Canvas->DrawItem(Tile);
		}
		FCanvasTileItem Bar(FVector2D(X, Y + H - 5 * Scale), FVector2D(W, 5 * Scale), Booth->GetGradeColor(Ids[i]));
		Canvas->DrawItem(Bar);

		// 캔버스 기본 폰트에 한글 글리프가 없어 ID 로 표시합니다.
		FCanvasTextItem Text(FVector2D(X + 4, Y + H + 4 * Scale),
			FText::FromString(Ids[i].ToString().Replace(TEXT("ITEM_"), TEXT(""))), GEngine->GetMediumFont(), FLinearColor::White);
		Text.Scale = FVector2D(Scale * 1.2f);
		Canvas->DrawItem(Text);
	}
}

// ─────────────────────────────────────────────────────────────
// 전체 지도 (M) · 팀 신호 (D-50)
// ─────────────────────────────────────────────────────────────

bool AFPGHUD::CanOpenOverlay() const
{
	const UGameInstance* GI = GetGameInstance();
	const UFPGLoadingScreenSubsystem* Loading = GI ? GI->GetSubsystem<UFPGLoadingScreenSubsystem>() : nullptr;
	return HudWidget && !ResultsWidget && !PauseWidget && !(Loading && Loading->IsActive());
}

void AFPGHUD::ToggleFullMap()
{
	if (FullMapWidget) { CloseFullMap(); return; }
	APlayerController* PC = GetOwningPlayerController();
	// 다른 화면이 커서를 쓰는 중(팀전 대기 중 아이템 고르기 등)이면 열지 않습니다 — 닫을 때 입력 모드를 빼앗지 않게.
	if (!PC || !CanOpenOverlay() || PC->ShouldShowMouseCursor()) { return; }

	FullMapWidget = CreateWidget<UFPGFullMapWidget>(PC, UFPGFullMapWidget::StaticClass(), TEXT("FPGFullMap"));
	if (!FullMapWidget) { return; }
	FullMapWidget->SetHud(HudWidget);
	TWeakObjectPtr<AFPGHUD> WeakThis(this);
	FullMapWidget->OnRequestSignal = [WeakThis](EFPGSignal Kind, const FVector& Loc, AActor* Target) { if (WeakThis.IsValid()) { WeakThis->SendSignal(Kind, Loc, Target); } };
	FullMapWidget->OnRequestClose = [WeakThis]() { if (WeakThis.IsValid()) { WeakThis->CloseFullMap(); } };
	FullMapWidget->SetVisibility(ESlateVisibility::Visible);
	// 팀 HUD(5) 위, 일시정지(50)·결과(60) 아래
	FullMapWidget->AddToViewport(30);
	if (HudWidget) { HudWidget->SetMapOpen(true); }   // 비행 HUD 와 겹치지 않게 (D-69)
	if (HudWidget && HudWidget->IsSignalWheelOpen()) { EFPGSignal Dummy; HudWidget->EndSignalWheel(Dummy); }

	// 게임은 계속 (docs/03 C-4) — 키보드 비행 조작은 그대로 받고, 마우스는 지도가 씁니다.
	// 포커스를 지도에 주지 않아야 W/S/A/D 가 PlayerInput 으로 갑니다.
	FInputModeGameAndUI Mode;
	Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	Mode.SetHideCursorDuringCapture(false);
	PC->SetInputMode(Mode);
	PC->SetShowMouseCursor(true);
	FPGSounds::Play2D(this, EFPGSfx::UI_Panel_Open_HUD, 0.7f);
}

void AFPGHUD::CloseFullMap()
{
	if (!FullMapWidget) { return; }
	FullMapWidget->RemoveFromParent();
	FullMapWidget = nullptr;
	if (HudWidget) { HudWidget->SetMapOpen(false); }
	if (APlayerController* PC = GetOwningPlayerController())
	{
		PC->SetInputMode(FInputModeGameOnly());
		PC->SetShowMouseCursor(false);
	}
}

void AFPGHUD::BeginSignal()
{
	if (FullMapWidget) { FullMapWidget->BeginKeyWheel(); return; }
	if (HudWidget && CanOpenOverlay()) { HudWidget->BeginSignalWheel(); }
}

void AFPGHUD::EndSignal()
{
	if (FullMapWidget) { FullMapWidget->EndKeyWheel(); return; }
	EFPGSignal Kind;
	if (HudWidget && HudWidget->EndSignalWheel(Kind)) { SignalAtAim(Kind); }
}

void AFPGHUD::QuickSignal(EFPGSignal Kind)
{
	if (FullMapWidget) { FullMapWidget->QuickSignal(Kind); return; }
	if (CanOpenOverlay()) { SignalAtAim(Kind); }
}

void AFPGHUD::SignalAtAim(EFPGSignal Kind)
{
	APlayerController* PC = GetOwningPlayerController();
	AFPGAircraftPawn* Me = PC ? Cast<AFPGAircraftPawn>(PC->GetPawn()) : nullptr;
	if (!PC || !Me) { return; }
	if (Kind == EFPGSignal::Assist) { SendSignal(Kind, Me->GetActorLocation(), Me); return; }

	FVector CamLoc; FRotator CamRot;
	PC->GetPlayerViewPoint(CamLoc, CamRot);
	const FVector Fwd = CamRot.Vector();

	// 조준선 근처(SIGNAL_AIM_CONE_DEG)의 적 — 우리 팀 레이더에 잡힌 적만 (D-40)
	AActor* Target = nullptr;
	if (const UFPGLoadoutComponent* L = Me->GetLoadout())
	{
		const float Cone = FMath::Cos(FMath::DegreesToRadians(FPGItems::Combat(this, TEXT("SIGNAL_AIM_CONE_DEG"), 8.f)));
		const float MaxDist = FPGItems::Combat(this, TEXT("SIGNAL_AIM_RANGE_M"), 8000.f) * 100.f;
		float BestDot = Cone;
		for (AFPGAircraftPawn* E : L->GetEnemies())
		{
			const FVector To = E->GetActorLocation() - CamLoc;
			const float Dist = To.Size();
			const float Dot = Dist > 1.f ? float(FVector::DotProduct(To / Dist, Fwd)) : -1.f;
			if (Dist > MaxDist || Dot < BestDot) { continue; }
			if (!AFPGTeamMatchDirector::IsVisibleToTeam(this, Me->GetTeam(), E)) { continue; }
			BestDot = Dot;
			Target = E;
		}
	}
	const FVector Loc = Target ? Target->GetActorLocation()
		: CamLoc + Fwd * FPGItems::Combat(this, TEXT("SIGNAL_AIM_DIST_M"), 1500.f) * 100.f;
	SendSignal(Kind, Loc, Target);
}

void AFPGHUD::SendSignal(EFPGSignal Kind, const FVector& Location, AActor* Target)
{
	APlayerController* PC = GetOwningPlayerController();
	AFPGAircraftPawn* Me = PC ? Cast<AFPGAircraftPawn>(PC->GetPawn()) : nullptr;
	UFPGSignalSubsystem* Sig = UFPGSignalSubsystem::Get(this);
	if (!Me || !Sig) { return; }
	const EFPGSignalReject R = Sig->RequestSignal(Me, Kind, Location, Target);
	if (R == EFPGSignalReject::Muted && HudWidget)
	{
		HudWidget->PushSignalFeed(FString::Printf(TEXT("신호를 너무 자주 보냈습니다 (%d초)"), FMath::CeilToInt(Sig->GetMutedRemaining(Me))),
			FLinearColor(FColor::FromHex(TEXT("8A96A8"))), Kind);
		FPGSounds::Play2D(this, EFPGSfx::UI_Error, 0.6f);
	}
}

// ── 개발용 촬영: 지도 추적 비행 (`-FPGGuideShot`, D-72) ─────────────
// 팀전 자동 테스트(-FPGTeamTest)에서 내 기체 자동 조종을 끄고, 추적 비행으로만 날게 합니다.
// 로그 "FPGGuideShot[...]" 의 거리로 도착·따라붙기를 확인하고, FPG_GUIDE_*.png 를 남깁니다.

void AFPGHUD::StartGuideShot()
{
	GuideShotStep = 0;
	TWeakObjectPtr<AFPGHUD> WeakThis(this);
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakThis](float)
	{
		return WeakThis.IsValid() && WeakThis->TickGuideShot();
	}), 0.25f);
}

bool AFPGHUD::TickGuideShot()
{
	UWorld* World = GetWorld();
	APlayerController* PC = GetOwningPlayerController();
	if (!World || !PC || GuideShotStep < 0) { return false; }
	const double Now = FPlatformTime::Seconds();
	if (Now < GuideShotWait) { return true; }
	auto Wait = [this, Now](double Sec) { GuideShotWait = Now + Sec; };
	auto Shot = [](const TCHAR* Name)
	{
		const FString Path = FPaths::Combine(FPaths::ScreenShotDir(), FString::Printf(TEXT("FPG_GUIDE_%s.png"), Name));
		FScreenshotRequest::RequestScreenshot(Path, /*bShowUI=*/true, /*bAddFilenameSuffix=*/false);
		UE_LOG(LogTemp, Display, TEXT("FPGGuideShot: %s"), *Path);
	};

	AFPGAircraftPawn* Me = Cast<AFPGAircraftPawn>(PC->GetPawn());
	UFPGFlightGuideComponent* G = Me ? Me->GetFlightGuide() : nullptr;
	const AFPGTeamMatchDirector* T = AFPGTeamMatchDirector::Get(World);
	const bool bLive = T && T->GetPhase() == AFPGTeamMatchDirector::EPhase::Round;
	const bool bAlive = Me && Me->GetHealth() && !Me->GetHealth()->IsDead();
	if (Me && Me->GetBotPilot() && Me->GetBotPilot()->IsEnabled()) { Me->SetAutopilot(false); }   // 자동 테스트의 자동 조종은 끔 — 추적 비행으로만

	auto Log = [&](const TCHAR* When)
	{
		const float Dist = (Me && G && G->IsActive()) ? FVector::Dist(Me->GetActorLocation(), G->GetGoalLocation()) / 100.f : -1.f;
		UE_LOG(LogTemp, Display, TEXT("FPGGuideShot[%s]: 모드 %d · 목표 %s · 거리 %.0f m · 도착 %d · 고도 %.0f m · 알림 \"%s\""),
			When, G ? int32(G->GetMode()) : -1, G ? *G->GetLabel() : TEXT("-"), Dist, (G && G->HasArrived()) ? 1 : 0,
			Me ? Me->GetActorLocation().Z / 100.f : 0.f, G ? *G->GetNotice() : TEXT(""));
	};
	auto Nearest = [&](bool bEnemy, FString& OutName) -> AFPGAircraftPawn*
	{
		AFPGAircraftPawn* Best = nullptr;
		double BestD = TNumericLimits<double>::Max();
		if (!T || !Me) { return nullptr; }
		for (const AFPGTeamMatchDirector::FMember& Mb : T->GetMembers())
		{
			AFPGAircraftPawn* P = Mb.Pawn.Get();
			if (!P || P == Me || !Mb.bAlive || (Mb.Team != Me->GetTeam()) != bEnemy) { continue; }
			const double D = FVector::Dist(P->GetActorLocation(), Me->GetActorLocation());
			if (D < BestD) { BestD = D; Best = P; OutName = Mb.Name; }
		}
		return Best;
	};

	switch (GuideShotStep)
	{
	case 0: if (bLive && bAlive && G) { Wait(3.0); ++GuideShotStep; } break;
	case 1:   // 지점 — 지금 기수 방향 왼쪽 앞 3 km
	{
		if (!bAlive || !G) { break; }
		const FVector Fwd = Me->GetActorForwardVector().GetSafeNormal2D();
		const FVector Goal = Me->GetActorLocation() + (Fwd * 2600.0 + FVector(-Fwd.Y, Fwd.X, 0.0) * -1500.0) * 100.0;
		G->GuideToPoint(Goal, TEXT("테스트 지점"));
		GuideShotStarted = Now;
		Log(TEXT("지점 시작"));
		if (!IsFullMapOpen()) { ToggleFullMap(); }
		Wait(1.5); ++GuideShotStep; break;
	}
	case 2: Shot(TEXT("1_point_map")); Wait(0.5); ++GuideShotStep; break;
	case 3: CloseFullMap(); Wait(1.0); ++GuideShotStep; break;
	case 4: Shot(TEXT("2_point_hud")); Wait(0.5); ++GuideShotStep; break;
	case 5:   // 도착까지 (최대 40초)
		if (G && G->HasArrived()) { UE_LOG(LogTemp, Display, TEXT("FPGGuideShot: 도착 %.1f초"), Now - GuideShotStarted); Log(TEXT("도착")); Wait(6.0); ++GuideShotStep; }
		else if (Now - GuideShotStarted > 40.0 || !G || !G->IsActive()) { Log(TEXT("도착 못 함")); ++GuideShotStep; }
		else { Log(TEXT("이동 중")); Wait(2.0); }
		break;
	case 6: Log(TEXT("선회 6초 뒤")); Shot(TEXT("3_orbit_hud")); Wait(0.5); ++GuideShotStep; break;
	case 7:   // 아군 따라가기
	{
		FString Name;
		if (AFPGAircraftPawn* Ally = (G && bAlive) ? Nearest(false, Name) : nullptr) { G->GuideFollow(Ally, Name, false); Log(TEXT("아군 시작")); }
		else { UE_LOG(LogTemp, Display, TEXT("FPGGuideShot: 따라갈 아군 없음")); }
		Wait(15.0); ++GuideShotStep; break;
	}
	case 8: Log(TEXT("아군 15초 뒤")); if (!IsFullMapOpen()) { ToggleFullMap(); } Wait(1.2); ++GuideShotStep; break;
	case 9: Shot(TEXT("4_follow_ally_map")); Wait(0.5); ++GuideShotStep; break;
	case 10: CloseFullMap(); Wait(1.0); ++GuideShotStep; break;
	case 11: Shot(TEXT("5_follow_ally_hud")); Wait(0.5); ++GuideShotStep; break;
	case 12:   // 적 따라가기 — 레이더에 없으면 3초 뒤 "놓침 → 마지막 위치" 로 바뀌는 것도 확인
	{
		FString Name;
		if (AFPGAircraftPawn* Enemy = (G && bAlive) ? Nearest(true, Name) : nullptr) { G->GuideFollow(Enemy, Name, true); Log(TEXT("적 시작")); }
		else { UE_LOG(LogTemp, Display, TEXT("FPGGuideShot: 따라갈 적 없음")); }
		Wait(5.0); ++GuideShotStep; break;
	}
	case 13: Log(TEXT("적 5초 뒤")); Shot(TEXT("6_follow_enemy_hud")); Wait(5.0); ++GuideShotStep; break;
	case 14: Log(TEXT("적 10초 뒤")); if (!IsFullMapOpen()) { ToggleFullMap(); } Wait(1.2); ++GuideShotStep; break;
	case 15: Shot(TEXT("7_follow_enemy_map")); Wait(0.5); ++GuideShotStep; break;
	case 16: CloseFullMap(); if (G) { G->Cancel(TEXT("추적 비행 해제")); } Log(TEXT("해제")); Wait(0.6); ++GuideShotStep; break;
	case 17: Shot(TEXT("8_cancel_hud")); Wait(0.5); ++GuideShotStep; break;
	default:
		GuideShotStep = -1;
		UE_LOG(LogTemp, Display, TEXT("FPGGuideShot: 끝"));
		return false;
	}
	return true;
}

// ── 개발용 촬영: 팀 신호 · 전체 지도 (`-FPGMapShot`, D-50) ─────────────

void AFPGHUD::StartMapShot()
{
	MapShotStep = 0;
	TWeakObjectPtr<AFPGHUD> WeakThis(this);
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakThis](float)
	{
		return WeakThis.IsValid() && WeakThis->TickMapShot();
	}), 0.25f);
}

bool AFPGHUD::TickMapShot()
{
	UWorld* World = GetWorld();
	APlayerController* PC = GetOwningPlayerController();
	if (!World || !PC || MapShotStep < 0) { return false; }
	const double Now = FPlatformTime::Seconds();
	if (Now < MapShotWait) { return true; }
	auto Wait = [this, Now](double Sec) { MapShotWait = Now + Sec; };
	auto Shot = [](const TCHAR* Name)
	{
		const FString Path = FPaths::Combine(FPaths::ScreenShotDir(), FString::Printf(TEXT("FPG_MAP_%s.png"), Name));
		FScreenshotRequest::RequestScreenshot(Path, /*bShowUI=*/true, /*bAddFilenameSuffix=*/false);
		UE_LOG(LogTemp, Display, TEXT("FPGMapShot: %s"), *Path);
	};
	auto Report = [this, World](const TCHAR* When)
	{
		// 봇 반응 — 지금 "신호 대응" 목표를 따르는 자동 조종 기체 수
		int32 Responding = 0, Bots = 0;
		for (TFPGActorIterator<AFPGAircraftPawn> It(World); It; ++It)
		{
			const UFPGBotPilotComponent* Bot = It->GetBotPilot();
			if (!Bot || !Bot->IsEnabled() || It->IsPlayerControlled()) { continue; }
			++Bots;
			if (FCString::Strcmp(Bot->GetGoalName(), TEXT("신호 대응")) == 0) { ++Responding; }
		}
		TArray<FFPGSignal> Visible;
		const AFPGAircraftPawn* Me = Cast<AFPGAircraftPawn>(GetOwningPawn());
		if (const UFPGSignalSubsystem* Sig = UFPGSignalSubsystem::Get(this)) { Sig->GetVisibleSignals(Me, Visible); }
		int32 Marks = HudWidget ? HudWidget->GetMinimapMarks().Num() : 0;
		UE_LOG(LogTemp, Display, TEXT("FPGMapShot[%s]: 보이는 신호 %d · 레이더 표식 %d · 봇 %d 중 신호 대응 %d · 내 팀 %d"),
			When, Visible.Num(), Marks, Bots, Responding, Me ? Me->GetTeam() : -2);
	};

	// 경기가 실제로 진행 중일 때까지 기다림 (팀전 판 · 시나리오 미션 · 개인전 Playing)
	bool bLive = false;
	if (const AFPGTeamMatchDirector* T = AFPGTeamMatchDirector::Get(World)) { bLive = T->GetPhase() == AFPGTeamMatchDirector::EPhase::Round; }
	else if (const AFPGScenarioDirector* S = AFPGScenarioDirector::Get(World)) { bLive = S->GetStage() == AFPGScenarioDirector::EStage::Playing; }
	else if (const UFPGMatchFlowSubsystem* Flow = UFPGMatchFlowSubsystem::Get(this)) { bLive = Flow->GetPhase() == EFPGMatchPhase::Playing; }

	switch (MapShotStep)
	{
	case 0: if (bLive && PC->GetPawn()) { Wait(6.0); ++MapShotStep; } break;
	case 1: if (!FParse::Param(FCommandLine::Get(), TEXT("FPGMapClean"))) { QuickSignal(EFPGSignal::Attack); } Wait(0.7); ++MapShotStep; break;
	case 2: if (!FParse::Param(FCommandLine::Get(), TEXT("FPGMapClean"))) { QuickSignal(EFPGSignal::Ping); } Wait(0.7); ++MapShotStep; break;
	case 3: if (!FParse::Param(FCommandLine::Get(), TEXT("FPGMapClean"))) { QuickSignal(EFPGSignal::Assist); } Wait(1.2); ++MapShotStep; break;
	case 4: Report(TEXT("비행")); Shot(TEXT("1_flight_signals")); Wait(0.8); ++MapShotStep; break;
	case 5: if (HudWidget) { HudWidget->BeginSignalWheel(); } Wait(0.8); ++MapShotStep; break;
	case 6: Shot(TEXT("2_flight_wheel")); Wait(0.5); ++MapShotStep; break;
	case 7: { EFPGSignal K; if (HudWidget) { HudWidget->EndSignalWheel(K); } ToggleFullMap(); Wait(1.2); ++MapShotStep; break; }
	case 8: if (FullMapWidget && !FParse::Param(FCommandLine::Get(), TEXT("FPGMapClean"))) { FullMapWidget->QuickSignal(EFPGSignal::Danger); } Wait(0.7); ++MapShotStep; break;
	case 9: if (FullMapWidget && !FParse::Param(FCommandLine::Get(), TEXT("FPGMapClean"))) { FullMapWidget->QuickSignal(EFPGSignal::OnMyWay); } Wait(1.0); ++MapShotStep; break;
	case 10: Report(TEXT("지도")); Shot(TEXT("3_fullmap")); Wait(0.8); ++MapShotStep; break;
	case 11: if (FullMapWidget && !FParse::Param(FCommandLine::Get(), TEXT("FPGMapClean"))) { FullMapWidget->BeginKeyWheel(); } Wait(0.6); ++MapShotStep; break;
	case 12: Shot(TEXT("4_fullmap_wheel")); Wait(0.5); ++MapShotStep; break;
	case 13:   // 확대 장면 (D-69) — 시내 ×3, 한강·강남 ×7
		if (FullMapWidget) { FullMapWidget->EndKeyWheel(); FullMapWidget->DebugSetView(3.0, FVector2D(60000.0, 60000.0)); }
		Wait(2.0); ++MapShotStep; break;
	case 14: Shot(TEXT("6_zoom3")); Wait(0.5); ++MapShotStep; break;
	case 15: if (FullMapWidget) { FullMapWidget->DebugSetView(7.0, FVector2D(-80000.0, 330000.0)); } Wait(2.0); ++MapShotStep; break;
	case 16: Shot(TEXT("7_zoom7")); Wait(0.5); ++MapShotStep; break;
	case 17: CloseFullMap(); Wait(4.0); ++MapShotStep; break;
	case 18: Report(TEXT("4초 뒤")); Shot(TEXT("5_after")); Wait(0.5); ++MapShotStep; break;
	case 19:   // 역할 마크 장면 (D-70, `-FPGMapContact`) — 역할을 알아낸 적이 지도에 뜰 때까지 기다림
	{
		if (!FParse::Param(FCommandLine::Get(), TEXT("FPGMapContact"))) { MapShotStep = 99; break; }
		if (!bLive) { MapShotStep = 99; break; }
		bool bKnown = false;
		if (HudWidget)
		{
			for (const FFPGMinimapMark& Mk : HudWidget->GetMinimapMarks()) { bKnown |= Mk.Kind == FFPGMinimapMark::EKind::Enemy && Mk.Role.Role != EFPGMarkRole::Unknown && !Mk.Role.bDead; }
		}
		if (bKnown) { Wait(1.0); ++MapShotStep; }
		break;
	}
	case 20: Shot(TEXT("8_contact_hud")); Wait(0.4); ++MapShotStep; break;
	case 21: case 24:
		if (!IsFullMapOpen()) { ToggleFullMap(); }
		Wait(0.5); ++MapShotStep; break;
	case 22: case 25:
		if (!IsFullMapOpen()) { --MapShotStep; break; }   // 피격으로 닫혔으면 다시
		if (FullMapWidget && HudWidget) { FullMapWidget->DebugSetView(5.0, FVector2D(HudWidget->GetMinimapSelf())); }
		Wait(1.2); ++MapShotStep; break;
	case 23: Shot(TEXT("9_contact_map")); Wait(18.0); ++MapShotStep; break;
	case 26: Shot(TEXT("10_later_map")); Wait(0.5); ++MapShotStep; break;
	default:
		MapShotStep = -1;
		UE_LOG(LogTemp, Display, TEXT("FPGMapShot: 끝 (지도 열림=%d)"), IsFullMapOpen() ? 1 : 0);
		return false;
	}
	return true;
}
