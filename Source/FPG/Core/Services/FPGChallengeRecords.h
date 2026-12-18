// FPG — 챌린지 기록 저장소 · 순위 · 명예의 전당 (D-74, docs/23).
//
//   UFPGChallengeSubsystem — 게임 인스턴스 서비스. 판이 끝나면 기록을 제출하고(Submit),
//                            기간별 Top 10(QueryTop)·내 순위를 돌려줍니다. 리플레이 파일도 여기서 관리합니다.
//   IFPGChallengeBackend   — 실제 순위를 매기는 곳. 지금은 이 PC 기록끼리 매기는 FFPGLocalChallengeBackend 하나.
//                            서버(Steam 리더보드 · 자체 서버)가 정해지면 이 인터페이스를 구현해 SetBackend 로 갈아 끼웁니다.
//                            모든 호출은 비동기(완료 콜백) 모양 — 로컬은 바로 부르고, 서버는 응답 때 부릅니다.
//   UFPGChallengeDb        — 로컬 저장 (슬롯 "FPGChallenge"). 프로필 세이브와 분리 — 프로필 버전을 건드리지 않습니다.
//
// 리플레이 보관 규칙 (로컬 디스크를 무한히 쓰지 않게)
//   - 명예의 전당(어느 기간이든 Top 10 에 들었던 기록) · 개인 최고 기록 · 가장 최근 기록 1개만 파일을 남깁니다.
//   - 명예의 전당에서 밀려난 기록은 파일을 지우고 ReplayFile 을 비웁니다 (기록 줄은 남음).
//
// 🔴 P3 — 순위·명예의 전당 여부는 백엔드가 정합니다. 결과 화면은 Submit 결과를 그리기만 합니다.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Gameplay/FPGChallenge.h"
#include "FPGChallengeRecords.generated.h"

/** 기록 제출 결과 — 기간마다 순위 · 전체 기록 수 · 명예의 전당 여부. */
struct FPG_API FFPGChallengeSubmitResult
{
	bool bOk = false;
	FString Error;
	/** 백엔드 이름 (결과 화면 "이 PC 기록 기준" 표시). */
	FText Source;
	bool bOnline = false;
	int32 Rank[FPGChallenge::NumPeriods] = { 0, 0, 0, 0 };
	int32 Total[FPGChallenge::NumPeriods] = { 0, 0, 0, 0 };
	bool bHall[FPGChallenge::NumPeriods] = { false, false, false, false };
	FString PeriodKey[FPGChallenge::NumPeriods];
	bool bPersonalBest = false;
	/** 이번 판 이전 개인 최고 (없으면 0). */
	float PrevBestSec = 0.f;
	bool AnyHall() const { return bHall[0] || bHall[1] || bHall[2]; }
};

/** 순위 백엔드 — 서버 연동은 이것을 구현합니다 (docs/23 §4). */
class FPG_API IFPGChallengeBackend
{
public:
	virtual ~IFPGChallengeBackend() = default;

	virtual FText GetDisplayName() const = 0;
	/** 다른 사용자 기록과 비교하는가 (로컬 = false). */
	virtual bool IsOnline() const = 0;

	/** 기록 제출 — ReplayPath 는 업로드할 리플레이 (없으면 빈 값). bCommit = false 면 저장하지 않고 순위만 계산 (자동 테스트). */
	virtual void Submit(const FFPGChallengeRun& Run, const FString& ReplayPath, bool bCommit, TFunction<void(const FFPGChallengeSubmitResult&)> Done) = 0;
	/** 기간 Top N (순위 순). */
	virtual void QueryTop(FPGChallenge::EPeriod Period, const FString& Key, int32 Count, TFunction<void(const TArray<FFPGChallengeRun>&)> Done) = 0;
	/** 이 기록의 리플레이를 로컬 파일로 받아 줌 (실패하면 빈 경로). */
	virtual void FetchReplay(const FFPGChallengeRun& Run, TFunction<void(const FString& LocalPath)> Done) = 0;
};

