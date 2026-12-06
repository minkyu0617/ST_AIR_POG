// FPG — 팀전 역할 테스트 (D-40).
//
//   Table   DT_TeamRole 5종 · 순서 · 역할 무기가 DT_Item 의 Role 분류 · 골인 가능 역할은 선봉 하나
//   Detect  탐지 규칙 — 일반 범위 · 정찰 범위 · 부분 스텔스(선봉) · 완전 스텔스(암살)
//   Room    선택 화면 역할 — 팀마다 5역할이 겹치지 않게 채움 · 봇과 바꾸기 · 확정한 팀원 역할은 거부

#include "Misc/AutomationTest.h"
#include "Gameplay/FPGTeamBattle.h"
#include "Core/Services/FPGDataRegistry.h"
#include "Core/Types/FPGDataRowTypes.h"
#include "Net/FPGRoomSubsystem.h"

#include "Engine/GameInstance.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	UFPGDataRegistry* LoadRoleRegistry(FAutomationTestBase& Test)
	{
		UGameInstance* GI = NewObject<UGameInstance>(GetTransientPackage());
		UFPGDataRegistry* Reg = NewObject<UFPGDataRegistry>(GI);
		TArray<FString> Problems;
		Reg->LoadFromDirectory(UFPGDataRegistry::GetDefaultDataDirectory(), Problems);
		for (const FString& P : Problems) { Test.AddError(P); }
		return Reg;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFPGTeamRoleTableTest, "FPG.Gameplay.TeamRole.Table",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FFPGTeamRoleTableTest::RunTest(const FString&)
{
	UFPGDataRegistry* Reg = LoadRoleRegistry(*this);
	const TArray<FName> Ids = Reg->GetTeamRoleIds();
	TestEqual(TEXT("역할 5종 (팀 5명)"), Ids.Num(), 5);
	int32 Capture = 0, LastOrder = -1;
	for (const FName& Id : Ids)
	{
		const FFPGTeamRoleRow* R = Reg->FindTeamRole(Id);
		if (!TestNotNull(*FString::Printf(TEXT("%s 행"), *Id.ToString()), R)) { continue; }
		TestTrue(TEXT("Order 순 정렬"), R->Order > LastOrder);
		LastOrder = R->Order;
		Capture += R->CanCapture ? 1 : 0;
		TestTrue(TEXT("탐지 반경 > 0"), R->DetectRangeM > 0.f);
		if (!R->RoleItem.IsNone())
		{
			const FFPGItemRow* Item = Reg->FindItem(R->RoleItem);
			TestNotNull(*FString::Printf(TEXT("%s 역할 무기 %s"), *Id.ToString(), *R->RoleItem.ToString()), Item);
			if (Item) { TestTrue(TEXT("역할 무기는 Role 분류 (상점·선택 풀 제외)"), Item->Category == EItemCategory::Role); }
		}
	}
	TestEqual(TEXT("골인할 수 있는 역할은 하나 (선봉)"), Capture, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFPGTeamRoleDetectTest, "FPG.Gameplay.TeamRole.Detect",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FFPGTeamRoleDetectTest::RunTest(const FString&)
{
	using namespace FPGTeamBattle;
	const float Km = 100000.f;
	const FVector Base(0, 0, 0);
	const TArray<FDetectObserver> Fighter = { { FVector(50 * Km, 0, 0), 10 * Km, false } };
	const TArray<FDetectObserver> Scout   = { { FVector(50 * Km, 0, 0), 50 * Km, true } };

	TestTrue (TEXT("일반 기체: 10 km 안 적 탐지"),        CanTeamDetect({ FVector(58 * Km, 0, 0), 0, 0.f }, Fighter, Base));
	TestFalse(TEXT("일반 기체: 10 km 밖은 못 봄"),         CanTeamDetect({ FVector(62 * Km, 0, 0), 0, 0.f }, Fighter, Base));
	TestTrue (TEXT("정찰기: 50 km 안 탐지"),               CanTeamDetect({ FVector(95 * Km, 0, 0), 0, 0.f }, Scout, Base));
	TestFalse(TEXT("암살(완전 스텔스): 정찰기도 못 봄"),   CanTeamDetect({ FVector(51 * Km, 0, 0), 2, 0.f }, Scout, Base));
	TestFalse(TEXT("암살: 우리 거점 위에서도 못 봄"),      CanTeamDetect({ Base, 2, 2 * Km }, Fighter, Base));
	TestFalse(TEXT("선봉(부분 스텔스): 일반 기체는 못 봄"), CanTeamDetect({ FVector(51 * Km, 0, 0), 1, 2 * Km }, Fighter, Base));
	TestTrue (TEXT("선봉: 정찰기 범위 안이면 보임"),       CanTeamDetect({ FVector(90 * Km, 0, 0), 1, 2 * Km }, Scout, Base));
	TestTrue (TEXT("선봉: 우리 거점 2 km 안이면 보임"),    CanTeamDetect({ FVector(1.5f * Km, 0, 0), 1, 2 * Km }, Fighter, Base));
	TestFalse(TEXT("선봉: 거점 2 km 밖, 정찰 없음"),       CanTeamDetect({ FVector(3 * Km, 0, 0), 1, 2 * Km }, Fighter, Base));
	TestFalse(TEXT("관측 기체가 없으면 못 봄"),             CanTeamDetect({ FVector(1 * Km, 0, 0), 0, 0.f }, {}, Base));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFPGTeamRoleRoomTest, "FPG.Net.Room.TeamRole",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FFPGTeamRoleRoomTest::RunTest(const FString&)
{
	UFPGDataRegistry* Reg = LoadRoleRegistry(*this);
	UGameInstance* GI = NewObject<UGameInstance>(GetTransientPackage());
	UFPGRoomSubsystem* Room = NewObject<UFPGRoomSubsystem>(GI);
	Room->RegistryOverride = Reg;
	Room->BotPickDelay = 20.f;    // 봇이 잠시 고민 중인 상태로 둠
	Room->SelectSecOverride = 1000.f;

	const FString Me = TEXT("local");
	Room->CreateLocalRoom(Me, TEXT("Ace"), TEXT("AIRCRAFT_FALCON"), TEXT("BattleFFA"), TEXT("MAP_SEOUL"), 1);
	Room->RequestChangeMode(Me, FPGTeamBattle::ModeId(), 0);
	Room->Advance(10.f);
	Room->RequestSetReady(Me, true, Room->GetState().SettingsVersion);
	Room->Advance(0.1f);
	if (!TestTrue(TEXT("출격 준비 화면"), Room->GetState().Lock == EFPGRoomLock::Selecting)) { return false; }

	auto CheckUnique = [&](const TCHAR* When)
	{
		for (int32 T = 0; T < 2; ++T)
		{
			TSet<FName> Seen;
			for (const FFPGRoomPlayer& P : Room->GetState().Players)
			{
				if (P.Team != T) { continue; }
				TestFalse(*FString::Printf(TEXT("%s: 역할 비어 있지 않음"), When), P.RoleId.IsNone());
				TestFalse(*FString::Printf(TEXT("%s: 팀 %d 역할 겹침 없음"), When, T), Seen.Contains(P.RoleId));
				Seen.Add(P.RoleId);
			}
		}
	};
	CheckUnique(TEXT("시작"));

	const int32 MyTeam = Room->FindPlayer(Me)->Team;
	const FName Before = Room->FindPlayer(Me)->RoleId;
	FName Other = NAME_None;
	for (const FName& Id : Reg->GetTeamRoleIds()) { if (Id != Before) { Other = Id; break; } }
	TestTrue(TEXT("봇 팀원이 가진 역할로 바꾸기"), Room->RequestSetRole(Me, Other) == EFPGRoomReject::None);
	TestEqual(TEXT("내 역할 바뀜"), Room->FindPlayer(Me)->RoleId, Other);
	CheckUnique(TEXT("바꾼 뒤"));
	TestTrue(TEXT("없는 역할 거부"), Room->RequestSetRole(Me, TEXT("ROLE_NOPE")) == EFPGRoomReject::Unsupported);

	// 봇 하나가 확정하면 그 역할은 뺏을 수 없음
	FName BotRole = NAME_None;
	for (int32 Step = 0; Step < 200 && BotRole.IsNone(); ++Step)
	{
		Room->Advance(0.5f);
		for (const FFPGRoomPlayer& P : Room->GetState().Players) { if (P.bBot && P.Team == MyTeam && P.bPicked) { BotRole = P.RoleId; break; } }
	}
	TestTrue(TEXT("아직 선택 중"), Room->GetState().Lock == EFPGRoomLock::Selecting);
	TestFalse(TEXT("확정한 봇 팀원이 생김"), BotRole.IsNone());
	TestTrue(TEXT("확정한 팀원의 역할은 거부"), Room->RequestSetRole(Me, BotRole) == EFPGRoomReject::Taken);
	return true;
}

#endif
