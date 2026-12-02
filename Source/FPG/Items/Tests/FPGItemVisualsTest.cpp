// FPG — 아이템 3D 블록아웃 레시피 테스트 (docs/06 §6.8).
//
// DT_Item 에 아이템이 추가됐는데 모델 레시피가 없으면 게임에서 자홍 상자로 보입니다.
// 화면 테스트 전에 기계로 먼저 잡습니다.

#include "Misc/AutomationTest.h"
#include "Items/FPGItemVisuals.h"

#include "Core/Types/FPGDataRowTypes.h"
#include "Engine/DataTable.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFPGItemVisualsCoverageTest,
	"FPG.Items.Visuals.Coverage",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FFPGItemVisualsCoverageTest::RunTest(const FString&)
{
	const FString Path = FPaths::Combine(FPaths::ProjectConfigDir(), TEXT("DataTables"), TEXT("DT_Item.csv"));
	FString Csv;
	if (!TestTrue(TEXT("DT_Item.csv 를 읽어야 합니다"), FFileHelper::LoadFileToString(Csv, *Path))) { return false; }

	UDataTable* Table = NewObject<UDataTable>();
	Table->RowStruct = FFPGItemRow::StaticStruct();
	const TArray<FString> Problems = Table->CreateTableFromCSVString(Csv);
	for (const FString& P : Problems) { AddError(P); }

	const TArray<FName> Rows = Table->GetRowNames();
	TestTrue(TEXT("DT_Item 에 행이 있어야 합니다"), Rows.Num() > 0);

	for (const FName& Id : Rows)
	{
		TArray<FPGItemVisuals::FPart> Parts;
		const bool bHas = FPGItemVisuals::GetRecipe(Id, Parts);
		TestTrue(*FString::Printf(TEXT("%s 에 3D 레시피가 있어야 합니다"), *Id.ToString()), bHas);
		TestTrue(*FString::Printf(TEXT("%s 레시피 부품 3개 이상"), *Id.ToString()), Parts.Num() >= 3);
		TestTrue(*FString::Printf(TEXT("%s 진열 목록에 있어야 합니다"), *Id.ToString()),
			FPGItemVisuals::AllVisualIds().Contains(Id));

		for (const FPGItemVisuals::FPart& Part : Parts)
		{
			if (!(Part.Size.GetMin() > 0.0))
			{
				AddError(FString::Printf(TEXT("%s 에 크기 0 이하 부품"), *Id.ToString()));
				break;
			}
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFPGItemVisualsGradeTest,
	"FPG.Items.Visuals.GradeColor",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FFPGItemVisualsGradeTest::RunTest(const FString&)
{
	// 등급 4종의 색이 서로 달라야 하고, 선택 테두리색(#FFC23D)과 겹치면 안 됩니다 (docs/06 §6.8).
	const FLinearColor Select = FPGItemVisuals::Hex(TEXT("FFC23D"));
	const EItemGrade Grades[] = { EItemGrade::Common, EItemGrade::Rare, EItemGrade::Epic, EItemGrade::Legendary };
	for (int32 a = 0; a < 4; ++a)
	{
		const FLinearColor Ca = FPGItemVisuals::GradeColor(Grades[a]);
		TestFalse(TEXT("등급색이 선택 테두리색과 같으면 안 됩니다"), Ca.Equals(Select, 0.02f));
		for (int32 b = a + 1; b < 4; ++b)
		{
			TestFalse(TEXT("등급색끼리 달라야 합니다"), Ca.Equals(FPGItemVisuals::GradeColor(Grades[b]), 0.02f));
		}
	}
	return true;
}

#endif
