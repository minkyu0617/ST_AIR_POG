// FPG — 경기 레벨의 PlayerController.
//
// 비행 입력은 기체(AFPGAircraftPawn)가 매 프레임 키 상태로 읽습니다 (FPGInputHandler).
// 여기서는 "화면 흐름" 키만 받습니다 — ESC / 게임패드 Start = 일시정지 메뉴 (docs/09 §9.1).
// 일시정지 중에도 받아야 하므로 bExecuteWhenPaused 로 묶습니다.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "FPGPlayerController.generated.h"

UCLASS()
class FPG_API AFPGPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	/** `FPGPause` — 일시정지 메뉴 열기/닫기 (ESC 와 같음). */
	UFUNCTION(Exec)
	void FPGPause();

protected:
	virtual void SetupInputComponent() override;
};
