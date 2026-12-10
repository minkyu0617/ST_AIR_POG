// FPG — HUD 디자인 토큰.
//
// 출처: Claude Design 캔버스 "FPG HUD 디자인" → 컴포넌트 시트 (2026-11-24).
// 색·크기는 시각 스타일이므로 CSV(P5) 대상이 아닙니다. 밸런스 수치(HP 경계,
// 손상 배율)는 여기 두지 말고 HealthComponent·FlightMovement 에서 읽으십시오.
//
// 크기는 전부 "1080p 기준 px" 입니다. UMG 의 DPI 커브가 해상도에 맞춰 늘리고 줄입니다.

#pragma once

#include "CoreMinimal.h"
#include "Fonts/SlateFontInfo.h"
#include "Styling/CoreStyle.h"

namespace FPGHud
{
	/** sRGB hex → FLinearColor. 디자인 시트의 hex 를 그대로 옮기기 위해 씁니다. */
	inline FLinearColor Hex(const TCHAR* InHex, float Alpha = 1.f)
	{
		FLinearColor C = FLinearColor(FColor::FromHex(InHex));
		C.A = Alpha;
		return C;
	}

	// ── 컬러 토큰 ────────────────────────────────────────────
	inline FLinearColor Ink()        { return Hex(TEXT("FFFFFF")); }
	inline FLinearColor InkSub()     { return Hex(TEXT("BFD8EE")); }
	inline FLinearColor Plate()      { return Hex(TEXT("061222"), 0.55f); }
	inline FLinearColor PlateDeep()  { return Hex(TEXT("061222"), 0.70f); }
	inline FLinearColor PlateEdge()  { return Hex(TEXT("FFFFFF"), 0.14f); }
	inline FLinearColor Select()     { return Hex(TEXT("FFC23D")); }
	inline FLinearColor Boost()      { return Hex(TEXT("5CC8FF")); }
	inline FLinearColor Record()     { return Hex(TEXT("FFD27A")); }
	inline FLinearColor HpHealthy()  { return Hex(TEXT("4BE3C1")); }
	inline FLinearColor HpDamaged()  { return Hex(TEXT("FFB020")); }
	inline FLinearColor HpCritical() { return Hex(TEXT("FF4D5E")); }
	inline FLinearColor Lock()       { return Hex(TEXT("FF8A1F")); }
	inline FLinearColor Poi()        { return Hex(TEXT("3DDC97")); }
	inline FLinearColor Climb()      { return Hex(TEXT("8FF0C8")); }
	/** 계기 선 색 (D-51 계기형 HUD) — 속도·고도·방위 테이프, 수평선, 미니맵 테두리. 흰 구름 위에서도 보이게 옅은 민트. */
	inline FLinearColor Gauge()      { return Hex(TEXT("A8F5DC")); }
	inline FLinearColor GaugeDim()   { return Hex(TEXT("A8F5DC"), 0.55f); }
	/** 계기 숫자 상자 바탕 — 판 색보다 진하게 (숫자만 또렷이). */
	inline FLinearColor GaugeBox()   { return Hex(TEXT("04101C"), 0.72f); }

	// ── 타이포 ───────────────────────────────────────────────
	// Slate 폰트 크기는 pt(96DPI 기준 1pt = 1.333px)입니다. 디자인 px 를 pt 로 바꿉니다.
	// docs/09 §9.8 — 1080p 기준 최소 20px. (Steam Deck 은 UI 스케일 ×1.35 가정)
	constexpr float MinTextPx = 20.f;

	inline FSlateFontInfo Font(float Px, const char* Weight = "Regular")
	{
		// TODO(M2): Noto Sans KR · Barlow Condensed 폰트 에셋 임포트 후 교체.
		//           기본 폰트(Roboto + CJK 폴백)로도 한글은 나오지만 숫자 폭이 일정하지 않습니다.
		return FCoreStyle::GetDefaultFontStyle(Weight, FMath::RoundToInt(FMath::Max(Px, MinTextPx) * 0.75f));
	}

	/** 큰 숫자 전용 — 최소 크기 제한 없이 그대로. */
	inline FSlateFontInfo Numeric(float Px)
	{
		return FCoreStyle::GetDefaultFontStyle("Bold", FMath::RoundToInt(Px * 0.75f));
	}
}
