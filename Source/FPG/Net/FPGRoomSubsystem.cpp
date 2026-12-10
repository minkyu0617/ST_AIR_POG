#include "Net/FPGRoomSubsystem.h"

#include "Core/Services/FPGDataRegistry.h"
#include "Core/Services/FPGProfileSubsystem.h"
#include "Core/Types/FPGDataRowTypes.h"
#include "Gameplay/FPGTeamBattle.h"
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
	// 레이스 규칙(체크포인트·결승선)은 아직 없습니다 (FPG.md §1). 팀 전투는 5:5 라운드제 (D-37).
	return ModeId == TEXT("BattleFFA") || ModeId == FPGTeamBattle::ModeId();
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
	SpectatorSerial = 0;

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

const FFPGRoomSpectator* UFPGRoomSubsystem::FindSpectator(const FString& Id) const
{
	return State.Spectators.FindByPredicate([&Id](const FFPGRoomSpectator& S) { return S.Id == Id; });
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
	// 팀 모드면 인원이 적은 팀으로 (자동 균등 배분 — docs/04 §4.6-6)
	if (IsTeamMode(State.ModeId)) { Bot.Team = CountTeam(0) <= CountTeam(1) ? 0 : 1; }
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
	// 관전석은 팀전에만 (D-58) — 다른 모드로 바뀌면 관전하던 사람은 선수 자리로
	if (ModeId != FPGTeamBattle::ModeId()) { ClearSpectatorsForMode(); }
	// 팀 모드면 번갈아 배정 (자동 균등 배분 — docs/04 §4.6-6)
	for (int32 i = 0; i < State.Players.Num(); ++i) { State.Players[i].Team = IsTeamMode(ModeId) ? i % 2 : 0; }
	// 5:5 팀전 — 빈자리를 봇으로 채웁니다 (오프라인 방, D-37).
	if (ModeId == FPGTeamBattle::ModeId()) { FillTeams(); }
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
	if (State.Lock == EFPGRoomLock::Starting || State.Lock == EFPGRoomLock::Selecting || State.Lock == EFPGRoomLock::InGame) { return EFPGRoomReject::Locked; }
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
	// 팀전은 5초 카운트다운 대신 출격 준비 화면으로 (D-37). 보통은 전원 준비 즉시 자동으로 넘어갑니다.
	if (State.ModeId == FPGTeamBattle::ModeId()) { BeginSelecting(); return EFPGRoomReject::None; }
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

// ── 관전 (D-58) ──────────────────────────────────────────

void UFPGRoomSubsystem::SpectatorToast(FName Type, const FText& Title)
{
	FFPGRoomToast Toast;
	Toast.Type = Type;
	Toast.Title = Title;
	Toast.Body = FText::Format(LOCTEXT("SpecCount", "관전석 {0}/{1}"), FText::AsNumber(State.Spectators.Num()), FText::AsNumber(MaxSpectators));
	Toast.Color = ToastGrey;
	OnToast.Broadcast(Toast);
}

EFPGRoomReject UFPGRoomSubsystem::RequestSpectate(const FString& Sender)
{
	if (!bInRoom)                                     { return EFPGRoomReject::NoRoom; }
	if (State.Lock != EFPGRoomLock::Open)             { return EFPGRoomReject::Locked; }
	if (State.ModeId != FPGTeamBattle::ModeId())      { return EFPGRoomReject::Unsupported; }
	if (State.Spectators.Num() >= MaxSpectators)      { return EFPGRoomReject::Unsupported; }
	const int32 Index = State.Players.IndexOfByPredicate([&Sender](const FFPGRoomPlayer& P) { return P.Id == Sender && !P.bBot; });
	if (Index == INDEX_NONE)                          { return EFPGRoomReject::NoRoom; }
	const FFPGRoomPlayer P = State.Players[Index];
	FFPGRoomSpectator S;
	S.Id = P.Id;
	S.Nickname = P.Nickname;
	S.AircraftId = P.AircraftId;
	S.SquadronTag = P.SquadronTag;
	S.EmblemCode = P.EmblemCode;
	State.Spectators.Add(S);
	State.Players.RemoveAt(Index);
	// 빈 선수 자리는 같은 팀 봇으로 (다른 사람의 팀은 그대로 — AddBotInternal 이 인원이 적은 팀을 고름)
	const int32 Size = GetTeamSize();
	while (State.Players.Num() < Size * 2) { AddBotInternal(); }
	SpectatorToast(TEXT("SPECTATE"), FText::Format(LOCTEXT("ToSpec", "{0} 님이 관전석으로 옮겼습니다"), FText::FromString(S.Nickname)));
	UpdateLock();
	Changed();
	return EFPGRoomReject::None;
}

EFPGRoomReject UFPGRoomSubsystem::RequestPlay(const FString& Sender)
{
	if (!bInRoom)                                     { return EFPGRoomReject::NoRoom; }
	if (State.Lock != EFPGRoomLock::Open)             { return EFPGRoomReject::Locked; }
	const int32 SIndex = State.Spectators.IndexOfByPredicate([&Sender](const FFPGRoomSpectator& S) { return S.Id == Sender && !S.bBot; });
	if (SIndex == INDEX_NONE)                         { return EFPGRoomReject::NoRoom; }
	const bool bTeam = IsTeamMode(State.ModeId);
	const int32 Cap = State.ModeId == FPGTeamBattle::ModeId() ? GetTeamSize() * 2 : MaxPlayers;
	int32 Seat = State.Players.Num();
	int32 Team = bTeam ? (CountTeam(0) <= CountTeam(1) ? 0 : 1) : 0;
	if (State.Players.Num() >= Cap)
	{
		// 자리가 가득 — 봇 하나를 내보내고 그 자리(팀)에 앉습니다. 사람만 가득이면 거부.
		Seat = State.Players.FindLastByPredicate([](const FFPGRoomPlayer& P) { return P.bBot; });
		if (Seat == INDEX_NONE)                       { return EFPGRoomReject::Unsupported; }
		Team = State.Players[Seat].Team;
		State.Players.RemoveAt(Seat);
	}
	const FFPGRoomSpectator S = State.Spectators[SIndex];
	State.Spectators.RemoveAt(SIndex);
	FFPGRoomPlayer P;
	P.Id = S.Id;
	P.Nickname = S.Nickname;
	P.AircraftId = S.AircraftId.IsNone() ? FName(TEXT("AIRCRAFT_FALCON")) : S.AircraftId;
	P.SquadronTag = S.SquadronTag;
	P.EmblemCode = S.EmblemCode;
	P.Team = Team;
	State.Players.Insert(P, Seat);
	SpectatorToast(TEXT("SPECTATE"), FText::Format(LOCTEXT("ToPlay", "{0} 님이 선수로 참가합니다"), FText::FromString(S.Nickname)));
	UpdateLock();
	Changed();
	return EFPGRoomReject::None;
}

EFPGRoomReject UFPGRoomSubsystem::RequestAddSpectatorBot(const FString& Sender, uint32 Version)
{
	const EFPGRoomReject R = CheckSettingChange(Sender, Version);
	if (R != EFPGRoomReject::None)                    { return R; }
	if (State.ModeId != FPGTeamBattle::ModeId())      { return EFPGRoomReject::Unsupported; }
	if (State.Spectators.Num() >= MaxSpectators)      { return EFPGRoomReject::Unsupported; }
	FFPGRoomSpectator S;
	S.Id = FString::Printf(TEXT("spec-%d"), ++SpectatorSerial);
	S.Nickname = FString::Printf(TEXT("WATCH-%d"), SpectatorSerial);
	S.bBot = true;
	State.Spectators.Add(S);
	SpectatorToast(TEXT("PLAYER_JOIN"), FText::Format(LOCTEXT("SpecJoin", "{0} 님이 관전석에 앉았습니다"), FText::FromString(S.Nickname)));
	Changed();
	return EFPGRoomReject::None;
}

EFPGRoomReject UFPGRoomSubsystem::RequestRemoveSpectatorBot(const FString& Sender, uint32 Version)
{
	const EFPGRoomReject R = CheckSettingChange(Sender, Version);
	if (R != EFPGRoomReject::None) { return R; }
	const int32 Index = State.Spectators.FindLastByPredicate([](const FFPGRoomSpectator& S) { return S.bBot; });
	if (Index == INDEX_NONE)       { return EFPGRoomReject::Unsupported; }
	const FString Name = State.Spectators[Index].Nickname;
	State.Spectators.RemoveAt(Index);
	SpectatorToast(TEXT("PLAYER_LEAVE"), FText::Format(LOCTEXT("SpecLeave", "{0} 님이 관전석을 떠났습니다"), FText::FromString(Name)));
	Changed();
	return EFPGRoomReject::None;
}

void UFPGRoomSubsystem::ClearSpectatorsForMode()
{
	TArray<FFPGRoomSpectator> Old = MoveTemp(State.Spectators);
	State.Spectators.Reset();
	for (const FFPGRoomSpectator& S : Old)
	{
		if (S.bBot) { continue; }
		if (State.Players.Num() >= MaxPlayers)
		{
			const int32 Bot = State.Players.FindLastByPredicate([](const FFPGRoomPlayer& P) { return P.bBot; });
			if (Bot == INDEX_NONE) { continue; }   // 사람만 10명 — M3 에서는 방에서 내보내야 함 (오프라인에서는 생길 수 없음)
			State.Players.RemoveAt(Bot);
		}
		FFPGRoomPlayer P;
		P.Id = S.Id;
		P.Nickname = S.Nickname;
		P.AircraftId = S.AircraftId.IsNone() ? FName(TEXT("AIRCRAFT_FALCON")) : S.AircraftId;
		P.SquadronTag = S.SquadronTag;
		P.EmblemCode = S.EmblemCode;
		State.Players.Insert(P, 0);
	}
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
		P.bPicked = false;
		P.BotPickIn = -1.f;
	}
	Changed();
}

