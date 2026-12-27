#include "Flight/FPGAircraftPawn.h"
#include "Gameplay/FPGChallenge.h"
#include "Gameplay/FPGChallengeDirector.h"
#include "Gameplay/FPGReplayDirector.h"
#include "Core/Services/FPGChallengeRecords.h"
#include "Modes/FPGFrontEndGameMode.h"
#include "Core/FPGActorIterator.h"

#include "Camera/CameraComponent.h"
#include "Combat/FPGHealthComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/Texture2D.h"
#include "Core/Services/FPGDataRegistry.h"
#include "Core/Services/FPGProfileSave.h"
#include "Core/Services/FPGProfileSubsystem.h"
#include "Core/Types/FPGDataRowTypes.h"
#include "Engine/GameInstance.h"
#include "Flight/FlightMovementComponent.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "Kismet/GameplayStatics.h"
#include "UObject/ConstructorHelpers.h"
#include "Camera/CameraActor.h"
#include "EngineUtils.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "TimerManager.h"
#include "UnrealClient.h"
#include "World/FPGCityBlockGenerator.h"
#include "World/FPGMapBlockout.h"
#include "Engine/DirectionalLight.h"
#include "Components/TextRenderComponent.h"
#include "Gameplay/FPGBotPilotComponent.h"
#include "Gameplay/FPGFlightGuide.h"
#include "Gameplay/FPGDroneCarrier.h"
#include "Gameplay/FPGDroneCam.h"
#include "Gameplay/FPGLoadoutComponent.h"
#include "Gameplay/FPGPickupField.h"
#include "Gameplay/FPGMatchDirector.h"
#include "Gameplay/FPGTeamMatchDirector.h"
#include "Gameplay/FPGScenarioDirector.h"
#include "Gameplay/FPGMatchFlow.h"
#include "Gameplay/FPGMatchStats.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Items/FPGItemModel.h"
#include "Items/FPGItemVisuals.h"
#include "Core/Visual/FPGMaterials.h"
#include "Flight/FPGAircraftBody.h"
#include "Flight/FPGAircraftAudio.h"
#include "UI/FPGHUD.h"
#include "Squadron/FPGEmblem.h"
#include "UI/FPGHUD.h"
#include "UI/FPGLoadingScreen.h"

AFPGAircraftPawn::AFPGAircraftPawn()
{
	PrimaryActorTick.bCanEverTick = true;

	Hull = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Hull"));
	SetRootComponent(Hull);
	Hull->SetCollisionProfileName(TEXT("Pawn"));

	// 프로그래머 아트. M1은 손맛만 봅니다. (docs/13 M1 "프로그래머 아트 허용")
	// 원뿔을 눕혀 기수 방향(+X)을 알아볼 수 있게 합니다.
	static ConstructorHelpers::FObjectFinder<UStaticMesh> ConeMesh(TEXT("/Engine/BasicShapes/Cone.Cone"));
	if (ConeMesh.Succeeded())
	{
		Hull->SetStaticMesh(ConeMesh.Object);
		Hull->SetRelativeRotation(FRotator(-90.f, 0.f, 0.f));
		Hull->SetRelativeScale3D(FVector(0.5f, 0.5f, 1.2f));
	}

	SpringArm = CreateDefaultSubobject<USpringArmComponent>(TEXT("SpringArm"));
	SpringArm->SetupAttachment(Hull);
	SpringArm->TargetArmLength = 900.f;
	SpringArm->SetRelativeLocation(FVector(0.f, 0.f, 250.f));
	SpringArm->bDoCollisionTest = false;   // 지형에 카메라가 끼면 고속 비행에서 시야가 튑니다

	// 카메라 지연이 곧 속도감입니다. 없으면 기체가 화면에 못박힌 듯 보입니다.
	SpringArm->bEnableCameraLag = true;
	SpringArm->bEnableCameraRotationLag = true;
	SpringArm->CameraLagSpeed = 8.f;
	SpringArm->CameraRotationLagSpeed = 6.f;

	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(SpringArm, USpringArmComponent::SocketName);
	Camera->FieldOfView = 95.f;   // docs/03 §3.5의 FOV 70~110 범위 안

	// 조종석 시점 (D-57) — 조종사 눈높이에 붙인 두 번째 카메라. 위치는 기체 모양에 맞춰 ApplyViewMode 가 정합니다.
	// 지연 없이 기체에 고정 — 기수가 도는 만큼 화면이 돌아 "타고 있는" 느낌이 납니다.
	CockpitCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("CockpitCamera"));
	CockpitCamera->SetupAttachment(Hull);
	CockpitCamera->SetUsingAbsoluteScale(true);
	CockpitCamera->FieldOfView = 90.f;
	CockpitCamera->SetAutoActivate(false);

	Movement = CreateDefaultSubobject<UFlightMovementComponent>(TEXT("FlightMovement"));
	Health = CreateDefaultSubobject<UFPGHealthComponent>(TEXT("Health"));
	Loadout = CreateDefaultSubobject<UFPGLoadoutComponent>(TEXT("Loadout"));
	BotPilot = CreateDefaultSubobject<UFPGBotPilotComponent>(TEXT("BotPilot"));
	FlightGuide = CreateDefaultSubobject<UFPGFlightGuideComponent>(TEXT("FlightGuide"));
	DroneCarrier = CreateDefaultSubobject<UFPGDroneCarrierComponent>(TEXT("DroneCarrier"));

	// 기체끼리는 서로 막지 않습니다 — 스윕이 막히면 지형 충돌로 판정돼 60 피해가 들어갑니다.
	Hull->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);

	// 차폐 필드 (docs/06 D3) — 지름 30 m 반투명 구. 켜졌을 때만 보입니다.
	ShieldBubble = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ShieldBubble"));
	ShieldBubble->SetupAttachment(Hull);
	ShieldBubble->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ShieldBubble->SetUsingAbsoluteScale(true);
	ShieldBubble->SetWorldScale3D(FVector(30.0));
	ShieldBubble->SetHiddenInGame(true);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereMesh(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> GlassMat(TEXT("/Engine/EngineDebugMaterials/M_SimpleTranslucent.M_SimpleTranslucent"));
	if (SphereMesh.Succeeded()) { ShieldBubble->SetStaticMesh(SphereMesh.Object); }
	if (GlassMat.Succeeded()) { ShieldBubble->SetMaterial(0, GlassMat.Object); }

	// docs/16 AR2 — 싱글도 리슨 서버로 돌리므로 폰을 처음부터 복제 대상으로 둡니다.
	// 나중에 켜려 하면 "왜 클라이언트에 안 보이지"를 한참 헤매게 됩니다.
	bReplicates = true;

	AutoPossessPlayer = EAutoReceiveInput::Player0;
}

void AFPGAircraftPawn::BeginPlay()
{
	Super::BeginPlay();

	// 차폐 구 재질 — 반투명 청록
	if (ShieldBubble)
	{
		if (UMaterialInstanceDynamic* Mid = ShieldBubble->CreateDynamicMaterialInstance(0))
		{
			Mid->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.36f, 0.85f, 1.f, 0.28f));
		}
	}
	if (BotPilot) { BotPilot->SetEnabled(bIsBot); }

	// 효과음 (docs/18) — 엔진·무기·경보·피격·폭발. 소리만 냅니다 (P3).
	// `-FPGNoSfx` = 기체 효과음 끄기 (문제 분리용).
	if (GetNetMode() != NM_DedicatedServer && !UFPGAircraftAudioComponent::Of(this) && !FParse::Param(FCommandLine::Get(), TEXT("FPGNoSfx")))
	{
		UFPGAircraftAudioComponent* Sfx = NewObject<UFPGAircraftAudioComponent>(this, TEXT("Sfx"));
		Sfx->RegisterComponent();
		AddInstanceComponent(Sfx);
	}

	// 홈 화면 출격 옵션 — 맵 URL `?FPGPlayAircraft=AIRCRAFT_DART` (AFPGFrontEndGameMode::LaunchMatch).
	// 서버(GameMode)의 옵션만 봅니다. 기체 ID 는 DT_Aircraft 에 있을 때만 받습니다.
	const AGameModeBase* LaunchGM = GetWorld() ? GetWorld()->GetAuthGameMode() : nullptr;
	const FString LaunchOptions = LaunchGM ? LaunchGM->OptionsString : FString();
	if (!bIsBot && LaunchGM)
	{
		const FString Wanted = UGameplayStatics::ParseOption(LaunchOptions, TEXT("FPGPlayAircraft"));
		const UFPGDataRegistry* Reg = GetGameInstance() ? GetGameInstance()->GetSubsystem<UFPGDataRegistry>() : nullptr;
		if (!Wanted.IsEmpty() && Reg && Reg->FindAircraft(FName(*Wanted)))
		{
			AircraftId = FName(*Wanted);
		}
		// 부대 엠블럼·태그 (D-35) — `?FPGPlayEmblem=FRAME_SHIELD.SYM_HAWK.…?FPGPlayTag=HAWK`.
		// 조각이 DT_Emblem 에 없으면 받지 않습니다 (M3: 서버가 부대 DB 와 대조).
		FFPGEmblem Emblem;
		if (FFPGEmblem::FromCode(UGameplayStatics::ParseOption(LaunchOptions, TEXT("FPGPlayEmblem")), Emblem)
			&& FPGEmblem::Validate(Emblem, Reg) == EFPGEmblemProblem::None)
		{
			EmblemCode = Emblem.ToCode();
			SquadronTag = UGameplayStatics::ParseOption(LaunchOptions, TEXT("FPGPlayTag")).Left(5);
		}
		// 기체 도장 (D-38) — `?FPGPlayPaint=PAINT_DESERT`. DT_Paint 에 있을 때만 받습니다.
		const FName WantedPaint(*UGameplayStatics::ParseOption(LaunchOptions, TEXT("FPGPlayPaint")));
		if (Reg && !WantedPaint.IsNone() && Reg->FindPaint(WantedPaint)) { PaintId = WantedPaint; }
	}

	// PlayerStart의 pitch/roll을 무시하고 항상 수평 비행 자세로 시작합니다.
	// 그대로 두면 스폰 지점의 회전을 물려받는데, PlayerStart가 아래를 보는
	// 각도로 놓여 있으면 카메라도 그대로 아래를 보게 됩니다 — "이동 중인지
	// 몰랐다"는 혼란의 원인. Yaw(진행 방향)만 스폰 값을 존중하고 Pitch/Roll은
	// 0으로 강제합니다.
	const FRotator SpawnRotator = GetActorRotation();
	const FRotator LevelRotator(0.f, SpawnRotator.Yaw, 0.f);
	SetActorRotation(LevelRotator);

	SpawnLocation = GetActorLocation();
	SpawnRotation = LevelRotator;

	// 스폰 지점이 지면에 붙어 있으면 시작하자마자 지형에 충돌합니다.
	// 무적 유예가 있어 즉사하지는 않지만, 유예가 끝나면 곧 죽습니다.
	// 레벨 설정 실수를 조용히 넘기지 않고 화면에 알립니다.
#if !UE_BUILD_SHIPPING
	if (!bIsBot && SpawnLocation.Z < 5000.f && GEngine)   // 50m 미만
	{
		GEngine->AddOnScreenDebugMessage(
			/*Key=*/ 7778, /*TimeToDisplay=*/ 15.f, FColor::Yellow,
			FString::Printf(
				TEXT("FPG: PlayerStart 가 너무 낮습니다 (고도 %.0fm). 공중으로 올리십시오."),
				SpawnLocation.Z / 100.f));
	}
