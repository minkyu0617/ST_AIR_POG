#include "Gameplay/FPGScenario.h"

#include "Core/Services/FPGDataRegistry.h"
#include "Math/RandomStream.h"

#define LOCTEXT_NAMESPACE "FPGScenario"

namespace FPGScenario
{
	EFPGScenarioObjective ParseObjective(FName Name)
	{
		if (Name == TEXT("Destroy")) { return EFPGScenarioObjective::Destroy; }
		if (Name == TEXT("Survive")) { return EFPGScenarioObjective::Survive; }
		if (Name == TEXT("Boss"))    { return EFPGScenarioObjective::Boss; }
		if (Name == TEXT("Reach"))   { return EFPGScenarioObjective::Reach; }
		if (Name == TEXT("Defend"))  { return EFPGScenarioObjective::Defend; }
		return EFPGScenarioObjective::Invalid;
	}

	FText ObjectiveName(EFPGScenarioObjective Objective)
	{
		switch (Objective)
		{
		case EFPGScenarioObjective::Destroy: return LOCTEXT("ObjDestroy", "섬멸");
		case EFPGScenarioObjective::Survive: return LOCTEXT("ObjSurvive", "생존");
		case EFPGScenarioObjective::Boss:    return LOCTEXT("ObjBoss", "에이스");
		case EFPGScenarioObjective::Reach:   return LOCTEXT("ObjReach", "돌파");
		case EFPGScenarioObjective::Defend:  return LOCTEXT("ObjDefend", "방어");
		default:                             return LOCTEXT("ObjUnknown", "?");
		}
	}

	TArray<int32> ParseWaves(const FString& Waves)
	{
		TArray<FString> Parts;
		Waves.ParseIntoArray(Parts, TEXT(";"), /*InCullEmpty=*/false);
		TArray<int32> Out;
		for (const FString& P : Parts) { Out.Add(FMath::Max(0, FCString::Atoi(*P.TrimStartAndEnd()))); }
		if (Out.Num() == 0) { Out.Add(0); }
		return Out;
	}

	TArray<FName> ParseIdList(const FString& List)
	{
		TArray<FString> Parts;
		List.ParseIntoArray(Parts, TEXT(";"), /*InCullEmpty=*/true);
		TArray<FName> Out;
		for (const FString& P : Parts)
		{
			const FString T = P.TrimStartAndEnd();
			if (!T.IsEmpty()) { Out.Add(FName(*T)); }
		}
		return Out;
	}

	bool IsUnlocked(const TArray<FName>& Ordered, const TSet<FName>& Cleared, FName MissionId)
	{
		const int32 Index = Ordered.IndexOfByKey(MissionId);
		if (Index == INDEX_NONE) { return false; }
		return Index == 0 || Cleared.Contains(MissionId) || Cleared.Contains(Ordered[Index - 1]);
	}

	FName NextMission(const TArray<FName>& Ordered, FName MissionId)
	{
		const int32 Index = Ordered.IndexOfByKey(MissionId);
		return (Index != INDEX_NONE && Ordered.IsValidIndex(Index + 1)) ? Ordered[Index + 1] : NAME_None;
	}

	TArray<FVector> RingPath(const FVector& From, const FVector& To, int32 Count, double Sway, double Alt, int32 Seed, bool bEndAtTarget)
	{
		TArray<FVector> Out;
		if (Count <= 0) { return Out; }
		FRandomStream Rng(Seed);
		FVector Dir = (To - From).GetSafeNormal2D();
		if (Dir.IsNearlyZero()) { Dir = FVector::ForwardVector; }
		const FVector Right = FVector::CrossProduct(FVector::UpVector, Dir).GetSafeNormal();
		for (int32 i = 0; i < Count; ++i)
		{
			const bool bLast = i == Count - 1;
			if (bLast && bEndAtTarget) { Out.Add(To); break; }
			// 마지막 링(목표가 아닐 때)은 도착점 바로 앞 — 1/(N+1) 간격으로 나눕니다
			const double T = bEndAtTarget ? double(i + 1) / double(Count) : double(i + 1) / double(Count + 1);
			FVector P = FMath::Lerp(From, To, T);
			// 좌우로 번갈아 흔들되 크기는 무작위 (같은 쪽으로만 쏠리지 않게)
			const double Side = (i % 2 == 0 ? 1.0 : -1.0) * Rng.FRandRange(0.35f, 1.f) * Sway;
			P += Right * Side;
			P.Z = Alt * Rng.FRandRange(0.7f, 1.3f);
			Out.Add(P);
		}
		return Out;
	}

	FString FormatLine(const FString& Text, const FString& PlayerCallsign)
	{
		return Text.Replace(TEXT("{PLAYER}"), PlayerCallsign.IsEmpty() ? TEXT("HAWK 1") : *PlayerCallsign);
	}

