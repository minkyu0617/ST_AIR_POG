// FPG — 격추 · 도움 · 연속 격추 규칙 테스트 (D-72).
//
//   Multi    직전 격추에서 창 안이면 단계가 오르고, 창을 넘기면 1로. 격추당하면 연승만 0
//   Assist   창 안에 때린 다른 상대만 — 격추자 · 자기 자신 · 아군 · 창 밖은 빠짐, 중복 없음, 25% 기여 기준
//   Announce 알림 단계·문구 — 첫 격추 1 · 2~5 · 6 이상은 6, 배지 이름

#include "Misc/AutomationTest.h"
#include "Gameplay/FPGKillTally.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFPGKillTallyMultiTest, "FPG.Gameplay.KillTally.Multi",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FFPGKillTallyMultiTest::RunTest(const FString&)
{
	FFPGCombatTally K;
	const float Window = 15.f;
	TestEqual(TEXT("첫 격추 = 1"), FPGKillTally::ApplyKill(K, 100.0, Window), 1);
	TestEqual(TEXT("10초 뒤 = 더블"), FPGKillTally::ApplyKill(K, 110.0, Window), 2);
	TestEqual(TEXT("창 끝(15초) = 트리플"), FPGKillTally::ApplyKill(K, 125.0, Window), 3);
	TestEqual(TEXT("창을 넘기면 다시 1"), FPGKillTally::ApplyKill(K, 140.5, Window), 1);
	TestEqual(TEXT("최고 연속 3"), K.BestMulti, 3);
	TestEqual(TEXT("연승 4 (안 죽음)"), K.Streak, 4);
	FPGKillTally::ApplyDeath(K);
	TestEqual(TEXT("격추당하면 연승 0"), K.Streak, 0);
	TestEqual(TEXT("최고 연승은 남음"), K.BestStreak, 4);
	TestEqual(TEXT("격추당함 1"), K.Deaths, 1);
	TestEqual(TEXT("처치 4"), K.Kills, 4);
	for (int32 i = 0; i < 6; ++i) { FPGKillTally::ApplyKill(K, 200.0 + i, Window); }
	TestEqual(TEXT("6연속"), K.Multi, 6);
	TestEqual(TEXT("NextMulti 첫 번째는 이전 단계가 0 이면 1"), FPGKillTally::NextMulti(0.0, 0, 1.0, Window), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFPGKillTallyAssistTest, "FPG.Gameplay.KillTally.Assist",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FFPGKillTallyAssistTest::RunTest(const FString&)
{
	// 0 = 피격자(팀 B), 1 = 격추자(팀 A), 2·3 = 팀 A, 4 = 팀 B(피격자의 아군), 5 = 팀 A 지만 오래전에 때림
	const int32 TeamOf[] = { 1, 0, 0, 0, 1, 0 };
	auto Ally = [&TeamOf](int32 A, int32 V) { return TeamOf[A] == TeamOf[V]; };
	TArray<FPGKillTally::FHit> Hits;
	auto Hit = [&Hits](int32 A, int32 V, double T) { FPGKillTally::FHit H; H.Attacker = A; H.Victim = V; H.Time = T; Hits.Add(H); };
	Hit(5, 0, 80.0);    // 창(10초) 밖
	Hit(2, 0, 92.0);
	Hit(3, 0, 95.0);
	Hit(2, 0, 96.0);    // 같은 사람 두 번
	Hit(4, 0, 97.0);    // 아군 (광역 피해)
	Hit(0, 0, 97.5);    // 자기 자신
	Hit(1, 0, 99.0);    // 격추자
	Hit(3, 4, 99.0);    // 다른 기체를 때림
	const TArray<int32> A = FPGKillTally::SelectAssisters(Hits, 0, 1, 100.0, 10.f, Ally);
	TestEqual(TEXT("도움 2명"), A.Num(), 2);
	TestTrue(TEXT("2 도움"), A.Contains(2));
	TestTrue(TEXT("3 도움"), A.Contains(3));
	TestFalse(TEXT("격추자 제외"), A.Contains(1));
	TestFalse(TEXT("아군 제외"), A.Contains(4));
	TestFalse(TEXT("창 밖 제외"), A.Contains(5));
	// 격추자 없이 추락해도 최근에 때린 상대는 도움
	const TArray<int32> B = FPGKillTally::SelectAssisters(Hits, 0, -1, 100.0, 10.f, Ally);
	TestEqual(TEXT("추락 — 격추자 없음이면 1도 도움"), B.Num(), 3);

	// 25% 기여 (docs/06 §6.6) — 창 안 피해 합 100 중 2 = 30, 3 = 10, 1(격추자) = 60
	TArray<FPGKillTally::FHit> Dmg;
	auto Hd = [&Dmg](int32 Att, double T, float Amt) { FPGKillTally::FHit H; H.Attacker = Att; H.Victim = 0; H.Time = T; H.Amount = Amt; Dmg.Add(H); };
	Hd(2, 91.0, 20.f); Hd(3, 93.0, 10.f); Hd(2, 95.0, 10.f); Hd(1, 99.0, 60.f);
	Hd(3, 70.0, 90.f);   // 창 밖 피해는 합에도 안 들어감
	const TArray<int32> C = FPGKillTally::SelectAssisters(Dmg, 0, 1, 100.0, 10.f, Ally, 0.25f);
	TestEqual(TEXT("25% 넘긴 2 만 도움"), C.Num(), 1);
	TestTrue(TEXT("2 = 30%"), C.Contains(2));
	TestFalse(TEXT("3 = 10% 는 빠짐"), C.Contains(3));
	TestEqual(TEXT("기준 0 이면 둘 다"), FPGKillTally::SelectAssisters(Dmg, 0, 1, 100.0, 10.f, Ally, 0.f).Num(), 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFPGKillTallyAnnounceTest, "FPG.Gameplay.KillTally.Announce",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FFPGKillTallyAnnounceTest::RunTest(const FString&)
{
	TestEqual(TEXT("경기 첫 격추 = 선제"), FPGKillTally::AnnounceTier(1, true), 1);
	TestEqual(TEXT("그냥 한 번 = 알림 없음"), FPGKillTally::AnnounceTier(1, false), 0);
	TestEqual(TEXT("더블"), FPGKillTally::AnnounceTier(2, false), 2);
	TestEqual(TEXT("에이스"), FPGKillTally::AnnounceTier(5, false), 5);
	TestEqual(TEXT("6 이상은 6"), FPGKillTally::AnnounceTier(9, false), 6);
	for (int32 t = 1; t <= 6; ++t)
	{
		TestFalse(*FString::Printf(TEXT("단계 %d 큰 글자"), t), FPGKillTally::AnnounceTitle(t).IsEmpty());
		TestFalse(*FString::Printf(TEXT("단계 %d 작은 글자"), t), FPGKillTally::AnnounceSub(t).IsEmpty());
	}
	TestTrue(TEXT("0 단계는 빈 글자"), FPGKillTally::AnnounceTitle(0).IsEmpty());
	TestTrue(TEXT("배지 — 1 은 없음"), FPGKillTally::BadgeName(1).IsEmpty());
	TestEqual(TEXT("배지 5 = 에이스"), FPGKillTally::BadgeName(5).ToString(), FString(TEXT("에이스")));
	TestEqual(TEXT("KDA (3+4)/2"), FPGKillTally::KdaRatio(3, 2, 4), 3.5f);
	TestEqual(TEXT("KDA 격추당함 0 은 1 로 나눔"), FPGKillTally::KdaRatio(2, 0, 1), 3.f);
	return true;
}

#endif
