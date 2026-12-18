// FPG — 5:5 라운드제 팀전 진행 (D-37). 서버(오프라인에서는 이 PC)에서만 판정합니다.
//
//   출격    : 방(UFPGRoomSubsystem)의 참가자·팀·선택(조종사·전투기·최초 아이템)을 그대로 씁니다.
//             방이 없으면(자동 테스트) 봇 9기를 무작위 선택으로 세웁니다.
//   한 판    : 각 팀은 자기 거점 뒤에서 편대로 출발 → 카운트다운 → 리스폰 없음.
//             상대 전멸 · 상대 거점 링 골인 · 시간 종료(판당 10분, 생존 수 많은 팀 · 같으면 재대결)로 판이 끝납니다.
//   판 사이  : DT_Mode.IntermissionSec 동안 대기 — 이때만 아이템을 바꿀 수 있습니다 (RequestSetItems).
//   경기 끝  : 승리 팀 편대 비행 → VICTORY 폭죽 → 시상대 훈장 → 결과 화면(종료하기 · 스탯보기).
//
// 관전(D-62): 방에서 관전석에 앉았으면(또는 -FPGSpectate) 이 PC 의 기체는 숨겨 두고 경기에 넣지 않습니다.
//             10기 모두 참가자이고, 카메라는 두 팀 기체를 돌려 봅니다 (←/→ 기체, ↑/↓ 팀).
//             지도는 레드/블루 팀 색 · 스텔스 포함 전원 · 관전 대상이 가운데 (UFPGTeamHudWidget::FeedMinimap).
// 아군 시점(D-63): 판 진행 중 숫자 키 1~4 = 아군 1~4번 시점. 살아 있으면 오른쪽 작은 창(AFPGAllyView),
//             격추됐으면 화면 전체. 같은 키·0 = 창 닫기.
//
// 스탯(스탯보기 화면): 주행거리 · 딜 · 회피 · 방어 · 도움 · 처치 — FPGTeamBattle::FPlayerStats.
//             처치·도움·피해는 경기 기록(UFPGMatchStats, D-72)의 사건에서 셉니다 — 킬 피드·스코어보드(Tab)와 같은 값.
// 🔴 P3 — 승패·스탯은 여기서만 정합니다. 화면(UFPGTeamHudWidget 등)은 읽기만 합니다.
// 🔴 P5 — 수치는 DT_Mode(BattleTeam) · DT_CombatTuning(TEAM_*).

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Core/Services/FPGProfileSave.h"
#include "Gameplay/FPGTeamBattle.h"
#include "FPGTeamMatchDirector.generated.h"

class AFPGAircraftPawn;
class AFPGAllyView;
class ACameraActor;
class UStaticMeshComponent;

UCLASS(NotPlaceable)
class FPG_API AFPGTeamMatchDirector : public AActor
{
	GENERATED_BODY()

public:
	AFPGTeamMatchDirector();
	virtual void Tick(float DeltaSeconds) override;

	static AFPGTeamMatchDirector* Get(UWorld* World);

	/** 경기 시작. bTest = 자동 테스트(사람 기체도 자동 조종, 판 사이 대기 짧게, 끝나면 보고서 후 종료). */
	void StartMatch(AFPGAircraftPawn* InPlayer, bool bTest);

	enum class EPhase : uint8 { None, Countdown, Round, Intermission, Ceremony, Finished };

	/** 참가자 한 명 (사람·봇). */
	struct FMember
	{
		TWeakObjectPtr<AFPGAircraftPawn> Pawn;
		FString Name;
		FName PilotId;
		FName AircraftId;
		FFPGPilotOutfit Outfit;
		int32 Team = 0;
		bool bPlayer = false;
		bool bAlive = true;
		bool bAttacker = false;
		TArray<FName> Items;
		FPGTeamBattle::FPlayerStats Stats;

		// 역할 (DT_TeamRole, D-40)
		FName RoleId;
		float DetectRangeCm = 1000000.f;
		/** 0 없음 · 1 Partial(선봉) · 2 Full(암살) */
		uint8 Stealth = 0;
		bool bSeesPartialStealth = false;
		float RevealNearEnemyBaseCm = 0.f;
		bool bCanCapture = true;
		FName RoleItem;

		// 집계용 (서버 내부)
		FVector LastLocation = FVector::ZeroVector;
		float WarnSince = -1.f;
		bool bHitDuringWarn = false;
		// 도움 판정은 UFPGMatchStats 가 합니다 (D-72) — Assist 사건을 ProcessStatEvents 가 읽음
	};

