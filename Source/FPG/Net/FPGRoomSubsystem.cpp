#include "Net/FPGRoomSubsystem.h"

#include "Core/Services/FPGDataRegistry.h"
#include "Squadron/FPGEmblem.h"
#include "Squadron/FPGSquadronSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"

#define LOCTEXT_NAMESPACE "FPGRoom"

namespace
{
	// 봇 기체 순환 — 격납고 기본 기체 (docs/07 §7.2). 표시용일 뿐 경기 봇 기체는 매치 진행자가 정합니다.
	const TCHAR* const BotAircraft[] = { TEXT("AIRCRAFT_DART"), TEXT("AIRCRAFT_BASTION"), TEXT("AIRCRAFT_WHISPER"), TEXT("AIRCRAFT_FALCON") };

	FText ModeLabel(FName Id)
	{
		// UI 의 FPGUi::ModeName 과 같은 표기 — Net 이 UI 를 include 하지 않도록 여기 둡니다 (TODO(M2): 문자열 테이블).
		if (Id == TEXT("SpeedSolo"))   { return LOCTEXT("M_SpeedSolo", "스피드 · 개인전"); }
		if (Id == TEXT("SpeedTeam"))   { return LOCTEXT("M_SpeedTeam", "스피드 · 팀전"); }
		if (Id == TEXT("BattleFFA"))   { return LOCTEXT("M_BattleFFA", "전투 · 개인전"); }
		if (Id == TEXT("BattleTeam"))  { return LOCTEXT("M_BattleTeam", "전투 · 팀전"); }
		return FText::FromName(Id);
	}

	const FLinearColor ToastOrange(1.f, 0.55f, 0.15f);
	const FLinearColor ToastBlue(0.35f, 0.7f, 1.f);
	const FLinearColor ToastGrey(0.65f, 0.7f, 0.78f);
	const FLinearColor ToastRed(1.f, 0.32f, 0.32f);
}

UFPGRoomSubsystem* UFPGRoomSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	const UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
	return GI ? GI->GetSubsystem<UFPGRoomSubsystem>() : nullptr;
}

void UFPGRoomSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	TickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UFPGRoomSubsystem::TickerAdvance));
}

void UFPGRoomSubsystem::Deinitialize()
{
	FTSTicker::GetCoreTicker().RemoveTicker(TickerHandle);
	Super::Deinitialize();
}

bool UFPGRoomSubsystem::IsModeLaunchable(FName ModeId)
{
	// 레이스 규칙(체크포인트·결승선)과 팀 전투 규칙은 아직 없습니다 (FPG.md §1).
	return ModeId == TEXT("BattleFFA");
}

bool UFPGRoomSubsystem::IsTeamMode(FName ModeId)
{
	return ModeId.ToString().EndsWith(TEXT("Team"));
}

// ── 방 만들기 / 나가기 ──────────────────────────────────

void UFPGRoomSubsystem::CreateLocalRoom(const FString& LocalId, const FString& Nickname, FName AircraftId, FName ModeId, FName MapId, int32 Bots)
{
	State = FFPGRoomState();
	LocalPlayerId = LocalId;
	bInRoom = true;
	BotSerial = 0;

	State.RoomName = FString::Printf(TEXT("%s 의 방"), *Nickname);
	// 6자리 코드 (docs/08 §8.5 비밀방) — 오프라인에서는 표시만
	static const TCHAR Alphabet[] = TEXT("23456789ABCDEFGHJKLMNPQRSTUVWXYZ");
	for (int32 i = 0; i < 6; ++i) { State.Code.AppendChar(Alphabet[FMath::RandRange(0, 31)]); }
	State.HostId = LocalId;
	State.ModeId = ModeId;
	State.MapId = MapId;

	FFPGRoomPlayer Me;
	Me.Id = LocalId;
	Me.Nickname = Nickname;
	Me.AircraftId = AircraftId;
	if (const UFPGSquadronSubsystem* Sq = GetGameInstance() ? GetGameInstance()->GetSubsystem<UFPGSquadronSubsystem>() : nullptr)
	{
		if (const FFPGSquadronRecord* Mine = Sq->FindByMember(LocalId)) { Me.SquadronTag = Mine->Tag; Me.EmblemCode = Mine->EmblemCode; }
	}
	State.Players.Add(Me);
	for (int32 i = 0; i < FMath::Clamp(Bots, 0, MaxPlayers - 1); ++i) { AddBotInternal(); }
	Changed();
}

