// FPG — 시나리오 미션 진행자 (D-42, docs/19).
//
// 하는 일 (서버)
//   - DT_Scenario 한 행으로 미션을 세웁니다: 윙맨(DT_ScenarioCast) · 적 파상 · 에이스 · 돌파 링 · 방어 거점
//   - 단계: 도입 컷신(레터박스) → 카운트다운 → 미션 → 성공 컷신/실패 무전 → 결과
//   - 영화식 연출 (D-46): 컷신 동안은 시네마 카메라(대사마다 컷, 화자 기체를 비춤)·제목 카드·레터박스,
//     아군 편대는 미션 시작 위치로 날아 들어옴 → 끝나면 카메라가 조종석 뒤 시점으로 부드럽게 넘어가고
//     막이 걷히며 비행 HUD 가 살아남 → 카운트다운. 성공 컷신은 반대로 게임 화면 → 시네마.
//   - 대사(DT_ScenarioLine)를 Trigger 마다 줄 세워 내보냅니다. 화면(UFPGScenarioHudWidget)은 읽기만 합니다
//   - 성공·실패 판정 → 진행 기록(RecordScenarioClear) · 보상(GrantMatchRewards) → 결과 화면
//
// 자동 테스트 (`-FPGScenarioTest`, URL `?FPGMission=SC_A1_M1`)
//   플레이어도 자동 조종(돌파 미션은 다음 링으로), 컷신은 짧게, 장면마다 스크린샷, 세이브는 건드리지 않고
//   로그에 "시나리오 보고서"를 쓰고 종료합니다. `Tools/run_scenario.ps1`.
//
// 🔴 P3 — 성공·실패·보상·해금은 여기서만 정합니다. 화면은 GetOutcome() 을 그리기만 합니다.
// 🔴 P5 — 미션 수치는 DT_Scenario, 공통 수치는 DT_CombatTuning SCN_*.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Core/Services/FPGProgression.h"
#include "Gameplay/FPGScenario.h"
#include "FPGScenarioDirector.generated.h"

class AFPGAircraftPawn;
class ACameraActor;
class UStaticMeshComponent;
class UMaterialInstanceDynamic;
struct FFPGScenarioRow;

UCLASS(NotPlaceable)
class FPG_API AFPGScenarioDirector : public AActor
{
	GENERATED_BODY()

public:
	AFPGScenarioDirector();
	virtual void Tick(float DeltaSeconds) override;

	static AFPGScenarioDirector* Get(UWorld* World);

	/** 미션 시작. 미션 ID 가 없으면 아무것도 하지 않고 false. */
	bool StartMission(AFPGAircraftPawn* InPlayer, FName InMissionId, bool bTest);

	enum class EStage : uint8 { None, Intro, Countdown, Playing, Ending, Finished };

	/** 화면에 띄울 대사 한 줄. */
	struct FLine
	{
		FName CastId;         // DT_ScenarioCast Id — 시네마 카메라가 비출 기체 (D-46)
		FString Speaker;      // 콜사인 (비면 지문)
		FString SpeakerName;  // 한글 이름·직함
		FLinearColor Color = FLinearColor::White;
		FString Text;
		float Duration = 3.f;
	};

	/** 결과 화면 — 미션 진행자가 정한 값. */
	struct FOutcome
	{
		bool bSuccess = false;
		FText Reason;
		float TimeSec = 0.f;
		int32 Kills = 0;
		int32 Deaths = 0;
		bool bFirstClear = false;
		bool bNewBestTime = false;
		float BestTimeSec = 0.f;
		FName NextMission;
		FName NewlyUnlocked;
		bool bHasRewards = false;
		FFPGMatchRewards Rewards;
	};

