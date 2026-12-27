#include "Gameplay/FPGLoadoutComponent.h"
#include "Gameplay/FPGTeamMatchDirector.h"
#include "Core/FPGActorIterator.h"

#include "Gameplay/FPGCombatActors.h"
#include "Gameplay/FPGDroneCarrier.h"
#include "Gameplay/FPGMatchStats.h"
#include "Combat/FPGHealthComponent.h"
#include "Core/Services/FPGDataRegistry.h"
#include "Flight/FPGAircraftPawn.h"
#include "Flight/FPGAircraftAudio.h"
#include "Flight/FlightMovementComponent.h"
#include "Items/FPGItemVisuals.h"

#include "Engine/World.h"
#include "EngineUtils.h"
#include "Net/UnrealNetwork.h"

namespace
{
	const FName VulcanId(TEXT("ITEM_VULCAN"));

	FString ItemName(FName Id) { return FPGItemVisuals::GetDisplayName(Id).ToString(); }

	const TCHAR* GradeName(EItemGrade G)
	{
		switch (G)
		{
		case EItemGrade::Rare: return TEXT("고급");
		case EItemGrade::Epic: return TEXT("희귀");
		case EItemGrade::Legendary: return TEXT("전설");
		default: return TEXT("일반");
		}
	}
}

UFPGLoadoutComponent::UFPGLoadoutComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	SetIsReplicatedByDefault(true);
	Slots.SetNum(NumSlots);
}

void UFPGLoadoutComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UFPGLoadoutComponent, Credits);
	DOREPLIFETIME(UFPGLoadoutComponent, Slots);
	DOREPLIFETIME(UFPGLoadoutComponent, Selected);
}

void UFPGLoadoutComponent::BeginPlay()
{
	Super::BeginPlay();
	Slots.SetNum(NumSlots);
	if (GetOwner() && GetOwner()->HasAuthority())
	{
		// 슬롯 0 = 기본 기총, 항상 장착·무한 (docs/06 §6.1, docs/03 C-6)
		Slots[GunSlot].ItemId = VulcanId;
		Slots[GunSlot].Ammo = -1;
	}
	if (UFPGHealthComponent* H = GetPawn() ? GetPawn()->GetHealth() : nullptr)
	{
		H->OnDamaged.AddUObject(this, &UFPGLoadoutComponent::HandleDamaged);
	}
}

AFPGAircraftPawn* UFPGLoadoutComponent::GetPawn() const { return Cast<AFPGAircraftPawn>(GetOwner()); }

float UFPGLoadoutComponent::Now() const { return GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f; }

const FFPGItemRow* UFPGLoadoutComponent::RowOf(FName ItemId) const
{
	const UFPGDataRegistry* Reg = FPGItems::Registry(this);
	return Reg ? Reg->FindItem(ItemId) : nullptr;
}

// ─────────────────────────────────────────────────────────────
// 조회
// ─────────────────────────────────────────────────────────────

bool UFPGLoadoutComponent::HasFreeItemSlot() const
{
	for (int32 i = 1; i <= LastItemSlot() && i < Slots.Num(); ++i) { if (Slots[i].IsEmpty()) { return true; } }
	return false;
}

bool UFPGLoadoutComponent::HasItem(FName ItemId) const
{
	for (int32 i = 1; i <= LastItemSlot() && i < Slots.Num(); ++i) { if (Slots[i].ItemId == ItemId) { return true; } }
	return false;
}

int32 UFPGLoadoutComponent::FindSlotWithEffect(EFPGItemEffect Effect) const
{
	for (int32 i = 1; i <= LastItemSlot() && i < Slots.Num(); ++i)
	{
		if (Slots[i].IsEmpty()) { continue; }
		if (const FFPGItemRow* Row = RowOf(Slots[i].ItemId))
		{
			if (FPGItems::EffectOf(*Row) == Effect) { return i; }
		}
	}
	return -1;
}

bool UFPGLoadoutComponent::IsSlotReady(int32 Slot) const
{
	return Slots.IsValidIndex(Slot) && !Slots[Slot].IsEmpty() && Slots[Slot].ChargeUntil < 0.f && Now() >= Slots[Slot].CooldownUntil
		&& Slots[Slot].Ammo != 0;
}

bool UFPGLoadoutComponent::IsSealed() const { return Now() < SealedUntil; }
bool UFPGLoadoutComponent::IsFlaring() const { return Now() < FlareUntil; }
bool UFPGLoadoutComponent::IsBlinded() const { return Now() < BlindUntil; }

EFPGWarn UFPGLoadoutComponent::GetWarnings() const
{
	EFPGWarn W = EFPGWarn::None;
	const float T = Now();
	if (T < WarnUntil[0]) { W |= EFPGWarn::Lock; }
	if (T < WarnUntil[1]) { W |= EFPGWarn::Aim; }
	if (T < WarnUntil[2]) { W |= EFPGWarn::Area; }
	return W;
}

FFPGFlightModifiers UFPGLoadoutComponent::GetBuffModifiers() const
{
	return (Now() < BuffUntil) ? BuffMods : FFPGFlightModifiers();
}

float UFPGLoadoutComponent::GetBuffRemaining() const { return FMath::Max(0.f, BuffUntil - Now()); }

bool UFPGLoadoutComponent::AreAllies(const AFPGAircraftPawn* A, const AFPGAircraftPawn* B)
{
	return A && B && A != B && A->GetTeam() >= 0 && A->GetTeam() == B->GetTeam();
}

TArray<AFPGAircraftPawn*> UFPGLoadoutComponent::GetEnemies() const
{
	TArray<AFPGAircraftPawn*> Out;
	if (!GetWorld()) { return Out; }
	// 팀전 (D-37) — 같은 팀은 적이 아닙니다 (락온·봇 표적·범위 피해 전부 이 목록을 씁니다).
	const AFPGAircraftPawn* Me = GetPawn();
	for (TFPGActorIterator<AFPGAircraftPawn> It(GetWorld()); It; ++It)
	{
		if (*It != GetOwner() && It->GetHealth() && !It->GetHealth()->IsDead() && !It->IsHidden() && !AreAllies(Me, *It)) { Out.Add(*It); }
	}
	return Out;
}

// ─────────────────────────────────────────────────────────────
// 크레딧 · 지급 · 선택
// ─────────────────────────────────────────────────────────────

void UFPGLoadoutComponent::AddCredits(int32 Amount)
{
	if (GetOwner() && GetOwner()->HasAuthority() && Amount > 0) { Credits += Amount; }
}

bool UFPGLoadoutComponent::TrySpend(int32 Amount)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || Amount < 0 || Credits < Amount) { return false; }
	Credits -= Amount;
	return true;
}

UFPGLoadoutComponent::EGive UFPGLoadoutComponent::GiveItem(FName ItemId, bool bConvertIfFull)
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) { return EGive::Failed; }
	const FFPGItemRow* Row = RowOf(ItemId);
	if (!Row) { return EGive::Failed; }

	// 같은 아이템 → 탄 +1 (최대 탄수까지)
	for (int32 i = 1; i <= LastItemSlot(); ++i)
	{
		if (Slots[i].ItemId == ItemId && Slots[i].Ammo >= 0 && Slots[i].Ammo < MaxAmmoFor(ItemId, *Row))
		{
			Slots[i].Ammo += 1;
			return EGive::Refilled;
		}
	}
	// 빈 슬롯
	for (int32 i = 1; i <= LastItemSlot(); ++i)
	{
		if (Slots[i].IsEmpty())
		{
			Slots[i] = FFPGSlotState();
			Slots[i].ItemId = ItemId;
			Slots[i].Ammo = MaxAmmoFor(ItemId, *Row);
			// 기총만 들고 있었다면 새 아이템을 바로 선택해 줍니다.
			if (Selected == GunSlot && GetPawn() && GetPawn()->IsBot()) { Selected = i; }
			return EGive::Added;
		}
	}
	if (bConvertIfFull)
	{
		AddCredits(FMath::RoundToInt(FPGItems::Economy(this, TEXT("BOX_FULL_SLOT_CREDIT"), 10.f)));
		return EGive::Converted;
	}
	return EGive::Failed;
}