#endif

	// DT_Aircraft·DT_Flight에서 읽어 주입합니다 (P5).
	// 실패해도 계속 진행합니다 — FFPGFlightParams의 C++ 기본값으로 날 수는 있어야
	// 데이터 문제로 개발이 멈추지 않습니다. 대신 레지스트리가 로그를 크게 남깁니다.
	if (const UGameInstance* GI = GetGameInstance())
	{
		if (const UFPGDataRegistry* Registry = GI->GetSubsystem<UFPGDataRegistry>())
		{
			FFPGFlightParams Params = Movement->GetParams();
			if (Registry->BuildFlightParams(AircraftId, Params))
			{
				Movement->SetParams(Params);
			}
			else
			{
				UE_LOG(LogTemp, Warning,
					TEXT("FPG: DT_Aircraft 에서 '%s' 를 찾지 못해 기본값으로 납니다 (P5 미적용 상태)"),
					*AircraftId.ToString());
			}

			// HP는 기체별(DT_Aircraft.BaseHP), 손상 효과는 공통(DT_Health)입니다.
			FFPGHealthTuning Tuning;
			Registry->BuildHealthTuning(Tuning);

			const FFPGAircraftRow* Row = Registry->FindAircraft(AircraftId);
			Health->InitializeFromData(Row ? Row->BaseHP : 0.f, Tuning);

			// 기체 특수 성능·슬롯 수 (07 §7.8)
			if (Row && Loadout)
			{
				Loadout->SetPerks(Row->Perks);
				Loadout->SetItemSlotCount(2 + Row->ExtraItemSlots);
			}
		}
	}
	BuildBody(AircraftId);

	Health->OnDamageStateChanged.AddUObject(this, &AFPGAircraftPawn::HandleDamageStateChanged);
	Health->OnDeath.AddUObject(this, &AFPGAircraftPawn::HandleDeath);

	// ⚠️ SetParams() 다음에 호출해야 합니다. ResetToCruise()가 Params.CruiseSpeed를
	//    읽어 초기 스로틀을 역산하기 때문입니다.
	Movement->ResetToCruise(GetActorLocation(), LevelRotator.Quaternion());

	// 명령줄로 맵 블록아웃 자동 로드 — `-FPGMap=MAP_SEOUL` (docs/05 §5.6)
	if (bIsBot || !IsLocallyControlled()) { return; }

	FString CmdMap;
	const bool bCmdMap = FParse::Value(FCommandLine::Get(), TEXT("FPGMap="), CmdMap);
#if !UE_BUILD_SHIPPING
	// 전투 자동 테스트는 맵이 없으면 상하이에서 돕니다.
	if (!bCmdMap && FParse::Param(FCommandLine::Get(), TEXT("FPGMatchTest"))) { CmdMap = TEXT("MAP_SHANGHAI"); }
#endif
	// 홈 화면 출격 (AFPGFrontEndGameMode::LaunchMatch) — 명령줄 맵이 없으면 URL `?FPGPlayMap=` 을 씁니다.
	if (CmdMap.IsEmpty()) { CmdMap = UGameplayStatics::ParseOption(LaunchOptions, TEXT("FPGPlayMap")); }

	// 게임 시작 로딩 화면 (UI/FPGLoadingScreen) — 화면을 덮고 일시정지한 채 맵을 세우고 셰이더를 기다립니다.
	// 자동 테스트 시퀀스는 로딩이 끝난 뒤에 시작해야 타이머 시각이 기존과 같습니다.
	TWeakObjectPtr<AFPGAircraftPawn> WeakThis(this);
	TFunction<void()> Build = [WeakThis, CmdMap]() { if (WeakThis.IsValid() && !CmdMap.IsEmpty()) { WeakThis->FPGLoadMap(CmdMap); } };
	TFunction<void()> Start = [WeakThis, bCmdMap]() { if (WeakThis.IsValid()) { WeakThis->StartAfterLoading(bCmdMap); } };

	UFPGLoadingScreenSubsystem* Loading = GetGameInstance() ? GetGameInstance()->GetSubsystem<UFPGLoadingScreenSubsystem>() : nullptr;
	APlayerController* PC = Cast<APlayerController>(GetController());
	// 시나리오 미션이면 로딩 화면이 에피소드 그림·시즌 표지를 씀 (D-59)
	FString LoadMission = UGameplayStatics::ParseOption(LaunchOptions, TEXT("FPGMission"));
#if !UE_BUILD_SHIPPING
	if (LoadMission.IsEmpty()) { FParse::Value(FCommandLine::Get(), TEXT("FPGLoadingMission="), LoadMission); }   // 촬영용
#endif
	if (!Loading || !Loading->Begin(PC, CmdMap.IsEmpty() ? NAME_None : FName(*CmdMap), CmdMap.IsEmpty() ? TFunction<void()>() : Build, Start,
		LoadMission.IsEmpty() ? NAME_None : FName(*LoadMission)))
	{
		Build();
		Start();
	}
}

void AFPGAircraftPawn::StartAfterLoading(bool bFromCommandLineMap)
{
	(void)bFromCommandLineMap;   // Shipping 에서는 아래가 전부 빠집니다

	// 홈 화면 출격 — 전투 모드면 로딩이 끝난 뒤 봇과 경기를 시작합니다 (`?FPGPlayMode=BattleFFA?FPGPlayBots=3`).
	if (const AGameModeBase* GM = GetWorld() ? GetWorld()->GetAuthGameMode() : nullptr)
	{
		const FString PlayMode = UGameplayStatics::ParseOption(GM->OptionsString, TEXT("FPGPlayMode"));
		bool bTeamTestCmd = false;
#if !UE_BUILD_SHIPPING
		// 자동 테스트(-FPGTeamTest)는 아래에서 테스트용 진행자를 따로 세웁니다 — 진행자가 둘이 되지 않도록
		bTeamTestCmd = FParse::Param(FCommandLine::Get(), TEXT("FPGTeamTest"));
#endif
		if (PlayMode == TEXT("BattleTeam") && bTeamTestCmd)
		{
		}
		else if (PlayMode == TEXT("BattleTeam"))
		{
			// 5:5 팀전 (D-37) — 방의 팀·선택을 가지고 라운드제 진행자가 경기를 돌립니다.
			UE_LOG(LogTemp, Log, TEXT("FPG: 홈 화면 출격 — 5:5 팀전, 기체 %s"), *AircraftId.ToString());
			FActorSpawnParameters P;
			P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			if (AFPGTeamMatchDirector* D = GetWorld()->SpawnActor<AFPGTeamMatchDirector>(FVector::ZeroVector, FRotator::ZeroRotator, P))
			{
				D->StartMatch(this, /*bTest=*/false);
			}
		}
		else if (PlayMode == FPGScenario::ModeId() && !bIsBot)
		{
			// 시나리오 (D-42) — 미션 진행자가 윙맨·적·컷신·결과를 맡습니다 (`?FPGMission=SC_A1_M1`).
			const FName Mission(*UGameplayStatics::ParseOption(GM->OptionsString, TEXT("FPGMission")));
			bool bScnTest = false;
#if !UE_BUILD_SHIPPING
			bScnTest = FParse::Param(FCommandLine::Get(), TEXT("FPGScenarioTest"));
#endif
			UE_LOG(LogTemp, Log, TEXT("FPG: 시나리오 출격 — %s, 기체 %s%s"), *Mission.ToString(), *AircraftId.ToString(), bScnTest ? TEXT(" (자동 테스트)") : TEXT(""));
			FActorSpawnParameters P;
			P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			if (AFPGScenarioDirector* D = GetWorld()->SpawnActor<AFPGScenarioDirector>(FVector::ZeroVector, FRotator::ZeroRotator, P))
			{
				if (!D->StartMission(this, Mission, bScnTest))
				{
					D->Destroy();
					if (bScnTest) { FPlatformMisc::RequestExit(false, TEXT("FPGScenarioTest")); }   // 보고서 없음 = 실패
				}
			}
		}
		else if (PlayMode == FPGChallenge::ModeId() && !bIsBot)
		{
			// 챌린지 (D-74) — 목숨 1개 · 끝없는 적 · 생존 시간 기록 · 리플레이 녹화
			bool bChlTest = false;
#if !UE_BUILD_SHIPPING
			bChlTest = FParse::Param(FCommandLine::Get(), TEXT("FPGChallengeTest"));
#endif
			UE_LOG(LogTemp, Log, TEXT("FPG: 챌린지 출격 — 기체 %s%s"), *AircraftId.ToString(), bChlTest ? TEXT(" (자동 테스트)") : TEXT(""));
			FActorSpawnParameters P;
			P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			if (AFPGChallengeDirector* D = GetWorld()->SpawnActor<AFPGChallengeDirector>(FVector::ZeroVector, FRotator::ZeroRotator, P))
			{
				D->StartChallenge(this, bChlTest);
			}
		}
		else if (PlayMode == FPGChallenge::ReplayModeId() && !bIsBot)
		{
			// 챌린지 리플레이 (D-74) — `?FPGReplay=<파일 이름>` (Saved/Challenge/Replays/ 기준), 테스트는 `-FPGReplayFile=<전체 경로>`
			FString Path = UGameplayStatics::ParseOption(GM->OptionsString, TEXT("FPGReplay"));
			if (!Path.IsEmpty()) { Path = UFPGChallengeSubsystem::ReplayPath(Path); }
			bool bRplTest = false;
#if !UE_BUILD_SHIPPING
			FParse::Value(FCommandLine::Get(), TEXT("FPGReplayFile="), Path);
			bRplTest = FParse::Param(FCommandLine::Get(), TEXT("FPGReplayTest"));
#endif
			FActorSpawnParameters P;
			P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			AFPGReplayDirector* D = GetWorld()->SpawnActor<AFPGReplayDirector>(FVector::ZeroVector, FRotator::ZeroRotator, P);
			if (!D || !D->StartReplay(this, Path, bRplTest))
			{
				if (D) { D->Destroy(); }
				UE_LOG(LogTemp, Warning, TEXT("FPG: 리플레이를 열 수 없어 홈으로 돌아갑니다 (%s)"), *Path);
				if (bRplTest) { FPlatformMisc::RequestExit(false, TEXT("FPGReplayTest")); }
				else { AFPGFrontEndGameMode::OpenChallengeHome(this); }
			}
		}
		else if (PlayMode.StartsWith(TEXT("Battle")))
		{
			// 매치 진행자가 봇을 세우고 카운트다운(DT_Mode.CountdownSec)을 돌립니다.
			const int32 Bots = FMath::Max(1, UGameplayStatics::GetIntOption(GM->OptionsString, TEXT("FPGPlayBots"), 3));
			UE_LOG(LogTemp, Log, TEXT("FPG: 홈 화면 출격 — 전투 개인전, 기체 %s, 봇 %d기"), *AircraftId.ToString(), Bots);
			FPGStartMatch(Bots);
		}
		else if (!PlayMode.IsEmpty())
		{
			// 거리 도전(자유 비행) — 경기 규칙은 없지만 출발은 똑같이 카운트다운으로 (docs/09 §9.1).
			const UFPGDataRegistry* Reg = GetGameInstance() ? GetGameInstance()->GetSubsystem<UFPGDataRegistry>() : nullptr;
			const FFPGModeRow* Mode = Reg ? Reg->FindMode(FName(*PlayMode)) : nullptr;
			if (UFPGMatchFlowSubsystem* Flow = UFPGMatchFlowSubsystem::Get(this); Flow && Mode && Mode->CountdownSec > 0.f)
			{
				SetPreMatchHold(true);
				Flow->BeginCountdown(Mode->CountdownSec, NSLOCTEXT("FPGMatch", "CountdownFree", "거리 도전 — 자유 비행"),
					[WeakThis = TWeakObjectPtr<AFPGAircraftPawn>(this)]()
					{
						if (WeakThis.IsValid()) { WeakThis->SetPreMatchHold(false); }
					});
			}
		}
	}
#if !UE_BUILD_SHIPPING
	if (bFromCommandLineMap && FParse::Param(FCommandLine::Get(), TEXT("FPGAutoShot")) && !FParse::Param(FCommandLine::Get(), TEXT("FPGItemTest")))
	{
		StartAutoShotSequence();
	}
	if (bFromCommandLineMap && (FParse::Param(FCommandLine::Get(), TEXT("FPGPaintShot")) || FParse::Param(FCommandLine::Get(), TEXT("FPGExhaustShot"))))
	{
		StartPaintShotSequence();
	}
	// 전투 자동 테스트 — 아이템 실험실 → 봇과 실전 → 보고서 후 종료
	if (FParse::Param(FCommandLine::Get(), TEXT("FPGMatchTest")))
	{
		int32 Bots = 3;
		float Time = 150.f;
		FParse::Value(FCommandLine::Get(), TEXT("FPGBots="), Bots);
		FParse::Value(FCommandLine::Get(), TEXT("FPGMatchTime="), Time);
		const bool bLab = !FParse::Param(FCommandLine::Get(), TEXT("FPGNoLab"));
		FTimerHandle H;
		GetWorldTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(this, [this, Bots, Time, bLab]()
		{
			FActorSpawnParameters P;
			P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			if (AFPGMatchDirector* D = GetWorld()->SpawnActor<AFPGMatchDirector>(FVector::ZeroVector, FRotator::ZeroRotator, P))
			{
				D->StartMatch(this, Bots, Time, /*bTest=*/true, bLab);
			}
		}), 2.0f, false);
	}
	// 팀전 자동 테스트 — 사람 기체도 자동 조종, 경기 끝(승리 연출 포함)까지 → 보고서 (`-FPGTeamTest -FPGRoundTime=40`)
	if (!bIsBot && FParse::Param(FCommandLine::Get(), TEXT("FPGTeamTest")))
	{
		FTimerHandle H;
		GetWorldTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			FActorSpawnParameters P;
			P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			if (AFPGTeamMatchDirector* D = GetWorld()->SpawnActor<AFPGTeamMatchDirector>(FVector::ZeroVector, FRotator::ZeroRotator, P))
			{
				D->StartMatch(this, /*bTest=*/true);
			}
		}), 2.0f, false);
	}
	if (!bIsBot && IsLocallyControlled() && FParse::Param(FCommandLine::Get(), TEXT("FPGItemTest")))
	{
		StartItemTestSequence();
	}
