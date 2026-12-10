// FPG — 팀 신호 그리기 (D-50). 인게임 HUD · 전체 지도가 같은 아이콘과 휠을 씁니다.
//
// 아이콘은 벡터 선으로만 그립니다 (아트 아이콘이 들어오는 M2 에 텍스처로 교체).

#pragma once

#include "CoreMinimal.h"
#include "Gameplay/FPGSignals.h"
#include "UI/FPGHudPaint.h"
#include "UI/FPGHudStyle.h"

namespace FPGSignalPaint
{
	/** 휠 크기 (1080p 기준 px). */
	constexpr float WheelRadius = 118.f;
	constexpr float WheelDeadZone = 34.f;

	/** 지름 2R 의 채운 원 (어두운 판). 반지름별로 브러시를 한 번만 만듭니다. */
	inline void Disc(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo, const FVector2f& C, float R, const FLinearColor& Fill)
	{
		static TMap<int32, TUniquePtr<FSlateBrush>> Cache;
		const int32 Key = FMath::Max(1, FMath::RoundToInt(R));
		TUniquePtr<FSlateBrush>& B = Cache.FindOrAdd(Key);
		if (!B) { B = MakeUnique<FSlateBrush>(FPGHudPaint::RoundedBrush(FLinearColor::White, float(Key))); }
		FSlateDrawElement::MakeBox(Out, Layer, FPGHudPaint::PaintAt(Geo, C - FVector2f(float(Key), float(Key)), FVector2f(2.f * Key, 2.f * Key)),
			B.Get(), ESlateDrawEffect::None, Fill);
	}

	/** 신호 아이콘 — C 중심, S = 반지름 정도의 크기. */
	inline void Icon(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo, const FVector2f& C, float S, EFPGSignal Kind, const FLinearColor& Col, float Th = 2.5f)
	{
		using namespace FPGHudPaint;
		auto P = [&](float X, float Y) { return C + FVector2f(X, Y) * S; };
		switch (Kind)
		{
		case EFPGSignal::Attack:   // 교차한 검
			Line(Out, Layer, Geo, P(-0.6f, -0.6f), P(0.55f, 0.55f), Col, Th);
			Line(Out, Layer, Geo, P(0.6f, -0.6f), P(-0.55f, 0.55f), Col, Th);
			Line(Out, Layer, Geo, P(0.2f, 0.5f), P(0.5f, 0.2f), Col, Th);
			Line(Out, Layer, Geo, P(-0.2f, 0.5f), P(-0.5f, 0.2f), Col, Th);
			break;
		case EFPGSignal::Danger:   // 경고 삼각형 + !
			Poly(Out, Layer, Geo, { P(0.f, -0.68f), P(0.62f, 0.48f), P(-0.62f, 0.48f), P(0.f, -0.68f) }, Col, Th);
			Line(Out, Layer, Geo, P(0.f, -0.28f), P(0.f, 0.1f), Col, Th);
			Box(Out, Layer, Geo, P(0.f, 0.26f) - FVector2f(Th, Th) * 0.6f, FVector2f(Th, Th) * 1.2f, Col);
			break;
		case EFPGSignal::OnMyWay:  // 위로 가는 화살표
			Line(Out, Layer, Geo, P(0.f, 0.62f), P(0.f, -0.6f), Col, Th);
			Poly(Out, Layer, Geo, { P(-0.42f, -0.18f), P(0.f, -0.62f), P(0.42f, -0.18f) }, Col, Th);
			break;
		case EFPGSignal::Assist:   // 방패 + 십자
			Poly(Out, Layer, Geo, { P(0.f, -0.66f), P(0.55f, -0.42f), P(0.48f, 0.16f), P(0.f, 0.66f), P(-0.48f, 0.16f), P(-0.55f, -0.42f), P(0.f, -0.66f) }, Col, Th);
			Line(Out, Layer, Geo, P(0.f, -0.3f), P(0.f, 0.3f), Col, Th);
			Line(Out, Layer, Geo, P(-0.26f, 0.f), P(0.26f, 0.f), Col, Th);
			break;
		default:                   // 지도 핀
			Circle(Out, Layer, Geo, P(0.f, -0.28f), 0.36f * S, Col, Th, 20);
			Poly(Out, Layer, Geo, { P(-0.33f, -0.12f), P(0.f, 0.66f), P(0.33f, -0.12f) }, Col, Th);
			break;
		}
	}

	/** 마커 — 어두운 원판 + 테두리 + 아이콘. 지도·화면 공용. Fade 0~1. */
	inline void Marker(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo, const FVector2f& C, float R, EFPGSignal Kind, const FLinearColor& Col, float Fade = 1.f)
	{
		FLinearColor Edge = Col; Edge.A *= Fade;
		Disc(Out, Layer, Geo, C, R, FPGHud::Hex(TEXT("061222"), 0.72f * Fade));
		FPGHudPaint::Circle(Out, Layer + 1, Geo, C, R, Edge, 2.f, 28);
		Icon(Out, Layer + 1, Geo, C, R * 0.62f, Kind, Edge, R > 16.f ? 2.5f : 2.f);
	}

