// FPG — 방(Room) 상태와 검증 (docs/08 §8.4, docs/09 §9.2~9.3, docs/16 §16.11).
//
// ⚠️ M3 전까지는 오프라인 스텁입니다.
//   - 방은 이 컴퓨터 안에만 있고, 다른 참가자는 봇입니다 (봇은 원격 참가자처럼 조금 늦게 준비를 누릅니다).
//   - 방 목록·빠른 시작·코드 입장은 Steam 로비(SteamService)가 필요해 비활성입니다.
//   그래도 "서버 권위 검증" 모양은 M3 그대로 둡니다 — 모든 요청은 보낸 사람 ID 와 settingsVersion 을 받고,
//   잠금·방장·버전을 이 클래스가 검사합니다. M3 에서는 이 검사가 호스트에서 돌고 결과가 복제됩니다.
//
// 🔴 P3 — UI 의 버튼 비활성은 편의일 뿐입니다. 실제 거부는 Request* 함수가 합니다.
// R5  — Steam 타입을 밖으로 내보내지 않습니다 (플레이어 ID 는 FString).

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "FPGRoomSubsystem.generated.h"

/** Selecting = 팀전 출격 준비 화면 (조종사·전투기·아이템, D-37). */
enum class EFPGRoomLock : uint8 { Open, Locked, Starting, Selecting, InGame };

/** 요청 거부 사유 (docs/08 §8.4). None = 통과. */
enum class EFPGRoomReject : uint8 { None, NoRoom, Locked, NotHost, StaleVersion, NotReady, Unsupported, Taken };

struct FFPGRoomPlayer
{
	FString Id;
	FString Nickname;
	FName AircraftId;
	int32 Team = 0;
	/** 부대 태그 · 엠블럼 코드 (D-35). 비면 무소속. M3 에서는 서버가 부대 DB 와 대조해 채웁니다. */
	FString SquadronTag;
	FString EmblemCode;
	int32 PingMs = 0;
	bool bReady = false;
	bool bBot = false;

	// ── 팀전 출격 준비 (D-37) — 선택 화면에서 정하고 경기 내내 바꾸지 않습니다 (아이템만 판 사이에) ──
	FName PilotId;
	TArray<FName> Items;
	/** 팀 역할 (D-40, DT_TeamRole) — 팀당 한 명씩. */
	FName RoleId;
	/** 선택 확정 (확정 후에는 바꿀 수 없음). */
	bool bPicked = false;
	/** 봇이 확정하기까지 남은 시간. */
	float BotPickIn = -1.f;

	/** 봇이 준비를 누르기까지 남은 시간 (원격 참가자 흉내). 음수면 대기 없음. */
	float BotReadyIn = -1.f;
};

/**
 * 관전자 (D-41) — 팀전 방에 최대 MaxSpectators 명. 선수 자리(Players)·팀·준비·출격 준비와 무관합니다.
 * 경기에서는 기체 없이 두 팀 기체를 돌려 보며, 지도에는 레드/블루 팀 색으로 모두(스텔스 포함) 보입니다.
 */
struct FFPGRoomSpectator
{
	FString Id;
	FString Nickname;
	/** 선수 자리로 돌아갈 때 쓸 기체 · 엠블럼 (선수였을 때 값). */
	FName AircraftId;
	FString SquadronTag;
	FString EmblemCode;
	/** 오프라인 스텁의 가짜 관전자 (M3 전 화면 확인용). */
	bool bBot = false;
};

struct FFPGRoomState
{
	FString RoomName;
	FString Code;
	FString HostId;
	FName ModeId;
	FName MapId;
	TArray<FFPGRoomPlayer> Players;
	/** 관전석 (D-41) — 최대 UFPGRoomSubsystem::MaxSpectators. */
	TArray<FFPGRoomSpectator> Spectators;
	EFPGRoomLock Lock = EFPGRoomLock::Open;
	uint32 SettingsVersion = 0;
	/** Starting 상태의 남은 초. */
	float StartIn = 0.f;
	/** Selecting 상태의 남은 초 (DT_Mode.SelectSec). */
	float SelectIn = 0.f;
	float SelectTotal = 0.f;
};

