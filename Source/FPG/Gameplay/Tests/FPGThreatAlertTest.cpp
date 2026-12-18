// FPG — 긴급 경보 순서 테스트 (D-75). 소리를 듣지 않고 "언제 무엇을 말하는가"만 봅니다.
//
//   Sequence   "Warning" × 3 (WarningGapSec 간격) → CalloutGapSec 뒤 종류 한 마디. 위협이 계속돼도 다시 외치지 않음
//   Escalate   접근 경고 중 미사일 → 마지막 한 마디만 "Missile incoming" (Warning 을 다시 세지 않음)
//   Abort      위협이 0.6 초 넘게 사라지면 남은 말 취소 · 화면은 서서히 꺼짐
//   Rearm      위협이 3 초 사라졌다 돌아오면 다시 외침 · 종류별 최소 간격 · 미사일 직후 록온은 따로 안 외침
//   Approach   적기 접근 판정 — 거리 · 다가오는 빠르기 · 적 기수 방향

#include "Misc/AutomationTest.h"
#include "Gameplay/FPGThreatAlert.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	using FCue = FFPGThreatAlert::FCue;

	/** From..To 를 Step 간격으로 돌리며 나온 말을 모읍니다 (시각과 함께). */
	struct FSpoken { float At; FCue Cue; };
	TArray<FSpoken> Run(FFPGThreatAlert& A, float From, float To, EFPGThreatKind Kind, float Step = 1.f / 60.f)
	{
		TArray<FSpoken> Out;
		for (float T = From; T < To - 1e-4f; T += Step)
		{
			TArray<FCue> Cues;
			A.Update(T, Kind, Cues);
			for (const FCue& C : Cues) { Out.Add({ T, C }); }
		}
		return Out;
	}

	FFPGThreatAlertTuning Defaults() { return FFPGThreatAlertTuning(); }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFPGThreatAlertSequenceTest, "FPG.Gameplay.ThreatAlert.Sequence",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FFPGThreatAlertSequenceTest::RunTest(const FString&)
{
	FFPGThreatAlert A;
	A.SetTuning(Defaults());
	const float G = Defaults().WarningGapSec, C = Defaults().CalloutGapSec;
	TArray<FSpoken> S = Run(A, 10.f, 20.f, EFPGThreatKind::MissileIncoming);
	if (!TestEqual(TEXT("말 4번 (Warning 3 + 종류 1)"), S.Num(), 4)) { return true; }
	for (int32 i = 0; i < 3; ++i)
	{
		TestEqual(*FString::Printf(TEXT("%d번째는 Warning"), i + 1), (int32)S[i].Cue.Voice, (int32)EFPGThreatVoice::Warning);
		TestEqual(*FString::Printf(TEXT("%d번째 Warning 번호"), i + 1), S[i].Cue.Index, i);
		TestTrue(*FString::Printf(TEXT("%d번째 시각 ≈ %d × 간격"), i + 1, i), FMath::IsNearlyEqual(S[i].At, 10.f + i * G, 0.05f));
	}
	TestEqual(TEXT("4번째는 종류"), (int32)S[3].Cue.Voice, (int32)EFPGThreatVoice::Callout);
	TestEqual(TEXT("종류 = 미사일"), (int32)S[3].Cue.Kind, (int32)EFPGThreatKind::MissileIncoming);
	TestTrue(TEXT("종류는 마지막 Warning CalloutGapSec 뒤"), FMath::IsNearlyEqual(S[3].At, 10.f + 2.f * G + C, 0.05f));

	// 화면 — 위협이 남아 있으면 계속 표시(숨쉬기), 펄스는 말한 직후가 가장 셈
	TestEqual(TEXT("위협 지속 중 화면 표시"), (int32)A.GetShownKind(19.9f), (int32)EFPGThreatKind::MissileIncoming);
	FFPGThreatAlert B;
	B.SetTuning(Defaults());
	TArray<FCue> Tmp;
	B.Update(0.f, EFPGThreatKind::EnemyLock, Tmp);
	TestTrue(TEXT("말 직후 펄스 차오름"), B.GetPulse(0.18f) > 0.95f);
	TestTrue(TEXT("다음 말 직전엔 옅어짐"), B.GetPulse(Defaults().WarningGapSec * 0.97f) < 0.2f);
	TestTrue(TEXT("말하는 중"), B.IsSpeaking(0.5f));
	TestTrue(TEXT("문구 보임"), B.GetBannerAlpha(0.5f) > 0.7f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFPGThreatAlertEscalateTest, "FPG.Gameplay.ThreatAlert.Escalate",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FFPGThreatAlertEscalateTest::RunTest(const FString&)
{
	FFPGThreatAlert A;
	A.SetTuning(Defaults());
	TArray<FSpoken> S = Run(A, 0.f, 1.5f, EFPGThreatKind::EnemyApproach);
	S.Append(Run(A, 1.5f, 8.f, EFPGThreatKind::MissileIncoming));
	if (!TestEqual(TEXT("말 4번 — 처음부터 다시 세지 않음"), S.Num(), 4)) { return true; }
	TestEqual(TEXT("마지막 한 마디 = 미사일"), (int32)S[3].Cue.Kind, (int32)EFPGThreatKind::MissileIncoming);
	TestTrue(TEXT("격상해도 시간표는 그대로"), FMath::IsNearlyEqual(S[3].At, 2.f * Defaults().WarningGapSec + Defaults().CalloutGapSec, 0.05f));

	// 종류까지 말한 뒤 더 급한 위협 → 새 순서
	FFPGThreatAlert B;
	B.SetTuning(Defaults());
	TArray<FSpoken> S2 = Run(B, 0.f, 5.f, EFPGThreatKind::EnemyLock);
	S2.Append(Run(B, 5.f, 10.f, EFPGThreatKind::MissileIncoming));
	TestEqual(TEXT("록온 4 + 미사일 4"), S2.Num(), 8);
	if (S2.Num() == 8) { TestEqual(TEXT("두 번째 순서 = 미사일"), (int32)S2[7].Cue.Kind, (int32)EFPGThreatKind::MissileIncoming); }
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFPGThreatAlertAbortTest, "FPG.Gameplay.ThreatAlert.Abort",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FFPGThreatAlertAbortTest::RunTest(const FString&)
{
	FFPGThreatAlert A;
	A.SetTuning(Defaults());
	TArray<FSpoken> S = Run(A, 0.f, 0.9f, EFPGThreatKind::MissileIncoming);   // Warning 2번 (0 · 0.8초)
	S.Append(Run(A, 0.9f, 6.f, EFPGThreatKind::None));                         // 1.5초에 취소 → 1.6초 세 번째 없음
	TestEqual(TEXT("피한 뒤엔 남은 말 없음 (Warning 2번만)"), S.Num(), 2);
	TestFalse(TEXT("말 끝"), A.IsSpeaking(6.f));
	TestEqual(TEXT("화면 꺼짐"), (int32)A.GetShownKind(6.f), (int32)EFPGThreatKind::None);
	TestTrue(TEXT("필터 0"), A.GetPulse(6.f) <= 0.f);

	// 짧은 끊김(0.6초 안)은 그대로 이어감
	FFPGThreatAlert B;
	B.SetTuning(Defaults());
	TArray<FSpoken> S2 = Run(B, 0.f, 1.2f, EFPGThreatKind::EnemyLock);
	S2.Append(Run(B, 1.2f, 1.6f, EFPGThreatKind::None));
	S2.Append(Run(B, 1.6f, 6.f, EFPGThreatKind::EnemyLock));
	TestEqual(TEXT("0.4초 끊김은 계속 (4마디)"), S2.Num(), 4);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFPGThreatAlertRearmTest, "FPG.Gameplay.ThreatAlert.Rearm",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FFPGThreatAlertRearmTest::RunTest(const FString&)
{
	// 미사일 → 3초 넘게 사라짐 → 다시 미사일: 다시 외침
	FFPGThreatAlert A;
	A.SetTuning(Defaults());
	TArray<FSpoken> S = Run(A, 0.f, 5.f, EFPGThreatKind::MissileIncoming);
	S.Append(Run(A, 5.f, 8.5f, EFPGThreatKind::None));
	S.Append(Run(A, 8.5f, 14.f, EFPGThreatKind::MissileIncoming));
	TestEqual(TEXT("두 번 외침 (8마디)"), S.Num(), 8);

	// 1초만 사라졌다 돌아오면 다시 외치지 않음
	FFPGThreatAlert B;
	B.SetTuning(Defaults());
	TArray<FSpoken> S2 = Run(B, 0.f, 5.f, EFPGThreatKind::EnemyLock);
	S2.Append(Run(B, 5.f, 6.f, EFPGThreatKind::None));
	S2.Append(Run(B, 6.f, 12.f, EFPGThreatKind::EnemyLock));
	TestEqual(TEXT("짧게 끊겼다 돌아오면 한 번만"), S2.Num(), 4);

	// 미사일이 지나간 뒤에도 록온이 계속되면 록온을 따로 외치지 않음
	FFPGThreatAlert C;
	C.SetTuning(Defaults());
	TArray<FSpoken> S3 = Run(C, 0.f, 5.f, EFPGThreatKind::MissileIncoming);
	S3.Append(Run(C, 5.f, 15.f, EFPGThreatKind::EnemyLock));
	TestEqual(TEXT("미사일 직후 록온은 조용히"), S3.Num(), 4);

	// 종류별 최소 간격 — 접근 경고는 15초 안에 다시 외치지 않음 (사라졌다 돌아와도)
	FFPGThreatAlert D;
	D.SetTuning(Defaults());
	TArray<FSpoken> S4 = Run(D, 0.f, 4.f, EFPGThreatKind::EnemyApproach);
	S4.Append(Run(D, 4.f, 8.f, EFPGThreatKind::None));
	S4.Append(Run(D, 8.f, 12.f, EFPGThreatKind::EnemyApproach));
	TestEqual(TEXT("접근 경고 15초 간격"), S4.Num(), 4);
	S4.Append(Run(D, 12.f, 16.f, EFPGThreatKind::None));
	S4.Append(Run(D, 16.f, 21.f, EFPGThreatKind::EnemyApproach));
	TestEqual(TEXT("15초 지나면 다시"), S4.Num(), 8);

	// Reset — 격추되면 바로 조용
	FFPGThreatAlert E;
	E.SetTuning(Defaults());
	Run(E, 0.f, 0.5f, EFPGThreatKind::MissileIncoming);
	E.Reset();
	TestFalse(TEXT("Reset 뒤 말 없음"), E.IsSpeaking(0.5f));
	TestEqual(TEXT("Reset 뒤 화면 없음"), (int32)E.GetShownKind(0.5f), (int32)EFPGThreatKind::None);
	TestEqual(TEXT("Reset 은 연출값 유지"), E.GetTuning().WarningCount, 3);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFPGThreatAlertApproachTest, "FPG.Gameplay.ThreatAlert.Approach",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FFPGThreatAlertApproachTest::RunTest(const FString&)
{
	const FFPGThreatAlertTuning T = Defaults();   // 1500 m · 25 m/s · 60°
	const FVector Ahead(100000.f, 0.f, 0.f);       // 1 km 앞
	const FVector TowardMe(-1.f, 0.f, 0.f);
	TestTrue(TEXT("1 km 앞에서 마주 보고 100 m/s 로 옴"), FPGThreat::IsApproaching(Ahead, FVector(-10000.f, 0.f, 0.f), TowardMe, T));
	TestFalse(TEXT("2 km 는 범위 밖"), FPGThreat::IsApproaching(Ahead * 2.f, FVector(-10000.f, 0.f, 0.f), TowardMe, T));
	TestFalse(TEXT("멀어지는 중"), FPGThreat::IsApproaching(Ahead, FVector(10000.f, 0.f, 0.f), TowardMe, T));
	TestFalse(TEXT("천천히 다가옴 (10 m/s)"), FPGThreat::IsApproaching(Ahead, FVector(-1000.f, 0.f, 0.f), TowardMe, T));
	TestFalse(TEXT("내가 쫓아가는 적 (적 기수는 반대쪽)"), FPGThreat::IsApproaching(Ahead, FVector(-10000.f, 0.f, 0.f), FVector(1.f, 0.f, 0.f), T));
	TestTrue(TEXT("뒤에서 따라붙는 적"), FPGThreat::IsApproaching(-Ahead, FVector(5000.f, 0.f, 0.f), FVector(1.f, 0.f, 0.f), T));
	TestFalse(TEXT("옆으로 스쳐 감 (기수 90°)"), FPGThreat::IsApproaching(Ahead, FVector(-5000.f, 0.f, 0.f), FVector(0.f, 1.f, 0.f), T));
	return true;
}

#endif
