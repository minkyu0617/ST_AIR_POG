#include "Gameplay/FPGTeamBattle.h"

#include "Core/Services/FPGDataRegistry.h"
#include "Core/Types/FPGDataRowTypes.h"

namespace FPGTeamBattle
{
	// ── 경기 진행 ──────────────────────────────────────────

	void FSeries::Record(int32 Winner)
	{
		++RoundsPlayed;
		if (Winner >= 0 && Winner < NumTeams) { ++Wins[Winner]; }
		else { ++Draws; }
	}

	bool FSeries::IsOver() const
	{
		if (Wins[0] >= RoundsToWin || Wins[1] >= RoundsToWin) { return true; }
		// 무승부는 다시 하므로 Wins 합은 MaxRounds 를 넘지 않습니다. 무승부만 계속 나면 안전장치로 끝냅니다.
		return RoundsPlayed >= MaxRounds + ExtraDrawRounds;
	}

	int32 FSeries::GetWinner() const
	{
		if (!IsOver()) { return -1; }
		if (Wins[0] == Wins[1]) { return -1; }
		return Wins[0] > Wins[1] ? 0 : 1;
	}

	FRoundResult DecideElimination(int32 AliveRed, int32 AliveBlue)
	{
		FRoundResult R;
		if (AliveRed > 0 && AliveBlue > 0) { return R; }
		R.How = ERoundEnd::Elimination;
		R.Winner = (AliveRed == 0 && AliveBlue == 0) ? -1 : (AliveRed > 0 ? 0 : 1);
		return R;
	}

	FRoundResult DecideTimeUp(int32 AliveRed, int32 AliveBlue)
	{
		FRoundResult R;
		R.How = ERoundEnd::TimeUp;
		if (AliveRed != AliveBlue) { R.Winner = AliveRed > AliveBlue ? 0 : 1; }
		else { R.Winner = -1; }
		return R;
	}

	bool IsInsideBase(const FVector& Location, const FVector& BaseCenter, double Radius, double HalfHeight)
	{
		return FVector::DistSquared2D(Location, BaseCenter) <= Radius * Radius
			&& FMath::Abs(Location.Z - BaseCenter.Z) <= HalfHeight;
	}

	// ── 아이템 ────────────────────────────────────────────

	bool IsSelectableItem(const FFPGItemRow& Row)
	{
		return Row.Category != EItemCategory::Gun && Row.Category != EItemCategory::RaceOnly && Row.Category != EItemCategory::Role
			&& (Row.ModeMask == EModeMask::All || Row.ModeMask == EModeMask::BattleOnly);
	}

	TArray<FName> SelectableItems(const UFPGDataRegistry& Reg)
	{
		TArray<FName> Out;
		for (const FName& Id : Reg.GetItemIds())
		{
			if (const FFPGItemRow* Row = Reg.FindItem(Id); Row && IsSelectableItem(*Row)) { Out.Add(Id); }
		}
		return Out;
	}

	bool IsValidItemSet(const UFPGDataRegistry& Reg, const TArray<FName>& Items, int32 Count)
	{
		if (Items.Num() != Count) { return false; }
		TSet<FName> Seen;
		for (const FName& Id : Items)
		{
			const FFPGItemRow* Row = Reg.FindItem(Id);
			if (!Row || !IsSelectableItem(*Row) || Seen.Contains(Id)) { return false; }
			Seen.Add(Id);
		}
		return true;
	}

	TArray<FName> DefaultItems(const UFPGDataRegistry& Reg, int32 Count)
	{
		// 처음 보는 사람도 바로 쓸 수 있는 조합 — 유도 미사일 + 플레어. 데이터에 없으면 목록 앞에서부터.
		TArray<FName> Out;
		for (const TCHAR* Id : { TEXT("ITEM_GUIDED_MISSILE"), TEXT("ITEM_FLARE") })
		{
			if (Out.Num() >= Count) { break; }
			if (const FFPGItemRow* Row = Reg.FindItem(Id); Row && IsSelectableItem(*Row)) { Out.Add(Id); }
		}
		for (const FName& Id : SelectableItems(Reg))
		{
			if (Out.Num() >= Count) { break; }
			Out.AddUnique(Id);
		}
		return Out;
	}