	// ── 화면용 조회 ──
	EStage GetStage() const { return Stage; }
	FName GetMissionId() const { return MissionId; }
	const FFPGScenarioRow* GetMission() const;
	EFPGScenarioObjective GetObjective() const { return Objective; }
	/** 목표 진행 한 줄 — "격추 7 / 10" · "남은 시간 1:20" · "링 3 / 8" · "거점 체력 60" */
	FText GetProgressText() const;
	/** 0~1 */
	float GetProgress() const;
	/** 목표판 막대 — 에이스전은 글자(장갑 N%)와 같게 남은 장갑, 나머지는 진행률. */
	float GetBarRatio() const;
	/** 시간 제한·생존 시간 기준 남은 시간 (초). 없으면 −1. */
	float GetTimeLeft() const;
	int32 GetLivesLeft() const { return Lives; }
	int32 GetEnemiesAlive() const;
	/** 지금 보여 줄 대사 (없으면 nullptr). bLetterbox = 컷신(화면 위아래 막). */
	const FLine* GetCurrentLine(bool& bOutLetterbox) const;
	/** 지금 줄의 진행 (0~1) — 타자 효과용. */
	float GetLineProgress() const;
	bool IsLetterbox() const { return bSceneLetterbox && Lines.Num() > 0; }
	const FOutcome& GetOutcome() const { return Outcome; }
	/** 영화식 연출 정도 0~1 (D-46) — 레터박스 막 높이 · 비행 HUD 를 얼마나 걷을지. 컷신 ↔ 게임 화면 사이에서 부드럽게 바뀜. */
	float GetCinema() const { return CinemaAlpha; }
	/** 도입 첫머리 제목 카드(막·미션·제목)를 보일 정도 0~1. */
	float GetTitleCard() const;
	/** 다음 링 (돌파). 없으면 false. */
	bool GetNextRing(FVector& OutLocation) const;

	/** 미니맵·이름표용 — 살아 있는 기체 (플레이어 제외). */
	struct FMark
	{
		FVector Location = FVector::ZeroVector;
		float Yaw = 0.f;
		bool bAlly = false;
		bool bBoss = false;
		FString Name;
		/** 표식 주인 — 전체 지도에서 신호를 붙일 때 (D-50) */
		TWeakObjectPtr<AActor> Pawn;
	};
	void GetMarks(TArray<FMark>& Out) const;
	/** 왼쪽 아군 현황(D-53)용 — 윙맨 (플레이어 제외), 격추된 윙맨도 포함. */
	struct FAllyView
	{
		FString Name;
		bool bAlive = true;
		TWeakObjectPtr<AFPGAircraftPawn> Pawn;
	};
	void GetAllies(TArray<FAllyView>& Out) const;
	/** 거점 — bOurs = 우리 쪽(맵 TeamBase 1), 아니면 적 쪽(0). */
	FVector GetBaseCenter(bool bOurs) const { return Bases[bOurs ? 1 : 0].Center; }
	/** 방어 거점 체력 0~1 (방어 미션이 아니면 −1). */
	float GetDefendRatio() const { return Objective == EFPGScenarioObjective::Defend && DefendMax > 0.f ? DefendHP / DefendMax : -1.f; }
	AFPGAircraftPawn* GetPlayer() const { return Player.Get(); }
	/** 플레이어가 격추돼 부활을 기다리는 중 — 남은 초 (아니면 −1). */
	float GetRespawnIn() const;
	bool IsTestMode() const { return bTestMode; }

	// ── 입력 (화면이 부름) ──
	/** Enter — 지금 줄 넘기기. */
	void SkipLine();
	/** Backspace — 컷신 전체 건너뛰기 (무전은 지금 줄만). */
	void SkipScene();

	/** 개발용 — 지금 미션을 성공/실패로 끝냅니다 (`FPGScenarioEnd 1`). */
	void DevFinish(bool bSuccess);

private:
	struct FActor
	{
		TWeakObjectPtr<AFPGAircraftPawn> Pawn;
		FName CastId;
		FString Name;
		bool bAlive = true;
		bool bBoss = false;
		bool bAlly = false;
	};

	// 준비
	void ResolveBases();
	void PlacePlayer(bool bRespawn);
	AFPGAircraftPawn* SpawnAircraft(const FString& Name, FName CastId, FName AircraftId, FName Paint, int32 Team, float HpPct, const FVector& Loc, const FRotator& Rot);
	void SpawnWingmen();
	void SpawnWave(int32 WaveIndex);
	void BuildRings();
	void BuildDefendZone();
	void GiveStartItems(AFPGAircraftPawn* Pawn);

	// 진행
	void BeginIntro();
	void BeginCountdown();
	void Go();
	void TickPlaying(float DeltaSeconds);
	void UpdateBotGoals();
	void HandleDeath(int32 Index, AActor* Killer);
	void RemoveActor(int32 Index, bool bExplode);
	void Finish(bool bSuccess, const FText& Reason);
	void Publish();
	void SetAllHold(bool bHold);

