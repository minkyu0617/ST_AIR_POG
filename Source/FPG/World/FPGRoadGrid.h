#pragma once

#include "CoreMinimal.h"

/**
 * 도심 도로망 (2026-12-03, docs/14 D-25 · 맵별 격자 D-26).
 *
 * 도로는 지면 재질(M_FPG_Ground, Tools/make_materials.py 의 ROAD_HLSL)이 그리고,
 * 건물·가로수·공원은 이 공식으로 도로를 피해 블록 안에 놓입니다. 두 곳의 공식이 같아야 합니다.
 *
 * - 격자 좌표(로컬, m) = 월드 m 를 Angle 만큼 거꾸로 돌린 것. 맵 블록아웃 액터는 원점에 스폰.
 * - 축마다 간격(Pitch)이 다를 수 있습니다 — 맨해튼은 스트리트 80 m · 애버뉴 260 m.
 * - 로컬 X 의 도로 중심선: (k + 0.5) × PitchX. Y 도 같음.
 * - k 가 Major 의 배수인 선 = 대로 (차도 반폭 14 m + 인도 4.5 m), 나머지 = 골목 (5.5 m + 2.5 m)
 * - 블록 번호 = floor(로컬 / Pitch − 0.5)
 * 아트 값이라 코드에 둡니다 (P5 는 밸런스 수치 대상). 맵별 값은 AFPGMapBlockout::GridFor.
 */
namespace FPGRoadGrid
{
	struct FConfig
	{
		double Pitch[2] = { 160.0, 160.0 };   // 로컬 X·Y 축 도로 간격 (m)
		int32 Major[2] = { 5, 5 };            // 몇 번째 선마다 대로인지 (1 = 전부 대로)
		double AngleDeg = 0.0;                // 격자 회전 (월드 X 에서 반시계, 도)
	};

	/** 지금 세우는 맵의 격자 — AFPGMapBlockout::Build 가 맨 처음 정합니다 (한 번에 맵 하나). */
	inline FConfig& Current() { static FConfig C; return C; }

	inline FVector2D ToLocal(const FVector2D& WorldM)
	{
		double S, C; FMath::SinCos(&S, &C, FMath::DegreesToRadians(Current().AngleDeg));
		return FVector2D(C * WorldM.X + S * WorldM.Y, -S * WorldM.X + C * WorldM.Y);
	}
	inline FVector2D ToWorld(const FVector2D& LocalM)
	{
		double S, C; FMath::SinCos(&S, &C, FMath::DegreesToRadians(Current().AngleDeg));
		return FVector2D(C * LocalM.X - S * LocalM.Y, S * LocalM.X + C * LocalM.Y);
	}

	struct FAxis
	{
		double Dist = 0.0;      // 가장 가까운 도로 중심선까지 (m)
		int64 Line = 0;         // 그 선의 번호 k
		bool bMajor = false;
		double RoadHalf = 0.0;  // 차도 반폭 (m)
		double WalkHalf = 0.0;  // 차도 + 인도 반폭 (m)
	};

	inline double PitchOf(int32 Ax) { return Current().Pitch[Ax]; }
	inline bool IsMajor(int64 K, int32 Ax) { const int64 E = FMath::Max(1, Current().Major[Ax]); return ((K % E) + E) % E == 0; }
	inline double RoadHalfOf(int64 K, int32 Ax) { return IsMajor(K, Ax) ? 14.0 : 5.5; }
	inline double WalkHalfOf(int64 K, int32 Ax) { return RoadHalfOf(K, Ax) + (IsMajor(K, Ax) ? 4.5 : 2.5); }
	inline double LineAt(int64 K, int32 Ax) { return (K + 0.5) * PitchOf(Ax); }

	/** 로컬 좌표 한 축(Ax 0 = X, 1 = Y)에서 가장 가까운 도로선 */
	inline FAxis Axis(double LocalM, int32 Ax)
	{
		FAxis A;
		A.Line = FMath::FloorToInt64(LocalM / PitchOf(Ax));
		A.Dist = FMath::Abs(LocalM - LineAt(A.Line, Ax));
		A.bMajor = IsMajor(A.Line, Ax);
		A.RoadHalf = RoadHalfOf(A.Line, Ax);
		A.WalkHalf = WalkHalfOf(A.Line, Ax);
		return A;
	}

	/** 블록 번호 (로컬 m 좌표) */
	inline FIntPoint Block(const FVector2D& LocalM)
	{
		return FIntPoint((int32)FMath::FloorToInt64(LocalM.X / PitchOf(0) - 0.5), (int32)FMath::FloorToInt64(LocalM.Y / PitchOf(1) - 0.5));
	}

	/** 블록 안쪽 (인도 안쪽 경계, 로컬 m) */
	inline FBox2D BlockInterior(const FIntPoint& B)
	{
		const FVector2D Min(LineAt(B.X, 0) + WalkHalfOf(B.X, 0), LineAt(B.Y, 1) + WalkHalfOf(B.Y, 1));
		const FVector2D Max(LineAt(B.X + 1, 0) - WalkHalfOf(B.X + 1, 0), LineAt(B.Y + 1, 1) - WalkHalfOf(B.Y + 1, 1));
		return FBox2D(Min, Max);
	}

	/** 블록별 0~1 해시 (공원 블록 선택 등) */
	inline float BlockHash(const FIntPoint& B, uint32 Salt)
	{
		uint32 H = (uint32)B.X * 73856093u ^ (uint32)B.Y * 19349663u ^ Salt * 83492791u;
		H = (H ^ (H >> 13)) * 1274126177u;
		H ^= H >> 16;
		return (H & 0xFFFFFF) / float(0xFFFFFF);
	}
}
