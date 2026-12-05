// FPG — 조종사 3D 미리보기 그림 (홈 화면 조종사 탭, D-34).
//
// AFPGPilotStudio 의 렌더 타깃을 보여 주고, 마우스 드래그로 돌리고 휠로 전신/얼굴을 바꿉니다.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "FPGPilotPreview.generated.h"

class UImage;
class AFPGPilotStudio;

UCLASS()
class FPG_API UFPGPilotPreview : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetStudio(AFPGPilotStudio* InStudio);
	AFPGPilotStudio* GetStudio() const { return Studio.Get(); }

	/** 휠로 전신/얼굴을 바꿨을 때 (메뉴가 버튼 강조를 다시 그림). */
	TFunction<void()> OnViewChanged;

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnMouseMove(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnMouseWheel(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;

private:
	UPROPERTY(Transient) TObjectPtr<UImage> Image;
	TWeakObjectPtr<AFPGPilotStudio> Studio;
};
