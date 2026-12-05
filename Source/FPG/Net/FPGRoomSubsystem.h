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

enum class EFPGRoomLock : uint8 { Open, Locked, Starting, InGame };

/** 요청 거부 사유 (docs/08 §8.4). None = 통과. */
enum class EFPGRoomReject : uint8 { None, NoRoom, Locked, NotHost, StaleVersion, NotReady, Unsupported };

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
	/** 봇이 준비를 누르기까지 남은 시간 (원격 참가자 흉내). 음수면 대기 없음. */
	float BotReadyIn = -1.f;
};

struct FFPGRoomState
{
	FString RoomName;
	FString Code;
	FString HostId;
	FName ModeId;
	FName MapId;
	TArray<FFPGRoomPlayer> Players;
	EFPGRoomLock Lock = EFPGRoomLock::Open;
	uint32 SettingsVersion = 0;
	/** Starting 상태의 남은 초. */
	float StartIn = 0.f;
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
	int32 NumBots() const;

	// ── 요청 (서버 검증) — Version 은 보낸 사람이 알고 있던 settingsVersion ──
	EFPGRoomReject RequestChangeMode(const FString& Sender, FName ModeId, uint32 Version);
	EFPGRoomReject RequestChangeMap(const FString& Sender, FName MapId, uint32 Version);
	EFPGRoomReject RequestSetReady(const FString& Sender, bool bReady, uint32 Version);
	EFPGRoomReject RequestAddBot(const FString& Sender, uint32 Version);
	EFPGRoomReject RequestRemoveBot(const FString& Sender, uint32 Version);
	EFPGRoomReject RequestStart(const FString& Sender);
	EFPGRoomReject RequestCancelStart(const FString& Sender);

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

private:
	EFPGRoomReject CheckSettingChange(const FString& Sender, uint32 Version) const;
	void AfterSettingChange(FName ToastType, const FText& Title, const FText& Body, FName Before, FName After);
	void AddBotInternal();
	void UpdateLock();
	void Changed() { OnChanged.Broadcast(); }

	bool TickerAdvance(float DeltaSec) { Advance(DeltaSec); return true; }

	FFPGRoomState State;
	FString LocalPlayerId;
	bool bInRoom = false;
	int32 BotSerial = 0;
	FTSTicker::FDelegateHandle TickerHandle;
};
