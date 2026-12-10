// FPG — 로딩 화면 위젯 (게임 시작 · 맵 블록아웃 생성 중).
//
// HUD(UFPGHudWidget)와 같은 방식으로 .uasset 없이 C++ 만으로 트리를 만듭니다.
//   - 배경: 새벽 이착륙장 그림(D-58, /Game/FPG/UI/Title/T_FPG_TitleArt_DAWN) — 없으면 벡터 하늘
//   - 진행: 아래 연료 게이지(UFPGFuelGauge, D-58)
//   - 텍스트·진행 막대·팁 패널 → UMG 위젯 (RebuildWidget 에서 트리 구성)
//   - 하늘 그라데이션·지평선 격자·기체 실루엣·스피너 → UFPGLoadingBackdrop::NativePaint 에서 벡터로 그림
// 색·글꼴은 HUD 디자인 토큰(FPGHudStyle.h)을 그대로 씁니다.
//
// 이 위젯은 "보여주기만" 합니다. 언제 무엇을 얼마나 진행했는지는
// UFPGLoadingScreenSubsystem 이 정해서 SetProgress 로 넘겨 줍니다.
//
// ⚠️ 게임 제목은 미정이라 여기에 넣지 않습니다 (CLAUDE.md). 제목이 정해지면 문자열 테이블에서
//    읽어 넣으십시오. 지금은 맵 이름이 제목 자리를 씁니다.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "FPGLoadingWidget.generated.h"

class UProgressBar;
class UTextBlock;

/**
 * 로딩 화면 배경 — 하늘·지평선 격자·기체 실루엣·스피너를 벡터로 그립니다.
 * UUserWidget::NativePaint 는 자식 "위에" 그려지므로(SObjectWidget::OnPaint),
 * 글자 아래에 깔리도록 별도 위젯으로 둡니다.
 */
UCLASS()
class FPG_API UFPGLoadingBackdrop : public UUserWidget
{
	GENERATED_BODY()

protected:
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry,
		const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements,
		int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

public:
	/** 그림 배경(D-58) 위에 깔 때 — 하늘·격자·기체 대신 스피너와 아래 어둡게만 그림. */
	bool bArtMode = false;

private:
	float PaintTime = 0.f;
};

/** 연료 게이지 로딩바 (D-58). 모양은 FPGFuelGaugePaint.h — 부팅 화면과 같음. */
UCLASS()
class FPG_API UFPGFuelGauge : public UUserWidget
{
	GENERATED_BODY()

public:
	float Fill = 0.f;

protected:
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry,
		const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements,
		int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

private:
	float PaintTime = 0.f;
};

UCLASS()
class FPG_API UFPGLoadingWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** 맵 ID → 표시 이름. NAME_None 이면 "출격 준비" 만 표시. */
	void SetMapId(FName InMapId);

	/**
	 * 시나리오 미션 로딩 (D-59). DT_Scenario 의 LoadingArt 가 있으면 그 그림(BATTLE·DAWN·SPACE)으로 바꾸고
	 * 시즌 전환 표지("SEASON 3" + 시즌 제목)를 위 가운데에 띄움. 없으면 아무것도 안 함.
	 */
	void SetScenarioMission(FName MissionId);

	/** 목표 진행률(0~1)과 단계 설명. 표시 값은 부드럽게 따라가고, 뒤로 가지 않습니다. */
	void SetProgress(float InTarget, const FText& InStage);

	/** 서서히 사라지기 시작합니다. */
	void StartFadeOut(float Seconds);
	bool IsFadedOut() const { return bFading && FadeElapsed >= FadeDuration; }

	/** 화면에 보이는 진행률 (0~1). */
	float GetDisplayedProgress() const { return Displayed; }

	/** 표시 문구 (테스트·로그용으로도 씁니다). */
	static FText GetMapDisplayName(FName MapId);
	static FText GetMapSubtitle(FName MapId);
	static const TArray<FText>& GetTips();

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
	void BuildTree();
	void ApplyMapText();
	void ShowTip(int32 Index);

	UPROPERTY(Transient) TObjectPtr<UTextBlock> KickerText;
	UPROPERTY(Transient) TObjectPtr<class UImage> ArtImage;
	UPROPERTY(Transient) TObjectPtr<class UFPGLoadingBackdrop> BackdropWidget;
	UPROPERTY(Transient) TObjectPtr<class UVerticalBox> SeasonCard;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> SeasonKicker;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> SeasonTitle;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> EpisodeKicker;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> TitleText;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> SubtitleText;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> StageText;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> PercentText;
	UPROPERTY(Transient) TObjectPtr<UFPGFuelGauge> Bar;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> TipText;

	FName MapId;
	FText Stage;
	float Target = 0.f;
	float Displayed = 0.f;

	int32 TipIndex = 0;
	float TipElapsed = 0.f;

	bool bFading = false;
	float FadeElapsed = 0.f;
	float FadeDuration = 0.4f;
};
