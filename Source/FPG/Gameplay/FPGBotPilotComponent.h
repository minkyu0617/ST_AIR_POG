// FPG — 봇 조종사 (상대 플레이어 대역 · 자동 테스트용 자동 조종).
//
// 사람과 **같은 입력 플래그**(W/S/A/D/Space/Ctrl)를 만들어 기체에 넣습니다. 그래서 봇도
// 플레이어와 똑같은 비행 모델·제약을 받고, 손맛 튜닝이 봇에도 그대로 반영됩니다.
//
// 목표 우선순위: 교전 → (HP 낮으면) 정비소 → (돈이 모이면) 무기점 → 랜덤박스·코인 → 순찰.
// 아이템은 상황 규칙으로 씁니다 (락온되면 플레어, 조준 경고면 차폐, 뒤에 적이면 기뢰·연막 …).
//
// 수치(교전 거리·사격 각도·최저 고도·조준 오차)는 DT_CombatTuning 의 BOT_* (P5).

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/World.h"
#include "FPGBotPilotComponent.generated.h"

class AFPGAircraftPawn;
enum class EFPGSignal : uint8;

UCLASS(ClassGroup = (FPG), meta = (BlueprintSpawnableComponent))
class FPG_API UFPGBotPilotComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UFPGBotPilotComponent();

	void SetEnabled(bool bInEnabled) { bEnabled = bInEnabled; }
	bool IsEnabled() const { return bEnabled; }

	/** 이번 프레임의 입력 플래그. 기체 Tick 이 시뮬레이션 직전에 부릅니다 (서버). 아이템 사용도 여기서. */
	uint8 ComputeFlags(float DeltaSeconds);

	/** 디버그·보고서용 현재 목표 이름. */
	const TCHAR* GetGoalName() const;

	/** 테스트: 교전을 막고 파밍·쇼핑만 하게 (초). */
	void SetPeacefulFor(float Seconds);

	void ResetForRespawn();

	/**
	 * 팀전 목표 (D-37). 교전할 적이 없을 때 이 지점으로 갑니다.
	 * bAttack = 상대 거점 골인 (링 중심을 그대로 통과), 아니면 우리 거점 둘레를 돌며 지킴.
	 */
	void SetObjective(const FVector& Location, double Radius, bool bAttack);
	/** 팀전 골인 전담(뱅가드, D-40) — 공격조일 때 교전보다 골인을 먼저, 맞으면 반격만. */
	void SetObjectiveRunner(bool bInRunner) { bObjectiveRunner = bInRunner; }
	void ClearObjective() { bHasObjective = false; }

	/**
	 * 팀 신호 명령 (D-50, UFPGSignalSubsystem 이 가까운 아군 봇 몇 명에게 줌). Seconds 동안 목표보다 먼저 따릅니다.
	 * 공격 + 적 기체 = 그 적을 쫓음 · 지원 요청 = Target(보낸 기체) 곁으로 · 위험 = 그 지점에서 물러남 · 그 밖 = 그 지점으로.
	 */
	void SetSignalOrder(EFPGSignal Kind, const FVector& Location, AActor* Target, float Seconds);

	/**
	 * 봇이 꺼져 있어도 쓰는 조향만 (지도 추적 비행 D-72, UFPGFlightGuideComponent).
	 * Target 으로 기수를 돌리고 DesiredSpeed 에 맞추는 입력 플래그 — 장애물·지면 회피 포함. 아이템·목표 판단은 하지 않습니다.
	 */
	/**
	 * 사람이 이 아군 봇을 지도에서 골라 따라오는 중 (D-72). Seconds 동안 교전 중이 아니면 속도를 SpeedRatio 로 낮추고
	 * 부스트를 쓰지 않아 뒤따라오는 사람이 붙을 수 있게 합니다. 하던 목표는 그대로.
	 */
	void SetEscortWait(float SpeedRatio, float Seconds)
	{
		EscortWaitRatio = SpeedRatio;
		EscortWaitUntil = (GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f) + Seconds;
	}

	uint8 SteerTowards(const FVector& Target, float DesiredSpeed, bool bAllowBoost, float DeltaSeconds)
	{
		++Frame;
		return Steer(Target, DesiredSpeed, bAllowBoost, DeltaSeconds);
	}

private:
	enum class EGoal : uint8 { Wander, Pickup, Shop, Repair, Fight, Objective, Signal };

	void Replan();
	void UseItems();
	uint8 Steer(const FVector& Target, float DesiredSpeed, bool bAllowBoost, float DeltaSeconds);

	AFPGAircraftPawn* GetPawn() const;
	float Tune(const TCHAR* Key, float Fallback) const;

	bool bEnabled = false;
	EGoal Goal = EGoal::Wander;
	FVector GoalLocation = FVector::ZeroVector;
	double GoalRadius = 0.0;
	/** Shop 목표의 POI 종류 — WeaponShop / AircraftStore. */
	FName ShopType = TEXT("WeaponShop");
	/** 비행기 마켓에 갔는데 살 게 없었으면 이 시각까지 다시 가지 않음. */
	float MarketRetryAt = -1.f;
	TWeakObjectPtr<AFPGAircraftPawn> Enemy;
	FVector WanderPoint = FVector::ZeroVector;
	float ReplanIn = 0.f;
	float WanderIn = 0.f;
	float PeacefulUntil = -1.f;
	bool bHasObjective = false;
	bool bObjectiveAttack = false;
	bool bObjectiveRunner = false;
	FVector ObjectiveLocation = FVector::ZeroVector;
	double ObjectiveRadius = 0.0;
	FVector AimJitter = FVector::ZeroVector;
	float JitterIn = 0.f;
	uint32 Frame = 0;
	/** 장애물 회피 (D-36 우주 소행성대) — 비켜 갈 방향과 그 프레임까지 */
	FVector AvoidDir = FVector::ZeroVector;
	uint32 AvoidUntilFrame = 0;
	FRandomStream Rng;

	// 지도 추적 비행 합류 대기 (D-72)
	float EscortWaitRatio = 1.f;
	float EscortWaitUntil = -1.f;

	// 팀 신호 명령 (D-50)
	uint8 SignalKind = 0;
	FVector SignalLocation = FVector::ZeroVector;
	TWeakObjectPtr<AActor> SignalTarget;
	float SignalUntil = -1.f;
	/** 신호를 받았을 때의 목표 위치 — 위험 신호면 여기서 물러날 방향을 정합니다. */
	bool ApplySignalGoal(const FVector& Loc, float Now);
};
