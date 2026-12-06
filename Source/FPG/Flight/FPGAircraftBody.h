#pragma once

#include "CoreMinimal.h"

class UStaticMesh;
class UStaticMeshComponent;
class UTexture2D;

/**
 * 기체 외형 — 디자인 캔버스 "전투기 — 도감" 보드의 렌더 생성기(aircraft_gen.py)와 같은 파라미터로
 * 곡면 동체·익형 날개·꼬리를 절차적으로 만듭니다 (docs/07 §7.8 디자인).
 *
 * 아트 자리표시라 수치 표(CSV)가 아니라 코드에 둡니다 — P5 는 밸런스 수치가 대상입니다.
 * 충돌은 폰의 Hull 이 맡고, 이 메시는 보이기만 합니다.
 */
namespace FPGAircraftBody
{
	enum ETail : uint8 { TailSingle, TailTwin, TailVee, TailNone };

	/** 단위 = 디자인 m (캔버스 렌더와 같은 값). 화면 크기는 Scale 로 정합니다. */
	struct FShape
	{
		float L, R;                       // 동체 길이 · 반지름
		float Rle, Rte, Tle, Tte, Span;   // 주익: 뿌리/끝 앞전·뒷전 x, 반폭
		uint8 Tails; int32 Eng; bool bCanard; bool bStab;
		const TCHAR* Base; const TCHAR* Wing; const TCHAR* Acc;
	};

	/** 디자인 m → 게임 cm. 길이 14~17 m 디자인이 10~12 m 로 보입니다 (기존 블록아웃과 같은 크기). */
	constexpr float Scale = 70.f;

	/** 재질 슬롯 순서 */
	enum ESection : int32 { SecBody, SecWing, SecAccent, SecCanopy, SecMetal, SecCount };
	/** 가져온 모델의 슬롯 이름 (ESection 순서) */
	inline const TCHAR* SlotName(int32 Sec) { static const TCHAR* N[] = { TEXT("Body"), TEXT("Wing"), TEXT("Accent"), TEXT("Canopy"), TEXT("Metal") }; return N[Sec]; }

	/** 모르는 ID 면 FALCON. */
	FPG_API const FShape& ShapeFor(FName AircraftId);

	/**
	 * 기체별 메시 (처음 요청 때 만들고 캐시). Blender 모델 /Game/FPG/Meshes/Aircraft/SM_FPG_AC_<ID> 가 있으면 그것을,
	 * 없으면 절차적 곡면 기체를 씁니다. 재질 슬롯 이름은 Body · Wing · Accent · Canopy · Metal (ESection 순서).
	 */
	FPG_API UStaticMesh* GetMesh(FName AircraftId);

	/**
	 * 엔진 화염 메시 (D-39) — 원점(노즐)에서 -X 로 길이 1, 뿌리 반지름 1 (스케일로 늘림). UV.x = 노즐 0 → 꼬리 1.
	 * bSpindle = 양 끝이 뾰족한 방추 (애프터버너 충격파 마디). 재질은 FPGMaterials::EKind::Flame.
	 */
	FPG_API UStaticMesh* GetFlameMesh(bool bSpindle = false);

	/** 엔진 노즐 중심 (cm, 기체 로컬). 분사광 위치. */
	FPG_API void GetNozzles(FName AircraftId, TArray<FVector>& Out, float& OutRadiusCm);

	/**
	 * 부대 엠블럼 자리 (D-35, cm, 기체 로컬) — 꼬리날개 가운데 높이(bOnWing=false) 또는 꼬리날개가 없는
	 * 기체의 날개 윗면(bOnWing=true, Center.Y = 한쪽 날개 가운데). 실제 표면은 폰이 이 점에서 옆·위로 쏘아 찾습니다.
	 * 수치는 3D 뷰어 시안(emblem_meta2.py)과 같습니다 — 꼬리날개 스팬 10~64% (위쪽 팀 색 띠를 피함).
	 */
	FPG_API void GetEmblemSpot(FName AircraftId, FVector& OutCenter, float& OutSizeCm, bool& bOutOnWing);

	/**
	 * 실사화 텍스처 (D-38) — /Game/FPG/Textures/Aircraft/T_FPG_AC_<ID>_<Kind> (Kind: BaseColor · Roughness · Normal).
	 * Tools/blender/make_aircraft_real.py 가 굽습니다. 세 장이 다 있어야 텍스처 재질을 씁니다 (없으면 nullptr → 단색 재질).
	 */
	FPG_API UTexture2D* GetTexture(FName AircraftId, const TCHAR* Kind);
	FPG_API bool HasTextures(FName AircraftId);

	/** 텍스처를 구울 때 쓴 도장 색 (선형) — Body · Wing · Accent 슬롯. 도장·팀 색을 바꿀 때 밝기 기준. */
	FPG_API FLinearColor BakedColor(FName AircraftId, int32 Sec);

	/**
	 * 도장 바꾸기 (D-38, 3D 뷰어 시안과 같은 식) — 구울 때처럼 너무 밝은 색은 선형 밝기 Cap 까지 회색 쪽으로 낮춥니다.
	 * 개인 도장 Cap 0.40 · 팀 색 0.30. 재질 M_FPG_AircraftTex 의 PaintColor 에 넣습니다.
	 */
	FPG_API FLinearColor PaintTarget(const FLinearColor& Linear, float Cap);
	/** 재질 RefLum — 구운 도장 색의 선형 밝기 (굽기 상한 0.30). */
	FPG_API float RefLum(const FLinearColor& Linear);

	/**
	 * 기체 메시 컴포넌트에 재질을 입힙니다 (폰·전투기 선택 화면 초상 스튜디오 공용).
	 * PaintLin = DT_Paint 색(선형), nullptr 이면 기체 고유 도장. Accent = 강조색 자리 색, bAccentPaint = 실사화 텍스처에서도 강조색을 칠할지(팀전).
	 */
	FPG_API void PaintBody(UStaticMeshComponent* Body, FName AircraftId, UObject* Outer,
		const FLinearColor* PaintLin, const FLinearColor& Accent, bool bAccentPaint);

	/** 좌우 날개 끝 (cm, 기체 로컬) — 항법등. */
	FPG_API void GetWingTips(FName AircraftId, FVector& OutLeft, FVector& OutRight);
}
