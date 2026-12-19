// FPG — 드론 운용기 (D-76): 기체 특수 성능 DRONE_CARRIER. 드론 3기를 데리고 다니며
//   · 기총 — 가까운 적을 쏨 (호위 모드는 내 곁에서, 공격 모드는 표적에 붙어서)
//   · 정찰 — 드론 둘레의 적을 우리 편 미니맵·적 표지·팀 레이더에 드러냄 (스텔스 락온 거리 제한도 풂)
//   · 자폭 — 한 기씩 표적에 돌입해 강한 광역 폭발
// 잃은 드론은 한 기씩 다시 만들어집니다.
//
// 🔴 P3 — 드론 위치·체력·피해는 서버에서만 판정합니다. 클라이언트(HUD)는 읽기만 합니다.
// 🔴 P5 — 수치는 전부 DT_CombatTuning 의 WING_DRONE_* 입니다. 여기에는 규칙만 있습니다.
// 🔴 P8 — 드론은 기체 고유 성능이라 스탯 합 100 은 그대로입니다 (DT_Aircraft AIRCRAFT_HIVE).

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameFramework/Actor.h"
#include "FPGDroneCarrier.generated.h"

class AFPGAircraftPawn;
class UFPGDroneCarrierComponent;

/** 드론 명령 — X 키로 순환 (호위 → 공격 → 정찰 → 호위). */
enum class EFPGDroneMode : uint8
{
	Escort,   // 내 곁 편대 — 가까이 온 적만 쏨
	Attack,   // 표적(록온·조준 대상, 없으면 가까운 적) 둘레를 돌며 사격
	Scout,    // 앞으로 넓게 펼쳐 정찰 — 쏘지 않고 정찰 반경이 넓어짐
};

/** 드론 한 기. 운용기 컴포넌트가 매 틱 갈 곳·쏠 대상을 줍니다. */
UCLASS(NotPlaceable)
class FPG_API AFPGWingDrone : public AActor
{
	GENERATED_BODY()

public:
	AFPGWingDrone();
	virtual void Tick(float DeltaSeconds) override;

	void Init(UFPGDroneCarrierComponent* InCarrier, int32 InIndex, float InHP, const FVector& InVelocity);

	AFPGAircraftPawn* GetCarrierPawn() const;
	int32 GetIndex() const { return Index; }
	bool IsAlive() const { return !bDead; }
	bool IsStriking() const { return bStriking; }
	AActor* GetStrikeTarget() const { return StrikeTarget.Get(); }
	float GetHP() const { return HP; }
	/** AActor::GetVelocity 재정의 — 드론은 무브먼트 컴포넌트 없이 직접 움직이므로 자기 속도를 돌려줍니다. */
	virtual FVector GetVelocity() const override { return Velocity; }

	/** 따라가기 목표 — Loc 쪽으로 붙으며 MatchVel 에 속도를 맞춥니다. */
	void SetGoal(const FVector& Loc, const FVector& MatchVel) { GoalLoc = Loc; GoalVel = MatchVel; }
	/** 쏠 대상 (없으면 nullptr). 사거리·각도는 드론이 직접 봅니다. */
	void SetGunTarget(AActor* T) { GunTarget = T; }
	AActor* GetGunTarget() const { return GunTarget.Get(); }

	/** 자폭 돌입. Target 이 없으면 Point 로 날아가 그곳에서 터집니다. */
	void BeginStrike(AActor* Target, const FVector& Point);
	/** 맞음 (기총·폭발). 체력이 0 이 되면 부서짐 — 자폭 피해 없음. */
	void TakeHit(float Amount, AActor* By);
	/** 그 자리에서 자폭 폭발 (광역 피해). */
	void Detonate();
	/** 피해 없이 부서짐 — 격추·EMP·기체 교체. */
	void Scrap(bool bEffect);
	/** 운용기가 격추됐을 때 (D-77) — 그 자리에서 큰 폭발 연출로 함께 터짐. 피해는 없음. */
	void BlowUp();

	/** Viewer 의 적 드론인가 (운용기가 Viewer 자신도, 아군도 아님). */
	static bool IsHostileTo(const AFPGWingDrone* Drone, const AFPGAircraftPawn* Viewer);
	/** Viewer 에게 적인 살아 있는 드론들. */
	static void GetHostileDrones(const UWorld* World, const AFPGAircraftPawn* Viewer, TArray<AFPGWingDrone*>& Out);

private:
	void TickFollow(float DeltaSeconds);
	void TickStrike(float DeltaSeconds);
	void TickGun();
	float Tune(const TCHAR* Key, float Fallback) const;

	UPROPERTY() TObjectPtr<USceneComponent> Root;
	UPROPERTY() TObjectPtr<USceneComponent> Model;
	TWeakObjectPtr<UFPGDroneCarrierComponent> Carrier;
	TWeakObjectPtr<AFPGAircraftPawn> CarrierPawn;
	int32 Index = 0;
	float HP = 30.f;
	bool bDead = false;

	FVector Velocity = FVector::ZeroVector;
	FVector GoalLoc = FVector::ZeroVector;
	FVector GoalVel = FVector::ZeroVector;
	TWeakObjectPtr<AActor> GunTarget;
	float NextShotAt = 0.f;

	bool bStriking = false;
	TWeakObjectPtr<AActor> StrikeTarget;
	FVector StrikePoint = FVector::ZeroVector;
	float StrikeAge = 0.f;
	float NextTrailAt = 0.f;
};

