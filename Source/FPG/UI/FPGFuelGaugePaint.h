// FPG — 로딩바 "연료 게이지" 그리기 (D-58).
//
// 부팅 화면(FPGStartup 모듈, MoviePlayer Slate)과 맵 로딩 화면(UFPGLoadingWidget)이 같은 모양을 쓰도록
// SlateCore 만 쓰는 헤더 하나로 둡니다. FPGStartup 은 게임 모듈보다 먼저 뜨므로 이 파일만 상대 경로로 include 합니다
// — 그래서 여기에는 FPG 모듈의 다른 헤더(FPGHudStyle 등)를 넣지 마십시오. 색은 FPGHudStyle 값과 같게 맞춥니다.
//
// 모양: 어두운 연료 탱크 판 안에 칸 40개. 채워진 칸은 주황(빈 쪽) → 민트(가득) 로 바뀌고,
//       맨 앞 칸은 숨쉬듯 밝아지며, 채워진 구간을 따라 빛 띠가 흘러갑니다(주유 중). 아래에 1/4 눈금.

#pragma once

#include "CoreMinimal.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Rendering/DrawElements.h"

namespace FPGFuel
{
	inline FLinearColor Hex(const TCHAR* InHex, float Alpha = 1.f)
	{
		FLinearColor C = FLinearColor(FColor::FromHex(InHex));
		C.A = Alpha;
		return C;
	}

	constexpr int32 Cells = 40;

	/**
	 * Geo 영역 전체에 게이지를 그립니다. Fill 0~1, Time = 흐르는 빛·숨쉬기용 초, Opacity = 페이드.
	 * 반환: 다음 레이어.
	 */
	inline int32 Paint(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo, float Fill, float Time, float Opacity = 1.f)
	{
		const FVector2f Size = FVector2f(Geo.GetLocalSize());
		if (Size.X <= 4.f || Size.Y <= 4.f) { return Layer; }
		Fill = FMath::Clamp(Fill, 0.f, 1.f);
		auto A = [Opacity](FLinearColor C) { C.A *= Opacity; return C; };
		auto Box = [&](const FVector2f& Pos, const FVector2f& Sz, const FLinearColor& Color, float R, int32 L,
			const FLinearColor& Outline = FLinearColor::Transparent, float OutlineW = 0.f)
		{
			FSlateRoundedBoxBrush Brush(FLinearColor::White, R);
			Brush.OutlineSettings.Color = FSlateColor(A(Outline));
			Brush.OutlineSettings.Width = OutlineW;
			FSlateDrawElement::MakeBox(Out, L, Geo.ToPaintGeometry(Sz, FSlateLayoutTransform(Pos)), &Brush, ESlateDrawEffect::None, A(Color));
		};

		const float TickH = 7.f;                       // 아래 눈금 자리
		const float TankH = Size.Y - TickH;
		// 1) 탱크 판
		Box(FVector2f(0.f, 0.f), FVector2f(Size.X, TankH), Hex(TEXT("061222"), 0.78f), 6.f, Layer, Hex(TEXT("FFFFFF"), 0.28f), 1.f);

		// 2) 칸
		const float Pad = 5.f, Gap = 3.f;
		const float InnerW = Size.X - Pad * 2.f;
		const float CellW = (InnerW - Gap * (Cells - 1)) / Cells;
		const float CellH = TankH - Pad * 2.f;
		const FLinearColor Low = Hex(TEXT("FF8A1F")), Mid = Hex(TEXT("FFC23D")), High = Hex(TEXT("4BE3C1"));
		const float Exact = Fill * Cells;
		const int32 Full = FMath::FloorToInt(Exact);
		const float Breath = 0.5f + 0.5f * FMath::Sin(Time * 6.f);
		for (int32 i = 0; i < Cells; ++i)
		{
			const FVector2f P(Pad + i * (CellW + Gap), Pad);
			Box(P, FVector2f(CellW, CellH), Hex(TEXT("FFFFFF"), 0.07f), 1.5f, Layer + 1);
			float Part = i < Full ? 1.f : (i == Full ? Exact - Full : 0.f);
			if (Part <= 0.f) { continue; }
			// 채움 색 — 게이지 위치 기준 (주황 → 금색 → 민트)
			const float U = (i + 0.5f) / Cells;
			FLinearColor C = U < 0.5f ? FMath::Lerp(Low, Mid, U * 2.f) : FMath::Lerp(Mid, High, (U - 0.5f) * 2.f);
			const bool bLead = (i == Full) || (i == Full - 1 && Exact - Full < 0.05f);
			if (bLead && Fill < 1.f)
			{
				C = FMath::Lerp(C, FLinearColor::White, 0.25f + 0.35f * Breath);
			}
			Box(P, FVector2f(CellW * Part, CellH), C, 1.5f, Layer + 2);
		}

		// 3) 흐르는 빛 띠 (주유 중) — 채워진 구간 안에서만 왼쪽 → 오른쪽
		const float FilledW = InnerW * Fill;
		if (FilledW > 12.f && Fill < 1.f)
		{
			const float BandW = FMath::Min(90.f, FilledW);
			const float Travel = FilledW + BandW;
			const float X = FMath::Fmod(Time * 260.f, Travel) - BandW;
			const float X0 = FMath::Max(X, 0.f), X1 = FMath::Min(X + BandW, FilledW);
			if (X1 > X0)
			{
				TArray<FSlateGradientStop> Stops;
				const float Mid0 = (X + BandW * 0.5f) - X0;
				Stops.Add(FSlateGradientStop(FVector2f(0.f, 0.f), A(Hex(TEXT("FFFFFF"), 0.f))));
				Stops.Add(FSlateGradientStop(FVector2f(FMath::Clamp(Mid0, 0.f, X1 - X0), 0.f), A(Hex(TEXT("FFFFFF"), 0.35f))));
				Stops.Add(FSlateGradientStop(FVector2f(X1 - X0, 0.f), A(Hex(TEXT("FFFFFF"), 0.f))));
				FSlateDrawElement::MakeGradient(Out, Layer + 3,
					Geo.ToPaintGeometry(FVector2f(X1 - X0, CellH), FSlateLayoutTransform(FVector2f(Pad + X0, Pad))),
					MoveTemp(Stops), Orient_Vertical);
			}
		}

		// 4) 아래 눈금 (E · 1/4 · 1/2 · 3/4 · F)
		for (int32 k = 0; k <= 4; ++k)
		{
			const float X = Pad + InnerW * k / 4.f;
			const float Hk = (k % 2 == 0) ? TickH : TickH * 0.6f;
			Box(FVector2f(X - 1.f, TankH), FVector2f(2.f, Hk), Hex(TEXT("FFFFFF"), 0.55f), 0.f, Layer + 1);
		}
		return Layer + 4;
	}
}
