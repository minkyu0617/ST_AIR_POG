#include "Gameplay/FPGLoadoutComponent.h"
#include "Gameplay/FPGTeamMatchDirector.h"
#include "Core/FPGActorIterator.h"

#include "Gameplay/FPGCombatActors.h"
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
	const float Applied = P->GetHealth()->ApplyCombatDamage(Amount, Attacker);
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
				FString::Printf(TEXT("%s ▸ %s 사용"), *UFPGMatchStats::NameOf(Pawn), *ItemName(ItemId)));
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
		if (GetPawn() && GetPawn()->GetHealth()) { GetPawn()->GetHealth()->GrantShield(Row.Duration); }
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
}

AFPGAircraftPawn* UFPGLoadoutComponent::FindLockTarget(float RangeCm) const
{
	if (IsBlinded()) { return nullptr; }   // 연막 통과 — 락온 불가 (docs/06 U2)
	const AActor* Me = GetOwner();
	if (!Me) { return nullptr; }
	// MISSILE_PLUS (Arsenal) — 락온 원뿔 +10°
	float ConeDeg = FPGItems::Combat(this, TEXT("LOCK_CONE_DEG"), 30.f);
	if (HasPerk(TEXT("MISSILE_PLUS"))) { ConeDeg += FPGItems::Combat(this, TEXT("MISSILE_PLUS_CONE_DEG"), 10.f); }
	const float Cone = FMath::Cos(FMath::DegreesToRadians(ConeDeg * 0.5f));
	const float StealthMult = FPGItems::Combat(this, TEXT("STEALTH_LOCK_RANGE_MULT"), 0.5f);
	AFPGAircraftPawn* Best = nullptr;
	float BestScore = -1.f;
	const AFPGAircraftPawn* MyPawn = GetPawn();
	for (AFPGAircraftPawn* E : GetEnemies())
	{
		// 팀전 탐지 (D-40) — 우리 팀 레이더에 안 잡힌 적(스텔스·탐지 반경 밖)은 락온할 수 없습니다.
		if (MyPawn && !AFPGTeamMatchDirector::IsVisibleToTeam(this, MyPawn->GetTeam(), E)) { continue; }
		const FVector To = E->GetActorLocation() - Me->GetActorLocation();
		const float Dist = To.Size();
		// STEALTH (Phantom) — 락온 거리 절반. 그 안에서는 락온 가능 (06 §6.7 원칙1)
		const UFPGLoadoutComponent* TL = E->GetLoadout();
		const float Range = (TL && TL->HasPerk(TEXT("STEALTH"))) ? RangeCm * StealthMult : RangeCm;
		if (Dist > Range || Dist < 1.f) { continue; }
		const float Dot = To / Dist | Me->GetActorForwardVector();
		if (Dot < Cone) { continue; }
		const UFPGLoadoutComponent* EL = E->GetLoadout();
		if (EL && EL->IsFlaring()) { continue; }   // 플레어 — 락온 무효 (docs/06 D1)
		const float Score = Dot - Dist / RangeCm * 0.3f;
		if (Score > BestScore) { BestScore = Score; Best = E; }
	}
	return Best;
}

void UFPGLoadoutComponent::FireGun(const FFPGItemRow& Row)
{
	AFPGAircraftPawn* Me = GetPawn();
	if (!Me) { return; }
	const float Spread = FPGItems::Combat(this, TEXT("GUN_SPREAD_DEG"), 1.2f);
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
	// GUN_PLUS (Vex) — 기총 피해 ×1.3
	const float GunDmg = Row.Damage * (HasPerk(TEXT("GUN_PLUS")) ? FPGItems::Combat(this, TEXT("GUN_PLUS_DAMAGE_MULT"), 1.3f) : 1.f);
	if (Hit) { DealDamage(Hit, GunDmg, Me, VulcanId); }
	if (UFPGAircraftAudioComponent* Sfx = UFPGAircraftAudioComponent::Of(Me)) { Sfx->OnGunFired(); }

	// 예광탄 — 셋 중 하나만 (액터 수 절약)
	static int32 Counter = 0;
	if ((++Counter % 3) == 0 || Hit)
	{
		AFPGFx::Beam(GetWorld(), Start, Start + Dir * FMath::Min(HitDist, 60000.f), FPGItemVisuals::Hex(TEXT("FFD27A")) * 6.f, 25.f, 0.06f);
	}
}

