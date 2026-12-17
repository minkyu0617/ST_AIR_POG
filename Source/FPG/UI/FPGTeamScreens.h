// FPG — 5:5 팀전 경기 화면 (D-37).
//
//   UFPGTeamHudWidget     — 경기 중 위에 겹치는 판 정보: 팀 점수(4선승) · 판 번호 · 판 시계 · 팀별 생존 표시 ·
//                           판 결과 배너 · 관전 표시 · 판 사이 15초 아이템 바꾸기.
//                           미니맵에 아군 위치 · 우리 거점 · 상대 거점을 매 틱 넘깁니다 (UFPGHudWidget::SetMinimapMarks).
//   UFPGTeamResultsWidget — 시상 뒤 결과: 요약(승패 · 점수 · MVP · 팀별 표 · 보상) + [스탯보기] [종료하기].
//                           스탯보기 = 주행거리 · 딜 · 회피 · 방어 · 도움 · 처치 표와 내 분석(팀 평균 대비).
//
// 🔴 P3 — 값은 AFPGTeamMatchDirector 에서 읽기만 합니다. 아이템 바꾸기도 진행자에게 요청만 합니다.

#pragma once

#include "CoreMinimal.h"
#include "UI/FPGUiKit.h"
#include "FPGTeamScreens.generated.h"

class UWidget;
class UWidgetSwitcher;
class AFPGTeamMatchDirector;
struct FFPGTeamRoleRow;

UCLASS()
class FPG_API UFPGTeamHudWidget : public UFPGScreenWidget
{
	GENERATED_BODY()

protected:
	virtual void BuildTree() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
	AFPGTeamMatchDirector* Director() const;
	void FeedMinimap(AFPGTeamMatchDirector* D);
	/** 지금 우리 지도에 떠 있는 적 (참가자 번호 → 역할을 아는가, D-70). 격추된 자리 표시에 씁니다. */
	TMap<int32, bool> SeenEnemies;
	/** 관전자 지도 (D-62) — 레드/블루 팀 색 · 스텔스 포함 전원 · 관전 대상이 가운데. */
	void FeedSpectatorMinimap(AFPGTeamMatchDirector* D, class UFPGHudWidget* HudW);
	void SyncIntermission(AFPGTeamMatchDirector* D);
	void TogglePick(FName ItemId);
	/** 내 팀 역할 (D-40). 역할 없는 판이면 nullptr. */
	const FFPGTeamRoleRow* MyRole() const;

	UPROPERTY(Transient) TObjectPtr<UBorder> RolePanel;
	TArray<TFunction<void()>> TickHooks;
	UPROPERTY(Transient) TObjectPtr<UWidget> ItemPanel;
	UPROPERTY(Transient) TObjectPtr<UWidget> BannerPanel;
	UPROPERTY(Transient) TObjectPtr<UWidget> SpectatePanel;
	UPROPERTY(Transient) TObjectPtr<UBorder> SpectateBorder;
	UPROPERTY(Transient) TObjectPtr<UWidget> SpectateKeys;
	FLinearColor SpectateEdge = FLinearColor::Transparent;
	// 아군 시점 (D-63) — 오른쪽 작은 창 + 번호표
	void SyncAllyView(AFPGTeamMatchDirector* D);
	UPROPERTY(Transient) TObjectPtr<UWidget> AllyColumn;
	UPROPERTY(Transient) TObjectPtr<UBorder> AllyFeedPanel;
	UPROPERTY(Transient) TObjectPtr<class UImage> AllyFeedImage;
	UPROPERTY(Transient) TObjectPtr<UWidget> AllyDownText;
	UPROPERTY(Transient) TObjectPtr<UObject> AllyFeedTexture;
	FLinearColor AllyEdge = FLinearColor::Transparent;
	TArray<FName> Picks;
	bool bPicking = false;
	int32 PickRound = -1;
};

UCLASS()
class FPG_API UFPGTeamResultsWidget : public UFPGScreenWidget
{
	GENERATED_BODY()

protected:
	virtual void BuildTree() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual FReply NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;

private:
	UWidget* BuildSummary(AFPGTeamMatchDirector* D);
	UWidget* BuildStats(AFPGTeamMatchDirector* D);
	void GoBack();

	UPROPERTY(Transient) TObjectPtr<UWidgetSwitcher> Pages;
	float Elapsed = 0.f;
	bool bLeaving = false;
	bool bTest = false;
};
