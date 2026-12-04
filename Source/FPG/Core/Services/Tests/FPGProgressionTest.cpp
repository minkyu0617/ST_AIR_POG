// FPG — 경기 보상·레벨 계산 테스트 (docs/07 §7.4~7.5).
//   1) 실제 CSV(DT_Progression · DT_LevelCurve)를 읽어 표 값이 문서와 같은지
//   2) 1위·꼴찌·중도 이탈 보상, Sky Coin 순위 비례 (50~150)
//   3) 누적 XP → 레벨 경계값, 만렙 고정

#include "Misc/AutomationTest.h"
#include "Core/Services/FPGDataRegistry.h"
#include "Core/Services/FPGProgression.h"
#include "Engine/GameInstance.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFPGProgressionTest, "FPG.Data.Progression",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FFPGProgressionTest::RunTest(const FString&)
{
	// GameInstance 서브시스템이라 Outer 가 GameInstance 여야 합니다 (FPGDataRegistryTest 와 같은 방식).
	UGameInstance* GI = NewObject<UGameInstance>(GetTransientPackage());
	UFPGDataRegistry* Reg = NewObject<UFPGDataRegistry>(GI);
	TArray<FString> Problems;
	Reg->LoadFromDirectory(UFPGDataRegistry::GetDefaultDataDirectory(), Problems);
	for (const FString& P : Problems) { AddError(P); }

	const FFPGRewardTable Table = FFPGRewardTable::FromRegistry(Reg);
	TestEqual(TEXT("XP_MATCH_COMPLETE"), Table.XpMatchComplete, 100);
	TestEqual(TEXT("XP_WIN"), Table.XpWin, 150);
	TestEqual(TEXT("SKYCOIN_MATCH_MIN"), Table.SkyCoinMatchMin, 50);
	TestEqual(TEXT("SKYCOIN_MATCH_MAX"), Table.SkyCoinMatchMax, 150);

	// 1위, 2킬, 오늘 첫 승리 — 100 + 150 + 50 + 300
	{
		FFPGRewardInput In;
		In.Rank = 1; In.NumPlayers = 4; In.Kills = 2; In.bFirstWinToday = true;
		const FFPGMatchRewards R = FPGProgression::ComputeRewards(Table, In);
		TestEqual(TEXT("1위 XP"), R.TotalXp, 600);
		TestEqual(TEXT("1위 Sky Coin = 최대"), R.SkyCoin, 150);
	}
	// 꼴찌 — 완료 XP 만, 코인 최소
	{
		FFPGRewardInput In;
		In.Rank = 4; In.NumPlayers = 4;
		const FFPGMatchRewards R = FPGProgression::ComputeRewards(Table, In);
		TestEqual(TEXT("꼴찌 XP"), R.TotalXp, 100);
		TestEqual(TEXT("꼴찌 Sky Coin = 최소"), R.SkyCoin, 50);
	}
	// 2위/4 — 50 + 100 × 2/3 = 117
	{
		FFPGRewardInput In;
		In.Rank = 2; In.NumPlayers = 4;
		TestEqual(TEXT("2위 Sky Coin"), FPGProgression::ComputeRewards(Table, In).SkyCoin, 117);
	}
	// 첫 승리 보너스는 승리할 때만
	{
		FFPGRewardInput In;
		In.Rank = 2; In.NumPlayers = 4; In.bFirstWinToday = true;
		TestEqual(TEXT("2위는 일일 첫 승리 없음"), FPGProgression::ComputeRewards(Table, In).TotalXp, 100);
	}
	// 중도 이탈 — 아무것도 없음
	{
		FFPGRewardInput In;
		In.Rank = 1; In.NumPlayers = 4; In.Kills = 5; In.bCompleted = false;
		const FFPGMatchRewards R = FPGProgression::ComputeRewards(Table, In);
		TestEqual(TEXT("이탈 XP"), R.TotalXp, 0);
		TestEqual(TEXT("이탈 코인"), R.SkyCoin, 0);
	}

	// 레벨 곡선 (D-14: L2 = 400, L3 = 900, 30 레벨, 총 88,340)
	const TArray<int64> Curve = Reg->GetLevelCurve();
	TestEqual(TEXT("곡선 30행"), Curve.Num(), 30);
	if (Curve.Num() == 30)
	{
		TestEqual(TEXT("0 XP = L1"), FPGProgression::LevelForXp(Curve, 0), 1);
		TestEqual(TEXT("399 XP = L1"), FPGProgression::LevelForXp(Curve, 399), 1);
		TestEqual(TEXT("400 XP = L2"), FPGProgression::LevelForXp(Curve, 400), 2);
		TestEqual(TEXT("900 XP = L3"), FPGProgression::LevelForXp(Curve, 900), 3);
		TestEqual(TEXT("총 88,340 = L30"), FPGProgression::LevelForXp(Curve, 88340), 30);
		TestEqual(TEXT("만렙 이후도 L30"), FPGProgression::LevelForXp(Curve, 10000000), 30);

		int64 Into = 0, Need = 0;
		const float P = FPGProgression::LevelProgress(Curve, 650, Into, Need);
		TestEqual(TEXT("L2 안 진행 XP"), Into, static_cast<int64>(250));
		TestEqual(TEXT("L2→L3 필요"), Need, static_cast<int64>(500));
		TestTrue(TEXT("진행률 0.5"), FMath::IsNearlyEqual(P, 0.5f));
		TestTrue(TEXT("만렙 진행률 1"), FMath::IsNearlyEqual(FPGProgression::LevelProgress(Curve, 90000, Into, Need), 1.f));
	}
	return true;
}

#endif
