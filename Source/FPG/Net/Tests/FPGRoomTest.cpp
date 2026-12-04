// FPG — 방 잠금·검증 규칙 테스트 (docs/08 §8.4, docs/04 §4.6).
//   1) 방장만 설정 변경, 버전이 다르면 거부, 변경하면 버전++ · 전원 준비 해제 · 토스트
//   2) 전원 준비(2인 이상) = LOCKED → 설정 변경 거부, 준비 해제하면 다시 OPEN
//   3) START 는 LOCKED 에서만 → STARTING → 5초 뒤 IN_GAME + OnStartMatch
//   4) 경합: 설정이 바뀐 뒤 옛 버전으로 준비 → 거부 + READY_REJECTED 토스트

#include "Misc/AutomationTest.h"
#include "Net/FPGRoomSubsystem.h"
#include "Engine/GameInstance.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFPGRoomRulesTest, "FPG.Net.Room.Rules",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FFPGRoomRulesTest::RunTest(const FString&)
{
	UGameInstance* GI = NewObject<UGameInstance>(GetTransientPackage());
	UFPGRoomSubsystem* Room = NewObject<UFPGRoomSubsystem>(GI);   // Initialize 를 부르지 않음 — 티커 없이 Advance 로 직접 진행

	TArray<FName> Toasts;
	Room->OnToast.AddLambda([&Toasts](const FFPGRoomToast& T) { Toasts.Add(T.Type); });
	int32 Starts = 0;
	Room->OnStartMatch.AddLambda([&Starts]() { ++Starts; });

	const FString Me = TEXT("local");
	Room->CreateLocalRoom(Me, TEXT("Ace"), TEXT("AIRCRAFT_FALCON"), TEXT("BattleFFA"), TEXT("MAP_SEOUL"), 2);
	TestEqual(TEXT("방장 + 봇 2"), Room->GetState().Players.Num(), 3);
	TestTrue(TEXT("내가 방장"), Room->IsLocalHost());
	TestTrue(TEXT("처음엔 OPEN"), Room->GetState().Lock == EFPGRoomLock::Open);

	// 1) 검증
	TestTrue(TEXT("방장 아님 거부"), Room->RequestChangeMap(TEXT("bot-1"), TEXT("MAP_TOKYO"), 0) == EFPGRoomReject::NotHost);
	TestTrue(TEXT("옛 버전 거부"), Room->RequestChangeMap(Me, TEXT("MAP_TOKYO"), 7) == EFPGRoomReject::StaleVersion);
	Room->Advance(10.f);   // 봇 준비
	TestTrue(TEXT("봇 준비됨"), Room->FindPlayer(TEXT("bot-1"))->bReady);
	TestTrue(TEXT("맵 변경 통과"), Room->RequestChangeMap(Me, TEXT("MAP_TOKYO"), 0) == EFPGRoomReject::None);
	TestEqual(TEXT("버전 1"), Room->GetState().SettingsVersion, 1u);
	TestFalse(TEXT("변경 뒤 봇 준비 해제"), Room->FindPlayer(TEXT("bot-1"))->bReady);
	TestTrue(TEXT("MAP_CHANGED 토스트"), Toasts.Contains(FName(TEXT("MAP_CHANGED"))));

	// 4) 경합 — 옛 버전(0)으로 준비
	TestTrue(TEXT("옛 버전 준비 거부"), Room->RequestSetReady(Me, true, 0) == EFPGRoomReject::StaleVersion);
	TestTrue(TEXT("READY_REJECTED 토스트"), Toasts.Contains(FName(TEXT("READY_REJECTED"))));

	// 2) 전원 준비 → LOCKED
	TestTrue(TEXT("START 는 준비 전 거부"), Room->RequestStart(Me) == EFPGRoomReject::NotReady);
	Room->Advance(10.f);
	TestTrue(TEXT("내 준비"), Room->RequestSetReady(Me, true, 1) == EFPGRoomReject::None);
	TestTrue(TEXT("전원 준비 = LOCKED"), Room->GetState().Lock == EFPGRoomLock::Locked);
	TestTrue(TEXT("LOCKED 에서 모드 변경 거부"), Room->RequestChangeMode(Me, TEXT("SpeedSolo"), 1) == EFPGRoomReject::Locked);
	TestTrue(TEXT("준비 해제"), Room->RequestSetReady(Me, false, 1) == EFPGRoomReject::None);
	TestTrue(TEXT("다시 OPEN"), Room->GetState().Lock == EFPGRoomLock::Open);

	// 3) 시작
	Room->RequestSetReady(Me, true, 1);
	TestTrue(TEXT("START 통과"), Room->RequestStart(Me) == EFPGRoomReject::None);
	TestTrue(TEXT("STARTING"), Room->GetState().Lock == EFPGRoomLock::Starting);
	TestTrue(TEXT("STARTING 중 준비 해제 거부"), Room->RequestSetReady(Me, false, 1) == EFPGRoomReject::Locked);
	Room->Advance(UFPGRoomSubsystem::StartDelaySec - 0.5f);
	TestEqual(TEXT("5초 전에는 출발 안 함"), Starts, 0);
	Room->Advance(1.f);
	TestEqual(TEXT("출발 1회"), Starts, 1);
	TestTrue(TEXT("IN_GAME"), Room->GetState().Lock == EFPGRoomLock::InGame);

	Room->ReturnToRoom();
	TestTrue(TEXT("복귀하면 OPEN"), Room->GetState().Lock == EFPGRoomLock::Open);
	TestFalse(TEXT("복귀하면 준비 해제"), Room->FindPlayer(Me)->bReady);

	// 1인 방은 전원 준비여도 잠기지 않음 (최소 2인)
	Room->CreateLocalRoom(Me, TEXT("Ace"), TEXT("AIRCRAFT_FALCON"), TEXT("BattleFFA"), TEXT("MAP_SEOUL"), 0);
	Room->RequestSetReady(Me, true, 0);
	TestTrue(TEXT("1인은 OPEN"), Room->GetState().Lock == EFPGRoomLock::Open);
	return true;
}

#endif