#endif
}

void AFPGAircraftPawn::StartItemTestSequence()
{
	UWorld* World = GetWorld();
	if (!World) { return; }

	// ── 월드 진열장: 시작 지점 뒤 200 m 상공에 6열 × 3행 ──
	// 모델 기수는 월드 +X, 카메라는 +Y 쪽에서 봅니다 (사진 부스와 같은 3/4 시점).
	const TArray<FName>& Ids = FPGItemVisuals::AllVisualIds();
	constexpr int32 Cols = 6;
	constexpr double Spacing = 460.0;
	FVector Base = SpawnLocation - SpawnRotation.Vector() * 20000.0;

	// 맵 블록아웃의 가장 높은 곳(산·초고층) 위 300 m 에 띄웁니다. 건물·산은 충돌이 꺼져 있어
	// 라인 트레이스로는 못 찾습니다 — 2차 화면 테스트에서 진열장이 서울 산 속에 묻혔습니다.
	for (TFPGActorIterator<AFPGMapBlockout> It(World); It; ++It)
	{
		const FBox MapBox = It->GetComponentsBoundingBox(/*bNonColliding=*/true);
		if (MapBox.IsValid) { Base.Z = FMath::Max(Base.Z, MapBox.Max.Z + 30000.0); }
		break;
	}

	// 진열장 전체를 돌려 카메라가 항상 태양 쪽에서 보게 합니다.
	// 1차 화면 테스트에서 태양을 등지고 찍혀 모델이 검은 실루엣으로 나왔습니다.
	FVector Diag(0.42, 0.84, 0.30);
	FRotator GalleryRot = FRotator::ZeroRotator;
	for (TFPGActorIterator<ADirectionalLight> It(World); It; ++It)
	{
		const FVector ToSun = -It->GetActorForwardVector();
		if (!ToSun.GetSafeNormal2D().IsNearlyZero())
		{
			GalleryRot.Yaw = ToSun.GetSafeNormal2D().Rotation().Yaw - Diag.GetSafeNormal2D().Rotation().Yaw;
		}
		break;
	}
	Diag = GalleryRot.RotateVector(Diag);
	auto GalleryPoint = [Base, GalleryRot](double X, double Y, double Z) { return Base + GalleryRot.RotateVector(FVector(X, Y, Z)); };
	const FVector GalleryCenter = GalleryPoint((Cols - 1) * Spacing * 0.5, -Spacing, 0.0);

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	for (int32 i = 0; i < Ids.Num(); ++i)
	{
		const FVector Loc = GalleryPoint((i % Cols) * Spacing, -(i / Cols) * Spacing, 0.0);
		if (AFPGItemModel* Model = World->SpawnActor<AFPGItemModel>(Loc, GalleryRot, Params))
		{
			Model->Setup(Ids[i], 1.f, /*bLights=*/true);
			Model->SetLabel(Ids[i].ToString().Replace(TEXT("ITEM_"), TEXT("")));
		}
	}

	auto ViewFrom = [this](const FVector& Target, const FVector& Dir, double Distance, float Fov)
	{
		APlayerController* PC = Cast<APlayerController>(GetController());
		if (!PC) { return; }
		const FVector Loc = Target + Dir.GetSafeNormal() * Distance;
		if (ACameraActor* Cam = GetWorld()->SpawnActor<ACameraActor>(Loc, (Target - Loc).Rotation()))
		{
			Cam->GetCameraComponent()->SetFieldOfView(Fov);
			Cam->GetCameraComponent()->bConstrainAspectRatio = false;
			PC->SetViewTarget(Cam);
		}
	};
	auto Shot = [](const FString& Suffix, bool bShowUI)
	{
		const FString Path = FPaths::Combine(FPaths::ScreenShotDir(), FString::Printf(TEXT("FPG_ITEMS_%s.png"), *Suffix));
		FScreenshotRequest::RequestScreenshot(Path, bShowUI, /*bAddFilenameSuffix=*/false);
		UE_LOG(LogTemp, Display, TEXT("FPGItemTest: %s"), *Path);
	};
	auto Hud = [this]() -> AFPGHUD*
	{
		const APlayerController* PC = Cast<APlayerController>(GetController());
		return PC ? Cast<AFPGHUD>(PC->GetHUD()) : nullptr;
	};

	FTimerManager& Timers = World->GetTimerManager();
	auto At = [this, &Timers](float Seconds, TFunction<void()> Fn)
	{
		FTimerHandle Handle;
		Timers.SetTimer(Handle, FTimerDelegate::CreateWeakLambda(this, MoveTemp(Fn)), Seconds, false);
	};

	At(2.f, [Hud]() { if (AFPGHUD* H = Hud()) { H->FPGDemoItems(); } });
	At(7.f,  [Shot]() { Shot(TEXT("1_hud"), true); });
	At(7.5f, [Hud]() { if (AFPGHUD* H = Hud()) { H->FPGShowThumbs(); } });
	At(9.f,  [Shot]() { Shot(TEXT("2_thumbs"), true); });
	At(9.5f, [Hud, ViewFrom, GalleryCenter, Diag]()
	{
		if (AFPGHUD* H = Hud()) { H->FPGShowThumbs(); H->FPGToggleHud(); }
		ViewFrom(GalleryCenter, Diag, 2900.0, 60.f);
	});
	At(11.5f, [Shot]() { Shot(TEXT("3_gallery"), false); });

	// 근접 — 행마다 3개씩 (왼쪽·오른쪽). 시안 카드와 나란히 비교하기 위한 컷입니다.
	float T = 12.f;
	int32 ShotIndex = 4;
	for (int32 Row = 0; Row * Cols < Ids.Num(); ++Row)
	{
		for (int32 Half = 0; Half < 2; ++Half)
		{
			const int32 First = Row * Cols + Half * 3;
			if (First >= Ids.Num()) { break; }
			const FVector Target = GalleryPoint((Half * 3 + 1) * Spacing, -Row * Spacing, 0.0);
			const FString Suffix = FString::Printf(TEXT("%d_close_r%d%c"), ShotIndex++, Row + 1, Half == 0 ? TCHAR('a') : TCHAR('b'));
			At(T, [ViewFrom, Target, Diag]() { ViewFrom(Target, Diag, 1150.0, 60.f); });
			At(T + 2.f, [Shot, Suffix]() { Shot(Suffix, false); });
			T += 2.5f;
		}
	}
	At(T + 1.f, []() { FPlatformMisc::RequestExit(false, TEXT("FPGItemTest")); });
}

void AFPGAircraftPawn::FPGLoadMap(const FString& InMapId)
{
	UWorld* World = GetWorld();
	if (!World) { return; }

	// 기존 블록아웃을 재사용하고, 없으면 원점에 새로 만듭니다.
	AFPGMapBlockout* Blockout = nullptr;
	for (TFPGActorIterator<AFPGMapBlockout> It(World); It; ++It) { Blockout = *It; break; }
	if (!Blockout)
	{
		// 기본 맵(서울)을 먼저 지었다가 버리지 않도록 — 맵이 커져 몇 초씩 걸립니다 (D-69)
		Blockout = World->SpawnActorDeferred<AFPGMapBlockout>(AFPGMapBlockout::StaticClass(), FTransform::Identity);
		if (Blockout)
		{
			Blockout->SetMapId(FName(*InMapId));
			Blockout->bDeferBuild = true;
			Blockout->FinishSpawning(FTransform::Identity);
			Blockout->bDeferBuild = false;
		}
	}
	if (!Blockout) { return; }

	Blockout->SetMapId(FName(*InMapId));
	if (!Blockout->Build())
	{
		UE_LOG(LogTemp, Error, TEXT("FPG: 맵 '%s' 를 세우지 못했습니다. DT_MapLayout 과 로그를 확인하십시오."), *InMapId);
		return;
	}
	LoadedMapId = InMapId;

	// 시험용 도심 배경은 새 맵과 겹치므로 숨깁니다.
	for (TFPGActorIterator<AFPGCityBlockGenerator> It(World); It; ++It)
	{
		It->SetActorHiddenInGame(true);
		It->SetActorEnableCollision(false);
	}

	FVector Loc;
	FRotator Rot;
	if (Blockout->GetStartTransform(Loc, Rot))
	{
		SpawnLocation = Loc;
		SpawnRotation = FRotator(0.f, Rot.Yaw, 0.f);
		FPGResetAircraft();
#if !UE_BUILD_SHIPPING
		// 원래 PlayerStart 기준의 "너무 낮음" 경고는 이제 해당되지 않습니다.
		if (GEngine) { GEngine->RemoveOnScreenDebugMessage(7778); }
#endif
	}

	UE_LOG(LogTemp, Log, TEXT("FPG: 맵 '%s' 블록아웃 로드 — 인스턴스 %d개"), *InMapId, Blockout->GetInstanceCount());
}

void AFPGAircraftPawn::TakeShot(const FString& Suffix, bool bShowUI)
{
	const FString Name = FString::Printf(TEXT("FPG_%s_%s.png"), *LoadedMapId, *Suffix);
	const FString Path = FPaths::Combine(FPaths::ScreenShotDir(), Name);
	FScreenshotRequest::RequestScreenshot(Path, bShowUI, /*bAddFilenameSuffix=*/false);
	UE_LOG(LogTemp, Display, TEXT("FPGAutoShot: %s"), *Path);
}

