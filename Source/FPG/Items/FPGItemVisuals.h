// FPG — 아이템 3D 블록아웃 모델 (docs/06 §6.8, 디자인 캔버스 "아이템" 페이지).
//
// 엔진 기본 도형(큐브·원통·구·원뿔)을 조립해 아이템 16종 + 보급 상자를 만듭니다.
// 시안의 3/4 렌더(ItemRoster 보드)와 같은 실루엣·색을 목표로 한 **자리표시 아트**입니다.
// M2 이후 실제 3D 에셋이 들어오면 이 레시피는 메시 경로로 대체됩니다.
//
// ⚠️ 여기 있는 것은 모양·색뿐입니다. 피해·탄수 같은 수치는 전부 DT_Item.csv(P5).
//
// 좌표 규약: 모델 로컬 cm, +X = 기수(앞), +Z = 위, 전체 길이 약 2 m.
// 사진 부스·진열장은 +Y 쪽 앞 위에서 내려다보므로, 데칼(십자 등)은 +Y 면에 둡니다.

#pragma once

#include "CoreMinimal.h"
#include "Core/Types/FPGDataRowTypes.h"

class AActor;
class USceneComponent;
class UPrimitiveComponent;

namespace FPGItemVisuals
{
	enum class EShape : uint8 { Cube, Cylinder, Sphere, Cone };

	/** Lit = 일반 재질, Glow = 발광(블룸), Glass = 반투명. */
	enum class EMat : uint8 { Lit, Glow, Glass };

	struct FPart
	{
		EShape Shape = EShape::Cube;
		FVector Center = FVector::ZeroVector;
		/** 메시 로컬 축 기준 실제 치수(cm). 원통·원뿔은 Z 가 길이 방향. */
		FVector Size = FVector(10.0);
		FRotator Rotation = FRotator::ZeroRotator;
		FLinearColor Color = FLinearColor::White;
		EMat Mat = EMat::Lit;
		/** Glow 부품 옆에 점광원을 둘지 (사진 부스·진열장에서 빛 번짐). */
		bool bLight = false;
	};

	/** 보급 상자는 DT_Item 행이 아니므로 별도 ID 를 씁니다. */
	extern const FName PickupCrateId;
	/** 기체 랜덤박스 — 흰·청 대형 컨테이너 + 낙하산 2개 (07 §7.8). */
	extern const FName AircraftCrateId;

	/** 레시피가 있는 ID 전부 — 진열·썸네일 순서. */
	const TArray<FName>& AllVisualIds();

	/** 레시피. 없는 ID 면 false (대체 상자 모양을 채웁니다). */
	bool GetRecipe(FName ItemId, TArray<FPart>& OutParts);

	/**
	 * 표시 이름 — ⚠️ 임시. 문자열 테이블(ST_Item)이 생기면 그쪽으로 옮깁니다.
	 * DT_Item 에 NameKey 열이 아직 없어 여기 둡니다.
	 */
	FText GetDisplayName(FName ItemId);

	/** 등급색 — docs/06 §6.8 표. */
	FLinearColor GradeColor(EItemGrade Grade);

	/** sRGB 헥스 → 선형색. */
	FLinearColor Hex(const TCHAR* InHex);

	/**
	 * 레시피를 Owner 에 컴포넌트로 조립합니다. 만든 컴포넌트를 OutComponents 에 넣습니다.
	 * @param Scale 모델 전체 배율 (1 = 약 2 m).
	 * @param bLights Glow 부품의 점광원 생성 여부.
	 */
	void BuildInto(AActor* Owner, USceneComponent* Parent, FName ItemId, float Scale, bool bLights,
		TArray<TObjectPtr<UPrimitiveComponent>>& OutComponents, TArray<TObjectPtr<USceneComponent>>* OutAll = nullptr);
}
