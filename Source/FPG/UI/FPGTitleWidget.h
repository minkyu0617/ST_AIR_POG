// FPG — 타이틀 화면 (docs/09 §9.1 "타이틀 → 메인 메뉴", D-55 키아트 타이틀).
//
// 부팅 후 홈 레벨이 처음 열릴 때 한 번만 뜹니다 (UFPGGameFlowSubsystem::bTitleSeen).
// 경기에서 돌아올 때·로비로 돌아올 때는 건너뜁니다.
// 아무 키·클릭·패드 버튼이나 누르면 0.3초 동안 사라지며 OnContinue 를 부릅니다.
//
// 구성 (대장 시안 2026-12-09): 키아트 배경 · (엠블럼) · 큰 제목 · 부제 띠 · 깜빡이는 PRESS START · 저작권 줄.
//   배경 방향 Style = BATTLE(도심 상공 공중전) | DAWN(새벽 이착륙장) | SPACE(우주 이착륙장)
//   로고 Logo      = FULL(LEGEND / OF THE / AIR FORCE + 부제) | SHORT(약칭 LAF + 전체 제목 띠)
//   기본값은 Config/DefaultGame.ini [FPG.Title], 실행 인자 -FPGTitleStyle= / -FPGTitleLogo= 로 덮어씀.
//   배경 그림: /Game/FPG/UI/Title/T_FPG_TitleArt_<Style> (Tools/make_title_art.py → import_title_art.ps1).
//   그림이 없으면 홈 화면 새벽 하늘(UFPGMenuBackdrop)로 대신합니다.
//
// 🔒 게임 제목은 문자열 테이블 GAME_TITLE 에서만 읽습니다 (FPGUi::GameTitle).
//    줄 나눔(OF THE 를 작은 줄로)과 약칭(LAF = 큰 단어 머리글자)은 제목에서 계산합니다 — 제목을 코드에 쓰지 않습니다.

#pragma once

#include "CoreMinimal.h"
#include "UI/FPGUiKit.h"
#include "FPGTitleWidget.generated.h"

class UImage;

/** 타이틀 화면 배경 방향 (D-55). */
enum class EFPGTitleStyle : uint8 { Battle, Dawn, Space };
/** 타이틀 로고 형태 (D-55). */
enum class EFPGTitleLogo : uint8 { Full, Short };

namespace FPGTitle
{
	/** 설정 + 실행 인자에서 읽은 현재 스타일·로고. */
	EFPGTitleStyle ConfiguredStyle();
	EFPGTitleLogo ConfiguredLogo();
	const TCHAR* StyleName(EFPGTitleStyle S);   // "BATTLE" …
	const TCHAR* LogoName(EFPGTitleLogo L);     // "FULL" …

	/** "Legend of the Air Force" → { "LEGEND", "OF THE", "AIR FORCE" }. 작은 단어(OF·THE·A·AN)가 없으면 Big1 만. */
	struct FLogoLines { FString Big1; FString Small; FString Big2; };
	FLogoLines SplitLogo(const FString& Title);
	/** 큰 단어 머리글자 — "Legend of the Air Force" → "LAF". */
	FString Abbreviation(const FString& Title);
}

/** 타이틀 장식 — 아래 어둡게 깔기, 엠블럼(날개 달린 별), PRESS START 위아래 반짝이 선. 자식 없이 NativePaint 로만 그립니다. */
UCLASS()
class FPG_API UFPGTitleDecor : public UUserWidget
{
	GENERATED_BODY()

public:
	EFPGTitleStyle Style = EFPGTitleStyle::Battle;
	/** 1080p 기준 좌표 (화면 가운데 x 기준). 0 이하면 그리지 않음. */
	float EmblemY = 0.f;
	float PromptY = 0.f;
	float PromptHalfWidth = 300.f;
	/** 0~1 — 반짝이 선의 밝기 (PRESS START 깜빡임과 같이 움직임). */
	float Pulse = 1.f;

protected:
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry,
		const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements,
		int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
};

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
	static constexpr float IntroSec = 0.8f;

	EFPGTitleStyle Style = EFPGTitleStyle::Battle;
	EFPGTitleLogo Logo = EFPGTitleLogo::Full;

	float Time = 0.f;
	float FadeLeft = -1.f;

	UWidget* BuildLogo(UWidgetTree* T);

	UPROPERTY(Transient) TObjectPtr<UWidget> Prompt;
	UPROPERTY(Transient) TObjectPtr<UWidget> Content;
	UPROPERTY(Transient) TObjectPtr<UWidget> Art;
	UPROPERTY(Transient) TObjectPtr<UFPGTitleDecor> Decor;
};
