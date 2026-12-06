// FPG — 아이템 썸네일 사진 부스.
//
// 게임 안에서 아이템 3D 모델을 렌더 타깃으로 찍어 HUD 슬롯·상점 카드에 씁니다.
// 시안 "렌더 규격"(docs/06 §6.8)을 그대로 따릅니다:
//   3/4 시점 · 좌상단 주광 · 바닥 접지 그림자 · 등급색 배경 빛.
//
// 부스는 맵에서 멀리 떨어진 상공(50 km)에 세우고, 장면 캡처는 부스 부품만 그립니다
// (ShowOnly 목록). 태양·하늘빛은 끄고 부스 조명만 써서 맵과 무관하게 같은 사진이 나옵니다.
//
// 아이템마다 한 번만 찍습니다(셰이더 준비 시간을 위해 몇 차례 다시 찍은 뒤 멈춤).
// M2 이후 아트 에셋이 들어오면 에디터에서 미리 구운 텍스처로 바꿀 수 있고,
// 그때도 GetThumbnail() 인터페이스는 그대로 둡니다.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "FPGItemPhotoBooth.generated.h"

class UPrimitiveComponent;
class USceneCaptureComponent2D;
class UTexture;
class UTextureRenderTarget2D;

UCLASS(NotPlaceable)
class FPG_API AFPGItemPhotoBooth : public AActor
{
	GENERATED_BODY()

public:
	AFPGItemPhotoBooth();

	/** 월드의 부스를 찾거나 세웁니다. */
	static AFPGItemPhotoBooth* Get(UWorld* World);

	/** 썸네일. 레시피가 없는 ID 도 대체 모양으로 찍어 돌려줍니다. AIRCRAFT_* 는 전투기 초상 (D-40). */
	UTexture* GetThumbnail(FName ItemId);

	/** 등급색 (DT_Item). 보급 상자·미등록 ID 는 일반 등급색. */
	FLinearColor GetGradeColor(FName ItemId) const;

	/** 모든 썸네일을 다시 찍습니다. */
	void RecaptureAll();

	static constexpr int32 ThumbWidth = 320;
	static constexpr int32 ThumbHeight = 224;

protected:
	virtual void BeginPlay() override;

private:
	struct FCell
	{
		TObjectPtr<UTextureRenderTarget2D> Target;
		TObjectPtr<USceneCaptureComponent2D> Capture;
	};

	FCell& EnsureCell(FName ItemId);
	/** 전투기 초상 (ItemId 가 AIRCRAFT_*) — 경기와 같은 메시·재질, 도장·팀 색 없음. */
	void BuildAircraftInto(USceneComponent* CellRoot, FName AircraftId, TArray<TObjectPtr<UPrimitiveComponent>>& OutParts);
	void CaptureTick();

	UPROPERTY(VisibleAnywhere, Category = "FPG|Item")
	TObjectPtr<USceneComponent> SceneRoot;

	/** GC 보호용 — FCell 의 포인터는 이 배열들이 붙잡습니다. */
	UPROPERTY(Transient) TArray<TObjectPtr<UObject>> Owned;

	TMap<FName, FCell> Cells;
	int32 NextCellIndex = 0;
	int32 NextAircraftIndex = 0;
	int32 CapturePasses = 0;
	FTimerHandle CaptureTimer;

	/** 명령줄 `-FPGThumbEV=` 로 노출 조정 (기본 값은 cpp). */
	float ExposureBias = 0.f;
	float LightScale = 1.f;
};
