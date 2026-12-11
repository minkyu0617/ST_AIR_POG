// FPG — 관전석 규칙 테스트 (D-62, 사용자 요구 2026-12-07: 관전자 최대 4명).
//   1) 팀전 방에서만 관전 가능 · 관전하면 내 선수 자리는 같은 팀 봇이 채움 (5:5 유지)
//   2) 관전석은 최대 4명 — 5번째는 거부
//   3) 관전자는 준비·출격 준비와 무관 — 선수 전원 준비면 잠기고, 선택이 끝나면 관전자를 뺀 10명으로 출격
//   4) 선수로 돌아오면 봇 하나가 빠지고 그 팀 자리에 앉음
//   5) 다른 모드로 바뀌면 관전석이 비고 사람은 선수 자리로

#include "Misc/AutomationTest.h"
#include "Net/FPGRoomSubsystem.h"
#include "Gameplay/FPGTeamBattle.h"
#include "Engine/GameInstance.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFPGRoomSpectatorTest, "FPG.Net.Room.Spectators",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FFPGRoomSpectatorTest::RunTest(const FString&)
{
	UGameInstance* GI = NewObject<UGameInstance>(GetTransientPackage());
	UFPGRoomSubsystem* Room = NewObject<UFPGRoomSubsystem>(GI);   // 티커 없이 Advance 로 직접 진행
	int32 Starts = 0;
	Room->OnStartMatch.AddLambda([&Starts]() { ++Starts; });
	const FString Me = TEXT("local");

	// 1) 개인전에서는 관전 불가
	Room->CreateLocalRoom(Me, TEXT("Ace"), TEXT("AIRCRAFT_FALCON"), TEXT("BattleFFA"), TEXT("MAP_SEOUL"), 3);
	TestTrue(TEXT("개인전 관전 거부"), Room->RequestSpectate(Me) == EFPGRoomReject::Unsupported);
	TestTrue(TEXT("개인전 가짜 관전자 거부"), Room->RequestAddSpectatorBot(Me, 0) == EFPGRoomReject::Unsupported);

	TestTrue(TEXT("팀전으로"), Room->RequestChangeMode(Me, FPGTeamBattle::ModeId(), 0) == EFPGRoomReject::None);
	const int32 Size = Room->GetTeamSize();
	TestEqual(TEXT("5:5 채움"), Room->GetState().Players.Num(), Size * 2);

	TestTrue(TEXT("관전 통과"), Room->RequestSpectate(Me) == EFPGRoomReject::None);
	TestTrue(TEXT("나는 관전자"), Room->IsLocalSpectator());
	TestNull(TEXT("선수 목록에서 빠짐"), Room->FindPlayer(Me));
	TestEqual(TEXT("선수는 여전히 10"), Room->GetState().Players.Num(), Size * 2);
	TestTrue(TEXT("5:5 유지"), Room->IsTeamFull());
	TestTrue(TEXT("관전자도 방장"), Room->IsLocalHost());
	TestTrue(TEXT("관전자는 준비 못 함"), Room->RequestSetReady(Me, true, Room->GetState().SettingsVersion) == EFPGRoomReject::NoRoom);
	TestTrue(TEXT("이미 관전 중이면 다시 관전 거부"), Room->RequestSpectate(Me) == EFPGRoomReject::NoRoom);

	// 2) 최대 4명 (나 + 가짜 3)
	uint32 V = Room->GetState().SettingsVersion;
	for (int32 i = 0; i < UFPGRoomSubsystem::MaxSpectators - 1; ++i)
	{
		TestTrue(TEXT("가짜 관전자"), Room->RequestAddSpectatorBot(Me, V) == EFPGRoomReject::None);
	}
	TestEqual(TEXT("관전석 4"), Room->GetState().Spectators.Num(), UFPGRoomSubsystem::MaxSpectators);
	TestTrue(TEXT("5번째 관전자 거부"), Room->RequestAddSpectatorBot(Me, V) == EFPGRoomReject::Unsupported);
	TestTrue(TEXT("방장 아니면 거부"), Room->RequestRemoveSpectatorBot(TEXT("bot-1"), V) == EFPGRoomReject::NotHost);
	TestTrue(TEXT("가짜 관전자 빼기"), Room->RequestRemoveSpectatorBot(Me, V) == EFPGRoomReject::None);
	TestEqual(TEXT("관전석 3"), Room->GetState().Spectators.Num(), 3);
	TestEqual(TEXT("관전은 설정 변경이 아님 — 버전 그대로"), Room->GetState().SettingsVersion, V);

	// 4) 선수로 돌아오기 — 같은 팀 자리
	TestTrue(TEXT("선수로 참가"), Room->RequestPlay(Me) == EFPGRoomReject::None);
	TestNotNull(TEXT("선수 목록에 있음"), Room->FindPlayer(Me));
	if (const FFPGRoomPlayer* P = Room->FindPlayer(Me)) { TestTrue(TEXT("팀 0/1"), P->Team == 0 || P->Team == 1); }
	TestFalse(TEXT("관전자 아님"), Room->IsLocalSpectator());
	TestEqual(TEXT("선수 10 유지"), Room->GetState().Players.Num(), Size * 2);
	TestTrue(TEXT("5:5 유지 (복귀)"), Room->IsTeamFull());
	TestTrue(TEXT("가짜 관전자는 남음"), Room->GetState().Spectators.Num() == 2);
	TestTrue(TEXT("관전자 아닌 사람의 선수 참가 거부"), Room->RequestPlay(Me) == EFPGRoomReject::NoRoom);

	// 3) 관전한 채로 경기 — 선수 전원(봇) 준비 → 출격 준비 → 출격. 관전자는 선택 대상 아님
	Room->RequestSpectate(Me);
	Room->BotPickDelay = 0.5f;
	Room->SelectSecOverride = 30.f;
	Room->Advance(10.f);   // 봇 준비 → LOCKED → 다음 틱에 Selecting
	Room->Advance(0.01f);
	TestTrue(TEXT("관전자 빼고 전원 준비 → 출격 준비"), Room->GetState().Lock == EFPGRoomLock::Selecting || Room->GetState().Lock == EFPGRoomLock::InGame);
	TestTrue(TEXT("출격 준비 중 관전 바꾸기 거부"), Room->RequestPlay(Me) == EFPGRoomReject::Locked);
	for (int32 i = 0; i < 20 && Starts == 0; ++i) { Room->Advance(0.5f); }
	TestEqual(TEXT("출격 1회"), Starts, 1);
	TestTrue(TEXT("IN_GAME"), Room->GetState().Lock == EFPGRoomLock::InGame);
	TestTrue(TEXT("경기 중에도 관전자"), Room->IsLocalSpectator());
	Room->ReturnToRoom();
	TestTrue(TEXT("복귀 뒤에도 관전석 유지"), Room->IsLocalSpectator());

	// 5) 개인전으로 바꾸면 관전석이 비고 나는 선수로
	TestTrue(TEXT("개인전으로"), Room->RequestChangeMode(Me, TEXT("BattleFFA"), Room->GetState().SettingsVersion) == EFPGRoomReject::None);
	TestEqual(TEXT("관전석 비움"), Room->GetState().Spectators.Num(), 0);
	TestNotNull(TEXT("나는 선수로"), Room->FindPlayer(Me));
	TestTrue(TEXT("선수 10 이하"), Room->GetState().Players.Num() <= UFPGRoomSubsystem::MaxPlayers);
	return true;
}

#endif
