// FPG — 시나리오 모드 테스트 (D-42, docs/19).
//
//   Data     DT_Scenario · DT_ScenarioCast · DT_ScenarioLine — 3막 × 4미션, 참조 무결성, 맵 ID 는 DT_MapLayout 에 있음,
//            1막 라이벌 부대 HAWKS·EAGLES, 2막 마지막 미션에 총사령관 유언 대사
//   Unlock   해금 규칙 — 첫 미션만 열림 → 앞 미션 클리어로 다음이 열림 · 목록에 없는 ID 는 잠김 · 다음 미션
//   Parse    파상 "3;3;4" · ID 목록 · 목표 이름 · {PLAYER} 치환
//   Rings    돌파 링 — 개수 · 마지막 링 = 목표 · 같은 시드면 같은 경로 · 고도 범위
//   Reward   첫 클리어 보너스가 XP 항목 MISSION · Sky Coin 에 더해짐
//   Faction  소속 부대 선택 (D-44) — HAWKS 를 고르면 라이벌 EAGLES, EAGLES 를 고르면 라이벌 HAWKS · 토큰 치환 · 엠블럼 · 문구에 부대 이름 하드코딩 없음

#include "Misc/AutomationTest.h"
#include "Gameplay/FPGScenario.h"
#include "Core/Services/FPGDataRegistry.h"
#include "Core/Services/FPGProgression.h"
#include "Core/Types/FPGDataRowTypes.h"

