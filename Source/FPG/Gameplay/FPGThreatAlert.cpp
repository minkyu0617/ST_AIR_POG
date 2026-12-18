#include "Gameplay/FPGThreatAlert.h"

#include "Combat/FPGHealthComponent.h"
#include "Core/FPGActorIterator.h"
#include "Flight/FPGAircraftPawn.h"
#include "Flight/FlightMovementComponent.h"
#include "Gameplay/FPGCombatActors.h"
#include "Gameplay/FPGItemRules.h"
#include "Gameplay/FPGLoadoutComponent.h"
#include "Gameplay/FPGTeamMatchDirector.h"

// ─────────────────────────────────────────────────────────────
// 연출값
// ─────────────────────────────────────────────────────────────

FFPGThreatAlertTuning FFPGThreatAlertTuning::FromData(const UObject* Ctx)
{
	FFPGThreatAlertTuning T;
	auto V = [Ctx](const TCHAR* Key, float Fallback) { return FPGItems::Combat(Ctx, Key, Fallback); };
	T.WarningCount = FMath::Clamp(FMath::RoundToInt(V(TEXT("THREAT_WARNING_COUNT"), T.WarningCount)), 0, 5);
	T.WarningGapSec = FMath::Max(0.3f, V(TEXT("THREAT_WARNING_GAP_SEC"), T.WarningGapSec));
	T.CalloutGapSec = FMath::Max(0.3f, V(TEXT("THREAT_CALLOUT_GAP_SEC"), T.CalloutGapSec));
	T.CalloutHoldSec = FMath::Max(0.5f, V(TEXT("THREAT_CALLOUT_HOLD_SEC"), T.CalloutHoldSec));
	T.AbortGraceSec = FMath::Max(0.f, V(TEXT("THREAT_ABORT_GRACE_SEC"), T.AbortGraceSec));
	T.RearmSec = FMath::Max(0.f, V(TEXT("THREAT_REARM_SEC"), T.RearmSec));
	T.CooldownSec[static_cast<int32>(EFPGThreatKind::EnemyApproach)] = V(TEXT("THREAT_COOLDOWN_APPROACH_SEC"), T.CooldownSec[1]);
	T.CooldownSec[static_cast<int32>(EFPGThreatKind::EnemyLock)] = V(TEXT("THREAT_COOLDOWN_LOCK_SEC"), T.CooldownSec[2]);
	T.CooldownSec[static_cast<int32>(EFPGThreatKind::MissileIncoming)] = V(TEXT("THREAT_COOLDOWN_MISSILE_SEC"), T.CooldownSec[3]);
	T.EdgeMaxAlpha = FMath::Clamp(V(TEXT("THREAT_EDGE_MAX_ALPHA"), T.EdgeMaxAlpha), 0.f, 1.f);
	T.ApproachRangeM = V(TEXT("THREAT_APPROACH_RANGE_M"), T.ApproachRangeM);
	T.ApproachClosingMps = V(TEXT("THREAT_APPROACH_CLOSING_MPS"), T.ApproachClosingMps);
	T.ApproachConeDeg = V(TEXT("THREAT_APPROACH_CONE_DEG"), T.ApproachConeDeg);
	return T;
}

// ─────────────────────────────────────────────────────────────
// 경보 순서
// ─────────────────────────────────────────────────────────────

void FFPGThreatAlert::Reset()
{
	const FFPGThreatAlertTuning Keep = Tuning;
	*this = FFPGThreatAlert();
	Tuning = Keep;
}

void FFPGThreatAlert::Disarm(EFPGThreatKind UpTo)
{
	// 급한 위협을 외쳤으면 그보다 덜 급한 것도 이미 말한 셈입니다.
	for (int32 k = 1; k <= Idx(UpTo); ++k) { bArmed[k] = false; }
}

void FFPGThreatAlert::Start(float Now, EFPGThreatKind Kind)
{
	SeqKind = Kind;
	SeqStep = 0;
	NextCueAt = Now;
	LastAlertAt[Idx(Kind)] = Now;
	EpisodeKind = FMath::Max(EpisodeKind, Kind);
	Disarm(Kind);
}