void UFPGRoomSubsystem::LeaveRoom()
{
	bInRoom = false;
	State = FFPGRoomState();
	Changed();
}

const FFPGRoomPlayer* UFPGRoomSubsystem::FindPlayer(const FString& Id) const
{
	return State.Players.FindByPredicate([&Id](const FFPGRoomPlayer& P) { return P.Id == Id; });
}

int32 UFPGRoomSubsystem::NumBots() const
{
	int32 N = 0;
	for (const FFPGRoomPlayer& P : State.Players) { N += P.bBot ? 1 : 0; }
	return N;
}

void UFPGRoomSubsystem::AddBotInternal()
{
	const int32 Serial = ++BotSerial;
	FFPGRoomPlayer Bot;
	Bot.Id = FString::Printf(TEXT("bot-%d"), Serial);
	Bot.Nickname = FString::Printf(TEXT("BOT-%d"), Serial);   // 경기 안 이름과 같게 (FPGMatchDirector)
	Bot.AircraftId = BotAircraft[(Serial - 1) % UE_ARRAY_COUNT(BotAircraft)];
	Bot.PingMs = 24 + (Serial * 17) % 70;                      // 표시용 가짜 핑
	Bot.bBot = true;
	// 봇 소속 부대 — 경기 안(FPGMatchDirector)과 같은 순서로 시안 부대를 돌아가며
	if (const UFPGDataRegistry* Reg = GetGameInstance() ? GetGameInstance()->GetSubsystem<UFPGDataRegistry>() : nullptr)
	{
		const TArray<FName> Presets = Reg->GetSquadronPresetIds();
		if (Presets.Num() > 0)
		{
			const FName Pick = Presets[(Serial - 1) % Presets.Num()];
			if (const FFPGSquadronPresetRow* Row = Reg->FindSquadronPreset(Pick)) { Bot.SquadronTag = Row->Tag; }
			Bot.EmblemCode = FPGEmblem::FromPreset(Pick, Reg).ToCode();
		}
	}
	Bot.BotReadyIn = BotReadyDelay * (0.6f + 0.25f * Serial);
	State.Players.Add(Bot);
}

// ── 검증 ──────────────────────────────────────────────

EFPGRoomReject UFPGRoomSubsystem::CheckSettingChange(const FString& Sender, uint32 Version) const
{
	if (!bInRoom)                              { return EFPGRoomReject::NoRoom; }
	if (State.Lock != EFPGRoomLock::Open)      { return EFPGRoomReject::Locked; }
	if (Sender != State.HostId)                { return EFPGRoomReject::NotHost; }
	if (Version != State.SettingsVersion)      { return EFPGRoomReject::StaleVersion; }
	return EFPGRoomReject::None;
}

void UFPGRoomSubsystem::AfterSettingChange(FName ToastType, const FText& Title, const FText& Body, FName Before, FName After)
{
	++State.SettingsVersion;
	// 준비 자동 해제 (docs/08 §8.4) — 봇은 원격 참가자처럼 잠시 뒤 다시 준비
	int32 k = 0;
	for (FFPGRoomPlayer& P : State.Players)
	{
		P.bReady = false;
		P.BotReadyIn = P.bBot ? BotReadyDelay * (0.6f + 0.25f * ++k) : -1.f;
	}
	UpdateLock();
	FFPGRoomToast Toast;
	Toast.Type = ToastType;
	Toast.Title = Title;
	Toast.Body = FText::Format(LOCTEXT("ToastReadyReset", "{0}\n준비 상태가 해제되었습니다"), Body);
	Toast.Color = ToastOrange;
	Toast.Before = Before;
	Toast.After = After;
	OnToast.Broadcast(Toast);
	Changed();
}

