// FPG — 부대 엠블럼·부대 규칙 테스트 (D-35).
//   1) 엠블럼 코드 왕복 · 잘못된 코드 거부 · 조각 검증(종류·같은 색)
//   2) 삼각분할 — 오목 다각형(매 문양)도 넓이가 보존되는가
//   3) 시안 부대 4종이 DT_Squadron 에서 채워지고 엠블럼이 유효한가
//   4) 부대 규칙 — 결성(이름·태그·중복) · 한 사람 한 부대 · 부대장 권한 · 시안 부대 잠금 · 해산
//
// 실행: UnrealEditor-Cmd.exe <uproject> -ExecCmds="Automation RunTests FPG.Squadron" -unattended -nullrhi

#include "Misc/AutomationTest.h"
#include "Core/Services/FPGDataRegistry.h"
#include "Squadron/FPGEmblem.h"
#include "Squadron/FPGSquadronSubsystem.h"
#include "Engine/GameInstance.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace FPGSquadronTest
{
	UFPGDataRegistry* MakeRegistry(FAutomationTestBase& Test)
	{
		UGameInstance* GI = NewObject<UGameInstance>(GetTransientPackage());
		UFPGDataRegistry* Reg = NewObject<UFPGDataRegistry>(GI);
		TArray<FString> Problems;
		Reg->LoadFromDirectory(UFPGDataRegistry::GetDefaultDataDirectory(), Problems);
		for (const FString& P : Problems) { Test.AddWarning(P); }
		return Reg;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFPGEmblemTest, "FPG.Squadron.Emblem",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FFPGEmblemTest::RunTest(const FString&)
{
	const UFPGDataRegistry* Reg = FPGSquadronTest::MakeRegistry(*this);

	// 1) 코드
	FFPGEmblem E;
	TestTrue(TEXT("코드 읽기"), FFPGEmblem::FromCode(TEXT("FRAME_SHIELD.SYM_HAWK.C_MAROON.C_IVORY.C_GOLD"), E));
	TestEqual(TEXT("코드 왕복"), E.ToCode(), FString(TEXT("FRAME_SHIELD.SYM_HAWK.C_MAROON.C_IVORY.C_GOLD")));
	FFPGEmblem Bad;
	TestFalse(TEXT("조각 4개 거부"), FFPGEmblem::FromCode(TEXT("A.B.C.D"), Bad));
	TestFalse(TEXT("URL 구분자 거부"), FFPGEmblem::FromCode(TEXT("FRAME_SHIELD.SYM_HAWK?X=1.C_MAROON.C_IVORY.C_GOLD"), Bad));
	TestFalse(TEXT("소문자 거부"), FFPGEmblem::FromCode(TEXT("frame_shield.SYM_HAWK.C_MAROON.C_IVORY.C_GOLD"), Bad));

	TestTrue(TEXT("검증 통과"), FPGEmblem::Validate(E, Reg) == EFPGEmblemProblem::None);
	FFPGEmblem Wrong = E;
	Wrong.Symbol = TEXT("C_GOLD");
	TestTrue(TEXT("문양 자리에 색 = 종류 오류"), FPGEmblem::Validate(Wrong, Reg) == EFPGEmblemProblem::WrongKind);
	FFPGEmblem Same = E;
	Same.SymbolColor = Same.FieldColor;
	TestTrue(TEXT("바탕=문양 색 거부"), FPGEmblem::Validate(Same, Reg) == EFPGEmblemProblem::SameColor);
	FFPGEmblem Unknown = E;
	Unknown.Frame = TEXT("FRAME_NOPE");
	TestTrue(TEXT("없는 조각 거부"), FPGEmblem::Validate(Unknown, Reg) == EFPGEmblemProblem::UnknownPart);

	// 2) 삼각분할 — 모든 틀·문양
	for (const FName Kind : { FName(TEXT("Frame")), FName(TEXT("Symbol")) })
	{
		for (const FName Id : Reg->GetEmblemPartIds(Kind))
		{
			const FFPGEmblemPartRow* Row = Reg->FindEmblemPart(Id);
			const TArray<FPGEmblem::FPolygon> Polys = FPGEmblem::ParseShape(Row ? Row->Shape : FString());
			TestTrue(FString::Printf(TEXT("%s 도형 있음"), *Id.ToString()), Polys.Num() > 0);
			for (const FPGEmblem::FPolygon& P : Polys)
			{
				const TArray<int32> Tris = FPGEmblem::Triangulate(P.Points);
				TestEqual(FString::Printf(TEXT("%s 삼각형 수 = 꼭짓점-2"), *Id.ToString()), Tris.Num() / 3, P.Points.Num() - 2);
				double Sum = 0.0;
				for (int32 t = 0; t + 2 < Tris.Num(); t += 3)
				{
					Sum += FMath::Abs(FPGEmblem::SignedArea({ P.Points[Tris[t]], P.Points[Tris[t + 1]], P.Points[Tris[t + 2]] }));
				}
				const double Area = FMath::Abs(FPGEmblem::SignedArea(P.Points));
				TestTrue(FString::Printf(TEXT("%s 넓이 보존 (%.1f vs %.1f)"), *Id.ToString(), Sum, Area), FMath::Abs(Sum - Area) < Area * 0.01 + 0.5);
			}
		}
	}

	// 3) 시안 부대
	const TArray<FName> Presets = Reg->GetSquadronPresetIds();
	TestEqual(TEXT("시안 부대 4종 (매·독수리·번개·별)"), Presets.Num(), 4);
	for (const FName Id : Presets)
	{
		TestTrue(FString::Printf(TEXT("%s 엠블럼 유효"), *Id.ToString()),
			FPGEmblem::Validate(FPGEmblem::FromPreset(Id, Reg), Reg) == EFPGEmblemProblem::None);
	}

	// 팀 색 — 최소 2팀, 서로 다른 색
	TestTrue(TEXT("팀 2개 이상"), Reg->GetTeamIds().Num() >= 2);
	TestFalse(TEXT("레드·블루 색이 다름"), Reg->GetTeamColor(0).Equals(Reg->GetTeamColor(1)));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFPGSquadronRulesTest, "FPG.Squadron.Rules",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FFPGSquadronRulesTest::RunTest(const FString&)
{
	const UFPGDataRegistry* Reg = FPGSquadronTest::MakeRegistry(*this);
	UGameInstance* GI = NewObject<UGameInstance>(GetTransientPackage());
	UFPGSquadronSubsystem* Sq = NewObject<UFPGSquadronSubsystem>(GI);   // Initialize 없이 — 세이브를 건드리지 않음
	Sq->InitForTest(Reg);

	int32 Changes = 0;
	Sq->OnChanged.AddLambda([&Changes]() { ++Changes; });

	const FString Me = TEXT("local"), Other = TEXT("p2");
	FFPGEmblem E = FPGEmblem::FromPreset(TEXT("SQ_EAGLE"), Reg);
	E.FieldColor = TEXT("C_PURPLE");

	TestEqual(TEXT("시작 = 시안 부대 4"), Sq->GetAll().Num(), 4);
	TestNull(TEXT("처음엔 무소속"), Sq->GetLocalSquadron());

	// 결성 검증
	TestTrue(TEXT("이름 너무 짧음"), Sq->RequestCreate(Me, TEXT("Ace"), TEXT("A"), TEXT("ACE"), E) == EFPGSquadronReject::BadName);
	TestTrue(TEXT("태그 한글 거부"), Sq->RequestCreate(Me, TEXT("Ace"), TEXT("송골매 부대"), TEXT("송골"), E) == EFPGSquadronReject::BadTag);
	TestTrue(TEXT("태그 6자 거부"), Sq->RequestCreate(Me, TEXT("Ace"), TEXT("송골매 부대"), TEXT("FALCON"), E) == EFPGSquadronReject::BadTag);
	TestTrue(TEXT("시안 부대 태그와 중복"), Sq->RequestCreate(Me, TEXT("Ace"), TEXT("송골매 부대"), TEXT("hawk"), E) == EFPGSquadronReject::TagTaken);
	FFPGEmblem Same = E; Same.SymbolColor = Same.FieldColor;
	TestTrue(TEXT("엠블럼 같은 색 거부"), Sq->RequestCreate(Me, TEXT("Ace"), TEXT("송골매 부대"), TEXT("FLCN"), Same) == EFPGSquadronReject::BadEmblem);
	TestEqual(TEXT("거부는 상태를 바꾸지 않음"), Changes, 0);

	FString NewId;
	TestTrue(TEXT("결성 통과 (태그 소문자 → 대문자)"), Sq->RequestCreate(Me, TEXT("Ace"), TEXT("송골매 부대"), TEXT("flcn"), E, &NewId) == EFPGSquadronReject::None);
	const FFPGSquadronRecord* Mine = Sq->GetLocalSquadron();
	TestNotNull(TEXT("소속됨"), Mine);
	if (!Mine) { return false; }
	TestEqual(TEXT("태그 대문자"), Mine->Tag, FString(TEXT("FLCN")));
	TestTrue(TEXT("내가 부대장"), Sq->IsLeader(Me));
	TestTrue(TEXT("한 사람 한 부대"), Sq->RequestJoin(Me, TEXT("Ace"), TEXT("SQ_HAWK")) == EFPGSquadronReject::AlreadyMember);

	// 부대원 · 권한
	TestTrue(TEXT("p2 가입"), Sq->RequestJoin(Other, TEXT("Wing"), NewId) == EFPGSquadronReject::None);
	FFPGEmblem E2 = E; E2.Symbol = TEXT("SYM_BOLT");
	TestTrue(TEXT("부대원은 엠블럼 못 바꿈"), Sq->RequestSetEmblem(Other, E2) == EFPGSquadronReject::NotLeader);
	TestTrue(TEXT("부대장은 바꿈"), Sq->RequestSetEmblem(Me, E2) == EFPGSquadronReject::None);
	TestEqual(TEXT("엠블럼 반영"), Sq->GetLocalSquadron()->EmblemCode, E2.ToCode());
	TestTrue(TEXT("p2 도 같은 엠블럼"), Sq->FindByMember(Other)->EmblemCode == E2.ToCode());

	// 부대장 탈퇴 → 다음 사람이 부대장, 마지막이 나가면 해산
	TestTrue(TEXT("부대장 탈퇴"), Sq->RequestLeave(Me) == EFPGSquadronReject::None);
	TestTrue(TEXT("p2 가 부대장"), Sq->IsLeader(Other));
	TestTrue(TEXT("p2 탈퇴"), Sq->RequestLeave(Other) == EFPGSquadronReject::None);
	TestNull(TEXT("해산됨"), Sq->Find(NewId));

	// 시안 부대 — 가입은 되고 엠블럼은 잠김, 탈퇴해도 부대는 남음
	TestTrue(TEXT("매 부대 가입"), Sq->RequestJoin(Me, TEXT("Ace"), TEXT("SQ_HAWK")) == EFPGSquadronReject::None);
	TestEqual(TEXT("매 부대 태그"), Sq->GetLocalSquadron()->Tag, FString(TEXT("HAWK")));
	TestTrue(TEXT("시안 부대 엠블럼 변경 거부"), Sq->RequestSetEmblem(Me, E2) == EFPGSquadronReject::NotLeader
		|| Sq->RequestSetEmblem(Me, E2) == EFPGSquadronReject::PresetLocked);
	TestTrue(TEXT("탈퇴"), Sq->RequestLeave(Me) == EFPGSquadronReject::None);
	TestNotNull(TEXT("시안 부대는 남음"), Sq->Find(TEXT("SQ_HAWK")));
	TestTrue(TEXT("무소속 탈퇴 거부"), Sq->RequestLeave(Me) == EFPGSquadronReject::NotMember);
	return true;
}

#endif
