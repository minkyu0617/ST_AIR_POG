#include "Modes/FPGFrontEndGameMode.h"

#include "Core/Services/FPGProfileSubsystem.h"
#include "UI/FPGMenuWidget.h"
#include "UI/FPGTitleWidget.h"

#include "Blueprint/UserWidget.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/HUD.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "TimerManager.h"
#include "UnrealClient.h"

namespace
{
	const TCHAR* const PlayGameModePath = TEXT("/Script/FPG.FPGGameModeBase");
	const TCHAR* const HomeGameModePath = TEXT("/Script/FPG.FPGFrontEndGameMode");
}

UFPGGameFlowSubsystem* UFPGGameFlowSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	const UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
	return GI ? GI->GetSubsystem<UFPGGameFlowSubsystem>() : nullptr;
}

AFPGFrontEndGameMode::AFPGFrontEndGameMode()
{
	DefaultPawnClass = nullptr;
	PlayerControllerClass = AFPGFrontEndPlayerController::StaticClass();
	HUDClass = AHUD::StaticClass();
}

void AFPGFrontEndGameMode::OpenHome(const UObject* WorldContext, bool bToLobby)
{
	// 일시정지 메뉴·결과 화면에서 오면 게임이 멈춰 있습니다. 레벨이 바뀌면 풀리지만 먼저 풀어 둡니다.
	UGameplayStatics::SetGamePaused(WorldContext, false);
	UGameplayStatics::OpenLevel(WorldContext, FName(PlayLevel), /*bAbsolute=*/true,
		FString::Printf(TEXT("game=%s%s"), HomeGameModePath, bToLobby ? TEXT("?FPGHomePage=Lobby") : TEXT("")));
}

void AFPGFrontEndGameMode::LaunchMatch(const UObject* WorldContext)
{
	FString Options = FString::Printf(TEXT("game=%s"), PlayGameModePath);
	if (const UFPGProfileSubsystem* Profiles = UFPGProfileSubsystem::Get(WorldContext))
	{
		Options += Profiles->BuildPlayUrlOptions();
	}
	OpenMatch(WorldContext, Options);
}

void AFPGFrontEndGameMode::LaunchMatchWith(const UObject* WorldContext, FName ModeId, FName MapId, int32 Bots)
{
	FName Aircraft = TEXT("AIRCRAFT_FALCON");
	if (const UFPGProfileSubsystem* Profiles = UFPGProfileSubsystem::Get(WorldContext))
	{
		if (Profiles->IsAircraftUnlocked(Profiles->GetProfile()->AircraftId)) { Aircraft = Profiles->GetProfile()->AircraftId; }
	}
	OpenMatch(WorldContext, FString::Printf(TEXT("game=%s?FPGPlayMode=%s?FPGPlayMap=%s?FPGPlayAircraft=%s?FPGPlayBots=%d"),
		PlayGameModePath, *ModeId.ToString(), *MapId.ToString(), *Aircraft.ToString(), FMath::Max(1, Bots)));
}

void AFPGFrontEndGameMode::Relaunch(const UObject* WorldContext)
{
	const UFPGGameFlowSubsystem* Flow = UFPGGameFlowSubsystem::Get(WorldContext);
	if (Flow && !Flow->LastLaunchOptions.IsEmpty()) { OpenMatch(WorldContext, Flow->LastLaunchOptions); }
	else { LaunchMatch(WorldContext); }
}

void AFPGFrontEndGameMode::OpenMatch(const UObject* WorldContext, const FString& Options)
{
	if (UFPGGameFlowSubsystem* Flow = UFPGGameFlowSubsystem::Get(WorldContext)) { Flow->LastLaunchOptions = Options; }
	UGameplayStatics::SetGamePaused(WorldContext, false);
	// 입력 모드는 뷰포트에 남아 레벨 이동 뒤에도 유지됩니다. UI 전용 그대로 넘어가면 비행 키가 먹지 않습니다.
	if (APlayerController* PC = UGameplayStatics::GetPlayerController(WorldContext, 0))
	{
		PC->SetInputMode(FInputModeGameOnly());
		PC->SetShowMouseCursor(false);
	}
	UGameplayStatics::OpenLevel(WorldContext, FName(PlayLevel), /*bAbsolute=*/true, Options);
}

// ─────────────────────────────────────────────────────────────

AFPGFrontEndPlayerController::AFPGFrontEndPlayerController()
{
	bShowMouseCursor = true;
	bEnableClickEvents = true;
	bEnableMouseOverEvents = true;
}

