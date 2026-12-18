// FPG — 홈 화면(메인 메뉴) 전용 GameMode · PlayerController (docs/09 §9.1 "메인 메뉴").
//
// 진입 경로
//   - 일반 실행: Config/DefaultEngine.ini 의 GameDefaultMap + LocalMapOptions(`?game=Home`).
//     명령줄에 맵을 주지 않았을 때만 붙으므로 Tools/*.ps1 자동 테스트(맵을 직접 지정)는 영향이 없습니다.
//   - 경기 → 홈 복귀: `FPGHome` 콘솔 명령 (AFPGFrontEndGameMode::OpenHome).
//
// 기체(폰)를 만들지 않습니다. 화면 전체를 UFPGMenuWidget 이 그립니다.
// 시작 로딩 화면(다른 작업)이 끝나면 이 맵이 첫 화면으로 뜹니다 — 서로 코드 의존은 없습니다.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerController.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "FPGFrontEndGameMode.generated.h"

class UFPGMenuWidget;
class UFPGTitleWidget;
class UFPGLobbyWidget;
struct FFPGChallengeRun;

/**
 * 프로세스 동안 유지되는 화면 흐름 표시 (레벨이 바뀌어도 남음).
 *   - 타이틀은 부팅 후 한 번만 (경기에서 돌아올 때는 바로 홈)
 *   - 로비에서 출격했으면 결과 화면의 "로비로"가 로비로 돌아감
 */
UCLASS()
class FPG_API UFPGGameFlowSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	static UFPGGameFlowSubsystem* Get(const UObject* WorldContext);

	bool bTitleSeen = false;
	/** 마지막 출격이 멀티 로비에서 시작됐는가. */
	bool bLaunchedFromLobby = false;
	/** 마지막 출격 URL 옵션 — 결과 화면 "다시 하기"가 같은 설정으로 다시 엽니다 (로비 출격 포함). */
	FString LastLaunchOptions;
};

UCLASS()
class FPG_API AFPGFrontEndGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AFPGFrontEndGameMode();

	/** 경기 레벨. 아직 저장된 레벨이 없어 템플릿을 씁니다 (FPG.md §1 "레벨 저장"). */
	static constexpr const TCHAR* PlayLevel = TEXT("/Engine/Maps/Templates/Template_Default");

	/** 홈 화면으로 돌아갑니다 (어느 레벨에서든). bToLobby 면 타이틀을 건너뛰고 멀티 로비를 엽니다. */
	static void OpenHome(const UObject* WorldContext, bool bToLobby = false);

	/** 홈 화면의 시나리오 페이지로 돌아갑니다 (시나리오 결과의 "시나리오로", D-42). */
	static void OpenScenarioHome(const UObject* WorldContext);

	/** 홈 화면의 개인 모드 → 챌린지 탭으로 (챌린지 결과의 "순위표", D-74). */
	static void OpenChallengeHome(const UObject* WorldContext);

	/** 챌린지 출격 — 맵은 [FPG.Challenge] Map 하나로 고정, 기체·도색·부대는 프로필 (D-74). */
	static void LaunchChallenge(const UObject* WorldContext);

	/** 챌린지 리플레이 보기 — 서버 기록이면 먼저 받아 온 뒤 같은 맵을 열고 재생 (D-74). */
	static void LaunchReplay(const UObject* WorldContext, const FFPGChallengeRun& Run);

	/** 시나리오 미션 출격 — 맵은 DT_Scenario.MapId, 기체·도색·부대는 프로필 (D-42). */
	static void LaunchScenario(const UObject* WorldContext, FName MissionId);

	/** 프로필의 출격 설정으로 경기 레벨을 엽니다. */
	static void LaunchMatch(const UObject* WorldContext);

	/** 방 로비에서 출격 — 모드·맵·봇 수는 방 설정, 기체는 프로필. */
	static void LaunchMatchWith(const UObject* WorldContext, FName ModeId, FName MapId, int32 Bots);

	/** 마지막 출격을 같은 설정으로 다시 (없으면 LaunchMatch). */
	static void Relaunch(const UObject* WorldContext);

private:
	static void OpenMatch(const UObject* WorldContext, const FString& Options);
public:
};

UCLASS()
class FPG_API AFPGFrontEndPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	AFPGFrontEndPlayerController();

	UFPGMenuWidget* GetMenu() const { return Menu; }

	/** `FPGMenuShot` — 홈 화면 각 페이지를 차례로 촬영하고 종료 (명령줄 `-FPGMenuShot` 과 같음). */
	UFUNCTION(Exec)
	void FPGMenuShot();

	/** `FPGPilotShot` — 조종사 탭에서 조종사·헬멧·옷 조합을 차례로 촬영하고 종료 (명령줄 `-FPGPilotShot`, D-34).
	 *  세이브에 쓰지 않습니다. `-FPGPilotShotCommit` 을 함께 주면 마지막에 RAVEN·검정 장비를 저장합니다 (저장 유지 확인용). */
	UFUNCTION(Exec)
	void FPGPilotShot();

protected:
	virtual void BeginPlay() override;

private:
	UPROPERTY(Transient)
	TObjectPtr<UFPGMenuWidget> Menu;

	/** 부팅 후 첫 홈 화면에만 있습니다. 사라지면 nullptr. */
	UPROPERTY(Transient)
	TObjectPtr<UFPGTitleWidget> Title;

	void FocusMenu();
	void DismissTitle();

	int32 ShotStep = 0;
	FTimerHandle ShotTimer;
	void TakeNextShot();
	void TakeNextPilotShot();
};
