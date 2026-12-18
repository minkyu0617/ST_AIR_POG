#include "Flight/FPGAircraftAudio.h"

#include "Combat/FPGHealthComponent.h"
#include "Core/Services/FPGDataRegistry.h"
#include "Flight/FPGAircraftPawn.h"
#include "Flight/FlightMovementComponent.h"
#include "Gameplay/FPGItemRules.h"
#include "Gameplay/FPGLoadoutComponent.h"

#include "Components/AudioComponent.h"
#include "Engine/World.h"

namespace
{
	// 소리 연출값 (밸런스 수치 아님 — 재질 값처럼 코드에 둡니다, P5 대상 아님).
	constexpr float GunGapSec = 0.2f;        // 이 시간 동안 발사가 없으면 사격 끝 (기총 쿨다운 0.083 초, DT_Item)
	constexpr float GunLoopAfterSec = 0.3f;  // 이보다 길게 누르면 버스트 → 연사 루프 (docs/18 "기관포 3단")
	constexpr float FlybyRadiusCm = 25000.f; // 250 m 안을 스쳐 가면 플라이바이
	constexpr float FlybyCooldownSec = 4.f;
	constexpr float HitSoundGapSec = 0.15f;  // 기총에 연달아 맞을 때 같은 피격음이 겹쳐 터지지 않게
}

UFPGAircraftAudioComponent::UFPGAircraftAudioComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bTickEvenWhenPaused = false;
}

UFPGAircraftAudioComponent* UFPGAircraftAudioComponent::Of(const AActor* Actor)
{
	return Actor ? Actor->FindComponentByClass<UFPGAircraftAudioComponent>() : nullptr;
}

AFPGAircraftPawn* UFPGAircraftAudioComponent::Pawn() const { return Cast<AFPGAircraftPawn>(GetOwner()); }
float UFPGAircraftAudioComponent::Now() const { return GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f; }

bool UFPGAircraftAudioComponent::IsCockpit() const
{
	const AFPGAircraftPawn* P = Pawn();
	return P && !P->IsBot() && P->IsPlayerControlled() && P->IsLocallyControlled();
}

void UFPGAircraftAudioComponent::BeginPlay()
{
	Super::BeginPlay();
	if (AFPGAircraftPawn* P = Pawn())
	{
		if (UFPGHealthComponent* H = P->GetHealth())
		{
			H->OnDamaged.AddUObject(this, &UFPGAircraftAudioComponent::OnDamaged);
			H->OnDeath.AddWeakLambda(this, [this](AActor*) { OnDestroyed(); });
		}
	}
}

void UFPGAircraftAudioComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	StopAllLoops();
	Super::EndPlay(Reason);
}

UAudioComponent* UFPGAircraftAudioComponent::Loop(EFPGSfx Sfx, bool b3D)
{
	const uint8 Key = static_cast<uint8>(Sfx);
	if (TObjectPtr<UAudioComponent>* Found = Loops.Find(Key)) { return *Found; }
	UAudioComponent* C = FPGSounds::MakeLoop(GetOwner(), Sfx, b3D);
	Loops.Add(Key, C);   // 에셋이 없으면 nullptr 도 기억해 매 틱 다시 찾지 않습니다
	return C;
}

void UFPGAircraftAudioComponent::SetLoop(EFPGSfx Sfx, bool b3D, bool bOn, float Volume, float Pitch, float FadeSec)
{
	if (!bOn)
	{
		if (TObjectPtr<UAudioComponent>* Found = Loops.Find(static_cast<uint8>(Sfx)))
		{
			if (*Found && (*Found)->IsPlaying()) { (*Found)->FadeOut(FadeSec, 0.f); }
		}
		return;
	}
	UAudioComponent* C = Loop(Sfx, b3D);
	if (!C) { return; }
	C->SetVolumeMultiplier(FMath::Max(Volume * FPGSounds::UserVolume(this), 0.001f));
	C->SetPitchMultiplier(Pitch);
	if (!C->IsPlaying())
	{
		C->Play();
		FPGSounds::NotePlayed(Sfx);
	}
}

void UFPGAircraftAudioComponent::StopAllLoops()
{
	for (auto& KV : Loops) { if (KV.Value) { KV.Value->Stop(); } }
}