void AFPGAircraftPawn::StartAutoShotSequence()
{
	UWorld* World = GetWorld();
	if (!World) { return; }

	AFPGMapBlockout* Blockout = nullptr;
	for (TFPGActorIterator<AFPGMapBlockout> It(World); It; ++It) { Blockout = *It; break; }
	TWeakObjectPtr<AFPGMapBlockout> WeakBlockout = Blockout;

	auto SetCamera = [this, WeakBlockout](bool bTopDown)
	{
		APlayerController* PC = Cast<APlayerController>(GetController());
		AFPGMapBlockout* B = WeakBlockout.Get();
		if (!PC || !B) { return; }

		const FVector Center = B->GetMapCenter();
		const FVector2D Half = B->GetMapHalfExtent();
		FVector Loc;
		FRotator Rot;
		if (bTopDown)
		{
			// 수직 전경 — 화면 위 = 북(+X). 가로 FOV 90 이면 가로로는 Half.Y, 세로로는
			// 화면 비율만큼 좁아지므로 Half.X / (세로/가로) 를 함께 만족하는 높이로 올립니다.
			double Aspect = 16.0 / 9.0;
			if (GEngine && GEngine->GameViewport)
			{
				FVector2D ViewSize;
				GEngine->GameViewport->GetViewportSize(ViewSize);
				if (ViewSize.Y > 0.0) { Aspect = ViewSize.X / ViewSize.Y; }
			}
			Loc = Center + FVector(0.0, 0.0, FMath::Max(Half.Y, Half.X * Aspect) * 1.05);
			Rot = FRotator(-89.9, 0.0, 0.0);
		}
		else
		{
			// 사선 전경 — 시작 지점 뒤 상공에서 맵 중심을 내려다봄.
			const FVector Start = SpawnLocation;
			const FVector ToCenter = (Center - Start).GetSafeNormal2D();
			Loc = Start - ToCenter * 2500.0 * 100.0 + FVector(0, 0, 1800.0 * 100.0);
			Rot = (Center - Loc).Rotation();
		}

		ACameraActor* Cam = GetWorld()->SpawnActor<ACameraActor>(Loc, Rot);
		if (Cam)
		{
			Cam->GetCameraComponent()->SetFieldOfView(90.f);
			PC->SetViewTarget(Cam);
		}
	};

	FTimerManager& Timers = World->GetTimerManager();
	auto At = [this, &Timers](float Seconds, TFunction<void()> Fn)
	{
		FTimerHandle Handle;
		Timers.SetTimer(Handle, FTimerDelegate::CreateWeakLambda(this, MoveTemp(Fn)), Seconds, false);
	};

	// 셰이더·스트리밍이 자리 잡을 시간을 줍니다.
	At(5.f,  [this]()            { TakeShot(TEXT("1_pilot"), true); });
	At(6.f,  [SetCamera]()       { SetCamera(false); });
	At(8.f,  [this]()            { TakeShot(TEXT("2_oblique"), false); });
	At(9.f,  [SetCamera]()       { SetCamera(true); });
	At(11.f, [this]()            { TakeShot(TEXT("3_top"), false); });
	// 구름 위 플랫폼 근접 (2026-12-03) — 첫 POI 를 비스듬히 위에서
	At(12.f, [this, WeakBlockout]()
	{
		APlayerController* PC = Cast<APlayerController>(GetController());
		AFPGMapBlockout* B = WeakBlockout.Get();
		if (!PC || !B) { return; }
		TArray<AFPGMapBlockout::FPoiInfo> Pois;
		B->GetPois(Pois);
		if (Pois.Num() == 0) { return; }
		const FVector Target = Pois[0].Center - FVector(0, 0, Pois[0].Radius * 0.35);
		const FVector Loc = Target + FVector(-Pois[0].Radius * 2.4, -Pois[0].Radius * 1.5, Pois[0].Radius * 0.55);
		if (ACameraActor* Cam = GetWorld()->SpawnActor<ACameraActor>(Loc, (Target - Loc).Rotation()))
		{
			Cam->GetCameraComponent()->SetFieldOfView(70.f);
			PC->SetViewTarget(Cam);
		}
	});
	At(14.f, [this]()            { TakeShot(TEXT("4_poi"), false); });
	// 도시 근접 (2026-12-03) — 건물 질감을 볼 수 있게 낮게 (가장 높은 건물 높이쯤)
	At(15.f, [this, WeakBlockout]()
	{
		APlayerController* PC = Cast<APlayerController>(GetController());
		AFPGMapBlockout* B = WeakBlockout.Get();
		if (!PC || !B) { return; }
		// 우주 맵(D-36)은 땅이 없으니 소행성대 고도(약 2 km)에서 — 5_city = 소행성대 전경
		const FVector Center = B->GetMapCenter() + FVector(0, 0, B->IsSpaceMap() ? 2000.0 * 100.0 : 0.0);
		const FVector Dir = (Center - SpawnLocation).GetSafeNormal2D();
		const FVector Target = Center + FVector(0, 0, 120.0 * 100.0);
		const FVector Loc = Center - Dir * 1800.0 * 100.0 + FVector(0, 0, 320.0 * 100.0);
		if (ACameraActor* Cam = GetWorld()->SpawnActor<ACameraActor>(Loc, (Target - Loc).Rotation()))
		{
			Cam->GetCameraComponent()->SetFieldOfView(70.f);
			PC->SetViewTarget(Cam);
		}
	});
	At(17.f, [this]()            { TakeShot(TEXT("5_city"), false); });
	// 건물 근접 (2026-12-03, D-24) — 창·발코니가 보이는 거리
	At(18.f, [this, WeakBlockout]()
	{
		APlayerController* PC = Cast<APlayerController>(GetController());
		AFPGMapBlockout* B = WeakBlockout.Get();
		if (!PC || !B) { return; }
		// 우주 맵(D-36): 6_street = 소행성 근접
		const FVector Center = B->GetMapCenter() + FVector(0, 0, B->IsSpaceMap() ? 2000.0 * 100.0 : 0.0);
		const FVector Dir = (Center - SpawnLocation).GetSafeNormal2D();
		const FVector Side = FVector(-Dir.Y, Dir.X, 0.0);
		const FVector Target = Center - Dir * 900.0 * 100.0 + Side * 250.0 * 100.0 + FVector(0, 0, 30.0 * 100.0);
		const FVector Loc = Target - Dir * 450.0 * 100.0 + FVector(0, 0, 110.0 * 100.0);
		if (ACameraActor* Cam = GetWorld()->SpawnActor<ACameraActor>(Loc, (Target - Loc).Rotation()))
		{
			Cam->GetCameraComponent()->SetFieldOfView(60.f);
			PC->SetViewTarget(Cam);
		}
	});
	At(20.f, [this]()            { TakeShot(TEXT("6_street"), false); });
	// 랜드마크 근접 (D-26) — 실제 사진과 비교할 수 있게, 맵마다 최대 4 개
	for (int32 i = 0; i < 4; ++i)
	{
		At(21.f + i * 2.f, [this, WeakBlockout, i]()
		{
			APlayerController* PC = Cast<APlayerController>(GetController());
			AFPGMapBlockout* B = WeakBlockout.Get();
			if (!PC || !B || !B->GetLandmarkSpots().IsValidIndex(i)) { return; }
			const TPair<FVector, double>& Spot = B->GetLandmarkSpots()[i];
			const double H = FMath::Max(Spot.Value, 60.0 * 100.0);
			const FVector Dir = (Spot.Key - SpawnLocation).GetSafeNormal2D();
			const FVector Side(-Dir.Y, Dir.X, 0.0);
			const FVector Target = Spot.Key + FVector(0, 0, H * 0.45);
			const FVector Loc = Spot.Key - (Dir * 0.8 + Side * 0.6).GetSafeNormal() * FMath::Max(H * 1.15, 260.0 * 100.0) + FVector(0, 0, H * 0.55);
			if (ACameraActor* Cam = GetWorld()->SpawnActor<ACameraActor>(Loc, (Target - Loc).Rotation()))
			{
				Cam->GetCameraComponent()->SetFieldOfView(55.f);
				PC->SetViewTarget(Cam);
			}
		});
		At(22.f + i * 2.f, [this, WeakBlockout, i]()
		{
			AFPGMapBlockout* B = WeakBlockout.Get();
			if (B && B->GetLandmarkSpots().IsValidIndex(i)) { TakeShot(FString::Printf(TEXT("7_landmark%d"), i + 1), false); }
		});
	}
	// 우주 맵 (D-36) — 하늘 두 컷: 성운 쪽 · 항성 쪽 (소행성대 고도에서)
	float ExitAt = 30.f;
	if (Blockout && Blockout->IsSpaceMap())
	{
		auto Sky = [this, WeakBlockout](double Yaw, double Pitch)
		{
			APlayerController* PC = Cast<APlayerController>(GetController());
			AFPGMapBlockout* B = WeakBlockout.Get();
			if (!PC || !B) { return; }
			const FVector Loc = B->GetMapCenter() + FVector(0, 0, 4800.0 * 100.0);   // 소행성대(1.4~3 km) 위
			if (ACameraActor* Cam = GetWorld()->SpawnActor<ACameraActor>(Loc, FRotator(Pitch, Yaw, 0.0)))
			{
				Cam->GetCameraComponent()->SetFieldOfView(80.f);
				PC->SetViewTarget(Cam);
			}
		};
		At(30.f, [Sky]() { Sky(215.0, 6.0); });
		At(32.f, [this]() { TakeShot(TEXT("8_nebula"), false); });
		At(33.f, [this, Sky, WeakBlockout]()
		{
			// 항성 쪽 — 맵 분위기의 태양 방향 반대 (항성 원반이 화면 왼쪽 위에 오도록 조금 비껴서)
			FRotator ToSun(10.0, 340.0, 0.0);
			if (AFPGMapBlockout* B = WeakBlockout.Get()) { ToSun = (-B->GetSunRotation().Vector()).Rotation(); }
			Sky(ToSun.Yaw + 8.0, ToSun.Pitch - 8.0);
		});
		At(35.f, [this]() { TakeShot(TEXT("9_star"), false); });
		ExitAt = 36.f;
	}
	At(ExitAt, []()              { FPlatformMisc::RequestExit(false, TEXT("FPGAutoShot")); });
}

