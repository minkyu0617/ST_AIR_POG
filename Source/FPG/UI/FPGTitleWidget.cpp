#include "UI/FPGTitleWidget.h"

#include "UI/FPGMenuWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Image.h"
#include "Components/ScaleBox.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/Texture2D.h"
#include "Framework/Application/SlateApplication.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Parse.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/CoreStyle.h"

#define LOCTEXT_NAMESPACE "FPGTitle"

using namespace FPGHud;
using namespace FPGUi;

// ─────────────────────────────────────────────────────────────
// 설정 · 제목 나누기
// ─────────────────────────────────────────────────────────────

namespace FPGTitle
{
	static FString ReadSetting(const TCHAR* Key, const TCHAR* CmdKey, const TCHAR* Default)
	{
		FString V;
		if (FParse::Value(FCommandLine::Get(), CmdKey, V)) { return V.ToUpper(); }
		if (GConfig && GConfig->GetString(TEXT("FPG.Title"), Key, V, GGameIni) && !V.IsEmpty()) { return V.ToUpper(); }
		return Default;
	}

	EFPGTitleStyle ConfiguredStyle()
	{
		const FString S = ReadSetting(TEXT("Style"), TEXT("FPGTitleStyle="), TEXT("BATTLE"));
		if (S == TEXT("DAWN"))  { return EFPGTitleStyle::Dawn; }
		if (S == TEXT("SPACE")) { return EFPGTitleStyle::Space; }
		return EFPGTitleStyle::Battle;
	}

	EFPGTitleLogo ConfiguredLogo()
	{
		return ReadSetting(TEXT("Logo"), TEXT("FPGTitleLogo="), TEXT("FULL")) == TEXT("SHORT") ? EFPGTitleLogo::Short : EFPGTitleLogo::Full;
	}

	const TCHAR* StyleName(EFPGTitleStyle S)
	{
		switch (S)
		{
		case EFPGTitleStyle::Dawn:  return TEXT("DAWN");
		case EFPGTitleStyle::Space: return TEXT("SPACE");
		default:                    return TEXT("BATTLE");
		}
	}

	const TCHAR* LogoName(EFPGTitleLogo L) { return L == EFPGTitleLogo::Short ? TEXT("SHORT") : TEXT("FULL"); }

	static bool IsSmallWord(const FString& W)
	{
		return W == TEXT("OF") || W == TEXT("THE") || W == TEXT("A") || W == TEXT("AN");
	}

	FLogoLines SplitLogo(const FString& Title)
	{
		TArray<FString> Words;
		Title.ToUpper().ParseIntoArrayWS(Words);
		FLogoLines L;
		// 가운데의 작은 단어 묶음을 찾음 (첫 단어·끝 단어는 제외)
		int32 First = INDEX_NONE, Last = INDEX_NONE;
		for (int32 i = 1; i + 1 < Words.Num(); ++i)
		{
			if (IsSmallWord(Words[i]))
			{
				if (First == INDEX_NONE) { First = i; }
				Last = i;
			}
			else if (First != INDEX_NONE) { break; }
		}
		if (First == INDEX_NONE)
		{
			L.Big1 = FString::Join(Words, TEXT(" "));
			return L;
		}
		auto JoinRange = [&Words](int32 A, int32 B)
		{
			FString S;
			for (int32 i = A; i <= B; ++i) { S += (i > A ? TEXT(" ") : TEXT("")) + Words[i]; }
			return S;
		};
		L.Big1 = JoinRange(0, First - 1);
		L.Small = JoinRange(First, Last);
		L.Big2 = JoinRange(Last + 1, Words.Num() - 1);
		return L;
	}

	FString Abbreviation(const FString& Title)
	{
		TArray<FString> Words;
		Title.ToUpper().ParseIntoArrayWS(Words);
		FString A;
		for (const FString& W : Words)
		{
			if (!IsSmallWord(W) && !W.IsEmpty()) { A.AppendChar(W[0]); }
		}
		return A;
	}
}