// ── 팀전: 팀 채우기 · 출격 준비 (D-37) ────────────────────

const UFPGDataRegistry* UFPGRoomSubsystem::Registry() const
{
	if (RegistryOverride) { return RegistryOverride; }
	const UGameInstance* GI = GetGameInstance();
	return GI ? GI->GetSubsystem<UFPGDataRegistry>() : nullptr;
}

int32 UFPGRoomSubsystem::GetTeamSize() const
{
	const UFPGDataRegistry* Reg = Registry();
	const FFPGModeRow* Row = Reg ? Reg->FindMode(FPGTeamBattle::ModeId()) : nullptr;
	return FMath::Clamp(Row && Row->TeamSize > 0 ? Row->TeamSize : 5, 1, MaxPlayers / 2);
}

int32 UFPGRoomSubsystem::CountTeam(int32 Team) const
{
	int32 N = 0;
	for (const FFPGRoomPlayer& P : State.Players) { N += P.Team == Team ? 1 : 0; }
	return N;
}

bool UFPGRoomSubsystem::IsTeamFull() const
{
	const int32 Size = GetTeamSize();
	return CountTeam(0) == Size && CountTeam(1) == Size;
}

void UFPGRoomSubsystem::FillTeams()
{
	const int32 Size = GetTeamSize();
	while (State.Players.Num() < Size * 2) { AddBotInternal(); }
	// 사람·봇 순서와 무관하게 번갈아 배정 — 사람(방장)은 0번(레드)
	for (int32 i = 0; i < State.Players.Num(); ++i) { State.Players[i].Team = i % 2; }
}