void UFPGLoadoutComponent::SelectSlot(int32 Slot)
{
	if (Slots.IsValidIndex(Slot) && !Slots[Slot].IsEmpty()) { Selected = Slot; }
}

void UFPGLoadoutComponent::CycleSelected()
{
	for (int32 Step = 1; Step <= NumSlots; ++Step)
	{
		const int32 Next = (Selected + Step) % NumSlots;
		if (!Slots[Next].IsEmpty()) { Selected = Next; return; }
	}
}

void UFPGLoadoutComponent::ResetForRespawn()
{
	for (int32 i = 1; i < NumSlots; ++i) { Slots[i] = FFPGSlotState(); }
	Slots[GunSlot].CooldownUntil = 0.f;
	Slots[GunSlot].ChargeUntil = -1.f;
	Selected = GunSlot;
	SealedUntil = FlareUntil = BlindUntil = BuffUntil = HealUntil = -1.f;
	for (float& W : WarnUntil) { W = -1.f; }
	LockTarget.Reset();
	LockCandidate.Reset();
	LockProgress = 0.f;
	bZoomDesignated = false;
	LastActivatedItem = NAME_None;
	History.Reset();
	LastHitBy.Reset();
	LastHitItem = NAME_None;
	LiveWarhead.Reset();
}

void UFPGLoadoutComponent::SetRoleItem(FName ItemId)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || !Slots.IsValidIndex(RoleSlot)) { return; }
	Slots[RoleSlot] = FFPGSlotState();
	const FFPGItemRow* Row = ItemId.IsNone() ? nullptr : RowOf(ItemId);
	if (!Row) { return; }
	Slots[RoleSlot].ItemId = ItemId;
	Slots[RoleSlot].Ammo = MaxAmmoFor(ItemId, *Row);
}

void UFPGLoadoutComponent::ApplySeal(float Seconds) { SealedUntil = FMath::Max(SealedUntil, Now() + Seconds); }
void UFPGLoadoutComponent::ApplyBlind(float Seconds) { BlindUntil = FMath::Max(BlindUntil, Now() + Seconds); }

void UFPGLoadoutComponent::Warn(EFPGWarn Kind, float Seconds)
{
	const int32 Index = Kind == EFPGWarn::Lock ? 0 : (Kind == EFPGWarn::Aim ? 1 : 2);
	WarnUntil[Index] = FMath::Max(WarnUntil[Index], Now() + Seconds);
}

void UFPGLoadoutComponent::HandleDamaged(float Amount, AActor* Instigator)
{
	// 긴급 수리 팩 — 피격 시 회복 중단 (docs/06 D2)
	if (Amount > 0.f && Now() < HealUntil)
	{
		HealUntil = -1.f;
		if (UFPGMatchStats* S = UFPGMatchStats::Get(this))
		{
			S->Record(EFPGMatchEvent::ItemEffect, GetOwner(), Instigator, TEXT("ITEM_REPAIR_PACK"), 0.f,
				FString::Printf(TEXT("%s 수리 중단 (피격)"), *UFPGMatchStats::NameOf(GetOwner())));
		}
	}
}

float UFPGLoadoutComponent::DealDamage(AActor* Victim, float Amount, AActor* Attacker, FName ItemId, bool bIgnoreTeams)
{
	AFPGAircraftPawn* P = Cast<AFPGAircraftPawn>(Victim);
	if (!P || !P->HasAuthority() || !P->GetHealth()) { return 0.f; }
	// 아군 오사 없음 (DT_Mode BattleTeam.AllowFriendlyFire=false, docs/04) — 팀이 같으면 피해 0.
	// 예외: 헤일스톰 대형 탄두 (D-40, bIgnoreTeams) — 아군도 맞습니다.
	if (!bIgnoreTeams && P != Attacker && AreAllies(P, Cast<AFPGAircraftPawn>(Attacker))) { return 0.f; }

	if (UFPGLoadoutComponent* VL = P->GetLoadout())
	{
		VL->LastHitBy = Attacker;
		VL->LastHitAt = VL->GetWorld() ? VL->GetWorld()->GetTimeSeconds() : 0.f;
		VL->LastHitItem = ItemId;
	}
	const bool bWasAlive = !P->GetHealth()->IsDead();
	const float Applied = P->GetHealth()->ApplyCombatDamage(Amount, Attacker);
	// 명중·격추 표시용 (D-54) — 쏜 쪽 HUD 의 흰 X · 빨간 X
	if (Applied > 0.f && P != Attacker)
	{
		if (const AFPGAircraftPawn* AP = Cast<AFPGAircraftPawn>(Attacker))
		{
			if (UFPGLoadoutComponent* AL = AP->GetLoadout())
			{
				const float T = AL->Now();
				AL->LastHitDealtAt = T;
				if (bWasAlive && P->GetHealth()->IsDead()) { AL->LastKillAt = T; }
			}
		}
	}
	if (UFPGMatchStats* S = UFPGMatchStats::Get(P))
	{
		if (Applied > 0.f)
		{
			S->Record(EFPGMatchEvent::Damage, Attacker, P, ItemId, Applied, FString());
		}
		else if (P->GetHealth()->IsShielded())
		{
			S->Record(EFPGMatchEvent::ItemEffect, P, Attacker, TEXT("ITEM_SHIELD_FIELD"), Amount,
				FString::Printf(TEXT("%s 차폐 필드가 %s 피해 %.0f 막음"), *UFPGMatchStats::NameOf(P), *ItemName(ItemId), Amount));
		}
	}
	return Applied;
}

// ─────────────────────────────────────────────────────────────
// 사용
// ─────────────────────────────────────────────────────────────

void UFPGLoadoutComponent::HandleFireInput(bool bHeld, bool bPressed)
{
	if (!Slots.IsValidIndex(Selected) || Slots[Selected].IsEmpty()) { return; }
	// 헤일스톰 대형 탄두 — 날아가는 중에 다시 누르면 그 자리에서 폭발 (D-40)
	if (bPressed && LiveWarhead.IsValid() && GetOwner() && GetOwner()->HasAuthority())
	{
		const FFPGItemRow* SelRow = RowOf(Slots[Selected].ItemId);
		if (SelRow && FPGItems::EffectOf(*SelRow) == EFPGItemEffect::Warhead)
		{
			LiveWarhead->Detonate();
			LiveWarhead.Reset();
			return;
		}
	}
	const bool bGun = (Selected == GunSlot);
	if (bGun ? bHeld : bPressed)
	{
		UseSlot(Selected);
	}
}

bool UFPGLoadoutComponent::UseSlot(int32 Slot)
{
	AFPGAircraftPawn* Pawn = GetPawn();
	if (!Pawn || !Pawn->HasAuthority() || !IsSlotReady(Slot)) { return false; }
	if (Pawn->GetHealth() && Pawn->GetHealth()->IsDead()) { return false; }

	const FName ItemId = Slots[Slot].ItemId;
	const FFPGItemRow* Row = RowOf(ItemId);
	if (!Row) { return false; }
	const EFPGItemEffect Effect = FPGItems::EffectOf(*Row);

	// EMP 봉인 — 아이템 사용 불가 (기총은 허용). docs/06 A5
	if (Slot != GunSlot && IsSealed()) { return false; }
	// 차폐 필드 중 공격 불가. docs/06 D3
	if (FPGItems::IsOffensive(Effect) && Pawn->GetHealth() && Pawn->GetHealth()->IsShielded()) { return false; }

	// 충전(레이저) · 발사 전 경고(레일건·EMP) — 상대가 피할 시간을 줍니다 (§6.7 원칙1)
	const float Delay = (Effect == EFPGItemEffect::ChargeBeam) ? Row->Duration : Row->WarnBeforeFire;
	const bool bDelayed = Delay > 0.f && (Effect == EFPGItemEffect::ChargeBeam || Effect == EFPGItemEffect::Rail || Effect == EFPGItemEffect::Emp);

	if (Slot != GunSlot)
	{
		if (UFPGMatchStats* S = UFPGMatchStats::Get(this))
		{
			S->Record(EFPGMatchEvent::ItemUse, Pawn, nullptr, ItemId, 0.f,
				FString::Printf(TEXT("%s › %s 사용"), *UFPGMatchStats::NameOf(Pawn), *ItemName(ItemId)));
		}
	}

	if (bDelayed)
	{
		Slots[Slot].ChargeUntil = Now() + Delay;
		return true;
	}

	ActivateEffect(Slot, ItemId, *Row);
	ConsumeAmmo(Slot, *Row);
	return true;
}