/** docs/09 §9.3 토스트 한 건. Type 이 같으면 화면에서 새로 쌓지 않고 갱신합니다. */
struct FFPGRoomToast
{
	FName Type;          // MODE_CHANGED · MAP_CHANGED · PLAYER_JOIN · PLAYER_LEAVE · READY_REJECTED ...
	FText Title;
	FText Body;
	FLinearColor Color = FLinearColor::White;
	/** MODE_CHANGED · MAP_CHANGED 의 전후 ID — UI 가 표시 이름으로 바꿔 씁니다. */
	FName Before;
	FName After;
};

DECLARE_MULTICAST_DELEGATE_OneParam(FFPGRoomToastEvent, const FFPGRoomToast&);
DECLARE_MULTICAST_DELEGATE(FFPGRoomEvent);

UCLASS()
class FPG_API UFPGRoomSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	static UFPGRoomSubsystem* Get(const UObject* WorldContext);

	/** STARTING → 출격까지 (docs/09 §9.2 "5초 후 시작… [취소]"). UX 문구 값. */
	static constexpr float StartDelaySec = 5.f;
	/** 방 최대 인원 (docs/04 — 모드별 최대 10인). */
	static constexpr int32 MaxPlayers = 10;
	/** 관전석 수 (사용자 요구 2026-12-07 — 최대 4명, D-41). 선수 10명과 따로 셉니다. */
	static constexpr int32 MaxSpectators = 4;

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// ── 방 만들기 / 나가기 ──
	/** 로컬 방을 만들고 방장이 됩니다. Bots 명의 봇이 들어옵니다. */
	void CreateLocalRoom(const FString& LocalId, const FString& Nickname, FName AircraftId, FName ModeId, FName MapId, int32 Bots);
	void LeaveRoom();
	bool IsInRoom() const { return bInRoom; }
	const FFPGRoomState& GetState() const { return State; }
	FString GetLocalId() const { return LocalPlayerId; }
	bool IsLocalHost() const { return bInRoom && State.HostId == LocalPlayerId; }
	const FFPGRoomPlayer* FindPlayer(const FString& Id) const;
	const FFPGRoomSpectator* FindSpectator(const FString& Id) const;
	/** 이 PC 의 사람이 관전석에 앉아 있는가 (D-41). */
	bool IsLocalSpectator() const { return bInRoom && FindSpectator(LocalPlayerId) != nullptr; }
	int32 NumBots() const;

	// ── 요청 (서버 검증) — Version 은 보낸 사람이 알고 있던 settingsVersion ──
	EFPGRoomReject RequestChangeMode(const FString& Sender, FName ModeId, uint32 Version);
	EFPGRoomReject RequestChangeMap(const FString& Sender, FName MapId, uint32 Version);
	EFPGRoomReject RequestSetReady(const FString& Sender, bool bReady, uint32 Version);
	EFPGRoomReject RequestAddBot(const FString& Sender, uint32 Version);
	EFPGRoomReject RequestRemoveBot(const FString& Sender, uint32 Version);
	EFPGRoomReject RequestStart(const FString& Sender);

	// ── 관전 (D-41) — 팀전 방에서만, OPEN 일 때만 ──
	/** 선수 자리 → 관전석. 빈 선수 자리는 봇이 채웁니다. 관전석이 가득(4)이면 Unsupported. */
	EFPGRoomReject RequestSpectate(const FString& Sender);
	/** 관전석 → 선수 자리. 선수가 가득이면 봇 하나를 내보내고 앉습니다. 사람만 10명이면 Unsupported. */
	EFPGRoomReject RequestPlay(const FString& Sender);
	/** 방장 — 가짜 관전자 넣기·빼기 (오프라인 스텁, M3 에서는 실제 입장). */
	EFPGRoomReject RequestAddSpectatorBot(const FString& Sender, uint32 Version);
	EFPGRoomReject RequestRemoveSpectatorBot(const FString& Sender, uint32 Version);
	EFPGRoomReject RequestCancelStart(const FString& Sender);

	// ── 팀전 출격 준비 (D-37) ──
	/** 선택 바꾸기 — Selecting 중, 확정 전에만. 잘못된 조합(잠긴 기체·같은 아이템 둘 등)은 거부. 빈 값은 그대로 둠. */
	EFPGRoomReject RequestSetPick(const FString& Sender, FName PilotId, FName AircraftId, const TArray<FName>& Items);
	/** 선택 확정. 전원이 확정하면 시간이 남아도 바로 출격합니다. */
	EFPGRoomReject RequestConfirmPick(const FString& Sender);
	/** 팀 역할 고르기 (D-40). 확정하지 않은 봇 팀원이 가진 역할이면 서로 바꾸고, 사람·확정한 팀원이 가진 역할이면 거부. */
	EFPGRoomReject RequestSetRole(const FString& Sender, FName RoleId);
	/** 팀당 인원 (DT_Mode.TeamSize, 없으면 5). */
	int32 GetTeamSize() const;
	/** 팀전 시작 조건 — 두 팀 인원이 TeamSize 로 같은가. */
	bool IsTeamFull() const;
	int32 CountTeam(int32 Team) const;

	/** 경기에서 방으로 돌아옴 — IN_GAME → OPEN, 전원 준비 해제. */
	void ReturnToRoom();

	/** 지금 빌드에서 실제로 시작할 수 있는 모드인가 (레이스 규칙은 아직 없음). */
	static bool IsModeLaunchable(FName ModeId);
	static bool IsTeamMode(FName ModeId);

	/** 봇 준비·출발 카운트다운을 진행합니다. 평소에는 FTSTicker 가 부르고, 테스트는 직접 부릅니다. */
	void Advance(float DeltaSec);

	/** 토스트 — docs/09 §9.3. */
	FFPGRoomToastEvent OnToast;
	/** 상태가 바뀔 때마다 (UI 가 다시 그림). */
	FFPGRoomEvent OnChanged;
	/** STARTING 이 끝남 — UI 가 경기 레벨을 엽니다 (Net 이 UI·Modes 를 include 하지 않도록). */
	FFPGRoomEvent OnStartMatch;

	/** 테스트·스텁용: 봇이 준비를 누르는 지연. */
	float BotReadyDelay = 1.2f;
	/** 테스트·스텁용: 봇이 출격 준비를 확정하는 지연 (선택 화면이 바로 닫히지 않게 조금 고민하는 척). */
	float BotPickDelay = 4.f;
	/** 테스트용: 선택 시간 덮어쓰기 (0 이하면 DT_Mode.SelectSec). */
	float SelectSecOverride = 0.f;
	/** 테스트용: 게임 인스턴스 서브시스템 대신 쓸 데이터 레지스트리. */
	const class UFPGDataRegistry* RegistryOverride = nullptr;