	// 대사
	/** 이 Trigger 의 대사를 줄 세웁니다. bLetterbox 면 컷신(앞 줄이 끝나면 OnDone). */
	void Say(FName Trigger, bool bLetterbox, TFunction<void()> OnDone = nullptr);
	void TickLines(float DeltaSeconds);
	void SayOnce(FName Trigger);

	// 영화식 연출 (D-46)
	/** 시네마 카메라로. bFromGameplay = 게임 화면에서 부드럽게 넘어감(성공 컷신), 아니면 검은 화면에서 밝아짐(도입). */
	void BeginCinema(bool bFromGameplay);
	/** 조종석 뒤 시점으로 부드럽게 돌아가고, 다 넘어가면 OnDone. */
	void EndCinema(TFunction<void()> OnDone);
	void TickCinema(float DeltaSeconds);
	void CutShot();
	void PlaceShotCamera();
	AFPGAircraftPawn* CastPawn(FName CastId) const;
	/** 남은 컷신 길이 (초) — 편대가 시작 위치에 맞춰 도착하도록. */
	float SceneTimeLeft() const;
	APlayerController* PlayerPC() const;

	// 자동 테스트
	void Shot(const FString& Name);
	void WriteReport();

	TWeakObjectPtr<AFPGAircraftPawn> Player;
	FName MissionId;
	EFPGScenarioObjective Objective = EFPGScenarioObjective::Invalid;
	EStage Stage = EStage::None;
	bool bTestMode = false;
	bool bTestGod = false;
	bool bRealTime = false;
	FString MapId;
	/** 플레이어가 고른 소속 부대와 라이벌 (D-44) — 문구 토큰 · 엠블럼 */
	FPGScenario::FFactions Factions;

	TArray<FActor> Actors;
	TArray<int32> Waves;
	int32 NextWave = 0;
	float NextWaveAt = -1.f;
	bool bBossSpawned = false;
	int32 EnemiesSpawned = 0;
	int32 EnemiesTotal = 0;
	int32 Kills = 0;
	int32 Deaths = 0;
	int32 Lives = 3;
	float StartTime = 0.f;
	float EndTime = 0.f;
	float PlayerRespawnAt = -1.f;
	float NextGoalUpdate = 0.f;
	TSet<FName> Said;

	// 거점 (0 = 적 쪽, 1 = 우리 쪽 — 맵의 TeamBase 0·1)
	struct FBase { FVector Center = FVector::ZeroVector; double Radius = 30000.0; double HalfHeight = 15000.0; };
	FBase Bases[2];

	// 돌파
	TArray<FVector> Rings;
	int32 NextRing = 0;
	struct FRingParts { TArray<TObjectPtr<UStaticMeshComponent>> Parts; };
	TArray<FRingParts> RingParts;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> RingNextMat;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> RingLaterMat;
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> StageParts;

	// 방어
	float DefendHP = 0.f;
	float DefendMax = 0.f;

	// 대사
	TArray<FLine> Lines;
	float LineTime = 0.f;
	bool bSceneLetterbox = false;
	TFunction<void()> SceneDone;
	/** 줄이 바뀔 때마다 +1 — 시네마 카메라가 컷을 나눔 */
	int32 LineSerial = 0;

	// 영화식 연출 (D-46)
	UPROPERTY(Transient) TObjectPtr<ACameraActor> CineCam;
	bool bCinema = false;
	float CinemaAlpha = 0.f;
	float TitleTime = -1.f;
	int32 ShotSerial = -1;
	int32 ShotCount = 0;
	int32 ShotKind = 0;
	float ShotTime = 0.f;
	float ShotLen = 4.f;
	float ShotSeed = 0.f;
	TWeakObjectPtr<AActor> ShotTarget;
	enum class EGlide : uint8 { None, In, Out };
	EGlide Glide = EGlide::None;
	struct FGlide { TWeakObjectPtr<AFPGAircraftPawn> Pawn; FVector Loc; FRotator Rot; };
	TArray<FGlide> GlideFrom;
	float GlideTime = 0.f;

	FOutcome Outcome;
	int32 ShotIndex = 0;
	TArray<FString> ReportLines;
};