void UFPGRoomSubsystem::BeginSelecting()
{
	if (State.Lock != EFPGRoomLock::Locked && State.Lock != EFPGRoomLock::Open) { return; }
	const UFPGDataRegistry* Reg = Registry();
	const FFPGModeRow* Mode = Reg ? Reg->FindMode(FPGTeamBattle::ModeId()) : nullptr;
	State.Lock = EFPGRoomLock::Selecting;
	State.SelectTotal = SelectSecOverride > 0.f ? SelectSecOverride : (Mode && Mode->SelectSec > 0.f ? Mode->SelectSec : 60.f);
	State.SelectIn = State.SelectTotal;
	int32 k = 0;
	for (FFPGRoomPlayer& P : State.Players) { P.RoleId = NAME_None; }
	FillRoles();   // 방 순서대로 — 사람(0번)이 첫 역할부터. 선택 화면에서 바꿀 수 있습니다.
	for (FFPGRoomPlayer& P : State.Players)
	{
		P.bPicked = false;
		if (P.bBot)
		{
			PickForBot(P, ++k);   // 고민 중에도 무엇을 보고 있는지 보이도록 미리 채움
			P.BotPickIn = BotPickDelay * (0.5f + 0.15f * k);
		}
		else if (P.Id == LocalPlayerId)
		{
			DefaultPickForLocal(P);
		}
	}
	FFPGRoomToast Toast;
	Toast.Type = TEXT("SELECT_BEGIN");
	Toast.Title = LOCTEXT("SelectBegin", "출격 준비");
	Toast.Body = FText::Format(LOCTEXT("SelectBeginBody", "{0}초 안에 조종사 · 전투기 · 아이템 {1}개를 고르세요"),
		FText::AsNumber(FMath::RoundToInt(State.SelectTotal)), FText::AsNumber(Mode && Mode->StartItemCount > 0 ? Mode->StartItemCount : 2));
	Toast.Color = ToastBlue;
	OnToast.Broadcast(Toast);
	Changed();
}