// ─────────────────────────────────────────────────────────────
// 사건
// ─────────────────────────────────────────────────────────────

void UFPGAircraftAudioComponent::OnGunFired()
{
	const float T = Now();
	LastGunShot = T;
	if (bGunActive) { return; }
	bGunActive = true;
	GunStart = T;
	AFPGAircraftPawn* P = Pawn();
	if (!P) { return; }
	if (IsCockpit())
	{
		GunBurst = FPGSounds::Play2D(this, EFPGSfx::Cannon_Burst);
	}
	else
	{
		FPGSounds::PlayNearFar(this, EFPGSfx::Cannon_Burst_World, EFPGSfx::Cannon_Far, P->GetActorLocation(), 1.f, P);
	}
}

void UFPGAircraftAudioComponent::OnMissileFired()
{
	AFPGAircraftPawn* P = Pawn();
	if (!P) { return; }
	if (IsCockpit()) { FPGSounds::Play2D(this, EFPGSfx::Missile_Launch); }
	else { FPGSounds::PlayAt(this, EFPGSfx::Missile_Launch_World, P->GetActorLocation(), 1.f, P); }
}

void UFPGAircraftAudioComponent::OnFlare()
{
	AFPGAircraftPawn* P = Pawn();
	if (!P) { return; }
	if (IsCockpit()) { FPGSounds::Play2D(this, EFPGSfx::Flare_Dispense); }
	else { FPGSounds::PlayAt(this, EFPGSfx::Flare_Dispense_World, P->GetActorLocation(), 1.f, P); }
}

void UFPGAircraftAudioComponent::OnDamaged(float Amount, AActor* Instigator)
{
	if (Amount <= 0.f || !IsCockpit()) { return; }   // 피격음은 조종석 소리 (docs/18 Cockpit)
	AFPGAircraftPawn* P = Pawn();
	if (!P) { return; }

	// 맞힌 아이템 — DealDamage 가 피해 직전에 LastHitAt/LastHitItem 을 남깁니다. 지금 기록이 아니면 지형·잔해.
	const UFPGLoadoutComponent* L = P->GetLoadout();
	const bool bFromWeapon = L && Instigator && Instigator != P && FMath::IsNearlyEqual(L->LastHitAt, Now());
	uint8 Effect = static_cast<uint8>(EFPGItemEffect::Gun);
	if (bFromWeapon)
	{
		if (const UFPGDataRegistry* Reg = FPGItems::Registry(this))
		{
			if (const FFPGItemRow* Row = Reg->FindItem(L->LastHitItem)) { Effect = static_cast<uint8>(FPGItems::EffectOf(*Row)); }
		}
	}
	const EFPGHitCause Cause = FPGSounds::HitCause(bFromWeapon, Effect);
	float& Last = LastHitSound[static_cast<int32>(Cause)];
	if (Now() - Last < HitSoundGapSec) { return; }
	Last = Now();
	FPGSounds::Play2D(this, FPGSounds::HitSfx(Cause));
}

void UFPGAircraftAudioComponent::OnDestroyed()
{
	AFPGAircraftPawn* P = Pawn();
	if (!P) { return; }
	StopAllLoops();
	bGunActive = false;
	FPGSounds::PlayNearFar(this, EFPGSfx::Explosion_Air_Near, EFPGSfx::Explosion_Air_Far, P->GetActorLocation(), 1.f);
}

// ─────────────────────────────────────────────────────────────
// 틱
// ─────────────────────────────────────────────────────────────

void UFPGAircraftAudioComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	AFPGAircraftPawn* P = Pawn();
	if (!P || !GetWorld() || GetWorld()->GetNetMode() == NM_DedicatedServer) { return; }

	const bool bCockpit = IsCockpit();
	if (bCockpit != bWasCockpit)
	{
		// 빙의가 바뀌면(관전·교체) 조종석 ↔ 외부 소리 세트를 갈아끼웁니다.
		StopAllLoops();
		bWasCockpit = bCockpit;
	}
	const bool bAlive = !(P->GetHealth() && P->GetHealth()->IsDead());

	TickEngine(DeltaTime, bCockpit, bAlive);
	TickGun(bCockpit);
	TickThreatAlert(bCockpit, bAlive);
	TickWarnings(bCockpit, bAlive);
	TickFlyby(bCockpit, bAlive);
}

