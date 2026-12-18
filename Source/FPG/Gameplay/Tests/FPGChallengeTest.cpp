// FPG — 챌린지 규칙 테스트 (D-74, docs/23).
//
//   Period  ISO 주(연말·연초 경계) · 월 · 년 키, 시간대(한국 +9) 경계, 앞뒤 기간 넘기기, 표시 이름
//   Rank    생존 시간 ↓ · 격추 ↓ · 먼저 낸 기록 순, 자기 자신은 세지 않음, Top 10 판정
//   Threat  위협 곡선 — 단계·동시 적 수 상한·체력 상한·간격 하한
//   Replay  파일 저장 → 읽기 같음, 망가진 파일 거부, 시각 → 프레임 찾기

#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Gameplay/FPGChallenge.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace FPGChallenge;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFPGChallengePeriodTest, "FPG.Gameplay.Challenge.Period",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FFPGChallengePeriodTest::RunTest(const FString&)
{
	int32 Y = 0;
	// ISO 주 경계 — 2026-12-31(목)은 2026년 53주, 2027-01-01(금)도 2026년 53주, 2027-01-04(월)은 2027년 1주
	TestEqual(TEXT("2026-12-18 = 51주"), IsoWeek(FDateTime(2026, 12, 18), Y), 51);
	TestEqual(TEXT("2026-12-18 연도"), Y, 2026);
	TestEqual(TEXT("2026-12-31 = 53주"), IsoWeek(FDateTime(2026, 12, 31), Y), 53);
	TestEqual(TEXT("2027-01-01 = 2026년 53주"), IsoWeek(FDateTime(2027, 1, 1), Y), 53);
	TestEqual(TEXT("2027-01-01 ISO 연도"), Y, 2026);
	TestEqual(TEXT("2027-01-04 = 1주"), IsoWeek(FDateTime(2027, 1, 4), Y), 1);
	TestEqual(TEXT("2024-12-30(월) = 2025년 1주"), IsoWeek(FDateTime(2024, 12, 30), Y), 1);
	TestEqual(TEXT("2024-12-30 ISO 연도"), Y, 2025);

	// 키 + 시간대 — UTC 2026-12-20 16:00 = 한국 12-21(월) 01:00 → 52주
	const FDateTime Utc(2026, 12, 20, 16, 0, 0);
	TestEqual(TEXT("UTC 주"), PeriodKey(EPeriod::Week, Utc, 0), FString(TEXT("W2026-51")));
	TestEqual(TEXT("한국 주"), PeriodKey(EPeriod::Week, Utc, 9), FString(TEXT("W2026-52")));
	TestEqual(TEXT("월"), PeriodKey(EPeriod::Month, FDateTime(2026, 12, 31, 20, 0, 0), 9), FString(TEXT("M2027-01")));
	TestEqual(TEXT("년"), PeriodKey(EPeriod::Year, FDateTime(2026, 12, 31, 20, 0, 0), 9), FString(TEXT("Y2027")));
	TestEqual(TEXT("전체"), PeriodKey(EPeriod::AllTime, Utc, 9), FString(TEXT("ALL")));

	// 넘기기
	TestEqual(TEXT("다음 주 (53주 → 다음 해 1주)"), ShiftPeriodKey(EPeriod::Week, TEXT("W2026-53"), 1), FString(TEXT("W2027-01")));
	TestEqual(TEXT("지난주 (1주 → 지난해 53주)"), ShiftPeriodKey(EPeriod::Week, TEXT("W2027-01"), -1), FString(TEXT("W2026-53")));
	TestEqual(TEXT("10주 전"), ShiftPeriodKey(EPeriod::Week, TEXT("W2026-51"), -10), FString(TEXT("W2026-41")));
	TestEqual(TEXT("지난달 (1월 → 12월)"), ShiftPeriodKey(EPeriod::Month, TEXT("M2027-01"), -1), FString(TEXT("M2026-12")));
	TestEqual(TEXT("13개월 뒤"), ShiftPeriodKey(EPeriod::Month, TEXT("M2026-12"), 13), FString(TEXT("M2028-01")));
	TestEqual(TEXT("지난해"), ShiftPeriodKey(EPeriod::Year, TEXT("Y2026"), -1), FString(TEXT("Y2025")));
	TestEqual(TEXT("잘못된 키"), ShiftPeriodKey(EPeriod::Month, TEXT("W2026-01"), 1), FString());

	TestEqual(TEXT("주 이름"), PeriodLabel(EPeriod::Week, TEXT("W2026-51")).ToString(), FString(TEXT("2026년 51주차")));
	TestEqual(TEXT("월 이름"), PeriodLabel(EPeriod::Month, TEXT("M2026-12")).ToString(), FString(TEXT("2026년 12월")));
	TestEqual(TEXT("년 이름"), PeriodLabel(EPeriod::Year, TEXT("Y2026")).ToString(), FString(TEXT("2026년")));
	return true;
}

