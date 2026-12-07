#include "Core/Services/FPGProgression.h"

#include "Core/Services/FPGDataRegistry.h"

FFPGRewardTable FFPGRewardTable::FromRegistry(const UFPGDataRegistry* Registry)
{
	FFPGRewardTable T;
	if (!Registry) { return T; }
	auto I = [Registry](const TCHAR* Key, int32 Fallback)
	{
		return FMath::RoundToInt(Registry->GetProgressionValue(FName(Key), static_cast<float>(Fallback)));
	};
	T.XpMatchComplete = I(TEXT("XP_MATCH_COMPLETE"), T.XpMatchComplete);
	T.XpWin           = I(TEXT("XP_WIN"), T.XpWin);
	T.XpPerKill       = I(TEXT("XP_PER_KILL"), T.XpPerKill);
	T.XpPerKmSingle   = Registry->GetProgressionValue(TEXT("XP_PER_KM_SINGLE"), T.XpPerKmSingle);
	T.XpNewRecord     = I(TEXT("XP_NEW_RECORD"), T.XpNewRecord);
	T.XpDailyFirstWin = I(TEXT("XP_DAILY_FIRST_WIN"), T.XpDailyFirstWin);
	T.SkyCoinMatchMin = I(TEXT("SKYCOIN_MATCH_MIN"), T.SkyCoinMatchMin);
	T.SkyCoinMatchMax = I(TEXT("SKYCOIN_MATCH_MAX"), T.SkyCoinMatchMax);
	return T;
}

namespace FPGProgression
{
	FFPGMatchRewards ComputeRewards(const FFPGRewardTable& Table, const FFPGRewardInput& In)
	{
		FFPGMatchRewards R;
		if (!In.bCompleted) { return R; }

		auto Add = [&R](const TCHAR* Id, int32 Xp) { if (Xp > 0) { R.XpLines.Emplace(FName(Id), Xp); R.TotalXp += Xp; } };

		const bool bWin = In.Rank == 1 && In.NumPlayers > 1;
		// docs/07 §7.4 — 경기 완료 XP 는 "멀티" 기준. 봇전도 한 판으로 칩니다 (순위가 있는 경기).
		if (In.Rank > 0) { Add(TEXT("COMPLETE"), Table.XpMatchComplete); }
		if (bWin) { Add(TEXT("WIN"), Table.XpWin); }
		Add(TEXT("KILLS"), FMath::Max(0, In.Kills) * Table.XpPerKill);
		Add(TEXT("DISTANCE"), FMath::FloorToInt(FMath::Max(0.f, In.DistanceKm) * Table.XpPerKmSingle));
		if (In.bNewRecord) { Add(TEXT("RECORD"), Table.XpNewRecord); }
		if (bWin && In.bFirstWinToday) { Add(TEXT("DAILY_WIN"), Table.XpDailyFirstWin); }

		// docs/07 §7.5 — 경기 완료 50~150 (순위 비례). 1위 = 최대, 꼴찌 = 최소.
		if (In.Rank > 0)
		{
			const int32 N = FMath::Max(1, In.NumPlayers);
			const float Alpha = N > 1 ? static_cast<float>(N - FMath::Clamp(In.Rank, 1, N)) / static_cast<float>(N - 1) : 1.f;
			R.SkyCoin = FMath::RoundToInt(FMath::Lerp(static_cast<float>(Table.SkyCoinMatchMin), static_cast<float>(Table.SkyCoinMatchMax), Alpha));
		}
		// 시나리오 첫 클리어 보너스 (D-42) — 값은 DT_Scenario
		Add(TEXT("MISSION"), In.BonusXp);
		R.SkyCoin += FMath::Max(0, In.BonusSkyCoin);
		return R;
	}

	int32 LevelForXp(const TArray<int64>& Curve, int64 Xp)
	{
		int32 Level = 1;
		for (int32 i = 1; i < Curve.Num(); ++i)
		{
			if (Xp >= Curve[i]) { Level = i + 1; } else { break; }
		}
		return Level;
	}

	float LevelProgress(const TArray<int64>& Curve, int64 Xp, int64& OutInto, int64& OutNeed)
	{
		const int32 Level = LevelForXp(Curve, Xp);
		if (Curve.Num() == 0 || Level >= Curve.Num())
		{
			OutInto = 0;
			OutNeed = 0;
			return 1.f;
		}
		const int64 Start = Curve[Level - 1];
		const int64 Next = Curve[Level];
		OutInto = Xp - Start;
		OutNeed = FMath::Max<int64>(1, Next - Start);
		return FMath::Clamp(static_cast<float>(OutInto) / static_cast<float>(OutNeed), 0.f, 1.f);
	}

	void ApplyLevels(const TArray<int64>& Curve, FFPGMatchRewards& InOut)
	{
		InOut.LevelBefore = LevelForXp(Curve, InOut.XpBefore);
		InOut.LevelAfter = LevelForXp(Curve, InOut.XpAfter);
	}
}