// ─────────────────────────────────────────────────────────────
// 장식 (엠블럼 · 반짝이 선 · 아래 어둡게)
// ─────────────────────────────────────────────────────────────

namespace
{
	struct FTitlePoly
	{
		FSlateWindowElementList& Out;
		const FGeometry& Geo;
		int32 Layer;
		FSlateResourceHandle Handle;

		FTitlePoly(FSlateWindowElementList& InOut, const FGeometry& InGeo, int32 InLayer)
			: Out(InOut), Geo(InGeo), Layer(InLayer)
		{
			Handle = FSlateApplication::Get().GetRenderer()->GetResourceHandle(*FCoreStyle::Get().GetBrush(TEXT("GenericWhiteBox")));
		}

		/** 볼록 다각형 — 꼭짓점마다 색 (위아래 금속 그라데이션용). */
		void Fill(const TArray<FVector2f>& Pts, TFunctionRef<FLinearColor(const FVector2f&)> ColorAt) const
		{
			if (Pts.Num() < 3) { return; }
			TArray<FSlateVertex> V;
			TArray<SlateIndex> I;
			const FSlateRenderTransform& RT = Geo.GetAccumulatedRenderTransform();
			for (const FVector2f& P : Pts)
			{
				V.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(RT, P, FVector2f(0.5f, 0.5f), ColorAt(P).ToFColor(true)));
			}
			for (int32 k = 1; k + 1 < Pts.Num(); ++k)
			{
				I.Add(0); I.Add(static_cast<SlateIndex>(k)); I.Add(static_cast<SlateIndex>(k + 1));
			}
			FSlateDrawElement::MakeCustomVerts(Out, Layer, Handle, V, I, nullptr, 0, 0);
		}

		void Outline(const TArray<FVector2f>& Pts, const FLinearColor& C, float Thick) const
		{
			TArray<FVector2f> P = Pts;
			P.Add(Pts[0]);
			FSlateDrawElement::MakeLines(Out, Layer + 1, Geo.ToPaintGeometry(), P, ESlateDrawEffect::None, C, true, Thick);
		}
	};
}

