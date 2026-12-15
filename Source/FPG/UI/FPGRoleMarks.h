// FPG — 전투 역할별 지도 마크 (D-70, 2026-12-07 "역할별 지도 마크 시안"). 미니맵 · 전체 지도 · 범례가 같은 그림을 씁니다.
//
//   모양 = 역할 (레이더 계기 · 쿠나이 · 폭탄+우박 · 입체 별 · 이중 방패), 색 = 편 (아군 네온 · 적 빨강 · 관전은 팀 색).
//   아이콘은 돌지 않고, 기수 방향은 부채꼴이 알려 줍니다. 치수는 시안의 ±12.5 좌표 그대로, Scale 로 키웁니다.

#pragma once

#include "CoreMinimal.h"
#include "UI/FPGHudPaint.h"
#include "UI/FPGHudStyle.h"
#include "UI/FPGHudWidget.h"
#include "UI/FPGSignalPaint.h"

namespace FPGRoleMarks
{
	inline EFPGMarkRole FromId(FName RoleId)
	{
		if (RoleId == TEXT("ROLE_SENTINEL"))  { return EFPGMarkRole::Sentinel; }
		if (RoleId == TEXT("ROLE_WRAITH"))    { return EFPGMarkRole::Wraith; }
		if (RoleId == TEXT("ROLE_HAILSTORM")) { return EFPGMarkRole::Hailstorm; }
		if (RoleId == TEXT("ROLE_VANGUARD"))  { return EFPGMarkRole::Vanguard; }
		if (RoleId == TEXT("ROLE_AEGIS"))     { return EFPGMarkRole::Aegis; }
		return EFPGMarkRole::None;
	}

	inline FLinearColor AllyColor()  { return FPGHud::Hex(TEXT("C8FF2E")); }
	inline FLinearColor EnemyColor() { return FPGHud::Hex(TEXT("FF3B30")); }
	inline FLinearColor DarkColor(float A = 1.f) { return FPGHud::Hex(TEXT("061222"), A); }
	inline FLinearColor DeadColor()  { return FPGHud::Hex(TEXT("7B8794")); }