void UFPGRoomSubsystem::FinishSelecting()
{
	int32 Salt = 0;
	for (FFPGRoomPlayer& P : State.Players)
	{
		++Salt;
		if (P.bPicked) { continue; }
		// 시간 안에 확정하지 않으면 지금 고른 것(없으면 기본값)으로 출격
		if (P.bBot) { PickForBot(P, Salt); }
		else if (P.AircraftId.IsNone() || P.PilotId.IsNone() || P.Items.Num() == 0) { DefaultPickForLocal(P); }
		P.bPicked = true;
	}
	FillRoles();
	State.SelectIn = 0.f;
	State.Lock = EFPGRoomLock::InGame;
	Changed();
	OnStartMatch.Broadcast();
}

void UFPGRoomSubsystem::PickForBot(FFPGRoomPlayer& Bot, int32 Salt) const
{
	const UFPGDataRegistry* Reg = Registry();
	if (!Reg) { return; }
	FRandomStream Rng(int32(GetTypeHash(Bot.Id)) ^ (Salt * 7919) ^ int32(State.SettingsVersion * 104729));
	TArray<FName> Aircraft;
	for (const FName& Id : Reg->GetAircraftIds())
	{
		const FFPGAircraftRow* Row = Reg->FindAircraft(Id);
		if (Row && Row->Tier != TEXT("Premium")) { Aircraft.Add(Id); }
	}
	if (Aircraft.Num() > 0) { Bot.AircraftId = Aircraft[Rng.RandRange(0, Aircraft.Num() - 1)]; }
	const TArray<FName> Pilots = Reg->GetPilotIds();
	if (Pilots.Num() > 0) { Bot.PilotId = Pilots[Rng.RandRange(0, Pilots.Num() - 1)]; }
	TArray<FName> Pool = FPGTeamBattle::SelectableItems(*Reg);
	const FFPGModeRow* Mode = Reg->FindMode(FPGTeamBattle::ModeId());
	const int32 Count = Mode && Mode->StartItemCount > 0 ? Mode->StartItemCount : 2;
	Bot.Items.Reset();
	while (Bot.Items.Num() < Count && Pool.Num() > 0)
	{
		Bot.Items.Add(Pool[Rng.RandRange(0, Pool.Num() - 1)]);
		Pool.Remove(Bot.Items.Last());
	}
}

void UFPGRoomSubsystem::DefaultPickForLocal(FFPGRoomPlayer& Me) const
{
	const UFPGDataRegistry* Reg = Registry();
	const UGameInstance* GI = GetGameInstance();
	const UFPGProfileSubsystem* Prof = GI ? GI->GetSubsystem<UFPGProfileSubsystem>() : nullptr;
	if (Prof)
	{
		const FName Air = Prof->GetProfile()->AircraftId;
		Me.AircraftId = Prof->IsAircraftUnlocked(Air) ? Air : FName(TEXT("AIRCRAFT_FALCON"));
		const FName Pilot = Prof->GetProfile()->PilotId;
		Me.PilotId = Prof->IsPilotUnlocked(Pilot) ? Pilot : FName(TEXT("PILOT_VEGA"));
	}
	if (Me.AircraftId.IsNone()) { Me.AircraftId = TEXT("AIRCRAFT_FALCON"); }
	if (Me.PilotId.IsNone()) { Me.PilotId = TEXT("PILOT_VEGA"); }
	if (Reg && Me.Items.Num() == 0)
	{
		const FFPGModeRow* Mode = Reg->FindMode(FPGTeamBattle::ModeId());
		Me.Items = FPGTeamBattle::DefaultItems(*Reg, Mode && Mode->StartItemCount > 0 ? Mode->StartItemCount : 2);
	}
}

