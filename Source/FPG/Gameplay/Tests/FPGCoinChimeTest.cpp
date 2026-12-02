// FPG — 코인 효과음 합성 테스트. 귀로 듣지 않고도 "두 음 차임"이 맞는지 수치로 확인합니다.
//   앞 70 ms 의 주성분 = B5(987.8 Hz), 뒤쪽 = E6(1318.5 Hz), 콤보 +1 = 반음 위, 클리핑 없음, 끝은 무음으로 수렴.

#include "Misc/AutomationTest.h"
#include "Gameplay/FPGCoinFeedback.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	/** Goertzel — 구간 [Begin, End) 에서 주파수 F 의 세기. */
	double Power(const TArray<int16>& S, int32 Begin, int32 End, double F)
	{
		const double W = 2.0 * PI * F / FPGCoinFeedback::SampleRate;
		const double Coeff = 2.0 * FMath::Cos(W);
		double Q1 = 0.0, Q2 = 0.0;
		for (int32 i = Begin; i < End; ++i)
		{
			const double Q0 = Coeff * Q1 - Q2 + S[i] / 32768.0;
			Q2 = Q1; Q1 = Q0;
		}
		return Q1 * Q1 + Q2 * Q2 - Coeff * Q1 * Q2;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFPGCoinChimeTest, "FPG.Audio.CoinChime",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FFPGCoinChimeTest::RunTest(const FString&)
{
	using namespace FPGCoinFeedback;
	for (int32 Combo : { 0, 1, 7 })
	{
		TArray<int16> S;
		GenerateChime(Combo, S);
		TestEqual(TEXT("길이"), S.Num(), FMath::RoundToInt(TotalSec * SampleRate));

		float Low, High;
		ToneFrequencies(Combo, Low, High);
		const int32 Split = FMath::RoundToInt(FirstToneSec * SampleRate);

		// 첫 구간: Low 가 High 보다 훨씬 셈 / 둘째 구간: 반대
		const double A1 = Power(S, 200, Split - 50, Low), B1 = Power(S, 200, Split - 50, High);
		const double A2 = Power(S, Split + 50, Split + 4000, Low), B2 = Power(S, Split + 50, Split + 4000, High);
		TestTrue(*FString::Printf(TEXT("콤보 %d 첫 음 %.0f Hz 우세 (%.1f배)"), Combo, Low, A1 / FMath::Max(B1, 1e-9)), A1 > B1 * 10.0);
		TestTrue(*FString::Printf(TEXT("콤보 %d 둘째 음 %.0f Hz 우세 (%.1f배)"), Combo, High, B2 / FMath::Max(A2, 1e-9)), B2 > A2 * 10.0);

		// 클리핑 없음 · 끝은 거의 무음
		int32 Peak = 0;
		for (int16 v : S) { Peak = FMath::Max(Peak, FMath::Abs((int32)v)); }
		TestTrue(TEXT("클리핑 없음"), Peak < 32767);
		TestTrue(TEXT("소리가 있음"), Peak > 8000);
		TestTrue(TEXT("끝 무음"), FMath::Abs((int32)S.Last()) < 200);
	}

	// 콤보 1 = 반음 위
	float L0, H0, L1, H1;
	ToneFrequencies(0, L0, H0);
	ToneFrequencies(1, L1, H1);
	TestTrue(TEXT("콤보 +1 = 반음 (×1.0595)"), FMath::IsNearlyEqual(L1 / L0, FMath::Pow(2.f, 1.f / 12.f), 0.001f));
	return true;
}

#endif
