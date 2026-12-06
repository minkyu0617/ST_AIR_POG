#pragma once

#include "CoreMinimal.h"

class UStaticMesh;

/**
 * 절차적 정적 메시 생성기 — 기체·코인처럼 엔진 기본 도형(큐브·원통) 조립으로는 형태가 안 나오는 것.
 *
 * 결과는 일반 UStaticMesh 라서 인스턴스 메시(ISM)에도 쓸 수 있습니다.
 * 섹션 = 재질 슬롯. 좌표 단위는 호출자가 정합니다 (보통 cm).
 *
 * 면 방향은 자동으로 맞춥니다 — 로프트는 각 링의 중심에서 바깥쪽을, 뚜껑은 로프트 축의 바깥쪽을 앞면으로 합니다.
 */
struct FPG_API FFPGMeshBuilder
{
	explicit FFPGMeshBuilder(int32 NumSections);

	/**
	 * 닫힌 고리(링)들을 순서대로 이어 매끈한 면을 만듭니다. 모든 링의 점 수가 같아야 합니다.
	 * @param bCapFirst/bCapLast  첫·마지막 링을 평평한 뚜껑으로 막을지 (CapSection 이 -1 이면 같은 섹션)
	 */
	void AddLoft(int32 Section, const TArray<TArray<FVector3f>>& Rings, bool bCapFirst, bool bCapLast, int32 CapSection = -1);

	/** 평평한 다각형 (볼록 가정, 중심 부채꼴). Normal 쪽이 앞면. */
	void AddFlatPolygon(int32 Section, const TArray<FVector3f>& Loop, const FVector3f& Normal);

	/** 평평한 다각형을 두께만큼 밀어 올린 기둥 (옆면 + 윗면 + 아랫면). Normal = 윗면 방향. */
	void AddExtrudedPolygon(int32 Section, const TArray<FVector3f>& Loop, const FVector3f& Normal, float Depth);

	/**
	 * 임의 삼각형 묶음 (지형 격자 등). 각 삼각형의 감는 방향은 꼭짓점 법선 평균 쪽이 앞면이 되도록 자동으로 맞춥니다.
	 * bReverseWinding — 맞춘 뒤 감는 방향만 뒤집음(법선은 그대로). 얇은 판(엠블럼)이 바깥에서 뒷면으로 그려질 때.
	 */
	void AddMesh(int32 Section, const TArray<FVector3f>& P, const TArray<FVector3f>& N, const TArray<FVector2f>& UV, const TArray<int32>& Tris, bool bReverseWinding = false);

	int32 NumTriangles() const;

	/** 메시로 굽습니다. 결과는 루트에 묶여 GC 되지 않습니다 (호출자가 이름별로 캐시하십시오). */
	UStaticMesh* Build(const FString& Name) const;

private:
	struct FSection
	{
		TArray<FVector3f> P, N;
		TArray<FVector2f> UV;
		TArray<int32> I;
	};
	TArray<FSection> Sections;

	int32 AddVertex(int32 Section, const FVector3f& P, const FVector3f& N, const FVector2f& UV);
	void AddCap(int32 Section, const TArray<FVector3f>& Ring, const FVector3f& Outward);
};