	FFactions ResolveFactions(const UFPGDataRegistry& Reg, FName Chosen)
	{
		FFactions F;
		const TArray<FName> Ids = Reg.GetScenarioFactionIds();
		const FName AllyId = Ids.Contains(Chosen) ? Chosen : (Ids.Num() ? Ids[0] : NAME_None);
		F.Ally = Reg.FindScenarioFaction(AllyId);
		for (const FName& Id : Ids)
		{
			if (Id != AllyId) { F.Rival = Reg.FindScenarioFaction(Id); break; }
		}
		return F;
	}

	FString ApplyFactions(const FString& Text, const FFactions& F)
	{
		if (!Text.Contains(TEXT("{"))) { return Text; }
		FString Out = Text;
		auto Put = [&Out](const TCHAR* Prefix, const FFPGScenarioFactionRow* Row)
		{
			if (!Row) { return; }
			// 긴 토큰부터 — {ALLY_CS} 를 {ALLY} 로 잘못 바꾸지 않게
			Out.ReplaceInline(*FString::Printf(TEXT("{%s_NATION}"), Prefix), *Row->Nation, ESearchCase::CaseSensitive);
			Out.ReplaceInline(*FString::Printf(TEXT("{%s_BIRD}"), Prefix), *Row->Bird, ESearchCase::CaseSensitive);
			Out.ReplaceInline(*FString::Printf(TEXT("{%s_CS}"), Prefix), *Row->Callsign, ESearchCase::CaseSensitive);
			Out.ReplaceInline(*FString::Printf(TEXT("{%s}"), Prefix), *Row->Unit, ESearchCase::CaseSensitive);
		};
		Put(TEXT("ALLY"), F.Ally);
		Put(TEXT("RIVAL"), F.Rival);
		return Out;
	}

	FName CastSquadron(const FFPGScenarioCastRow& Cast, const FFactions& F)
	{
		if (Cast.Faction == TEXT("ALLY") && F.Ally)   { return F.Ally->Squadron; }
		if (Cast.Faction == TEXT("RIVAL") && F.Rival) { return F.Rival->Squadron; }
		return Cast.Squadron;
	}

	bool IsKnownTrigger(FName Trigger)
	{
		static const FName Known[] = {
			TEXT("Briefing"), TEXT("Intro"), TEXT("Start"), TEXT("Wave2"), TEXT("Wave3"), TEXT("Boss"),
			TEXT("Half"), TEXT("Danger"), TEXT("Ally"), TEXT("Win"), TEXT("Lose"), TEXT("Outro") };
		for (const FName& K : Known) { if (K == Trigger) { return true; } }
		return false;
	}