void UFPGAircraftAudioComponent::TickEngine(float DeltaTime, bool bCockpit, bool bAlive)
{
	AFPGAircraftPawn* P = Pawn();
	const UFlightMovementComponent* M = P ? P->GetFlightMovement() : nullptr;
	if (!M) { return; }
	const bool bBoost = bAlive && M->GetBoostRemaining() > 0.f;
	// 켜질 땐 빠르게, 꺼질 땐 천천히 (엔진 화염과 같은 감각, D-39)
	SmoothAB = FMath::FInterpTo(SmoothAB, bBoost ? 1.f : 0.f, DeltaTime, bBoost ? 10.f : 2.5f);

	if (bCockpit)
	{
		float W[3], Pitch;
		FPGSounds::EngineMix(M->GetThrottle(), SmoothAB, W, Pitch);
		SetLoop(EFPGSfx::Engine_Idle_Loop, false, bAlive && W[0] > 0.01f, W[0], Pitch, 0.4f);
		SetLoop(EFPGSfx::Engine_Cruise_Loop, false, bAlive && W[1] > 0.01f, W[1], Pitch, 0.4f);
		SetLoop(EFPGSfx::Engine_Afterburner_Loop, false, bAlive && W[2] > 0.01f, W[2], Pitch, 0.6f);
		if (bBoost && !bWasBoosting) { FPGSounds::Play2D(this, EFPGSfx::Afterburner_Ignite); }
	}
	else
	{
		// 다른 기체 — 원거리 제트음을 몸에 붙여 둡니다. 거리 감쇠·로우패스는 World 감쇠가 처리.
		SetLoop(EFPGSfx::Jet_Far_Loop, true, bAlive, 0.6f + 0.4f * FMath::Clamp(M->GetThrottle(), 0.f, 1.f), 1.f, 0.5f);
	}
	bWasBoosting = bBoost;
}

void UFPGAircraftAudioComponent::TickGun(bool bCockpit)
{
	if (!bGunActive) { return; }
	const float T = Now();
	const EFPGSfx LoopSfx = bCockpit ? EFPGSfx::Cannon_Fire_Loop : EFPGSfx::Cannon_Fire_Loop_World;
	if (T - LastGunShot > GunGapSec)
	{
		// 사격 끝 — 연사 중이었으면 루프를 끊고 스핀다운
		bGunActive = false;
		const UAudioComponent* C = Loops.FindRef(static_cast<uint8>(LoopSfx));
		const bool bWasLooping = C && C->IsPlaying();
		SetLoop(LoopSfx, !bCockpit, false, 1.f, 1.f, 0.05f);
		if (bWasLooping && bCockpit) { FPGSounds::Play2D(this, EFPGSfx::Cannon_Spindown); }
		return;
	}
	if (T - GunStart > GunLoopAfterSec)
	{
		if (UAudioComponent* B = GunBurst.Get()) { if (B->IsPlaying()) { B->FadeOut(0.08f, 0.f); } }
		GunBurst.Reset();
		if (bCockpit)
		{
			SetLoop(LoopSfx, false, true);
		}
		else if (const AFPGAircraftPawn* P = Pawn())
		{
			// 다른 기체의 연사 루프는 근거리 레이어만 (원거리는 처음 버스트의 Cannon_Far 로 충분)
			FVector L;
			float Near = 1.f, Far = 0.f;
			if (FPGSounds::ListenerLocation(this, L)) { FPGSounds::NearFarWeights(FVector::Dist(L, P->GetActorLocation()), Near, Far); }
			SetLoop(LoopSfx, true, Near > 0.05f, Near);
		}
	}
}