private:
	EFPGRoomReject CheckSettingChange(const FString& Sender, uint32 Version) const;
	void AfterSettingChange(FName ToastType, const FText& Title, const FText& Body, FName Before, FName After);
	void AddBotInternal();
	/** 팀전이 아니게 되면 관전석을 비웁니다 — 사람은 선수 자리로, 가짜 관전자는 퇴장. */
	void ClearSpectatorsForMode();
	void SpectatorToast(FName Type, const FText& Title);
	/** 팀 모드면 봇으로 TeamSize×2 까지 채우고 팀을 고르게 나눕니다. */
	void FillTeams();
	void BeginSelecting();
	void FinishSelecting();
	void PickForBot(FFPGRoomPlayer& Bot, int32 Salt) const;
	void DefaultPickForLocal(FFPGRoomPlayer& Me) const;
	/** 팀마다 역할이 없거나 겹치는 사람에게 남은 역할을 채웁니다 (D-40). */
	void FillRoles();
	const class UFPGDataRegistry* Registry() const;
	void UpdateLock();
	void Changed() { OnChanged.Broadcast(); }

	bool TickerAdvance(float DeltaSec) { Advance(DeltaSec); return true; }

	FFPGRoomState State;
	FString LocalPlayerId;
	bool bInRoom = false;
	int32 BotSerial = 0;
	int32 SpectatorSerial = 0;
	FTSTicker::FDelegateHandle TickerHandle;
};
