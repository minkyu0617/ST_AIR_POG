// FPG — 기체 로드아웃: 코인(크레딧) · 아이템 슬롯 · 아이템 사용 · 상태 효과 (docs/06 §6.1·§6.3).
//
// 슬롯 구조 (docs/06 §6.1)
//   0 = 기본 기총 (항상, 무한)   1·2 = 아이템 (무기점·랜덤박스)   3 = 기체 고유기 (M1 미구현, 비어 있음)
//
// 🔴 P3 — 크레딧·탄수·쿨다운·피해는 **서버에서만** 바뀝니다. 클라이언트는 복제된 값을 보여주기만 합니다.
// 🔴 P5 — 수치는 DT_Item / DT_CombatTuning / DT_Economy 에서 읽습니다. 여기에는 규칙만 있습니다.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Flight/FlightTypes.h"
#include "Gameplay/FPGItemRules.h"
#include "FPGLoadoutComponent.generated.h"

class AFPGAircraftPawn;
struct FFPGItemRow;

USTRUCT()
struct FFPGSlotState
{
	GENERATED_BODY()

	UPROPERTY() FName ItemId;
	/** −1 = 무한. */
	UPROPERTY() int32 Ammo = 0;
	/** 월드 시각. 이 시각 전에는 다시 쓸 수 없음. */
	UPROPERTY() float CooldownUntil = 0.f;
	UPROPERTY() float CooldownTotal = 0.f;
	/** 충전·발사 경고 중이면 발사 시각 (레이저 1.5 s · 레일건 0.4 s · EMP 0.4 s). 아니면 −1. */
	UPROPERTY() float ChargeUntil = -1.f;

	bool IsEmpty() const { return ItemId.IsNone(); }
};

/** 피격 경고 3단계 (docs/06 §6.8 W1·W2·W3). */
enum class EFPGWarn : uint8 { None = 0, Lock = 1, Aim = 2, Area = 4 };
ENUM_CLASS_FLAGS(EFPGWarn);