EFPGRoomReject UFPGRoomSubsystem::RequestChangeMode(const FString& Sender, FName ModeId, uint32 Version)
{
	const EFPGRoomReject R = CheckSettingChange(Sender, Version);
	if (R != EFPGRoomReject::None) { return R; }
	if (ModeId == State.ModeId)    { return EFPGRoomReject::None; }
	const FName Before = State.ModeId;
	State.ModeId = ModeId;
	// 팀 모드면 번갈아 배정 (자동 균등 배분 — docs/04 §4.6-6)
	for (int32 i = 0; i < State.Players.Num(); ++i) { State.Players[i].Team = IsTeamMode(ModeId) ? i % 2 : 0; }
	AfterSettingChange(TEXT("MODE_CHANGED"), LOCTEXT("ModeChanged", "게임 모드 변경"),
		FText::Format(LOCTEXT("ModeChangedBody", "{0} → {1}"), ModeLabel(Before), ModeLabel(ModeId)), Before, ModeId);
	return EFPGRoomReject::None;
}

EFPGRoomReject UFPGRoomSubsystem::RequestChangeMap(const FString& Sender, FName MapId, uint32 Version)
{
	const EFPGRoomReject R = CheckSettingChange(Sender, Version);
	if (R != EFPGRoomReject::None) { return R; }
	if (MapId == State.MapId)      { return EFPGRoomReject::None; }
	const FName Before = State.MapId;
	State.MapId = MapId;
	AfterSettingChange(TEXT("MAP_CHANGED"), LOCTEXT("MapChanged", "맵 변경"),
		FText::Format(LOCTEXT("MapChangedBody", "{0} → {1}"), FText::FromName(Before), FText::FromName(MapId)), Before, MapId);
	return EFPGRoomReject::None;
}

EFPGRoomReject UFPGRoomSubsystem::RequestSetReady(const FString& Sender, bool bReady, uint32 Version)
{
	if (!bInRoom) { return EFPGRoomReject::NoRoom; }
	if (State.Lock == EFPGRoomLock::Starting || State.Lock == EFPGRoomLock::InGame) { return EFPGRoomReject::Locked; }
	FFPGRoomPlayer* P = State.Players.FindByPredicate([&Sender](const FFPGRoomPlayer& X) { return X.Id == Sender; });
	if (!P) { return EFPGRoomReject::NoRoom; }
	// 경합 — 내가 본 설정과 지금 설정이 다르면 준비 거부 (docs/08 §8.4)
	if (bReady && Version != State.SettingsVersion)
	{
		if (Sender == LocalPlayerId)
		{
			FFPGRoomToast Toast;
			Toast.Type = TEXT("READY_REJECTED");
			Toast.Title = LOCTEXT("ReadyRejected", "준비 취소");
			Toast.Body = LOCTEXT("ReadyRejectedBody", "설정이 변경되어 준비가 취소되었습니다");
			Toast.Color = ToastRed;
			OnToast.Broadcast(Toast);
		}
		return EFPGRoomReject::StaleVersion;
	}
	P->bReady = bReady;
	UpdateLock();
	Changed();
	return EFPGRoomReject::None;
}

EFPGRoomReject UFPGRoomSubsystem::RequestAddBot(const FString& Sender, uint32 Version)
{
	const EFPGRoomReject R = CheckSettingChange(Sender, Version);
	if (R != EFPGRoomReject::None)          { return R; }
	if (State.Players.Num() >= MaxPlayers)  { return EFPGRoomReject::Unsupported; }
	AddBotInternal();
	const FFPGRoomPlayer& Bot = State.Players.Last();
	FFPGRoomToast Toast;
	Toast.Type = TEXT("PLAYER_JOIN");
	Toast.Title = FText::Format(LOCTEXT("Join", "{0} 님이 입장했습니다"), FText::FromString(Bot.Nickname));
	Toast.Color = ToastBlue;
	OnToast.Broadcast(Toast);
	UpdateLock();   // 새 참가자는 준비 전 — 잠금 풀림
	Changed();
	return EFPGRoomReject::None;
}

