#include "Modes/FPGFrontEndGameMode.h"

#include "Core/Services/FPGProfileSubsystem.h"
#include "UI/FPGMenuWidget.h"

#include "Blueprint/UserWidget.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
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

	Menu = CreateWidget<UFPGMenuWidget>(this, UFPGMenuWidget::StaticClass(), TEXT("FPGHome"));
	if (Menu)
	{
		Menu->AddToViewport(10);
		FInputModeUIOnly Mode;
		Mode.SetWidgetToFocus(Menu->TakeWidget());
		Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		SetInputMode(Mode);
	}

#if !UE_BUILD_SHIPPING
	if (FParse::Param(FCommandLine::Get(), TEXT("FPGMenuShot")))
	{
		FPGMenuShot();
	}
#endif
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
	static const TCHAR* const Names[] = {
		TEXT("1_play"), TEXT("2_pilot_profile"), TEXT("3_pilot_aircraft"), TEXT("4_pilot_loadout"),
		TEXT("5_env_graphics"), TEXT("6_env_sound"), TEXT("7_env_controls") };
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

	if (ShotStep % 2 == 0)
	{
		Menu->ShowPageForCapture(Index);
	}
	else
	{
		const FString Path = FPaths::Combine(FPaths::ScreenShotDir(), FString::Printf(TEXT("FPG_Home_%s.png"), Names[Index]));
		FScreenshotRequest::RequestScreenshot(Path, /*bShowUI=*/true, /*bAddFilenameSuffix=*/false);
		UE_LOG(LogTemp, Display, TEXT("FPGMenuShot: %s"), *Path);
	}
	++ShotStep;
}
