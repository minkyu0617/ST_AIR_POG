// FPG — 아이템이 월드에 내놓는 것들: 투사체 · 기뢰 · 드론 · 연막 · 시각 효과 (docs/06 §6.3).
//
// 모두 서버에서 판정합니다(P3). 모양은 엔진 기본 도형의 블록아웃이며, M2 에 이펙트 에셋으로 바뀝니다.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "FPGCombatActors.generated.h"

class AFPGAircraftPawn;
class UMaterialInstanceDynamic;
class UStaticMeshComponent;

/** 짧게 보였다 사라지는 시각 효과 — 빔 · 섬광 · 폭발 구. 판정 없음. */
UCLASS(NotPlaceable)
class FPG_API AFPGFx : public AActor
{
	GENERATED_BODY()

public:
	AFPGFx();
	virtual void Tick(float DeltaSeconds) override;

	/** A→B 빛줄기. Width(cm). */
	static AFPGFx* Beam(UWorld* World, const FVector& A, const FVector& B, const FLinearColor& Glow, float Width, float Life);
	/** 발광 구 — 터짐·섬광. */
	static AFPGFx* Flash(UWorld* World, const FVector& C, float Diameter, const FLinearColor& Glow, float Life);
	/** 반투명 구가 Diameter 까지 커지며 사라짐 — EMP 범위 등. */
	static AFPGFx* Burst(UWorld* World, const FVector& C, float Diameter, const FLinearColor& Color, float Life);
	/** 크기 그대로 머물다 끝 0.3 초에 옅어지는 반투명 구 — 차폐 필드 (D-54). */
	static AFPGFx* Bubble(UWorld* World, const FVector& C, float Diameter, const FLinearColor& Color, float Life);

	/** 날아감 (cm/s) + 아래로 떨어짐 (cm/s²) — 예광탄·플레어 (D-54). */
	void SetDrift(const FVector& InVelocity, float InGravity) { Drift = InVelocity; Gravity = InGravity; }
	/** 크기를 줄이지 않고 그대로 두다 사라짐. */
	void SetHold() { bHold = true; }
	/** 기체를 따라다님 — 충전 빛·수리 고리·차폐 구. Offset 은 월드 기준. */
	void Follow(AActor* InActor, const FVector& InOffset = FVector::ZeroVector) { FollowActor = InActor; FollowOffset = InOffset; }

private:
	void Init(int32 Shape, const FLinearColor& Color, bool bGlass, float Life, bool bGrow);

	FVector Drift = FVector::ZeroVector;
	float Gravity = 0.f;
	bool bHold = false;
	TWeakObjectPtr<AActor> FollowActor;
	FVector FollowOffset = FVector::ZeroVector;

	UPROPERTY() TObjectPtr<UStaticMeshComponent> Mesh;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> Mid;
	float Age = 0.f;
	float Lifetime = 0.3f;
	bool bGrow = false;
	FVector BaseScale = FVector::OneVector;
	FLinearColor BaseColor = FLinearColor::White;
	bool bGlass = false;
};

/** 유도 미사일 · 로켓. 근접 신관으로 터집니다. */
UCLASS(NotPlaceable)
class FPG_API AFPGProjectile : public AActor
{
	GENERATED_BODY()

public:
	AFPGProjectile();
	virtual void Tick(float DeltaSeconds) override;

	void Launch(AActor* InShooter, AActor* InTarget, FName InItemId, float InDamage, float InSpeed, float InRangeCm,
		float InTurnDegPerSec, float InFuseCm, bool bMissileLook);

	AActor* GetTarget() const { return Target.Get(); }
	/** 플레어 — 유도를 잃고 직진. */
	void LoseTarget() { Target.Reset(); bLostTarget = true; }
	/** HUD (D-54) — 내 미사일 표시 · 명중까지 남은 시간 · 놓침. */
	AActor* GetShooter() const { return Shooter.Get(); }
	float GetSpeed() const { return Speed; }
	bool WasGuided() const { return bWasGuided; }
	bool HasLostTarget() const { return bLostTarget; }

