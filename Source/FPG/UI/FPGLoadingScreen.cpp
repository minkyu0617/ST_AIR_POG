#include "UI/FPGLoadingScreen.h"

#include "UI/FPGLoadingWidget.h"
#include "UI/FPGUiKit.h"

#include "Blueprint/UserWidget.h"
#include "GameFramework/PlayerController.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "ShaderCompiler.h"
#include "ShaderPipelineCache.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

#define LOCTEXT_NAMESPACE "FPGLoading"

DEFINE_LOG_CATEGORY_STATIC(LogFPGLoading, Log, All);

namespace
{
	// 시간은 전부 실제 시간(초)입니다. 밸런스 수치가 아니라 연출 값이라 CSV(P5) 대상이 아닙니다.

	/** 위젯이 실제로 그려졌다고 볼 최소 프레임·시간 — 이 전에 맵을 세우면 검은 화면에서 멈춥니다. */
	constexpr int32 IntroFrames = 3;
	constexpr double IntroSeconds = 0.35;
	/** 셰이더가 0 이 된 뒤 이만큼 조용해야 끝으로 봅니다 (컴파일 결과가 새 작업을 부르는 경우). */
	constexpr double QuietSeconds = 0.5;
	/** 셰이더를 기다리는 상한. 넘기면 화면을 걷고 나머지는 플레이 중에 컴파일됩니다. */
	constexpr double MaxWarmupSeconds = 90.0;
	/** 로딩이 너무 빨라 깜빡이는 것처럼 보이지 않게 — 팁 하나는 읽을 시간. */
	constexpr double MinTotalSeconds = 2.2;
	constexpr float FadeSeconds = 0.45f;

	/** 단계별 진행률 구간 — 막대가 한 단계에서 멈춰 보이지 않도록 나눕니다. */
	constexpr float IntroEnd  = 0.12f;
	constexpr float BuildEnd  = 0.60f;
	constexpr float WarmupEnd = 0.97f;
}

void UFPGLoadingScreenSubsystem::Deinitialize()
{
	if (TickHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(TickHandle);
		TickHandle.Reset();
	}
	if (Widget)
	{
		Widget->RemoveFromParent();
		Widget = nullptr;
	}
	Phase = EPhase::Idle;
	Super::Deinitialize();
}

bool UFPGLoadingScreenSubsystem::IsEnabled()
{
	return !FParse::Param(FCommandLine::Get(), TEXT("FPGNoLoadingScreen"));
}

bool UFPGLoadingScreenSubsystem::Begin(APlayerController* PC, FName MapId, TFunction<void()> BuildStep, TFunction<void()> OnFinished, FName ScenarioMission)
{
	if (IsActive() || !IsEnabled() || !PC || !PC->IsLocalController()) { return false; }

	Widget = CreateWidget<UFPGLoadingWidget>(PC, UFPGLoadingWidget::StaticClass(), TEXT("FPGLoading"));
	if (!Widget) { return false; }

	Widget->SetMapId(MapId);
	Widget->SetScenarioMission(ScenarioMission);   // 시즌 전환 로딩 (D-59)
	Widget->SetProgress(0.02f, FPGUi::Str(TEXT("LOADING_STAGE_INTRO")));
	// 입력을 받지 않습니다 — 로딩 중 누른 키가 비행 조작으로 쌓이지 않도록 일시정지가 막습니다.
	Widget->SetVisibility(ESlateVisibility::HitTestInvisible);
	// HUD(0) 위, 개발용 오버레이보다도 위.
	Widget->AddToViewport(1000);

	OwnerPC = PC;
	PendingBuild = MoveTemp(BuildStep);
	PendingFinish = MoveTemp(OnFinished);
	StartTime = FPlatformTime::Seconds();
	PeakShaderJobs = 0;
	bBuilt = false;
#if !UE_BUILD_SHIPPING
	bDevShot = FParse::Param(FCommandLine::Get(), TEXT("FPGLoadingShot"));
	DevShotMap = MapId.IsNone() ? FString(TEXT("BOOT")) : MapId.ToString();
	if (!ScenarioMission.IsNone()) { DevShotMap = ScenarioMission.ToString(); }
#endif
	QuietSince = -1.0;

	SetPaused(true);
	Enter(EPhase::Intro);
	TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UFPGLoadingScreenSubsystem::Tick));

	UE_LOG(LogFPGLoading, Log, TEXT("로딩 화면 시작 — %s"), MapId.IsNone() ? TEXT("(맵 없음)") : *MapId.ToString());
	return true;
}

