#include "Gameplay/FPGKillTally.h"

#define LOCTEXT_NAMESPACE "FPGKillTally"

namespace FPGKillTally
{
	int32 NextMulti(double LastKillAt, int32 PrevMulti, double Now, float Window)
	{
		if (PrevMulti > 0 && Now - LastKillAt <= double(Window)) { return PrevMulti + 1; }
		return 1;
	}

	int32 ApplyKill(FFPGCombatTally& K, double Now, float MultiWindow)
	{
		K.Kills++;
		K.Streak++;
		K.BestStreak = FMath::Max(K.BestStreak, K.Streak);
		K.Multi = NextMulti(K.LastKillAt, K.Multi, Now, MultiWindow);
		K.BestMulti = FMath::Max(K.BestMulti, K.Multi);
		K.LastKillAt = Now;
		return K.Multi;
	}

	void ApplyDeath(FFPGCombatTally& V)
	{
		V.Deaths++;
		V.Streak = 0;
	}

	TArray<int32> SelectAssisters(const TArray<FHit>& Hits, int32 Victim, int32 Killer, double Now, float Window,
		TFunctionRef<bool(int32, int32)> IsAlly, float MinShare)
	{
		auto InWindow = [&](const FHit& H) { return H.Victim == Victim && H.Time <= Now && Now - H.Time <= double(Window); };
		float Total = 0.f;
		TMap<int32, float> By;
		for (const FHit& H : Hits)
		{
			if (!InWindow(H)) { continue; }
			Total += FMath::Max(H.Amount, 0.f);
			By.FindOrAdd(H.Attacker) += FMath::Max(H.Amount, 0.f);
		}
		TArray<int32> Out;
		for (const FHit& H : Hits)
		{
			if (!InWindow(H) || H.Attacker < 0 || H.Attacker == Victim || H.Attacker == Killer) { continue; }
			if (IsAlly(H.Attacker, Victim)) { continue; }
			if (MinShare > 0.f && Total > 0.f && By.FindRef(H.Attacker) < Total * MinShare) { continue; }
			Out.AddUnique(H.Attacker);
		}
		return Out;
	}

	int32 AnnounceTier(int32 Multi, bool bFirstOfMatch)
	{
		if (Multi >= 2) { return FMath::Min(Multi, 6); }
		return bFirstOfMatch ? 1 : 0;
	}

	FText AnnounceTitle(int32 Tier)
	{
		// "Splash" = 공대공 무전에서 "목표 격추" (실제 브레비티 코드). 5기 격추 = 에이스(전통 칭호).
		switch (Tier)
		{
		case 1: return LOCTEXT("T1", "FIRST SPLASH");
		case 2: return LOCTEXT("T2", "DOUBLE SPLASH");
		case 3: return LOCTEXT("T3", "TRIPLE SPLASH");
		case 4: return LOCTEXT("T4", "QUAD SPLASH");
		case 5: return LOCTEXT("T5", "ACE");
		case 6: return LOCTEXT("T6", "LEGEND");
		default: return FText::GetEmpty();
		}
	}

	FText AnnounceSub(int32 Tier)
	{
		switch (Tier)
		{
		case 1: return LOCTEXT("S1", "선제 격추 · 이 경기 첫 격추");
		case 2: return LOCTEXT("S2", "더블 스플래시 · 2연속 격추");
		case 3: return LOCTEXT("S3", "트리플 스플래시 · 3연속 격추");
		case 4: return LOCTEXT("S4", "쿼드 스플래시 · 4연속 격추");
		case 5: return LOCTEXT("S5", "에이스 · 5연속 격추");
		case 6: return LOCTEXT("S6", "레전드 · 6연속 이상 격추");
		default: return FText::GetEmpty();
		}
	}

	FText BadgeName(int32 BestMulti)
	{
		switch (FMath::Min(BestMulti, 6))
		{
		case 2: return LOCTEXT("B2", "더블");
		case 3: return LOCTEXT("B3", "트리플");
		case 4: return LOCTEXT("B4", "쿼드");
		case 5: return LOCTEXT("B5", "에이스");
		case 6: return LOCTEXT("B6", "레전드");
		default: return FText::GetEmpty();
		}
	}

	float KdaRatio(int32 Kills, int32 Deaths, int32 Assists)
	{
		return float(FMath::Max(Kills, 0) + FMath::Max(Assists, 0)) / float(FMath::Max(Deaths, 1));
	}
}

#undef LOCTEXT_NAMESPACE