void UFPGAircraftAudioComponent::TickWarnings(bool bCockpit, bool bAlive)
{
	AFPGAircraftPawn* P = Pawn();
	if (!bCockpit || !P)
	{
		return;
	}
	const UFPGLoadoutComponent* L = P->GetLoadout();
	const UFlightMovementComponent* M = P->GetFlightMovement();
	const bool bLock = bAlive && L && L->GetLockTarget() != nullptr;
	const bool bThreat = bAlive && L && EnumHasAnyFlags(L->GetWarnings(), EFPGWarn::Lock | EFPGWarn::Aim);
	const bool bStall = bAlive && M && M->GetStateSnapshot().State == EFlightState::Stall;
	// 경고 > 자기 엔진 > 무기 (docs/11 §11.5 믹싱 우선순위) — 경보가 울리면 록온 톤은 낮춥니다.
	// 경보 음성(D-75)이 말하는 동안은 경보음을 낮춰 목소리가 묻히지 않게.
	SetLoop(EFPGSfx::Missile_Warning_Loop, false, bThreat, ThreatAlert.IsSpeaking(Now()) ? 0.4f : 1.f);
	SetLoop(EFPGSfx::Stall_Warning_Loop, false, bStall, 0.9f);
	SetLoop(EFPGSfx::Lockon_Tone_Loop, false, bLock, bThreat ? 0.35f : 0.7f);
}

void UFPGAircraftAudioComponent::TickThreatAlert(bool bCockpit, bool bAlive)
{
	AFPGAircraftPawn* P = Pawn();
	if (!bCockpit || !bAlive || !P)
	{
		// 격추·관전·기체 교체 — 말도 화면도 끔
		ThreatAlert.Reset();
		if (UAudioComponent* V = ThreatVoice.Get()) { if (V->IsPlaying()) { V->FadeOut(0.15f, 0.f); } }
		ThreatVoice.Reset();
		return;
	}
	if (!bThreatTuned)
	{
		ThreatAlert.SetTuning(FFPGThreatAlertTuning::FromData(this));
		bThreatTuned = true;
	}
	TArray<FFPGThreatAlert::FCue> Cues;
	ThreatAlert.Update(Now(), FPGThreat::Sense(P, ThreatAlert.GetTuning()), Cues);
	for (const FFPGThreatAlert::FCue& Cue : Cues)
	{
		EFPGSfx Sfx = EFPGSfx::VO_Warning;
		if (Cue.Voice == EFPGThreatVoice::Callout)
		{
			switch (Cue.Kind)
			{
			case EFPGThreatKind::MissileIncoming: Sfx = EFPGSfx::VO_Missile_Incoming; break;
			case EFPGThreatKind::EnemyLock:       Sfx = EFPGSfx::VO_Enemy_Lock; break;
			default:                              Sfx = EFPGSfx::VO_Enemy_Approaching; break;
			}
		}
		if (UAudioComponent* Prev = ThreatVoice.Get()) { if (Prev->IsPlaying()) { Prev->FadeOut(0.05f, 0.f); } }
		ThreatVoice = FPGSounds::Play2D(this, Sfx, 1.f);
	}
}

void UFPGAircraftAudioComponent::TickFlyby(bool bCockpit, bool bAlive)
{
	AFPGAircraftPawn* P = Pawn();
	if (bCockpit || !bAlive || !P || Now() < NextFlyby) { return; }
	FVector L;
	if (!FPGSounds::ListenerLocation(this, L)) { return; }
	const FVector To = L - P->GetActorLocation();
	const float Dist = To.Size();
	if (Dist > FlybyRadiusCm || Dist < 1.f) { return; }
	// 다가오는 중일 때만 (지나간 뒤 다시 울리지 않게)
	const FVector Vel = P->GetActorForwardVector() * (P->GetFlightMovement() ? P->GetFlightMovement()->GetSpeed() : 0.f);
	if ((Vel | (To / Dist)) <= 0.f) { return; }
	NextFlyby = Now() + FlybyCooldownSec;
	FPGSounds::PlayAt(this, EFPGSfx::Flyby_Jet, P->GetActorLocation(), 1.f, P);
	// 애프터버너로 스쳐 가면 소닉붐 (아케이드 해석 — 실제 초음속 판정은 없음)
	if (P->GetFlightMovement() && P->GetFlightMovement()->GetBoostRemaining() > 0.f)
	{
		FPGSounds::PlayAt(this, EFPGSfx::Sonic_Boom, P->GetActorLocation(), 1.f);
	}
}
