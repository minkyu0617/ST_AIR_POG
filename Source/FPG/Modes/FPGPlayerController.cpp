#include "Modes/FPGPlayerController.h"

#include "UI/FPGHUD.h"

#include "Components/InputComponent.h"

void AFPGPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();
	if (!InputComponent) { return; }
	for (const FKey& Key : { EKeys::Escape, EKeys::Gamepad_Special_Right })
	{
		FInputKeyBinding& B = InputComponent->BindKey(Key, IE_Pressed, this, &AFPGPlayerController::FPGPause);
		B.bExecuteWhenPaused = true;
	}
}

void AFPGPlayerController::FPGPause()
{
	if (AFPGHUD* Hud = Cast<AFPGHUD>(GetHUD())) { Hud->TogglePauseMenu(); }
}