	// ── 화면용 조회 ──
	EPhase GetPhase() const { return Phase; }
	const TArray<FMember>& GetMembers() const { return Members; }
	const FPGTeamBattle::FSeries& GetSeries() const { return Series; }
	int32 GetRoundNumber() const { return Series.GetRoundNumber(); }
	/** 지금 단계의 남은 시간 (판 진행 중이면 판 시계, 대기 중이면 다음 판까지). */
	float GetPhaseRemaining() const;
	int32 CountAlive(int32 Team) const;
	int32 GetPlayerIndex() const { return PlayerIndex; }
	int32 GetPlayerTeam() const { return Members.IsValidIndex(PlayerIndex) ? Members[PlayerIndex].Team : 0; }
	/** 판이 끝난 이유 한 줄 (대기 화면 제목). */
	const FText& GetRoundBanner() const { return RoundBanner; }
	/** 관전 중인 기체 — 내가 격추됐을 때는 아군, 관전자면 두 팀 누구나. */
	AFPGAircraftPawn* GetSpectateTarget() const { return SpectateTarget.Get(); }
	/** 관전 대상의 참가자 번호 (없으면 −1). */
	int32 GetSpectateIndex() const;
	/** 이 PC 가 관전자인가 (D-62) — 참가자가 아니고 두 팀을 모두 봅니다. */
	bool IsSpectator() const { return bSpectator; }
	/** 관전 대상 바꾸기 (D-62) — Step ±1 = 살아 있는 다음/이전 기체, bSwitchTeam = 상대 팀 첫 기체. 관전자만. */
	void CycleSpectate(int32 Step, bool bSwitchTeam = false);
	/**
	 * 아군 시점 번호표 (D-63) — 번호 n(1~4) 의 참가자 번호 = 결과[n-1]. 나를 뺀 같은 팀을 참가자 순서대로.
	 * 경기 동안 바뀌지 않습니다 (격추된 아군도 자리 유지).
	 */
	TArray<int32> GetAllySlots() const;
	/** 아군 시점 보기 (D-63). Slot 1~4. 살아 있으면 작은 창 열기/닫기, 격추됐으면 화면 전체를 그 아군으로. 못 하면 false. */
	bool ViewAlly(int32 Slot);
	/** 지금 창(또는 격추 후 화면)에 띄운 아군 번호 (없으면 0). */
	int32 GetViewedAllySlot() const;
	/** 방 관전석 인원 (나 포함, 오프라인 스텁은 가짜 관전자 포함). */
	int32 GetSpectatorCount() const { return SpectatorCount; }
	bool GetBase(int32 Team, FVector& OutCenter, double& OutRadius, FString& OutLabel) const;
	FLinearColor GetTeamColor(int32 Team) const;
	FText GetTeamName(int32 Team) const;
	int32 GetMatchWinner() const { return Series.GetWinner(); }
	/** 승리 팀 MVP (없으면 −1). */
	int32 GetMvpIndex() const;
	/** 전체 스탯 항목별 1위 참가자. */
	int32 GetStatLeader(FPGTeamBattle::EStat Stat) const;
	int32 GetStartItemCount() const { return StartItemCount; }
	/** 팀당 인원 (방이면 DT_Mode, 홈 화면 출격이면 고른 값 — D-68). */
	int32 GetTeamSize() const { return TeamSize; }

	/**
	 * 팀전 탐지 (D-40) — 이 팀의 레이더(살아 있는 팀원들의 탐지 반경 합)에 Target 이 잡혀 있는가.
	 * 팀전이 아니거나 Target 이 참가자가 아니면 true. 락온·봇 표적·미니맵·적 이름표가 이 값을 씁니다.
	 */
	static bool IsVisibleToTeam(const UObject* WorldContext, int32 Team, const AActor* Target);
	bool IsMemberVisibleTo(int32 Team, int32 MemberIndex) const;
	/** 판마다 역할 기반 판정을 쓰는가 (DT_TeamRole 이 있음) */
	/** 우리 편 누군가가 TEAM_MARK_IDENTIFY_M 안까지 다가가 역할을 알아낸 적인가 (D-70). 아니면 지도에 "?" */
	bool IsMemberIdentifiedBy(int32 Team, int32 MemberIndex) const { return Identified[Team].IsValidIndex(MemberIndex) && Identified[Team][MemberIndex]; }
	/** 그중 사이에 건물·산이 없어 기수 방향까지 보이는가 */
	bool IsMemberInSightOf(int32 Team, int32 MemberIndex) const { return InSight[Team].IsValidIndex(MemberIndex) && InSight[Team][MemberIndex]; }
	bool HasRoles() const { return bRoles; }

	/** 판 사이 대기 중 아이템 바꾸기 (서버 검증). 성공하면 다음 판에 이 아이템으로 출발합니다. */
	bool RequestSetItems(int32 MemberIndex, const TArray<FName>& Items);

