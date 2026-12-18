#include "Modes/FPGFrontEndGameMode.h"
#include "Squadron/FPGSquadronSubsystem.h"

#include "Core/Services/FPGProfileSubsystem.h"
#include "Core/Services/FPGDataRegistry.h"
#include "Core/Types/FPGDataRowTypes.h"
#include "Gameplay/FPGScenario.h"
#include "Gameplay/FPGChallenge.h"
#include "Core/Services/FPGChallengeRecords.h"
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

void AFPGFrontEndGameMode::OpenScenarioHome(const UObject* WorldContext)
{
	UGameplayStatics::SetGamePaused(WorldContext, false);
	UGameplayStatics::OpenLevel(WorldContext, FName(PlayLevel), /*bAbsolute=*/true,
		FString::Printf(TEXT("game=%s?FPGHomePage=Scenario"), HomeGameModePath));
}

void AFPGFrontEndGameMode::LaunchScenario(const UObject* WorldContext, FName MissionId)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	const UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
	const UFPGDataRegistry* Reg = GI ? GI->GetSubsystem<UFPGDataRegistry>() : nullptr;
	const FFPGScenarioRow* Row = Reg ? Reg->FindScenario(MissionId) : nullptr;
	if (!Row) { UE_LOG(LogTemp, Warning, TEXT("FPG: 시나리오 미션 %s 없음"), *MissionId.ToString()); return; }
	FName Aircraft = TEXT("AIRCRAFT_FALCON");
	FName Paint = TEXT("PAINT_DEFAULT");
	if (const UFPGProfileSubsystem* Profiles = UFPGProfileSubsystem::Get(WorldContext))
	{
		if (Profiles->IsAircraftUnlocked(Profiles->GetProfile()->AircraftId)) { Aircraft = Profiles->GetProfile()->AircraftId; }
		Paint = Profiles->GetPaint();
	}
	if (UFPGGameFlowSubsystem* Flow = UFPGGameFlowSubsystem::Get(WorldContext)) { Flow->bLaunchedFromLobby = false; }
	const UFPGSquadronSubsystem* Squadrons = UFPGSquadronSubsystem::Get(WorldContext);
	OpenMatch(WorldContext, FString::Printf(TEXT("game=%s?FPGPlayMode=%s?FPGPlayMap=%s?FPGPlayAircraft=%s?FPGPlayPaint=%s?FPGMission=%s%s"),
		PlayGameModePath, FPGScenario::ModeId(), *Row->MapId.ToString(), *Aircraft.ToString(), *Paint.ToString(), *MissionId.ToString(),
		Squadrons ? *Squadrons->BuildPlayUrlOptions() : TEXT("")));
}

void AFPGFrontEndGameMode::OpenChallengeHome(const UObject* WorldContext)
{
	UGameplayStatics::SetGamePaused(WorldContext, false);
	UGameplayStatics::OpenLevel(WorldContext, FName(PlayLevel), /*bAbsolute=*/true,
		FString::Printf(TEXT("game=%s?FPGHomePage=Challenge"), HomeGameModePath));
}

void AFPGFrontEndGameMode::LaunchChallenge(const UObject* WorldContext)
{
	// 맵은 하나로 고정 (순위 공정성, D-74), 기체·도색·부대는 프로필
	FName Aircraft = TEXT("AIRCRAFT_FALCON");
	FName Paint = TEXT("PAINT_DEFAULT");
	if (const UFPGProfileSubsystem* Profiles = UFPGProfileSubsystem::Get(WorldContext))
	{
		if (Profiles->IsAircraftUnlocked(Profiles->GetProfile()->AircraftId)) { Aircraft = Profiles->GetProfile()->AircraftId; }
		Paint = Profiles->GetPaint();
	}
	if (UFPGGameFlowSubsystem* Flow = UFPGGameFlowSubsystem::Get(WorldContext)) { Flow->bLaunchedFromLobby = false; }
	const UFPGSquadronSubsystem* Squadrons = UFPGSquadronSubsystem::Get(WorldContext);
	OpenMatch(WorldContext, FString::Printf(TEXT("game=%s?FPGPlayMode=%s?FPGPlayMap=%s?FPGPlayAircraft=%s?FPGPlayPaint=%s%s"),
		PlayGameModePath, FPGChallenge::ModeId(), *UFPGChallengeSubsystem::ChallengeMapId().ToString(), *Aircraft.ToString(), *Paint.ToString(),
		Squadrons ? *Squadrons->BuildPlayUrlOptions() : TEXT("")));
}