	/** 가운데 점에서 부채꼴로 채움 (별·쿠나이처럼 오목한 모양도 됨) + 같은 색 가는 선으로 가장자리를 매끈하게. */
	inline void FanFill(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo, const FVector2f& Center, TArray<FVector2f> Pts,
		const FLinearColor& In, const FLinearColor& Rim, bool bClosed = true)
	{
		if (Pts.Num() < 2 || !FSlateApplication::IsInitialized()) { return; }
		if (bClosed) { Pts.Add(FVector2f(Pts[0])); }
		const FSlateResourceHandle Res = FSlateApplication::Get().GetRenderer()->GetResourceHandle(*FPGHudPaint::WhiteBrush());
		const FSlateRenderTransform& Xf = Geo.GetAccumulatedRenderTransform();
		TArray<FSlateVertex> V;
		TArray<SlateIndex> I;
		V.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(Xf, Center, FVector2f(0.5f, 0.5f), In.ToFColor(true)));
		for (const FVector2f& P : Pts) { V.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(Xf, P, FVector2f(0.5f, 0.5f), Rim.ToFColor(true))); }
		for (int32 k = 1; k + 1 < V.Num(); ++k) { I.Append({ SlateIndex(0), SlateIndex(k), SlateIndex(k + 1) }); }
		FSlateDrawElement::MakeCustomVerts(Out, Layer, Res, V, I, nullptr, 0, 0);
		if (bClosed) { FPGHudPaint::Poly(Out, Layer, Geo, MoveTemp(Pts), Rim, 1.f); }
	}

	inline void Dot(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo, const FVector2f& C, float R, const FLinearColor& Col)
	{
		TArray<FVector2f> Pts;
		const int32 N = R > 4.f ? 24 : 12;
		for (int32 i = 0; i < N; ++i) { const float A = 2.f * PI * i / N; Pts.Add(C + FVector2f(FMath::Cos(A), FMath::Sin(A)) * R); }
		FanFill(Out, Layer, Geo, C, MoveTemp(Pts), Col, Col);
	}

	/** 일부만 그린 고리 (12시에서 시계 방향, Frac 0~1). */
	inline void Arc(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo, const FVector2f& C, float R, float Frac, const FLinearColor& Col, float Th)
	{
		const int32 N = FMath::Max(2, FMath::CeilToInt(40 * Frac));
		TArray<FVector2f> Pts;
		for (int32 i = 0; i <= N; ++i) { const float A = 2.f * PI * Frac * i / N; Pts.Add(C + FVector2f(FMath::Sin(A), -FMath::Cos(A)) * R); }
		FPGHudPaint::Poly(Out, Layer, Geo, MoveTemp(Pts), Col, Th);
	}

	inline void DashRing(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo, const FVector2f& C, float R, const FLinearColor& Col, float Th, float Spin = 0.f)
	{
		for (int32 k = 0; k < 8; ++k)
		{
			const float A = Spin + k * PI / 4.f;
			TArray<FVector2f> Pts;
			for (int32 i = 0; i <= 4; ++i) { const float B = A + 0.45f * i / 4.f; Pts.Add(C + FVector2f(FMath::Cos(B), FMath::Sin(B)) * R); }
			FPGHudPaint::Poly(Out, Layer, Geo, MoveTemp(Pts), Col, Th);
		}
	}

	/** 아이콘만. 판·방향·상태 없음 (층 Layer ~ Layer+1). */
	inline void Icon(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo, const FVector2f& C, float S, EFPGMarkRole Role, const FLinearColor& Col)
	{
		using namespace FPGHudPaint;
		const FLinearColor Dark = DarkColor(Col.A);
		auto P = [&](float X, float Y) { return C + FVector2f(X, Y) * S; };
		switch (Role)
		{
		case EFPGMarkRole::Sentinel:   // 레이더 계기 — 고리 · 지그재그 눈금 · 바늘
		{
			Circle(Out, Layer, Geo, C, 10.6f * S, Col, 2.4f * S, 32);
			TArray<FVector2f> Zig;
			for (int32 k = 0; k < 9; ++k)
			{
				const float A = FMath::DegreesToRadians(-62.f + 15.5f * k), R = k % 2 == 0 ? 8.2f : 5.6f;
				Zig.Add(P(FMath::Sin(A) * R, -FMath::Cos(A) * R));
			}
			Poly(Out, Layer, Geo, MoveTemp(Zig), Col, 1.4f * S);
			FanFill(Out, Layer, Geo, P(0.f, 1.5f), { P(6.6f, -6.4f), P(1.6f, 4.6f), P(-1.2f, 6.2f), P(-4.2f, 4.4f), P(-4.3f, 0.6f) }, Col, Col);
			Dot(Out, Layer + 1, Geo, P(-1.4f, 2.9f), 1.5f * S, Dark);
			break;
		}
		case EFPGMarkRole::Wraith:     // 쿠나이
			FanFill(Out, Layer, Geo, P(0.f, -1.6f), { P(0.f, -12.5f), P(4.3f, -1.6f), P(1.5f, 1.4f), P(1.5f, 5.f), P(-1.5f, 5.f), P(-1.5f, 1.4f), P(-4.3f, -1.6f) }, Col, Col);
			Box(Out, Layer, Geo, P(-1.2f, 5.f), FVector2f(2.4f, 3.6f) * S, Col);
			Circle(Out, Layer, Geo, P(0.f, 10.4f), 2.1f * S, Col, 1.6f * S, 16);
			Line(Out, Layer + 1, Geo, P(0.f, -6.6f), P(0.f, -1.4f), Dark, 1.2f * S);
			break;
		case EFPGMarkRole::Hailstorm:  // 폭탄 + 우박
			for (const float M : { -1.f, 1.f }) { FanFill(Out, Layer, Geo, P(4.2f * M, -9.2f), { P(6.f * M, -12.5f), P(0.8f * M, -8.4f), P(6.f * M, -6.6f) }, Col, Col); }
			Dot(Out, Layer, Geo, P(0.f, -8.6f), 1.7f * S, Col);
			Dot(Out, Layer, Geo, P(0.f, -1.4f), 6.2f * S, Col);
			Line(Out, Layer + 1, Geo, P(-5.6f, 0.4f), P(5.6f, 0.4f), Dark, 2.f * S);
			for (const FVector2f& H : { FVector2f(-5.2f, 8.f), FVector2f(5.2f, 8.f), FVector2f(0.f, 10.8f) })
			{
				for (int32 k = 0; k < 4; ++k) { Dot(Out, Layer, Geo, C + (H + FVector2f(k % 2 ? 1.2f : -1.2f, k / 2 ? 1.2f : -1.2f)) * S, 1.05f * S, Col); }
			}
			break;
		case EFPGMarkRole::Vanguard:   // 입체 별
		{
			auto Star = [&](float Ro, float Ri)
			{
				TArray<FVector2f> Pts;
				for (int32 k = 0; k < 10; ++k) { const float A = PI * k / 5.f, R = k % 2 ? Ri : Ro; Pts.Add(P(FMath::Sin(A) * R, -FMath::Cos(A) * R)); }
				return Pts;
			};
			FanFill(Out, Layer, Geo, C, Star(12.f, 5.2f), Col, Col);
			TArray<FVector2f> In = Star(7.2f, 3.1f);
			In.Add(FVector2f(In[0]));
			Poly(Out, Layer + 1, Geo, MoveTemp(In), Dark, 1.2f * S);
			for (int32 k = 0; k < 5; ++k) { const float A = 2.f * PI * k / 5.f; Line(Out, Layer + 1, Geo, C, P(FMath::Sin(A) * 7.2f, -FMath::Cos(A) * 7.2f), Dark, 0.9f * S); }
			break;
		}
		case EFPGMarkRole::Aegis:      // 이중 방패
		{
			// 윗변 · 옆선 · 아래 뾰족한 곡선 (이차 곡선을 잘라서)
			auto Shield = [&](float W, float Top, float Crown, float Side, float Bx, float By, float Tip)
			{
				TArray<FVector2f> Pts;
				auto Q = [&](const FVector2f& A, const FVector2f& B, const FVector2f& D)
				{
					for (int32 i = 0; i < 6; ++i) { const float T = i / 6.f; const FVector2f V = A * (1 - T) * (1 - T) + B * 2.f * T * (1 - T) + D * T * T; Pts.Add(P(V.X, V.Y)); }
				};
				Q({ -W, Top }, { 0.f, Crown }, { W, Top });
				Pts.Add(P(W, Top));
				Q({ W, Side }, { Bx, By }, { 0.f, Tip });
				Q({ 0.f, Tip }, { -Bx, By }, { -W, Side });
				Pts.Add(P(-W, Side));
				return Pts;
			};
			TArray<FVector2f> Rim = Shield(9.f, -9.2f, -12.4f, 1.f, 9.f, 8.2f, 12.2f);
			Rim.Add(FVector2f(Rim[0]));
			Poly(Out, Layer, Geo, MoveTemp(Rim), Col, 1.8f * S);
			FanFill(Out, Layer, Geo, C, Shield(6.2f, -6.6f, -8.8f, 0.8f, 6.2f, 6.f, 8.9f), Col, Col);
			break;
		}
		case EFPGMarkRole::Unknown:    // 역할을 모르는 적
			Poly(Out, Layer, Geo, { P(0.f, -10.5f), P(10.5f, 0.f), P(0.f, 10.5f), P(-10.5f, 0.f), P(0.f, -10.5f) }, Col, 2.f * S);
			Text(Out, Layer, Geo, TEXT("?"), C, FPGHud::Font(FMath::Max(10.f, 13.f * S), "Bold"), Col, 0.5f, 0.5f);
			break;
		default: break;
		}
	}

	/** 본부 — 성채와 깃발 (판 없이, ±12). */
	inline void Castle(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo, const FVector2f& C, float S, const FLinearColor& Col, const FLinearColor& Door)
	{
		using namespace FPGHudPaint;
		auto P = [&](float X, float Y) { return C + FVector2f(X, Y) * S; };
		Box(Out, Layer, Geo, P(-9.f, 0.f), FVector2f(18.f, 10.f) * S, Col);
		for (const float X : { -9.f, -2.5f, 4.f }) { Box(Out, Layer, Geo, P(X, -3.5f), FVector2f(5.f, 4.f) * S, Col); }
		Box(Out, Layer + 1, Geo, P(-2.2f, 4.5f), FVector2f(4.4f, 5.5f) * S, Door);
		Line(Out, Layer, Geo, P(0.f, -3.f), P(0.f, -12.5f), Col, 1.6f * S);
		FanFill(Out, Layer, Geo, P(2.5f, -10.2f), { P(0.f, -12.8f), P(7.5f, -10.2f), P(0.f, -7.4f) }, Col, Col);
	}

	/** 판 + 방향 부채 + 아이콘 + 상태. HeadingDeg = 화면 각도 (위 = 0, 시계 방향). 층 Layer ~ Layer+4. */
	inline void Mark(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo, const FVector2f& C, float Scale,
		const FFPGRoleMarkState& St, FLinearColor Col, float HeadingDeg, float Time, bool bSelf = false, float DiscAlpha = 0.55f)
	{
		using namespace FPGHudPaint;
		const float S = Scale * (bSelf ? 1.35f : 1.f);
		if (St.bDead)
		{
			Dot(Out, Layer, Geo, C, 12.5f * S, DarkColor(DiscAlpha));
			Icon(Out, Layer + 1, Geo, C, S * 0.88f, St.Role, DeadColor());
			for (const float M : { -1.f, 1.f }) { Line(Out, Layer + 3, Geo, C + FVector2f(-9.f * M, -9.f) * S, C + FVector2f(9.f * M, 9.f) * S, FLinearColor::White.CopyWithNewOpacity(0.9f), 1.5f * S); }
			return;
		}
		if (St.bStealth) { Col.A *= 0.65f; }
		if (St.bHeading)
		{
			const FLinearColor Fan = bSelf && DiscAlpha < 0.8f ? FLinearColor::White : Col;   // 밝은 지도에서는 흰 부채가 안 보여 편 색으로
			const float Len = (bSelf ? 36.f / 1.35f : 24.f) * S;
			TArray<FVector2f> Rim;
			for (int32 i = 0; i <= 8; ++i) { Rim.Add(C + Rotate(FVector2f(0.f, -Len), HeadingDeg + FMath::RadiansToDegrees(-0.5f + i / 8.f))); }
			// 어두운 밑부채 — 밝은 지도에서도 방향이 보이게
			FanFill(Out, Layer, Geo, C, Rim, DarkColor(0.9f * DiscAlpha), DarkColor(0.7f * DiscAlpha), false);
			FanFill(Out, Layer, Geo, C, Rim, Fan.CopyWithNewOpacity(0.85f * Col.A), Fan.CopyWithNewOpacity(0.35f * Col.A), false);
			Poly(Out, Layer, Geo, Rim, Fan.CopyWithNewOpacity(0.8f * Col.A), 1.2f * S);
		}
		Dot(Out, Layer + 1, Geo, C, 12.5f * S, DarkColor(DiscAlpha));
		if (bSelf) { Circle(Out, Layer + 1, Geo, C, 21.f / 1.35f * S, FLinearColor::White, 2.f * Scale, 40); }
		Icon(Out, Layer + 2, Geo, C, S * (bSelf ? 0.95f : 0.88f), St.Role, Col);
		if (St.bStealth && DiscAlpha > 0.8f) { Circle(Out, Layer + 1, Geo, C, 14.f * S, DarkColor(0.7f), 3.f * S, 32); }   // 밝은 지도에서 점선이 보이게
		if (St.bStealth) { DashRing(Out, Layer + 2, Geo, C, 14.f * S, Col, 1.4f * S); }
		if (St.bRevealed)
		{
			const float T = FMath::Frac(Time * 0.9f);
			Circle(Out, Layer + 2, Geo, C, (14.f + 9.f * T) * S, Col.CopyWithNewOpacity(1.f - T), 2.f * S, 32);
		}
		if (St.Recharge >= 0.f && St.Recharge < 1.f)
		{
			const float R = bSelf ? 18.6f * Scale : 15.5f * S;
			Circle(Out, Layer + 2, Geo, C, R, DarkColor(0.5f), 2.4f * Scale, 32);
			Arc(Out, Layer + 3, Geo, C, R, FMath::Max(0.02f, St.Recharge), Col, 2.4f * Scale);
		}
	}
}
