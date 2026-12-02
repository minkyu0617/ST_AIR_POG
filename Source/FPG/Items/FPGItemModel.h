// FPG — 아이템 3D 모델 액터 (블록아웃). 레벨에 놓고 ItemId 를 고르면 바로 조립됩니다.
// 모양은 FPGItemVisuals 레시피, 수치는 DT_Item.csv — 이 액터는 보여주기만 합니다.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "FPGItemModel.generated.h"

UCLASS(meta = (DisplayName = "FPG Item Model"))
class FPG_API AFPGItemModel : public AActor
{
	GENERATED_BODY()

public:
	AFPGItemModel();

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void Tick(float DeltaSeconds) override;

	void Setup(FName InItemId, float InScale, bool bInLights, float InSpinDegPerSec = 0.f);
	void Rebuild();

	/** 진열장용 이름표 (ASCII — 기본 폰트에 한글 없음). +Y 쪽에서 읽힙니다. */
	void SetLabel(const FString& Text);

	FName GetItemId() const { return ItemId; }
	const TArray<TObjectPtr<UPrimitiveComponent>>& GetParts() const { return Parts; }

protected:
	/** DT_Item 의 ID, 또는 보급 상자 `PICKUP_CRATE`. */
	UPROPERTY(EditAnywhere, Category = "FPG|Item")
	FName ItemId = TEXT("ITEM_GUIDED_MISSILE");

	/** 1 = 약 2 m. */
	UPROPERTY(EditAnywhere, Category = "FPG|Item", meta = (ClampMin = "0.1"))
	float Scale = 1.f;

	/** 발광 부품 옆 점광원. */
	UPROPERTY(EditAnywhere, Category = "FPG|Item")
	bool bLights = true;

	/** 진열용 회전 속도 (°/s). 0 = 정지. */
	UPROPERTY(EditAnywhere, Category = "FPG|Item")
	float SpinDegPerSec = 0.f;

private:
	UPROPERTY(VisibleAnywhere, Category = "FPG|Item")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> Pivot;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UPrimitiveComponent>> Parts;

	UPROPERTY(Transient)
	TArray<TObjectPtr<USceneComponent>> Generated;
};