void UFPGLoadoutComponent::ConsumeAmmo(int32 Slot, const FFPGItemRow& Row)
{
	FFPGSlotState& S = Slots[Slot];
	S.ChargeUntil = -1.f;
	S.CooldownTotal = Row.Cooldown;
	S.CooldownUntil = Now() + Row.Cooldown;
	if (S.Ammo > 0)
	{
		S.Ammo -= 1;
		if (S.Ammo == 0 && Slot != GunSlot)
		{
			S = FFPGSlotState();
			if (Selected == Slot) { Selected = GunSlot; }
		}
	}
}

void UFPGLoadoutComponent::ActivateEffect(int32 Slot, FName ItemId, const FFPGItemRow& Row)
{
	switch (FPGItems::EffectOf(Row))
	{
	case EFPGItemEffect::Gun:        FireGun(Row); break;
	case EFPGItemEffect::Projectile: FireProjectile(ItemId, Row); break;
	case EFPGItemEffect::ChargeBeam: FireBeam(ItemId, Row, /*bPierce=*/true); break;
	case EFPGItemEffect::Rail:       FireBeam(ItemId, Row, /*bPierce=*/false); break;
	case EFPGItemEffect::Mine:       DropMine(ItemId, Row); break;
	case EFPGItemEffect::Emp:        FireEmp(ItemId, Row); break;
	case EFPGItemEffect::Drones:     LaunchDrones(ItemId, Row); break;
	case EFPGItemEffect::Flare:      UseFlare(Row); break;
	case EFPGItemEffect::Heal:
		// DT_Item 규약: 음수 Damage = 회복 (docs/17 §17.4)
		HealPerSec = -Row.Damage / FMath::Max(Row.Duration, 0.1f);
		HealUntil = Now() + Row.Duration;
		break;
	case EFPGItemEffect::Shield:
		if (GetPawn() && GetPawn()->GetHealth())
		{
			GetPawn()->GetHealth()->GrantShield(Row.Duration);
			// 기체를 감싸는 청색 반투명 구 (D-54) — 화면 효과만
			if (AFPGFx* Bubble = AFPGFx::Bubble(GetWorld(), GetPawn()->GetActorLocation(), 2600.f, FPGItemVisuals::Hex(TEXT("5CC8FF")) * FLinearColor(1, 1, 1, 0.22f), Row.Duration))
			{
				Bubble->Follow(GetPawn());
			}
		}
		break;
	case EFPGItemEffect::SpeedBuff:  UseSpeedBuff(Row); break;
	case EFPGItemEffect::Smoke:      UseSmoke(Row); break;
	case EFPGItemEffect::Rewind:     UseRewind(Row); break;
	case EFPGItemEffect::Warhead:    FireBurstProjectile(ItemId, Row, /*bWarhead=*/true); break;
	case EFPGItemEffect::Flak:       FireBurstProjectile(ItemId, Row, /*bWarhead=*/false); break;
	case EFPGItemEffect::RankSwap:
		if (UFPGMatchStats* S = UFPGMatchStats::Get(this))
		{
			S->Record(EFPGMatchEvent::Info, GetOwner(), nullptr, ItemId, 0.f, TEXT("순위 도둑 — 레이스 순위 시스템이 아직 없어 효과 없음"));
		}
		break;
	default:
		break;
	}

	// 발현 표시 (D-54) — HUD 가 이름 띠·슬롯 번쩍에 씁니다. 공격 아이템은 화면도 살짝 흔듭니다.
	if (Slot != GunSlot)
	{
		LastActivatedItem = ItemId;
		LastActivatedAt = Now();
		LastActivatedSlot = Slot;
		const EFPGItemEffect E = FPGItems::EffectOf(Row);
		float Kick = 0.f;
		switch (E)
		{
		case EFPGItemEffect::Rail:       Kick = 1.f; break;
		case EFPGItemEffect::ChargeBeam: Kick = 0.8f; break;
		case EFPGItemEffect::Warhead:    Kick = 0.6f; break;
		case EFPGItemEffect::Emp:        Kick = 0.5f; break;
		case EFPGItemEffect::Projectile:
		case EFPGItemEffect::Flak:       Kick = 0.35f; break;
		default: break;
		}
		if (Kick > 0.f && GetPawn()) { GetPawn()->AddCameraKick(Kick); }
	}
}

bool UFPGLoadoutComponent::IsHealing() const
{
	return Now() < HealUntil;
}