void AFPGAircraftPawn::StartPaintShotSequence()
{
	UWorld* World = GetWorld();
	if (!World) { return; }
	FTimerManager& Timers = World->GetTimerManager();
	auto At = [this, &Timers](float Seconds, TFunction<void()> Fn)
	{
		FTimerHandle Handle;
		Timers.SetTimer(Handle, FTimerDelegate::CreateWeakLambda(this, MoveTemp(Fn)), Seconds, false);
	};
	// 기체에 붙인 카메라 — 날아가도 같은 구도. Dir = 기체 기준 카메라 방향(앞 +X, 오른쪽 +Y, 위 +Z).
	auto View = [this](const FVector& Dir, float Fov, double AimX = 0.0, double Dist = 2.2)
	{
		APlayerController* PC = Cast<APlayerController>(GetController());
		if (!PC) { return; }
		// 기체 메시만 (이름표·비행운·방패 등은 제외)
		FBox Box(ForceInit);
		for (const UStaticMeshComponent* Part : BodyParts)
		{
			if (Part && Part->IsVisible()) { Box += Part->Bounds.GetBox(); }
		}
		const double Radius = Box.IsValid ? Box.GetExtent().Size() : 1500.0;
		const FVector Center = Box.IsValid ? Box.GetCenter() : GetActorLocation();
		// 기체 모양(Hull)은 액터와 따로 기울므로 그 변환을 기준으로 — 날아가며 굴러도 같은 구도
		USceneComponent* Frame = (BodyParts.Num() > 0 && BodyParts[0] && BodyParts[0]->GetAttachParent()) ? BodyParts[0]->GetAttachParent() : GetRootComponent();
		const FVector Target = Center + Frame->GetComponentTransform().TransformVectorNoScale(FVector(AimX, 0.0, 0.0)) * Radius;
		const FVector Loc = Target + Frame->GetComponentTransform().TransformVectorNoScale(Dir.GetSafeNormal()) * Radius * Dist;
		if (ACameraActor* Cam = GetWorld()->SpawnActor<ACameraActor>(Loc, (Target - Loc).Rotation()))
		{
			Cam->GetCameraComponent()->SetFieldOfView(Fov);
			Cam->GetCameraComponent()->bConstrainAspectRatio = false;
			Cam->AttachToComponent(Frame, FAttachmentTransformRules::KeepWorldTransform);
			PC->SetViewTarget(Cam);
		}
	};
	const FVector Front34(0.9, 0.8, 0.45);
	const FVector Top(-0.25, 0.15, 1.0);
	// 엔진 화염 확인 (D-39) — `-FPGExhaustShot`: 공회전 → 최대 출력 → 애프터버너를 뒤 3/4 · 옆에서 찍고 종료
	if (FParse::Param(FCommandLine::Get(), TEXT("FPGExhaustShot")))
	{
		const FVector Rear34(-0.9, 0.7, 0.35), Side(-0.3, 1.0, 0.12);
		const float Modes[] = { 0.f, 1.f, 2.f };
		const TCHAR* Names[] = { TEXT("exhaust_1_idle"), TEXT("exhaust_2_full"), TEXT("exhaust_3_afterburner") };
		float T = 4.f;
		for (int32 i = 0; i < 3; ++i)
		{
			const float Mode = Modes[i];
			const FString Name = Names[i];
			At(T, [this, Mode]() { ExhaustPreview = Mode; });
			At(T + 0.5f, [View, Rear34]() { View(Rear34, 40.f, -0.35, 2.0); });
			At(T + 2.0f, [this, Name]() { TakeShot(Name + TEXT("_rear"), false); });
			At(T + 2.5f, [View, Side]() { View(Side, 40.f, -0.6, 1.9); });
			At(T + 4.0f, [this, Name]() { TakeShot(Name + TEXT("_side"), false); });
			T += 4.5f;
		}
		At(T + 1.f, []() { FPlatformMisc::RequestExit(false, TEXT("FPGExhaustShot")); });
		return;
	}
	// 단계마다: 상태 바꾸기 → 앞 3/4 → 위
	struct FStep { const TCHAR* Name; TFunction<void()> Apply; };
	TArray<FStep> Steps;
	Steps.Add({ TEXT("paint_1_default"), [this]() { FPGSetPaint(TEXT("DEFAULT")); } });
	Steps.Add({ TEXT("paint_2_desert"),  [this]() { FPGSetPaint(TEXT("DESERT")); } });
	Steps.Add({ TEXT("paint_3_team0"),   [this]() { FPGSetTeam(0); } });
	Steps.Add({ TEXT("paint_4_emblem"),  [this]() { FPGSetEmblem(TEXT("SQ_HAWK")); } });
	float T = 4.f;
	for (FStep& S : Steps)
	{
		const FString Name = S.Name;
		At(T, MoveTemp(S.Apply));
		At(T + 0.5f, [View, Front34]() { View(Front34, 40.f); });
		At(T + 2.0f, [this, Name]() { TakeShot(Name + TEXT("_front"), false); });
		At(T + 2.5f, [View, Top]() { View(Top, 40.f); });
		At(T + 4.0f, [this, Name]() { TakeShot(Name + TEXT("_top"), false); });
		T += 4.5f;
	}
	// 엠블럼 확인용 — 꼬리날개 양쪽 옆모습
	const FVector SideR(-0.2, 1.0, 0.15), SideL(-0.2, -1.0, 0.15);
	At(T, [View, SideR]() { View(SideR, 30.f, -0.45, 1.3); });
	At(T + 1.5f, [this]() { TakeShot(TEXT("paint_5_side_right"), false); });
	At(T + 2.0f, [View, SideL]() { View(SideL, 30.f, -0.45, 1.3); });
	At(T + 3.5f, [this]() { TakeShot(TEXT("paint_6_side_left"), false); });
	T += 4.f;
	At(T + 1.f, []() { FPlatformMisc::RequestExit(false, TEXT("FPGPaintShot")); });
}

void AFPGAircraftPawn::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (DeltaSeconds <= 0.f)
	{
		return;
	}

	SimTime += DeltaSeconds;
	UpdateExhaust(DeltaSeconds);   // 화면 효과만 — 시뮬레이션과 무관 (D-39)
	UpdateCameraFx(DeltaSeconds);  // 조준경 줌 · 흔들림 (D-54)
	TickViewMode();                // 시점 전환 — 화면 표시만 (D-57)

	// ── 1. 입력 수집 ─────────────────────────────────────────
	FFPGMove Move;
	Move.ClientTimestamp = SimTime;
	Move.DeltaTime = DeltaSeconds;

	if (BotPilot && BotPilot->IsEnabled())
	{
		// 봇·자동 조종 — 사람과 같은 입력 플래그를 만들어 넣습니다.
		Move.InputFlags = BotPilot->ComputeFlags(DeltaSeconds);
	}
	else if (const APlayerController* PC = Cast<APlayerController>(GetController()))
	{
		Move.InputFlags = UFPGInputHandler::BuildInputFlags(*PC, KeyBindings);
		// 지도에서 골라 추적 비행 (D-72) — 켜져 있으면 조향 플래그로 바꿔 넣고, 조종 키를 새로 누르면 풀립니다.
		if (FlightGuide) { FlightGuide->ApplyToFlags(Move.InputFlags, DeltaSeconds); }
	}

	// 격추된 기체는 아무것도 하지 않습니다 (부활은 매치 진행자가).
	if (Health && Health->IsDead())
	{
		if (Loadout) { Loadout->SetAiming(false); }
		return;
	}

	LastInputFlags = Move.InputFlags;

	// 경기 전 카운트다운 — 제자리 대기 (UFPGMatchFlowSubsystem). 상태 표시만 갱신합니다.
	// 줌은 놓습니다 — 여기서 돌아가면 우클릭을 떼도 읽지 못해 줌이 남습니다.
	if (bPreMatchHold)
	{
		if (Loadout) { Loadout->SetAiming(false); }
		UpdateStatusVisuals();
		return;
	}

	TickItems(Move.InputFlags, DeltaSeconds);
	UpdateStatusVisuals();

	// ── 2. 시뮬레이션 ────────────────────────────────────────
	// M3에서는 이 사이에 "PendingMoves에 보관 + 서버로 전송"이 들어갑니다.
	// SimulateMove() 자체는 그대로 둡니다. (docs/16 §16.5)
	if (bFrozen)
	{
		return;
	}
	Movement->SimulateMove(Move, DeltaSeconds);

	// ── 3. 결과를 액터에 반영 ────────────────────────────────
	// 충돌은 순수 함수 밖, 즉 여기서 처리합니다.
	const FFPGMoveState Simulated = Movement->GetStateSnapshot();

	FHitResult Hit;
	SetActorLocationAndRotation(Simulated.Location, Simulated.Rotation, /*bSweep=*/true, &Hit);

	if (Hit.bBlockingHit)
	{
		// 스윕이 막히면 액터는 충돌 지점에 멈추는데 시뮬레이션은 그걸 모릅니다.
		// 그대로 두면 둘이 계속 벌어져 다음 프레임부터 지형을 뚫고 갑니다.
		// 실제 위치를 시뮬레이션에 되먹여 둘을 다시 붙입니다.
		FFPGMoveState Corrected = Simulated;
		Corrected.Location = GetActorLocation();
		Movement->SetStateSnapshot(Corrected);

		// docs/02 §2.4 정적 지형 충돌. 🔴 P3 — 데미지는 서버만 판정합니다.
		//
		// ⚠️ 매 프레임 계속 닿아 있으면 프레임마다 60씩 깎여 즉사합니다.
		//    무적 시간·넉백은 아직 없으므로, 충돌이 실제로 켜지는 시점
		//    (FPGCityBlockGenerator.bEnableCollision)에 반드시 함께 넣어야 합니다.
		//    지금은 도시 충돌이 기본 꺼짐이라 드러나지 않을 뿐입니다.
		if (HasAuthority() && Health && !Health->IsDead())
		{
			Health->ApplyDamage(Health->GetTuning().TerrainCollisionDamage, Hit.GetActor());
		}

		// 화면에 바로 표시합니다. "W를 눌러도 전진하지 않는다"류의 증상은
		// 원인이 충돌인지 입력인지 로그를 뒤지지 않고는 구분하기 어렵습니다.
		// 스폰 지점이 건물 속에 파묻히면 매 프레임 여기 걸리므로 즉시 드러납니다.
#if !UE_BUILD_SHIPPING
		if (GEngine)
		{
			GEngine->AddOnScreenDebugMessage(
				/*Key=*/ 7777, /*TimeToDisplay=*/ 0.f, FColor::Red,
				FString::Printf(TEXT("FPG: 충돌로 막힘 — %s"), *GetNameSafe(Hit.GetActor())));
		}
#endif

	}
}

void AFPGAircraftPawn::FPGResetAircraft()
{
	SetActorLocationAndRotation(SpawnLocation, SpawnRotation, /*bSweep=*/false);

	if (Health)
	{
		Health->ResetToFull();   // 무적 시계도 함께 재설정됩니다
	}
	if (Movement)
	{
		Movement->SetModifiers(FFPGFlightModifiers());   // 손상 배율 해제
		Movement->ResetToCruise(SpawnLocation, SpawnRotation.Quaternion());
	}

	UE_LOG(LogTemp, Log, TEXT("FPG: 기체를 스폰 지점으로 되돌렸습니다."));
}

void AFPGAircraftPawn::HandleDamageStateChanged(EDamageState NewState)
{
	// docs/02 §2.5 — 손상 60~31: 최고 속도 −10% / 심각 30~1: −25%, 선회율 −15%.
	//
	// Movement의 원본 Params는 건드리지 않고 배율만 갈아끼웁니다.
	// 정비소 POI에서 회복하면 배율이 1로 돌아가며 원래 성능이 정확히 복구됩니다.
	if (Movement && Health)
	{
		Movement->SetModifiers(Health->GetFlightModifiers());
	}
}

void AFPGAircraftPawn::HandleDeath(AActor* Killer)
{
	// 시뮬레이션을 멈춥니다. Step()이 Destroyed 상태에서 즉시 반환하므로
	// 기체는 마지막 위치에 정지합니다.
	if (Movement)
	{
		FFPGMoveState Dead = Movement->GetStateSnapshot();
		Dead.State = EFlightState::Destroyed;
		Movement->SetStateSnapshot(Dead);
	}

	// TODO(M1): docs/02 §2.5 — 스핀 → 폭발 → 파일럿 이젝션 연출.
	//           부활·기록 종료 판정은 GameMode의 몫입니다 (docs/16 §16.4).
	//           SingleEnduranceGameMode를 만들 때 OnDeath를 거기에 연결하십시오.
}

// ─────────────────────────────────────────────────────────────
// 아이템 · 봇 (docs/06 §6.9)
// ─────────────────────────────────────────────────────────────

void AFPGAircraftPawn::ConfigureAsBot(const FString& InName, const FLinearColor& InColor)
{
	bIsBot = true;
	AutoPossessPlayer = EAutoReceiveInput::Disabled;
	AutoPossessAI = EAutoPossessAI::Disabled;
	Tags.Insert(FName(*InName), 0);


	// 이름표 — 멀리서도 누군지 알 수 있게 (ASCII: 기본 폰트에 한글 없음)
	NameTag = NewObject<UTextRenderComponent>(this);
	NameTag->SetupAttachment(GetRootComponent());
	NameTag->SetUsingAbsoluteRotation(true);
	NameTag->SetHorizontalAlignment(EHTA_Center);
	NameTag->SetOwnerNoSee(true);   // 따라가며 보는 기체(관전 포함)의 이름은 화면 위쪽을 가리므로 숨김
	NameTag->SetWorldSize(900.f);
	NameTagBase = InName;
	NameTagColor = InColor;
	NameTag->RegisterComponent();
	AddInstanceComponent(NameTag);
	RefreshNameTag();
}

