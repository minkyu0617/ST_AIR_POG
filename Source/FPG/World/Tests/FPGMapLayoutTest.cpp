// FPG — 맵 레이아웃 데이터(DT_MapLayout) 테스트. docs/05 §5.6, D-17.
//
// 블록아웃은 눈으로 봐야 알 수 있는 부분이 많지만, 그 전에 "데이터가 맵으로
// 성립하는가"(시작 게이트·결승/경계·POI 고도·좌표 형식)는 기계로 막을 수 있습니다.

#include "Misc/AutomationTest.h"
#include "World/FPGMapLayout.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFPGMapLayoutDataTest,
	"FPG.World.MapLayout.Data",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FFPGMapLayoutDataTest::RunTest(const FString&)
{
	TMap<FName, FPGMapLayout::FMapData> Maps;
	TArray<FString> Errors;
	const bool bLoaded = FPGMapLayout::LoadAll(FPGMapLayout::GetDefaultCsvPath(), Maps, Errors);
	for (const FString& E : Errors) { AddError(E); }
	TestTrue(TEXT("DT_MapLayout 을 읽어야 합니다"), bLoaded);

	// D-17 예약 ID 5종 + 우주(D-36)가 전부 있어야 합니다.
	const FName Expected[] = {
		TEXT("MAP_NEW_YORK"), TEXT("MAP_LONDON"), TEXT("MAP_SHANGHAI"), TEXT("MAP_KENYA"), TEXT("MAP_SEOUL"), TEXT("MAP_SPACE") };
	for (const FName& Id : Expected)
	{
		const FPGMapLayout::FMapData* Map = Maps.Find(Id);
		if (!TestNotNull(*FString::Printf(TEXT("%s 가 있어야 합니다"), *Id.ToString()), Map)) { continue; }

		TArray<FString> Problems;
		const bool bValid = FPGMapLayout::Validate(*Map, Problems);
		for (const FString& P : Problems) { AddError(P); }
		TestTrue(*FString::Printf(TEXT("%s 데이터 규칙 통과"), *Id.ToString()), bValid);

		// 배율이 터무니없으면 맵이 수 km 가 아니라 수 m / 수천 km 가 됩니다.
		const double WidthKm = Map->CanvasPx.X * Map->Frame.MetersPerPx / 1000.0;
		TestTrue(*FString::Printf(TEXT("%s 맵 폭 %.1fkm 가 5~45km 범위"), *Id.ToString(), WidthKm),
			WidthKm >= 5.0 && WidthKm <= 45.0);

		// D-69: 중심 랜드마크(월드 원점)를 사이에 두고 두 본부가 맵 양 끝에 — 시작하자마자 교전하지 않게
		TArray<FVector2D> Hq;
		for (const FFPGMapLayoutRow& R : Map->Rows)
		{
			TArray<FVector2D> P;
			if (R.Kind == FPGMapLayout::KindZone && R.Shape == TEXT("TeamBase") && FPGMapLayout::ParsePoints(R.Points, P)) { Hq.Add(Map->Frame.ToWorld(P[0]) / 100000.0); }
		}
		if (TestEqual(*FString::Printf(TEXT("%s 본부 2곳"), *Id.ToString()), Hq.Num(), 2))
		{
			TestTrue(*FString::Printf(TEXT("%s 본부 간격 30km 이상"), *Id.ToString()), FVector2D::Distance(Hq[0], Hq[1]) >= 30.0);
			TestTrue(*FString::Printf(TEXT("%s 본부의 가운데가 중심 랜드마크에서 6km 안"), *Id.ToString()), ((Hq[0] + Hq[1]) * 0.5).Size() <= 6.0);
		}
	}

	// 우주 맵 (D-36): 팀전 거점 랜드마크(정거장) 2기가 양 끝에, 고도 하한 위에 떠 있어야 합니다.
	if (const FPGMapLayout::FMapData* Space = Maps.Find(TEXT("MAP_SPACE")))
	{
		TArray<FVector2D> Bases;
		for (int32 i = 0; i < Space->Rows.Num(); ++i)
		{
			const FFPGMapLayoutRow& R = Space->Rows[i];
			if (R.Kind != FPGMapLayout::KindLandmark) { continue; }
			TestEqual(*FString::Printf(TEXT("우주 랜드마크 %s 는 Station"), *Space->RowIds[i].ToString()), R.Shape, FName(TEXT("Station")));
			TestTrue(TEXT("정거장은 바닥 경계(Z=0) 위에 떠 있어야 합니다"), R.Altitude >= 300.f);
			TArray<FVector2D> Pts;
			if (FPGMapLayout::ParsePoints(R.Points, Pts)) { Bases.Add(Space->Frame.ToWorld(Pts[0])); }
		}
		if (TestEqual(TEXT("우주 거점 정거장 2기"), Bases.Num(), 2))
		{
			TestTrue(TEXT("두 거점 사이 7km 이상"), FVector2D::Distance(Bases[0], Bases[1]) >= 700000.0);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFPGMapLayoutFrameTest,
	"FPG.World.MapLayout.Frame",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FFPGMapLayoutFrameTest::RunTest(const FString&)
{
	// 시안 위 = 북 = +X, 시안 오른쪽 = 동 = +Y. 미니맵(HUD)도 같은 규약을 씁니다.
	// 이게 뒤집히면 지도와 실제 비행 방향이 거울상이 됩니다.
	FPGMapLayout::FFrame Frame;
	Frame.MetersPerPx = 10.0;
	Frame.OriginPx = FVector2D(500.0, 500.0);

	const FVector2D North = Frame.ToWorld(FVector2D(500.0, 400.0));
	TestEqual(TEXT("시안에서 위로 100px = 북쪽 +X 1km"), North.X, 100000.0);
	TestEqual(TEXT("시안에서 위로 이동 시 Y 변화 없음"), North.Y, 0.0);

	const FVector2D East = Frame.ToWorld(FVector2D(600.0, 500.0));
	TestEqual(TEXT("시안에서 오른쪽 100px = 동쪽 +Y 1km"), East.Y, 100000.0);

	// 파서
	TArray<FVector2D> Pts;
	TestTrue(TEXT("음수 좌표 허용"), FPGMapLayout::ParsePoints(TEXT("-20:420;1200:400"), Pts));
	TestEqual(TEXT("점 2개"), Pts.Num(), 2);
	TestFalse(TEXT("형식 오류 거부"), FPGMapLayout::ParsePoints(TEXT("10,20"), Pts));

	// 다각형 판정
	const TArray<FVector2D> Square = { {0, 0}, {10, 0}, {10, 10}, {0, 10} };
	TestTrue(TEXT("안쪽"), FPGMapLayout::PointInPolygon(FVector2D(5, 5), Square));
	TestFalse(TEXT("바깥"), FPGMapLayout::PointInPolygon(FVector2D(15, 5), Square));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