void UFPGLoadoutComponent::TickLock(float DeltaTime)
{
	AActor* Prev = LockTarget.Get();
	LockTarget.Reset();
	bLockWeaponSelected = false;

	// 격추된 기체는 록온을 풉니다 — 안 그러면 이미 떨어진 적의 록온 경보가 계속 울립니다
	const AFPGAircraftPawn* MyPawn = GetPawn();
	const bool bDead = MyPawn && MyPawn->GetHealth() && MyPawn->GetHealth()->IsDead();
	const FFPGItemRow* Row = (!bDead && Slots.IsValidIndex(Selected) && !Slots[Selected].IsEmpty()) ? RowOf(Slots[Selected].ItemId) : nullptr;
	if (Row)
	{
		const EFPGItemEffect E = FPGItems::EffectOf(*Row);
		bLockWeaponSelected = ((E == EFPGItemEffect::Projectile || E == EFPGItemEffect::Flak) && Row->RequiresLockOn) || E == EFPGItemEffect::Drones;
	}
	if (!bLockWeaponSelected)
	{
		LockCandidate.Reset();
		LockProgress = 0.f;
		LockMissedFor = 0.f;
		bZoomDesignated = false;
		LockRangeCm = 0.f;
		return;
	}

	const float PlusCone = HasPerk(TEXT("MISSILE_PLUS")) ? FPGItems::Combat(this, TEXT("MISSILE_PLUS_CONE_DEG"), 10.f) : 0.f;
	// 줌 조준 록온 (D-78) — 우클릭 줌 중에는 조준경 안의 좁은 원뿔에서, 조준점에 가장 가까운 적을 더 멀리·더 빨리 잡습니다.
	// 줌으로 록온을 마친 대상은 "지정"되어 줌을 풀어도 넓은 원뿔(AIM_DESIGNATE_CONE_DEG) 안이면 록온이 유지됩니다.
	const bool bZoom = bAiming;
	const float ZoomRange = Row->Range * FPGItems::Combat(this, TEXT("AIM_LOCK_RANGE_MULT"), 1.3f);
	const float ZoomCone = FPGItems::Combat(this, TEXT("AIM_LOCK_CONE_DEG"), 14.f) + PlusCone * 0.5f;
	const float HoldCone = FPGItems::Combat(this, TEXT("AIM_DESIGNATE_CONE_DEG"), 70.f);
	LockConeDeg = bZoom ? ZoomCone : FPGItems::Combat(this, TEXT("LOCK_CONE_DEG"), 30.f) + PlusCone;
	LockRangeCm = (bZoom || bZoomDesignated) ? ZoomRange : Row->Range;
	// 카트라이더 식 록온 (D-54) — 원뿔 안 대상을 LOCK_ACQUIRE_SEC 동안 붙잡아야 완료. 0 이면 예전처럼 즉시.
	const float Acquire = bZoom ? FPGItems::Combat(this, TEXT("AIM_LOCK_ACQUIRE_SEC"), 0.5f) : FPGItems::Combat(this, TEXT("LOCK_ACQUIRE_SEC"), 0.8f);
	const float Grace = FPGItems::Combat(this, TEXT("LOCK_GRACE_SEC"), 0.3f);
	AFPGAircraftPawn* Cand = nullptr;
	AFPGAircraftPawn* Designated = bZoomDesignated ? Cast<AFPGAircraftPawn>(Prev) : nullptr;
	if (Designated && Designated->GetHealth() && !Designated->GetHealth()->IsDead() && CanLock(Designated, ZoomRange, bZoom ? ZoomCone * 1.5f : HoldCone))
	{
		// 지정 유지 — 다른 적이 조준점에 더 가까워도 지정한 대상을 계속 쫓습니다
		Cand = Designated;
		LockCandidate = Designated;
		LockProgress = 1.f;
	}
	else
	{
		bZoomDesignated = false;
		if (bZoom)
		{
			// 조여드는 중인 대상이 아직 조준경 안이면 그대로 (두 적 사이에서 깜빡이지 않게)
			AFPGAircraftPawn* Cur = Cast<AFPGAircraftPawn>(LockCandidate.Get());
			Cand = (Cur && CanLock(Cur, ZoomRange, ZoomCone * 1.2f)) ? Cur : FindLockTargetIn(ZoomRange, ZoomCone, 0.05f);
		}
		else
		{
			Cand = FindLockTarget(Row->Range);
		}
	}
	if (Cand)
	{
		if (Cand != LockCandidate.Get()) { LockCandidate = Cand; LockProgress = 0.f; }
		LockProgress = Acquire > 0.f ? FMath::Min(1.f, LockProgress + DeltaTime / Acquire) : 1.f;
		LockMissedFor = 0.f;
	}
	else if (LockCandidate.IsValid() && LockProgress < 1.f && (LockMissedFor += DeltaTime) <= Grace)
	{
		// 조여드는 중에 원뿔 밖으로 잠깐 나감 — 진행은 멈춘 채로 기다립니다
	}
	else
	{
		LockCandidate.Reset();
		LockProgress = 0.f;
		LockMissedFor = 0.f;
	}

	if (AActor* C = LockCandidate.Get())
	{
		if (LockProgress >= 1.f)
		{
			LockTarget = C;
			if (bZoom) { bZoomDesignated = true; }   // 줌으로 잡은 대상 — 지정 (D-78)
		}
		// 추적이 시작되면 상대에게 W1 경고 — 조여드는 시간이 곧 상대의 반응 시간 (§6.7 원칙1)
		if (AFPGAircraftPawn* CP = Cast<AFPGAircraftPawn>(C))
		{
			if (UFPGLoadoutComponent* CL = CP->GetLoadout()) { CL->Warn(EFPGWarn::Lock, 0.25f); }
		}
	}

	// 록온 완료 상태에서 잃음 — 까닭을 남깁니다 (HUD "놓침")
	if (Prev && !LockTarget.IsValid())
	{
		const AFPGAircraftPawn* PP = Cast<AFPGAircraftPawn>(Prev);
		const UFPGLoadoutComponent* PL = PP ? PP->GetLoadout() : nullptr;
		const bool bTargetDead = PP && PP->GetHealth() && PP->GetHealth()->IsDead();
		if (!bTargetDead)
		{
			LockLoss.At = Now();
			LockLoss.Where = Prev->GetActorLocation();
			LockLoss.Reason = (PL && PL->IsFlaring()) ? TEXT("플레어") : (IsBlinded() ? TEXT("연막") : TEXT("범위 밖"));
		}
	}
}

bool UFPGLoadoutComponent::CanLock(const AFPGAircraftPawn* E, float RangeCm, float ConeDeg, float* OutDot, float* OutDist) const
{
	if (!E || IsBlinded()) { return false; }   // 연막 통과 — 락온 불가 (docs/06 U2)
	const AActor* Me = GetOwner();
	if (!Me) { return false; }
	const AFPGAircraftPawn* MyPawn = GetPawn();
	// 팀전 탐지 (D-40) — 우리 팀 레이더에 안 잡힌 적(스텔스·탐지 반경 밖)은 락온할 수 없습니다.
	if (MyPawn && !AFPGTeamMatchDirector::IsVisibleToTeam(this, MyPawn->GetTeam(), E)) { return false; }
	const FVector To = E->GetActorLocation() - Me->GetActorLocation();
	const float Dist = To.Size();
	// STEALTH (Phantom) — 락온 거리 절반. 그 안에서는 락온 가능 (06 §6.7 원칙1)
	const UFPGLoadoutComponent* TL = E->GetLoadout();
	// 드론 정찰 (D-76) — 우리 편 드론이 보고 있는 스텔스기는 락온 거리 제한이 풀립니다
	const bool bStealth = TL && TL->HasPerk(TEXT("STEALTH"));
	const bool bSpotted = bStealth && UFPGDroneCarrierComponent::IsSpottedForViewer(MyPawn, E);
	const float Range = (bStealth && !bSpotted) ? RangeCm * FPGItems::Combat(this, TEXT("STEALTH_LOCK_RANGE_MULT"), 0.5f) : RangeCm;
	if (Dist > Range || Dist < 1.f) { return false; }
	const float Dot = To / Dist | Me->GetActorForwardVector();
	if (Dot < FMath::Cos(FMath::DegreesToRadians(ConeDeg * 0.5f))) { return false; }
	if (TL && TL->IsFlaring()) { return false; }   // 플레어 — 락온 무효 (docs/06 D1)
	if (OutDot) { *OutDot = Dot; }
	if (OutDist) { *OutDist = Dist; }
	return true;
}

AFPGAircraftPawn* UFPGLoadoutComponent::FindLockTarget(float RangeCm) const
{
	// MISSILE_PLUS (Arsenal) — 락온 원뿔 +10°
	float ConeDeg = FPGItems::Combat(this, TEXT("LOCK_CONE_DEG"), 30.f);
	if (HasPerk(TEXT("MISSILE_PLUS"))) { ConeDeg += FPGItems::Combat(this, TEXT("MISSILE_PLUS_CONE_DEG"), 10.f); }
	AFPGAircraftPawn* Best = nullptr;
	float BestScore = -1.f;
	for (AFPGAircraftPawn* E : GetEnemies())
	{
		float Dot = 0.f, Dist = 0.f;
		if (!CanLock(E, RangeCm, ConeDeg, &Dot, &Dist)) { continue; }
		const float Score = Dot - Dist / RangeCm * 0.3f;
		if (Score > BestScore) { BestScore = Score; Best = E; }
	}
	return Best;
}

AFPGAircraftPawn* UFPGLoadoutComponent::FindLockTargetIn(float RangeCm, float ConeDeg, float DistWeight) const
{
	// 좁은 원뿔에선 Dot 차이가 아주 작아 — 원뿔 가장자리 0 ~ 정중앙 1 로 펴서 비교합니다
	const float Cone = FMath::Cos(FMath::DegreesToRadians(ConeDeg * 0.5f));
	AFPGAircraftPawn* Best = nullptr;
	float BestScore = -100.f;
	for (AFPGAircraftPawn* E : GetEnemies())
	{
		float Dot = 0.f, Dist = 0.f;
		if (!CanLock(E, RangeCm, ConeDeg, &Dot, &Dist)) { continue; }
		const float Score = (Dot - Cone) / FMath::Max(1.f - Cone, 1e-4f) - DistWeight * Dist / FMath::Max(RangeCm, 1.f);
		if (Score > BestScore) { BestScore = Score; Best = E; }
	}
	return Best;
}

