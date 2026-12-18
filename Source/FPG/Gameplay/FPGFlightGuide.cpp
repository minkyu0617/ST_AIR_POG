#include "Gameplay/FPGFlightGuide.h"

#include "Combat/FPGHealthComponent.h"
#include "Flight/FPGAircraftPawn.h"
#include "Flight/FlightMovementComponent.h"
#include "Flight/FlightTypes.h"
#include "Gameplay/FPGBotPilotComponent.h"
#include "Gameplay/FPGItemRules.h"

#include "Engine/World.h"

namespace
{
	constexpr float M = 100.f;   // m → cm
	uint8 F(EFPGInputFlags Flag) { return static_cast<uint8>(Flag); }

	/** 사람이 누르면 추적 비행이 풀리는 조종 키 — 사격은 빠집니다 */
	const uint8 ManualMask = F(EFPGInputFlags::Thrust) | F(EFPGInputFlags::Brake) | F(EFPGInputFlags::RollLeft)
		| F(EFPGInputFlags::RollRight) | F(EFPGInputFlags::Vector) | F(EFPGInputFlags::Boost);

	FString Meters(float Cm)
	{
		const float Mtr = Cm / M;
		return Mtr >= 1000.f ? FString::Printf(TEXT("%.1f km"), Mtr / 1000.f) : FString::Printf(TEXT("%d m"), FMath::RoundToInt(Mtr));
	}

	bool IsDown(const AActor* A)
	{
		const AFPGAircraftPawn* P = Cast<AFPGAircraftPawn>(A);
		return P && P->GetHealth() && P->GetHealth()->IsDead();
	}
}

UFPGFlightGuideComponent::UFPGFlightGuideComponent()
{
	PrimaryComponentTick.bCanEverTick = false;   // 기체 Tick 이 직접 부릅니다
}

AFPGAircraftPawn* UFPGFlightGuideComponent::GetPawn() const { return Cast<AFPGAircraftPawn>(GetOwner()); }
float UFPGFlightGuideComponent::Tune(const TCHAR* Key, float Fallback) const { return FPGItems::Combat(this, Key, Fallback); }
float UFPGFlightGuideComponent::Now() const { return GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f; }

void UFPGFlightGuideComponent::SetNotice(const FString& Text)
{
	Notice = Text;
	NoticeTime = Now();
}

void UFPGFlightGuideComponent::Begin()
{
	bArrived = false;
	bPrimed = false;
	PrevManual = 0;
	LastSeenAt = Now();
	Notice.Reset();
	NoticeTime = -100.f;
}

void UFPGFlightGuideComponent::GuideToPoint(const FVector& Location, const FString& InLabel)
{
	const AFPGAircraftPawn* Me = GetPawn();
	if (!Me || IsDown(Me)) { return; }
	Begin();
	Mode = EFPGGuideMode::Point;
	PointGoal = Location;
	// 너무 낮게 고르면 지면 회피와 다투지 않게 최저 고도까지 올립니다
	PointGoal.Z = FMath::Max(PointGoal.Z, double(Tune(TEXT("GUIDE_MIN_ALTITUDE_M"), 300.f) * M));
	FollowTarget.Reset();
	bFollowEnemy = false;
	Label = InLabel.IsEmpty() ? FString(TEXT("지정 지점")) : InLabel;
}

void UFPGFlightGuideComponent::GuideFollow(AActor* Target, const FString& InLabel, bool bEnemy)
{
	const AFPGAircraftPawn* Me = GetPawn();
	if (!Me || IsDown(Me) || !Target || Target == Me || IsDown(Target)) { return; }
	Begin();
	Mode = EFPGGuideMode::Follow;
	FollowTarget = Target;
	bFollowEnemy = bEnemy;
	LastSeenLocation = Target->GetActorLocation();
	Label = InLabel.IsEmpty() ? FString(bEnemy ? TEXT("적기") : TEXT("아군기")) : InLabel;
}

void UFPGFlightGuideComponent::Cancel(const FString& Reason)
{
	if (Mode == EFPGGuideMode::None) { return; }
	Mode = EFPGGuideMode::None;
	FollowTarget.Reset();
	bArrived = false;
	if (!Reason.IsEmpty()) { SetNotice(Reason); }
}

void UFPGFlightGuideComponent::NoteTargetSeen()
{
	if (const AActor* T = FollowTarget.Get())
	{
		LastSeenAt = Now();
		LastSeenLocation = T->GetActorLocation();
	}
}