int32 UFPGTitleDecor::NativePaint(const FPaintArgs& Args, const FGeometry& Geo,
	const FSlateRect& MyCullingRect, FSlateWindowElementList& Out,
	int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	const FVector2f Size = FVector2f(Geo.GetLocalSize());
	if (Size.X <= 0.f || Size.Y <= 0.f) { return LayerId; }
	const float W = Size.X, H = Size.Y;
	const float Cx = W * 0.5f;

	// 1) 아래 어둡게 — PRESS START·저작권이 그림 위에서 읽히게. 새벽은 밝은 그림이라 약하게.
	{
		const float Dark = Style == EFPGTitleStyle::Dawn ? 0.30f : 0.62f;
		const FLinearColor Base = Style == EFPGTitleStyle::Dawn ? Hex(TEXT("1A2433")) : Hex(TEXT("02060E"));
		TArray<FSlateGradientStop> Stops;
		Stops.Add(FSlateGradientStop(FVector2f(0.f, H * 0.62f), FLinearColor(Base.R, Base.G, Base.B, 0.f)));
		Stops.Add(FSlateGradientStop(FVector2f(0.f, H),         FLinearColor(Base.R, Base.G, Base.B, Dark)));
		FSlateDrawElement::MakeGradient(Out, LayerId, Geo.ToPaintGeometry(), MoveTemp(Stops), Orient_Horizontal);
		if (Style != EFPGTitleStyle::Dawn)
		{
			TArray<FSlateGradientStop> Top;
			Top.Add(FSlateGradientStop(FVector2f(0.f, 0.f),       FLinearColor(Base.R, Base.G, Base.B, 0.35f)));
			Top.Add(FSlateGradientStop(FVector2f(0.f, H * 0.18f), FLinearColor(Base.R, Base.G, Base.B, 0.f)));
			FSlateDrawElement::MakeGradient(Out, LayerId, Geo.ToPaintGeometry(), MoveTemp(Top), Orient_Horizontal);
		}
	}

	FTitlePoly Poly(Out, Geo, LayerId + 2);
	auto Glow = [&](const FVector2f& C, float R, const FLinearColor& Color, int32 Layer)
	{
		const FSlateRoundedBoxBrush Brush(FLinearColor::White, R);
		FSlateDrawElement::MakeBox(Out, Layer, Geo.ToPaintGeometry(FVector2f(R * 2.f, R * 2.f), FSlateLayoutTransform(C - FVector2f(R, R))),
			&Brush, ESlateDrawEffect::None, Color);
	};

	// 1-2) 전투 배경 — 제목 뒤 역광 (시안 글자를 지운 자리를 부드러운 빛으로 덮음). 옅은 둥근 띠를 겹겹이 쌓아 가장자리를 흐림
	if (Style == EFPGTitleStyle::Battle)
	{
		const FVector2f GC(Cx, 470.f);
		for (int32 k = 0; k < 14; ++k)
		{
			const float R = 300.f - k * 19.f;
			const FVector2f Half(R * 1.55f, R * 0.95f);
			const FSlateRoundedBoxBrush Brush(FLinearColor::White, Half.Y);
			FSlateDrawElement::MakeBox(Out, LayerId + 1, Geo.ToPaintGeometry(Half * 2.f, FSlateLayoutTransform(GC - Half)),
				&Brush, ESlateDrawEffect::None, Hex(TEXT("FFF0DA"), 0.045f));
		}
	}

	// 2) 엠블럼 — 가운데 뾰족한 첨탑 + 별 + 양쪽 세 깃 날개 (오리지널 도안, 시안 C/D 구성 참고)
	if (EmblemY > 0.f)
	{
		const bool bDawn = Style == EFPGTitleStyle::Dawn;
		const FLinearColor Light = bDawn ? Hex(TEXT("A9B6C8")) : Hex(TEXT("E4EEF8"));
		const FLinearColor Dark  = bDawn ? Hex(TEXT("4A5A70")) : Hex(TEXT("7C93B0"));
		const FLinearColor Edge  = bDawn ? Hex(TEXT("FFFFFF"), 0.55f) : Hex(TEXT("9FD4FF"), 0.75f);
		const FVector2f C(Cx, EmblemY);
		const float S = 1.15f;
		auto At = [&](float X, float Y) { return C + FVector2f(X, Y) * S; };
		auto Metal = [&](const FVector2f& P)
		{
			const float T = FMath::Clamp((P.Y - (C.Y - 120.f * S)) / (180.f * S), 0.f, 1.f);
			return FMath::Lerp(Light, Dark, T);
		};
		if (!bDawn)
		{
			// 둥근 판 하나는 테두리가 딱딱하게 보여서, 옅은 원을 여러 겹 겹쳐 가장자리를 흐림
			for (int32 k = 0; k < 8; ++k)
			{
				Glow(C, 190.f - k * 20.f, Hex(TEXT("7FC2FF"), 0.025f), LayerId + 1);
			}
		}
		// 날개 — 깃 3장씩, 위 깃이 가장 깁니다
		for (int32 Side = -1; Side <= 1; Side += 2)
		{
			for (int32 i = 0; i < 3; ++i)
			{
				const float Sx = static_cast<float>(Side);
				const float Len = 150.f - i * 30.f;
				const float Y0 = -14.f + i * 17.f;
				TArray<FVector2f> F = {
					At(Sx * 30.f, Y0),
					At(Sx * Len, Y0 - 34.f + i * 6.f),
					At(Sx * (Len - 18.f), Y0 - 20.f + i * 8.f),
					At(Sx * 34.f, Y0 + 12.f),
				};
				Poly.Fill(F, Metal);
				Poly.Outline(F, Edge, 1.2f);
			}
		}
		// 첨탑
		{
			TArray<FVector2f> K = { At(0.f, -125.f), At(24.f, -8.f), At(0.f, 30.f), At(-24.f, -8.f) };
			Poly.Fill(K, Metal);
			Poly.Outline(K, Edge, 1.4f);
		}
		// 별 (다섯 개 삼각 + 가운데 오각형)
		{
			const FVector2f SC = At(0.f, 34.f);
			const float Ro = 40.f * S, Ri = 16.f * S;
			TArray<FVector2f> Inner;
			for (int32 k = 0; k < 5; ++k)
			{
				const float A0 = FMath::DegreesToRadians(-90.f + k * 72.f);
				const float A1 = FMath::DegreesToRadians(-90.f + k * 72.f + 36.f);
				const float Am = FMath::DegreesToRadians(-90.f + k * 72.f - 36.f);
				const FVector2f Tip = SC + FVector2f(FMath::Cos(A0), FMath::Sin(A0)) * Ro;
				const FVector2f L = SC + FVector2f(FMath::Cos(Am), FMath::Sin(Am)) * Ri;
				const FVector2f R = SC + FVector2f(FMath::Cos(A1), FMath::Sin(A1)) * Ri;
				Poly.Fill({ Tip, R, L }, [](const FVector2f&) { return Hex(TEXT("F4F8FC")); });
				Inner.Add(R);
			}
			Poly.Fill(Inner, [](const FVector2f&) { return Hex(TEXT("F4F8FC")); });
		}
	}

	// 3) PRESS START 위아래 반짝이 선 (전투 시안) — 가운데가 밝고 양끝이 사라짐 + 가운데 마름모 반짝
	if (PromptY > 0.f && Style == EFPGTitleStyle::Battle)
	{
		const float A = 0.55f + 0.45f * Pulse;
		for (int32 Side = -1; Side <= 1; Side += 2)
		{
			const float Y = PromptY + Side * 38.f;
			const float Hw = PromptHalfWidth;
			TArray<FSlateGradientStop> Stops;
			Stops.Add(FSlateGradientStop(FVector2f(0.f, 0.f),       Hex(TEXT("7FD8FF"), 0.f)));
			Stops.Add(FSlateGradientStop(FVector2f(Hw * 0.6f, 0.f), Hex(TEXT("7FD8FF"), 0.55f * A)));
			Stops.Add(FSlateGradientStop(FVector2f(Hw, 0.f),        Hex(TEXT("E8FBFF"), 0.95f * A)));
			Stops.Add(FSlateGradientStop(FVector2f(Hw * 1.4f, 0.f), Hex(TEXT("7FD8FF"), 0.55f * A)));
			Stops.Add(FSlateGradientStop(FVector2f(Hw * 2.f, 0.f),  Hex(TEXT("7FD8FF"), 0.f)));
			FSlateDrawElement::MakeGradient(Out, LayerId + 1,
				Geo.ToPaintGeometry(FVector2f(Hw * 2.f, 2.f), FSlateLayoutTransform(FVector2f(Cx - Hw, Y - 1.f))),
				MoveTemp(Stops), Orient_Vertical);
			const FVector2f D(Cx, Y);
			const float R = 9.f;
			Poly.Fill({ D + FVector2f(0.f, -R), D + FVector2f(R * 0.45f, 0.f), D + FVector2f(0.f, R), D + FVector2f(-R * 0.45f, 0.f) },
				[A](const FVector2f&) { return FLinearColor(1.f, 1.f, 1.f, A); });
			Poly.Fill({ D + FVector2f(-R * 1.6f, 0.f), D + FVector2f(0.f, -R * 0.3f), D + FVector2f(R * 1.6f, 0.f), D + FVector2f(0.f, R * 0.3f) },
				[A](const FVector2f&) { return FLinearColor(1.f, 1.f, 1.f, 0.8f * A); });
		}
	}
	return LayerId + 3;
}