EFPGRoomReject UFPGRoomSubsystem::RequestSetPick(const FString& Sender, FName PilotId, FName AircraftId, const TArray<FName>& Items)
{
	if (!bInRoom)                                  { return EFPGRoomReject::NoRoom; }
	if (State.Lock != EFPGRoomLock::Selecting)     { return EFPGRoomReject::Locked; }
	FFPGRoomPlayer* P = State.Players.FindByPredicate([&Sender](const FFPGRoomPlayer& X) { return X.Id == Sender; });
	if (!P)                                        { return EFPGRoomReject::NoRoom; }
	if (P->bPicked)                                { return EFPGRoomReject::Locked; }
	const UFPGDataRegistry* Reg = Registry();
	const UGameInstance* GI = GetGameInstance();
	// 잠금 해제 여부는 이 PC 의 프로필로만 확인할 수 있습니다 (M3: 서버가 진행도 DB 와 대조).
	const UFPGProfileSubsystem* Prof = (GI && Sender == LocalPlayerId) ? GI->GetSubsystem<UFPGProfileSubsystem>() : nullptr;
	if (!AircraftId.IsNone())
	{
		const FFPGAircraftRow* Row = Reg ? Reg->FindAircraft(AircraftId) : nullptr;
		if (Reg && (!Row || Row->Tier == TEXT("Premium")))   { return EFPGRoomReject::Unsupported; }
		if (Prof && !Prof->IsAircraftUnlocked(AircraftId))   { return EFPGRoomReject::Unsupported; }
	}
	if (!PilotId.IsNone())
	{
		if (Reg && !Reg->FindPilot(PilotId))                 { return EFPGRoomReject::Unsupported; }
		if (Prof && !Prof->IsPilotUnlocked(PilotId))         { return EFPGRoomReject::Unsupported; }
	}
	if (Items.Num() > 0 && Reg)
	{
		const FFPGModeRow* Mode = Reg->FindMode(FPGTeamBattle::ModeId());
		if (!FPGTeamBattle::IsValidItemSet(*Reg, Items, Mode && Mode->StartItemCount > 0 ? Mode->StartItemCount : 2)) { return EFPGRoomReject::Unsupported; }
	}
	if (!AircraftId.IsNone()) { P->AircraftId = AircraftId; }
	if (!PilotId.IsNone())    { P->PilotId = PilotId; }
	if (Items.Num() > 0)      { P->Items = Items; }
	Changed();
	return EFPGRoomReject::None;
}

EFPGRoomReject UFPGRoomSubsystem::RequestConfirmPick(const FString& Sender)
{
	if (!bInRoom)                                  { return EFPGRoomReject::NoRoom; }
	if (State.Lock != EFPGRoomLock::Selecting)     { return EFPGRoomReject::Locked; }
	FFPGRoomPlayer* P = State.Players.FindByPredicate([&Sender](const FFPGRoomPlayer& X) { return X.Id == Sender; });
	if (!P)                                        { return EFPGRoomReject::NoRoom; }
	if (P->AircraftId.IsNone() || P->PilotId.IsNone() || P->Items.Num() == 0) { DefaultPickForLocal(*P); }
	if (P->RoleId.IsNone()) { FillRoles(); }
	P->bPicked = true;
	Changed();
	return EFPGRoomReject::None;
}