	/** 휠 방향(커서 - 중심)에서 신호 고르기. 데드존 안이면 false (가운데). 위 = 공격 · 오른쪽 = 이동 · 아래 = 지원 · 왼쪽 = 위험. */
	inline bool Pick(const FVector2f& Delta, EFPGSignal& OutKind)
	{
		if (Delta.Size() < WheelDeadZone) { return false; }
		if (FMath::Abs(Delta.X) > FMath::Abs(Delta.Y)) { OutKind = Delta.X > 0.f ? EFPGSignal::OnMyWay : EFPGSignal::Danger; }
		else { OutKind = Delta.Y < 0.f ? EFPGSignal::Attack : EFPGSignal::Assist; }
		return true;
	}

	/** 신호 휠. Delta = 커서 - 중심. CenterLabel = 가운데에서 놓았을 때의 뜻 ("취소" · "여기"). */
	inline void Wheel(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo, const FVector2f& C, const FVector2f& Delta,
		const FLinearColor& SenderColor, const FString& CenterLabel)
	{
		using namespace FPGHudPaint;
		using namespace FPGHud;
		Disc(Out, Layer, Geo, C, WheelRadius + 14.f, Hex(TEXT("061222"), 0.6f));
		Circle(Out, Layer + 1, Geo, C, WheelRadius + 14.f, Hex(TEXT("FFFFFF"), 0.22f), 2.f, 64);
		// 사분면 경계 (X 자)
		for (int32 i = 0; i < 4; ++i)
		{
			const FVector2f D = Rotate(FVector2f(0.f, -1.f), 45.f + 90.f * i);
			Line(Out, Layer + 1, Geo, C + D * (WheelDeadZone + 6.f), C + D * (WheelRadius + 8.f), Hex(TEXT("FFFFFF"), 0.12f), 1.5f);
		}

		EFPGSignal Sel = EFPGSignal::Ping;
		const bool bPicked = Pick(Delta, Sel);
		struct FSlot { EFPGSignal Kind; FVector2f Dir; };
		const FSlot Slots[] = {
			{ EFPGSignal::Attack,  FVector2f(0.f, -1.f) },
			{ EFPGSignal::OnMyWay, FVector2f(1.f, 0.f) },
			{ EFPGSignal::Assist,  FVector2f(0.f, 1.f) },
			{ EFPGSignal::Danger,  FVector2f(-1.f, 0.f) },
		};
		for (const FSlot& Sl : Slots)
		{
			const bool bOn = bPicked && Sel == Sl.Kind;
			const FLinearColor Col = FPGSignals::KindColor(Sl.Kind, SenderColor);
			const FVector2f P = C + Sl.Dir * (WheelRadius * 0.66f);
			const float R = bOn ? 30.f : 24.f;
			Disc(Out, Layer + 2, Geo, P, R, bOn ? FLinearColor(Col.R, Col.G, Col.B, 0.35f) : Hex(TEXT("061222"), 0.8f));
			Circle(Out, Layer + 3, Geo, P, R, bOn ? Col : Hex(TEXT("FFFFFF"), 0.35f), bOn ? 3.f : 1.5f, 28);
			Icon(Out, Layer + 3, Geo, P, R * 0.6f, Sl.Kind, bOn ? Ink() : Col);
			// 글자는 원 바깥쪽에 — 위·아래는 위·아래로, 좌·우는 옆으로
			const FVector2f TextAt = C + Sl.Dir * (WheelRadius + 30.f);
			Text(Out, Layer + 3, Geo, FPGSignals::Label(Sl.Kind).ToString(), TextAt, Font(bOn ? 22.f : 20.f, "Bold"), bOn ? Col : Ink(),
				Sl.Dir.X > 0.5f ? 0.f : (Sl.Dir.X < -0.5f ? 1.f : 0.5f), 0.5f);
		}
		// 가운데
		Disc(Out, Layer + 2, Geo, C, WheelDeadZone - 4.f, Hex(TEXT("000814"), bPicked ? 0.5f : 0.8f));
		Text(Out, Layer + 3, Geo, CenterLabel, C, Font(20.f, "Bold"), bPicked ? InkSub() : Ink(), 0.5f, 0.5f);
		// 커서 방향 선
		const float Len = FMath::Min(Delta.Size(), WheelRadius);
		if (Len > 4.f) { Line(Out, Layer + 4, Geo, C, C + Delta.GetSafeNormal() * Len, Hex(TEXT("FFFFFF"), 0.7f), 2.f); }
	}
}