/** 로컬 저장 — 기록 목록. */
UCLASS()
class FPG_API UFPGChallengeDb : public USaveGame
{
	GENERATED_BODY()

public:
	static constexpr int32 CurrentVersion = 1;

	/** 반드시 첫 필드 (docs/17 §17.9). */
	UPROPERTY() int32 SaveVersion = CurrentVersion;
	/** 이 PC 에서 낸 기록 전부 (최대 MaxRuns, 넘치면 명예의 전당이 아닌 오래된 것부터 지움). */
	UPROPERTY() TArray<FFPGChallengeRun> Runs;
	/** 이 PC 의 익명 플레이어 ID (자체 서버용, 처음 실행 때 만듦). */
	UPROPERTY() FString PlayerUid;
};

UCLASS()
class FPG_API UFPGChallengeSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	static UFPGChallengeSubsystem* Get(const UObject* WorldContext);

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;

	/** 기간 기준 시간대 (DT_CombatTuning CHL_PERIOD_UTC_OFFSET_H, 기본 9 = 한국 시간). */
	int32 GetUtcOffsetHours() const;
	/** 지금 시각의 기간 키. */
	FString CurrentPeriodKey(FPGChallenge::EPeriod Period) const;

	IFPGChallengeBackend& Backend() const { return *ActiveBackend; }
	/** 서버 백엔드로 교체 (nullptr 이면 로컬로 되돌림). */
	void SetBackend(TSharedPtr<IFPGChallengeBackend> InBackend);

	/** 판 끝 — 기록 제출. 리플레이를 보관 규칙대로 옮기고 정리합니다. */
	void Submit(const FFPGChallengeRun& Run, const FString& ReplayTempPath, bool bCommit, TFunction<void(const FFPGChallengeSubmitResult&)> Done);

	/** 이 PC 기록 (로컬 DB) — 개인 최고 · 판 수 표시. */
	const TArray<FFPGChallengeRun>& GetLocalRuns() const;
	const FFPGChallengeRun* GetPersonalBest() const;
	const FFPGChallengeRun* FindLocalRun(const FString& RunId) const;
	/** 챌린지 맵 — DefaultGame.ini [FPG.Challenge] Map (기본 MAP_SEOUL). 순위가 공정하도록 맵 하나로 고정 (D-74). */
	static FName ChallengeMapId();
	/** 이 PC 의 익명 플레이어 ID. */
	const FString& GetPlayerUid() const;
	/** 내 기록인가 (로컬 기록 또는 서버 기록의 주인 ID 가 나). */
	bool IsMine(const FFPGChallengeRun& Run) const;
	/** 리플레이 파일 경로 (파일 이름 → Saved/Challenge/Replays/…). 서버에서 받은 것은 "Remote/<RunId>.fpgrep". */
	static FString ReplayDir();
	static FString ReplayPath(const FString& FileName);
	/** 녹화 중 임시 파일 (판이 끝나면 Submit 이 옮김). */
	static FString TempReplayPath(const FString& RunId);

	/** 화면이 기간을 고를 때 — 마지막으로 본 기간 (메모리만). */
	FPGChallenge::EPeriod LastViewedPeriod = FPGChallenge::EPeriod::Week;

private:
	friend class FFPGLocalChallengeBackend;

	void LoadDb();
	bool SaveDb();
	/** 보관 규칙에 맞지 않는 리플레이 파일 삭제 (Keep = 이번 판). */
	void PruneReplays(const FString& KeepRunId);

	UPROPERTY(Transient) TObjectPtr<UFPGChallengeDb> Db;
	TSharedPtr<IFPGChallengeBackend> LocalBackend;
	TSharedPtr<IFPGChallengeBackend> ActiveBackend;

	static constexpr const TCHAR* SlotName = TEXT("FPGChallenge");
	static constexpr int32 MaxRuns = 2000;
};