void UFPGLoadoutComponent::FireGun(const FFPGItemRow& Row)
{
	AFPGAircraftPawn* Me = GetPawn();
	if (!Me) { return; }
	// 조준경(우클릭) — 탄퍼짐 −40% (docs/06 §6.2, D-54)
	const float Spread = FPGItems::Combat(this, TEXT("GUN_SPREAD_DEG"), 1.2f)
		* (bAiming ? FPGItems::Combat(this, TEXT("GUN_AIM_SPREAD_MULT"), 0.6f) : 1.f);
	const float HitRadius = FPGItems::Combat(this, TEXT("GUN_HIT_RADIUS_M"), 7.f) * 100.f;
	const FVector Start = Me->GetActorLocation() + Me->GetActorForwardVector() * 300.f;
	const FVector Dir = FMath::VRandCone(Me->GetActorForwardVector(), FMath::DegreesToRadians(Spread));

	AFPGAircraftPawn* Hit = nullptr;
	float HitDist = Row.Range;
	for (AFPGAircraftPawn* E : GetEnemies())
	{
		const FVector To = E->GetActorLocation() - Start;
		const float Along = To | Dir;
		if (Along <= 0.f || Along > HitDist) { continue; }
		if ((To - Dir * Along).SizeSquared() <= HitRadius * HitRadius) { Hit = E; HitDist = Along; }
	}
	// 적 드론 (D-76) — 탄 직선에서 기체보다 가까이 있으면 드론이 맞습니다
	AFPGWingDrone* HitDrone = nullptr;
	{
		TArray<AFPGWingDrone*> Hostile;
		AFPGWingDrone::GetHostileDrones(GetWorld(), Me, Hostile);
		const float DroneRadius = FPGItems::Combat(this, TEXT("WING_DRONE_HIT_RADIUS_M"), 4.f) * 100.f;
		for (AFPGWingDrone* D : Hostile)
		{
			const FVector To = D->GetActorLocation() - Start;
			const float Along = To | Dir;
			if (Along <= 0.f || Along > HitDist) { continue; }
			if ((To - Dir * Along).SizeSquared() <= DroneRadius * DroneRadius) { HitDrone = D; HitDist = Along; }
		}
		if (HitDrone) { Hit = nullptr; }
	}
	// GUN_PLUS (Vex) — 기총 피해 ×1.3
	const float GunDmg = Row.Damage * (HasPerk(TEXT("GUN_PLUS")) ? FPGItems::Combat(this, TEXT("GUN_PLUS_DAMAGE_MULT"), 1.3f) : 1.f);
	if (Hit) { DealDamage(Hit, GunDmg, Me, VulcanId); }
	if (HitDrone) { HitDrone->TakeHit(GunDmg, Me); }
	if (UFPGAircraftAudioComponent* Sfx = UFPGAircraftAudioComponent::Of(Me)) { Sfx->OnGunFired(); }

	// 발사 연출 (D-54) — 기수 섬광 매 발 + 앞으로 날아가는 짧은 예광탄 + 명중 불꽃. 판정 없음.
	const FVector Vel = Me->GetFlightMovement() ? Me->GetFlightMovement()->GetStateSnapshot().Velocity : FVector::ZeroVector;
	if (AFPGFx* Muzzle = AFPGFx::Flash(GetWorld(), Start, 320.f, FPGItemVisuals::Hex(TEXT("FFE7A8")) * 14.f, 0.05f))
	{
		Muzzle->SetDrift(Vel, 0.f);
	}
	const float TracerSpeed = FMath::Max(Row.ProjectileSpeed, 50000.f);
	const float TracerLife = FMath::Clamp(FMath::Min(HitDist, 60000.f) / TracerSpeed, 0.05f, 0.35f);
	if (AFPGFx* Tracer = AFPGFx::Beam(GetWorld(), Start, Start + Dir * 6000.f, FPGItemVisuals::Hex(TEXT("FFD27A")) * 8.f, 30.f, TracerLife))
	{
		Tracer->SetDrift(Dir * TracerSpeed + Vel, 0.f);
		Tracer->SetHold();
	}
	if (Hit)
	{
		// D-67: 작은 섬광 + 사방으로 튀는 불티 + 회색 연기 한 줌
		const FVector HitAt = Start + Dir * HitDist;
		const FVector HitVel = Hit ? (Cast<AFPGAircraftPawn>(Hit) && Cast<AFPGAircraftPawn>(Hit)->GetFlightMovement() ? Cast<AFPGAircraftPawn>(Hit)->GetFlightMovement()->GetStateSnapshot().Velocity : FVector::ZeroVector) : FVector::ZeroVector;
		AFPGFx::Flash(GetWorld(), HitAt, 380.f, FPGItemVisuals::Hex(TEXT("FFE2A8")) * 24.f, 0.06f);
		for (int32 i = 0; i < 5; ++i)
		{
			const FVector D = (FMath::VRand() - Dir * 0.6f).GetSafeNormal();
			AFPGFx::Spark(GetWorld(), HitAt, HitVel + D * FMath::FRandRange(4000.f, 9000.f), FMath::FRandRange(150.f, 320.f), FLinearColor(1.f, 0.65f, 0.3f) * 25.f, FMath::FRandRange(0.2f, 0.45f));
		}
		if (AFPGFx* S = AFPGFx::Smoke(GetWorld(), HitAt, 500.f, FLinearColor(0.3f, 0.29f, 0.28f, 0.6f), 1.2f, 0.3f)) { S->SetDrift(HitVel * 0.8f, 0.f); }
	}
}

void UFPGLoadoutComponent::FireProjectile(FName ItemId, const FFPGItemRow& Row)
{
	AFPGAircraftPawn* Me = GetPawn();
	if (!Me || !GetWorld()) { return; }
	// GUIDED_ROCKETS (Raptor) — 로켓 포드도 약유도
	const bool bGuidedRockets = !Row.RequiresLockOn && HasPerk(TEXT("GUIDED_ROCKETS"));
	// 유도 무기는 록온을 마친 대상만 쫓습니다 (D-54) — 다 조여지기 전에 쏘면 무유도로 직진.
	// 약유도 로켓(Raptor 특성)은 록온 없이 원뿔 안 대상을 바로 씁니다.
	AActor* Target = Row.RequiresLockOn ? LockTarget.Get() : (bGuidedRockets ? FindLockTarget(Row.Range) : nullptr);
	const bool bMissile = Row.RequiresLockOn;
	const int32 Count = bMissile ? 1 : FMath::Max(1, FMath::RoundToInt(FPGItems::Combat(this, TEXT("ROCKET_BURST_COUNT"), 8.f)));
	const float Spread = bMissile ? 0.f : FPGItems::Combat(this, TEXT("ROCKET_SPREAD_DEG"), 2.5f);
	const float Turn = bMissile ? FPGItems::Combat(this, TEXT("MISSILE_TURN_DEG_PER_SEC"), 80.f)
		: (bGuidedRockets ? FPGItems::Combat(this, TEXT("GUIDED_ROCKET_TURN_DEG_PER_SEC"), 30.f) : 0.f);
	const float Fuse = FPGItems::Combat(this, TEXT("PROJECTILE_FUSE_M"), 14.f) * 100.f;
	// 발사체 속도 = 기체 속도 + 탄속 (놓친 뒤 따라잡지 못하는 일 방지)
	const float Own = Me->GetFlightMovement() ? Me->GetFlightMovement()->GetSpeed() : 0.f;
	// 줌으로 먼 대상을 잡았으면 (D-78) 미사일도 그만큼 날아갑니다
	const float FlyRange = (bMissile && Target) ? FMath::Max(Row.Range, LockRangeCm) : Row.Range;

	for (int32 i = 0; i < Count; ++i)
	{
		const FVector Dir = Spread > 0.f ? FMath::VRandCone(Me->GetActorForwardVector(), FMath::DegreesToRadians(Spread)) : Me->GetActorForwardVector();
		const FVector Loc = Me->GetActorLocation() + Me->GetActorForwardVector() * 600.f + FMath::VRand() * (Count > 1 ? 150.f : 0.f);
		FActorSpawnParameters P;
		P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		if (AFPGProjectile* Proj = GetWorld()->SpawnActor<AFPGProjectile>(Loc, Dir.Rotation(), P))
		{
			Proj->Launch(Me, Target, ItemId, Row.Damage, Row.ProjectileSpeed + Own, FlyRange, Turn, Fuse, bMissile);
		}
	}
	// 미사일·로켓 포드 — 발사음 한 번 (로켓 8발도 한 번)
	if (UFPGAircraftAudioComponent* Sfx = UFPGAircraftAudioComponent::Of(Me)) { Sfx->OnMissileFired(); }
}