UCLASS(ClassGroup = (FPG), meta = (BlueprintSpawnableComponent))
class FPG_API UFPGLoadoutComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UFPGLoadoutComponent();

	static constexpr int32 NumSlots = 4;
	static constexpr int32 GunSlot = 0;

	virtual void BeginPlay() override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	// ── 조회 ─────────────────────────────────────────────
	int32 GetCredits() const { return Credits; }
	const TArray<FFPGSlotState>& GetSlots() const { return Slots; }
	int32 GetSelected() const { return Selected; }
	bool HasFreeItemSlot() const;
	bool HasItem(FName ItemId) const;
	/** 이 효과를 가진 아이템이 든 슬롯 (없으면 −1). */
	int32 FindSlotWithEffect(EFPGItemEffect Effect) const;
	bool IsSlotReady(int32 Slot) const;

	bool IsSealed() const;     // EMP — 부스트·아이템 봉인
	bool IsFlaring() const;    // 플레어 — 락온 불가
	bool IsBlinded() const;    // 연막 통과 — 내가 락온 불가
	EFPGWarn GetWarnings() const;
	/** 록온 완료된 대상 (선택 슬롯이 유도 무기이고 LOCK_ACQUIRE_SEC 동안 추적을 마쳤을 때). 유도 발사·봇·록온 톤. */
	AActor* GetLockTarget() const { return LockTarget.Get(); }
	/** 추적 중인 대상 — 조여드는 중(진행 < 1)이거나 록온 완료. HUD 추적 마름모용. (D-54) */
	AActor* GetLockCandidate() const { return LockCandidate.Get(); }
	/** 록온 진행 0..1 — 1 이면 록온 완료. */
	float GetLockProgress() const { return LockCandidate.IsValid() ? LockProgress : 0.f; }
	/** 선택 슬롯이 록온을 쓰는 무기인가 (유도 미사일·드론·이지스 …). HUD 탐색 원용. */
	bool IsLockWeaponSelected() const { return bLockWeaponSelected; }
	/** 선택 무기의 록온 원뿔 지름(도). */
	float GetLockConeDeg() const { return LockConeDeg; }
	/** 지금 록온이 줌으로 지정한 대상인가 (D-78) — HUD "지정" 꼬리표. */
	bool IsZoomDesignated() const { return bZoomDesignated && LockTarget.IsValid(); }
	/** 지금 록온 거리(m) — 줌이면 늘어남 (D-78). */
	float GetLockRangeM() const { return LockRangeCm / 100.f; }
	/** 마지막으로 록온을 잃은 때 — HUD "놓침" 표시. */
	struct FLockLoss { float At = -100.f; FVector Where = FVector::ZeroVector; FString Reason; };
	const FLockLoss& GetLockLoss() const { return LockLoss; }

	/** 조준경 — 비행 중 우클릭 누르고 있기 (docs/03 C-5, D-54). 기총 탄퍼짐 감소. 입력 상태라 서버 판정과 무관. */
	void SetAiming(bool bOn) { bAiming = bOn; }
	bool IsAiming() const { return bAiming; }
	/** 내가 상대에게 피해를 준 마지막 시각 · 격추시킨 마지막 시각 — HUD 명중 X (D-54). */
	float GetLastHitDealtAt() const { return LastHitDealtAt; }
	float GetLastKillAt() const { return LastKillAt; }
	/** 마지막으로 발동한 아이템 (기총 제외) — HUD 발현 띠·슬롯 번쩍 (D-54). */
	FName GetLastActivatedItem() const { return LastActivatedItem; }
	float GetLastActivatedAt() const { return LastActivatedAt; }
	int32 GetLastActivatedSlot() const { return LastActivatedSlot; }
	/** 수리 팩 회복 중인가 (화면 효과용). */
	bool IsHealing() const;
	/** 아이템 버프(니트로 등)의 비행 배율. 손상 배율과 곱해서 씁니다. */
	FFPGFlightModifiers GetBuffModifiers() const;
	float GetBuffRemaining() const;

	// ── 기체 (07 §7.8) ───────────────────────────────────
	/** 아이템 슬롯 수 2~3 (기본 2 + DT_Aircraft.ExtraItemSlots). 슬롯 1..N 이 아이템, 0 은 기총. */
	int32 GetItemSlotCount() const { return ItemSlotCount; }
	int32 LastItemSlot() const { return ItemSlotCount; }
	/** 슬롯 수 변경 — 줄어 사라지는 슬롯의 아이템은 상점 가격만큼 크레딧으로 돌려줍니다. 반환: 환급액. */
	int32 SetItemSlotCount(int32 Count);

	void SetPerks(const FString& PerkList);
	bool HasPerk(FName Perk) const { return Perks.Contains(Perk); }
	const TSet<FName>& GetPerks() const { return Perks; }

	/** 기체 랜덤박스 제안 (F 로 탑승). */
	void OfferAircraft(FName AircraftId, float Seconds);
	FName GetAircraftOffer() const;
	float GetAircraftOfferRemaining() const;
	void ClearAircraftOffer() { OfferId = NAME_None; }

	/** 이 기체에서 이 아이템의 최대 탄수 (MISSILE_PLUS · FLARE_PLUS 반영). */
	int32 MaxAmmoFor(FName ItemId, const FFPGItemRow& Row) const;

	// ── 서버 조작 (P3) ───────────────────────────────────
	void AddCredits(int32 Amount);
	bool TrySpend(int32 Amount);

	enum class EGive : uint8 { Added, Refilled, Converted, Failed };
	/**
	 * 아이템 지급. 같은 아이템이 있으면 탄 +1 (최대 탄수까지), 빈 슬롯이 있으면 넣고,
	 * 둘 다 아니면 bConvertIfFull 일 때 크레딧으로 바꿉니다 (D-18② 잠정 — BOX_FULL_SLOT_CREDIT).
	 */
	EGive GiveItem(FName ItemId, bool bConvertIfFull);

	void SelectSlot(int32 Slot);
	void CycleSelected();

	/** 발사 입력 (LMB). 기총은 누르고 있는 동안, 아이템은 누른 순간. */
	void HandleFireInput(bool bHeld, bool bPressed);
	/** 슬롯 사용 (봇·테스트용 직접 호출). */
	bool UseSlot(int32 Slot);

	/** 부활 — 아이템 초기화 (docs/06 §6.5 전투 개인전). 크레딧은 유지. */
	void ResetForRespawn();

	/** 팀전 역할 무기 슬롯 (D-40) — 기체 고유기 자리(3)를 씁니다. 팀전은 아이템 슬롯을 2칸으로 둡니다. */
	static constexpr int32 RoleSlot = 3;
	/** 역할 무기를 슬롯 3 에 넣습니다 (NAME_None 이면 비움). 서버. */
	void SetRoleItem(FName ItemId);
	/** 날아가는 중인 대형 탄두가 있는가 (헤일스톰 — 다시 누르면 폭발). */
	bool HasLiveWarhead() const { return LiveWarhead.IsValid(); }

	// 다른 기체·효과가 거는 상태
	void ApplySeal(float Seconds);
	void ApplyBlind(float Seconds);
	void Warn(EFPGWarn Kind, float Seconds);

	/** 마지막으로 나를 맞힌 기체·아이템 (격추 귀속). */
	TWeakObjectPtr<AActor> LastHitBy;
	FName LastHitItem;
	/** LastHitBy 가 기록된 시각 (월드 초). 봇 반격 판단용. */
	float LastHitAt = -1000.f;

	/** 서버: 피해를 주고 기록을 남깁니다. 반환: 실제 피해량. */
	static float DealDamage(AActor* Victim, float Amount, AActor* Attacker, FName ItemId, bool bIgnoreTeams = false);

	/** 같은 팀인가 (팀전, D-37). 팀이 없으면(−1) 누구와도 아군이 아닙니다. */
	static bool AreAllies(const AFPGAircraftPawn* A, const AFPGAircraftPawn* B);

	/** 살아 있는 상대 기체들 (자신 제외, 팀전이면 아군 제외). */
	TArray<AFPGAircraftPawn*> GetEnemies() const;

