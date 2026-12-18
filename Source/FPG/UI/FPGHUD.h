// FPG — 게임 HUD 액터. UMG 인게임 HUD(UFPGHudWidget)를 띄웁니다.
//
// 개발용 계측 오버레이(AFPGDebugHUD)를 상속하므로 `FPG.ToggleDebugHUD` 는 그대로 동작합니다.
// 실제 HUD 와 좌하단(미니맵)이 겹치므로 계측 오버레이는 기본으로 꺼 둡니다.

#pragma once

#include "CoreMinimal.h"
#include "UI/FPGDebugHUD.h"
#include "FPGHUD.generated.h"

class UFPGHudWidget;
class UFPGCockpitFrameWidget;
class UFPGCountdownWidget;
class UFPGPauseWidget;
class UFPGResultsWidget;
class UFPGScreenWidget;
class UFPGTeamHudWidget;
class UFPGTutorialWidget;
class UFPGScenarioHudWidget;
class UFPGChallengeHudWidget;
class UFPGReplayHudWidget;
class UFPGFullMapWidget;
class UFPGCombatFeedWidget;
enum class EFPGSignal : uint8;

UCLASS()
class FPG_API AFPGHUD : public AFPGDebugHUD
{
	GENERATED_BODY()

public:
	AFPGHUD();

	UFPGHudWidget* GetHudWidget() const { return HudWidget; }

	/** 5:5 팀전 판 정보 화면 (AFPGTeamMatchDirector 가 경기를 시작할 때 부름). */
	void ShowTeamHud();

	/** 시나리오 미션 화면 — 목표 · 무전 · 컷신 (AFPGScenarioDirector 가 미션을 시작할 때 부름, D-42). */
	void ShowScenarioHud();

	/** 챌린지 화면 — 생존 시간 · 격추 · 위협 단계 (AFPGChallengeDirector 가 시작할 때 부름, D-74). */
	void ShowChallengeHud();

	/** 리플레이 재생 화면 — 비행 HUD 를 숨기고 재생 막대·조작 안내 (AFPGReplayDirector, D-74). */
	void ShowReplayHud();

	/** ESC — 일시정지 메뉴 (docs/09 §9.1). 로딩 중·결과 화면에서는 무시합니다. */
	void TogglePauseMenu();
	bool IsPauseMenuOpen() const { return PauseWidget != nullptr; }

	// ── 전체 지도 (M, D-50) ──
	void ToggleFullMap();
	void CloseFullMap();
	bool IsFullMapOpen() const { return FullMapWidget != nullptr; }

	// ── 팀 신호 (D-50) — 지도가 열려 있으면 지도 커서, 아니면 조준선 앞 ──
	/** G 누름 — 신호 휠 열기. */
	void BeginSignal();
	/** G 뗌 — 고른 신호 보내기. */
	void EndSignal();
	/** 휠 없이 바로 (게임패드 D-패드 · `FPGSignal`). */
	void QuickSignal(EFPGSignal Kind);

	/** `FPGFlowShot` — 카운트다운·일시정지(3쪽)·결과 화면을 차례로 촬영 (명령줄 `-FPGFlowShot`). */
	UFUNCTION(Exec)
	void FPGFlowShot();

	/** `FPGToggleHud` — 촬영·디버깅용으로 인게임 HUD 를 숨깁니다. */
	UFUNCTION(Exec)
	void FPGToggleHud();

	/** `FPGToggleSafeZone` — docs/09 §9.4 중앙 60% 금지 영역 가이드 표시. */
	UFUNCTION(Exec)
	void FPGToggleSafeZone();

	/** `FPGToggleNorthUp` — 미니맵 기수 정렬 ↔ 북쪽 고정 (docs/05 §5.3). */
	UFUNCTION(Exec)
	void FPGToggleNorthUp();

	/**
	 * `FPGDemoItems` — 개발용. 무기 슬롯 시스템(M1 미구현) 대신 예시 아이템으로 슬롯을 채웁니다.
	 * 기총 ∞ · 유도 미사일 3 (선택) · 로켓 포드 2 (쿨다운) · 빈 슬롯. 썸네일은 사진 부스 렌더.
	 */
	UFUNCTION(Exec)
	void FPGDemoItems();

	/** `FPGHome` — 경기를 끝내고 홈 화면(메인 메뉴)으로 돌아갑니다. */
	UFUNCTION(Exec)
	void FPGHome();

	/** `FPGShowThumbs` — 사진 부스 썸네일 전체를 격자로 표시 (렌더 확인용). */
	UFUNCTION(Exec)
	void FPGShowThumbs();

	virtual void DrawHUD() override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	UPROPERTY(Transient)
	TObjectPtr<UFPGHudWidget> HudWidget;
	/** 조종석 틀 (D-57) — HUD 아래. */
	UPROPERTY(Transient) TObjectPtr<UFPGCockpitFrameWidget> CockpitFrame;

	UPROPERTY(Transient) TObjectPtr<UFPGCountdownWidget> CountdownWidget;
	UPROPERTY(Transient) TObjectPtr<UFPGPauseWidget> PauseWidget;
	UPROPERTY(Transient) TObjectPtr<UFPGScreenWidget> ResultsWidget;
	UPROPERTY(Transient) TObjectPtr<UFPGTeamHudWidget> TeamHudWidget;
	UPROPERTY(Transient) TObjectPtr<UFPGTutorialWidget> TutorialWidget;
	UPROPERTY(Transient) TObjectPtr<UFPGScenarioHudWidget> ScenarioHudWidget;
	UPROPERTY(Transient) TObjectPtr<UFPGChallengeHudWidget> ChallengeHudWidget;
	UPROPERTY(Transient) TObjectPtr<UFPGReplayHudWidget> ReplayHudWidget;
	UPROPERTY(Transient) TObjectPtr<UFPGFullMapWidget> FullMapWidget;
	/** 전투 알림 (D-73) — 피해 숫자 · 내 격추/도움 · 킬 피드 · 연속 격추 알림 · 스코어보드(Tab). */
	UPROPERTY(Transient) TObjectPtr<UFPGCombatFeedWidget> CombatFeedWidget;

	/** 비행 중 신호 지점 — 조준선 근처의 보이는 적이면 그 적, 아니면 전방 일정 거리. 지원 요청은 내 기체. */
	void SignalAtAim(EFPGSignal Kind);
	void SendSignal(EFPGSignal Kind, const FVector& Location, AActor* Target);
	bool CanOpenOverlay() const;

	/** 개발용 `-FPGMapShot` — 경기가 시작되면 신호 4종을 보내고 비행 화면·전체 지도를 촬영, 봇 반응을 로그로 (D-50). */
	void StartMapShot();
	int32 MapShotStep = -1;
	double MapShotWait = 0.0;
	bool TickMapShot();
	/** 개발용 `-FPGGuideShot` — 지도 추적 비행(D-72): 지점 이동 → 선회 → 아군 따라가기 → 적 따라가기 → 해제를 차례로 하며 촬영·로그. */
	void StartGuideShot();
	bool TickGuideShot();
	int32 GuideShotStep = -1;
	double GuideShotWait = 0.0;
	double GuideShotStarted = 0.0;

	void ShowCountdown();
	void ShowResults();
	void ShowTutorialIfNeeded();
	void SetUiFocus(class UUserWidget* Focus);

	// 개발용 촬영
	int32 FlowShotStep = 0;
	FTimerHandle FlowShotTimer;
	void TakeFlowShot();

	bool bShowThumbs = false;
};
