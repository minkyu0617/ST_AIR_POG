// FPG — 아이템 규칙 테스트 (docs/06 §6.4·§6.9).
//
//   Effect   DT_Item 의 모든 행이 효과 종류에 연결되는가 (EffectClass 이름 오타 방지)
//   BoxRoll  랜덤박스 추첨이 기총·레이스 전용을 전투에서 내지 않고, 등급 비율이 DT_ItemDropRate 와 맞는가
//   Shop     무기점 진열이 등급별 하나씩, 가격 있는 것만인가

#include "Misc/AutomationTest.h"
#include "Gameplay/FPGItemRules.h"
#include "Core/Services/FPGDataRegistry.h"

#include "Engine/GameInstance.h"
#include "Math/RandomStream.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	UFPGDataRegistry* LoadRegistry(FAutomationTestBase& Test)
	{
		// GameInstance 서브시스템이라 Outer 가 GameInstance 여야 합니다 (FPGDataRegistryTest 와 같은 방식).
		UGameInstance* GI = NewObject<UGameInstance>(GetTransientPackage());
		UFPGDataRegistry* Reg = NewObject<UFPGDataRegistry>(GI);
		TArray<FString> Problems;
		Reg->LoadFromDirectory(UFPGDataRegistry::GetDefaultDataDirectory(), Problems);
		for (const FString& P : Problems) { Test.AddError(P); }
		return Reg;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFPGItemRulesEffectTest, "FPG.Gameplay.ItemRules.Effect",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FFPGItemRulesEffectTest::RunTest(const FString&)
{
	UFPGDataRegistry* Reg = LoadRegistry(*this);
	const TArray<FName> Ids = Reg->GetItemIds();
	TestTrue(TEXT("DT_Item 행이 있어야 합니다"), Ids.Num() > 0);
	for (const FName& Id : Ids)
	{
		const FFPGItemRow* Row = Reg->FindItem(Id);
		if (!TestNotNull(*Id.ToString(), Row)) { continue; }
		TestNotEqual(*FString::Printf(TEXT("%s 효과 종류 (EffectClass=%s)"), *Id.ToString(), *Row->EffectClass.ToString()),
			FPGItems::EffectOf(*Row), EFPGItemEffect::None);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFPGItemRulesBoxRollTest, "FPG.Gameplay.ItemRules.BoxRoll",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FFPGItemRulesBoxRollTest::RunTest(const FString&)
{
	UFPGDataRegistry* Reg = LoadRegistry(*this);
	const FFPGItemDropRateRow* Rate = Reg->FindDropRate(TEXT("DEFAULT"));
	if (!TestNotNull(TEXT("DT_ItemDropRate DEFAULT"), Rate)) { return false; }

	FRandomStream Stream(42);
	int32 ByGrade[4] = { 0, 0, 0, 0 };
	constexpr int32 N = 4000;
	for (int32 i = 0; i < N; ++i)
	{
		const FName Id = FPGItems::RollBoxItem(*Reg, TEXT("DEFAULT"), /*bRace=*/false, Stream);
		const FFPGItemRow* Row = Reg->FindItem(Id);
		if (!TestNotNull(TEXT("추첨 결과가 DT_Item 에 있어야 합니다"), Row)) { return false; }
		TestNotEqual(TEXT("기본 기총은 랜덤박스에서 나오지 않음"), Row->Category, EItemCategory::Gun);
		TestTrue(TEXT("전투에서 레이스 전용 아이템이 나오지 않음"), FPGItems::IsAllowedInMode(*Row, false));
		ByGrade[static_cast<int32>(Row->Grade)]++;
	}
	const float Expected[4] = { Rate->Common, Rate->Rare, Rate->Epic, Rate->Legendary };
	for (int32 G = 0; G < 4; ++G)
	{
		const float Pct = 100.f * ByGrade[G] / N;
		// 4,000 회에서 표본 오차는 ±2%p 안쪽 — 3%p 를 넘으면 추첨이 표와 어긋난 것
		TestTrue(*FString::Printf(TEXT("등급 %d 비율 %.1f%% ≈ 표 %.0f%%"), G, Pct, Expected[G]), FMath::Abs(Pct - Expected[G]) <= 3.f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFPGItemRulesShopTest, "FPG.Gameplay.ItemRules.Shop",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FFPGItemRulesShopTest::RunTest(const FString&)
{
	UFPGDataRegistry* Reg = LoadRegistry(*this);
	FRandomStream Stream(7);
	const TArray<FName> Offers = FPGItems::ShopOffers(*Reg, /*bRace=*/false, Stream);
	TestEqual(TEXT("무기점 진열 4종 (등급별 하나)"), Offers.Num(), 4);
	for (int32 i = 0; i < Offers.Num(); ++i)
	{
		const FFPGItemRow* Row = Reg->FindItem(Offers[i]);
		if (!TestNotNull(*Offers[i].ToString(), Row)) { continue; }
		TestEqual(*FString::Printf(TEXT("%s 등급 순서"), *Offers[i].ToString()), static_cast<int32>(Row->Grade), i);
		TestTrue(*FString::Printf(TEXT("%s 가격 있음"), *Offers[i].ToString()), Row->ShopPrice > 0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFPGAircraftDataTest, "FPG.Gameplay.Aircraft.Data",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FFPGAircraftDataTest::RunTest(const FString&)
{
	// 07 §7.8 — 등급 3종 · 알려진 특수 성능만 · 마켓 가격 · 슬롯 최대 3 · 프리미엄도 스탯 합 100 (P8)
	UFPGDataRegistry* Reg = LoadRegistry(*this);
	const TSet<FName> KnownPerks = { TEXT("STEALTH"), TEXT("SLOT_PLUS"), TEXT("GUIDED_ROCKETS"), TEXT("MISSILE_PLUS"), TEXT("FLARE_PLUS"), TEXT("GUN_PLUS"), TEXT("DRONE_CARRIER") };
	int32 Premium = 0;
	for (const FName& Id : Reg->GetAircraftIds())
	{
		const FFPGAircraftRow* R = Reg->FindAircraft(Id);
		if (!TestNotNull(*Id.ToString(), R)) { continue; }
		TestTrue(*FString::Printf(TEXT("%s 등급 %s"), *Id.ToString(), *R->Tier.ToString()),
			R->Tier == TEXT("Base") || R->Tier == TEXT("Upper") || R->Tier == TEXT("Premium"));
		TestTrue(*FString::Printf(TEXT("%s 마켓 가격 > 0"), *Id.ToString()), R->MarketPrice > 0);
		TestTrue(*FString::Printf(TEXT("%s 아이템 슬롯 ≤ 3"), *Id.ToString()), 2 + R->ExtraItemSlots <= 3);
		TestEqual(*FString::Printf(TEXT("%s 스탯 합 100 (P8)"), *Id.ToString()), R->Speed + R->Accel + R->Turn + R->Durability + R->BoostPower, 100);
		TArray<FString> Perks;
		R->Perks.ParseIntoArray(Perks, TEXT(";"), true);
		for (const FString& P : Perks)
		{
			TestTrue(*FString::Printf(TEXT("%s 특수 성능 %s 이 알려진 값"), *Id.ToString(), *P), KnownPerks.Contains(FName(*P)));
		}
		if (R->Tier == TEXT("Premium"))
		{
			++Premium;
			TestTrue(*FString::Printf(TEXT("%s 프리미엄은 특수 성능이 있어야 함"), *Id.ToString()), Perks.Num() > 0);
		}
	}
	TestEqual(TEXT("프리미엄 3종"), Premium, 3);
	return true;
}

#endif