// ─────────────────────────────────────────────────────────────
// 타이틀 화면
// ─────────────────────────────────────────────────────────────

namespace
{
	FSlateFontInfo TitleFont(float Px, const char* Weight, int32 LetterSpacing = 0, int32 Outline = 0, const FLinearColor& OutlineColor = FLinearColor::Transparent)
	{
		FSlateFontInfo F = FCoreStyle::GetDefaultFontStyle(Weight, FMath::RoundToInt(Px * 0.75f));
		F.LetterSpacing = LetterSpacing;
		F.OutlineSettings.OutlineSize = Outline;
		F.OutlineSettings.OutlineColor = OutlineColor;
		return F;
	}

	UTextBlock* Centered(UWidgetTree* T, const FString& S, const FSlateFontInfo& F, const FLinearColor& C,
		const FVector2D& Shadow = FVector2D(0.f, 4.f), const FLinearColor& ShadowColor = Hex(TEXT("000814"), 0.6f))
	{
		UTextBlock* B = MakeText(T, FText::FromString(S), F, C);
		B->SetJustification(ETextJustify::Center);
		B->SetShadowOffset(Shadow);
		B->SetShadowColorAndOpacity(ShadowColor);
		return B;
	}

	UVerticalBoxSlot* AddCentered(UVerticalBox* V, UWidget* W, const FMargin& Pad = FMargin(0.f))
	{
		UVerticalBoxSlot* S = V->AddChildToVerticalBox(W);
		S->SetHorizontalAlignment(HAlign_Center);
		S->SetPadding(Pad);
		return S;
	}