FVector UFPGFlightGuideComponent::GetGoalLocation() const
{
	if (Mode == EFPGGuideMode::Follow)
	{
		if (const AActor* T = FollowTarget.Get()) { return T->GetActorLocation(); }
		return LastSeenLocation;
	}
	return PointGoal;
}

FString UFPGFlightGuideComponent::GetStatusLine() const
{
	const AFPGAircraftPawn* Me = GetPawn();
	if (Mode == EFPGGuideMode::None || !Me) { return FString(); }
	const FString Dist = Meters(FVector::Dist(Me->GetActorLocation(), GetGoalLocation()));
	if (Mode == EFPGGuideMode::Follow)
	{
		return FString::Printf(TEXT("추적 비행 · %s 따라가는 중 · %s"), *Label, *Dist);
	}
	if (bArrived)
	{
		return FString::Printf(TEXT("추적 비행 · %s 도착 — 선회 대기"), *Label);
	}
	return FString::Printf(TEXT("추적 비행 · %s 로 이동 · %s"), *Label, *Dist);
}

bool UFPGFlightGuideComponent::ApplyToFlags(uint8& InOutFlags, float DeltaSeconds)
{
	if (Mode == EFPGGuideMode::None) { return false; }

	AFPGAircraftPawn* Me = GetPawn();
	UFPGBotPilotComponent* Pilot = Me ? Me->GetBotPilot() : nullptr;
	UFlightMovementComponent* Mv = Me ? Me->GetFlightMovement() : nullptr;
	if (!Me || !Pilot || !Mv) { Cancel(FString()); return false; }
	if (IsDown(Me)) { Cancel(TEXT("격추 — 추적 비행 해제")); return false; }

	// ── 조종 키를 새로 누르면 해제 (고를 때 누르고 있던 키는 첫 프레임에 기억해 두고 넘어갑니다) ──
	const uint8 Manual = InOutFlags & ManualMask;
	if (!bPrimed) { bPrimed = true; PrevManual = Manual; }
	const uint8 Pressed = Manual & ~PrevManual;
	PrevManual = Manual;
	if (Pressed != 0) { Cancel(TEXT("조종 입력 — 추적 비행 해제")); return false; }

	const float MaxSpeed = Mv->GetEffectiveMaxSpeed();
	const float BoostDist = Tune(TEXT("GUIDE_BOOST_DIST_M"), 1500.f) * M;
	const FVector Loc = Me->GetActorLocation();
	FVector Aim = Loc + Me->GetActorForwardVector() * 1000.f * M;
	float Speed = MaxSpeed;
	bool bBoost = false;

	if (Mode == EFPGGuideMode::Follow)
	{
		AActor* T = FollowTarget.Get();
		if (!T || T->IsActorBeingDestroyed() || IsDown(T))
		{
			Cancel(FString::Printf(TEXT("%s 격추 — 추적 비행 해제"), *Label));
			return false;
		}
		// 적이 우리 레이더에서 사라지면 위치를 계속 알려 주지 않습니다 — 마지막으로 본 곳으로 가는 지점 추적으로
		if (bFollowEnemy && Now() - LastSeenAt > Tune(TEXT("GUIDE_LOST_SEC"), 3.f))
		{
			const FString Lost = Label;
			const FVector At = LastSeenLocation;
			GuideToPoint(At, FString::Printf(TEXT("%s 마지막 위치"), *Lost));
			SetNotice(FString::Printf(TEXT("%s 놓침 — 마지막 위치로 이동"), *Lost));
			bPrimed = true;   // 같은 프레임 — 키 기억은 이어 갑니다
			PrevManual = Manual;
			return ApplyToFlags(InOutFlags, DeltaSeconds);
		}

		const AFPGAircraftPawn* TP = Cast<AFPGAircraftPawn>(T);
		const FVector TL = T->GetActorLocation();
		const FVector TV = (TP && TP->GetFlightMovement()) ? TP->GetFlightMovement()->GetStateSnapshot().Velocity : T->GetVelocity();
		const FVector Fwd = TV.SizeSquared() > FMath::Square(10.f * M) ? TV.GetSafeNormal() : T->GetActorForwardVector();
		// 대상 바로 뒤 조금 위 — 꼬리에 붙는 자리
		const FVector Slot = TL - Fwd * Tune(TEXT("GUIDE_FOLLOW_DIST_M"), 220.f) * M + FVector(0.f, 0.f, Tune(TEXT("GUIDE_FOLLOW_UP_M"), 20.f) * M);
		const float Dist = FVector::Dist(Loc, Slot);
		if (Dist > Tune(TEXT("GUIDE_CATCHUP_M"), 900.f) * M)
		{
			// 따라잡기 — 가로채기 지점(내 최고 속도로 만날 수 있는 곳)을 겨눔. 대상이 돌면 안쪽으로 질러 갑니다.
			// 같은 방향·같은 속도라 만날 수 없으면 3초 앞을 겨눔 (그때는 부스트만이 거리를 줄임 — 성능 보정은 P2W 라 하지 않음)
			const FVector R = Slot - Loc;
			const double A = TV.SizeSquared() - double(MaxSpeed) * MaxSpeed;
			const double B = 2.0 * FVector::DotProduct(R, TV);
			const double Cq = R.SizeSquared();
			double Lead = -1.0;
			if (FMath::Abs(A) < 1e-3) { if (B < 0.0) { Lead = -Cq / B; } }
			else
			{
				const double Disc = B * B - 4.0 * A * Cq;
				if (Disc >= 0.0)
				{
					const double Sq = FMath::Sqrt(Disc);
					const double T1 = (-B - Sq) / (2.0 * A), T2 = (-B + Sq) / (2.0 * A);
					Lead = (T1 > 0.0 && (T1 < T2 || T2 <= 0.0)) ? T1 : (T2 > 0.0 ? T2 : -1.0);
				}
			}
			Lead = (Lead > 0.0) ? FMath::Min(Lead, double(Tune(TEXT("GUIDE_INTERCEPT_MAX_SEC"), 20.f))) : 3.0;
			Aim = Slot + TV * Lead;
			bBoost = Dist > BoostDist;
			// 아군 봇이면 잠깐 속도를 낮춰 합류를 기다려 줌 (기체 성능은 그대로 — P2W 아님). 0.5초마다 갱신, 붙으면 자연히 끝남
			if (!bFollowEnemy && TP && TP->GetBotPilot() && TP->GetBotPilot()->IsEnabled() && !TP->IsPlayerControlled())
			{
				TP->GetBotPilot()->SetEscortWait(Tune(TEXT("GUIDE_ALLY_WAIT_SPEED_RATIO"), 0.7f), 0.5f);
			}
		}
		else
		{
			// 붙어 가기 — 1초 앞을 보며 대상 속도에 맞추고, 자리보다 뒤면 조금 빠르게 · 앞이면 느리게
			Aim = Slot + TV * 1.f;
			const float Along = FVector::DotProduct(Slot - Loc, Fwd);
			Speed = FMath::Clamp(float(TV.Size()) + Along * Tune(TEXT("GUIDE_FOLLOW_GAIN"), 0.8f), 0.f, MaxSpeed);
		}
	}
	else
	{
		const float D2 = FVector::Dist2D(Loc, PointGoal);
		if (!bArrived && D2 < Tune(TEXT("GUIDE_ARRIVE_RADIUS_M"), 300.f) * M)
		{
			bArrived = true;
			SetNotice(FString::Printf(TEXT("%s 도착 — 선회 대기"), *Label));
		}
		if (bArrived)
		{
			// 선회 대기 — 지점 둘레 원 위에서 내 위치보다 조금 앞을 겨눔
			const float R = Tune(TEXT("GUIDE_ORBIT_RADIUS_M"), 700.f) * M;
			const float A = FMath::Atan2(float(Loc.Y - PointGoal.Y), float(Loc.X - PointGoal.X)) + 0.6f;
			Aim = FVector(PointGoal.X + FMath::Cos(A) * R, PointGoal.Y + FMath::Sin(A) * R, PointGoal.Z);
			Speed = MaxSpeed * Tune(TEXT("GUIDE_ORBIT_SPEED_RATIO"), 0.6f);
		}
		else
		{
			Aim = PointGoal;
			bBoost = D2 > BoostDist;
		}
	}

	const uint8 Fire = InOutFlags & F(EFPGInputFlags::Fire);
	InOutFlags = Pilot->SteerTowards(Aim, Speed, bBoost, DeltaSeconds) | Fire;
	return true;
}
