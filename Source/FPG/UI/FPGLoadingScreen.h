// FPG — 게임 시작 로딩 화면 진행자.
//
// 맵 블록아웃(AFPGMapBlockout::Build)은 한 프레임에 수 초가 걸리는 동기 작업이고,
// 처음 기동하면 셰이더 컴파일까지 겹쳐 화면이 멈춘 채 기체가 날아가 버렸습니다.
// 이 서브시스템이 그 구간을 로딩 화면으로 덮습니다.
//
//   1. 표시   — 위젯을 뷰포트 맨 위에 띄우고 게임을 일시정지 (기체·봇·타이머 정지)
//   2. 생성   — 위젯이 실제로 한 번 그려진 뒤 BuildStep(맵 생성) 호출
//   3. 준비   — 셰이더 컴파일 대기열이 빌 때까지 (상한 MaxWarmupSeconds)
//   4. 마무리 — 최소 표시 시간을 채운 뒤 일시정지 해제 + 페이드 아웃 → OnFinished
//
// 일시정지 중에는 월드 틱·타이머가 멈추므로 진행은 FTSTicker(코어 틱)로 돌립니다.
// 끄기: 명령줄 `-FPGNoLoadingScreen`.
// 촬영: `-FPGLoadingShot` — Saved/Screenshots/WindowsEditor/FPG_LOADING_<맵>_<n>.png (Tools/capture_loading.ps1)
//
// P3 — 로딩 화면은 게임 상태를 바꾸지 않습니다. 일시정지만 걸고 풉니다.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "FPGLoadingScreen.generated.h"

class APlayerController;
class UFPGLoadingWidget;

UCLASS()
class FPG_API UFPGLoadingScreenSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Deinitialize() override;

	/** 명령줄로 꺼져 있지 않으면 true. */
	static bool IsEnabled();

	/**
	 * 로딩 화면을 시작합니다.
	 * @param MapId      표시할 맵 (NAME_None 이면 맵 생성 없이 시작 준비만)
	 * @param BuildStep  위젯이 그려진 다음 프레임에 한 번 호출 — 무거운 동기 작업을 여기서
	 * @param OnFinished 일시정지가 풀리고 화면이 사라질 때 한 번 호출
	 * @return 시작했으면 true. false 면 호출자가 BuildStep·OnFinished 를 직접 실행해야 합니다.
	 */
	bool Begin(APlayerController* PC, FName MapId, TFunction<void()> BuildStep, TFunction<void()> OnFinished, FName ScenarioMission = NAME_None);

	bool IsActive() const { return Phase != EPhase::Idle; }

private:
	enum class EPhase : uint8 { Idle, Intro, Build, Warmup, Hold, FadeOut };

	bool Tick(float DeltaTime);
	void Enter(EPhase NewPhase);
	void Finish();
	void SetPaused(bool bPause);
	int32 GetPendingShaderJobs() const;

	/** 개발용 `-FPGLoadingShot` — 로딩 화면을 찍고 (다른 테스트가 없으면) 종료합니다. */
	void DevShot(const TCHAR* Suffix) const;
	bool bDevShot = false;
	FString DevShotMap;

	UPROPERTY(Transient) TObjectPtr<UFPGLoadingWidget> Widget;
	TWeakObjectPtr<APlayerController> OwnerPC;

	TFunction<void()> PendingBuild;
	TFunction<void()> PendingFinish;
	FTSTicker::FDelegateHandle TickHandle;

	EPhase Phase = EPhase::Idle;
	double StartTime = 0.0;
	double PhaseStart = 0.0;
	int32 PhaseFrames = 0;
	int32 PeakShaderJobs = 0;
	double QuietSince = -1.0;
	bool bPausedByUs = false;
	bool bBuilt = false;
};
