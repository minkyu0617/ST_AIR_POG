// FPG — 전체 지도(M)의 바탕 그림 (D-69). 네이버·구글 지도 같은 도로·강·녹지·건물 지도.
//
// 따로 그린 그림이 아니라 맵 블록아웃(AFPGMapBlockout)이 실제로 세운 것을 그대로 옮깁니다.
//   - 도로 = FPGRoadGrid (지면 재질과 같은 공식) · 강변도로 · 다리
//   - 건물 = 블록마다 실제로 선 건물 자리(Occupied) · 공원 블록 · 산(같은 높이 공식, 음영)
// 그래서 지도에서 본 길·강·산이 비행 중 보이는 것과 같은 자리에 있습니다.
//
// Render 는 순수 함수 — 장면(FMapScene)만 읽어 픽셀을 만듭니다. 작업 스레드에서 돌립니다.
// 좌표는 월드 미터: X = 북, Y = 동. 그림 위 = 북. 색·선 굵기는 아트 값이라 코드에 둡니다 (P5 는 밸런스 수치 대상).

#pragma once

#include "CoreMinimal.h"
#include "World/FPGRoadGrid.h"

namespace FPGMapCarto
{
	enum class ELand : uint8 { Water, Urban, Natural };
	/** 지도 색 — 도시(종이색) · 사바나(모래색, 절벽) · 우주(남색, 소행성대) */
	enum class ETheme : uint8 { City, Savanna, Space };
	enum class EBlock : uint8 { City, Park, Apartment };

	struct FSurface
	{
		ELand Type = ELand::Urban;
		/** 다각형, 또는 강(RiverHalf ≥ 0)의 중심선 */
		TArray<FVector2D> Pts;
		FVector2D EllipseC = FVector2D::ZeroVector, EllipseR = FVector2D::ZeroVector;
		double RiverHalf = -1.0;
		/** 강변 둔치 공원 · 강변도로 (도시 맵의 강) */
		bool bBanks = false;
		FBox2D Box = FBox2D(ForceInit);
	};

	struct FHill
	{
		static constexpr int32 N = 257;
		FVector2D C = FVector2D::ZeroVector;
		double R = 1.0, H = 1.0;
		/** N×N 높이 (0~1) */
		TArray<float> Height;
	};

	struct FBlockInfo { EBlock Kind = EBlock::City; int32 First = 0; int32 Num = 0; /** 멀리서 블록째 그릴 높이 (m) — 이웃 블록과 섞어 매끈하게. 0 = 건물 없는 동네 */ float MeanH = 0.f; };
	enum class ESolid : uint8 { Box, Cylinder, Cone, Sphere };
	struct FFootprint { FVector2D C = FVector2D::ZeroVector; FVector2D Half = FVector2D::ZeroVector; bool bRound = false; ESolid Solid = ESolid::Box; double Base = 0.0, Height = 0.0; FColor Color = FColor::White; };
	struct FBridge { FVector2D A = FVector2D::ZeroVector, B = FVector2D::ZeroVector; double Half = 12.0; double Height = 0.0; };

	struct FMapScene
	{
		ETheme Theme = ETheme::City;
		/** 절벽 (사바나 — Wall 행) */
		TArray<FBridge> Cliffs;
		/** 소행성대 (우주) — 다각형과 상자 */
		TArray<TPair<TArray<FVector2D>, FBox2D>> Belts;
		FBox2D Canvas = FBox2D(ForceInit);
		ELand Base = ELand::Urban;
		/** 맵 바깥이 바다인가 */
		bool bSeaAround = false;
		/** 도로망이 있는 도시 맵 */
		bool bRoads = false;
		FPGRoadGrid::FConfig Grid;
		/** 이름 있는 큰길 (노란 길) — 축별 도로선 번호 */
		TSet<int64> Arterials[2];
		TArray<FSurface> Surfaces;
		TArray<FHill> Hills;
		TArray<FBridge> Bridges;
		TArray<FFootprint> Landmarks;
		/** 블록 [BlockMin, BlockMin+BlockDim) 촘촘한 배열. Buildings 는 격자 좌표(로컬 m). */
		FIntPoint BlockMin = FIntPoint::ZeroValue, BlockDim = FIntPoint::ZeroValue;
		TArray<FBlockInfo> Blocks;
		TArray<FBox2f> Buildings;
		/** Buildings 와 같은 순서의 높이 (m) */
		TArray<float> BuildingH;
		/** 산 높이 과장 — 낮은 산(서울)은 크게, 높은 산(케냐)은 작게 해서 어느 맵이든 봉우리가 서 보이게 */
		double HillK = 1.0;
	};

	/**
	 * 월드 범위(m)를 W×H 픽셀로. 위 = 북(+X), 오른쪽 = 동(+Y). 아무 스레드에서나.
	 *
	 * 3D 지도 (D-70) — 빗각 투영: 땅바닥(높이 0)은 평면 지도와 똑같은 자리에 있고, 높은 것만 화면 위쪽으로 솟습니다.
	 * 그래서 표식·핑·마우스 좌표(ToMap/ToWorld)는 그대로 맞습니다. 해는 북서쪽, 그림자는 남동쪽.
	 */
	FPG_API void Render(const FMapScene& Scene, const FBox2D& WorldM, int32 W, int32 H, TArray<FColor>& Out);

	/** 그 자리 산 높이 때문에 그림이 화면 위(북)로 밀려 올라간 거리 (m). 산 이름·남산타워 표시를 봉우리에 맞출 때. */
	FPG_API double GroundLiftM(const FMapScene& Scene, const FVector2D& P);
}