void FFPGThreatAlert::Update(float Now, EFPGThreatKind InCurrent, TArray<FCue>& OutCues)
{
	Current = InCurrent;
	if (Current != EFPGThreatKind::None)
	{
		LastThreatAt = Now;
		// 급한 위협이 있으면 덜 급한 위협도 "있는 것"으로 칩니다 — 미사일이 지나간 직후 록온을 따로 외치지 않게.
		for (int32 k = 1; k <= Idx(Current); ++k) { LastSeenAt[k] = Now; }
	}

	// 다시 무장 — RearmSec 동안 안 보인 위협
	for (int32 k = 1; k < Idx(EFPGThreatKind::Count); ++k)
	{
		if (!bArmed[k] && Now - LastSeenAt[k] >= Tuning.RearmSec) { bArmed[k] = true; }
	}
	// 위협 구간 = 외쳐서(또는 더 급한 것을 외쳐서) 아직 무장이 풀린 위협 중 가장 급한 것.
	// 미사일이 지나간 뒤에도 록온이 남아 있으면 화면은 록온으로 이어집니다.
	EpisodeKind = EFPGThreatKind::None;
	for (int32 k = Idx(EFPGThreatKind::Count) - 1; k >= 1; --k)
	{
		if (!bArmed[k]) { EpisodeKind = static_cast<EFPGThreatKind>(k); break; }
	}

	// 위협이 사라졌으면 남은 말은 취소
	if (SeqKind != EFPGThreatKind::None && Current == EFPGThreatKind::None && Now - LastThreatAt > Tuning.AbortGraceSec)
	{
		SeqKind = EFPGThreatKind::None;
	}

	// 시작 · 격상
	if (Current != EFPGThreatKind::None && bArmed[Idx(Current)] && Now - LastAlertAt[Idx(Current)] >= Tuning.CooldownSec[Idx(Current)])
	{
		if (SeqKind == EFPGThreatKind::None)
		{
			Start(Now, Current);
		}
		else if (Current > SeqKind)
		{
			// 아직 종류를 말하기 전 — 마지막 한 마디만 더 급한 위협으로 (Warning 을 처음부터 다시 세지 않음)
			SeqKind = Current;
			LastAlertAt[Idx(Current)] = Now;
			EpisodeKind = FMath::Max(EpisodeKind, Current);
			Disarm(Current);
		}
	}

	// 말하기 — 한 틱에 한 마디
	if (SeqKind != EFPGThreatKind::None && Now >= NextCueAt)
	{
		FCue Cue;
		Cue.Kind = SeqKind;
		if (SeqStep < Tuning.WarningCount)
		{
			Cue.Voice = EFPGThreatVoice::Warning;
			Cue.Index = SeqStep;
			++SeqStep;
			NextCueAt = Now + (SeqStep < Tuning.WarningCount ? Tuning.WarningGapSec : Tuning.CalloutGapSec);
			bLastCueCallout = false;
		}
		else
		{
			Cue.Voice = EFPGThreatVoice::Callout;
			bLastCueCallout = true;
			LastShown = SeqKind;
			SeqKind = EFPGThreatKind::None;
		}
		LastCueAt = Now;
		OutCues.Add(Cue);
	}

	const EFPGThreatKind Live = LiveShownKind(Now);
	if (Live != EFPGThreatKind::None) { LastShown = Live; LastLiveAt = Now; }
}

EFPGThreatKind FFPGThreatAlert::LiveShownKind(float Now) const
{
	if (SeqKind != EFPGThreatKind::None) { return FMath::Max(SeqKind, Current); }
	if (bLastCueCallout && Now - LastCueAt < Tuning.CalloutHoldSec) { return FMath::Max(LastShown, Current); }
	if (EpisodeKind != EFPGThreatKind::None && Current != EFPGThreatKind::None) { return Current; }
	return EFPGThreatKind::None;
}

EFPGThreatKind FFPGThreatAlert::GetShownKind(float Now) const
{
	const EFPGThreatKind Live = LiveShownKind(Now);
	if (Live != EFPGThreatKind::None) { return Live; }
	// 위협이 사라진 직후 — 잠깐 남겨 서서히 빠지게
	return (Now - LastLiveAt < FadeSec) ? LastShown : EFPGThreatKind::None;
}

float FFPGThreatAlert::CueEnvelope(float Now) const
{
	const float Dt = Now - LastCueAt;
	if (Dt < 0.f) { return 0.f; }
	if (Dt < AttackSec) { return FMath::InterpEaseOut(0.f, 1.f, Dt / AttackSec, 2.f); }
	// 천천히 빠짐 — Warning 은 다음 Warning 직전까지, 종류 한 마디는 CalloutHoldSec 동안
	const float Decay = bLastCueCallout ? Tuning.CalloutHoldSec : FMath::Max(Tuning.WarningGapSec - AttackSec, 0.2f) * 0.95f;
	const float T = (Dt - AttackSec) / Decay;
	return T < 1.f ? 0.5f + 0.5f * FMath::Cos(PI * T) : 0.f;
}

float FFPGThreatAlert::GetPulse(float Now) const
{
	const EFPGThreatKind Live = LiveShownKind(Now);
	const float Env = CueEnvelope(Now);
	if (Live != EFPGThreatKind::None)
	{
		if (IsSpeaking(Now))
		{
			// 말하는 동안 — 말 한 마디마다 차올랐다 빠짐. 사이에도 아주 옅게 남겨 긴장을 유지
			return FMath::Max(Env, 0.12f);
		}
		// 경보 뒤 위협이 남아 있으면 느린 숨쉬기
		const float Ph = (Now - LastCueAt) / FMath::Max(Tuning.BreathPeriodSec, 0.5f);
		const float Breath = FMath::Lerp(Tuning.BreathFloor, Tuning.BreathPeak, 0.5f - 0.5f * FMath::Cos(2.f * PI * Ph));
		return FMath::Max(Env, Breath);
	}
	if (GetShownKind(Now) != EFPGThreatKind::None)
	{
		const float Fade = 1.f - FMath::Clamp((Now - LastLiveAt) / FadeSec, 0.f, 1.f);
		return FMath::Max(Env, Tuning.BreathFloor) * Fade;
	}
	return 0.f;
}