	/** 개발용 — 지금 점수로 경기를 끝내고 승리 연출로 (`FPGTeamWin 0`). */
	void DevFinish(int32 Winner);

private:
	void BuildMembers(AFPGAircraftPawn* InPlayer);
	void ResolveBases();
	void BuildBaseVisuals();
	void BeginRound();
	void Go();
	void EndRound(const FPGTeamBattle::FRoundResult& Result, int32 CapturerIndex);
	void BeginIntermission();
	void HandleDeath(int32 VictimIndex, AActor* Killer);
	void ProcessStatEvents();
	void TrackMovementAndWarnings(float Now);
	void UpdateSpectate();
	void HandleSpectatorInput();
	void HandleAllyViewInput();
	void CloseAllyView();
	void SetSpectateTarget(AFPGAircraftPawn* Target, float Blend);
	/** 관전자 — 이 PC 의 기체를 경기 밖으로 (숨김 · 충돌 없음 · 정지). */
	void ParkSpectatorPawn(AFPGAircraftPawn* Pawn);
	void ApplyItems(FMember& M);
	void SpawnTransform(int32 Team, int32 Slot, int32 TeamCount, FVector& OutLoc, FRotator& OutRot) const;
	int32 IndexOf(const AActor* Pawn) const;
	void AssignRoles();
	void ApplyRole(FMember& Mb, FName RoleId);
	void UpdateVisibility();
	void UpdateNameTags();
	void ViewPlayer();
	void ViewFrom(const FVector& Location, const FVector& LookAt, float Fov = 70.f);
	void PublishResult();
	void WriteReport() const;
	// 자동 테스트 (-FPGTeamTest) — 단계별 스크린샷 후 종료
	void TestTick(float Now);
	void Shot(const FString& Name, bool bUI);
	uint32 TestShots = 0;
	int32 ShotIndex = 0;
	float FinishedAt = 0.f;
	float MatchStart = 0.f;

	// ── 승리 연출 (FPGTeamCeremony.cpp) ──
	void BeginCeremony();
	void TickCeremony(float Now, float DeltaSeconds);
	void LaunchVictoryFireworks();
	void BuildPodium();
	void AwardMedal(int32 Slot);
	void FinishCeremony();

	TArray<FMember> Members;
	int32 PlayerIndex = INDEX_NONE;
	TWeakObjectPtr<AFPGAircraftPawn> Player;
	TWeakObjectPtr<AFPGAircraftPawn> SpectateTarget;
	TWeakObjectPtr<ACameraActor> Camera;
	TWeakObjectPtr<AFPGAllyView> AllyView;

	struct FBase { FVector Center = FVector::ZeroVector; double Radius = 25000.0; double HalfHeight = 15000.0; FString Label; };
	FBase Bases[FPGTeamBattle::NumTeams];

	FPGTeamBattle::FSeries Series;
	EPhase Phase = EPhase::None;
	float PhaseStart = 0.f;
	float PhaseEnd = 0.f;
	/** 자동 시험 기록 — 첫 접촉(3 km) 시각 */
	bool bContactLogged = false;
	int32 ContactFrames = 0;
	float RoundTime = 600.f;
	float IntermissionSec = 15.f;
	float CountdownSec = 3.f;
	int32 TeamSize = 5;
	int32 StartItemCount = 2;
	bool bTestMode = false;
	bool bSpectator = false;
	int32 SpectatorCount = 0;
	float NextTestCycle = 0.f;
	float SpecShotAt = 0.f;
	/** 아군 시점 창 테스트 (D-63) — 창을 연 시각 */
	float AllyTestAt = 0.f;
	/** 킬 피드 촬영 (D-72) — 첫 격추 뒤 찍을 시각 */
	float KillShotAt = 0.f;
	/** 스코어보드 촬영 (D-72) — FPG.ShowScoreboard 를 켠 시각 */
	float BoardShotAt = 0.f;
	FText RoundBanner;
	FString MapId;
	int32 SeenEvents = 0;
	bool bRoles = false;
	/** 홈 화면 팀전 출격에서 고른 내 역할 (D-68, 없으면 자동). */
	FName PlayerRoleRequest;
	/** Visible[팀] 의 i 번째 = 참가자 i 가 그 팀 레이더에 잡힘 */
	TArray<bool> Visible[FPGTeamBattle::NumTeams];
	TArray<bool> Identified[FPGTeamBattle::NumTeams], InSight[FPGTeamBattle::NumTeams];

	// 승리 연출
	float CeremonyStart = 0.f;
	int32 CeremonyStep = 0;
	FVector FlyOrigin = FVector::ZeroVector;
	FVector FlyDir = FVector::ForwardVector;
	FVector StageOrigin = FVector::ZeroVector;
	TArray<int32> PodiumOrder;        // 시상대 자리 순서 (가운데 = MVP)
	UPROPERTY(Transient) TArray<TObjectPtr<AActor>> PodiumPilots;
	UPROPERTY(Transient) TArray<TObjectPtr<USceneComponent>> StageParts;   // 거점·시상대 부품 + 무대 조명
	int32 MedalsGiven = 0;
	TArray<int32> FlyMembers;         // 편대 비행하는 승리 팀 참가자
	float LastTrail = 0.f;
	/** 예약된 폭죽 불꽃 하나 (VICTORY 글자 점·장식). */
	struct FSpark { float At = 0.f; FVector Loc = FVector::ZeroVector; FLinearColor Color = FLinearColor::White; float Size = 3000.f; float Life = 2.5f; };
	TArray<FSpark> Sparks;
};