	/**
	 * 광역 폭발 (D-40) — 터질 때 반경 안의 기체에 피해. bFriendlyFire = 아군·쏜 사람도 맞음(헤일스톰).
	 * 0 이면 보통 미사일(맞은 기체 하나).
	 */
	void SetBurst(float InRadiusCm, bool bInFriendlyFire) { BurstRadius = InRadiusCm; bFriendlyFire = bInFriendlyFire; }
	/** 지금 그 자리에서 터뜨림 (헤일스톰 — 발사 버튼을 다시 누름). */
	void Detonate() { Explode(nullptr); }

private:
	void Explode(AActor* Victim);

	UPROPERTY() TObjectPtr<USceneComponent> Root;
	TWeakObjectPtr<AActor> Shooter;
	TWeakObjectPtr<AActor> Target;
	FName ItemId;
	FVector Velocity = FVector::ZeroVector;
	float Damage = 0.f;
	float Speed = 0.f;
	float TurnRate = 0.f;
	float Fuse = 0.f;
	float LifeLeft = 0.f;
	float BurstRadius = 0.f;
	bool bFriendlyFire = false;
	bool bExploded = false;
	bool bWasGuided = false;
	bool bLostTarget = false;
	/** 연기 꼬리 (D-54) */
	bool bMissileTrail = false;
	float NextTrail = 0.f;
};

/** 기뢰 — 뒤로 떨어뜨려 공중에 머묾. */
UCLASS(NotPlaceable)
class FPG_API AFPGMine : public AActor
{
	GENERATED_BODY()

public:
	AFPGMine();
	virtual void Tick(float DeltaSeconds) override;
	void Arm(AActor* InOwner, FName InItemId, float InDamage, float InRadiusCm, float InLife);

private:
	UPROPERTY() TObjectPtr<USceneComponent> Root;
	UPROPERTY() TArray<TObjectPtr<UPrimitiveComponent>> Parts;
	TWeakObjectPtr<AActor> Dropper;
	FName ItemId;
	float Damage = 0.f;
	float Radius = 0.f;
	float LifeLeft = 0.f;
	/** 떨어뜨린 사람이 바로 걸리지 않게 잠깐 무장 대기. */
	float ArmDelay = 0.6f;
};

/** 군집 드론 — 대상에게 따라붙어 지속 피해. */
UCLASS(NotPlaceable)
class FPG_API AFPGDroneSwarm : public AActor
{
	GENERATED_BODY()

public:
	AFPGDroneSwarm();
	virtual void Tick(float DeltaSeconds) override;
	void Launch(AActor* InOwner, AActor* InTarget, FName InItemId, float InTotalDamage, float InLife, int32 Count);

	AActor* GetTarget() const { return Target.Get(); }
	/** 플레어에 교란 (D-18① 제안 — 잠정 적용). */
	void Disperse();

private:
	UPROPERTY() TObjectPtr<USceneComponent> Root;
	UPROPERTY() TArray<TObjectPtr<USceneComponent>> Drones;
	TWeakObjectPtr<AActor> Owner_;
	TWeakObjectPtr<AActor> Target;
	FName ItemId;
	float Dps = 0.f;
	float LifeLeft = 0.f;
	float Pending = 0.f;
	float Spin = 0.f;
};

/** 연막 항적 — 뒤로 퍼프를 남기고, 통과한 적은 잠시 락온 불가. */
UCLASS(NotPlaceable)
class FPG_API AFPGSmokeTrail : public AActor
{
	GENERATED_BODY()

public:
	AFPGSmokeTrail();
	virtual void Tick(float DeltaSeconds) override;
	void Start(AActor* InOwner, float InDuration, float InRadiusCm, float InInterval, float InBlindSec);

private:
	UPROPERTY() TObjectPtr<USceneComponent> Root;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> PuffMeshes;
	TArray<float> PuffAges;
	TWeakObjectPtr<AActor> Emitter;
	float EmitLeft = 0.f;
	float Radius = 0.f;
	float Interval = 0.3f;
	float BlindSec = 1.f;
	float SinceLast = 0.f;
};