	// 전투 시안의 남색 글자·금색 테
	const FLinearColor Navy = FPGHud::Hex(TEXT("1B2B4B"));
	const FLinearColor Gold = FPGHud::Hex(TEXT("D9B160"));
	const FLinearColor Cream = FPGHud::Hex(TEXT("F2E6C6"));
}

UWidget* UFPGTitleWidget::BuildLogo(UWidgetTree* T)
{
	const FString TitleStr = GameTitle().ToString();
	const FPGTitle::FLogoLines L = FPGTitle::SplitLogo(TitleStr);
	UVerticalBox* V = T->ConstructWidget<UVerticalBox>();

	auto TaglineBand = [&](const FText& Text, float Px, int32 Spacing)
	{
		UTextBlock* Tag = Centered(T, Text.ToString(), TitleFont(Px, "BoldCondensed", Spacing), Cream, FVector2D(0.f, 2.f));
		return MakePlate(T, Tag, FMargin(34.f, 6.f, 34.f, 8.f), Hex(TEXT("0B1630"), 0.88f), 2.f, Hex(TEXT("D9B160"), 0.55f), 1.5f);
	};

	if (Style == EFPGTitleStyle::Battle)
	{
		if (Logo == EFPGTitleLogo::Short)
		{
			// 시안 1 — 크게 LAF, 아래 전체 제목 띠
			UTextBlock* Big = Centered(T, FPGTitle::Abbreviation(TitleStr), TitleFont(330.f, "Black", 60, 6, Gold), Navy, FVector2D(0.f, 8.f));
			Big->SetLineHeightPercentage(0.9f);
			AddCentered(V, Big);
			AddCentered(V, TaglineBand(FText::FromString(TitleStr.ToUpper()), 64.f, 30), FMargin(0.f, -18.f, 0.f, 0.f));
		}
		else
		{
			// 시안 2 — LEGEND / OF THE / AIR FORCE + 부제 띠
			const FSlateFontInfo BigF = TitleFont(186.f, "Black", 20, 5, Gold);
			UTextBlock* A = Centered(T, L.Big1, BigF, Navy, FVector2D(0.f, 7.f));
			A->SetLineHeightPercentage(0.86f);
			AddCentered(V, A);
			if (!L.Small.IsEmpty())
			{
				AddCentered(V, Centered(T, L.Small, TitleFont(70.f, "Black", 40, 3, Gold), Navy, FVector2D(0.f, 4.f)), FMargin(0.f, -16.f, 0.f, -16.f));
			}
			if (!L.Big2.IsEmpty())
			{
				UTextBlock* B = Centered(T, L.Big2, BigF, Navy, FVector2D(0.f, 7.f));
				B->SetLineHeightPercentage(0.86f);
				AddCentered(V, B);
			}
			AddCentered(V, TaglineBand(Str(TEXT("TITLE_TAGLINE")), 40.f, 40), FMargin(0.f, 0.f, 0.f, 0.f));
		}
		return V;
	}

	// 새벽·우주 이착륙장 — 엠블럼 아래 금속 글자 두 줄 + 부제
	const bool bDawn = Style == EFPGTitleStyle::Dawn;
	const FLinearColor Steel = bDawn ? Hex(TEXT("4E5C72")) : Hex(TEXT("C9D8EA"));
	const FLinearColor Rim   = bDawn ? Hex(TEXT("FFFFFF"), 0.55f) : Hex(TEXT("6FB6FF"), 0.55f);
	const FLinearColor Shade = bDawn ? Hex(TEXT("FFFFFF"), 0.35f) : Hex(TEXT("000814"), 0.7f);
	const FVector2D ShadeOff = bDawn ? FVector2D(0.f, -2.f) : FVector2D(0.f, 4.f);
	if (Logo == EFPGTitleLogo::Short)
	{
		AddCentered(V, Centered(T, FPGTitle::Abbreviation(TitleStr), TitleFont(230.f, "Medium", 160, 2, Rim), Steel, ShadeOff, Shade));
		AddCentered(V, Centered(T, TitleStr.ToUpper(), TitleFont(44.f, "Medium", 220, 1, Rim), Steel, ShadeOff, Shade), FMargin(0.f, -10.f, 0.f, 0.f));
		return V;
	}
	const FString Line1 = L.Small.IsEmpty() ? L.Big1 : L.Big1 + TEXT(" ") + L.Small;
	const FSlateFontInfo F = TitleFont(104.f, "Medium", 60, 2, Rim);
	UTextBlock* A = Centered(T, Line1, F, Steel, ShadeOff, Shade);
	A->SetLineHeightPercentage(0.9f);
	AddCentered(V, A);
	if (!L.Big2.IsEmpty())
	{
		UTextBlock* B = Centered(T, L.Big2, TitleFont(124.f, "Medium", 60, 2, Rim), Steel, ShadeOff, Shade);
		B->SetLineHeightPercentage(0.9f);
		AddCentered(V, B, FMargin(0.f, -10.f, 0.f, 0.f));
	}
	AddCentered(V, Centered(T, Str(TEXT("TITLE_TAGLINE")).ToString(), TitleFont(34.f, "Medium", 90),
		bDawn ? Hex(TEXT("3E4A5C")) : Hex(TEXT("DCE8F6")), ShadeOff, Shade), FMargin(0.f, 6.f, 0.f, 0.f));
	return V;
}

