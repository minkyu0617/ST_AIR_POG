// FPG — 부대 엠블럼 (D-35, docs/17 §17.16).
//
// 엠블럼은 자유 이미지 업로드가 아니라 DT_Emblem.csv 조각의 조합입니다:
//   틀(Frame) · 문양(Symbol) · 바탕색 · 문양색 · 테두리색
// 조합은 짧은 문자열 코드 하나로 오갑니다 — 방 참가자 정보·맵 URL 옵션·세이브에 그대로 실립니다.
//   예) "FRAME_SHIELD.SYM_HAWK.C_MAROON.C_IVORY.C_GOLD"
//
// 이유: ① 신고·검수가 필요 없는 안전한 범위(욕설·상표 이미지 업로드 차단)
//      ② 전송량 = 수십 바이트 (리슨 서버·Steam 릴레이, docs/08)
//      ③ 기체 위 3D 메시와 UI 그림을 같은 도형 데이터에서 만듦 → 화면마다 모양이 어긋나지 않음
//
// 그리는 곳은 두 군데입니다.
//   GetMesh()    — 기체 꼬리날개에 붙이는 평판 메시 (층마다 재질 슬롯 하나, 아래 ELayer 순서)
//   GetTexture() — 홈 화면·로비용 그림 (CPU 로 칠한 투명 배경 텍스처)
// 🔴 P8 — 외형 전용입니다. 엠블럼·부대는 비행 성능에 영향을 주지 않습니다.

#pragma once

#include "CoreMinimal.h"

class UFPGDataRegistry;
class UStaticMesh;
class UTexture2D;

/** 엠블럼 조합 한 개. 모든 필드는 DT_Emblem 행 ID. */
struct FPG_API FFPGEmblem
{
	FName Frame;
	FName Symbol;
	FName FieldColor;
	FName SymbolColor;
	FName RimColor;

	bool IsSet() const { return !Frame.IsNone() && !Symbol.IsNone(); }

	/** "FRAME.SYMBOL.FIELD.SYMBOLCOLOR.RIM" */
	FString ToCode() const;
	/** 형식만 봅니다 (조각 존재 여부는 Validate). 실패하면 false 이고 Out 은 그대로. */
	static bool FromCode(const FString& Code, FFPGEmblem& Out);

	bool operator==(const FFPGEmblem& O) const
	{
		return Frame == O.Frame && Symbol == O.Symbol && FieldColor == O.FieldColor && SymbolColor == O.SymbolColor && RimColor == O.RimColor;
	}
};

/** 엠블럼 검증 결과. None = 통과. */
enum class EFPGEmblemProblem : uint8 { None, Empty, UnknownPart, WrongKind, SameColor };

namespace FPGEmblem
{
	/** 메시 재질 슬롯 = 칠하는 순서 (아래 → 위). */
	enum ELayer : int32 { LayerRim, LayerField, LayerSymbol, LayerAccent, LayerCount };

	/** 바탕을 테두리 안쪽으로 줄이는 비율 (테두리 두께). 아트 값. */
	constexpr float FieldInset = 0.88f;

	/** 2D 다각형 하나 (100×100 칸, y 아래). bAccent = 테두리 색으로 칠하는 장식. */
	struct FPolygon
	{
		TArray<FVector2f> Points;
		bool bAccent = false;
	};

	/** DT_Emblem.Shape 문자열 → 다각형들. 점이 3개 미만인 조각은 버립니다. */
	FPG_API TArray<FPolygon> ParseShape(const FString& Shape);

	/**
	 * 귀 자르기 삼각분할 — 단순 다각형(자기 교차 없음, 볼록·오목 무관).
	 * 결과는 Points 인덱스 3개씩. 실패하면(퇴화 다각형) 지금까지 만든 것만.
	 */
	FPG_API TArray<int32> Triangulate(const TArray<FVector2f>& Points);

	/** 다각형 넓이 (부호 있음 — 화면 좌표계에서 시계 방향이 양수). */
	FPG_API float SignedArea(const TArray<FVector2f>& Points);

	/** 조각이 있고 종류가 맞는지, 바탕색과 문양색이 다른지. 부대 결성·엠블럼 변경 요청의 서버 검증이 씁니다. */
	FPG_API EFPGEmblemProblem Validate(const FFPGEmblem& Emblem, const UFPGDataRegistry* Registry);

	/** 색 조각의 색. 없으면 흰색. */
	FPG_API FLinearColor PartColor(FName ColorId, const UFPGDataRegistry* Registry);

	/** 층별 색 (ELayer 순서). Accent = 테두리색. */
	FPG_API void LayerColors(const FFPGEmblem& Emblem, const UFPGDataRegistry* Registry, FLinearColor (&Out)[LayerCount]);

	/**
	 * 기체 데칼용 평판 메시 — 가로·세로 100 cm, 원점 = 엠블럼 가운데, 앞면 = +X,
	 * 엠블럼 오른쪽 = +Y, 위 = +Z. 층마다 앞으로 조금씩 띄웁니다 (z-fighting 방지).
	 * 코드별로 캐시합니다 (루트에 묶임). 조각이 없으면 nullptr.
	 */
	FPG_API UStaticMesh* GetMesh(const FFPGEmblem& Emblem, const UFPGDataRegistry* Registry);

	/** UI 용 그림 (Size×Size, 투명 배경, sRGB). 코드·크기별 캐시 (루트에 묶임). 조각이 없으면 nullptr. */
	FPG_API UTexture2D* GetTexture(const FFPGEmblem& Emblem, const UFPGDataRegistry* Registry, int32 Size = 128);

	/** 시안 부대(DT_Squadron) 의 엠블럼. 없으면 빈 엠블럼. */
	FPG_API FFPGEmblem FromPreset(FName PresetId, const UFPGDataRegistry* Registry);
}
