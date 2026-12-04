// FPG — 타이틀 화면 (docs/09 §9.1 "타이틀 → 메인 메뉴").
//
// 부팅 후 홈 레벨이 처음 열릴 때 한 번만 뜹니다 (UFPGGameFlowSubsystem::bTitleSeen).
// 경기에서 돌아올 때·로비로 돌아올 때는 건너뜁니다.
// 아무 키·클릭·패드 버튼이나 누르면 0.3초 동안 사라지며 OnContinue 를 부릅니다.
//
// 🔒 게임 제목은 문자열 테이블 GAME_TITLE 에서만 읽습니다 (FPGUi::GameTitle).

#pragma once

#include "CoreMinimal.h"
#include "UI/FPGUiKit.h"
#include "FPGTitleWidget.generated.h"

UCLASS()
class FPG_API UFPGTitleWidget : public UFPGScreenWidget
{
	GENERATED_BODY()

public:
	TFunction<void()> OnContinue;

	/** 사라지기 시작 (이미 사라지는 중이면 무시). */
	void Continue();

protected:
	virtual void BuildTree() override;
	virtual void NativeConstruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual FReply NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;

private:
	static constexpr float FadeSec = 0.3f;

	float Time = 0.f;
	float FadeLeft = -1.f;

	UPROPERTY(Transient) TObjectPtr<UWidget> Prompt;
	UPROPERTY(Transient) TObjectPtr<UWidget> Content;
};
