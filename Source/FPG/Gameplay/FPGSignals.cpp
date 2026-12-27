#include "Gameplay/FPGSignals.h"

#include "Combat/FPGHealthComponent.h"
#include "Core/FPGActorIterator.h"
#include "Core/Services/FPGDataRegistry.h"
#include "Core/Services/FPGProfileSave.h"
#include "Core/Services/FPGProfileSubsystem.h"
#include "Flight/FPGAircraftPawn.h"
#include "Gameplay/FPGBotPilotComponent.h"
#include "Gameplay/FPGItemRules.h"
#include "Gameplay/FPGScenarioDirector.h"
#include "Gameplay/FPGTeamMatchDirector.h"

#include "Engine/World.h"

#define LOCTEXT_NAMESPACE "FPGSignals"

void UFPGSignalSubsystem::FollowTargets() const
{
	for (FFPGSignal& S : Signals)
	{
		const AActor* T = S.Target.Get();
		if (T && AFPGTeamMatchDirector::IsVisibleToTeam(this, S.Team, T)) { S.Location = T->GetActorLocation(); }
	}
}

FText FPGSignals::Label(EFPGSignal Kind)
{
	switch (Kind)
	{
	case EFPGSignal::Attack:  return LOCTEXT("Attack", "공격");
	case EFPGSignal::Danger:  return LOCTEXT("Danger", "위험");
	case EFPGSignal::OnMyWay: return LOCTEXT("OnMyWay", "이동 중");
	case EFPGSignal::Assist:  return LOCTEXT("Assist", "지원 요청");
	default:                  return LOCTEXT("Ping", "여기");
	}
}

FLinearColor FPGSignals::KindColor(EFPGSignal Kind, const FLinearColor& SenderColor)
{
	// HUD 토큰(FPGHudStyle)과 같은 색 — Lock · HpCritical · Boost · HpHealthy
	switch (Kind)
	{
	case EFPGSignal::Attack:  return FLinearColor(FColor::FromHex(TEXT("FF8A1F")));
	case EFPGSignal::Danger:  return FLinearColor(FColor::FromHex(TEXT("FF4D5E")));
	case EFPGSignal::OnMyWay: return FLinearColor(FColor::FromHex(TEXT("5CC8FF")));
	case EFPGSignal::Assist:  return FLinearColor(FColor::FromHex(TEXT("4BE3C1")));
	default:                  return SenderColor;
	}
}

UFPGSignalSubsystem* UFPGSignalSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UFPGSignalSubsystem>() : nullptr;
}

float UFPGSignalSubsystem::Tune(const TCHAR* Key, float Fallback) const
{
	return FPGItems::Combat(this, Key, Fallback);
}

bool UFPGSignalSubsystem::IsTeamContext() const
{
	UWorld* World = GetWorld();
	return World && (AFPGTeamMatchDirector::Get(World) || AFPGScenarioDirector::Get(World));
}

FString UFPGSignalSubsystem::NameOf(const AFPGAircraftPawn* P) const
{
	if (const AFPGTeamMatchDirector* D = AFPGTeamMatchDirector::Get(GetWorld()))
	{
		for (const AFPGTeamMatchDirector::FMember& Mb : D->GetMembers())
		{
			if (Mb.Pawn.Get() == P && !Mb.Name.IsEmpty()) { return Mb.Name; }
		}
	}
	if (P && P->IsPlayerControlled())
	{
		if (const UFPGProfileSubsystem* Profiles = UFPGProfileSubsystem::Get(this))
		{
			if (!Profiles->GetProfile()->PilotName.IsEmpty()) { return Profiles->GetProfile()->PilotName; }
		}
		return LOCTEXT("Me", "나").ToString();
	}
	return P ? P->GetName() : FString();
}

FLinearColor UFPGSignalSubsystem::ColorOf(const AFPGAircraftPawn* P) const
{
	const UFPGDataRegistry* Reg = FPGItems::Registry(this);
	if (P && P->GetTeam() >= 0 && Reg) { return Reg->GetTeamColor(P->GetTeam()); }
	return FLinearColor(FColor::FromHex(TEXT("FFC23D")));   // 개인전 — HUD 선택색
}

void UFPGSignalSubsystem::Prune(float Now)
{
	Signals.RemoveAll([Now](const FFPGSignal& S) { return S.EndTime <= Now; });
}

bool UFPGSignalSubsystem::IsVisibleTo(const FFPGSignal& S, const AFPGAircraftPawn* Viewer)
{
	if (!Viewer) { return false; }
	if (S.Sender.Get() == Viewer) { return true; }
	return S.Team >= 0 && S.Team == Viewer->GetTeam();
}

float UFPGSignalSubsystem::GetMutedRemaining(const AFPGAircraftPawn* Sender) const
{
	const FSenderState* St = SenderStates.Find(const_cast<AFPGAircraftPawn*>(Sender));
	const UWorld* World = GetWorld();
	return (St && World) ? FMath::Max(0.f, St->MutedUntil - World->GetTimeSeconds()) : 0.f;
}

