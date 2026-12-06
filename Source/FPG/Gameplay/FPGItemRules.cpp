#include "Gameplay/FPGItemRules.h"

#include "Core/Services/FPGDataRegistry.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Math/RandomStream.h"

namespace FPGItems
{
	const TCHAR* EffectName(EFPGItemEffect Effect)
	{
		switch (Effect)
		{
		case EFPGItemEffect::Gun:        return TEXT("Gun");
		case EFPGItemEffect::Projectile: return TEXT("Projectile");
		case EFPGItemEffect::ChargeBeam: return TEXT("ChargeBeam");
		case EFPGItemEffect::Mine:       return TEXT("Mine");
		case EFPGItemEffect::Emp:        return TEXT("Emp");
		case EFPGItemEffect::Drones:     return TEXT("Drones");
		case EFPGItemEffect::Rail:       return TEXT("Rail");
		case EFPGItemEffect::Flare:      return TEXT("Flare");
		case EFPGItemEffect::Heal:       return TEXT("Heal");
		case EFPGItemEffect::Shield:     return TEXT("Shield");
		case EFPGItemEffect::SpeedBuff:  return TEXT("SpeedBuff");
		case EFPGItemEffect::Smoke:      return TEXT("Smoke");
		case EFPGItemEffect::Rewind:     return TEXT("Rewind");
		case EFPGItemEffect::RankSwap:   return TEXT("RankSwap");
		case EFPGItemEffect::Warhead:    return TEXT("Warhead");
		case EFPGItemEffect::Flak:       return TEXT("Flak");
		default:                         return TEXT("None");
		}
	}

	EFPGItemEffect EffectOf(const FFPGItemRow& Row)
	{
		// /Game/Effects/BP_Projectile.BP_Projectile_C → "BP_Projectile"
		// Replace("_C") 로 지우면 "BP_ChargeBeam" 의 "_C" 까지 사라집니다 — 끝에서만 뗍니다.
		FString Name = Row.EffectClass.GetAssetPath().GetAssetName().ToString();
		Name.RemoveFromEnd(TEXT("_C"));
		static const TPair<const TCHAR*, EFPGItemEffect> Map[] = {
			{ TEXT("BP_HitscanGun"),   EFPGItemEffect::Gun },
			{ TEXT("BP_Projectile"),   EFPGItemEffect::Projectile },
			{ TEXT("BP_ChargeBeam"),   EFPGItemEffect::ChargeBeam },
			{ TEXT("BP_DeployMine"),   EFPGItemEffect::Mine },
			{ TEXT("BP_EmpBurst"),     EFPGItemEffect::Emp },
			{ TEXT("BP_DroneSwarm"),   EFPGItemEffect::Drones },
			{ TEXT("BP_Hitscan"),      EFPGItemEffect::Rail },
			{ TEXT("BP_Flare"),        EFPGItemEffect::Flare },
			{ TEXT("BP_HealOverTime"), EFPGItemEffect::Heal },
			{ TEXT("BP_Invuln"),       EFPGItemEffect::Shield },
			{ TEXT("BP_SpeedBuff"),    EFPGItemEffect::SpeedBuff },
			{ TEXT("BP_SmokeTrail"),   EFPGItemEffect::Smoke },
			{ TEXT("BP_Rewind"),       EFPGItemEffect::Rewind },
			{ TEXT("BP_RankSwap"),     EFPGItemEffect::RankSwap },
			{ TEXT("BP_Warhead"),      EFPGItemEffect::Warhead },
			{ TEXT("BP_FlakMissile"),  EFPGItemEffect::Flak },
		};
		for (const auto& Pair : Map)
		{
			if (Name.Equals(Pair.Key, ESearchCase::IgnoreCase)) { return Pair.Value; }
		}
		return EFPGItemEffect::None;
	}

