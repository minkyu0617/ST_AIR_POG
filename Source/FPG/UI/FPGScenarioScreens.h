// FPG — 시나리오 모드 화면 (D-42, docs/19).
//
//   UFPGScenarioMenuWidget    — 홈 화면 "시나리오" 페이지: 막·미션 목록(잠김·열림·클리어) · 브리핑 · 출격.
//   UFPGScenarioHudWidget     — 미션 중 위에 겹치는 화면: 목표 판 · 무전 자막 · 컷신(위아래 막) · 부활 대기.
//                               Enter = 대사 넘기기, Backspace = 컷신 건너뛰기. 미니맵에 윙맨·적·목표를 넘깁니다.
//   UFPGScenarioResultsWidget — 미션 결과: 성공·실패 · 기록 · 첫 클리어 보상 · 해금 · [다음 미션] [다시 하기] [시나리오로].
//
// 🔴 P3 — 해금·기록·보상은 AFPGScenarioDirector · UFPGProfileSubsystem 이 정합니다. 화면은 읽기만 합니다.

#pragma once

#include "CoreMinimal.h"
#include "UI/FPGUiKit.h"
#include "FPGScenarioScreens.generated.h"

class UVerticalBox;
class UWidget;
class AFPGScenarioDirector;

UCLASS()
class FPG_API UFPGScenarioMenuWidget : public UFPGScreenWidget
{
	GENERATED_BODY()

public:
	/** 목록에서 고른 미션 (자동 촬영용으로 바깥에서도 바꿉니다). */
	void SelectMission(FName MissionId);

protected:
	virtual void BuildTree() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
	/** 처음 고를 미션 — 마지막으로 열린 미션, 없으면 아직 못 깬 첫 미션. */
	FName DefaultMission() const;
	void RebuildBriefing();

	TArray<FName> Missions;
	FName Selected;
	FName BriefingShown;
	UPROPERTY(Transient) TObjectPtr<UVerticalBox> BriefingBox;
};

UCLASS()
class FPG_API UFPGScenarioHudWidget : public UFPGScreenWidget
{
	GENERATED_BODY()

protected:
	virtual void BuildTree() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
	AFPGScenarioDirector* Director() const;
	void FeedMinimap(AFPGScenarioDirector* D);
	bool KeyEdge(const FKey& Key, bool& bWasDown) const;

	UPROPERTY(Transient) TObjectPtr<UWidget> ObjectivePanel;
	UPROPERTY(Transient) TObjectPtr<UWidget> CommsPanel;
	UPROPERTY(Transient) TObjectPtr<UWidget> LetterTop;
	UPROPERTY(Transient) TObjectPtr<UWidget> LetterBottom;
	UPROPERTY(Transient) TObjectPtr<UWidget> RespawnPanel;
	bool bPrevEnter = false;
	bool bPrevBack = false;
	bool bPrevPadA = false;
	bool bHudHidden = false;
};

UCLASS()
class FPG_API UFPGScenarioResultsWidget : public UFPGScreenWidget
{
	GENERATED_BODY()

protected:
	virtual void BuildTree() override;
	virtual FReply NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;

private:
	void ToScenario();
	bool bLeaving = false;
};