EFPGSignalReject UFPGSignalSubsystem::RequestSignal(AFPGAircraftPawn* Sender, EFPGSignal Kind, const FVector& Location, AActor* Target)
{
	UWorld* World = GetWorld();
	if (!Sender || !World || Kind == EFPGSignal::Count) { return EFPGSignalReject::NoSender; }
	const float Now = World->GetTimeSeconds();
	Prune(Now);

	// ── 도배 제한 (docs/05 §5.4 · D-50) ──
	FSenderState& St = SenderStates.FindOrAdd(Sender);
	if (Now < St.MutedUntil) { return EFPGSignalReject::Muted; }
	if (Now - St.LastAt < Tune(TEXT("SIGNAL_COOLDOWN_SEC"), 0.5f)) { return EFPGSignalReject::Cooldown; }
	const float Window = Tune(TEXT("SIGNAL_SPAM_WINDOW_SEC"), 5.f);
	St.Recent.RemoveAll([Now, Window](float T) { return Now - T > Window; });
	St.Recent.Add(Now);
	St.LastAt = Now;
	if (St.Recent.Num() > FMath::RoundToInt(Tune(TEXT("SIGNAL_SPAM_COUNT"), 4.f)))
	{
		St.MutedUntil = Now + Tune(TEXT("SIGNAL_SPAM_MUTE_SEC"), 8.f);
		St.Recent.Reset();
		return EFPGSignalReject::Muted;
	}

	// ── 한 사람당 동시 개수 — 넘치면 가장 오래된 것부터 ──
	const int32 MaxPer = FMath::Max(1, FMath::RoundToInt(Tune(TEXT("SIGNAL_MAX_PER_PLAYER"), 3.f)));
	int32 Mine = 0;
	for (const FFPGSignal& S : Signals) { if (S.Sender.Get() == Sender) { ++Mine; } }
	for (int32 i = 0; i < Signals.Num() && Mine >= MaxPer; )
	{
		if (Signals[i].Sender.Get() == Sender) { Signals.RemoveAt(i); --Mine; } else { ++i; }
	}

	FFPGSignal& S = Signals.AddDefaulted_GetRef();
	S.Id = NextId++;
	S.Kind = Kind;
	S.Location = Location;
	S.Target = Target;
	S.Sender = Sender;
	S.SenderName = NameOf(Sender);
	S.Team = IsTeamContext() ? Sender->GetTeam() : -1;
	S.Color = FPGSignals::KindColor(Kind, ColorOf(Sender));
	S.StartTime = Now;
	S.EndTime = Now + Tune(Kind == EFPGSignal::Ping ? TEXT("SIGNAL_PING_SEC") : TEXT("SIGNAL_LIFETIME_SEC"), Kind == EFPGSignal::Ping ? 20.f : 8.f);

	FollowTargets();   // 대상이 보이면 처음부터 대상 자리에
	const FFPGSignal Copy = S;   // OnSignal 안에서 배열이 바뀌어도 안전하게
	if (Copy.Team >= 0) { OrderBots(Copy); }
	OnSignal.Broadcast(Copy);
	return EFPGSignalReject::None;
}

void UFPGSignalSubsystem::GetVisibleSignals(const AFPGAircraftPawn* Viewer, TArray<FFPGSignal>& Out) const
{
	const UWorld* World = GetWorld();
	const float Now = World ? World->GetTimeSeconds() : 0.f;
	FollowTargets();
	for (const FFPGSignal& S : Signals)
	{
		if (S.EndTime > Now && IsVisibleTo(S, Viewer)) { Out.Add(S); }
	}
}

void UFPGSignalSubsystem::OrderBots(const FFPGSignal& S)
{
	// 같은 팀의 자동 조종 기체 중 신호 지점(지원 요청이면 보낸 사람)에 가까운 몇 명만 움직입니다.
	// 전원이 몰려가면 팀전 공격·수비 배치(D-37)가 무너지기 때문입니다.
	AFPGAircraftPawn* Sender = S.Sender.Get();
	if (!Sender) { return; }
	const int32 Count = FMath::RoundToInt(Tune(TEXT("SIGNAL_BOT_RESPONDERS"), 2.f));
	if (Count <= 0) { return; }

	const FVector Focus = S.Kind == EFPGSignal::Assist ? Sender->GetActorLocation() : S.GetLocation();
	TArray<TPair<double, AFPGAircraftPawn*>> Candidates;
	for (TFPGActorIterator<AFPGAircraftPawn> It(GetWorld()); It; ++It)
	{
		AFPGAircraftPawn* P = *It;
		UFPGBotPilotComponent* Bot = P->GetBotPilot();
		if (P == Sender || P->GetTeam() != S.Team || P->IsPlayerControlled() || !Bot || !Bot->IsEnabled()) { continue; }
		if (!P->GetHealth() || P->GetHealth()->IsDead() || P->IsHidden()) { continue; }
		Candidates.Emplace(FVector::DistSquared(P->GetActorLocation(), Focus), P);
	}
	Candidates.Sort([](const TPair<double, AFPGAircraftPawn*>& A, const TPair<double, AFPGAircraftPawn*>& B) { return A.Key < B.Key; });

	const float Follow = Tune(TEXT("SIGNAL_BOT_FOLLOW_SEC"), 15.f);
	for (int32 i = 0; i < FMath::Min(Count, Candidates.Num()); ++i)
	{
		AActor* Target = S.Kind == EFPGSignal::Assist ? static_cast<AActor*>(Sender) : S.Target.Get();
		Candidates[i].Value->GetBotPilot()->SetSignalOrder(S.Kind, S.GetLocation(), Target, Follow);
	}
}

#undef LOCTEXT_NAMESPACE