void AFPGAircraftPawn::RefreshNameTag()
{
	if (!NameTag) { return; }
	const UFPGDataRegistry* Reg = GetGameInstance() ? GetGameInstance()->GetSubsystem<UFPGDataRegistry>() : nullptr;
	const FLinearColor Color = (TeamIndex >= 0 && Reg) ? Reg->GetTeamColor(TeamIndex) : NameTagColor;
	NameTag->SetTextRenderColor(Color.ToFColor(true));
	NameTag->SetText(FText::FromString(SquadronTag.IsEmpty() ? NameTagBase : FString::Printf(TEXT("[%s] %s"), *SquadronTag, *NameTagBase)));
}

void AFPGAircraftPawn::SetInsignia(const FString& InEmblemCode, int32 InTeamIndex, const FString& InTag)
{
	FFPGEmblem Parsed;
	EmblemCode = FFPGEmblem::FromCode(InEmblemCode, Parsed) ? Parsed.ToCode() : FString();
	TeamIndex = FMath::Clamp(InTeamIndex, -1, 4);   // DT_Team 최대 5팀 (docs/04)
	SquadronTag = InTag.Left(5);
	if (BodyParts.Num() > 0) { BuildBody(AircraftId); }
	RefreshNameTag();
}

void AFPGAircraftPawn::FPGSetTeam(int32 InTeamIndex)
{
	SetTeam(InTeamIndex);
}

void AFPGAircraftPawn::FPGSetEmblem(const FString& CodeOrPreset)
{
	const UFPGDataRegistry* Reg = GetGameInstance() ? GetGameInstance()->GetSubsystem<UFPGDataRegistry>() : nullptr;
	if (CodeOrPreset.Equals(TEXT("none"), ESearchCase::IgnoreCase)) { SetInsignia(FString(), TeamIndex, FString()); return; }
	if (const FFPGSquadronPresetRow* Row = Reg ? Reg->FindSquadronPreset(FName(*CodeOrPreset.ToUpper())) : nullptr)
	{
		SetInsignia(FPGEmblem::FromPreset(FName(*CodeOrPreset.ToUpper()), Reg).ToCode(), TeamIndex, Row->Tag);
		return;
	}
	SetInsignia(CodeOrPreset, TeamIndex, SquadronTag);
}

void AFPGAircraftPawn::SetPaint(FName InPaintId)
{
	const UFPGDataRegistry* Reg = GetGameInstance() ? GetGameInstance()->GetSubsystem<UFPGDataRegistry>() : nullptr;
	PaintId = (Reg && Reg->FindPaint(InPaintId)) ? InPaintId : FName(TEXT("PAINT_DEFAULT"));
	if (BodyParts.Num() > 0) { BuildBody(AircraftId); }
}

void AFPGAircraftPawn::FPGSetPaint(const FString& Id)
{
	const FString Full = Id.StartsWith(TEXT("PAINT_"), ESearchCase::IgnoreCase) ? Id : TEXT("PAINT_") + Id;
	SetPaint(FName(*Full.ToUpper()));
}

bool AFPGAircraftPawn::IsAutoPiloted() const
{
	return bIsBot || (BotPilot && BotPilot->IsEnabled());
}

void AFPGAircraftPawn::SetAutopilot(bool bOn)
{
	if (BotPilot) { BotPilot->SetEnabled(bOn); }
}

void AFPGAircraftPawn::TickItems(uint8& InOutFlags, float DeltaSeconds)
{
	if (!Loadout) { return; }

	// EMP 봉인 — 부스트 불가 (docs/06 A5)
	if (Loadout->IsSealed())
	{
		InOutFlags &= ~static_cast<uint8>(EFPGInputFlags::Boost);
	}

	// 비행 배율 = 손상 배율 × 아이템 버프 (니트로·윈드)
	if (Movement && Health)
	{
		FFPGFlightModifiers Mods = Health->GetFlightModifiers();
		const FFPGFlightModifiers Buff = Loadout->GetBuffModifiers();
		Mods.MaxSpeedMult *= Buff.MaxSpeedMult;
		Mods.TurnRateMult *= Buff.TurnRateMult;
		Mods.AccelMult *= Buff.AccelMult;
		Movement->SetModifiers(Mods);
	}

	if (!HasAuthority()) { return; }

	// 사람 입력: 발사(LMB) · 순환(Q) · 무기점 구매(1~4)
	const bool bFire = (InOutFlags & static_cast<uint8>(EFPGInputFlags::Fire)) != 0;
	if (!(BotPilot && BotPilot->IsEnabled()))
	{
		Loadout->HandleFireInput(bFire, bFire && !bPrevFire);
		if (APlayerController* PC = Cast<APlayerController>(GetController()))
		{
			// 조준경 (docs/03 C-5, D-54) — 비행 중 우클릭(패드 R3) 누르고 있기. 지도(M)가 열려 있으면 우클릭은 핑.
			const AFPGHUD* Hud = Cast<AFPGHUD>(PC->GetHUD());
			const bool bMapOpen = Hud && Hud->IsFullMapOpen();
			Loadout->SetAiming(bDevForceAim || (!bMapOpen && (PC->IsInputKeyDown(EKeys::RightMouseButton) || PC->IsInputKeyDown(EKeys::Gamepad_RightThumbstick))));
			if (PC->WasInputKeyJustPressed(KeyBindings.CycleItem) || PC->WasInputKeyJustPressed(EKeys::Gamepad_FaceButton_Top))
			{
				Loadout->CycleSelected();
			}
			// 기체 랜덤박스 제안 수락 (07 §7.8)
			if (PC->WasInputKeyJustPressed(EKeys::F) || PC->WasInputKeyJustPressed(EKeys::Gamepad_FaceButton_Left)) { AcceptAircraftOffer(); }
			// 드론 운용기 (D-76) — X 명령 순환(호위 → 공격 → 정찰), Z 한 기 자폭 돌입, C 드론 카메라(D-77)
			if (DroneCarrier && DroneCarrier->IsCarrier())
			{
				if (PC->WasInputKeyJustPressed(KeyBindings.DroneMode)) { DroneCarrier->CycleMode(); }
				if (PC->WasInputKeyJustPressed(KeyBindings.DroneCam))
				{
					if (AFPGDroneCam* Cam = AFPGDroneCam::GetOrSpawn(GetWorld())) { Cam->Cycle(DroneCarrier); }
				}
				if (PC->WasInputKeyJustPressed(KeyBindings.DroneStrike))
				{
					// 카메라로 보던 드론이 준비돼 있으면 그 드론이 돌입, 카메라는 돌입한 드론을 따라감
					AFPGDroneCam* Cam = AFPGDroneCam::Get(GetWorld());
					const bool bCam = Cam && Cam->IsShowing() && Cam->GetCarrier() == DroneCarrier;
					if (DroneCarrier->Strike(nullptr, bCam ? Cam->GetDrone() : nullptr) && bCam)
					{
						Cam->Follow(DroneCarrier, DroneCarrier->GetLastStrikeDrone());
					}
				}
			}
			const FKey BuyKeys[] = { EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four };
			for (int32 i = 0; i < 4; ++i)
			{
				if (PC->WasInputKeyJustPressed(BuyKeys[i]))
				{
					if (AFPGPickupField* Field = AFPGPickupField::Get(GetWorld())) { Field->RequestPurchase(this, i); }
				}
			}
		}
	}
	bPrevFire = bFire;
}

void AFPGAircraftPawn::UpdateStatusVisuals()
{
	if (ShieldBubble && Health)
	{
		ShieldBubble->SetHiddenInGame(!Health->IsShielded());
	}
	if (NameTag)
	{
		// 보는 카메라 쪽으로 — 방향을 고정하면 반대편에서 거울 글자로 보입니다
		const APlayerController* Viewer = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
		const float ViewYaw = (Viewer && Viewer->PlayerCameraManager) ? Viewer->PlayerCameraManager->GetCameraRotation().Yaw : 0.f;
		NameTag->SetWorldLocationAndRotation(GetActorLocation() + FVector(0, 0, 1800.f), FRotator(0.f, ViewYaw + 180.f, 0.f));
	}
}

void AFPGAircraftPawn::ApplySpin(float YawDeg)
{
	if (!Movement || !HasAuthority()) { return; }
	FFPGMoveState S = Movement->GetStateSnapshot();
	FRotator R = S.Rotation.Rotator();
	R.Yaw += YawDeg;
	R.Roll = FMath::Clamp(R.Roll + YawDeg, -75.f, 75.f);
	S.Rotation = R.Quaternion();
	S.Velocity = S.Rotation.GetForwardVector() * S.Velocity.Size();
	Movement->SetStateSnapshot(S);
}

void AFPGAircraftPawn::ScaleSpeed(float Mult)
{
	if (!Movement || !HasAuthority()) { return; }
	FFPGMoveState S = Movement->GetStateSnapshot();
	S.Velocity *= Mult;
	Movement->SetStateSnapshot(S);
}

void AFPGAircraftPawn::ResetBoostCooldown()
{
	if (!Movement || !HasAuthority()) { return; }
	FFPGMoveState S = Movement->GetStateSnapshot();
	S.BoostCooldownRemaining = 0.f;
	Movement->SetStateSnapshot(S);
}

void AFPGAircraftPawn::TeleportAircraft(const FVector& Location, const FRotator& Rotation)
{
	if (!Movement || !HasAuthority()) { return; }
	FFPGMoveState S = Movement->GetStateSnapshot();
	S.Location = Location;
	S.Rotation = Rotation.Quaternion();
	S.Velocity = S.Rotation.GetForwardVector() * S.Velocity.Size();
	Movement->SetStateSnapshot(S);
	SetActorLocationAndRotation(Location, Rotation, /*bSweep=*/false);
}

void AFPGAircraftPawn::SetNameTagVisible(bool bVisible)
{
	if (NameTag && NameTag->IsVisible() != bVisible) { NameTag->SetVisibility(bVisible); }
}

void AFPGAircraftPawn::RespawnAt(const FVector& Location, const FRotator& Rotation)
{
	SpawnLocation = Location;
	SpawnRotation = FRotator(0.f, Rotation.Yaw, 0.f);
	SetActorHiddenInGame(false);
	SetActorEnableCollision(true);
	FPGResetAircraft();
	if (Loadout) { Loadout->ResetForRespawn(); }
	if (BotPilot) { BotPilot->ResetForRespawn(); }
	if (FlightGuide) { FlightGuide->Cancel(FString()); }
	if (DroneCarrier) { DroneCarrier->ResetForRespawn(); }
}

void AFPGAircraftPawn::FPGStartMatch(int32 Bots)
{
	UWorld* World = GetWorld();
	if (!World || !HasAuthority() || AFPGMatchDirector::Get(World)) { return; }
	bool bHasMap = false;
	for (TFPGActorIterator<AFPGMapBlockout> It(World); It; ++It) { bHasMap = true; break; }
	if (!bHasMap) { FPGLoadMap(TEXT("MAP_SHANGHAI")); }

	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	if (AFPGMatchDirector* D = World->SpawnActor<AFPGMatchDirector>(FVector::ZeroVector, FRotator::ZeroRotator, P))
	{
		D->StartMatch(this, Bots > 0 ? Bots : 3, 0.f, /*bTest=*/false, /*bRunLab=*/false);
	}
}

