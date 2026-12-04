#include "Gameplay/FPGMatchFlow.h"

#include "Engine/World.h"
#include "TimerManager.h"

UFPGMatchFlowSubsystem* UFPGMatchFlowSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UFPGMatchFlowSubsystem>() : nullptr;
}

void UFPGMatchFlowSubsystem::BeginCountdown(float Seconds, const FText& Subtitle, TFunction<void()> OnGo)
{
	UWorld* World = GetWorld();
	PendingGo = MoveTemp(OnGo);
	if (!World || Seconds <= 0.f)
	{
		HandleGo();
		return;
	}
	Phase = EFPGMatchPhase::Countdown;
	CountdownTotal = Seconds;
	CountdownEnd = World->GetTimeSeconds() + Seconds;
	CountdownSubtitle = Subtitle;
	World->GetTimerManager().SetTimer(GoTimer, FTimerDelegate::CreateUObject(this, &UFPGMatchFlowSubsystem::HandleGo), Seconds, false);
	OnCountdownStarted.Broadcast();
}

float UFPGMatchFlowSubsystem::GetCountdownRemaining() const
{
	const UWorld* World = GetWorld();
	return (Phase == EFPGMatchPhase::Countdown && World) ? FMath::Max(0.f, CountdownEnd - World->GetTimeSeconds()) : 0.f;
}

void UFPGMatchFlowSubsystem::HandleGo()
{
	MarkPlaying();
	TFunction<void()> Go = MoveTemp(PendingGo);
	PendingGo = nullptr;
	if (Go) { Go(); }
}

void UFPGMatchFlowSubsystem::MarkPlaying()
{
	Phase = EFPGMatchPhase::Playing;
	PlayingSince = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f;
	OnPlaying.Broadcast();
}

void UFPGMatchFlowSubsystem::FinishMatch(FFPGMatchResult&& InResult)
{
	Result = MoveTemp(InResult);
	Phase = EFPGMatchPhase::Finished;
	OnFinished.Broadcast();
}
