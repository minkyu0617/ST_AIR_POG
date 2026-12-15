// FPG — 맵 레이아웃 데이터(DT_MapLayout) 읽기·해석.
//
// 블록아웃 액터(AFPGMapBlockout)와 자동화 테스트가 함께 씁니다.
// 월드·액터에 의존하지 않는 순수 함수만 둡니다 — 테스트가 월드 없이 돌 수 있게.

#pragma once

#include "CoreMinimal.h"
#include "Core/Types/FPGDataRowTypes.h"

namespace FPGMapLayout
{
	/** 디자인 px → 월드 cm 변환. 시안 위 = 북 = +X, 시안 오른쪽 = 동 = +Y. */
	struct FFrame
	{
		double MetersPerPx = 10.0;
		FVector2D OriginPx = FVector2D(590.0, 500.0);

		FVector2D ToWorld(const FVector2D& Px) const
		{
			const double CmPerPx = MetersPerPx * 100.0;
			return FVector2D(-(Px.Y - OriginPx.Y) * CmPerPx, (Px.X - OriginPx.X) * CmPerPx);
		}

		/** 월드 cm → 디자인 px (ToWorld 의 역) */
		FVector2D ToPx(const FVector2D& World) const
		{
			const double CmPerPx = MetersPerPx * 100.0;
			return FVector2D(World.Y / CmPerPx + OriginPx.X, -World.X / CmPerPx + OriginPx.Y);
		}
	};

	/** 한 맵의 행 묶음. */
	struct FMapData
	{
		FName MapId;
		FFrame Frame;
		FLinearColor GroundColor = FLinearColor::Gray;
		/** 바닥 크기(px) — Meta 행 Points 의 둘째 점 (폭:높이). 없으면 1180×1000(시안 크기). */
		FVector2D CanvasPx = FVector2D(1180.0, 1000.0);
		/** 면(Area) 래스터 격자 크기(m). */
		double TileMeters = 100.0;
		int32 Seed = 1;
		TArray<FFPGMapLayoutRow> Rows;
		/** Rows 와 같은 순서의 행 이름 (CSV 첫 열 Id) — 랜드마크 모델을 데이터 ID 로 찾습니다 (D-26). */
		TArray<FName> RowIds;
	};

	/** Config/DataTables/DT_MapLayout.csv */
	FString GetDefaultCsvPath();

	/** CSV 전체를 읽어 맵별로 묶습니다. 엔진 CSV 파서를 씁니다. */
	bool LoadAll(const FString& CsvPath, TMap<FName, FMapData>& OutMaps, TArray<FString>& OutErrors);

	/** "x:y;x:y" → 점 목록. 하나라도 형식이 틀리면 false. */
	bool ParsePoints(const FString& Text, TArray<FVector2D>& OutPoints);

	/** "#RRGGBB" → sRGB 색. 틀리면 Fallback. */
	FLinearColor ParseColor(const FString& Text, const FLinearColor& Fallback = FLinearColor::Gray);

	/** 데이터 규칙 검사 — 시작 게이트·POI 고도 등. 문제를 OutErrors 에 담습니다. */
	bool Validate(const FMapData& Map, TArray<FString>& OutErrors);

	/** 점이 다각형 안인가 (짝홀 규칙). */
	bool PointInPolygon(const FVector2D& P, const TArray<FVector2D>& Poly);

	/** 점과 폴리라인 사이 최단 거리. */
	double DistanceToPolyline(const FVector2D& P, const TArray<FVector2D>& Line);

	/** 레이아웃에 쓰이는 Kind 이름들. */
	extern const FName KindMeta, KindArea, KindLandmark, KindCluster, KindMountain, KindWall,
		KindGate, KindRoute, KindPoi, KindZone,
		/** 전체 지도(M)에만 쓰는 지명 (D-69) — 월드에는 아무것도 세우지 않습니다. */
		KindLabel;
}
