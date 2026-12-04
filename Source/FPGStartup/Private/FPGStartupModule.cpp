// FPG — 부팅 화면 (docs/09 §9.1 "스플래시 / 타이틀").
//
// 순서: 창이 뜨기 전 Windows 기본 스플래시(Content/Splash/Splash.bmp)
//     → 엔진 초기화 동안 이 모듈의 Slate 화면 (MoviePlayer, 별도 스레드에서 그림)
//     → 홈 레벨의 타이틀 화면 (UFPGTitleWidget)
//
// MoviePlayer 는 에디터에서는 꺼져 있고(-game 실행·패키징 빌드에서만 켜짐), 그래서 PIE 에는 이 화면이 없습니다.
// 🔒 제목은 문자열 테이블(Content/Strings/FPGStrings.csv GAME_TITLE)에서만 읽습니다.

#include "Modules/ModuleManager.h"
#include "MoviePlayer.h"
#include "Internationalization/StringTableRegistry.h"
#include "Misc/Paths.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Images/SThrobber.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

namespace FPGBoot
{
	// FPGHudStyle.h 와 같은 색 (게임 모듈을 include 할 수 없어 값만 옮겨 옴)
	const FLinearColor Night = FLinearColor::FromSRGBColor(FColor::FromHex(TEXT("071426")));
	const FLinearColor Ink = FLinearColor::White;
	const FLinearColor InkSub = FLinearColor::FromSRGBColor(FColor::FromHex(TEXT("BFD8EE")));
	const FLinearColor Record = FLinearColor::FromSRGBColor(FColor::FromHex(TEXT("FFD27A")));

	/** 문자열 테이블 — 게임 모듈의 FPGUi::Str 과 같은 표 ID·파일. */
	FText Str(const TCHAR* Key)
	{
		static const TCHAR* const TableId = TEXT("FPGStrings");
		if (!FStringTableRegistry::Get().FindStringTable(TableId).IsValid())
		{
			FStringTableRegistry::Get().Internal_LocTableFromFile(TableId, TableId, TEXT("Strings/FPGStrings.csv"), FPaths::ProjectContentDir());
		}
		return FText::FromStringTable(TableId, Key);
	}

	FSlateFontInfo Font(float Px, const char* Weight = "Bold")
	{
		return FCoreStyle::GetDefaultFontStyle(Weight, FMath::RoundToInt(Px * 0.75f));
	}

	TSharedRef<SWidget> MakeScreen()
	{
		return SNew(SBorder)
			.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
			.BorderBackgroundColor(Night)
			.Padding(0.f)
			[
				SNew(SOverlay)
				+ SOverlay::Slot()
				.HAlign(HAlign_Left)
				.VAlign(VAlign_Center)
				.Padding(FMargin(120.f, 0.f, 120.f, 80.f))
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left).Padding(6.f, 0.f, 0.f, 18.f)
					[
						SNew(SBox).WidthOverride(96.f).HeightOverride(6.f)
						[
							SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(Record)
						]
					]
					+ SVerticalBox::Slot().AutoHeight()
					[
						SNew(STextBlock).Text(Str(TEXT("GAME_TITLE"))).Font(Font(96.f)).ColorAndOpacity(Ink)
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(6.f, 8.f, 0.f, 0.f)
					[
						SNew(STextBlock).Text(Str(TEXT("GAME_TAGLINE"))).Font(Font(28.f, "Regular")).ColorAndOpacity(Record)
					]
				]
				+ SOverlay::Slot()
				.HAlign(HAlign_Right)
				.VAlign(VAlign_Bottom)
				.Padding(FMargin(0.f, 0.f, 56.f, 48.f))
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 14.f, 0.f)
					[
						SNew(SCircularThrobber).Radius(12.f)
					]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
					[
						// 문자열 테이블에 없는 짧은 안내 — 엔진 초기화 중이라 게임 문자열 시스템을 기다리지 않습니다.
						SNew(STextBlock).Text(NSLOCTEXT("FPGBoot", "Starting", "시작하는 중…")).Font(Font(22.f, "Regular")).ColorAndOpacity(InkSub)
					]
				]
			];
	}
}

class FFPGStartupModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		if (!IsMoviePlayerEnabled() || IsRunningDedicatedServer()) { return; }

		FLoadingScreenAttributes Attr;
		Attr.bAutoCompleteWhenLoadingCompletes = true;
		// 엔진 초기화가 빨리 끝나도 깜빡이지 않게 최소 표시 시간 (UX 값)
		Attr.MinimumLoadingScreenDisplayTime = 1.0f;
		Attr.WidgetLoadingScreen = FPGBoot::MakeScreen();
		GetMoviePlayer()->SetupLoadingScreen(Attr);
	}

	virtual bool IsGameModule() const override { return true; }
};

IMPLEMENT_MODULE(FFPGStartupModule, FPGStartup);
