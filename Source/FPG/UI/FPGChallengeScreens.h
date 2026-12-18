// FPG — 챌린지 모드 화면 (D-74, docs/23).
//
//   UFPGChallengeMenuWidget    — 홈 화면 "개인 모드 → 챌린지" 탭: 규칙 · 내 기록 · 출격 | 순위표(주간·월간·연간·전체, 지난 기간 넘겨 보기)
//                                · 명예의 전당 Top 10 · 기록마다 [▶ 리플레이].
//   UFPGChallengeHudWidget     — 경기 중 위 가운데 판: 생존 시간 · 격추 · 위협 단계 · 개인 최고까지 · 위협 상승/보급 알림. 미니맵에 적.
//   UFPGChallengeResultsWidget — 결과: 생존 시간 · 격추 · 개인 최고 · 주/월/년/전체 순위 · 명예의 전당 · 보상
//                                · [다시 도전] [리플레이 보기] [순위표] [홈으로].
//   UFPGReplayHudWidget        — 리플레이 재생: 누구의 기록인지 · 시간 막대 · 배속 · 조작 안내.
//
// 🔴 P3 — 순위·명예의 전당은 기록 저장소(UFPGChallengeSubsystem)가 준 값만 그립니다.

#pragma once

#include "CoreMinimal.h"
#include "UI/FPGUiKit.h"
#include "Gameplay/FPGChallenge.h"
#include "FPGChallengeScreens.generated.h"

class UVerticalBox;
class UWidget;

UCLASS()
class FPG_API UFPGChallengeMenuWidget : public UFPGScreenWidget
{
	GENERATED_BODY()

public:
	/** 자동 촬영용 — 순위표 기간을 바꿉니다. */
	void SetPeriodForCapture(FPGChallenge::EPeriod InPeriod);

protected:
	virtual void BuildTree() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
	void SetPeriod(FPGChallenge::EPeriod InPeriod);
	void ShiftKey(int32 Delta);
	/** 기간·키가 바뀌었거나 기록이 늘었으면 순위표를 다시 받아 그립니다. */
	void RefreshBoard(bool bForce);
	void RebuildRows();
	void RebuildRecent();

	FPGChallenge::EPeriod Period = FPGChallenge::EPeriod::Week;
	FString Key;
	FString ShownKey;
	int32 ShownPeriod = -1;
	int32 ShownRunCount = -1;
	int32 RecentShownCount = -1;
	TArray<FFPGChallengeRun> Board;
	UPROPERTY(Transient) TObjectPtr<UVerticalBox> RowsBox;
	UPROPERTY(Transient) TObjectPtr<UVerticalBox> RecentBox;
};

UCLASS()
class FPG_API UFPGChallengeHudWidget : public UFPGScreenWidget
{
	GENERATED_BODY()

protected:
	virtual void BuildTree() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
	void FeedMinimap();
	UPROPERTY(Transient) TObjectPtr<UWidget> Panel;
	UPROPERTY(Transient) TObjectPtr<UWidget> ThreatToast;
	UPROPERTY(Transient) TObjectPtr<UWidget> SupplyToast;
};

UCLASS()
class FPG_API UFPGChallengeResultsWidget : public UFPGScreenWidget
{
	GENERATED_BODY()

protected:
	virtual void BuildTree() override;
	virtual FReply NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;

private:
	void ToBoard();
	bool bLeaving = false;
};

UCLASS()
class FPG_API UFPGReplayHudWidget : public UFPGScreenWidget
{
	GENERATED_BODY()

protected:
	virtual void BuildTree() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
	bool KeyEdge(const FKey& Key, bool& bWasDown) const;
	bool bPrevSpace = false;
	bool bPrevLeft = false;
	bool bPrevRight = false;
	bool bPrevUp = false;
	bool bPrevDown = false;
	bool bPrevR = false;
	UPROPERTY(Transient) TObjectPtr<UWidget> EndPanel;
};