EFPGRoomReject UFPGRoomSubsystem::RequestRemoveBot(const FString& Sender, uint32 Version)
{
	const EFPGRoomReject R = CheckSettingChange(Sender, Version);
	if (R != EFPGRoomReject::None) { return R; }
	const int32 Index = State.Players.FindLastByPredicate([](const FFPGRoomPlayer& P) { return P.bBot; });
	if (Index == INDEX_NONE)       { return EFPGRoomReject::Unsupported; }
	const FString Name = State.Players[Index].Nickname;
	State.Players.RemoveAt(Index);
	FFPGRoomToast Toast;
	Toast.Type = TEXT("PLAYER_LEAVE");
	Toast.Title = FText::Format(LOCTEXT("Leave", "{0} 님이 퇴장했습니다"), FText::FromString(Name));
	Toast.Color = ToastGrey;
	OnToast.Broadcast(Toast);
	UpdateLock();
	Changed();
	return EFPGRoomReject::None;
}

EFPGRoomReject UFPGRoomSubsystem::RequestStart(const FString& Sender)
{
	if (!bInRoom)                              { return EFPGRoomReject::NoRoom; }
	if (Sender != State.HostId)                { return EFPGRoomReject::NotHost; }
	if (State.Lock != EFPGRoomLock::Locked)    { return EFPGRoomReject::NotReady; }   // 전원 준비 = LOCKED
	if (!IsModeLaunchable(State.ModeId))       { return EFPGRoomReject::Unsupported; }
	State.Lock = EFPGRoomLock::Starting;
	State.StartIn = StartDelaySec;
	Changed();
	return EFPGRoomReject::None;
}

EFPGRoomReject UFPGRoomSubsystem::RequestCancelStart(const FString& Sender)
{
	if (!bInRoom)                              { return EFPGRoomReject::NoRoom; }
	if (Sender != State.HostId)                { return EFPGRoomReject::NotHost; }
	if (State.Lock != EFPGRoomLock::Starting)  { return EFPGRoomReject::None; }
	State.Lock = EFPGRoomLock::Open;
	UpdateLock();
	Changed();
	return EFPGRoomReject::None;
}

void UFPGRoomSubsystem::ReturnToRoom()
{
	if (!bInRoom) { return; }
	State.Lock = EFPGRoomLock::Open;
	int32 k = 0;
	for (FFPGRoomPlayer& P : State.Players)
	{
		P.bReady = false;
		P.BotReadyIn = P.bBot ? BotReadyDelay * (0.6f + 0.25f * ++k) : -1.f;
	}
	Changed();
}

void UFPGRoomSubsystem::UpdateLock()
{
	if (State.Lock == EFPGRoomLock::Starting || State.Lock == EFPGRoomLock::InGame) { return; }
	// 최소 2인 (docs/04 §4.6 "최소 시작 인원 2인")
	bool bAllReady = State.Players.Num() >= 2;
	for (const FFPGRoomPlayer& P : State.Players) { bAllReady &= P.bReady; }
	State.Lock = bAllReady ? EFPGRoomLock::Locked : EFPGRoomLock::Open;
}

void UFPGRoomSubsystem::Advance(float DeltaSec)
{
	if (!bInRoom) { return; }
	bool bDirty = false;
	if (State.Lock == EFPGRoomLock::Open)
	{
		for (FFPGRoomPlayer& P : State.Players)
		{
			if (!P.bBot || P.bReady || P.BotReadyIn < 0.f) { continue; }
			P.BotReadyIn -= DeltaSec;
			if (P.BotReadyIn <= 0.f)
			{
				P.BotReadyIn = -1.f;
				P.bReady = true;
				bDirty = true;
			}
		}
		if (bDirty) { UpdateLock(); }
	}
	else if (State.Lock == EFPGRoomLock::Starting)
	{
		State.StartIn -= DeltaSec;
		if (State.StartIn <= 0.f)
		{
			State.StartIn = 0.f;
			State.Lock = EFPGRoomLock::InGame;
			Changed();
			OnStartMatch.Broadcast();
			return;
		}
	}
	if (bDirty) { Changed(); }
}

#undef LOCTEXT_NAMESPACE