void UFPGLoadingScreenSubsystem::Enter(EPhase NewPhase)
{
	Phase = NewPhase;
	PhaseStart = FPlatformTime::Seconds();
	PhaseFrames = 0;
}

void UFPGLoadingScreenSubsystem::SetPaused(bool bPause)
{
	APlayerController* PC = OwnerPC.Get();
	if (!PC) { return; }
	if (bPause)
	{
		// 이미 다른 이유로 멈춰 있으면 건드리지 않습니다 — 풀 때도 우리가 건 것만 풉니다.
		if (!PC->IsPaused()) { bPausedByUs = PC->SetPause(true); }
	}
	else if (bPausedByUs)
	{
		PC->SetPause(false);
		bPausedByUs = false;
	}
}

int32 UFPGLoadingScreenSubsystem::GetPendingShaderJobs() const
{
	int32 Jobs = static_cast<int32>(FShaderPipelineCache::NumPrecompilesRemaining());
	if (GShaderCompilingManager)
	{
		// 개발 빌드(-game)는 셰이더를 그 자리에서 컴파일합니다. 패키지 빌드는 PSO 사전 컴파일만 남습니다.
		Jobs += GShaderCompilingManager->GetNumRemainingJobs();
	}
	return Jobs;
}

bool UFPGLoadingScreenSubsystem::Tick(float DeltaTime)
{
	if (!Widget || !OwnerPC.IsValid())
	{
		// 월드가 먼저 내려갔습니다 (종료 등). 정리만 합니다.
		Finish();
		return false;
	}

	++PhaseFrames;
	const double Now = FPlatformTime::Seconds();
	const double InPhase = Now - PhaseStart;

	switch (Phase)
	{
	case EPhase::Intro:
	{
		Widget->SetProgress(FMath::Lerp(0.02f, IntroEnd, static_cast<float>(FMath::Min(InPhase / IntroSeconds, 1.0))),
			FPGUi::Str(TEXT("LOADING_STAGE_INTRO")));
		if (PhaseFrames >= IntroFrames && InPhase >= IntroSeconds)
		{
			if (PendingBuild)
			{
				// 다음 프레임에 무거운 생성을 돌립니다. 이 문구가 그려진 채로 멈춰 있게 됩니다.
				Widget->SetProgress(IntroEnd, FPGUi::Str(TEXT("LOADING_STAGE_BUILD")));
				Enter(EPhase::Build);
			}
			else
			{
				Enter(EPhase::Warmup);
			}
		}
		break;
	}
	case EPhase::Build:
	{
		// 문구가 한 프레임 그려질 기회를 준 뒤 실행합니다.
		if (PhaseFrames >= 2)
		{
			const double T0 = FPlatformTime::Seconds();
			TFunction<void()> Build = MoveTemp(PendingBuild);
			PendingBuild = nullptr;
			if (Build) { Build(); }
			bBuilt = true;
			UE_LOG(LogFPGLoading, Log, TEXT("맵 생성 %.2f초"), FPlatformTime::Seconds() - T0);
			Widget->SetProgress(BuildEnd, FPGUi::Str(TEXT("LOADING_STAGE_WARMUP")));
			Enter(EPhase::Warmup);
		}
		break;
	}
	case EPhase::Warmup:
	{
		const int32 Jobs = GetPendingShaderJobs();
		PeakShaderJobs = FMath::Max(PeakShaderJobs, Jobs);
		const float Base = bBuilt ? BuildEnd : IntroEnd;
		const float Done = PeakShaderJobs > 0 ? 1.f - static_cast<float>(Jobs) / PeakShaderJobs : 1.f;

		FText Stage = FPGUi::Str(TEXT("LOADING_STAGE_WARMUP"));
#if !UE_BUILD_SHIPPING
		if (Jobs > 0)
		{
			Stage = FText::Format(FPGUi::Str(TEXT("LOADING_STAGE_WARMUP_DEV")), FText::AsNumber(Jobs));
		}
#endif
		Widget->SetProgress(FMath::Lerp(Base, WarmupEnd, Done), Stage);
#if !UE_BUILD_SHIPPING
		if (PhaseFrames == 20) { DevShot(TEXT("1_warmup")); }
#endif

		if (Jobs == 0)
		{
			if (QuietSince < 0.0) { QuietSince = Now; }
		}
		else
		{
			QuietSince = -1.0;
		}

		// 첫 몇 프레임은 장면이 아직 그려지지 않아 셰이더 요청 자체가 없을 수 있습니다.
		const bool bSettled = PhaseFrames > 5 && QuietSince >= 0.0 && Now - QuietSince >= QuietSeconds;
		if (bSettled || InPhase >= MaxWarmupSeconds)
		{
			if (!bSettled)
			{
				UE_LOG(LogFPGLoading, Warning, TEXT("셰이더 대기 상한(%.0f초) — 남은 %d개는 플레이 중 컴파일됩니다."), MaxWarmupSeconds, Jobs);
			}
			Widget->SetProgress(WarmupEnd, FPGUi::Str(TEXT("LOADING_STAGE_READY")));
			Enter(EPhase::Hold);
		}
		break;
	}
	case EPhase::Hold:
	{
#if !UE_BUILD_SHIPPING
		if (PhaseFrames == 15) { DevShot(TEXT("2_ready")); }
		if (bDevShot && PhaseFrames <= 30) { break; }
#endif
		if (Now - StartTime >= MinTotalSeconds)
		{
			Widget->SetProgress(1.f, FPGUi::Str(TEXT("LOADING_STAGE_READY")));
			// 일시정지를 먼저 풀어, 화면이 걷히는 동안 기체가 이미 날고 있게 합니다.
			SetPaused(false);
			Widget->StartFadeOut(FadeSeconds);
			UE_LOG(LogFPGLoading, Log, TEXT("로딩 화면 종료 — 총 %.2f초 (셰이더 최대 %d개)"), Now - StartTime, PeakShaderJobs);
			Enter(EPhase::FadeOut);
		}
		break;
	}
	case EPhase::FadeOut:
	{
		if (Widget->IsFadedOut())
		{
			Finish();
			return false;
		}
		break;
	}
	case EPhase::Idle:
	default:
		return false;
	}
	return true;
}