void AFPGFrontEndPlayerController::BeginPlay()
{
	Super::BeginPlay();
	if (!IsLocalController()) { return; }

	const AGameModeBase* GM = GetWorld()->GetAuthGameMode();
	const FString Options = GM ? GM->OptionsString : FString();
	const bool bToLobby = UGameplayStatics::ParseOption(Options, TEXT("FPGHomePage")) == TEXT("Lobby");

	Menu = CreateWidget<UFPGMenuWidget>(this, UFPGMenuWidget::StaticClass(), TEXT("FPGHome"));
	if (Menu)
	{
		Menu->AddToViewport(10);
		if (bToLobby) { Menu->OpenLobby(); }
	}

	// 타이틀은 부팅 후 첫 홈에서만 (경기·로비에서 돌아올 때는 바로 홈)
	UFPGGameFlowSubsystem* Flow = UFPGGameFlowSubsystem::Get(this);
	if (Flow && !Flow->bTitleSeen && !bToLobby)
	{
		Flow->bTitleSeen = true;
		Title = CreateWidget<UFPGTitleWidget>(this, UFPGTitleWidget::StaticClass(), TEXT("FPGTitle"));
		if (Title)
		{
			Title->OnContinue = [this]() { DismissTitle(); };
			Title->AddToViewport(20);
			FInputModeUIOnly Mode;
			Mode.SetWidgetToFocus(Title->TakeWidget());
			Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
			SetInputMode(Mode);
		}
	}
	if (!Title) { FocusMenu(); }

#if !UE_BUILD_SHIPPING
	if (FParse::Param(FCommandLine::Get(), TEXT("FPGMenuShot")))
	{
		FPGMenuShot();
	}
#endif
}

void AFPGFrontEndPlayerController::FocusMenu()
{
	if (!Menu) { return; }
	FInputModeUIOnly Mode;
	Mode.SetWidgetToFocus(Menu->TakeWidget());
	Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	SetInputMode(Mode);
}

void AFPGFrontEndPlayerController::DismissTitle()
{
	if (Title)
	{
		Title->OnContinue = nullptr;
		Title->RemoveFromParent();
		Title = nullptr;
	}
	FocusMenu();
}

void AFPGFrontEndPlayerController::FPGMenuShot()
{
	ShotStep = 0;
	// 첫 프레임은 폰트 캐시·레이아웃이 덜 잡혀 있습니다. 잠시 기다립니다.
	GetWorldTimerManager().SetTimer(ShotTimer, this, &AFPGFrontEndPlayerController::TakeNextShot, 1.5f, true, 2.0f);
}

void AFPGFrontEndPlayerController::TakeNextShot()
{
	if (!Menu) { return; }

	// 페이지를 바꾼 다음 틱에 찍히도록 "바꾸기 → 다음 호출에서 찍기"를 번갈아 합니다.
	// 0 = 타이틀(떠 있으면). 1~ = 메뉴 페이지 (UFPGMenuWidget::ShowPageForCapture 의 Index + 1).
	static const TCHAR* const Names[] = {
		TEXT("0_title"),
		TEXT("1_play"), TEXT("2_pilot_profile"), TEXT("3_pilot_aircraft"), TEXT("4_pilot_loadout"),
		TEXT("5_env_graphics"), TEXT("6_env_sound"), TEXT("7_env_controls"),
		TEXT("8_lobby"), TEXT("9_lobby_ready"), TEXT("10_practice"), TEXT("11_pilot_select") };
	constexpr int32 NumShots = static_cast<int32>(UE_ARRAY_COUNT(Names));

	const int32 Index = ShotStep / 2;
	if (Index >= NumShots)
	{
		GetWorldTimerManager().ClearTimer(ShotTimer);
		if (FParse::Param(FCommandLine::Get(), TEXT("FPGMenuShot")))
		{
			FPlatformMisc::RequestExit(false, TEXT("FPGMenuShot"));
		}
		return;
	}

	if (Index == 0 && !Title)
	{
		ShotStep += 2;   // 타이틀이 없으면(경기에서 돌아옴) 건너뜀
		return;
	}
	if (ShotStep % 2 == 0)
	{
		if (Index > 0)
		{
			if (Title) { DismissTitle(); }
			Menu->ShowPageForCapture(Index - 1);
		}
	}
	else
	{
		const FString Path = FPaths::Combine(FPaths::ScreenShotDir(), FString::Printf(TEXT("FPG_Home_%s.png"), Names[Index]));
		FScreenshotRequest::RequestScreenshot(Path, /*bShowUI=*/true, /*bAddFilenameSuffix=*/false);
		UE_LOG(LogTemp, Display, TEXT("FPGMenuShot: %s"), *Path);
	}
	++ShotStep;
}
