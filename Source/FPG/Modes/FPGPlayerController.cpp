#include "Modes/FPGPlayerController.h"

#include "Flight/FPGInputHandler.h"
#include "Gameplay/FPGSignals.h"
#include "Gameplay/FPGTeamMatchDirector.h"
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

	// 전체 지도 · 팀 신호 (D-50). 키는 FFPGKeyBindings 한 곳에서 (리바인딩 UI 는 M2 — 그때 프로필 값으로 덮어씀).
	const FFPGKeyBindings Keys;
	InputComponent->BindKey(Keys.FullMap, IE_Pressed, this, &AFPGPlayerController::FPGMap);
	InputComponent->BindKey(Keys.PadFullMap, IE_Pressed, this, &AFPGPlayerController::FPGMap);
	InputComponent->BindKey(Keys.Signal, IE_Pressed, this, &AFPGPlayerController::SignalPressed);
	InputComponent->BindKey(Keys.Signal, IE_Released, this, &AFPGPlayerController::SignalReleased);
	InputComponent->BindKey(EKeys::Gamepad_DPad_Up, IE_Pressed, this, &AFPGPlayerController::PadAttack);
	InputComponent->BindKey(EKeys::Gamepad_DPad_Right, IE_Pressed, this, &AFPGPlayerController::PadOnMyWay);
	InputComponent->BindKey(EKeys::Gamepad_DPad_Down, IE_Pressed, this, &AFPGPlayerController::PadAssist);
	InputComponent->BindKey(EKeys::Gamepad_DPad_Left, IE_Pressed, this, &AFPGPlayerController::PadDanger);
}

void AFPGPlayerController::FPGPause()
{
	AFPGHUD* Hud = Cast<AFPGHUD>(GetHUD());
	if (!Hud) { return; }
	// 지도가 열려 있으면 ESC 는 지도만 닫습니다
	if (Hud->IsFullMapOpen()) { Hud->CloseFullMap(); return; }
	Hud->TogglePauseMenu();
}

void AFPGPlayerController::FPGMap()
{
	if (AFPGHUD* Hud = Cast<AFPGHUD>(GetHUD())) { Hud->ToggleFullMap(); }
}

void AFPGPlayerController::FPGSignal(int32 Kind)
{
	if (AFPGHUD* Hud = Cast<AFPGHUD>(GetHUD())) { Hud->QuickSignal(static_cast<EFPGSignal>(FMath::Clamp(Kind, 0, int32(EFPGSignal::Count) - 1))); }
}

void AFPGPlayerController::SignalPressed()
{
	if (AFPGHUD* Hud = Cast<AFPGHUD>(GetHUD())) { Hud->BeginSignal(); }
}

void AFPGPlayerController::SignalReleased()
{
	if (AFPGHUD* Hud = Cast<AFPGHUD>(GetHUD())) { Hud->EndSignal(); }
}

void AFPGPlayerController::PadSignal(int32 Kind)
{
	// 관전 중에는 십자키가 관전 대상 바꾸기 (D-62) — 신호까지 함께 나가지 않게
	const AFPGTeamMatchDirector* D = AFPGTeamMatchDirector::Get(GetWorld());
	if (D && D->IsSpectator()) { return; }
	FPGSignal(Kind);
}

void AFPGPlayerController::PadAttack()  { PadSignal(int32(EFPGSignal::Attack)); }
void AFPGPlayerController::PadOnMyWay() { PadSignal(int32(EFPGSignal::OnMyWay)); }
void AFPGPlayerController::PadAssist()  { PadSignal(int32(EFPGSignal::Assist)); }
void AFPGPlayerController::PadDanger()  { PadSignal(int32(EFPGSignal::Danger)); }