void UFPGTitleWidget::BuildTree()
{
	Style = FPGTitle::ConfiguredStyle();
	Logo = FPGTitle::ConfiguredLogo();
	const bool bBattle = Style == EFPGTitleStyle::Battle;

	UWidgetTree* T = WidgetTree;
	UCanvasPanel* Root = T->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("TitleRoot"));
	T->RootWidget = Root;
	auto Fill = [Root](UWidget* W)
	{
		UCanvasPanelSlot* S = Root->AddChildToCanvas(W);
		S->SetAnchors(FAnchors(0.f, 0.f, 1.f, 1.f));
		S->SetOffsets(FMargin(0.f));
		return S;
	};

	// 1) 키아트 배경 — 화면을 채우도록 잘라 맞춤. 없으면 홈 화면 새벽 하늘.
	{
		auto Load = [](const FString& N)
		{
			return LoadObject<UTexture2D>(nullptr, *FString::Printf(TEXT("/Game/FPG/UI/Title/%s.%s"), *N, *N), nullptr, LOAD_NoWarn | LOAD_Quiet);
		};
		const FString Name = FString::Printf(TEXT("T_FPG_TitleArt_%s"), FPGTitle::StyleName(Style));
		// 약칭 로고 전용 그림이 있으면 그것 (지운 흔적이 LAF 글자 자리와 겹치는 판, 예: _BATTLE_SHORT)
		UTexture2D* Tex = Logo == EFPGTitleLogo::Short ? Load(Name + TEXT("_SHORT")) : nullptr;
		if (!Tex) { Tex = Load(Name); }
		if (Tex)
		{
			UImage* Img = T->ConstructWidget<UImage>();
			Img->SetBrushFromTexture(Tex, /*bMatchSize=*/true);
			UScaleBox* Box = T->ConstructWidget<UScaleBox>();
			Box->SetStretch(EStretch::ScaleToFill);
			Box->SetContent(Img);
			Art = Box;
			Fill(Box);
		}
		else
		{
			UE_LOG(LogTemp, Warning, TEXT("FPG Title: %s 없음 — Tools/import_title_art.ps1 을 돌리십시오. 새벽 하늘로 대신합니다."), *Name);
			Fill(CreateWidget<UFPGMenuBackdrop>(this, UFPGMenuBackdrop::StaticClass()));
		}
	}

	// 2) 장식 (아래 어둡게 · 엠블럼 · 반짝이 선)
	const float PromptY = 922.f;
	Decor = CreateWidget<UFPGTitleDecor>(this, UFPGTitleDecor::StaticClass());
	Decor->Style = Style;
	Decor->EmblemY = bBattle ? 0.f : 168.f;
	Decor->PromptY = PromptY;
	Decor->PromptHalfWidth = 300.f;
	Fill(Decor);

	// 3) 로고 — 전투는 화면 가운데 조금 위, 이착륙장은 엠블럼 아래
	UWidget* LogoW = BuildLogo(T);
	Content = LogoW;
	{
		UCanvasPanelSlot* S = Root->AddChildToCanvas(LogoW);
		S->SetAutoSize(true);
		if (bBattle)
		{
			S->SetAnchors(FAnchors(0.5f, 0.f));
			S->SetAlignment(FVector2D(0.5f, 0.5f));
			S->SetPosition(FVector2D(0.f, 500.f));
		}
		else
		{
			S->SetAnchors(FAnchors(0.5f, 0.f));
			S->SetAlignment(FVector2D(0.5f, 0.f));
			S->SetPosition(FVector2D(0.f, 300.f));
		}
	}

	// 4) PRESS START TO ENGAGE — 아래 가운데, 천천히 숨쉬듯 깜빡임
	{
		if (bBattle)
		{
			UTextBlock* P = Centered(T, Str(TEXT("TITLE_PRESS_START")).ToString(), TitleFont(44.f, "BoldCondensed", 30), Cream, FVector2D(0.f, 2.f), Hex(TEXT("000814"), 0.8f));
			Prompt = P;
		}
		else
		{
			UTextBlock* P = Centered(T, Str(TEXT("TITLE_PRESS_START")).ToString(), TitleFont(34.f, "Medium", 40), Ink(), FVector2D(0.f, 1.5f), Hex(TEXT("000814"), 0.5f));
			// 서리 유리 판 — 시안 C/D 의 둥근 버튼
			Prompt = MakePlate(T, P, FMargin(52.f, 16.f), Hex(TEXT("C8D6E6"), Style == EFPGTitleStyle::Dawn ? 0.30f : 0.18f), 14.f, Hex(TEXT("FFFFFF"), 0.55f), 1.5f);
		}
		UCanvasPanelSlot* S = Root->AddChildToCanvas(Prompt);
		S->SetAnchors(FAnchors(0.5f, 0.f));
		S->SetAlignment(FVector2D(0.5f, 0.5f));
		S->SetPosition(FVector2D(0.f, PromptY));
		S->SetAutoSize(true);
	}

	// 5) 저작권 줄 — 맨 아래 가운데
	{
		UTextBlock* C = Centered(T, Str(TEXT("COPYRIGHT_NOTICE")).ToString(), TitleFont(20.f, "Medium", 40),
			Style == EFPGTitleStyle::Dawn ? Hex(TEXT("F4F6FA")) : Hex(TEXT("C9D3DE")), FVector2D(0.f, 1.5f), Hex(TEXT("000814"), 0.6f));
		UCanvasPanelSlot* S = Root->AddChildToCanvas(C);
		S->SetAnchors(FAnchors(0.5f, 1.f));
		S->SetAlignment(FVector2D(0.5f, 1.f));
		S->SetPosition(FVector2D(0.f, -32.f));
		S->SetAutoSize(true);
	}

	// 6) 오른쪽 아래 — 빌드 표시 (스크린샷이 어느 단계인지 알 수 있게)
	{
		UTextBlock* B = MakeText(T, LOCTEXT("Build", "개발 빌드 · M1 수직 슬라이스"), Font(16.f), Hex(TEXT("BFD8EE"), 0.7f));
		UCanvasPanelSlot* S = Root->AddChildToCanvas(B);
		S->SetAnchors(FAnchors(1.f, 1.f));
		S->SetAlignment(FVector2D(1.f, 1.f));
		S->SetPosition(FVector2D(-32.f, -28.f));
		S->SetAutoSize(true);
	}
}