void AFPGAircraftPawn::BuildBody(FName ForAircraft)
{
	for (UStaticMeshComponent* C : BodyParts) { if (C) { C->DestroyComponent(); } }
	BodyParts.Reset();
	if (!Hull) { return; }

	// 절차적 곡면 기체 (FPGAircraftBody) — 디자인 캔버스 렌더와 같은 파라미터.
	// Hull 의 비균등 스케일을 물려받지 않도록 절대 스케일로 붙입니다. 충돌은 Hull 만.
	Hull->SetVisibility(false, /*bPropagateToChildren=*/false);
	const FPGAircraftBody::FShape& Sh = FPGAircraftBody::ShapeFor(ForAircraft);

	auto Attach = [&](UStaticMeshComponent* C)
	{
		C->SetupAttachment(Hull);
		C->SetUsingAbsoluteScale(true);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->RegisterComponent();
		AddInstanceComponent(C);
		BodyParts.Add(C);
	};

	UStaticMeshComponent* Body = NewObject<UStaticMeshComponent>(this);
	Body->SetStaticMesh(FPGAircraftBody::GetMesh(ForAircraft));
	using namespace FPGMaterials;
	const FLinearColor Base(FColor::FromHex(Sh.Base)), WingC(FColor::FromHex(Sh.Wing));
	// 팀전이면 강조색(꼬리·날개 끝 띠) 자리를 팀 색으로 — 고유 색 자리를 쓰므로 기체 실루엣은 그대로 (D-35)
	const UFPGDataRegistry* InsigniaReg = GetGameInstance() ? GetGameInstance()->GetSubsystem<UFPGDataRegistry>() : nullptr;
	const FLinearColor Acc = (TeamIndex >= 0 && InsigniaReg) ? InsigniaReg->GetTeamColor(TeamIndex) : FLinearColor(FColor::FromHex(Sh.Acc));
	// 가져온 Blender 모델은 슬롯 이름으로, 절차적 메시는 순서로 찾습니다
	auto Paint = [&](int32 Sec, UMaterialInterface* M)
	{
		const int32 ByName = Body->GetMaterialIndex(FName(FPGAircraftBody::SlotName(Sec)));
		Body->SetMaterial(ByName != INDEX_NONE ? ByName : Sec, M);
	};
	// 기체 도장 (D-38) — DT_Paint 색. 없으면 기체 고유 도장
	FLinearColor PaintLin = FLinearColor::Black;
	const bool bPaint = InsigniaReg && InsigniaReg->GetPaintColor(PaintId, PaintLin);
	UMaterialInterface* TexBase = FPGAircraftBody::HasTextures(ForAircraft) ? FPGMaterials::Get(EKind::AircraftTex) : nullptr;
	if (TexBase)
	{
		// 실사화 모델 — 구운 텍스처 하나를 모든 슬롯이 나눠 씁니다. 3D 뷰어 시안과 같은 식으로 색만 바꿈.
		UTexture2D* TexC = FPGAircraftBody::GetTexture(ForAircraft, TEXT("BaseColor"));
		UTexture2D* TexR = FPGAircraftBody::GetTexture(ForAircraft, TEXT("Roughness"));
		UTexture2D* TexN = FPGAircraftBody::GetTexture(ForAircraft, TEXT("Normal"));
		auto Tex = [&](int32 Sec, float Metallic, bool bOn, const FLinearColor& Target)
		{
			UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(TexBase, this);
			M->SetTextureParameterValue(TEXT("BaseColorTex"), TexC);
			M->SetTextureParameterValue(TEXT("RoughnessTex"), TexR);
			M->SetTextureParameterValue(TEXT("NormalTex"), TexN);
			M->SetScalarParameterValue(TEXT("Metallic"), Metallic);
			M->SetScalarParameterValue(TEXT("PaintOn"), bOn ? 1.f : 0.f);
			M->SetScalarParameterValue(TEXT("RefLum"), FPGAircraftBody::RefLum(FPGAircraftBody::BakedColor(ForAircraft, Sec)));
			M->SetVectorParameterValue(TEXT("PaintColor"), Target);
			M->SetVectorParameterValue(TEXT("RimColor"), FPaint::Jet().Rim);
			return M;
		};
		const FLinearColor PaintT = FPGAircraftBody::PaintTarget(PaintLin, 0.40f);
		Paint(FPGAircraftBody::SecBody, Tex(FPGAircraftBody::SecBody, 0.05f, bPaint, PaintT));
		Paint(FPGAircraftBody::SecWing, Tex(FPGAircraftBody::SecWing, 0.05f, bPaint, PaintT * 0.9f));
		Paint(FPGAircraftBody::SecAccent, Tex(FPGAircraftBody::SecAccent, 0.05f, TeamIndex >= 0, FPGAircraftBody::PaintTarget(Acc, 0.30f)));
		Paint(FPGAircraftBody::SecMetal, Tex(FPGAircraftBody::SecMetal, 0.9f, false, FLinearColor::Black));
	}
	else
	{
		Paint(FPGAircraftBody::SecBody, MakeSurface(this, bPaint ? PaintLin : Base, FPaint::Jet(), EKind::Aircraft));
		Paint(FPGAircraftBody::SecWing, MakeSurface(this, bPaint ? PaintLin * 0.9f : WingC, FPaint::Jet(), EKind::Aircraft));
		Paint(FPGAircraftBody::SecAccent, MakeSurface(this, Acc, FPaint::Jet(), EKind::Aircraft));
		Paint(FPGAircraftBody::SecMetal, MakeSurface(this, FLinearColor(0.06f, 0.06f, 0.065f), FPaint::Metal()));
	}
	Paint(FPGAircraftBody::SecCanopy, MakeSurface(this, FLinearColor(0.02f, 0.05f, 0.09f), FPaint::Canopy()));
	if (!EmblemCode.IsEmpty())
	{
		// 엠블럼 자리를 찾는 선 추적용 — 질의만, 모든 채널 무시 (게임플레이 충돌은 Hull 이 맡음)
		Body->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		Body->SetCollisionResponseToAllChannels(ECR_Ignore);
		Body->SetCanEverAffectNavigation(false);
		Body->SetupAttachment(Hull);
		Body->SetUsingAbsoluteScale(true);
		Body->RegisterComponent();
		AddInstanceComponent(Body);
		BodyParts.Add(Body);
		AttachEmblems(Body, ForAircraft);
	}
	else
	{
		Attach(Body);
	}

	UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	auto Prop = [&](UStaticMesh* Mesh, UMaterialInstanceDynamic* Mat, const FVector& Center, const FVector& SizeCm, const FRotator& Rot)
	{
		if (!Mesh || !Mat) { return; }
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
		C->SetStaticMesh(Mesh);
		C->SetMaterial(0, Mat);
		C->SetCastShadow(false);
		C->SetRelativeLocationAndRotation(Center - Rot.RotateVector(Mesh->GetBounds().Origin * (SizeCm / (Mesh->GetBounds().BoxExtent * 2.0))), Rot);
		C->SetRelativeScale3D(SizeCm / (Mesh->GetBounds().BoxExtent * 2.0));
		Attach(C);
	};

	// 엔진 화염·애프터버너 (D-39) — 출력·부스트·피격 상태에 따라 매 틱 바뀝니다 (UpdateExhaust)
	BuildExhaust(Body, ForAircraft);

	// 항법등 — 왼쪽 빨강 · 오른쪽 초록 (어느 쪽으로 기울었는지 멀리서도 읽힘)
	FVector TipL, TipR;
	FPGAircraftBody::GetWingTips(ForAircraft, TipL, TipR);
	Prop(Sphere, Make(this, EKind::Glow, FLinearColor(1.f, 0.08f, 0.05f) * 30.f), TipL, FVector(22.f), FRotator::ZeroRotator);
	Prop(Sphere, Make(this, EKind::Glow, FLinearColor(0.1f, 1.f, 0.25f) * 30.f), TipR, FVector(22.f), FRotator::ZeroRotator);

	// 새로 만든 부품에도 조종석 시점 숨김·눈높이를 다시 맞춥니다 (기체 교체 · 엠블럼 · 도장)
	ApplyViewMode();
}

// ── 시점 모드 (D-57) ─────────────────────────────────────────

void AFPGAircraftPawn::SetCockpitView(bool bOn)
{
	bCockpitView = bOn;
	ApplyViewMode();
}

void AFPGAircraftPawn::ToggleViewMode()
{
	SetCockpitView(!bCockpitView);
	// 마지막으로 고른 시점을 기억합니다 — 홈 화면 환경 설정 → 조작 과 같은 값
	if (UFPGProfileSubsystem* Profiles = UFPGProfileSubsystem::Get(this))
	{
		Profiles->GetProfile()->Settings.bCockpitView = bCockpitView;
		Profiles->Save();
	}
}

void AFPGAircraftPawn::FPGSetView(const FString& Mode)
{
	SetCockpitView(Mode.Equals(TEXT("cockpit"), ESearchCase::IgnoreCase) || Mode == TEXT("1"));
}

void AFPGAircraftPawn::TickViewMode()
{
	if (bIsBot) { return; }
	APlayerController* PC = Cast<APlayerController>(GetController());
	if (!PC || !PC->IsLocalController()) { return; }

	// 빙의 직후 한 번 — 프로필 값, 명령줄 `-FPGView=Cockpit|Chase` 가 있으면 그쪽
	if (!bViewModeLoaded)
	{
		bViewModeLoaded = true;
		bool bWant = false;
		if (const UFPGProfileSubsystem* Profiles = UFPGProfileSubsystem::Get(this))
		{
			bWant = Profiles->GetProfile()->Settings.bCockpitView;
		}
		FString ViewArg;
		if (FParse::Value(FCommandLine::Get(), TEXT("FPGView="), ViewArg))
		{
			bWant = ViewArg.Equals(TEXT("Cockpit"), ESearchCase::IgnoreCase);
		}
		SetCockpitView(bWant);
	}

	if (PC->WasInputKeyJustPressed(KeyBindings.ToggleView) || PC->WasInputKeyJustPressed(KeyBindings.PadToggleView))
	{
		ToggleViewMode();
	}

	// 격추된 동안은 추적 시점 — 내 기체가 터지는 모습이 보여야 합니다. 부활하면 조종석으로 돌아갑니다.
	const bool bWantCam = bCockpitView && !(Health && Health->IsDead());
	if (bWantCam != bCockpitCamActive) { ApplyViewMode(); }
}

void AFPGAircraftPawn::ApplyViewMode()
{
	const bool bDead = Health && Health->IsDead();
	bCockpitCamActive = bCockpitView && !bDead;

	// 조종사 눈높이 — 절차적 기체와 같은 비율(FPGAircraftBody 캐노피: 기수 쪽 x 0.36L ~ 뒤 0.06L, 높이 ~R).
	// 캐노피 앞쪽 1/3 지점, 동체 윗면보다 조금 위. 조종석에서는 내 기체를 숨기므로 정확한 기체 안쪽 위치가 아니어도 됩니다.
	if (CockpitCamera && Hull)
	{
		const FPGAircraftBody::FShape& Sh = FPGAircraftBody::ShapeFor(AircraftId);
		const FVector EyeCm(Sh.L * 0.24f * FPGAircraftBody::Scale, 0.f, Sh.R * 1.05f * FPGAircraftBody::Scale);
		// Hull 은 비균등 스케일(프로그래머 아트 원뿔) — 상대 위치가 스케일을 타므로 나눠서 넣습니다.
		const FVector HullScale = Hull->GetRelativeScale3D();
		CockpitCamera->SetRelativeLocation(FVector(EyeCm.X / FMath::Max(HullScale.X, KINDA_SMALL_NUMBER),
		                                           EyeCm.Y / FMath::Max(HullScale.Y, KINDA_SMALL_NUMBER),
		                                           EyeCm.Z / FMath::Max(HullScale.Z, KINDA_SMALL_NUMBER)));
		CockpitCamera->SetRelativeRotation(FRotator::ZeroRotator);
	}

	// 카메라 하나만 켭니다 — 시점 대상(이 폰)이 처음 찾은 활성 카메라를 씁니다.
	if (Camera) { Camera->SetActive(!bCockpitCamActive); }
	if (CockpitCamera) { CockpitCamera->SetActive(bCockpitCamActive); }

	// 내 화면에서만 내 기체를 숨깁니다(bOwnerNoSee — 이 폰을 통해 볼 때만 적용). 차폐 구는 효과 확인용이라 둡니다.
	TInlineComponentArray<UPrimitiveComponent*> Prims(this);
	for (UPrimitiveComponent* Prim : Prims)
	{
		if (Prim && Prim != ShieldBubble) { Prim->SetOwnerNoSee(bCockpitCamActive); }
	}
}

