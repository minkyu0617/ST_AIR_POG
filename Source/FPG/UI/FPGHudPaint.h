// FPG — HUD 벡터 그리기 도우미 (NativePaint 용).
//
// 원래 FPGHudWidget.cpp 안에만 있던 선·원·글자 그리기를 꺼냈습니다 (D-50).
// 인게임 HUD(미니맵·자세계) · 전체 지도(M) · 신호 휠이 같은 붓을 씁니다.
// 모듈이 unity 빌드를 쓰지 않으므로(FPG.Build.cs) cpp 마다 `using namespace FPGHudPaint;` 해도 안전합니다.

#pragma once

#include "CoreMinimal.h"
#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Layout/Geometry.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"

namespace FPGHudPaint
{
	inline FSlateBrush RoundedBrush(const FLinearColor& Fill, float Radius,
		const FLinearColor& Outline = FLinearColor::Transparent, float OutlineWidth = 0.f)
	{
		FSlateRoundedBoxBrush Brush(Fill, Radius);
		Brush.OutlineSettings.Color = FSlateColor(Outline);
		Brush.OutlineSettings.Width = OutlineWidth;
		return Brush;
	}

	inline const FSlateBrush* WhiteBrush()
	{
		static const FSlateColorBrush Brush(FLinearColor::White);
		return &Brush;
	}

	inline FPaintGeometry PaintAt(const FGeometry& Geo, const FVector2f& Pos, const FVector2f& Size)
	{
		return Geo.ToPaintGeometry(Size, FSlateLayoutTransform(Pos));
	}

	inline void Poly(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo,
		TArray<FVector2f> Pts, const FLinearColor& Color, float Thickness)
	{
		FSlateDrawElement::MakeLines(Out, Layer, Geo.ToPaintGeometry(), MoveTemp(Pts),
			ESlateDrawEffect::None, Color, true, Thickness);
	}

	inline void Line(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo,
		const FVector2f& A, const FVector2f& B, const FLinearColor& Color, float Thickness)
	{
		Poly(Out, Layer, Geo, { A, B }, Color, Thickness);
	}

	inline void Circle(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo,
		const FVector2f& C, float R, const FLinearColor& Color, float Thickness, int32 Segments = 48)
	{
		TArray<FVector2f> Pts;
		Pts.Reserve(Segments + 1);
		for (int32 i = 0; i <= Segments; ++i)
		{
			const float A = 2.f * PI * i / Segments;
			Pts.Add(C + FVector2f(FMath::Cos(A), FMath::Sin(A)) * R);
		}
		Poly(Out, Layer, Geo, MoveTemp(Pts), Color, Thickness);
	}

	inline void Box(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo,
		const FVector2f& Pos, const FVector2f& Size, const FLinearColor& Color)
	{
		FSlateDrawElement::MakeBox(Out, Layer, PaintAt(Geo, Pos, Size), WhiteBrush(), ESlateDrawEffect::None, Color);
	}

	/** 둥근 판 — MakeBox 는 브러시 TintColor 를 곱하지 않으므로 색을 직접 넘깁니다 (2026-12-01 흰 원 버그). */
	inline void RoundBox(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo,
		const FVector2f& Pos, const FVector2f& Size, const FSlateBrush& Brush)
	{
		FSlateDrawElement::MakeBox(Out, Layer, PaintAt(Geo, Pos, Size), &Brush, ESlateDrawEffect::None, Brush.TintColor.GetSpecifiedColor());
	}

	inline FVector2f MeasureText(const FString& Str, const FSlateFontInfo& FontInfo)
	{
		if (!FSlateApplication::IsInitialized()) { return FVector2f::ZeroVector; }
		const TSharedRef<FSlateFontMeasure> Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
		return FVector2f(Measure->Measure(Str, FontInfo));
	}

	inline void Text(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo, const FString& Str,
		const FVector2f& Pos, const FSlateFontInfo& FontInfo, const FLinearColor& Color, float AlignX = 0.f, float AlignY = 0.f)
	{
		const FVector2f Size = MeasureText(Str, FontInfo);
		const FVector2f TopLeft = Pos - FVector2f(Size.X * AlignX, Size.Y * AlignY);
		FSlateDrawElement::MakeText(Out, Layer, PaintAt(Geo, TopLeft, Size + FVector2f(4.f, 4.f)), Str, FontInfo,
			ESlateDrawEffect::None, Color);
	}

	/** 화면 좌표(y 아래) 기준 회전. Deg 양수 = 시계 방향. */
	inline FVector2f Rotate(const FVector2f& V, float Deg)
	{
		const float R = FMath::DegreesToRadians(Deg);
		const float C = FMath::Cos(R), S = FMath::Sin(R);
		return FVector2f(V.X * C - V.Y * S, V.X * S + V.Y * C);
	}
}