private:
	AFPGAircraftPawn* GetPawn() const;
	const FFPGItemRow* RowOf(FName ItemId) const;
	float Now() const;

	/** 실제 효과 발동 (충전·경고가 끝난 시점). */
	void ActivateEffect(int32 Slot, FName ItemId, const FFPGItemRow& Row);
	void ConsumeAmmo(int32 Slot, const FFPGItemRow& Row);

	void FireGun(const FFPGItemRow& Row);
	void FireProjectile(FName ItemId, const FFPGItemRow& Row);
	void FireBeam(FName ItemId, const FFPGItemRow& Row, bool bPierce);
	void DropMine(FName ItemId, const FFPGItemRow& Row);
	void FireEmp(FName ItemId, const FFPGItemRow& Row);
	void LaunchDrones(FName ItemId, const FFPGItemRow& Row);
	void UseFlare(const FFPGItemRow& Row);
	void UseSpeedBuff(const FFPGItemRow& Row);
	void UseSmoke(const FFPGItemRow& Row);
	void UseRewind(const FFPGItemRow& Row);
	/** 대형 탄두(헤일스톰) · 근접 폭발탄(이지스) — 광역 폭발 발사체 (D-40) */
	void FireBurstProjectile(FName ItemId, const FFPGItemRow& Row, bool bWarhead);

	AFPGAircraftPawn* FindLockTarget(float RangeCm) const;
	/** 원뿔 지름 ConeDeg · 거리 RangeCm 안에서 고릅니다. DistWeight 가 작을수록 조준점(기수)에 가까운 대상을 먼저 (D-78 줌). */
	AFPGAircraftPawn* FindLockTargetIn(float RangeCm, float ConeDeg, float DistWeight) const;
	/** 이 적을 지금 록온할 수 있는가 — 팀 탐지·스텔스 거리·플레어·원뿔·거리 (FindLockTarget 공통 조건). */
	bool CanLock(const AFPGAircraftPawn* E, float RangeCm, float ConeDeg, float* OutDot = nullptr, float* OutDist = nullptr) const;
	void HandleDamaged(float Amount, AActor* Instigator);

	UPROPERTY(Replicated) int32 Credits = 0;
	UPROPERTY(Replicated) TArray<FFPGSlotState> Slots;
	UPROPERTY(Replicated) int32 Selected = 0;

	float SealedUntil = -1.f;
	float FlareUntil = -1.f;
	float BlindUntil = -1.f;
	float BuffUntil = -1.f;
	FFPGFlightModifiers BuffMods;
	float HealPerSec = 0.f;
	float HealUntil = -1.f;
	float WarnUntil[3] = { -1.f, -1.f, -1.f };

	TWeakObjectPtr<AActor> LockTarget;
	/** 록온 추적 (D-54) — 원뿔 안 대상을 LOCK_ACQUIRE_SEC 동안 붙잡으면 LockTarget 이 됩니다. */
	TWeakObjectPtr<AActor> LockCandidate;
	float LockProgress = 0.f;
	float LockMissedFor = 0.f;
	bool bLockWeaponSelected = false;
	float LockConeDeg = 30.f;
	/** 줌 지정 (D-78) — 줌 상태에서 록온을 마친 대상. 줌을 풀어도 AIM_DESIGNATE_CONE_DEG 안이면 록온이 이어집니다. */
	bool bZoomDesignated = false;
	/** 지금 록온에 쓰는 거리(cm) — 줌이면 무기 사거리 × AIM_LOCK_RANGE_MULT. 미사일 비행 거리도 이만큼. */
	float LockRangeCm = 0.f;
	FLockLoss LockLoss;
	void TickLock(float DeltaTime);

	bool bAiming = false;
	float LastHitDealtAt = -100.f;
	float LastKillAt = -100.f;
	FName LastActivatedItem;
	float LastActivatedAt = -100.f;
	int32 LastActivatedSlot = -1;
	/** 화면 효과 주기 (레이저 충전 빛 · 수리 고리) */
	float NextChargeFx = 0.f;
	float NextHealFx = 0.f;
	TWeakObjectPtr<class AFPGProjectile> LiveWarhead;

	int32 ItemSlotCount = 2;
	TSet<FName> Perks;
	FName OfferId;
	float OfferUntil = -1.f;

	/** 텔레포트 마커용 위치 기록 (최근 몇 초). */
	struct FSample { float Time; FVector Location; FRotator Rotation; };
	TArray<FSample> History;
};
