// FPG — 효과음 테스트 (docs/18). 귀로 듣지 않고 확인할 수 있는 것만 봅니다.
//   SfxCatalog  코드 목록(FPG_SFX_LIST) ↔ SourceArt 원본 WAV 가 1:1 (빠진 것·남는 것 없음)
//   SfxAssets   48개 전부 Unreal 에셋으로 임포트됨 · 루프 설정 · World=모노 / 나머지=스테레오
//   SfxMix      근거리/원거리 크로스페이드 · 엔진 3단 믹스 · 피격음 원인 분기 (docs/18 §18.3)

#include "Misc/AutomationTest.h"
#include "Core/Audio/FPGSounds.h"
#include "Gameplay/FPGItemRules.h"

#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundWave.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFPGSfxCatalogTest, "FPG.Audio.SfxCatalog",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FFPGSfxCatalogTest::RunTest(const FString&)
{
	TestEqual(TEXT("1차 세트 44개 + 경보 음성 4개 (docs/18, D-75)"), FPGSounds::Count, 48);

	const FString Root = FPaths::ProjectDir() / TEXT("SourceArt/Audio/SFX");
	TSet<FString> Listed;
	for (int32 i = 0; i < FPGSounds::Count; ++i)
	{
		const EFPGSfx S = static_cast<EFPGSfx>(i);
		const FString Rel = FString(FPGSounds::Folder(S)) / FPGSounds::AssetName(S) + TEXT(".wav");
		TestFalse(*FString::Printf(TEXT("이름 중복 없음 %s"), *Rel), Listed.Contains(Rel));
		Listed.Add(Rel);
		TestTrue(*FString::Printf(TEXT("원본 있음 %s"), *Rel), IFileManager::Get().FileExists(*(Root / Rel)));
		TestEqual(*FString::Printf(TEXT("루프 판정 %s"), *Rel), FPGSounds::IsLoop(S), FPGSounds::AssetName(S).Contains(TEXT("_Loop")));
	}

	// 원본 폴더에 있는데 코드 목록에 없는 파일 — 추가했으면 FPG_SFX_LIST 에도 넣어야 합니다.
	TArray<FString> Found;
	IFileManager::Get().FindFilesRecursive(Found, *Root, TEXT("S_FPG_*.wav"), true, false);
	TestEqual(TEXT("원본 WAV 개수 = 목록 개수"), Found.Num(), FPGSounds::Count);
	for (const FString& F : Found)
	{
		FString Rel = F;
		FPaths::MakePathRelativeTo(Rel, *(Root + TEXT("/")));
		TestTrue(*FString::Printf(TEXT("목록에 있음 %s"), *Rel), Listed.Contains(Rel));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFPGSfxAssetsTest, "FPG.Audio.SfxAssets",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FFPGSfxAssetsTest::RunTest(const FString&)
{
	for (int32 i = 0; i < FPGSounds::Count; ++i)
	{
		const EFPGSfx S = static_cast<EFPGSfx>(i);
		const FString N = FPGSounds::AssetName(S);
		const USoundWave* W = Cast<USoundWave>(FPGSounds::Get(S));
		if (!TestNotNull(*FString::Printf(TEXT("임포트됨 %s (Tools/import_sfx.ps1)"), *N), W)) { continue; }
		TestEqual(*FString::Printf(TEXT("반복 설정 %s"), *N), (bool)W->bLooping, FPGSounds::IsLoop(S));
		const bool bWorld = FCString::Strcmp(FPGSounds::Folder(S), TEXT("World")) == 0;
		TestEqual(*FString::Printf(TEXT("채널 %s"), *N), (int32)W->NumChannels, bWorld ? 1 : 2);
		TestTrue(*FString::Printf(TEXT("길이 %s %.2f초"), *N, W->Duration), W->Duration >= 0.09f && W->Duration <= 6.1f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFPGSfxMixTest, "FPG.Audio.SfxMix",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FFPGSfxMixTest::RunTest(const FString&)
{
	using namespace FPGSounds;

	// 근거리/원거리 — 300 m 안은 근거리만, 2.5 km 밖은 원거리만, 사이는 둘 다 (등전력: 제곱합 1)
	float N, F;
	NearFarWeights(10000.f, N, F);
	TestTrue(TEXT("100 m — 근거리만"), FMath::IsNearlyEqual(N, 1.f) && FMath::IsNearlyZero(F));
	NearFarWeights(400000.f, N, F);
	TestTrue(TEXT("4 km — 원거리만"), FMath::IsNearlyZero(N, 1e-4f) && FMath::IsNearlyEqual(F, 1.f));
	float PrevN = 2.f;
	for (float D = NearFadeStartCm; D <= FarFadeEndCm; D += 20000.f)
	{
		NearFarWeights(D, N, F);
		TestTrue(*FString::Printf(TEXT("%.0f m 등전력"), D / 100.f), FMath::IsNearlyEqual(N * N + F * F, 1.f, 1e-3f));
		TestTrue(*FString::Printf(TEXT("%.0f m 멀수록 근거리 작아짐"), D / 100.f), N <= PrevN);
		PrevN = N;
	}

	// 엔진 — 스로틀 0 은 아이들, 1 은 순항, 애프터버너가 켜지면 애프터버너 루프가 가장 큼
	float W[3], P0, P1, P2;
	EngineMix(0.f, 0.f, W, P0);
	TestTrue(TEXT("스로틀 0 — 아이들만"), W[0] > 0.99f && W[1] < 0.01f && W[2] < 0.01f);
	EngineMix(1.f, 0.f, W, P1);
	TestTrue(TEXT("스로틀 1 — 순항만"), W[1] > 0.99f && W[0] < 0.01f && W[2] < 0.01f);
	EngineMix(1.f, 1.f, W, P2);
	TestTrue(TEXT("애프터버너 — 가장 큼"), W[2] > W[0] && W[2] > W[1]);
	TestTrue(TEXT("출력이 오르면 피치도 오름"), P0 < P1 && P1 < P2);
	EngineMix(0.45f, 0.f, W, P0);
	TestTrue(TEXT("중간 스로틀 — 두 층이 섞임"), W[0] > 0.3f && W[1] > 0.3f);

	// 피격음 분기 (docs/18 §18.3)
	auto Hit = [](bool bAtt, EFPGItemEffect E) { return (int32)HitSfx(HitCause(bAtt, static_cast<uint8>(E))); };
	TestEqual(TEXT("기총 → 총알"), Hit(true, EFPGItemEffect::Gun), (int32)EFPGSfx::Hit_Bullet);
	TestEqual(TEXT("레일건 → 총알"), Hit(true, EFPGItemEffect::Rail), (int32)EFPGSfx::Hit_Bullet);
	TestEqual(TEXT("유도 미사일 → 근접 폭발"), Hit(true, EFPGItemEffect::Projectile), (int32)EFPGSfx::Hit_Missile_Proximity);
	TestEqual(TEXT("헤일스톰 탄두 → 근접 폭발"), Hit(true, EFPGItemEffect::Warhead), (int32)EFPGSfx::Hit_Missile_Proximity);
	TestEqual(TEXT("이지스 대공 → 대공포"), Hit(true, EFPGItemEffect::Flak), (int32)EFPGSfx::Hit_Flak);
	TestEqual(TEXT("지형 충돌 → 충돌"), Hit(false, EFPGItemEffect::None), (int32)EFPGSfx::Hit_Collision);

	// World 감쇠 — 거리 감쇠·로우패스가 켜져 있고 문서의 출발점과 같음
	const FSoundAttenuationSettings& A = WorldAttenuation();
	TestTrue(TEXT("거리 감쇠 + 공간화"), A.bAttenuate && A.bSpatialize);
	TestTrue(TEXT("로우패스 18 kHz → 700 Hz"), A.bAttenuateWithLPF && FMath::IsNearlyEqual(A.LPFFrequencyAtMin, 18000.f) && FMath::IsNearlyEqual(A.LPFFrequencyAtMax, 700.f));
	return true;
}

#endif
