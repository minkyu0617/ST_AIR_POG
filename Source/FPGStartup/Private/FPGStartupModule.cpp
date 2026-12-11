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
#include "Brushes/SlateDynamicImageBrush.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

// 연료 게이지 그리기 — 게임 모듈 쪽 헤더지만 SlateCore 만 씁니다 (파일 머리 주석 참고).
#include "../../FPG/UI/FPGFuelGaugePaint.h"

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

	/** 부팅 화면이 만들어진 시각 — 게이지 진행·흐르는 빛의 기준. */
	double StartSeconds = 0.0;

	/** 아래쪽 어둡게 — 위는 투명, 아래로 갈수록 남색. */
	class SBottomShade : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SBottomShade) {}
		SLATE_END_ARGS()
		void Construct(const FArguments&) {}
		virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(1.f, 1.f); }
		virtual int32 OnPaint(const FPaintArgs&, const FGeometry& Geo, const FSlateRect&,
			FSlateWindowElementList& Out, int32 LayerId, const FWidgetStyle&, bool) const override
		{
			const float H = Geo.GetLocalSize().Y;
			TArray<FSlateGradientStop> Stops;
			Stops.Add(FSlateGradientStop(FVector2f(0.f, 0.f), FLinearColor(0.004f, 0.012f, 0.03f, 0.f)));
			Stops.Add(FSlateGradientStop(FVector2f(0.f, H),   FLinearColor(0.004f, 0.012f, 0.03f, 0.72f)));
			FSlateDrawElement::MakeGradient(Out, LayerId, Geo.ToPaintGeometry(), MoveTemp(Stops), Orient_Horizontal);
			return LayerId + 1;
		}
	};

	FSlateFontInfo Font(float Px, const char* Weight = "Bold")
	{
		return FCoreStyle::GetDefaultFontStyle(Weight, FMath::RoundToInt(Px * 0.75f));
	}

	/** 연료 게이지 로딩바 (D-58) — 그림은 FPGFuelGaugePaint.h, 진행은 시간 기준 (아래 BootFill). */
	class SFuelGauge : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SFuelGauge) {}
			SLATE_ATTRIBUTE(float, Fill)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs) { Fill = InArgs._Fill; }

		virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(600.f, 34.f); }

		virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geo, const FSlateRect& Cull,
			FSlateWindowElementList& Out, int32 LayerId, const FWidgetStyle& Style, bool bParentEnabled) const override
		{
			return FPGFuel::Paint(Out, LayerId, Geo, Fill.Get(), static_cast<float>(FPlatformTime::Seconds() - StartSeconds));
		}

	private:
		TAttribute<float> Fill;
	};

	/**
	 * 부팅 진행률. 엔진 초기화는 진행 정도를 알려 주지 않으므로 시간으로 추정합니다 —
	 * 처음엔 빨리, 갈수록 천천히 차서 95% 에 다가가고, 초기화가 끝나면 화면이 바로 넘어갑니다.
	 */
	float BootFill()
	{
		const float T = static_cast<float>(FPlatformTime::Seconds() - StartSeconds);
		return 0.95f * (1.f - FMath::Exp(-T / 2.4f));
	}

	/** 배경 그림 — 타이틀 3번(새벽 이착륙장)과 같은 그림. 엔진 에셋 시스템이 뜨기 전이라 .uasset 대신 PNG 파일을 직접 읽습니다. */
	TSharedPtr<FSlateDynamicImageBrush> ArtBrush;
	TSharedPtr<FSlateDynamicImageBrush> EmblemBrush;

	/**
	 * 제목을 두 줄로 — 가운데 작은 단어(OF·THE·A·AN)까지 첫 줄, 나머지 둘째 줄.
	 * "Legend of the Air Force" → "LEGEND OF THE" / "AIR FORCE". 타이틀 화면 FPGTitle::SplitLogo 와 같은 규칙.
	 */
	void SplitTitle(const FString& Title, FString& OutLine1, FString& OutLine2)
	{
		TArray<FString> Words;
		Title.ToUpper().ParseIntoArrayWS(Words);
		auto Small = [](const FString& W) { return W == TEXT("OF") || W == TEXT("THE") || W == TEXT("A") || W == TEXT("AN"); };
		int32 Last = INDEX_NONE;
		for (int32 i = 1; i + 1 < Words.Num(); ++i)
		{
			if (Small(Words[i])) { Last = i; }
			else if (Last != INDEX_NONE) { break; }
		}
		OutLine1.Reset(); OutLine2.Reset();
		for (int32 i = 0; i < Words.Num(); ++i)
		{
			FString& L = (Last == INDEX_NONE || i <= Last) ? OutLine1 : OutLine2;
			L += (L.IsEmpty() ? TEXT("") : TEXT(" ")) + Words[i];
		}
	}

	TSharedRef<SWidget> MakeScreen()
	{
		StartSeconds = FPlatformTime::Seconds();
		const FString ArtPath = FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir() / TEXT("Splash/BootArt.png"));
		const bool bArt = FPaths::FileExists(ArtPath);
		if (bArt)
		{
			ArtBrush = MakeShared<FSlateDynamicImageBrush>(FName(*ArtPath), FVector2D(1920.f, 1080.f));
		}
		const FLinearColor Steel = FLinearColor::FromSRGBColor(FColor::FromHex(TEXT("4E5C72")));
		const FLinearColor Amber = FLinearColor::FromSRGBColor(FColor::FromHex(TEXT("FFC23D")));

		// 문양(날개 달린 별) — Tools/make_emblem.py 가 타이틀 화면 도안과 같게 만든 PNG
		const FString EmblemPath = FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir() / TEXT("Splash/Emblem.png"));
		if (FPaths::FileExists(EmblemPath))
		{
			EmblemBrush = MakeShared<FSlateDynamicImageBrush>(FName(*EmblemPath), FVector2D(400.f, 290.f));
		}
		FSlateFontInfo LabelF = Font(24.f, "Bold");
		LabelF.LetterSpacing = 200;

		TSharedRef<SOverlay> Root = SNew(SOverlay);
		// 1) 배경 — 그림이 없으면 예전 밤색
		Root->AddSlot()
		[
			SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(Night).Padding(0.f)
		];
		if (bArt)
		{
			Root->AddSlot()
			[
				SNew(SScaleBox).Stretch(EStretch::ScaleToFill)
				[
					SNew(SImage).Image(ArtBrush.Get())
				]
			];
		}
		// 2) 아래 어둡게 — 연료 게이지·글자가 밝은 활주로 위에서도 읽히게
		Root->AddSlot().VAlign(VAlign_Bottom)
		[
			SNew(SBox).HeightOverride(420.f)
			[
				SNew(SBottomShade)
			]
		];
		// 3) 문양 + 제목 두 줄 — 타이틀 3번(DAWN) 배치와 같게 (D-59). "LEGEND OF THE" / "AIR FORCE"
		{
			FString Line1, Line2;
			SplitTitle(Str(TEXT("GAME_TITLE")).ToString(), Line1, Line2);
			FSlateFontInfo F1 = Font(104.f, "Medium");
			F1.LetterSpacing = 60;
			F1.OutlineSettings.OutlineSize = 2;
			F1.OutlineSettings.OutlineColor = FLinearColor(1.f, 1.f, 1.f, 0.55f);
			FSlateFontInfo F2 = F1;
			F2.Size = FMath::RoundToInt(124.f * 0.75f);
			const FLinearColor TitleColor = bArt ? Steel : Ink;
			const FLinearColor Shade(1.f, 1.f, 1.f, bArt ? 0.35f : 0.f);

			TSharedRef<SVerticalBox> Logo = SNew(SVerticalBox);
			if (EmblemBrush.IsValid())
			{
				Logo->AddSlot().AutoHeight().HAlign(HAlign_Center)
				[
					SNew(SImage).Image(EmblemBrush.Get())
				];
			}
			Logo->AddSlot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, EmblemBrush.IsValid() ? -44.f : 0.f, 0.f, 0.f)
			[
				SNew(STextBlock).Text(FText::FromString(Line1)).Font(F1).ColorAndOpacity(TitleColor)
					.LineHeightPercentage(0.9f).ShadowOffset(FVector2D(0.f, -2.f)).ShadowColorAndOpacity(Shade)
			];
			if (!Line2.IsEmpty())
			{
				Logo->AddSlot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, -10.f, 0.f, 0.f)
				[
					SNew(STextBlock).Text(FText::FromString(Line2)).Font(F2).ColorAndOpacity(TitleColor)
						.LineHeightPercentage(0.9f).ShadowOffset(FVector2D(0.f, -2.f)).ShadowColorAndOpacity(Shade)
				];
			}
			Root->AddSlot().HAlign(HAlign_Center).VAlign(VAlign_Top).Padding(FMargin(0.f, EmblemBrush.IsValid() ? 18.f : 250.f, 0.f, 0.f))
			[
				Logo
			];
		}
		// 4) 연료 게이지 — 아래 가운데
		Root->AddSlot().HAlign(HAlign_Center).VAlign(VAlign_Bottom).Padding(FMargin(0.f, 0.f, 0.f, 72.f))
		[
			SNew(SBox).WidthOverride(1080.f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 10.f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom).Padding(0.f, 0.f, 18.f, 0.f)
					[
						SNew(STextBlock).Text(NSLOCTEXT("FPGBoot", "Fuel", "FUEL")).Font(LabelF).ColorAndOpacity(Amber)
							.ShadowOffset(FVector2D(0.f, 1.5f)).ShadowColorAndOpacity(FLinearColor(0.f, 0.f, 0.f, 0.6f))
					]
					+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Bottom)
					[
						// 문자열 테이블에 없는 짧은 안내 — 엔진 초기화 중이라 게임 문자열 시스템을 기다리지 않습니다.
						SNew(STextBlock).Text(NSLOCTEXT("FPGBoot", "Starting", "연료 충전 중 · 시작하는 중…")).Font(Font(22.f, "Regular")).ColorAndOpacity(Ink)
							.ShadowOffset(FVector2D(0.f, 1.5f)).ShadowColorAndOpacity(FLinearColor(0.f, 0.f, 0.f, 0.6f))
					]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom)
					[
						SNew(STextBlock)
							.Text_Lambda([]() { return FText::Format(NSLOCTEXT("FPGBoot", "Pct", "{0}%"), FText::AsNumber(FMath::FloorToInt(BootFill() * 100.f))); })
							.Font(Font(30.f)).ColorAndOpacity(Ink)
							.ShadowOffset(FVector2D(0.f, 1.5f)).ShadowColorAndOpacity(FLinearColor(0.f, 0.f, 0.f, 0.6f))
					]
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Top).Padding(0.f, 4.f, 12.f, 0.f)
					[
						SNew(STextBlock).Text(NSLOCTEXT("FPGBoot", "Empty", "E")).Font(Font(22.f)).ColorAndOpacity(InkSub)
					]
					+ SHorizontalBox::Slot().FillWidth(1.f)
					[
						SNew(SBox).HeightOverride(34.f)
						[
							SNew(SFuelGauge).Fill_Static(&BootFill)
						]
					]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Top).Padding(12.f, 4.f, 0.f, 0.f)
					[
						SNew(STextBlock).Text(NSLOCTEXT("FPGBoot", "FullMark", "F")).Font(Font(22.f)).ColorAndOpacity(InkSub)
					]
				]
			]
		];
		return Root;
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
#if !UE_BUILD_SHIPPING
		// 촬영용 (Tools/capture_boot.ps1) — 부팅 화면을 N 초 붙잡아 둠
		float Hold = 0.f;
		if (FParse::Value(FCommandLine::Get(), TEXT("FPGBootHold="), Hold)) { Attr.MinimumLoadingScreenDisplayTime = Hold; }
#endif
		Attr.WidgetLoadingScreen = FPGBoot::MakeScreen();
		GetMoviePlayer()->SetupLoadingScreen(Attr);
	}

	virtual bool IsGameModule() const override { return true; }
};

IMPLEMENT_MODULE(FFPGStartupModule, FPGStartup);
