// FPG — 화면 공통 부품 (홈·타이틀·일시정지·결과·로비·카운트다운·튜토리얼).
//
// 홈 화면(UFPGMenuWidget)에서 쓰던 둥근 패널·유리 패널·버튼 스타일을 꺼내 모은 것입니다.
// 색·폰트 토큰은 FPGHudStyle.h 그대로 — 새 화면도 같은 모양이 나오도록 여기 것만 쓰십시오.
//
// UFPGScreenWidget — .uasset 없이 C++ 로 트리를 만드는 화면의 공통 부모.
//   람다 버튼(MakeButton), 매 틱 다시 읽는 글자·막대(MakeDynText·MakeDynBar)를 제공합니다.
//   UMG 위젯은 게임이 일시정지돼도 틱이 돕니다(Slate 틱) — 일시정지 메뉴가 이걸로 움직입니다.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Styling/SlateBrush.h"
#include "Styling/SlateTypes.h"
#include "UI/FPGHudStyle.h"
#include "FPGUiKit.generated.h"

class UBorder;
class UProgressBar;
class USizeBox;
class UTextBlock;
class UWidget;
class UWidgetTree;
class UFPGMenuButton;

namespace FPGUi
{
	/** 1080p 기준 모서리 반경. */
	constexpr float Radius = 12.f;

	FLinearColor TextOnPrimary();

	FSlateBrush RoundedBrush(const FLinearColor& Fill, float R,
		const FLinearColor& Outline = FLinearColor::Transparent, float OutlineWidth = 0.f);

	/** HUD 와 같은 텍스트 규칙 — 얕은 그림자로 밝은 하늘 위에서도 읽히게. */
	UTextBlock* MakeText(UWidgetTree* Tree, const FText& Text, const FSlateFontInfo& Font, const FLinearColor& Color);

	USizeBox* Sized(UWidgetTree* Tree, UWidget* Content, float Width, float Height);

	UBorder* MakePlate(UWidgetTree* Tree, UWidget* Content, const FMargin& Padding,
		const FLinearColor& Fill = FPGHud::Plate(), float R = Radius,
		const FLinearColor& Outline = FPGHud::PlateEdge(), float OutlineWidth = 1.f);

	/** HUD 의 유리 패널 — 뒤를 흐리고 위쪽에 짧은 강조선. Accent 가 투명이면 선 없음. */
	UWidget* MakeGlass(UWidgetTree* Tree, UWidget* Content, const FMargin& Padding, const FLinearColor& Accent, float R = 18.f);

	UBorder* MakeKeycap(UWidgetTree* Tree, const FText& Label);

	/** Kind 0 = 보통, 1 = 주 버튼(노랑), 2 = 타일(각진 금색 테 — 전투기 선택 화면, D-40). */
	FButtonStyle MakeButtonStyle(bool bSelected, int32 Kind);

	/** 화면 전체를 덮는 반투명 막 (일시정지·결과·모달 뒤). */
	UWidget* MakeScrim(UWidgetTree* Tree, const FLinearColor& Color);

	// ── 표시 이름 (TODO(M2): 문자열 테이블 NameKey 로) ──
	FText ModeName(FName Id);
	/** Label = DT_MapLayout Meta 행의 라벨 (모르는 맵이면 그대로 씀). */
	FText MapName(FName Id, const FString& Label = FString());
	/** AIRCRAFT_FALCON → Falcon (docs/07 §7.2 표기). */
	FText AircraftName(FName Id);
	/** 125 초 → "2:05". */
	FText Clock(float Seconds);

	// ── 문자열 테이블 (Content/Strings/FPGStrings.csv) ──
	/** 표 ID. 부팅 스플래시 모듈(FPGStartup)도 같은 ID 로 같은 파일을 읽습니다. */
	inline const TCHAR* const StringTableId = TEXT("FPGStrings");
	/** 키 하나 — 표가 아직 등록 안 됐으면 여기서 등록합니다. 키가 없으면 키 이름이 그대로 보입니다. */
	FText Str(const TCHAR* Key);
	/** 게임 제목. 🔒 제목은 문자열 테이블에만 둡니다 — 코드·경로·데이터 ID 금지 (CLAUDE.md). */
	inline FText GameTitle() { return Str(TEXT("GAME_TITLE")); }
}

UCLASS(Abstract)
class FPG_API UFPGScreenWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	enum class EButtonKind : uint8 { Normal, Primary, Tile };

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	/** 파생 클래스가 WidgetTree->RootWidget 을 만듭니다. */
	virtual void BuildTree() PURE_VIRTUAL(UFPGScreenWidget::BuildTree, );

	UFPGMenuButton* MakeButton(UWidget* Content, TFunction<void()> OnClick,
		TFunction<bool()> IsSelected = nullptr, TFunction<bool()> IsEnabled = nullptr,
		EButtonKind Kind = EButtonKind::Normal, const FMargin& ContentPadding = FMargin(18.f, 12.f));
	/** 글자 하나짜리 버튼 — 주 버튼이면 어두운 글씨. */
	UFPGMenuButton* MakeTextButton(const FText& Label, TFunction<void()> OnClick, EButtonKind Kind = EButtonKind::Normal,
		float FontPx = 26.f, TFunction<bool()> IsEnabled = nullptr);
	UTextBlock* MakeDynText(TFunction<FText()> Getter, const FSlateFontInfo& Font, const FLinearColor& Color);
	UProgressBar* MakeDynBar(TFunction<float()> Getter, const FLinearColor& Fill, float Height);

	/** 동적 글자·막대·버튼 상태를 다시 읽습니다. NativeTick 이 매 프레임 부릅니다. */
	void RefreshDynamic();

private:
	struct FDynText { TObjectPtr<UTextBlock> Widget = nullptr; TFunction<FText()> Get; };
	struct FDynBar { TObjectPtr<UProgressBar> Widget = nullptr; TFunction<float()> Get; };
	struct FSelectable
	{
		TObjectPtr<UFPGMenuButton> Button = nullptr;
		TFunction<bool()> IsSelected;
		TFunction<bool()> IsEnabled;
		EButtonKind Kind = EButtonKind::Normal;
		int8 LastState = -1;
	};
	TArray<FDynText> DynTexts;
	TArray<FDynBar> DynBars;
	TArray<FSelectable> Selectables;
};