#include "Engine/GameInstance.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	UFPGDataRegistry* LoadScenarioRegistry(FAutomationTestBase& Test)
	{
		UGameInstance* GI = NewObject<UGameInstance>(GetTransientPackage());
		UFPGDataRegistry* Reg = NewObject<UFPGDataRegistry>(GI);
		TArray<FString> Problems;
		Reg->LoadFromDirectory(UFPGDataRegistry::GetDefaultDataDirectory(), Problems);
		for (const FString& P : Problems) { Test.AddError(P); }
		return Reg;
	}

	/** DT_MapLayout.csv 의 MapId 열 (맵은 런타임에 세우므로 레지스트리 표가 아닙니다). */
	TSet<FName> LoadMapIds()
	{
		TSet<FName> Out;
		TArray<FString> Lines;
		FFileHelper::LoadFileToStringArray(Lines, *FPaths::Combine(UFPGDataRegistry::GetDefaultDataDirectory(), TEXT("DT_MapLayout.csv")));
		for (int32 i = 1; i < Lines.Num(); ++i)
		{
			TArray<FString> Cols;
			Lines[i].ParseIntoArray(Cols, TEXT(","), /*InCullEmpty=*/false);
			if (Cols.Num() > 1 && !Cols[1].IsEmpty()) { Out.Add(FName(*Cols[1])); }
		}
		return Out;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFPGScenarioDataTest, "FPG.Scenario.Data",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FFPGScenarioDataTest::RunTest(const FString&)
{
	UFPGDataRegistry* Reg = LoadScenarioRegistry(*this);
	const TArray<FName> Ids = Reg->GetScenarioIds();
	TestEqual(TEXT("미션 13개 (5·4·4)"), Ids.Num(), 13);

	const TSet<FName> Maps = LoadMapIds();
	TestTrue(TEXT("DT_MapLayout 맵 ID 를 읽음"), Maps.Num() >= 6);
	TArray<FString> Errors;
	const bool bOk = FPGScenario::Validate(*Reg, Maps, Errors);
	for (const FString& E : Errors) { AddError(E); }
	TestTrue(TEXT("참조 무결성"), bOk);

	// 막·순서 정렬
	int32 LastKey = -1;
	TMap<int32, int32> PerAct;
	for (const FName& Id : Ids)
	{
		const FFPGScenarioRow* R = Reg->FindScenario(Id);
		if (!TestNotNull(*Id.ToString(), R)) { continue; }
		const int32 Key = R->Act * 100 + R->Order;
		TestTrue(TEXT("막·순서 순 정렬"), Key > LastKey);
		LastKey = Key;
		PerAct.FindOrAdd(R->Act)++;
		TestTrue(*FString::Printf(TEXT("%s 첫 클리어 보상 > 0"), *Id.ToString()), R->FirstClearXp > 0 && R->FirstClearCoin > 0);
		TestTrue(*FString::Printf(TEXT("%s 진급 또는 훈장"), *Id.ToString()), !R->Rank.IsEmpty() || !R->Medal.IsEmpty());
		// 시즌 전환 로딩 그림 (D-59) — 타이틀 시안 텍스처 이름만
		TestTrue(*FString::Printf(TEXT("%s LoadingArt"), *Id.ToString()),
			R->LoadingArt.IsEmpty() || R->LoadingArt == TEXT("BATTLE") || R->LoadingArt == TEXT("DAWN") || R->LoadingArt == TEXT("SPACE"));
	}
	const int32 Expect[3] = { 5, 4, 4 };
	for (int32 Act = 1; Act <= 3; ++Act) { TestEqual(*FString::Printf(TEXT("%d막 미션 수"), Act), PerAct.FindRef(Act), Expect[Act - 1]); }

	// 라이벌 부대 (사용자 결정 — HAWKS · EAGLES)
	const FFPGScenarioCastRow* Hawk = Reg->FindScenarioCast(TEXT("CAST_PLAYER"));
	const FFPGScenarioCastRow* Raven = Reg->FindScenarioCast(TEXT("CAST_RAVEN"));
	TestTrue(TEXT("플레이어는 우리 부대(ALLY)"), Hawk && Hawk->Faction == TEXT("ALLY"));
	TestTrue(TEXT("라이벌 에이스는 라이벌 부대(RIVAL)"), Raven && Raven->Faction == TEXT("RIVAL"));
	TestTrue(TEXT("주인공은 잭"), Hawk && Hawk->Name == TEXT("잭"));
	const FFPGScenarioCastRow* Jane = Reg->FindScenarioCast(TEXT("CAST_JANE"));
	TestTrue(TEXT("제인은 1군 센티널"), Jane && Jane->Role == FName(TEXT("ROLE_SENTINEL")));

	// 2막 마지막 — 외계 총사령관의 유언
	bool bLastWords = false;
	for (const FFPGScenarioLineRow* L : Reg->GetScenarioLines(TEXT("SC_A2_M4"), TEXT("Outro")))
	{
		if (L->Speaker == TEXT("CAST_VARKAS") && L->Text.Contains(TEXT("우리가 전부가 아니다"))) { bLastWords = true; }
	}
	TestTrue(TEXT("2막 끝: 총사령관 유언 대사"), bLastWords);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFPGScenarioUnlockTest, "FPG.Scenario.Unlock",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FFPGScenarioUnlockTest::RunTest(const FString&)
{
	using namespace FPGScenario;
	const TArray<FName> Order = { TEXT("A"), TEXT("B"), TEXT("C") };
	TSet<FName> Cleared;
	TestTrue (TEXT("첫 미션은 항상 열림"), IsUnlocked(Order, Cleared, TEXT("A")));
	TestFalse(TEXT("앞을 안 깼으면 잠김"), IsUnlocked(Order, Cleared, TEXT("B")));
	Cleared.Add(TEXT("A"));
	TestTrue (TEXT("A 클리어 → B 열림"), IsUnlocked(Order, Cleared, TEXT("B")));
	TestFalse(TEXT("C 는 아직"), IsUnlocked(Order, Cleared, TEXT("C")));
	TestFalse(TEXT("목록에 없는 ID 는 잠김"), IsUnlocked(Order, Cleared, TEXT("Z")));
	Cleared.Add(TEXT("C"));   // 순서 밖 기록(옛 세이브)도 깬 미션은 열림
	TestTrue (TEXT("깬 미션은 다시 할 수 있음"), IsUnlocked(Order, Cleared, TEXT("C")));
	TestEqual(TEXT("다음 미션"), NextMission(Order, TEXT("A")), FName(TEXT("B")));
	TestEqual(TEXT("마지막 다음은 없음"), NextMission(Order, TEXT("C")), FName(NAME_None));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFPGScenarioFactionTest, "FPG.Scenario.Faction",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FFPGScenarioFactionTest::RunTest(const FString&)
{
	using namespace FPGScenario;
	UFPGDataRegistry* Reg = LoadScenarioRegistry(*this);
	const FFactions Hawks = ResolveFactions(*Reg, TEXT("HAWKS"));
	const FFactions Eagles = ResolveFactions(*Reg, TEXT("EAGLES"));
	const FFactions None = ResolveFactions(*Reg, NAME_None);
	if (!TestTrue(TEXT("부대 표 2행"), Hawks.Ally && Hawks.Rival && Eagles.Ally && Eagles.Rival)) { return false; }
	TestEqual(TEXT("HAWKS 고르면 라이벌 EAGLES"), Hawks.Rival->Unit, FString(TEXT("EAGLES")));
	TestEqual(TEXT("EAGLES 고르면 라이벌 HAWKS"), Eagles.Rival->Unit, FString(TEXT("HAWKS")));
	TestTrue(TEXT("안 골랐으면 HAWKS"), None.Ally == Hawks.Ally);

	const FString Src = TEXT("{ALLY} 와 {RIVAL} — {RIVAL_CS} 2 · {ALLY_NATION} · {RIVAL_BIRD}");
	TestEqual(TEXT("HAWKS 토큰"), ApplyFactions(Src, Hawks), FString(TEXT("HAWKS 와 EAGLES — EAGLE 2 · 자유 연합 · 독수리")));
	TestEqual(TEXT("EAGLES 토큰"), ApplyFactions(Src, Eagles), FString(TEXT("EAGLES 와 HAWKS — HAWK 2 · 북방 동맹 · 매")));

	const FFPGScenarioCastRow* Jane = Reg->FindScenarioCast(TEXT("CAST_JANE"));
	const FFPGScenarioCastRow* Raven = Reg->FindScenarioCast(TEXT("CAST_RAVEN"));
	if (TestTrue(TEXT("제인·RAVEN"), Jane && Raven))
	{
		TestEqual(TEXT("HAWKS — 제인 엠블럼 매"), CastSquadron(*Jane, Hawks), FName(TEXT("SQ_HAWK")));
		TestEqual(TEXT("EAGLES — 제인 엠블럼 독수리"), CastSquadron(*Jane, Eagles), FName(TEXT("SQ_EAGLE")));
		TestEqual(TEXT("EAGLES — RAVEN 엠블럼 매"), CastSquadron(*Raven, Eagles), FName(TEXT("SQ_HAWK")));
	}

	// 부대 이름은 토큰으로만 — 문구에 HAWKS·EAGLES 를 직접 쓰면 EAGLES 를 고른 사람에게 틀린 이름이 나옴
	int32 Hard = 0;
	for (const FFPGScenarioLineRow* L : Reg->GetScenarioLines(NAME_None, NAME_None))
	{
		if (L->Text.Contains(TEXT("HAWK"), ESearchCase::CaseSensitive) || L->Text.Contains(TEXT("EAGLE"), ESearchCase::CaseSensitive)) { ++Hard; AddInfo(L->Text); }
	}
	TestEqual(TEXT("대사에 부대 이름 직접 쓴 줄 없음"), Hard, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFPGScenarioParseTest, "FPG.Scenario.Parse",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FFPGScenarioParseTest::RunTest(const FString&)
{
	using namespace FPGScenario;
	const TArray<int32> W = ParseWaves(TEXT("3;3;4"));
	TestEqual(TEXT("파상 3개"), W.Num(), 3);
	TestEqual(TEXT("셋째 파상 4기"), W.Num() == 3 ? W[2] : -1, 4);
	TestEqual(TEXT("빈 파상 → {0}"), ParseWaves(TEXT("")).Num(), 1);
	TestEqual(TEXT("음수는 0"), ParseWaves(TEXT("-2"))[0], 0);
	const TArray<FName> L = ParseIdList(TEXT(" CAST_VEGA ; ;CAST_ANVIL"));
	TestEqual(TEXT("ID 목록 공백·빈 칸 제거"), L.Num(), 2);
	TestTrue(TEXT("목표 이름"), ParseObjective(TEXT("Defend")) == EFPGScenarioObjective::Defend);
	TestTrue(TEXT("모르는 목표"), ParseObjective(TEXT("Race")) == EFPGScenarioObjective::Invalid);
	TestEqual(TEXT("{PLAYER} 치환"), FormatLine(TEXT("{PLAYER}, 들리나?"), TEXT("MAVERICK")), FString(TEXT("MAVERICK, 들리나?")));
	TestEqual(TEXT("콜사인 없으면 HAWK 1"), FormatLine(TEXT("{PLAYER}"), FString()), FString(TEXT("HAWK 1")));
	TestTrue(TEXT("Outro 는 아는 트리거"), IsKnownTrigger(TEXT("Outro")));
	TestFalse(TEXT("오타 트리거"), IsKnownTrigger(TEXT("Outtro")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFPGScenarioRingsTest, "FPG.Scenario.Rings",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FFPGScenarioRingsTest::RunTest(const FString&)
{
	const FVector From(0, 0, 50000), To(1000000, 0, 60000);
	const TArray<FVector> A = FPGScenario::RingPath(From, To, 8, 90000.0, 120000.0, 42, true);
	const TArray<FVector> B = FPGScenario::RingPath(From, To, 8, 90000.0, 120000.0, 42, true);
	TestEqual(TEXT("링 8개"), A.Num(), 8);
	TestTrue(TEXT("마지막 링 = 목표 거점"), A.Num() == 8 && A.Last().Equals(To));
	bool bSame = A.Num() == B.Num(), bAlt = true, bForward = true;
	for (int32 i = 0; i < A.Num() && bSame; ++i) { bSame = A[i].Equals(B[i]); }
	for (int32 i = 0; i + 1 < A.Num(); ++i)
	{
		bAlt &= A[i].Z >= 120000.0 * 0.69 && A[i].Z <= 120000.0 * 1.31;
		bForward &= A[i + 1].X > A[i].X;
		TestTrue(TEXT("좌우 흔들림은 Sway 안"), FMath::Abs(A[i].Y) <= 90000.0 + 1.0);
	}
	TestTrue(TEXT("같은 시드 → 같은 경로"), bSame);
	TestTrue(TEXT("고도 Alt ±30%"), bAlt);
	TestTrue(TEXT("목표 쪽으로 전진"), bForward);
	TestEqual(TEXT("0개면 빈 배열"), FPGScenario::RingPath(From, To, 0, 1.0, 1.0, 1, true).Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFPGScenarioRewardTest, "FPG.Scenario.Reward",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FFPGScenarioRewardTest::RunTest(const FString&)
{
	FFPGRewardTable Table;
	Table.SkyCoinMatchMin = Table.SkyCoinMatchMax = 100;   // 무작위 폭 제거
	FFPGRewardInput In;
	In.Rank = 1;
	In.NumPlayers = 1;
	In.Kills = 3;
	const FFPGMatchRewards Base = FPGProgression::ComputeRewards(Table, In);
	In.BonusXp = 500;
	In.BonusSkyCoin = 120;
	const FFPGMatchRewards Bonus = FPGProgression::ComputeRewards(Table, In);
	TestEqual(TEXT("첫 클리어 XP 가 더해짐"), Bonus.TotalXp, Base.TotalXp + 500);
	TestEqual(TEXT("첫 클리어 Sky Coin 이 더해짐"), Bonus.SkyCoin, Base.SkyCoin + 120);
	const bool bLine = Bonus.XpLines.ContainsByPredicate([](const TPair<FName, int32>& P) { return P.Key == TEXT("MISSION") && P.Value == 500; });
	TestTrue(TEXT("XP 항목 MISSION"), bLine);
	TestFalse(TEXT("보너스 없으면 MISSION 항목 없음"), Base.XpLines.ContainsByPredicate([](const TPair<FName, int32>& P) { return P.Key == TEXT("MISSION"); }));
	return true;
}

#endif
