// FPG — 전투 개인전 진행 (docs/04 §4.4, docs/06 §6.5) + 자동 테스트.
//
// 하는 일 (서버)
//   - 코인·랜덤박스·상점 배치 (AFPGPickupField)
//   - 상대 봇 스폰, 격추 귀속·크레딧(CREDIT_PER_KILL)·목숨·부활(DT_Mode BattleFFA)
//   - 격추 보상: 격추한 쪽이 상대 아이템 1개를 받음 (docs/06 §6.4, KILL_DROP_ITEM)
//   - 경기 종료 → 순위 + 보고서
//
// 자동 테스트 (`-FPGMatchTest`)
//   1) 아이템 실험실 — 정지시킨 표적에게 아이템 16종을 하나씩 써서 효과를 수치로 판정 (PASS/FAIL)
//   2) 실전 — 플레이어도 자동 조종으로 봇 3기와 파밍·쇼핑·교전, 장면마다 스크린샷
//   3) 보고서 Saved/Logs/FPGMatchReport_<맵>.txt 를 쓰고 종료

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "FPGMatchDirector.generated.h"

class AFPGAircraftPawn;
class AFPGPickupField;
class ACameraActor;

UCLASS(NotPlaceable)
class FPG_API AFPGMatchDirector : public AActor
{
	GENERATED_BODY()

public:
	AFPGMatchDirector();
	virtual void Tick(float DeltaSeconds) override;

	/** 경기 시작. Player = 사람 기체. bTest = 자동 테스트(실험실 → 실전 → 종료). */
	void StartMatch(AFPGAircraftPawn* InPlayer, int32 BotCount, float TimeLimitOverride, bool bTest, bool bRunLab);

	static AFPGMatchDirector* Get(UWorld* World);

	/** HUD 표시용. */
	float GetTimeLeft() const;
	int32 GetAliveCount() const;
	int32 GetLivesLeft(const AFPGAircraftPawn* Pawn) const;
	bool IsLabRunning() const { return bLabRunning; }
	/** 개발용 — 지금 상태로 경기를 끝냅니다 (결과 화면 촬영 `-FPGFlowShot`). */
	void DevEndMatch() { EndMatch(TEXT("개발용 종료")); }

	/**
	 * 지금 순위표 (D-72) — 경기 중 스코어보드(Tab)와 결과 화면이 같은 줄을 씁니다.
	 * 순위: 생존 > 남은 목숨 > 격추. 도움·피해·최고 연속은 UFPGMatchStats 집계에서.
	 */
	TArray<struct FFPGResultRow> BuildScoreRows() const;

	/** 카운트다운이 끝나 경기가 진행 중인가. */
	bool IsRunning() const { return bRunning; }
	const FString& GetBanner() const { return Banner; }

private:
	struct FEntry
	{
		TWeakObjectPtr<AFPGAircraftPawn> Pawn;
		int32 Lives = 3;
		int32 Kills = 0;
		int32 Deaths = 0;
		float DiedAt = -1.f;
		bool bEliminated = false;
		FLinearColor Color = FLinearColor::White;
	};

	AFPGAircraftPawn* SpawnBot(int32 Index, const FVector& Location, const FRotator& Rotation);
	void Register(AFPGAircraftPawn* Pawn, const FLinearColor& Color);
	/** 카운트다운이 끝났을 때 — 대기를 풀고 시계를 시작합니다. */
	void Go();
	/** 경기 결과 → 결과 화면 + 보상 (UFPGMatchFlowSubsystem). */
	void PublishResult(const FString& Reason, const TArray<FEntry>& Sorted);
	void HandleDeath(AFPGAircraftPawn* Victim, AActor* Killer);
	void Respawn(AFPGAircraftPawn* Pawn);
	FVector RandomSafePoint(FRotator& OutRotation);
	void EndMatch(const FString& Reason);

	// ── 자동 테스트 ──
	void BeginLab();
	/** -FPGHudShot (D-54) — 무기·록온 HUD 를 조종석 시점으로 차례로 촬영하고 종료. */
	void BeginHudShot();
	/** -FPGViewShot (D-57) — 추적·조종석 시점을 같은 자리에서 촬영(평비행·롤·조준경·격추·부활)하고 종료. */
	void BeginViewShot();
	/** -FPGFxShot (D-67) — 아이템 사용·폭발 효과만 가까이서 차례로 촬영하고 종료 (HUD 없음). */
	void BeginFxShot();
	void BeginBattle();
	void Step(float Delay, TFunction<void()> Fn);
	void RunNextStep();
	void Shot(const FString& Name, bool bUI);
	void ActionShot(AActor* Subject, const FString& Name);
	void LabCase(const FString& Name, FName ItemId, TFunction<void()> Setup, float Wait, TFunction<FString()> Check, float ShotAt);
	void LabPose(AFPGAircraftPawn* Pawn, const FVector& Location, const FRotator& Rotation);
	void LabGive(AFPGAircraftPawn* Pawn, FName ItemId);
	void LabResult(const FString& Name, bool bPass, const FString& Detail);
	void ViewFrom(const FVector& Location, const FVector& LookAt);
	void ViewPlayer();

	TWeakObjectPtr<AFPGAircraftPawn> Player;
	TArray<FEntry> Entries;
	TWeakObjectPtr<AFPGPickupField> Field;
	TWeakObjectPtr<ACameraActor> Camera;

	float StartTime = 0.f;
	float TimeLimit = 360.f;
	float RespawnDelay = 8.f;
	float CountdownSec = 3.f;
	int32 StartLives = 3;
	bool bRunning = false;
	bool bTestMode = false;
	bool bLabRunning = false;
	int32 BotsToSpawn = 3;
	FString MapId;
	FString Banner;

	// 테스트 진행
	struct FStep { float Delay; TFunction<void()> Fn; };
	TArray<FStep> Steps;
	FTimerHandle StepTimer;
	TArray<FString> LabLines;
	int32 LabPass = 0;
	int32 LabFail = 0;
	int32 ShotIndex = 0;
	float NextPilotShot = 0.f;
	float LastActionShot = -100.f;
	int32 SeenEvents = 0;
	TSet<FString> ShotKeys;
	TWeakObjectPtr<AFPGAircraftPawn> Dummy;
	FVector LabOrigin = FVector::ZeroVector;
	float LabValue = 0.f;
	FVector LabVector = FVector::ZeroVector;
	FTimerHandle GunTimer;
};
