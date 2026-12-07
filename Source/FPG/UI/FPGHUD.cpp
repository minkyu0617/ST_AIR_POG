#include "UI/FPGHUD.h"

#include "Blueprint/UserWidget.h"
#include "GameFramework/PlayerController.h"
#include "UI/FPGHudWidget.h"
#include "UI/FPGTeamScreens.h"
#include "Gameplay/FPGTeamMatchDirector.h"
#include "Gameplay/FPGScenarioDirector.h"
#include "UI/FPGScenarioScreens.h"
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
	if (HudWidget) { HudWidget->SetDistancePanelVisible(false); }   // 같은 자리에 팀 점수판
	if (TeamHudWidget || !PC) { return; }
	TeamHudWidget = CreateWidget<UFPGTeamHudWidget>(PC, UFPGTeamHudWidget::StaticClass(), TEXT("FPGTeamHud"));
	if (TeamHudWidget) { TeamHudWidget->AddToViewport(5); }
}

void AFPGHUD::ShowScenarioHud()
{
	APlayerController* PC = GetOwningPlayerController();
	if (ScenarioHudWidget || !PC) { return; }
	if (HudWidget) { HudWidget->SetDistancePanelVisible(false); }   // 같은 자리에 미션 목표 판
	ScenarioHudWidget = CreateWidget<UFPGScenarioHudWidget>(PC, UFPGScenarioHudWidget::StaticClass(), TEXT("FPGScenarioHud"));
	if (ScenarioHudWidget) { ScenarioHudWidget->AddToViewport(5); }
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
	if (PauseWidget) { PauseWidget->RemoveFromParent(); PauseWidget = nullptr; }
	if (TutorialWidget) { TutorialWidget->RemoveFromParent(); TutorialWidget = nullptr; }
	if (HudWidget) { HudWidget->SetVisibility(ESlateVisibility::Collapsed); }

	if (TeamHudWidget) { TeamHudWidget->RemoveFromParent(); TeamHudWidget = nullptr; }
	// 팀전은 요약 + 스탯보기 결과 화면 (D-37)
	if (ScenarioHudWidget) { ScenarioHudWidget->RemoveFromParent(); ScenarioHudWidget = nullptr; }
	if (AFPGScenarioDirector::Get(GetWorld()))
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
		&& !FParse::Param(FCommandLine::Get(), TEXT("FPGScenarioTest")))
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

	if (PauseWidget)
	{
		PauseWidget->RemoveFromParent();
		PauseWidget = nullptr;
		if (HudWidget) { HudWidget->SetVisibility(ESlateVisibility::HitTestInvisible); }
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
