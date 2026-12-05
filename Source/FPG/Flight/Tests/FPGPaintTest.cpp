// FPG — 기체 도장 테스트 (D-37).
//   1) DT_Paint — 첫 행은 색 없는 기본 도장, 나머지는 색이 읽히고 팀 색과 겹치지 않음
//   2) 도장 목표색 — 밝은 색은 선형 밝기 상한(0.40)까지 낮추고, 어두운 색은 그대로 (3D 뷰어 시안과 같은 식)
//   3) 구운 도장 색 · RefLum — 실사화 기체 10종이 모두 값이 있고 0.02~0.30 안
//
// 실행: UnrealEditor-Cmd.exe <uproject> -ExecCmds="Automation RunTests FPG.Aircraft.Paint" -unattended -nullrhi

#include "Misc/AutomationTest.h"
#include "Core/Services/FPGDataRegistry.h"
#include "Core/Types/FPGDataRowTypes.h"
#include "Flight/FPGAircraftBody.h"
#include "Engine/GameInstance.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFPGPaintTest, "FPG.Aircraft.Paint",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FFPGPaintTest::RunTest(const FString&)
{
	UGameInstance* GI = NewObject<UGameInstance>(GetTransientPackage());
	UFPGDataRegistry* Reg = NewObject<UFPGDataRegistry>(GI);
	TArray<FString> Problems;
	Reg->LoadFromDirectory(UFPGDataRegistry::GetDefaultDataDirectory(), Problems);
	for (const FString& P : Problems) { AddWarning(P); }

	// 1) 데이터
	const TArray<FName> Ids = Reg->GetPaintIds();
	if (!TestTrue(TEXT("DT_Paint 행 2개 이상"), Ids.Num() >= 2)) { return false; }
	TestEqual(TEXT("첫 행 = PAINT_DEFAULT"), Ids[0], FName(TEXT("PAINT_DEFAULT")));
	FLinearColor C;
	TestFalse(TEXT("기본 도장은 색 없음"), Reg->GetPaintColor(Ids[0], C));
	TestFalse(TEXT("모르는 도장은 색 없음"), Reg->GetPaintColor(TEXT("PAINT_NOPE"), C));
	for (int32 i = 1; i < Ids.Num(); ++i)
	{
		TestTrue(*FString::Printf(TEXT("%s 색 읽힘"), *Ids[i].ToString()), Reg->GetPaintColor(Ids[i], C));
		for (int32 t = 0; t < Reg->GetTeamIds().Num(); ++t)
		{
			TestFalse(*FString::Printf(TEXT("%s ≠ 팀 %d 색"), *Ids[i].ToString(), t), C.Equals(Reg->GetTeamColor(t), 0.01f));
		}
	}

	// 2) 목표색
	auto Lum = [](const FLinearColor& X) { return 0.2126f * X.R + 0.7152f * X.G + 0.0722f * X.B; };
	const FLinearColor White = FPGAircraftBody::PaintTarget(FLinearColor::White, 0.40f);
	TestTrue(TEXT("흰색은 0.40 으로 낮춤"), FMath::IsNearlyEqual(Lum(White), 0.40f, 0.01f));
	const FLinearColor Dark(0.02f, 0.03f, 0.05f);
	const FLinearColor DarkT = FPGAircraftBody::PaintTarget(Dark, 0.40f);
	TestTrue(TEXT("어두운 색은 밝기 유지"), FMath::IsNearlyEqual(Lum(DarkT), Lum(Dark), 0.002f));

	// 3) 구운 색
	for (const TCHAR* Id : { TEXT("AIRCRAFT_FALCON"), TEXT("AIRCRAFT_DART"), TEXT("AIRCRAFT_BASTION"), TEXT("AIRCRAFT_WHISPER"), TEXT("AIRCRAFT_COMET"),
		TEXT("AIRCRAFT_VEX"), TEXT("AIRCRAFT_ZENITH"), TEXT("AIRCRAFT_PHANTOM"), TEXT("AIRCRAFT_ARSENAL"), TEXT("AIRCRAFT_RAPTOR") })
	{
		for (int32 Sec : { int32(FPGAircraftBody::SecBody), int32(FPGAircraftBody::SecWing), int32(FPGAircraftBody::SecAccent) })
		{
			const float R = FPGAircraftBody::RefLum(FPGAircraftBody::BakedColor(Id, Sec));
			TestTrue(*FString::Printf(TEXT("%s 슬롯 %d RefLum %.3f"), Id, Sec, R), R >= 0.02f && R <= 0.30f);
		}
	}
	return true;
}

#endif
