// FPG — 경기 중 화면: 카운트다운 · 일시정지 메뉴 · 결과 화면 (docs/09 §9.1, §9.6).
//
// 셋 다 AFPGHUD 가 띄우고 내립니다. 경기 단계는 UFPGMatchFlowSubsystem 에서 읽습니다.
//
//   UFPGCountdownWidget — 3·2·1·GO. 입력을 받지 않습니다 (HitTestInvisible).
//   UFPGPauseWidget     — ESC. 계속하기 · 다시 시작 · 설정 · 조작법 · 홈으로 · 게임 종료.
//   UFPGResultsWidget   — 순위표 · 보상(XP·Sky Coin·레벨) · 다시 하기 · 홈/로비로 (15초 뒤 자동).
//
// 🔴 P3 — 결과·보상은 매치 진행자가 만든 값을 보여주기만 합니다.
// 🔴 P6 — 카운트다운 숫자는 기체가 멈춰 있는 동안만 화면 중앙에 뜹니다. 출발 뒤 0.8초 안에 사라집니다.

#pragma once

#include "CoreMinimal.h"
#include "UI/FPGUiKit.h"
#include "FPGMatchScreens.generated.h"

class UTextBlock;
class UWidgetSwitcher;

UCLASS()
class FPG_API UFPGCountdownWidget : public UFPGScreenWidget
{
	GENERATED_BODY()

protected:
	virtual void BuildTree() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
	UPROPERTY(Transient) TObjectPtr<UTextBlock> Number;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> Subtitle;
};

UCLASS()
class FPG_API UFPGPauseWidget : public UFPGScreenWidget
{
	GENERATED_BODY()

public:
	/** "계속하기" · ESC — HUD 가 일시정지를 풉니다. */
	TFunction<void()> OnResume;

	/** 자동 촬영용 — 0 메인 · 1 설정 · 2 조작법. */
	void ShowPage(int32 Index);

protected:
	virtual void BuildTree() override;
	virtual void NativeConstruct() override;
	virtual FReply NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;

private:
	UWidget* BuildMain();
	UWidget* BuildSettings();
	UWidget* BuildControls();
	UWidget* MakeStepper(const FText& Label, TFunction<FText()> Value, TFunction<void(int32)> OnStep);
	void SaveSettings();

	int32 PageIndex = 0;
	/** 홈으로 / 게임 종료 확인 — 한 번 누르면 확인 문구로 바뀌고 두 번째에 실행. */
	int32 ConfirmAction = 0;

	UPROPERTY(Transient) TObjectPtr<UWidgetSwitcher> Pages;
};

UCLASS()
class FPG_API UFPGResultsWidget : public UFPGScreenWidget
{
	GENERATED_BODY()

public:
	/** 결과 화면이 떠 있는 시간 (실시간, 일시정지와 무관). */
	static constexpr float AutoReturnSec = 15.f;   // docs/09 §9.6 "15초 후 자동 로비 이동" — UX 문구 값

protected:
	virtual void BuildTree() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual FReply NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;

private:
	void GoBack();
	void Rematch();

	float Elapsed = 0.f;
	bool bLeaving = false;
	bool bAutoReturn = true;
};