void AFPGAircraftPawn::AttachEmblems(UStaticMeshComponent* Body, FName ForAircraft)
{
	const UFPGDataRegistry* Reg = GetGameInstance() ? GetGameInstance()->GetSubsystem<UFPGDataRegistry>() : nullptr;
	FFPGEmblem Emblem;
	if (!Body || !FFPGEmblem::FromCode(EmblemCode, Emblem) || FPGEmblem::Validate(Emblem, Reg) != EFPGEmblemProblem::None) { return; }
	UStaticMesh* Mesh = FPGEmblem::GetMesh(Emblem, Reg);
	if (!Mesh)
	{
		UE_LOG(LogTemp, Log, TEXT("FPG emblem: %s 메시 없음 (%s)"), *ForAircraft.ToString(), *EmblemCode);
		return;
	}

	FLinearColor Colors[FPGEmblem::LayerCount];
	FPGEmblem::LayerColors(Emblem, Reg, Colors);
	using namespace FPGMaterials;
	UMaterialInstanceDynamic* Mats[FPGEmblem::LayerCount];
	for (int32 L = 0; L < FPGEmblem::LayerCount; ++L) { Mats[L] = MakeSurface(this, Colors[L], FPaint::Paint()); }

	FVector Spot; float SizeCm = 70.f; bool bOnWing = false;
	FPGAircraftBody::GetEmblemSpot(ForAircraft, Spot, SizeCm, bOnWing);

	// 3D 뷰어 시안과 같은 방식 — 기체 밖에서 표면 쪽으로 쏘아 맞은 점·법선에 붙입니다.
	// 꼬리날개: 좌우 바깥에서 안쪽으로 (쌍수직꼬리는 바깥 날개의 바깥면). 날개: 위에서 아래로, 좌우 각각.
	const FTransform BodyXf = Body->GetComponentTransform();
	const float Far = 4000.f;
	for (const float Side : { -1.f, 1.f })
	{
		FVector StartL, EndL, UpL;
		if (bOnWing)
		{
			StartL = FVector(Spot.X, Side * Spot.Y, Far);
			EndL = FVector(Spot.X, Side * Spot.Y, -Far);
			UpL = FVector(1.f, 0.f, 0.f);   // 엠블럼 위쪽 = 기수
		}
		else
		{
			StartL = FVector(Spot.X, Side * Far, Spot.Z);
			EndL = FVector(Spot.X, 0.f, Spot.Z);
			UpL = FVector(0.f, 0.f, 1.f);
		}
		FHitResult Hit;
		FCollisionQueryParams Q(SCENE_QUERY_STAT(FPGEmblemSpot), /*bTraceComplex=*/true);
		if (!Body->LineTraceComponent(Hit, BodyXf.TransformPosition(StartL), BodyXf.TransformPosition(EndL), Q))
		{
			UE_LOG(LogTemp, Log, TEXT("FPG emblem: %s 표면 못 찾음 (side %.0f, spot %s)"), *ForAircraft.ToString(), Side, *Spot.ToString());
			continue;   // 표면을 못 찾으면 붙이지 않습니다 (공중에 뜬 엠블럼보다 없는 편이 낫습니다)
		}
		// 법선은 쏜 쪽(기체 밖)을 향하게 — 안쪽 면에 맞아도 엠블럼이 기체 안으로 들어가지 않도록 (안전장치)
		FVector N = Hit.ImpactNormal.GetSafeNormal();
		const FVector Out = BodyXf.TransformVectorNoScale(StartL - EndL).GetSafeNormal();
		if ((N | Out) < 0.0) { N = -N; }
		const FVector Up = BodyXf.TransformVectorNoScale(UpL);
		const FRotator Rot = FRotationMatrix::MakeFromXZ(N, Up).Rotator();

		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
		C->SetStaticMesh(Mesh);
		for (int32 L = 0; L < FPGEmblem::LayerCount; ++L) { C->SetMaterial(L, Mats[L]); }
		C->SetCastShadow(false);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetupAttachment(Body);
		C->SetUsingAbsoluteScale(true);
		C->SetWorldLocationAndRotation(Hit.ImpactPoint, Rot);
		C->SetWorldScale3D(FVector(SizeCm / 100.f));
		C->RegisterComponent();
		AddInstanceComponent(C);
		BodyParts.Add(C);
	}
	// 추적이 끝났으니 다시 충돌 없음 — 오브젝트 종류 질의(탄·획득물)에 걸리지 않게
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
}

// ─────────────────────────────────────────────────────────────
// 기체 교체 (07 §7.8)
// ─────────────────────────────────────────────────────────────

bool AFPGAircraftPawn::ChangeAircraft(FName NewAircraftId)
{
	if (!HasAuthority() || !Movement || !Health || !Loadout) { return false; }
	const UGameInstance* GI = GetGameInstance();
	const UFPGDataRegistry* Registry = GI ? GI->GetSubsystem<UFPGDataRegistry>() : nullptr;
	const FFPGAircraftRow* Row = Registry ? Registry->FindAircraft(NewAircraftId) : nullptr;
	if (!Row) { return false; }

	AircraftId = NewAircraftId;
	FFPGFlightParams Params = Movement->GetParams();
	if (Registry->BuildFlightParams(NewAircraftId, Params)) { Movement->SetParams(Params); }
	Health->SetMaxHPKeepRatio(Row->BaseHP);
	Loadout->SetPerks(Row->Perks);
	Loadout->SetItemSlotCount(2 + Row->ExtraItemSlots);
	BuildBody(NewAircraftId);

	// 스텔스 — 이름표도 숨깁니다
	if (NameTag) { NameTag->SetHiddenInGame(Loadout->HasPerk(TEXT("STEALTH"))); }
	return true;
}

bool AFPGAircraftPawn::AcceptAircraftOffer()
{
	if (!Loadout) { return false; }
	const FName Offer = Loadout->GetAircraftOffer();
	if (Offer.IsNone() || Offer == AircraftId) { return false; }
	const FName Old = AircraftId;
	if (!ChangeAircraft(Offer)) { return false; }
	Loadout->ClearAircraftOffer();
	if (UFPGMatchStats* S = UFPGMatchStats::Get(this))
	{
		S->Record(EFPGMatchEvent::AircraftSwap, this, nullptr, Offer, 0.f,
			FString::Printf(TEXT("%s 기체 랜덤박스로 교체 › %s → %s"), *UFPGMatchStats::NameOf(this),
				*Old.ToString().Replace(TEXT("AIRCRAFT_"), TEXT("")), *Offer.ToString().Replace(TEXT("AIRCRAFT_"), TEXT(""))));
	}
	return true;
}

void AFPGAircraftPawn::FPGChangeAircraft(const FString& Id)
{
	FString Full = Id.StartsWith(TEXT("AIRCRAFT_")) ? Id : TEXT("AIRCRAFT_") + Id;
	ChangeAircraft(FName(*Full.ToUpper()));
}

// ─────────────────────────────────────────────────────────────
// 카메라 표시 (D-54) — 조준경 줌 · 니트로 시야 · 강한 무기 발사 흔들림. 판정과 무관.
// ─────────────────────────────────────────────────────────────

void AFPGAircraftPawn::AddCameraKick(float Strength)
{
	CameraKick = FMath::Clamp(CameraKick + Strength, 0.f, 1.5f);
}

void AFPGAircraftPawn::SetReplayPlaybackSpeed(float PlaybackSpeed)
{
	// 리플레이는 매 프레임 순간 이동으로 움직여 배속만큼 빨라집니다. 지연 속도를 같은 배로 올려야
	// 지연 거리(≈ 속도 / 지연 속도)가 실시간과 같아집니다 — 안 하면 4배속에서 기체가 점처럼 멀어집니다 (로컬 확인 2026-12-18).
	const float S = FMath::Max(PlaybackSpeed, 0.1f);
	if (SpringArm)
	{
		SpringArm->CameraLagSpeed = 8.f * S;
		SpringArm->CameraRotationLagSpeed = 6.f * S;
	}
	if (Camera)
	{
		Camera->PostProcessSettings.bOverride_MotionBlurAmount = true;
		Camera->PostProcessSettings.MotionBlurAmount = FMath::Min(0.5f, 0.5f / S);   // 엔진 기본 0.5 — 빨리 감을수록 줄임
	}
}

void AFPGAircraftPawn::UpdateCameraFx(float DeltaSeconds)
{
	if (!Camera) { return; }
	if (!bCameraBaseSaved)
	{
		DefaultFov = Camera->FieldOfView;
		if (CockpitCamera) { CockpitDefaultFov = CockpitCamera->FieldOfView; }
		CameraBaseOffset = Camera->GetRelativeLocation();
		bCameraBaseSaved = true;
	}

	float TargetFov = DefaultFov;
	float Speed = 8.f;
	const bool bDead = Health && Health->IsDead();
	if (Loadout && !bDead)
	{
		if (Loadout->IsAiming())
		{
			TargetFov = FPGItems::Combat(this, TEXT("AIM_FOV_DEG"), 60.f);
			Speed = 14.f;   // 0.15 초쯤에 확대
		}
		else
		{
			const FFPGFlightModifiers Buff = Loadout->GetBuffModifiers();
			if (Buff.MaxSpeedMult > 1.01f || Buff.AccelMult > 1.01f) { TargetFov += 5.f; }   // 니트로·윈드 — 속도감
		}
	}
	Camera->SetFieldOfView(FMath::FInterpTo(Camera->FieldOfView, TargetFov, DeltaSeconds, Speed));
	// 조종석 시점 (D-57) — 같은 줌을 조종석 카메라에도. 조준경은 같은 절대 시야, 니트로는 기본 시야 + 같은 폭.
	if (CockpitCamera)
	{
		const float CockpitTarget = (Loadout && !bDead && Loadout->IsAiming()) ? TargetFov : CockpitDefaultFov + (TargetFov - DefaultFov);
		CockpitCamera->SetFieldOfView(FMath::FInterpTo(CockpitCamera->FieldOfView, CockpitTarget, DeltaSeconds, Speed));
	}

	FVector Shake = FVector::ZeroVector;
	if (CameraKick > 0.01f)
	{
		Shake = FMath::VRand() * 45.f * CameraKick;
		CameraKick = FMath::FInterpTo(CameraKick, 0.f, DeltaSeconds, 7.f);
	}
	else
	{
		CameraKick = 0.f;
	}
	Camera->SetRelativeLocation(CameraBaseOffset + Shake);
	// 조종석은 위치 대신 시선을 살짝 흔듭니다 (눈높이 위치는 ApplyViewMode 가 기체 모양에 맞춰 정함). 45 cm @ 9 m ≈ 3° → 조종석 1.5°
	if (CockpitCamera && bCockpitCamActive)
	{
		CockpitCamera->SetRelativeRotation(FRotator(Shake.Z, Shake.Y, 0.f) * (1.5f / 45.f));
	}
}