void AFPGFrontEndGameMode::LaunchReplay(const UObject* WorldContext, const FFPGChallengeRun& Run)
{
	UFPGChallengeSubsystem* Rec = UFPGChallengeSubsystem::Get(WorldContext);
	if (!Rec) { return; }
	// 서버 기록이면 먼저 받아 옵니다 (로컬 파일이면 바로). 받은 경로는 Saved/Challenge/Replays/ 기준 이름으로 넘깁니다.
	TWeakObjectPtr<const UObject> WeakCtx(WorldContext);
	const FName Map = Run.MapId.IsNone() ? UFPGChallengeSubsystem::ChallengeMapId() : Run.MapId;
	const FName Aircraft = Run.AircraftId.IsNone() ? FName(TEXT("AIRCRAFT_FALCON")) : Run.AircraftId;
	Rec->Backend().FetchReplay(Run, [WeakCtx, Map, Aircraft](const FString& LocalPath)
	{
		if (!WeakCtx.IsValid() || LocalPath.IsEmpty())
		{
			UE_LOG(LogTemp, Warning, TEXT("FPG: 리플레이 파일을 찾지 못했습니다"));
			return;
		}
		FString Rel = LocalPath;
		FPaths::MakePathRelativeTo(Rel, *(UFPGChallengeSubsystem::ReplayDir() / TEXT("")));
		OpenMatch(WeakCtx.Get(), FString::Printf(TEXT("game=%s?FPGPlayMode=%s?FPGPlayMap=%s?FPGPlayAircraft=%s?FPGReplay=%s"),
			PlayGameModePath, FPGChallenge::ReplayModeId(), *Map.ToString(), *Aircraft.ToString(), *Rel));
	});
}

void AFPGFrontEndGameMode::LaunchMatch(const UObject* WorldContext)
{
	FString Options = FString::Printf(TEXT("game=%s"), PlayGameModePath);
	if (const UFPGProfileSubsystem* Profiles = UFPGProfileSubsystem::Get(WorldContext))
	{
		Options += Profiles->BuildPlayUrlOptions();
	}
	if (const UFPGSquadronSubsystem* Squadrons = UFPGSquadronSubsystem::Get(WorldContext)) { Options += Squadrons->BuildPlayUrlOptions(); }
	OpenMatch(WorldContext, Options);
}

