// FPG — 경기 레벨의 PlayerController.
//
// 비행 입력은 기체(AFPGAircraftPawn)가 매 프레임 키 상태로 읽습니다 (FPGInputHandler).
// 여기서는 "화면 흐름" 키만 받습니다.
//   - ESC / 게임패드 Start = 일시정지 메뉴 (docs/09 §9.1). 전체 지도가 열려 있으면 지도부터 닫음.
//   - M / 게임패드 View    = 전체 지도 (D-50)
//   - G 홀드 / D-패드      = 팀 신호 (D-50)
// 일시정지 중에도 받아야 하는 키(ESC)만 bExecuteWhenPaused 로 묶습니다.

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

	/** `FPGMap` — 전체 지도 열기/닫기 (M 과 같음). */
	UFUNCTION(Exec)
	void FPGMap();

	/** `FPGSignal 0~4` — 신호 보내기 (0 핑 · 1 공격 · 2 위험 · 3 이동 중 · 4 지원 요청). 자동 테스트·디버그용. */
	UFUNCTION(Exec)
	void FPGSignal(int32 Kind);

protected:
	virtual void SetupInputComponent() override;

private:
	void SignalPressed();
	void SignalReleased();
	void PadSignal(int32 Kind);
	void PadAttack();
	void PadOnMyWay();
	void PadAssist();
	void PadDanger();
};
