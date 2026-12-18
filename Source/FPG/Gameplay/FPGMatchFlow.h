// FPG — 한 경기의 흐름 단계 (docs/09 §9.1: 로딩 → 카운트다운 → 인게임 → 결과).
//
//   Free       — 경기 규칙 없이 나는 중 (거리 도전 자유 비행, 콘솔 테스트)
//   Countdown  — 3·2·1 (DT_Mode.CountdownSec). 모든 기체가 제자리에서 대기
//   Playing    — 경기 진행
//   Finished   — 결과 화면
//
// 월드 서브시스템이라 레벨이 바뀌면 같이 사라집니다. HUD(AFPGHUD)가 단계가 바뀔 때 화면을 바꿉니다.
//
// 🔴 P3 — 단계와 결과는 서버(매치 진행자)가 정합니다. 화면은 읽기만 합니다.
//    M3 에서는 이 상태가 GameState 로 옮겨져 복제됩니다 (클라이언트가 스스로 시작하지 않음).

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Core/Services/FPGProgression.h"
#include "FPGMatchFlow.generated.h"

/** 결과 화면 한 줄. */
struct FFPGResultRow
{
	FString Name;
	FName AircraftId;
	int32 Kills = 0;
	int32 Deaths = 0;
	/** 도움 · 상대에게 준 피해 · 최고 연속 격추 단계 (D-72, UFPGMatchStats 집계). */
	int32 Assists = 0;
	float Damage = 0.f;
	int32 BestMulti = 0;
	/** 팀전만 — 팀(0 RED · 1 BLUE, 개인전 −1) · 조종사 · 역할 · 본부 골인. */
	int32 Team = -1;
	FName PilotId;
	FName RoleId;
	int32 Captures = 0;
	int32 LivesLeft = 0;
	int32 Credits = 0;
	bool bEliminated = false;
	bool bIsPlayer = false;
	FLinearColor Color = FLinearColor::White;
};

/** 경기 결과 — 결과 화면이 그대로 그립니다. */
struct FFPGMatchResult
{
	FString Reason;
	float DurationSec = 0.f;
	FName MapId;
	FName ModeId;
	/** 순위 순. */
	TArray<FFPGResultRow> Rows;
	/** 1 부터. 0 = 플레이어 없음. */
	int32 PlayerRank = 0;
	bool bHasRewards = false;
	FFPGMatchRewards Rewards;
};

UENUM()
enum class EFPGMatchPhase : uint8
{
	Free,
	Countdown,
	Playing,
	Finished,
};

UCLASS()
class FPG_API UFPGMatchFlowSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	static UFPGMatchFlowSubsystem* Get(const UObject* WorldContext);

	EFPGMatchPhase GetPhase() const { return Phase; }

	/**
	 * 카운트다운을 시작합니다. Seconds 가 0 이하면 OnGo 를 바로 부릅니다.
	 * 월드 시간 기준이라 일시정지하면 같이 멈춥니다.
	 * @param Subtitle 숫자 아래 한 줄 (모드 · 맵)
	 */
	void BeginCountdown(float Seconds, const FText& Subtitle, TFunction<void()> OnGo);

	/** 카운트다운 남은 시간 (초). 0 이면 끝. "GO" 표시는 Playing 진입 후 GoShownAt 으로. */
	float GetCountdownRemaining() const;
	float GetCountdownTotal() const { return CountdownTotal; }
	const FText& GetCountdownSubtitle() const { return CountdownSubtitle; }
	/** Playing 으로 바뀐 월드 시각 (GO! 표시용). */
	float GetPlayingSince() const { return PlayingSince; }

	/** 카운트다운 없이 바로 경기 시작 (자동 테스트). */
	void MarkPlaying();

	/** 경기 종료 — 결과를 저장하고 OnFinished 를 알립니다. */
	void FinishMatch(FFPGMatchResult&& Result);
	const FFPGMatchResult& GetResult() const { return Result; }

	FSimpleMulticastDelegate OnCountdownStarted;
	FSimpleMulticastDelegate OnPlaying;
	FSimpleMulticastDelegate OnFinished;

private:
	void HandleGo();

	EFPGMatchPhase Phase = EFPGMatchPhase::Free;
	float CountdownEnd = 0.f;
	float CountdownTotal = 0.f;
	float PlayingSince = -100.f;
	FText CountdownSubtitle;
	TFunction<void()> PendingGo;
	FTimerHandle GoTimer;
	FFPGMatchResult Result;
};