void AFPGFrontEndGameMode::LaunchMatchWith(const UObject* WorldContext, FName ModeId, FName MapId, int32 Bots)
{
	FName Aircraft = TEXT("AIRCRAFT_FALCON");
	FName Paint = TEXT("PAINT_DEFAULT");
	if (const UFPGProfileSubsystem* Profiles = UFPGProfileSubsystem::Get(WorldContext))
	{
		if (Profiles->IsAircraftUnlocked(Profiles->GetProfile()->AircraftId)) { Aircraft = Profiles->GetProfile()->AircraftId; }
		Paint = Profiles->GetPaint();
	}
	const UFPGSquadronSubsystem* Squadrons = UFPGSquadronSubsystem::Get(WorldContext);
	OpenMatch(WorldContext, FString::Printf(TEXT("game=%s?FPGPlayMode=%s?FPGPlayMap=%s?FPGPlayAircraft=%s?FPGPlayBots=%d?FPGPlayPaint=%s%s"),
		PlayGameModePath, *ModeId.ToString(), *MapId.ToString(), *Aircraft.ToString(), FMath::Max(1, Bots), *Paint.ToString(),
		Squadrons ? *Squadrons->BuildPlayUrlOptions() : TEXT("")));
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
	const FString HomePage = UGameplayStatics::ParseOption(Options, TEXT("FPGHomePage"));
	const bool bToScenario = HomePage == TEXT("Scenario");
	const bool bToChallenge = HomePage == TEXT("Challenge");
	const bool bToLobby = HomePage == TEXT("Lobby") || bToScenario || bToChallenge;   // 모두 타이틀을 건너뜀

	Menu = CreateWidget<UFPGMenuWidget>(this, UFPGMenuWidget::StaticClass(), TEXT("FPGHome"));
	if (Menu)
	{
		Menu->AddToViewport(10);
		if (bToScenario) { Menu->OpenScenario(); }
		else if (bToChallenge) { Menu->OpenChallenge(); }
		else if (bToLobby) { Menu->OpenLobby(); }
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
	else if (FParse::Param(FCommandLine::Get(), TEXT("FPGPilotShot")))
	{
		FPGPilotShot();
	}
	else if (FParse::Param(FCommandLine::Get(), TEXT("FPGTitleShot")))
	{
		// 타이틀 한 장 (D-56) — 등장 연출·배경 확대가 자리 잡은 뒤 찍고 끝냄. Tools/capture_title.ps1
		GetWorldTimerManager().SetTimer(ShotTimer, [this]()
		{
			const FString Name = FString::Printf(TEXT("FPG_Title_%s_%s.png"),
				FPGTitle::StyleName(FPGTitle::ConfiguredStyle()), FPGTitle::LogoName(FPGTitle::ConfiguredLogo()));
			const FString Path = FPaths::Combine(FPaths::ScreenShotDir(), Name);
			FScreenshotRequest::RequestScreenshot(Path, /*bShowUI=*/true, /*bAddFilenameSuffix=*/false);
			UE_LOG(LogTemp, Display, TEXT("FPGTitleShot: %s"), *Path);
			FTimerHandle Quit;
			GetWorldTimerManager().SetTimer(Quit, []() { FPlatformMisc::RequestExit(false, TEXT("FPGTitleShot")); }, 1.5f, false);
		}, 3.5f, false);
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

namespace
{
	/** 조종사 탭 촬영 목록 (D-34). 빈 장비 = DT_Pilot 기본값. Yaw = 회전판 각도(도, 0 = 정면). */
	struct FPilotShot { const TCHAR* Pilot; const TCHAR* Helmet; const TCHAR* Suit; bool bClose; float Yaw; const TCHAR* Name; };
	const FPilotShot PilotShots[] = {
		{ TEXT("PILOT_VEGA"),    TEXT(""), TEXT(""), false, 18.f, TEXT("01_VEGA_default") },
		{ TEXT("PILOT_ANVIL"),   TEXT(""), TEXT(""), false, 18.f, TEXT("02_ANVIL_default") },
		{ TEXT("PILOT_KESTREL"), TEXT(""), TEXT(""), false, 18.f, TEXT("03_KESTREL_default") },
		{ TEXT("PILOT_MISTRAL"), TEXT(""), TEXT(""), false, 18.f, TEXT("04_MISTRAL_default") },
		{ TEXT("PILOT_CIRCUIT"), TEXT(""), TEXT(""), false, 18.f, TEXT("05_CIRCUIT_default") },
		{ TEXT("PILOT_BLAZE"),   TEXT(""), TEXT(""), false, 18.f, TEXT("06_BLAZE_default") },
		{ TEXT("PILOT_AURORA"),  TEXT(""), TEXT(""), false, 18.f, TEXT("07_AURORA_default") },
		{ TEXT("PILOT_RAVEN"),   TEXT(""), TEXT(""), false, 18.f, TEXT("08_RAVEN_default") },
		{ TEXT("PILOT_VEGA"), TEXT("HELMET_NONE"),          TEXT(""), true, 18.f, TEXT("11_VEGA_helmet_NONE") },
		{ TEXT("PILOT_VEGA"), TEXT("HELMET_JET_GREY"),      TEXT(""), true, 18.f, TEXT("12_VEGA_helmet_JET") },
		{ TEXT("PILOT_VEGA"), TEXT("HELMET_OPEN_PILOT"),    TEXT(""), true, 18.f, TEXT("13_VEGA_helmet_OPEN") },
		{ TEXT("PILOT_VEGA"), TEXT("HELMET_CLASSIC_BROWN"), TEXT(""), true, 18.f, TEXT("14_VEGA_helmet_CLASSIC") },
		{ TEXT("PILOT_VEGA"), TEXT("HELMET_JET_WHITE"),     TEXT(""), true, 75.f, TEXT("15_VEGA_helmet_JET_side") },
		{ TEXT("PILOT_ANVIL"), TEXT("HELMET_NONE"), TEXT("SUIT_CASUAL"),          false, 18.f, TEXT("21_ANVIL_suit_CASUAL") },
		{ TEXT("PILOT_ANVIL"), TEXT("HELMET_NONE"), TEXT("SUIT_COVERALL_OLIVE"),  false, 18.f, TEXT("22_ANVIL_suit_COVERALL") },
		{ TEXT("PILOT_ANVIL"), TEXT("HELMET_NONE"), TEXT("SUIT_TACTICAL_DESERT"), false, 18.f, TEXT("23_ANVIL_suit_TACTICAL") },
		{ TEXT("PILOT_ANVIL"), TEXT("HELMET_NONE"), TEXT("SUIT_TACTICAL_DESERT"), false, 160.f, TEXT("24_ANVIL_suit_TACTICAL_back") },
		{ TEXT("PILOT_KESTREL"), TEXT("HELMET_JET_WHITE"), TEXT("SUIT_TACTICAL_GREY"), false, 35.f, TEXT("31_KESTREL_full_gear") },
		{ TEXT("PILOT_BLAZE"), TEXT("HELMET_OPEN_PILOT"), TEXT("SUIT_COVERALL_ORANGE"), true, 30.f, TEXT("32_BLAZE_open_closeup") },
	};
}

void AFPGFrontEndPlayerController::FPGPilotShot()
{
	ShotStep = 0;
	// 메타휴먼은 처음 세울 때 무겁습니다 — 첫 촬영 전에 넉넉히 기다리고, 조합마다 3초.
	GetWorldTimerManager().SetTimer(ShotTimer, this, &AFPGFrontEndPlayerController::TakeNextPilotShot, 3.0f, true, 4.0f);
}

void AFPGFrontEndPlayerController::TakeNextPilotShot()
{
	if (!Menu) { return; }
	constexpr int32 NumShots = static_cast<int32>(UE_ARRAY_COUNT(PilotShots));
	const int32 Index = ShotStep / 2;
	if (Index >= NumShots)
	{
		GetWorldTimerManager().ClearTimer(ShotTimer);
		if (FParse::Param(FCommandLine::Get(), TEXT("FPGPilotShotCommit")))
		{
			// 저장 유지 확인: 다음 실행의 FPG_Home_11_pilot_select 에 RAVEN·검정 헬멧·검정 비행복이 보여야 함
			Menu->ShowPilotForCapture(TEXT("PILOT_RAVEN"), TEXT("HELMET_JET_BLACK"), TEXT("SUIT_COVERALL_BLACK"), false, 18.f, /*bCommit=*/true);
		}
		if (FParse::Param(FCommandLine::Get(), TEXT("FPGPilotShot")))
		{
			FPlatformMisc::RequestExit(false, TEXT("FPGPilotShot"));
		}
		return;
	}
	if (Title) { DismissTitle(); }
	const FPilotShot& S = PilotShots[Index];
	if (ShotStep % 2 == 0)
	{
		Menu->ShowPilotForCapture(S.Pilot, S.Helmet, S.Suit, S.bClose, S.Yaw, /*bCommit=*/false);
	}
	else
	{
		const FString Path = FPaths::Combine(FPaths::ScreenShotDir(), FString::Printf(TEXT("FPG_Gear_%s.png"), S.Name));
		FScreenshotRequest::RequestScreenshot(Path, /*bShowUI=*/true, /*bAddFilenameSuffix=*/false);
		UE_LOG(LogTemp, Display, TEXT("FPGPilotShot: %s"), *Path);
	}
	++ShotStep;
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
		TEXT("8_lobby"), TEXT("9_lobby_ready"), TEXT("10_practice"), TEXT("11_pilot_select"), TEXT("12_pilot_squadron"),
		TEXT("13_lobby_team_select"), TEXT("14_lobby_team_select_role"), TEXT("15_scenario"), TEXT("16_scenario_faction"), TEXT("17_scenario_eagles"),
		TEXT("18_play_team"), TEXT("19_solo_challenge"), TEXT("20_solo_challenge_alltime") };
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