float FFPGThreatAlert::GetBannerAlpha(float Now) const
{
	if (LiveShownKind(Now) != EFPGThreatKind::None)
	{
		return IsSpeaking(Now) ? 0.75f + 0.25f * CueEnvelope(Now) : 0.85f;
	}
	if (GetShownKind(Now) != EFPGThreatKind::None)
	{
		return 0.85f * (1.f - FMath::Clamp((Now - LastLiveAt) / FadeSec, 0.f, 1.f));
	}
	return 0.f;
}

const TCHAR* FFPGThreatAlert::CalloutText(EFPGThreatKind Kind)
{
	switch (Kind)
	{
	case EFPGThreatKind::MissileIncoming: return TEXT("MISSILE INCOMING");
	case EFPGThreatKind::EnemyLock:       return TEXT("ENEMY LOCK DETECTED");
	case EFPGThreatKind::EnemyApproach:   return TEXT("ENEMY AIRCRAFT APPROACHING");
	default:                              return TEXT("");
	}
}

const TCHAR* FFPGThreatAlert::CalloutSubtext(EFPGThreatKind Kind)
{
	switch (Kind)
	{
	case EFPGThreatKind::MissileIncoming: return TEXT("미사일 접근 — 플레어로 회피");
	case EFPGThreatKind::EnemyLock:       return TEXT("적이 나를 조준 중 — 급선회·연막");
	case EFPGThreatKind::EnemyApproach:   return TEXT("적기 접근");
	default:                              return TEXT("");
	}
}

// ─────────────────────────────────────────────────────────────
// 판정
// ─────────────────────────────────────────────────────────────

namespace FPGThreat
{
	bool IsApproaching(const FVector& ToEnemyCm, const FVector& RelVelCmps, const FVector& EnemyForward, const FFPGThreatAlertTuning& Tuning)
	{
		const double Dist = ToEnemyCm.Size();
		if (Dist < 1.0 || Dist > Tuning.ApproachRangeM * 100.0) { return false; }
		const FVector Dir = ToEnemyCm / Dist;   // 나 → 적
		// 거리가 줄어드는 빠르기 (m/s) — 적이 나에게 오는 성분
		const double ClosingMps = -(RelVelCmps | Dir) / 100.0;
		if (ClosingMps < Tuning.ApproachClosingMps) { return false; }
		// 적 기수가 나를 향함 (그냥 스쳐 가는 적·내가 쫓아가는 적은 빼기)
		const double Cos = EnemyForward.GetSafeNormal() | (-Dir);
		return Cos >= FMath::Cos(FMath::DegreesToRadians(Tuning.ApproachConeDeg));
	}

	EFPGThreatKind Sense(const AFPGAircraftPawn* Me, const FFPGThreatAlertTuning& Tuning)
	{
		UWorld* World = Me ? Me->GetWorld() : nullptr;
		const UFPGLoadoutComponent* L = Me ? Me->GetLoadout() : nullptr;
		if (!World || !L || (Me->GetHealth() && Me->GetHealth()->IsDead())) { return EFPGThreatKind::None; }

		// ① 나를 쫓는 미사일 (표적이 나이고 놓치지 않은 것)
		for (TFPGActorIterator<AFPGProjectile> It(World); It; ++It)
		{
			if (It->GetTarget() == Me && !It->HasLostTarget() && It->GetShooter() != Me) { return EFPGThreatKind::MissileIncoming; }
		}
		// ② 추적·록온·조준 당함 (서버가 건 W1·W2 경고)
		if (EnumHasAnyFlags(L->GetWarnings(), EFPGWarn::Lock | EFPGWarn::Aim)) { return EFPGThreatKind::EnemyLock; }

		// ③ 적기 접근 — 우리 팀 레이더에 잡힌 적만 (스텔스를 소리로 들키지 않게, D-40)
		const UFlightMovementComponent* MyMove = Me->GetFlightMovement();
		const FVector MyVel = MyMove ? MyMove->GetStateSnapshot().Velocity : FVector::ZeroVector;
		for (AFPGAircraftPawn* E : L->GetEnemies())
		{
			if (!AFPGTeamMatchDirector::IsVisibleToTeam(Me, Me->GetTeam(), E)) { continue; }
			const UFlightMovementComponent* EM = E->GetFlightMovement();
			const FVector EVel = EM ? EM->GetStateSnapshot().Velocity : FVector::ZeroVector;
			if (IsApproaching(E->GetActorLocation() - Me->GetActorLocation(), EVel - MyVel, E->GetActorForwardVector(), Tuning))
			{
				return EFPGThreatKind::EnemyApproach;
			}
		}
		return EFPGThreatKind::None;
	}
}