void UFPGLoadoutComponent::FireProjectile(FName ItemId, const FFPGItemRow& Row)
{
	AFPGAircraftPawn* Me = GetPawn();
	if (!Me || !GetWorld()) { return; }
	// GUIDED_ROCKETS (Raptor) — 로켓 포드도 약유도
	const bool bGuidedRockets = !Row.RequiresLockOn && HasPerk(TEXT("GUIDED_ROCKETS"));
	AActor* Target = (Row.RequiresLockOn || bGuidedRockets) ? FindLockTarget(Row.Range) : nullptr;
	const bool bMissile = Row.RequiresLockOn;
	const int32 Count = bMissile ? 1 : FMath::Max(1, FMath::RoundToInt(FPGItems::Combat(this, TEXT("ROCKET_BURST_COUNT"), 8.f)));
	const float Spread = bMissile ? 0.f : FPGItems::Combat(this, TEXT("ROCKET_SPREAD_DEG"), 2.5f);
	const float Turn = bMissile ? FPGItems::Combat(this, TEXT("MISSILE_TURN_DEG_PER_SEC"), 80.f)
		: (bGuidedRockets ? FPGItems::Combat(this, TEXT("GUIDED_ROCKET_TURN_DEG_PER_SEC"), 30.f) : 0.f);
	const float Fuse = FPGItems::Combat(this, TEXT("PROJECTILE_FUSE_M"), 14.f) * 100.f;
	// 발사체 속도 = 기체 속도 + 탄속 (놓친 뒤 따라잡지 못하는 일 방지)
	const float Own = Me->GetFlightMovement() ? Me->GetFlightMovement()->GetSpeed() : 0.f;

	for (int32 i = 0; i < Count; ++i)
	{
		const FVector Dir = Spread > 0.f ? FMath::VRandCone(Me->GetActorForwardVector(), FMath::DegreesToRadians(Spread)) : Me->GetActorForwardVector();
		const FVector Loc = Me->GetActorLocation() + Me->GetActorForwardVector() * 600.f + FMath::VRand() * (Count > 1 ? 150.f : 0.f);
		FActorSpawnParameters P;
		P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		if (AFPGProjectile* Proj = GetWorld()->SpawnActor<AFPGProjectile>(Loc, Dir.Rotation(), P))
		{
			Proj->Launch(Me, Target, ItemId, Row.Damage, Row.ProjectileSpeed + Own, Row.Range, Turn, Fuse, bMissile);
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
	AActor* Target = Row.RequiresLockOn ? FindLockTarget(Row.Range) : nullptr;
	const float Turn = Target ? FPGItems::Combat(this, TEXT("MISSILE_TURN_DEG_PER_SEC"), 80.f) : 0.f;
	const float Fuse = FPGItems::Combat(this, bWarhead ? TEXT("WARHEAD_FUSE_M") : TEXT("FLAK_FUSE_M"), bWarhead ? 25.f : 60.f) * 100.f;
	const float Own = Me->GetFlightMovement() ? Me->GetFlightMovement()->GetSpeed() : 0.f;
	const FVector Loc = Me->GetActorLocation() + Me->GetActorForwardVector() * 900.f;
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	if (AFPGProjectile* Proj = GetWorld()->SpawnActor<AFPGProjectile>(Loc, Me->GetActorRotation(), P))
	{
		Proj->Launch(Me, Target, ItemId, Row.Damage, Row.ProjectileSpeed + Own, Row.Range, Turn, Fuse, /*bMissileLook=*/true);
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
					FString::Printf(TEXT("%s ⚡ %s 봉인 %.0f초"), *UFPGMatchStats::NameOf(Me), *UFPGMatchStats::NameOf(E), Row.Duration));
			}
		}
	}
	AFPGFx::Burst(GetWorld(), Me->GetActorLocation(), Row.Radius * 2.f, FLinearColor(0.55f, 0.35f, 1.f, 0.35f), 0.8f);
}

void UFPGLoadoutComponent::LaunchDrones(FName ItemId, const FFPGItemRow& Row)
{
	AFPGAircraftPawn* Me = GetPawn();
	if (!Me || !GetWorld()) { return; }
	AActor* Target = FindLockTarget(Row.Range);
	if (!Target)
	{
		// 락온이 없으면 사거리 안 가장 가까운 적
		float Best = Row.Range;
		for (AFPGAircraftPawn* E : GetEnemies())
		{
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
	for (int32 i = 0; i < 3; ++i)
	{
		AFPGFx::Flash(GetWorld(), Me->GetActorLocation() - Me->GetActorForwardVector() * (1500.f + 900.f * i) + FMath::VRand() * 500.f,
			700.f, FPGItemVisuals::Hex(TEXT("FFB35C")) * 14.f, 1.2f);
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

	// 락온 대상 (선택 슬롯이 유도 무기일 때) — 상대에게 W1 경고
	LockTarget.Reset();
	if (Slots.IsValidIndex(Selected) && !Slots[Selected].IsEmpty())
	{
		if (const FFPGItemRow* Row = RowOf(Slots[Selected].ItemId))
		{
			const EFPGItemEffect E = FPGItems::EffectOf(*Row);
			if ((E == EFPGItemEffect::Projectile && Row->RequiresLockOn) || E == EFPGItemEffect::Drones)
			{
				if (AFPGAircraftPawn* L = FindLockTarget(Row->Range))
				{
					LockTarget = L;
					if (UFPGLoadoutComponent* LL = L->GetLoadout()) { LL->Warn(EFPGWarn::Lock, 0.25f); }
				}
			}
		}
	}

	if (!Me->HasAuthority()) { return; }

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