void UFPGLoadoutComponent::FireBurstProjectile(FName ItemId, const FFPGItemRow& Row, bool bWarhead)
{
	AFPGAircraftPawn* Me = GetPawn();
	if (!Me || !GetWorld()) { return; }
	// 헤일스톰: 유도 없음, 느리고 큼, 닿거나 다시 누르면 반경 Row.Radius 폭발(아군 포함).
	// 이지스: 락온 대상이 있으면 유도, 적 근처(FLAK_FUSE_M)에서 터져 반경 Row.Radius 안 적에게 피해.
	AActor* Target = Row.RequiresLockOn ? LockTarget.Get() : nullptr;
	const float Turn = Target ? FPGItems::Combat(this, TEXT("MISSILE_TURN_DEG_PER_SEC"), 80.f) : 0.f;
	const float Fuse = FPGItems::Combat(this, bWarhead ? TEXT("WARHEAD_FUSE_M") : TEXT("FLAK_FUSE_M"), bWarhead ? 25.f : 60.f) * 100.f;
	const float Own = Me->GetFlightMovement() ? Me->GetFlightMovement()->GetSpeed() : 0.f;
	// 줌으로 먼 대상을 잡았으면 (D-78) 유도 미사일처럼 그만큼 날아갑니다 — 안 그러면 LOCK 이 떠도 못 미쳐 터집니다
	const float FlyRange = Target ? FMath::Max(Row.Range, LockRangeCm) : Row.Range;
	const FVector Loc = Me->GetActorLocation() + Me->GetActorForwardVector() * 900.f;
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	if (AFPGProjectile* Proj = GetWorld()->SpawnActor<AFPGProjectile>(Loc, Me->GetActorRotation(), P))
	{
		Proj->Launch(Me, Target, ItemId, Row.Damage, Row.ProjectileSpeed + Own, FlyRange, Turn, Fuse, /*bMissileLook=*/true);
		Proj->SetBurst(Row.Radius, /*bFriendlyFire=*/bWarhead);
		if (bWarhead)
		{
			Proj->SetActorScale3D(FVector(2.5f));
			LiveWarhead = Proj;
		}
	}
	if (UFPGAircraftAudioComponent* Sfx = UFPGAircraftAudioComponent::Of(Me)) { Sfx->OnMissileFired(); }
}

void UFPGLoadoutComponent::FireBeam(FName ItemId, const FFPGItemRow& Row, bool bPierce)
{
	AFPGAircraftPawn* Me = GetPawn();
	if (!Me) { return; }
	const float Radius = FPGItems::Combat(this, TEXT("BEAM_HIT_RADIUS_M"), 9.f) * 100.f;
	const FVector Start = Me->GetActorLocation() + Me->GetActorForwardVector() * 400.f;
	const FVector Dir = Me->GetActorForwardVector();

	TArray<TPair<float, AFPGAircraftPawn*>> Hits;
	for (AFPGAircraftPawn* E : GetEnemies())
	{
		const FVector To = E->GetActorLocation() - Start;
		const float Along = To | Dir;
		if (Along <= 0.f || Along > Row.Range) { continue; }
		if ((To - Dir * Along).SizeSquared() <= Radius * Radius) { Hits.Add({ Along, E }); }
	}
	Hits.Sort([](const TPair<float, AFPGAircraftPawn*>& A, const TPair<float, AFPGAircraftPawn*>& B) { return A.Key < B.Key; });
	float End = Row.Range;
	for (const auto& H : Hits)
	{
		DealDamage(H.Value, Row.Damage, Me, ItemId);
		if (!bPierce) { End = H.Key; break; }   // 레일건은 첫 대상에서 멈춤, 레이저는 관통
	}

	const bool bLaser = bPierce;
	AFPGFx::Beam(GetWorld(), Start, Start + Dir * End,
		bLaser ? FPGItemVisuals::Hex(TEXT("FF4D5E")) * 10.f : FPGItemVisuals::Hex(TEXT("5CE8FF")) * 10.f,
		bLaser ? 220.f : 140.f, bLaser ? 0.35f : 0.25f);

	// 발사 연출 (D-54) — 기수 섬광 · 레일건은 빔 둘레로 퍼지는 고리 셋
	// 조종석 카메라 바로 앞이라 크게 하면 화면을 덮습니다 (1차 촬영) — 작게, 기수보다 앞에
	AFPGFx::Flash(GetWorld(), Start + Dir * 600.f, bLaser ? 520.f : 420.f, (bLaser ? FPGItemVisuals::Hex(TEXT("FF4D5E")) : FPGItemVisuals::Hex(TEXT("5CE8FF"))) * 8.f, 0.12f);
	if (!bLaser)
	{
		for (int32 i = 1; i <= 3; ++i)
		{
			AFPGFx::Burst(GetWorld(), Start + Dir * FMath::Min(End, 30000.f) * (0.18f * i), 1400.f + 500.f * i,
				FPGItemVisuals::Hex(TEXT("5CE8FF")) * FLinearColor(1, 1, 1, 0.5f), 0.45f + 0.1f * i);
		}
	}

	// 레일건 반동 — 자기 속도 감소 (docs/06 A7)
	if (!bLaser) { Me->ScaleSpeed(FPGItems::Combat(this, TEXT("RAIL_SELF_SPEED_MULT"), 0.7f)); }
}

void UFPGLoadoutComponent::DropMine(FName ItemId, const FFPGItemRow& Row)
{
	AFPGAircraftPawn* Me = GetPawn();
	if (!Me || !GetWorld()) { return; }
	const FVector At = Me->GetActorLocation() - Me->GetActorForwardVector() * FPGItems::Combat(this, TEXT("MINE_DROP_BEHIND_M"), 40.f) * 100.f;
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	if (AFPGMine* Mine = GetWorld()->SpawnActor<AFPGMine>(At, FRotator::ZeroRotator, P))
	{
		Mine->Arm(Me, ItemId, Row.Damage, Row.Radius, Row.Duration);
	}
}

void UFPGLoadoutComponent::FireEmp(FName ItemId, const FFPGItemRow& Row)
{
	AFPGAircraftPawn* Me = GetPawn();
	if (!Me) { return; }
	int32 Sealed = 0;
	for (AFPGAircraftPawn* E : GetEnemies())
	{
		if (FVector::DistSquared(E->GetActorLocation(), Me->GetActorLocation()) > FMath::Square(Row.Radius)) { continue; }
		if (E->GetHealth() && E->GetHealth()->IsShielded()) { continue; }   // 차폐 필드는 EMP 도 막음
		if (UFPGLoadoutComponent* EL = E->GetLoadout())
		{
			EL->ApplySeal(Row.Duration);
			++Sealed;
			if (UFPGMatchStats* S = UFPGMatchStats::Get(this))
			{
				S->Record(EFPGMatchEvent::ItemEffect, Me, E, ItemId, Row.Duration,
					FString::Printf(TEXT("%s › %s 봉인 %.0f초"), *UFPGMatchStats::NameOf(Me), *UFPGMatchStats::NameOf(E), Row.Duration));
			}
		}
	}
	// 적 드론 (D-76) — EMP 반경 안이면 떨어집니다 (드론 운용기의 대응 수단)
	TArray<AFPGWingDrone*> Hostile;
	AFPGWingDrone::GetHostileDrones(GetWorld(), Me, Hostile);
	for (AFPGWingDrone* D : Hostile)
	{
		if (FVector::DistSquared(D->GetActorLocation(), Me->GetActorLocation()) <= FMath::Square(Row.Radius)) { D->Scrap(true); }
	}
	AFPGFx::Burst(GetWorld(), Me->GetActorLocation(), Row.Radius * 2.f, FLinearColor(0.55f, 0.35f, 1.f, 0.35f), 0.8f);
}

