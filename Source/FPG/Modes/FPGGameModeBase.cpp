#include "Modes/FPGGameModeBase.h"
#include "Flight/FPGAircraftPawn.h"
#include "Modes/FPGPlayerController.h"
#include "UI/FPGHUD.h"

AFPGGameModeBase::AFPGGameModeBase()
{
	DefaultPawnClass = AFPGAircraftPawn::StaticClass();

	// docs/09 §9.4 인게임 HUD (UMG). 개발용 계측 오버레이는 `FPG.ToggleDebugHUD` 로 켭니다.
	HUDClass = AFPGHUD::StaticClass();

	// ESC 일시정지 메뉴 (docs/09 §9.1). 비행 입력은 기체가 직접 읽습니다.
	PlayerControllerClass = AFPGPlayerController::StaticClass();

	// docs/16 AR2 — 싱글도 리슨 서버로 실행합니다.
	// 싱글을 네트워크와 무관하게 짜면 M3에서 재작성이 됩니다.
	bUseSeamlessTravel = true;
}