EFPGRoomReject UFPGRoomSubsystem::RequestSetRole(const FString& Sender, FName RoleId)
{
	if (!bInRoom)                                  { return EFPGRoomReject::NoRoom; }
	if (State.Lock != EFPGRoomLock::Selecting)     { return EFPGRoomReject::Locked; }
	FFPGRoomPlayer* P = State.Players.FindByPredicate([&Sender](const FFPGRoomPlayer& X) { return X.Id == Sender; });
	if (!P)                                        { return EFPGRoomReject::NoRoom; }
	if (P->bPicked)                                { return EFPGRoomReject::Locked; }
	const UFPGDataRegistry* Reg = Registry();
	if (!Reg || !Reg->FindTeamRole(RoleId))        { return EFPGRoomReject::Unsupported; }
	if (P->RoleId == RoleId)                       { return EFPGRoomReject::None; }
	const int32 Team = P->Team;
	FFPGRoomPlayer* Holder = State.Players.FindByPredicate([&](const FFPGRoomPlayer& X) { return &X != P && X.Team == Team && X.RoleId == RoleId; });
	if (Holder)
	{
		// 사람·확정한 팀원의 역할은 뺏을 수 없습니다. 고민 중인 봇은 내 역할과 바꿔 줍니다.
		if (!Holder->bBot || Holder->bPicked)      { return EFPGRoomReject::Taken; }
		Holder->RoleId = P->RoleId;
	}
	P->RoleId = RoleId;
	FillRoles();
	Changed();
	return EFPGRoomReject::None;
}

void UFPGRoomSubsystem::FillRoles()
{
	const UFPGDataRegistry* Reg = Registry();
	const TArray<FName> All = Reg ? Reg->GetTeamRoleIds() : TArray<FName>();
	if (All.Num() == 0) { return; }
	for (int32 T = 0; T < 2; ++T)
	{
		TArray<FName> Free = All;
		for (FFPGRoomPlayer& P : State.Players)
		{
			if (P.Team != T) { continue; }
			if (Free.Contains(P.RoleId)) { Free.Remove(P.RoleId); }
			else { P.RoleId = NAME_None; }   // 없거나 겹침
		}
		for (FFPGRoomPlayer& P : State.Players)
		{
			if (P.Team == T && P.RoleId.IsNone() && Free.Num() > 0) { P.RoleId = Free[0]; Free.RemoveAt(0); }
		}
	}
}

void UFPGRoomSubsystem::UpdateLock()
{
	if (State.Lock == EFPGRoomLock::Starting || State.Lock == EFPGRoomLock::Selecting || State.Lock == EFPGRoomLock::InGame) { return; }
	// 최소 2인 (docs/04 §4.6 "최소 시작 인원 2인"). 팀전은 두 팀이 TeamSize 로 가득 차야 (5:5, D-37).
	bool bAllReady = State.Players.Num() >= 2;
	if (State.ModeId == FPGTeamBattle::ModeId()) { bAllReady &= IsTeamFull(); }
	for (const FFPGRoomPlayer& P : State.Players) { bAllReady &= P.bReady; }
	State.Lock = bAllReady ? EFPGRoomLock::Locked : EFPGRoomLock::Open;
}

void UFPGRoomSubsystem::Advance(float DeltaSec)
{
	if (!bInRoom) { return; }
	bool bDirty = false;
	// 팀전 — 사람이 마지막으로 준비를 눌러 LOCKED 가 된 경우도 다음 틱에 출격 준비 화면으로 (D-37)
	if (State.Lock == EFPGRoomLock::Locked && State.ModeId == FPGTeamBattle::ModeId()) { BeginSelecting(); return; }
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
		// 팀전 — 전원 준비가 되면 방장 버튼 없이 바로 출격 준비 화면 (사용자 요구, D-37)
		if (State.Lock == EFPGRoomLock::Locked && State.ModeId == FPGTeamBattle::ModeId()) { BeginSelecting(); return; }
	}
	else if (State.Lock == EFPGRoomLock::Selecting)
	{
		State.SelectIn -= DeltaSec;
		int32 Salt = 0;
		for (FFPGRoomPlayer& P : State.Players)
		{
			++Salt;
			if (!P.bBot || P.bPicked || P.BotPickIn < 0.f) { continue; }
			P.BotPickIn -= DeltaSec;
			if (P.BotPickIn <= 0.f)
			{
				PickForBot(P, Salt);
				P.bPicked = true;
				P.BotPickIn = -1.f;
				bDirty = true;
			}
		}
		const bool bAllPicked = !State.Players.ContainsByPredicate([](const FFPGRoomPlayer& P) { return !P.bPicked; });
		if (bAllPicked || State.SelectIn <= 0.f)
		{
			FinishSelecting();
			return;
		}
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