void UFPGLoadingScreenSubsystem::DevShot(const TCHAR* Suffix) const
{
#if !UE_BUILD_SHIPPING
	if (!bDevShot) { return; }
	const FString Path = FPaths::Combine(FPaths::ScreenShotDir(), FString::Printf(TEXT("FPG_LOADING_%s_%s.png"), *DevShotMap, Suffix));
	FScreenshotRequest::RequestScreenshot(Path, /*bShowUI=*/true, /*bAddFilenameSuffix=*/false);
	UE_LOG(LogFPGLoading, Display, TEXT("FPGLoadingShot: %s"), *Path);
#endif
}

void UFPGLoadingScreenSubsystem::Finish()
{
	// 틱 안에서 불릴 수 있습니다 — 핸들만 지우고 반환값 false 로 티커가 스스로 빠지게 둡니다.
	TickHandle.Reset();
	SetPaused(false);

	if (Widget)
	{
		Widget->RemoveFromParent();
		Widget = nullptr;
	}
	Phase = EPhase::Idle;
	OwnerPC = nullptr;
	PendingBuild = nullptr;

	TFunction<void()> Done = MoveTemp(PendingFinish);
	PendingFinish = nullptr;
	if (Done) { Done(); }
#if !UE_BUILD_SHIPPING
	if (bDevShot && !FParse::Param(FCommandLine::Get(), TEXT("FPGAutoShot")) && !FParse::Param(FCommandLine::Get(), TEXT("FPGMatchTest")))
	{
		FPlatformMisc::RequestExit(false, TEXT("FPGLoadingShot"));
	}
#endif
}

#undef LOCTEXT_NAMESPACE