	bool IsOffensive(EFPGItemEffect Effect)
	{
		switch (Effect)
		{
		case EFPGItemEffect::Gun: case EFPGItemEffect::Projectile: case EFPGItemEffect::ChargeBeam:
		case EFPGItemEffect::Mine: case EFPGItemEffect::Emp: case EFPGItemEffect::Drones: case EFPGItemEffect::Rail:
		case EFPGItemEffect::Warhead: case EFPGItemEffect::Flak:
			return true;
		default:
			return false;
		}
	}

	bool IsAllowedInMode(const FFPGItemRow& Row, bool bRace)
	{
		switch (Row.ModeMask)
		{
		case EModeMask::SpeedOnly:  return bRace;
		case EModeMask::BattleOnly: return !bRace;
		default:                    return true;
		}
	}

	const UFPGDataRegistry* Registry(const UObject* WorldContext)
	{
		const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
		const UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
		return GI ? GI->GetSubsystem<UFPGDataRegistry>() : nullptr;
	}

	float Combat(const UObject* WorldContext, const TCHAR* Key, float Fallback)
	{
		const UFPGDataRegistry* Reg = Registry(WorldContext);
		return Reg ? Reg->GetCombatValue(Key, Fallback) : Fallback;
	}

	float Economy(const UObject* WorldContext, const TCHAR* Key, float Fallback)
	{
		const UFPGDataRegistry* Reg = Registry(WorldContext);
		return Reg ? Reg->GetEconomyValue(Key, Fallback) : Fallback;
	}

	namespace
	{
		TArray<FName> Candidates(const UFPGDataRegistry& Reg, EItemGrade Grade, bool bRace, bool bRequirePrice)
		{
			TArray<FName> Out;
			for (const FName& Id : Reg.GetItemIds())
			{
				const FFPGItemRow* Row = Reg.FindItem(Id);
				if (!Row || Row->Category == EItemCategory::Gun || Row->Category == EItemCategory::Role || Row->Grade != Grade) { continue; }
				if (!IsAllowedInMode(*Row, bRace)) { continue; }
				if (bRequirePrice && Row->ShopPrice <= 0) { continue; }
				if (EffectOf(*Row) == EFPGItemEffect::None) { continue; }
				Out.Add(Id);
			}
			return Out;
		}
	}

	FName RollBoxItem(const UFPGDataRegistry& Reg, FName Context, bool bRace, FRandomStream& Stream)
	{
		const FFPGItemDropRateRow* Rate = Reg.FindDropRate(Context);
		if (!Rate) { Rate = Reg.FindDropRate(TEXT("DEFAULT")); }
		const float W[4] = {
			Rate ? Rate->Common : 50.f, Rate ? Rate->Rare : 33.f, Rate ? Rate->Epic : 14.f, Rate ? Rate->Legendary : 3.f };
		const float Total = W[0] + W[1] + W[2] + W[3];

		float Pick = Stream.FRandRange(0.f, FMath::Max(Total, KINDA_SMALL_NUMBER));
		int32 Grade = 0;
		for (; Grade < 3; ++Grade)
		{
			if (Pick < W[Grade]) { break; }
			Pick -= W[Grade];
		}

		for (int32 G = Grade; G >= 0; --G)
		{
			const TArray<FName> Pool = Candidates(Reg, static_cast<EItemGrade>(G), bRace, /*bRequirePrice=*/false);
			if (Pool.Num() > 0) { return Pool[Stream.RandRange(0, Pool.Num() - 1)]; }
		}
		return NAME_None;
	}

	TArray<FName> ShopOffers(const UFPGDataRegistry& Reg, bool bRace, FRandomStream& Stream)
	{
		TArray<FName> Out;
		for (int32 G = 0; G < 4; ++G)
		{
			const TArray<FName> Pool = Candidates(Reg, static_cast<EItemGrade>(G), bRace, /*bRequirePrice=*/true);
			if (Pool.Num() > 0) { Out.Add(Pool[Stream.RandRange(0, Pool.Num() - 1)]); }
		}
		return Out;
	}
}
