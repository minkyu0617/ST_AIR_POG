#pragma once

#include "CoreMinimal.h"

class UMaterialInterface;
class UMaterialInstanceDynamic;

/**
 * FPG 재질 라이브러리 — /Game/FPG/Materials (Tools/make_materials.py 가 생성).
 *
 * 에셋이 없으면(재질 생성 전, 테스트 환경) 엔진 기본 재질로 되돌아갑니다.
 * 모든 재질이 "Color" 벡터 파라미터를 가지므로 기존 BasicShapeMaterial 코드와 호환됩니다.
 * 모든 재질은 인스턴스 메시(ISM)에서도 쓸 수 있습니다.
 */
namespace FPGMaterials
{
	enum class EKind : uint8
	{
		Surface,    // 기본 PBR — 금속도·거칠기·가장자리 빛(Rim)
		Glow,       // 무조명 발광 — Color 가 곧 밝기 (HDR 값 허용)
		Glass,      // 반투명 — Color.A 가 불투명도, 가장자리일수록 진함
		Water,      // 하늘을 비추는 물 + 잔물결
		Ground,     // 얼룩 + 도로 격자
		Building,   // 층·창문 무늬 + 야간 창문 불빛
		Aircraft,   // 기체 도장 — 반광 금속 + 패널 이음매 (Surface 와 같은 파라미터, 없으면 Surface)
		Terrain,    // 산 — 경사면은 바위, 완만한 곳은 Color(식생), SnowLine(cm) 위는 눈
		Facade,     // 모델 건물 외벽 (슬롯 0) — 건물별 밝기 차·아래쪽 때 (D-24, 없으면 Surface)
		Foliage,    // 나무 잎 (슬롯 0) — 나무마다 톤 차, 아래쪽 그늘 (D-25, 없으면 Surface)
		Window,     // 모델 건물 유리 (슬롯 1) — 반사 유리 + 야간 창 불빛, Building 과 같은 창 파라미터 (D-24, 없으면 Surface)
		Flame,      // 엔진 화염 (D-39) — 가산 반투명, Color·Intensity·Fade·Seed. 없으면 Glass 대체
		Fireball,   // 불덩이 (D-67) — Age·Heat·Opacity·Seed. 없으면 Glass 대체
		Smoke,      // 뭉게 연기 (D-67) — Color(A=진하기)·Glow·Seed. 없으면 Glass 대체
		AircraftTex, // 실사화 기체 (D-38) — 구운 텍스처 + PaintColor·PaintOn·RefLum 로 도장·팀 색. 없으면 nullptr (대체 재질 없음)
	};

	/** 도장 설정 (Surface 전용). 수치는 아트 값이라 CSV 가 아니라 코드에 둡니다 (P5 는 밸런스 수치 대상). */
	struct FPaint
	{
		float Metallic = 0.f;
		float Roughness = 0.5f;
		float Specular = 0.5f;
		FLinearColor Emissive = FLinearColor::Black;
		FLinearColor Rim = FLinearColor::Black;
		float RimPower = 4.f;

		static FPaint Matte()   { return FPaint(); }
		static FPaint Paint()   { FPaint P; P.Metallic = 0.25f; P.Roughness = 0.32f; P.Specular = 0.6f; P.Rim = FLinearColor(0.35f, 0.55f, 0.8f) * 0.35f; P.RimPower = 3.f; return P; }
		/** 기체 도장 — 반광 금속. 가장자리 빛은 아주 약하게 (강하면 기체가 평평한 발광 판처럼 보였습니다). */
		static FPaint Jet()     { FPaint P; P.Metallic = 0.45f; P.Roughness = 0.38f; P.Specular = 0.6f; P.Rim = FLinearColor(0.5f, 0.6f, 0.75f) * 0.06f; P.RimPower = 5.f; return P; }
		static FPaint Metal()   { FPaint P; P.Metallic = 0.9f; P.Roughness = 0.42f; return P; }
		static FPaint Gold()    { FPaint P; P.Metallic = 1.f; P.Roughness = 0.24f; P.Specular = 0.8f; P.Rim = FLinearColor(1.f, 0.7f, 0.25f) * 0.6f; P.RimPower = 2.5f; return P; }
		static FPaint Canopy()  { FPaint P; P.Metallic = 0.5f; P.Roughness = 0.06f; P.Specular = 1.f; P.Rim = FLinearColor(0.4f, 0.8f, 1.f) * 0.5f; P.RimPower = 2.f; return P; }
	};

	/** 재질 에셋 (없으면 엔진 대체 재질). 항상 non-null 을 목표로 하지만 엔진 에셋도 없으면 nullptr. */
	FPG_API UMaterialInterface* Get(EKind Kind);

	/** 라이브러리 에셋이 실제로 로드되는지 (대체 재질이 아닌지). */
	FPG_API bool HasLibrary();

	/** Color 만 정한 동적 인스턴스. */
	FPG_API UMaterialInstanceDynamic* Make(UObject* Outer, EKind Kind, const FLinearColor& Color);

	/** Surface + 도장 설정. */
	FPG_API UMaterialInstanceDynamic* MakeSurface(UObject* Outer, const FLinearColor& Color, const FPaint& Paint, EKind Kind = EKind::Surface);
}