namespace
{
	FFPGChallengeRun MakeRun(const TCHAR* Id, float Sec, int32 Kills, int32 Minute)
	{
		FFPGChallengeRun R;
		R.RunId = Id;
		R.SurviveSec = Sec;
		R.Kills = Kills;
		R.PlayedAtUtc = FDateTime(2026, 12, 18, 10, Minute, 0);
		return R;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFPGChallengeRankTest, "FPG.Gameplay.Challenge.Rank",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FFPGChallengeRankTest::RunTest(const FString&)
{
	const FFPGChallengeRun A = MakeRun(TEXT("A"), 300.f, 10, 0);
	const FFPGChallengeRun B = MakeRun(TEXT("B"), 300.004f, 20, 1);   // 0.01초 안 = 같은 시간 → 격추 많은 쪽
	const FFPGChallengeRun C = MakeRun(TEXT("C"), 300.f, 10, 5);      // A 와 같음 → 먼저 낸 A 가 앞
	const FFPGChallengeRun D = MakeRun(TEXT("D"), 420.f, 0, 9);       // 오래 버틴 쪽이 격추보다 우선
	TestTrue(TEXT("오래 버틴 D > A"), IsBetter(D, A));
	TestTrue(TEXT("같은 시간이면 격추 많은 B > A"), IsBetter(B, A));
	TestTrue(TEXT("모두 같으면 먼저 낸 A > C"), IsBetter(A, C));
	TestFalse(TEXT("자기 자신보다 낫지 않음"), IsBetter(A, A));

	TArray<FFPGChallengeRun> Runs = { A, B, C, D };
	SortRuns(Runs);
	TestEqual(TEXT("1위 D"), Runs[0].RunId, FString(TEXT("D")));
	TestEqual(TEXT("2위 B"), Runs[1].RunId, FString(TEXT("B")));
	TestEqual(TEXT("3위 A"), Runs[2].RunId, FString(TEXT("A")));
	TestEqual(TEXT("4위 C"), Runs[3].RunId, FString(TEXT("C")));
	TestEqual(TEXT("RankOf A (자기 자신 제외)"), RankOf(A, Runs), 3);
	TestEqual(TEXT("새 기록 순위"), RankOf(MakeRun(TEXT("N"), 350.f, 0, 30), Runs), 2);

	// Top 10 — 기록 12개 중 11등은 명예의 전당 밖
	TArray<FFPGChallengeRun> Many;
	for (int32 i = 0; i < 12; ++i) { Many.Add(MakeRun(*FString::Printf(TEXT("R%d"), i), 100.f + i * 10.f, 0, i)); }
	const FFPGChallengeRun Mid = MakeRun(TEXT("X"), 125.f, 0, 40);   // 100·110·120 위 → 10등
	TestEqual(TEXT("10등"), RankOf(Mid, Many), 10);
	TestTrue(TEXT("10등은 Top 10"), RankOf(Mid, Many) <= HallSize);
	TestFalse(TEXT("11등은 밖"), RankOf(MakeRun(TEXT("Y"), 115.f, 0, 41), Many) <= HallSize);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFPGChallengeThreatTest, "FPG.Gameplay.Challenge.Threat",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FFPGChallengeThreatTest::RunTest(const FString&)
{
	FTuning T;   // 기본값 = DT_CombatTuning CHL_* 와 같음
	const FThreat T0 = ThreatAt(0.f, T);
	TestEqual(TEXT("시작 1단계"), T0.Level, 1);
	TestEqual(TEXT("시작 동시 적 2"), T0.MaxAlive, 2);
	TestEqual(TEXT("시작 체력 45%"), T0.HpPct, 45.f);
	TestEqual(TEXT("시작 간격 6초"), T0.GapSec, 6.f);
	const FThreat T1 = ThreatAt(125.f, T);   // 40초마다 +1 → 3단계 위 = 4단계
	TestEqual(TEXT("125초 4단계"), T1.Level, 4);
	TestEqual(TEXT("125초 동시 적 5"), T1.MaxAlive, 5);
	TestTrue(TEXT("체력이 오름"), T1.HpPct > T0.HpPct);
	TestTrue(TEXT("간격이 줄어듦"), T1.GapSec < T0.GapSec);
	const FThreat TLong = ThreatAt(3600.f, T);
	TestEqual(TEXT("동시 적 상한 9"), TLong.MaxAlive, 9);
	TestEqual(TEXT("체력 상한 160%"), TLong.HpPct, 160.f);
	TestEqual(TEXT("간격 하한 1.5초"), TLong.GapSec, 1.5f);
	TestEqual(TEXT("음수 시간은 0"), ThreatAt(-5.f, T).Level, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFPGChallengeReplayTest, "FPG.Gameplay.Challenge.Replay",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FFPGChallengeReplayTest::RunTest(const FString&)
{
	FFPGReplay R;
	R.Run = MakeRun(TEXT("REPLAYTEST"), 12.5f, 3, 7);
	R.Run.PlayerName = TEXT("LANCER");
	R.Run.MapId = TEXT("MAP_SEOUL");
	for (int32 a = 0; a < 3; ++a)
	{
		FFPGReplayActor& A = R.Actors.AddDefaulted_GetRef();
		A.Name = FString::Printf(TEXT("A%d"), a);
		A.AircraftId = TEXT("AIRCRAFT_FALCON");
		A.Team = a == 0 ? 1 : 0;
		A.bPlayer = a == 0;
		A.SpawnT = a * 1.f;
	}
	R.Actors[2].DeathT = 8.f;
	for (int32 f = 0; f <= 125; ++f)
	{
		FFPGReplayFrame& F = R.Frames.AddDefaulted_GetRef();
		F.T = f * 0.1f;
		for (uint16 a = 0; a < 3; ++a)
		{
			FFPGReplaySample& S = F.Samples.AddDefaulted_GetRef();
			S.Id = a;
			S.Loc = FVector3f(f * 100.f, a * 1000.f, 50000.f);
			S.Rot = FRotator3f(0.f, f * 1.f, 0.f);
			S.Flags = (f % 2) ? 1 : 0;
		}
	}
	FFPGReplayEvent& E = R.Events.AddDefaulted_GetRef();
	E.T = 8.f;
	E.Killer = 0;
	E.Victim = 2;

	const FString Path = FPaths::AutomationTransientDir() / TEXT("FPGReplayTest.fpgrep");
	TestTrue(TEXT("저장"), R.SaveToFile(Path));
	FFPGReplay L;
	TestTrue(TEXT("읽기"), L.LoadFromFile(Path));
	TestEqual(TEXT("RunId"), L.Run.RunId, R.Run.RunId);
	TestEqual(TEXT("콜사인"), L.Run.PlayerName, FString(TEXT("LANCER")));
	TestTrue(TEXT("기록 시각"), L.Run.PlayedAtUtc == R.Run.PlayedAtUtc);
	TestEqual(TEXT("기체 수"), L.Actors.Num(), 3);
	TestEqual(TEXT("격추 시각"), L.Actors[2].DeathT, 8.f);
	TestEqual(TEXT("프레임 수"), L.Frames.Num(), R.Frames.Num());
	TestTrue(TEXT("마지막 위치"), L.Frames.Last().Samples[1].Loc.Equals(R.Frames.Last().Samples[1].Loc));
	TestEqual(TEXT("사건"), L.Events.Num(), 1);
	TestEqual(TEXT("길이"), L.Duration(), 12.5f);

	int32 A = -1, B = -1;
	float Alpha = -1.f;
	TestTrue(TEXT("찾기"), L.Locate(3.05f, A, B, Alpha));
	TestEqual(TEXT("앞 프레임 30"), A, 30);
	TestEqual(TEXT("뒤 프레임 31"), B, 31);
	TestTrue(TEXT("가운데쯤"), FMath::IsNearlyEqual(Alpha, 0.5f, 0.01f));
	L.Locate(99.f, A, B, Alpha);
	TestEqual(TEXT("끝을 넘으면 마지막"), A, L.Frames.Num() - 1);

	// 망가진 파일
	TArray<uint8> Junk = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13 };
	const FString Bad = FPaths::AutomationTransientDir() / TEXT("FPGReplayBad.fpgrep");
	FFileHelper::SaveArrayToFile(Junk, *Bad);
	FFPGReplay X;
	TestFalse(TEXT("망가진 파일 거부"), X.LoadFromFile(Bad));
	IFileManager::Get().Delete(*Path);
	IFileManager::Get().Delete(*Bad);
	return true;
}

#endif