	bool Validate(const UFPGDataRegistry& Reg, const TSet<FName>& KnownMaps, TArray<FString>& OutErrors)
	{
		const int32 Before = OutErrors.Num();
		const TArray<FName> Ids = Reg.GetScenarioIds();
		auto Err = [&OutErrors](const FString& S) { OutErrors.Add(TEXT("시나리오 — ") + S); };
		auto CheckCast = [&](FName Mission, FName Cast, const TCHAR* Col)
		{
			if (!Reg.FindScenarioCast(Cast)) { Err(FString::Printf(TEXT("%s %s 의 %s 가 DT_ScenarioCast 에 없음"), *Mission.ToString(), Col, *Cast.ToString())); }
		};
		auto CheckAircraft = [&](FName Mission, FName Air, const TCHAR* Col)
		{
			if (!Reg.FindAircraft(Air)) { Err(FString::Printf(TEXT("%s %s 의 %s 가 DT_Aircraft 에 없음"), *Mission.ToString(), Col, *Air.ToString())); }
		};

		TSet<FIntPoint> Seen;
		for (const FName& Id : Ids)
		{
			const FFPGScenarioRow* R = Reg.FindScenario(Id);
			if (!R) { continue; }
			const FIntPoint Key(R->Act, R->Order);
			if (Seen.Contains(Key)) { Err(FString::Printf(TEXT("%s 막 %d 순서 %d 가 겹침"), *Id.ToString(), R->Act, R->Order)); }
			Seen.Add(Key);

			const EFPGScenarioObjective Obj = ParseObjective(R->Objective);
			if (Obj == EFPGScenarioObjective::Invalid) { Err(FString::Printf(TEXT("%s Objective '%s' 모름"), *Id.ToString(), *R->Objective.ToString())); }
			if (KnownMaps.Num() > 0 && !KnownMaps.Contains(R->MapId)) { Err(FString::Printf(TEXT("%s MapId %s 가 DT_MapLayout 에 없음"), *Id.ToString(), *R->MapId.ToString())); }
			if (R->Lives < 1) { Err(FString::Printf(TEXT("%s Lives %d"), *Id.ToString(), R->Lives)); }
			if (R->AllyTeam == R->EnemyTeam) { Err(FString::Printf(TEXT("%s 아군·적 팀이 같음"), *Id.ToString())); }
			if (R->EnemyHpPct <= 0.f) { Err(FString::Printf(TEXT("%s EnemyHpPct %.0f"), *Id.ToString(), R->EnemyHpPct)); }

			const bool bTimed = Obj == EFPGScenarioObjective::Survive || Obj == EFPGScenarioObjective::Defend;
			if (bTimed && R->SurviveSec <= 0.f) { Err(FString::Printf(TEXT("%s 생존·방어인데 SurviveSec 없음"), *Id.ToString())); }
			if (!bTimed && R->TimeLimitSec <= 0.f) { Err(FString::Printf(TEXT("%s 시간 제한 없음 (끝나지 않는 미션)"), *Id.ToString())); }
			if (Obj == EFPGScenarioObjective::Reach && R->RingCount < 1) { Err(FString::Printf(TEXT("%s 돌파인데 RingCount 없음"), *Id.ToString())); }
			if (Obj == EFPGScenarioObjective::Defend && R->DefendHP <= 0.f) { Err(FString::Printf(TEXT("%s 방어인데 DefendHP 없음"), *Id.ToString())); }

			const TArray<int32> Waves = ParseWaves(R->Waves);
			int32 Total = 0;
			for (int32 N : Waves) { Total += N; }
			if (Obj == EFPGScenarioObjective::Boss)
			{
				CheckCast(Id, R->BossCast, TEXT("BossCast"));
				if (R->BossWave < 1 || R->BossWave > Waves.Num()) { Err(FString::Printf(TEXT("%s BossWave %d 가 파상 수 %d 밖"), *Id.ToString(), R->BossWave, Waves.Num())); }
				if (!R->BossAircraft.IsNone()) { CheckAircraft(Id, R->BossAircraft, TEXT("BossAircraft")); }
			}
			else if ((Obj == EFPGScenarioObjective::Destroy || Obj == EFPGScenarioObjective::Survive || Obj == EFPGScenarioObjective::Defend) && Total <= 0)
			{
				Err(FString::Printf(TEXT("%s 적이 0기"), *Id.ToString()));
			}

			for (const FName& C : ParseIdList(R->Wingmen)) { CheckCast(Id, C, TEXT("Wingmen")); }
			for (const FName& C : ParseIdList(R->EnemyCast)) { CheckCast(Id, C, TEXT("EnemyCast")); }
			const TArray<FName> Air = ParseIdList(R->EnemyAircraft);
			if (Air.Num() == 0 && Total > 0) { Err(FString::Printf(TEXT("%s EnemyAircraft 없음"), *Id.ToString())); }
			for (const FName& A : Air) { CheckAircraft(Id, A, TEXT("EnemyAircraft")); }
			if (!R->EnemyPaint.IsNone() && !Reg.FindPaint(R->EnemyPaint)) { Err(FString::Printf(TEXT("%s EnemyPaint %s 없음"), *Id.ToString(), *R->EnemyPaint.ToString())); }
			if (!R->EnemyName.IsEmpty() && !FCString::IsPureAnsi(*R->EnemyName)) { Err(FString::Printf(TEXT("%s EnemyName 은 ASCII (이름표 폰트)"), *Id.ToString())); }
			if (R->FirstClearXp < 0 || R->FirstClearCoin < 0) { Err(FString::Printf(TEXT("%s 첫 클리어 보상 음수"), *Id.ToString())); }
			if (Reg.GetScenarioLines(Id, TEXT("Briefing")).Num() == 0) { Err(FString::Printf(TEXT("%s 브리핑 대사 없음"), *Id.ToString())); }
		}

		const TArray<FName> Factions = Reg.GetScenarioFactionIds();
		if (Factions.Num() != 2) { Err(FString::Printf(TEXT("DT_ScenarioFaction 은 2행(우리·라이벌)이어야 함 — %d행"), Factions.Num())); }
		for (const FName& Fid : Factions)
		{
			const FFPGScenarioFactionRow* Fr = Reg.FindScenarioFaction(Fid);
			if (!Fr) { continue; }
			if (!Reg.FindSquadronPreset(Fr->Squadron)) { Err(FString::Printf(TEXT("부대 %s Squadron %s 가 DT_Squadron 에 없음"), *Fid.ToString(), *Fr->Squadron.ToString())); }
			if (!FCString::IsPureAnsi(*Fr->Unit) || !FCString::IsPureAnsi(*Fr->Callsign)) { Err(FString::Printf(TEXT("부대 %s Unit·Callsign 은 ASCII (이름표 폰트)"), *Fid.ToString())); }
		}

		for (const FFPGScenarioLineRow* L : Reg.GetScenarioLines(NAME_None, NAME_None))
		{
			if (!Reg.FindScenario(L->MissionId)) { Err(FString::Printf(TEXT("대사의 MissionId %s 없음"), *L->MissionId.ToString())); }
			if (!IsKnownTrigger(L->Trigger)) { Err(FString::Printf(TEXT("대사 Trigger '%s' 모름 (%s)"), *L->Trigger.ToString(), *L->MissionId.ToString())); }
			if (!Reg.FindScenarioCast(L->Speaker)) { Err(FString::Printf(TEXT("대사 화자 %s 없음 (%s)"), *L->Speaker.ToString(), *L->MissionId.ToString())); }
			if (L->Text.IsEmpty()) { Err(FString::Printf(TEXT("빈 대사 (%s)"), *L->MissionId.ToString())); }
		}
		return OutErrors.Num() == Before;
	}
}

#undef LOCTEXT_NAMESPACE
