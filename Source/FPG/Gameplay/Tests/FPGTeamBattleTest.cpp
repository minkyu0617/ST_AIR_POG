// FPG — 5:5 팀전 규칙 테스트 (D-37).
//
//   Series     7판 4선승 — 4승이면 끝, 무승부는 판 번호를 올리지 않고 재대결
//   Decide     전멸 · 시간 종료(생존 수 많은 팀, 같으면 무승부) 판정
//   Base       거점 링 안(반경 + 위아래 두께) 판정
//   Items      최초 아이템 = 고를 수 있는 것 중 서로 다른 2개, 기본값도 유효
//   DotText    VICTORY 점 글자 — 7글자 × 6칸, 점이 글자판 안
//   RoomSelect 방: 팀전으로 바꾸면 5:5 로 채움 → 전원 준비 → 출격 준비(선택) 화면 → 전원 확정 시 바로 출발

#include "Misc/AutomationTest.h"
#include "Gameplay/FPGTeamBattle.h"
#include "Core/Services/FPGDataRegistry.h"
#include "Net/FPGRoomSubsystem.h"

#include "Engine/GameInstance.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	UFPGDataRegistry* LoadTeamRegistry(FAutomationTestBase& Test)
	{
		UGameInstance* GI = NewObject<UGameInstance>(GetTransientPackage());
		UFPGDataRegistry* Reg = NewObject<UFPGDataRegistry>(GI);
		TArray<FString> Problems;
		Reg->LoadFromDirectory(UFPGDataRegistry::GetDefaultDataDirectory(), Problems);
		for (const FString& P : Problems) { Test.AddError(P); }
		return Reg;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFPGTeamSeriesTest, "FPG.Gameplay.TeamBattle.Series",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FFPGTeamSeriesTest::RunTest(const FString&)
{
	FPGTeamBattle::FSeries S;
	S.RoundsToWin = 4;
	S.MaxRounds = 7;
	TestEqual(TEXT("1판부터"), S.GetRoundNumber(), 1);
	S.Record(0); S.Record(1); S.Record(0);
	TestEqual(TEXT("3판 뒤 4판"), S.GetRoundNumber(), 4);
	S.Record(-1);
	TestEqual(TEXT("무승부는 같은 판 번호로 재대결"), S.GetRoundNumber(), 4);
	TestEqual(TEXT("무승부 1"), S.Draws, 1);
	TestFalse(TEXT("아직 안 끝남"), S.IsOver());
	S.Record(1); S.Record(1); S.Record(0);
	TestEqual(TEXT("3:3"), S.Wins[0] * 10 + S.Wins[1], 33);
	TestFalse(TEXT("3:3 은 계속"), S.IsOver());
	S.Record(1);
	TestTrue(TEXT("4승이면 끝"), S.IsOver());
	TestEqual(TEXT("BLUE 승"), S.GetWinner(), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFPGTeamDecideTest, "FPG.Gameplay.TeamBattle.Decide",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FFPGTeamDecideTest::RunTest(const FString&)
{
	using namespace FPGTeamBattle;
	TestTrue(TEXT("둘 다 남으면 진행"), DecideElimination(2, 1).How == ERoundEnd::None);
	const FRoundResult E = DecideElimination(0, 3);
	TestTrue(TEXT("RED 전멸"), E.How == ERoundEnd::Elimination && E.Winner == 1);
	TestTrue(TEXT("동시 전멸 = 무승부"), DecideElimination(0, 0).Winner == -1);
	const FRoundResult T = DecideTimeUp(3, 2);
	TestTrue(TEXT("시간 종료 — 생존 많은 RED"), T.How == ERoundEnd::TimeUp && T.Winner == 0);
	TestEqual(TEXT("시간 종료 — 생존 같으면 재대결"), DecideTimeUp(2, 2).Winner, -1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFPGTeamBaseTest, "FPG.Gameplay.TeamBattle.Base",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FFPGTeamBaseTest::RunTest(const FString&)
{
	const FVector C(1000.0, 2000.0, 50000.0);
	TestTrue(TEXT("가운데"), FPGTeamBattle::IsInsideBase(C, C, 25000.0, 15000.0));
	TestTrue(TEXT("반경 안 + 두께 안"), FPGTeamBattle::IsInsideBase(C + FVector(20000.0, 0, 14000.0), C, 25000.0, 15000.0));
	TestFalse(TEXT("반경 밖"), FPGTeamBattle::IsInsideBase(C + FVector(26000.0, 0, 0), C, 25000.0, 15000.0));
	TestFalse(TEXT("너무 높음"), FPGTeamBattle::IsInsideBase(C + FVector(0, 0, 16000.0), C, 25000.0, 15000.0));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFPGTeamItemsTest, "FPG.Gameplay.TeamBattle.Items",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FFPGTeamItemsTest::RunTest(const FString&)
{
	UFPGDataRegistry* Reg = LoadTeamRegistry(*this);
	const TArray<FName> Pool = FPGTeamBattle::SelectableItems(*Reg);
	TestTrue(TEXT("고를 아이템이 2개 이상"), Pool.Num() >= 2);
	for (const FName& Id : Pool)
	{
		const FFPGItemRow* Row = Reg->FindItem(Id);
		TestTrue(*FString::Printf(TEXT("%s 은 기총·레이스 전용이 아님"), *Id.ToString()), Row && FPGTeamBattle::IsSelectableItem(*Row));
	}
	const TArray<FName> Def = FPGTeamBattle::DefaultItems(*Reg, 2);
	TestTrue(TEXT("기본 아이템 2개 유효"), FPGTeamBattle::IsValidItemSet(*Reg, Def, 2));
	if (Pool.Num() >= 2)
	{
		TestFalse(TEXT("같은 것 두 개는 거부"), FPGTeamBattle::IsValidItemSet(*Reg, { Pool[0], Pool[0] }, 2));
		TestFalse(TEXT("1개는 거부"), FPGTeamBattle::IsValidItemSet(*Reg, { Pool[0] }, 2));
		TestTrue(TEXT("서로 다른 두 개 통과"), FPGTeamBattle::IsValidItemSet(*Reg, { Pool[0], Pool[1] }, 2));
	}
	const FFPGModeRow* Mode = Reg->FindMode(FPGTeamBattle::ModeId());
	if (TestNotNull(TEXT("DT_Mode BattleTeam"), Mode))
	{
		TestEqual(TEXT("5:5"), Mode->TeamSize, 5);
		TestEqual(TEXT("4선승"), Mode->RoundsToWin, 4);
		TestEqual(TEXT("7판"), Mode->MaxRounds, 7);
		TestEqual(TEXT("판당 10분"), Mode->TimeLimitSec, 600.f);
		TestEqual(TEXT("선택 1분"), Mode->SelectSec, 60.f);
		TestEqual(TEXT("판 사이 15초"), Mode->IntermissionSec, 15.f);
		TestEqual(TEXT("최초 아이템 2개"), Mode->StartItemCount, 2);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFPGTeamDotTextTest, "FPG.Gameplay.TeamBattle.DotText",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FFPGTeamDotTextTest::RunTest(const FString&)
{
	int32 W = 0;
	const TArray<FIntPoint> Dots = FPGTeamBattle::DotText(TEXT("VICTORY"), W);
	TestEqual(TEXT("7글자 × 6칸 − 끝 빈칸"), W, 7 * 6 - 1);
	TestTrue(TEXT("점이 충분함"), Dots.Num() > 7 * 8);
	bool bInside = true;
	for (const FIntPoint& D : Dots) { bInside &= D.X >= 0 && D.X < W && D.Y >= 0 && D.Y < 7; }
	TestTrue(TEXT("모든 점이 글자판 안"), bInside);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFPGTeamRoomSelectTest, "FPG.Net.Room.TeamSelect",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FFPGTeamRoomSelectTest::RunTest(const FString&)
{
	UGameInstance* GI = NewObject<UGameInstance>(GetTransientPackage());
	UFPGRoomSubsystem* Room = NewObject<UFPGRoomSubsystem>(GI);
	int32 Starts = 0;
	Room->OnStartMatch.AddLambda([&Starts]() { ++Starts; });
	Room->BotPickDelay = 2.f;

	const FString Me = TEXT("local");
	Room->CreateLocalRoom(Me, TEXT("Ace"), TEXT("AIRCRAFT_FALCON"), TEXT("BattleFFA"), TEXT("MAP_SEOUL"), 1);
	TestTrue(TEXT("팀전으로 변경"), Room->RequestChangeMode(Me, FPGTeamBattle::ModeId(), 0) == EFPGRoomReject::None);
	TestEqual(TEXT("10명으로 채움"), Room->GetState().Players.Num(), 10);
	TestEqual(TEXT("RED 5"), Room->CountTeam(0), 5);
	TestEqual(TEXT("BLUE 5"), Room->CountTeam(1), 5);

	Room->Advance(10.f);   // 봇 준비
	TestTrue(TEXT("내 준비"), Room->RequestSetReady(Me, true, Room->GetState().SettingsVersion) == EFPGRoomReject::None);
	Room->Advance(0.1f);
	TestTrue(TEXT("전원 준비 → 출격 준비 화면"), Room->GetState().Lock == EFPGRoomLock::Selecting);
	TestEqual(TEXT("선택 시간 1분 (데이터 없으면 기본 60)"), Room->GetState().SelectTotal, 60.f);
	TestTrue(TEXT("선택 중 준비 해제 거부"), Room->RequestSetReady(Me, false, Room->GetState().SettingsVersion) != EFPGRoomReject::None);

	Room->Advance(30.f);   // 봇 모두 확정
	TestEqual(TEXT("내가 확정 전엔 출발 안 함"), Starts, 0);
	TestTrue(TEXT("내 확정"), Room->RequestConfirmPick(Me) == EFPGRoomReject::None);
	TestTrue(TEXT("확정 뒤 변경 거부"), Room->RequestSetPick(Me, NAME_None, TEXT("AIRCRAFT_FALCON"), {}) != EFPGRoomReject::None);
	Room->Advance(0.1f);
	TestEqual(TEXT("전원 확정이면 1분을 기다리지 않고 출발"), Starts, 1);
	TestTrue(TEXT("IN_GAME"), Room->GetState().Lock == EFPGRoomLock::InGame);
	const FFPGRoomPlayer* P = Room->FindPlayer(Me);
	TestTrue(TEXT("내 선택이 채워짐"), P && !P->AircraftId.IsNone() && !P->PilotId.IsNone());
	return true;
}

#endif