void UFPGLoadoutComponent::LaunchDrones(FName ItemId, const FFPGItemRow& Row)
{
	AFPGAircraftPawn* Me = GetPawn();
	if (!Me || !GetWorld()) { return; }
	// 화면에 LOCK 이 뜬 대상이 먼저 — 줌 지정(D-78)은 사거리보다 멀리 잡으므로 다시 찾으면 다른 적에게 갑니다
	AActor* Target = LockTarget.Get();
	if (!Target) { Target = FindLockTarget(Row.Range); }
	if (!Target)
	{
		// 락온이 없으면 사거리 안 가장 가까운 적
		float Best = Row.Range;
		for (AFPGAircraftPawn* E : GetEnemies())
		{
			if (!AFPGTeamMatchDirector::IsVisibleToTeam(this, Me->GetTeam(), E)) { continue; }   // 팀 레이더에 안 잡힌 적 (D-40)
			const float D = FVector::Dist(E->GetActorLocation(), Me->GetActorLocation());
			const UFPGLoadoutComponent* EL = E->GetLoadout();
			const bool bHidden = EL && EL->HasPerk(TEXT("STEALTH")) && D > Row.Range * FPGItems::Combat(this, TEXT("STEALTH_LOCK_RANGE_MULT"), 0.5f);
			if (D < Best && !(EL && EL->IsFlaring()) && !bHidden) { Best = D; Target = E; }
		}
	}
	if (!Target)
	{
		if (UFPGMatchStats* S = UFPGMatchStats::Get(this))
		{
			S->Record(EFPGMatchEvent::Info, Me, nullptr, ItemId, 0.f, TEXT("군집 드론 — 사거리 안에 대상 없음 (소모)"));
		}
		return;
	}
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	if (AFPGDroneSwarm* Swarm = GetWorld()->SpawnActor<AFPGDroneSwarm>(Me->GetActorLocation(), FRotator::ZeroRotator, P))
	{
		Swarm->Launch(Me, Target, ItemId, Row.Damage, Row.Duration, FMath::RoundToInt(FPGItems::Combat(this, TEXT("DRONE_COUNT"), 4.f)));
	}
}

void UFPGLoadoutComponent::UseFlare(const FFPGItemRow& Row)
{
	AFPGAircraftPawn* Me = GetPawn();
	if (!Me || !GetWorld()) { return; }
	// FLARE_PLUS (Raptor) — 지속 +2초
	FlareUntil = Now() + Row.Duration + (HasPerk(TEXT("FLARE_PLUS")) ? FPGItems::Combat(this, TEXT("FLARE_PLUS_SEC"), 2.f) : 0.f);

	// 나를 쫓던 유도 무기 해제 — 미사일은 직진, 드론은 흩어짐 (D-18① 잠정)
	int32 Broken = 0;
	for (TFPGActorIterator<AFPGProjectile> It(GetWorld()); It; ++It)
	{
		if (It->GetTarget() == Me) { It->LoseTarget(); ++Broken; }
	}
	for (TFPGActorIterator<AFPGDroneSwarm> It(GetWorld()); It; ++It)
	{
		if (It->GetTarget() == Me) { It->Disperse(); ++Broken; }
	}
	if (UFPGAircraftAudioComponent* Sfx = UFPGAircraftAudioComponent::Of(Me)) { Sfx->OnFlare(); }
	// 양옆 아래로 떨어지는 불꽃 8개 (D-54) — 기체 속도의 절반으로 따라오다 뒤로 처지며 떨어짐. 판정 없음.
	const FVector MyVel = Me->GetFlightMovement() ? Me->GetFlightMovement()->GetStateSnapshot().Velocity : FVector::ZeroVector;
	for (int32 i = 0; i < 8; ++i)
	{
		const float Side = (i % 2 == 0) ? 1.f : -1.f;
		const FVector Out = Me->GetActorRightVector() * Side * FMath::FRandRange(1500.f, 3600.f) - Me->GetActorUpVector() * FMath::FRandRange(400.f, 1400.f);
		// D-67: 눈부신 마그네슘 점 + 흰 연기 꼬리 + 빛 (AFPGFx::Flare)
		AFPGFx::Flare(GetWorld(), Me->GetActorLocation() - Me->GetActorForwardVector() * 600.f, MyVel * 0.55f + Out, 2.2f + 0.08f * i);
	}
	if (UFPGMatchStats* S = UFPGMatchStats::Get(this))
	{
		S->Record(EFPGMatchEvent::ItemEffect, Me, nullptr, TEXT("ITEM_FLARE"), Broken,
			FString::Printf(TEXT("%s 플레어 — 유도 무기 %d개 해제"), *UFPGMatchStats::NameOf(Me), Broken));
	}
}

void UFPGLoadoutComponent::UseSpeedBuff(const FFPGItemRow& Row)
{
	AFPGAircraftPawn* Me = GetPawn();
	if (!Me) { return; }
	BuffMods = FFPGFlightModifiers();
	if (Row.Category == EItemCategory::RaceOnly)
	{
		BuffMods.AccelMult = FPGItems::Combat(this, TEXT("WIND_ACCEL_MULT"), 1.4f);   // 윈드 드래프트
	}
	else
	{
		BuffMods.MaxSpeedMult = FPGItems::Combat(this, TEXT("NITRO_MAXSPEED_MULT"), 1.25f);   // 니트로 오버차지
		Me->ResetBoostCooldown();
	}
	BuffUntil = Now() + Row.Duration;
}

void UFPGLoadoutComponent::UseSmoke(const FFPGItemRow& Row)
{
	AFPGAircraftPawn* Me = GetPawn();
	if (!Me || !GetWorld()) { return; }
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	if (AFPGSmokeTrail* Smoke = GetWorld()->SpawnActor<AFPGSmokeTrail>(Me->GetActorLocation(), FRotator::ZeroRotator, P))
	{
		Smoke->Start(Me, FPGItems::Combat(this, TEXT("SMOKE_EMIT_SEC"), 4.f), Row.Radius,
			FPGItems::Combat(this, TEXT("SMOKE_PUFF_INTERVAL_SEC"), 0.3f), FPGItems::Combat(this, TEXT("SMOKE_BLIND_SEC"), 1.f));
	}
}

void UFPGLoadoutComponent::UseRewind(const FFPGItemRow& Row)
{
	AFPGAircraftPawn* Me = GetPawn();
	if (!Me || History.Num() == 0) { return; }
	const float Want = Now() - Row.Duration;
	const FSample* Pick = &History[0];
	for (const FSample& S : History) { if (S.Time <= Want) { Pick = &S; } }
	AFPGFx::Burst(GetWorld(), Me->GetActorLocation(), 3000.f, FLinearColor(0.79f, 0.64f, 1.f, 0.5f), 0.6f);   // 떠난 자리 (D-54)
	Me->TeleportAircraft(Pick->Location, Pick->Rotation);
	AFPGFx::Burst(GetWorld(), Pick->Location, 3000.f, FLinearColor(0.79f, 0.64f, 1.f, 0.5f), 0.6f);
}