/** 드론 운용기 — 기체 폰에 늘 붙어 있고, 특수 성능 DRONE_CARRIER 가 있을 때만 일합니다. */
UCLASS(ClassGroup = (FPG), meta = (BlueprintSpawnableComponent))
class FPG_API UFPGDroneCarrierComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UFPGDroneCarrierComponent();
	virtual void BeginPlay() override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	static UFPGDroneCarrierComponent* Of(const AActor* Actor);
	static const FName PerkId;

	// ── 조회 (HUD·봇·테스트) ──
	/** 지금 드론 운용기인가 (특수 성능이 있고 살아 있음). */
	bool IsCarrier() const;
	EFPGDroneMode GetMode() const { return Mode; }
	/** 드론 최대 수 (WING_DRONE_COUNT). */
	int32 GetCapacity() const;
	int32 GetAliveCount() const;
	/** 자폭에 쓸 수 있는(돌입 중이 아닌) 드론 수. */
	int32 GetReadyCount() const;
	/** 다음 드론이 만들어질 때까지 (초). 다 있으면 0. */
	float GetRebuildRemaining() const;
	float GetRebuildTotal() const;
	AActor* GetAttackTarget() const { return AttackTarget.Get(); }
	void GetDrones(TArray<AFPGWingDrone*>& Out) const;
	/** 마지막 명령 — HUD 한 줄 알림. */
	float GetLastOrderAt() const { return LastOrderAt; }
	const FString& GetLastOrderText() const { return LastOrderText; }

	// ── 명령 (서버, P3) ──
	/** X — 호위 → 공격 → 정찰 → 호위. */
	void CycleMode();
	void SetMode(EFPGDroneMode NewMode, AActor* Target = nullptr);
	/** Z — 드론 한 기 자폭 돌입. Preferred 가 없으면 록온 → 추적 중 → 공격 표적 → 앞쪽 가까운 적 → 앞으로. 보낸 드론이 있으면 true. */
	bool Strike(AActor* Preferred = nullptr, AFPGWingDrone* PreferDrone = nullptr);
	/** 마지막으로 자폭 돌입시킨 드론 — 드론 카메라(D-77)가 따라감. */
	AFPGWingDrone* GetLastStrikeDrone() const { return LastStrikeDrone.Get(); }
	/** 부활·실험실 — 드론을 모두 치우고 바로 가득 채웁니다. */
	void ResetForRespawn();

	// ── 정찰 ──
	/** 내 드론이 지금 이 기체를 보고 있는가 (WING_DRONE_SPOT_HOLD_SEC 동안 유지). */
	bool HasSpotted(const AActor* Target) const;
	/** Viewer 자신이나 아군의 드론이 Target 을 정찰 중인가. */
	static bool IsSpottedForViewer(const AFPGAircraftPawn* Viewer, const AActor* Target);
	/** 그 팀(≥0) 드론이 Target 을 정찰 중인가 — 팀전 레이더 (AFPGTeamMatchDirector::UpdateVisibility). */
	static bool IsSpottedForTeam(const UWorld* World, int32 Team, const AActor* Target);
	/** HUD 용 — Viewer 편 드론이 정찰 중인 적 (팀전 역할 모드에서는 우리 팀 레이더에 보이는 것만). */
	static void GetSpottedForViewer(const AFPGAircraftPawn* Viewer, TArray<AActor*>& Out);

	/** 드론이 부서졌을 때 (드론이 부름) — 재생산 시계를 겁니다. */
	void NotifyDroneLost(AFPGWingDrone* Drone);

private:
	AFPGAircraftPawn* GetPawn() const;
	float Tune(const TCHAR* Key, float Fallback) const;
	float Now() const;

	/** bBlowUp — 운용기 격추: 드론마다 큰 폭발(D-77). false 면 조용히 치움. */
	void ClearDrones(bool bBlowUp);
	/** 운용기 체력 0 — 그 순간 드론을 모두 터뜨림 (D-77, UFPGHealthComponent::OnDeath). */
	void HandleCarrierDeath(AActor* Killer);
	void SpawnDrone(int32 Slot);
	/** 공격 표적이 아직 쓸 만한가 — 살아 있음·적·보임·운용기에서 너무 멀지 않음. */
	bool IsUsableTarget(const AActor* T, float MaxRangeCm) const;
	/** 운용기 기준 가장 가까운 보이는 적 (MaxRangeCm 안, ConeDot 은 기수 원뿔 cos — −1 이면 전방위). */
	AActor* FindNearestEnemy(float MaxRangeCm, float ConeDot) const;
	void TickOrders(AFPGAircraftPawn* Me);
	void TickRecon(AFPGAircraftPawn* Me);
	void TickBot(AFPGAircraftPawn* Me);
	void Order(const FString& Text);

	EFPGDroneMode Mode = EFPGDroneMode::Escort;
	TArray<TWeakObjectPtr<AFPGWingDrone>> Drones;
	TWeakObjectPtr<AActor> AttackTarget;
	TWeakObjectPtr<AFPGWingDrone> LastStrikeDrone;
	bool bDeployed = false;
	float NextRebuildAt = -1.f;
	float NextBotStrikeAt = 0.f;
	float NextReacquireAt = 0.f;
	float LastOrderAt = -100.f;
	FString LastOrderText;

	struct FSpot { TWeakObjectPtr<AActor> Target; float Until = 0.f; };
	TArray<FSpot> Spotted;
};
