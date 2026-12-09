// FPG — 프로필 세이브 v7 테스트 (2026-12-09 병합: 시나리오 v5·v6 + 시점 모드 D-57).
//   1) CurrentVersion = 7
//   2) 시점 모드(bCockpitView)와 시나리오 필드(ScenarioRecords · ScenarioFaction)가 함께 저장·복원되는지
//   3) GitHub main 의 v5 세이브(시점만 있음)와 로컬 v6 세이브(시나리오만 있음)를 읽어도
//      서로의 필드가 기본값으로 남는지 — 세이브는 이름 붙은 UPROPERTY 로 직렬화되므로 필드 이름이 같으면 그대로 읽힙니다.

#include "Misc/AutomationTest.h"
#include "Core/Services/FPGProfileSave.h"
#include "Kismet/GameplayStatics.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFPGProfileSaveTest, "FPG.Data.ProfileSave",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

namespace
{
	UFPGProfileSave* RoundTrip(UFPGProfileSave* In)
	{
		TArray<uint8> Bytes;
		if (!UGameplayStatics::SaveGameToMemory(In, Bytes)) { return nullptr; }
		return Cast<UFPGProfileSave>(UGameplayStatics::LoadGameFromMemory(Bytes));
	}
}

bool FFPGProfileSaveTest::RunTest(const FString&)
{
	TestEqual(TEXT("CurrentVersion"), UFPGProfileSave::CurrentVersion, 7);

	// v7 — 두 쪽 필드 모두
	{
		UFPGProfileSave* S = NewObject<UFPGProfileSave>();
		S->Settings.bCockpitView = true;
		S->ScenarioFaction = TEXT("EAGLES");
		S->LastScenarioMission = TEXT("SC_A1_M2");
		S->ScenarioRecords.Add(TEXT("SC_A1_M1"), FFPGScenarioRecord());
		UFPGProfileSave* L = RoundTrip(S);
		if (!TestNotNull(TEXT("v7 복원"), L)) { return false; }
		TestEqual(TEXT("v7 버전"), L->SaveVersion, 7);
		TestTrue(TEXT("v7 조종석 시점"), L->Settings.bCockpitView);
		TestEqual(TEXT("v7 소속 부대"), L->ScenarioFaction, FName(TEXT("EAGLES")));
		TestEqual(TEXT("v7 시나리오 기록"), L->ScenarioRecords.Num(), 1);
	}
	// GitHub main 의 v5 (시점 모드만)
	{
		UFPGProfileSave* S = NewObject<UFPGProfileSave>();
		S->SaveVersion = 5;
		S->Settings.bCockpitView = true;
		UFPGProfileSave* L = RoundTrip(S);
		if (!TestNotNull(TEXT("origin v5 복원"), L)) { return false; }
		TestEqual(TEXT("origin v5 버전 그대로 읽힘 (Migrate 가 7 로 올림)"), L->SaveVersion, 5);
		TestTrue(TEXT("origin v5 조종석 시점 유지"), L->Settings.bCockpitView);
		TestTrue(TEXT("origin v5 소속 부대 없음 → 첫 화면에서 고름"), L->ScenarioFaction.IsNone());
		TestEqual(TEXT("origin v5 시나리오 기록 없음"), L->ScenarioRecords.Num(), 0);
	}
	// 로컬 v6 (시나리오만) — 시점은 기본값 추적
	{
		UFPGProfileSave* S = NewObject<UFPGProfileSave>();
		S->SaveVersion = 6;
		S->ScenarioFaction = TEXT("HAWKS");
		UFPGProfileSave* L = RoundTrip(S);
		if (!TestNotNull(TEXT("v6 복원"), L)) { return false; }
		TestFalse(TEXT("v6 시점 기본값 = 추적"), L->Settings.bCockpitView);
		TestEqual(TEXT("v6 소속 부대 유지"), L->ScenarioFaction, FName(TEXT("HAWKS")));
	}
	return true;
}

#endif