	// ── 스탯 ──────────────────────────────────────────────

	float FPlayerStats::MvpScore() const
	{
		// 표시 규칙(잠정, D-37) — 처치·거점·도움 중심, 딜은 100 당 1점.
		return Kills * 3.f + Captures * 4.f + Assists * 1.5f + DefenseKills * 1.f + Damage / 100.f + Evades * 0.5f + Blocked / 200.f;
	}

	float DefenseScore(const FPlayerStats& S)
	{
		return S.Blocked + S.DefenseKills * 100.f;
	}

	float StatValue(const FPlayerStats& S, EStat Stat)
	{
		switch (Stat)
		{
		case EStat::Distance: return S.DistanceM;
		case EStat::Damage:   return S.Damage;
		case EStat::Evades:   return float(S.Evades);
		case EStat::Defense:  return DefenseScore(S);
		case EStat::Assists:  return float(S.Assists);
		case EStat::Kills:    return float(S.Kills);
		default:              return 0.f;
		}
	}

	// ── 5×7 점 글꼴 (승리 폭죽) ─────────────────────────────

	namespace
	{
		/** 위에서 아래로 7줄, 각 줄 5비트 (왼쪽 = 0x10). */
		bool Glyph(TCHAR C, uint8 (&Rows)[7])
		{
			struct FG { TCHAR C; uint8 R[7]; };
			static const FG Font[] = {
				{ 'A', { 0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11 } },
				{ 'C', { 0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E } },
				{ 'E', { 0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F } },
				{ 'I', { 0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E } },
				{ 'O', { 0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E } },
				{ 'R', { 0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11 } },
				{ 'T', { 0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04 } },
				{ 'V', { 0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04 } },
				{ 'W', { 0x11, 0x11, 0x11, 0x15, 0x15, 0x15, 0x0A } },
				{ 'Y', { 0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04 } },
				{ '!', { 0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x04 } },
			};
			const TCHAR U = FChar::ToUpper(C);
			for (const FG& G : Font)
			{
				if (G.C == U) { FMemory::Memcpy(Rows, G.R, sizeof(Rows)); return true; }
			}
			return false;
		}
	}

	TArray<FIntPoint> DotText(const FString& Text, int32& OutWidth)
	{
		TArray<FIntPoint> Dots;
		int32 X = 0;
		for (int32 i = 0; i < Text.Len(); ++i)
		{
			uint8 Rows[7];
			if (Glyph(Text[i], Rows))
			{
				for (int32 Y = 0; Y < 7; ++Y)
				{
					for (int32 B = 0; B < 5; ++B)
					{
						if (Rows[Y] & (0x10 >> B)) { Dots.Add(FIntPoint(X + B, Y)); }
					}
				}
			}
			X += 6;   // 5칸 + 1칸 띄움 (모르는 글자·공백도 한 칸)
		}
		OutWidth = FMath::Max(0, X - 1);
		return Dots;
	}

	bool CanTeamDetect(const FDetectTarget& Target, const TArray<FDetectObserver>& Observers, const FVector& ObserverBase)
	{
		if (Target.Stealth >= 2) { return false; }
		if (Target.Stealth == 1 && Target.RevealNearEnemyBaseCm > 0.f
			&& FVector::DistSquared(Target.Location, ObserverBase) <= FMath::Square(double(Target.RevealNearEnemyBaseCm))) { return true; }
		for (const FDetectObserver& O : Observers)
		{
			if (Target.Stealth == 1 && !O.bSeesPartialStealth) { continue; }
			if (FVector::DistSquared(O.Location, Target.Location) <= FMath::Square(double(O.RangeCm))) { return true; }
		}
		return false;
	}
}