// ─────────────────────────────────────────────────────────────
// 틱
// ─────────────────────────────────────────────────────────────

void UFPGLoadoutComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	AFPGAircraftPawn* Me = GetPawn();
	if (!Me) { return; }
	const float T = Now();

	// 록온 추적 (선택 슬롯이 유도 무기일 때) — 상대에게 W1 경고 (D-54)
	TickLock(DeltaTime);

	if (!Me->HasAuthority()) { return; }

	// 충전 취소 — 충전 중 격추되거나 차폐(공격 불가, docs/06 D3)를 켜면 발사하지 않습니다. 탄은 쏠 때 줄므로 그대로 남습니다.
	if (const UFPGHealthComponent* H = Me->GetHealth(); H && (H->IsDead() || H->IsShielded()))
	{
		for (FFPGSlotState& S : Slots)
		{
			if (S.IsEmpty() || S.ChargeUntil < 0.f) { continue; }
			S.ChargeUntil = -1.f;
			if (H->IsDead()) { continue; }
			if (UFPGMatchStats* Stats = UFPGMatchStats::Get(this))
			{
				Stats->Record(EFPGMatchEvent::ItemEffect, Me, nullptr, S.ItemId, 0.f,
					FString::Printf(TEXT("%s 차폐로 %s 충전 취소 (탄 유지)"), *UFPGMatchStats::NameOf(Me), *ItemName(S.ItemId)));
			}
		}
	}

	// 화면 효과 (D-54) — 레이저 충전 빛 공 · 수리 초록 고리. 판정 없음.
	if (T >= NextChargeFx)
	{
		for (const FFPGSlotState& S : Slots)
		{
			if (S.IsEmpty() || S.ChargeUntil < 0.f) { continue; }
			const FFPGItemRow* Row = RowOf(S.ItemId);
			if (!Row) { continue; }
			const EFPGItemEffect E = FPGItems::EffectOf(*Row);
			if (E != EFPGItemEffect::ChargeBeam && E != EFPGItemEffect::Rail) { continue; }
			const float Total = FMath::Max(E == EFPGItemEffect::ChargeBeam ? Row->Duration : Row->WarnBeforeFire, 0.05f);
			const float K = FMath::Clamp(1.f - (S.ChargeUntil - T) / Total, 0.f, 1.f);
			if (AFPGFx* Glow = AFPGFx::Flash(GetWorld(), Me->GetActorLocation() + Me->GetActorForwardVector() * 700.f, 300.f + 900.f * K,
				(E == EFPGItemEffect::ChargeBeam ? FPGItemVisuals::Hex(TEXT("FF4D5E")) : FPGItemVisuals::Hex(TEXT("5CE8FF"))) * (6.f + 10.f * K), 0.12f))
			{
				Glow->Follow(Me, Me->GetActorForwardVector() * 700.f);
			}
		}
		NextChargeFx = T + 0.08f;
	}
	if (T < HealUntil && T >= NextHealFx)
	{
		if (AFPGFx* Ring = AFPGFx::Burst(GetWorld(), Me->GetActorLocation(), 2400.f, FPGItemVisuals::Hex(TEXT("4BE3C1")) * FLinearColor(1, 1, 1, 0.35f), 0.7f))
		{
			Ring->Follow(Me);
		}
		NextHealFx = T + 0.5f;
	}

	// 충전·경고가 끝난 슬롯 발사 + 그동안 상대에게 W2·W3 경고
	for (int32 i = 0; i < Slots.Num(); ++i)
	{
		FFPGSlotState& S = Slots[i];
		if (S.ChargeUntil < 0.f || S.IsEmpty()) { continue; }
		const FFPGItemRow* Row = RowOf(S.ItemId);
		if (!Row) { S.ChargeUntil = -1.f; continue; }
		const EFPGItemEffect E = FPGItems::EffectOf(*Row);
		for (AFPGAircraftPawn* Enemy : GetEnemies())
		{
			const FVector To = Enemy->GetActorLocation() - Me->GetActorLocation();
			if (E == EFPGItemEffect::Emp)
			{
				if (To.SizeSquared() <= FMath::Square(Row->Radius)) { if (UFPGLoadoutComponent* EL = Enemy->GetLoadout()) { EL->Warn(EFPGWarn::Area, 0.2f); } }
			}
			else if (To.Size() <= Row->Range && (To.GetSafeNormal() | Me->GetActorForwardVector()) > 0.97f)
			{
				if (UFPGLoadoutComponent* EL = Enemy->GetLoadout()) { EL->Warn(EFPGWarn::Aim, 0.2f); }
			}
		}
		if (T >= S.ChargeUntil)
		{
			const FName Id = S.ItemId;
			ActivateEffect(i, Id, *Row);
			ConsumeAmmo(i, *Row);
		}
	}

	// 수리 팩 — 지속 회복
	if (T < HealUntil && Me->GetHealth())
	{
		Me->GetHealth()->Heal(HealPerSec * DeltaTime);
	}

	// 텔레포트 마커용 위치 기록 (0.1 초 간격, 6 초분)
	if (History.Num() == 0 || T - History.Last().Time >= 0.1f)
	{
		History.Add({ T, Me->GetActorLocation(), Me->GetActorRotation() });
		while (History.Num() > 0 && T - History[0].Time > 6.f) { History.RemoveAt(0); }
	}
}

// ─────────────────────────────────────────────────────────────
// 기체 (07 §7.8)
// ─────────────────────────────────────────────────────────────

int32 UFPGLoadoutComponent::SetItemSlotCount(int32 Count)
{
	Count = FMath::Clamp(Count, 1, NumSlots - 1);
	int32 Refund = 0;
	if (GetOwner() && GetOwner()->HasAuthority())
	{
		for (int32 i = Count + 1; i < NumSlots; ++i)
		{
			if (Slots[i].IsEmpty()) { continue; }
			if (const FFPGItemRow* Row = RowOf(Slots[i].ItemId)) { Refund += Row->ShopPrice; }
			Slots[i] = FFPGSlotState();
			if (Selected == i) { Selected = GunSlot; }
		}
		AddCredits(Refund);
	}
	ItemSlotCount = Count;
	return Refund;
}

void UFPGLoadoutComponent::SetPerks(const FString& PerkList)
{
	Perks.Reset();
	TArray<FString> Parts;
	PerkList.ParseIntoArray(Parts, TEXT(";"), true);
	for (const FString& P : Parts) { Perks.Add(FName(*P.TrimStartAndEnd())); }
}

int32 UFPGLoadoutComponent::MaxAmmoFor(FName ItemId, const FFPGItemRow& Row) const
{
	if (Row.Ammo < 0) { return Row.Ammo; }
	int32 Ammo = Row.Ammo;
	const EFPGItemEffect E = FPGItems::EffectOf(Row);
	if (E == EFPGItemEffect::Projectile && Row.RequiresLockOn && HasPerk(TEXT("MISSILE_PLUS")))
	{
		Ammo += FMath::RoundToInt(FPGItems::Combat(this, TEXT("MISSILE_PLUS_AMMO"), 1.f));
	}
	if (E == EFPGItemEffect::Flare && HasPerk(TEXT("FLARE_PLUS")))
	{
		Ammo += FMath::RoundToInt(FPGItems::Combat(this, TEXT("FLARE_PLUS_AMMO"), 1.f));
	}
	return Ammo;
}

void UFPGLoadoutComponent::OfferAircraft(FName AircraftId, float Seconds)
{
	OfferId = AircraftId;
	OfferUntil = Now() + Seconds;
}

FName UFPGLoadoutComponent::GetAircraftOffer() const
{
	return (Now() < OfferUntil) ? OfferId : NAME_None;
}

float UFPGLoadoutComponent::GetAircraftOfferRemaining() const
{
	return GetAircraftOffer().IsNone() ? 0.f : OfferUntil - Now();
}
