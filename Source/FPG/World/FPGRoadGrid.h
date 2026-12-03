#pragma once

#include "CoreMinimal.h"

/**
 * 도심 도로망 (2026-12-03, docs/14 D-25).
 *
 * 도로는 지면 재질(M_FPG_Ground, Tools/make_materials.py 의 ROAD_HLSL)이 그리고,
 * 건물·가로수·공원은 이 공식으로 도로를 피해 블록 안에 놓입니다. 두 곳의 공식이 같아야 합니다.
 *
 * - 도로 중심선: 월드 X·Y 각각 (k + 0.5) × Grid (m) — 월드 원점 기준 (맵 블록아웃 액터는 원점에 스폰)
 * - k 가 5 의 배수인 선 = 대로 (차도 반폭 14 m + 인도 4.5 m), 나머지 = 골목 (5.5 m + 2.5 m)
 * - 블록 번호 = floor(x / Grid − 0.5)
 * 아트 값이라 코드에 둡니다 (P5 는 밸런스 수치 대상).
 */
namespace FPGRoadGrid
{
	constexpr double GridMeters = 160.0;
	constexpr int32 MajorEvery = 5;

	struct FAxis
	{
		double Dist = 0.0;      // 가장 가까운 도로 중심선까지 (m)
		int64 Line = 0;         // 그 선의 번호 k
		bool bMajor = false;
		double RoadHalf = 0.0;  // 차도 반폭 (m)
		double WalkHalf = 0.0;  // 차도 + 인도 반폭 (m)
	};

	inline bool IsMajor(int64 K) { return ((K % MajorEvery) + MajorEvery) % MajorEvery == 0; }
	inline double RoadHalfOf(int64 K) { return IsMajor(K) ? 14.0 : 5.5; }
	inline double WalkHalfOf(int64 K) { return RoadHalfOf(K) + (IsMajor(K) ? 4.5 : 2.5); }
	inline double LineAt(int64 K) { return (K + 0.5) * GridMeters; }

	inline FAxis Axis(double Meters)
	{
		FAxis A;
		A.Line = FMath::FloorToInt64(Meters / GridMeters - 0.5 + 0.5);
		A.Dist = FMath::Abs(Meters - LineAt(A.Line));
		A.bMajor = IsMajor(A.Line);
		A.RoadHalf = RoadHalfOf(A.Line);
		A.WalkHalf = WalkHalfOf(A.Line);
		return A;
	}

	/** 블록 번호 (m 좌표) */
	inline FIntPoint Block(const FVector2D& Meters)
	{
		return FIntPoint((int32)FMath::FloorToInt64(Meters.X / GridMeters - 0.5), (int32)FMath::FloorToInt64(Meters.Y / GridMeters - 0.5));
	}

	/** 블록 안쪽 (인도 안쪽 경계, m) */
	inline FBox2D BlockInterior(const FIntPoint& B)
	{
		const FVector2D Min(LineAt(B.X) + WalkHalfOf(B.X), LineAt(B.Y) + WalkHalfOf(B.Y));
		const FVector2D Max(LineAt(B.X + 1) - WalkHalfOf(B.X + 1), LineAt(B.Y + 1) - WalkHalfOf(B.Y + 1));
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
