// FPG — 챌린지 모드 진행자 (D-74, docs/23).
//
// 하는 일 (서버)
//   - 목숨 1개. 카운트다운 뒤 적이 끝없이 생겨나고, 시간이 갈수록 동시 적 수·체력·생성 속도가 오릅니다
//     (위협 곡선 FPGChallenge::ThreatAt, 수치 DT_CombatTuning CHL_*). 주기마다 에이스(체력 ×CHL_ACE_HP_MULT)가 섞입니다.
//   - 격추 CHL_ITEM_EVERY_KILLS 회마다 아이템 1개 보급 (피하기만 해서는 무기가 마름 → 싸울 이유).
//   - 기록: 생존 시간 · 격추 수 · 최고 위협 단계. 판 내내 리플레이(기체 궤적)를 녹화합니다.
//   - 격추되면 끝 → 기록 제출(UFPGChallengeSubsystem: 주/월/년 순위 · 명예의 전당) → 보상 → 결과 화면.
//
// 자동 테스트 (`-FPGChallengeTest`, `-FPGChallengeTime=60`)
//   플레이어도 자동 조종, 정해진 시간을 버티면 끝냅니다. 기록 DB 는 건드리지 않고(순위만 계산),
//   리플레이를 저장 → 다시 읽어 같은지 확인하고 "챌린지 보고서"를 로그에 쓴 뒤 종료합니다. `Tools/run_challenge.ps1`.
//
// 🔴 P3 — 기록·보상은 여기서만 정하고, 순위는 기록 저장소(백엔드)가 정합니다. 화면은 읽기만 합니다.
// 🔴 P5 — 곡선·보급 수치는 DT_CombatTuning CHL_*.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Core/Services/FPGChallengeRecords.h"
#include "Core/Services/FPGProgression.h"
#include "Gameplay/FPGChallenge.h"
#include "FPGChallengeDirector.generated.h"

class AFPGAircraftPawn;

UCLASS(NotPlaceable)
class FPG_API AFPGChallengeDirector : public AActor
{
	GENERATED_BODY()

public:
	AFPGChallengeDirector();
	virtual void Tick(float DeltaSeconds) override;

	static AFPGChallengeDirector* Get(UWorld* World);

	void StartChallenge(AFPGAircraftPawn* InPlayer, bool bTest);

	enum class EStage : uint8 { None, Countdown, Playing, Ending, Finished };

	struct FOutcome
	{
		FText Reason;
		FFPGChallengeRun Run;
		bool bSubmitted = false;
		FFPGChallengeSubmitResult Submit;
		bool bHasRewards = false;
		FFPGMatchRewards Rewards;
		/** 리플레이가 저장됐는가 (명예의 전당 · 개인 최고 · 최근 기록이면 남음). */
		bool bReplaySaved = false;
	};

	// ── 화면용 조회 ──
	EStage GetStage() const { return Stage; }
	float GetElapsed() const;
	int32 GetKills() const { return Kills; }
	FPGChallenge::FThreat GetThreat() const { return Threat; }
	int32 GetEnemiesAlive() const;
	/** 시작할 때의 개인 최고 기록 (초, 없으면 0) — HUD 가 "최고 기록까지" 를 그립니다. */
	float GetBestAtStart() const { return BestAtStart; }
	/** 이번 기간(주간) 1위 기록 (초, 없으면 0). */
	float GetWeekTopAtStart() const { return WeekTopAtStart; }
	const FOutcome& GetOutcome() const { return Outcome; }
	AFPGAircraftPawn* GetPlayer() const { return Player.Get(); }
	/** 방금 위협 단계가 올랐으면 그 시각 (HUD 알림). */
	float GetThreatUpAt() const { return ThreatUpAt; }
	/** 마지막 보급 아이템과 그 시각 (HUD 알림). */
	FName GetLastSupply(float& OutAt) const { OutAt = SupplyAt; return LastSupply; }
	bool IsTestMode() const { return bTestMode; }

	struct FMark
	{
		FVector Location = FVector::ZeroVector;
		float Yaw = 0.f;
		bool bAce = false;
		TWeakObjectPtr<AActor> Pawn;
	};
	void GetMarks(TArray<FMark>& Out) const;

	/** 개발용 — 지금 상태로 끝냅니다. */
	void DevFinish();

private:
	struct FActor
	{
		TWeakObjectPtr<AFPGAircraftPawn> Pawn;
		FString Name;
		bool bAlive = true;
		bool bAce = false;
		/** 리플레이 기체 번호 (FFPGReplay::Actors 의 자리). */
		uint16 ReplayId = 0;
	};

	void Go();
	void TickPlaying(float DeltaSeconds);
	void SpawnEnemy(bool bAce);
	void UpdateBotGoals();
	void HandleDeath(int32 Index, AActor* Killer);
	void RemoveActor(int32 Index, bool bExplode);
	void GiveSupply();
	void Finish(const FText& Reason);
	void Publish();

	// 리플레이
	uint16 AddReplayActor(AFPGAircraftPawn* Pawn, const FString& Name, bool bPlayer, bool bAce);
	void SampleReplay(float T);

	// 자동 테스트
	void Shot(const FString& Name);
	void WriteReport();

	float Tune(const TCHAR* Key, float Fallback) const;

	TWeakObjectPtr<AFPGAircraftPawn> Player;
	TArray<FActor> Actors;
	EStage Stage = EStage::None;
	FPGChallenge::FTuning Curve;
	FPGChallenge::FThreat Threat;
	FString MapId;
	FString RunId;
	float StartTime = 0.f;
	float EndTime = 0.f;
	float NextSpawnAt = 0.f;
	float NextAceAt = -1.f;
	float NextGoalUpdate = 0.f;
	float NextSampleAt = 0.f;
	float ThreatUpAt = -100.f;
	float SupplyAt = -100.f;
	FName LastSupply;
	double MinZ = 0.0;
	int32 Kills = 0;
	int32 EnemiesSpawned = 0;
	int32 AcesSpawned = 0;
	float BestAtStart = 0.f;
	float WeekTopAtStart = 0.f;
	bool bTestMode = false;
	float TestTimeLimit = 0.f;
	FOutcome Outcome;
	FFPGReplay Replay;
	bool bRecording = false;

	TArray<FString> ReportLines;
	int32 ShotIndex = 0;
};