void UFPGTitleWidget::NativeConstruct()
{
	Super::NativeConstruct();
	SetIsFocusable(true);
}

void UFPGTitleWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	Time += InDeltaTime;

	// 처음 0.8초 — 배경이 먼저, 로고·안내가 뒤따라 떠오름
	const float Intro = FMath::Clamp(Time / IntroSec, 0.f, 1.f);
	const float Ease = 1.f - FMath::Square(1.f - Intro);
	if (Content)
	{
		Content->SetRenderOpacity(Ease);
		Content->SetRenderTranslation(FVector2D(0.f, 18.f * (1.f - Ease)));
	}
	// 배경은 아주 천천히 다가옴 (25초에 4%) — 멈춘 그림처럼 보이지 않게
	if (Art)
	{
		const float Zoom = 1.f + 0.04f * FMath::Clamp(Time / 25.f, 0.f, 1.f);
		Art->SetRenderTransformPivot(FVector2D(0.5f, 0.45f));
		Art->SetRenderScale(FVector2D(Zoom, Zoom));
	}
	// PRESS START — 2초 주기로 0.45 ~ 1.0 (soft pulse)
	const float Pulse = 0.5f + 0.5f * FMath::Cos(Time * UE_TWO_PI / 2.0f);
	if (Prompt)
	{
		Prompt->SetRenderOpacity(Ease * (0.45f + 0.55f * Pulse));
	}
	if (Decor)
	{
		Decor->Pulse = Pulse;
	}

	if (FadeLeft >= 0.f)
	{
		FadeLeft -= InDeltaTime;
		SetRenderOpacity(FMath::Clamp(FadeLeft / FadeSec, 0.f, 1.f));
		if (FadeLeft <= 0.f)
		{
			FadeLeft = -1.f;
			TFunction<void()> Fn = MoveTemp(OnContinue);
			OnContinue = nullptr;
			if (Fn) { Fn(); }
		}
	}
}

void UFPGTitleWidget::Continue()
{
	if (FadeLeft >= 0.f || !OnContinue) { return; }
	FadeLeft = FadeSec;
}

FReply UFPGTitleWidget::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	Continue();
	return FReply::Handled();
}

FReply UFPGTitleWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	Continue();
	return FReply::Handled();
}

#undef LOCTEXT_NAMESPACE
