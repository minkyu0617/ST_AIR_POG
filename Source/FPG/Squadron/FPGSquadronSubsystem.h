// FPG — 부대(클랜) 결성·가입·엠블럼 (D-35, docs/17 §17.16).
//
// ⚠️ M3 전까지는 오프라인 스텁입니다 (UFPGRoomSubsystem 과 같은 방식).
//   - 부대 목록은 이 컴퓨터의 세이브 슬롯 "FPGSquadronDb" 에 있습니다 = 서버 DB 대역.
//   - 시안 부대(DT_Squadron: 매·독수리·번개·별)는 가상 부대원이 있는 부대로, 가입해 볼 수 있습니다.
//   그래도 "서버 권위" 모양은 M3 그대로 둡니다 — 모든 요청은 보낸 사람 ID 를 받고,
//   이 클래스가 규칙(이름·태그·인원·부대장 권한·엠블럼 조각)을 검사합니다.
//   M3 에서는 이 검사가 부대 서버(백엔드 미정 — D-35 미결정)에서 돌고, 클라이언트는 결과만 받습니다.
//
// 🔴 P3 — UI 의 버튼 비활성은 편의일 뿐입니다. 실제 거부는 Request* 함수가 합니다.
// 🔴 P8 — 부대는 외형(엠블럼·태그)만. 부대 보너스·스탯은 넣지 않습니다.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Squadron/FPGEmblem.h"
#include "FPGSquadronSubsystem.generated.h"

class UFPGDataRegistry;

/** 요청 거부 사유. None = 통과. */
enum class EFPGSquadronReject : uint8
{
	None,
	NotFound,        // 그런 부대 없음
	AlreadyMember,   // 이미 다른 부대 소속 (한 사람 한 부대)
	NotMember,       // 소속 부대 없음
	NotLeader,       // 부대장만 할 수 있음
	Full,            // 인원 초과
	BadName,         // 이름 길이·문자
	BadTag,          // 태그 형식
	TagTaken,        // 태그 중복
	BadEmblem,       // 엠블럼 조각 오류 (FPGEmblem::Validate)
	PresetLocked,    // 시안 부대의 엠블럼·이름은 바꿀 수 없음
};

USTRUCT()
struct FFPGSquadronMember
{
	GENERATED_BODY()

	UPROPERTY() FString Id;
	UPROPERTY() FString Nickname;
	/** 가상 부대원 (시안 부대). */
	UPROPERTY() bool bVirtual = false;
};

/** 부대 한 개 — 서버 DB 한 행. Members[0] 이 부대장. */
USTRUCT()
struct FFPGSquadronRecord
{
	GENERATED_BODY()

	UPROPERTY() FString Id;
	UPROPERTY() FString Name;
	UPROPERTY() FString Tag;
	/** FFPGEmblem::ToCode() */
	UPROPERTY() FString EmblemCode;
	UPROPERTY() TArray<FFPGSquadronMember> Members;
	/** DT_Squadron 행 ID (시안 부대). 비면 사용자가 결성한 부대. */
	UPROPERTY() FName PresetId;
	/** 이름·엠블럼이 바뀔 때마다 ++ (M3: 방 참가자의 캐시 갱신 판단). */
	UPROPERTY() int32 Version = 0;

	const FString& LeaderId() const { static const FString Empty; return Members.Num() > 0 ? Members[0].Id : Empty; }
	FFPGEmblem GetEmblem() const { FFPGEmblem E; FFPGEmblem::FromCode(EmblemCode, E); return E; }
};

/** 오프라인 부대 DB (서버 대역). */
UCLASS()
class FPG_API UFPGSquadronDb : public USaveGame
{
	GENERATED_BODY()

public:
	static constexpr int32 CurrentVersion = 1;

	/** 반드시 첫 필드 (docs/17 §17.9 와 같은 규칙). */
	UPROPERTY() int32 SaveVersion = CurrentVersion;
	UPROPERTY() TArray<FFPGSquadronRecord> Squadrons;
	UPROPERTY() int32 Serial = 0;
};

DECLARE_MULTICAST_DELEGATE(FFPGSquadronEvent);

UCLASS()
class FPG_API UFPGSquadronSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	static UFPGSquadronSubsystem* Get(const UObject* WorldContext);

	static constexpr const TCHAR* SlotName = TEXT("FPGSquadronDb");
	/** 이 컴퓨터의 플레이어 ID — 방(UFPGRoomSubsystem) 과 같은 값. M3 에서는 SteamID 문자열. */
	static constexpr const TCHAR* LocalPlayerId = TEXT("local");

	// ── 규칙 (설계 규칙 — 밸런스 수치가 아니라 P5 대상 아님. UFPGRoomSubsystem::MaxPlayers 와 같은 취급) ──
	static constexpr int32 MaxMembers = 30;
	static constexpr int32 NameMinLen = 2;
	static constexpr int32 NameMaxLen = 16;
	static constexpr int32 TagMinLen = 2;
	static constexpr int32 TagMaxLen = 5;

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;

	/**
	 * 세이브를 읽지도 쓰지도 않고 시작합니다 (자동 테스트). 시안 부대는 InRegistry 에서 채웁니다.
	 */
	void InitForTest(const UFPGDataRegistry* InRegistry);

	// ── 조회 ──
	const TArray<FFPGSquadronRecord>& GetAll() const;
	const FFPGSquadronRecord* Find(const FString& SquadronId) const;
	/** 이 플레이어가 속한 부대 (없으면 nullptr). */
	const FFPGSquadronRecord* FindByMember(const FString& PlayerId) const;
	const FFPGSquadronRecord* GetLocalSquadron() const { return FindByMember(LocalPlayerId); }
	bool IsLeader(const FString& PlayerId) const;

	/** 홈 → 경기 URL 옵션 "?FPGPlayEmblem=<코드>?FPGPlayTag=<태그>" — 소속 부대가 없으면 빈 문자열. */
	FString BuildPlayUrlOptions() const;

	// ── 요청 (서버 검증) ──
	/** 부대 결성 — 보낸 사람이 부대장. 성공하면 OutId 에 새 부대 ID. */
	EFPGSquadronReject RequestCreate(const FString& Sender, const FString& Nickname, const FString& Name, const FString& Tag,
		const FFPGEmblem& Emblem, FString* OutId = nullptr);
	EFPGSquadronReject RequestJoin(const FString& Sender, const FString& Nickname, const FString& SquadronId);
	/** 탈퇴 — 부대장이 나가면 다음 부대원이 부대장. 마지막 사람이 나가면 해산. */
	EFPGSquadronReject RequestLeave(const FString& Sender);
	/** 엠블럼 변경 — 부대장만. 부대원 모두의 기체에 반영됩니다. */
	EFPGSquadronReject RequestSetEmblem(const FString& Sender, const FFPGEmblem& Emblem);
	/** 부대원 내보내기 — 부대장만. 자기 자신은 RequestLeave. */
	EFPGSquadronReject RequestKick(const FString& Sender, const FString& MemberId);

	/** 이름·태그 형식 검사 (UI 미리 알림용으로도 씀). 대문자로 바꾼 태그를 돌려줍니다. */
	static bool IsValidName(const FString& Name);
	static bool NormalizeTag(const FString& InTag, FString& OutTag);

	static FText RejectText(EFPGSquadronReject R);

	/** 이름·엠블럼·소속이 바뀔 때마다. */
	FFPGSquadronEvent OnChanged;

private:
	const UFPGDataRegistry* Registry() const;
	FFPGSquadronRecord* FindMutable(const FString& SquadronId);
	/** 시안 부대를 DT_Squadron 에서 채우거나 갱신 (가상 부대원 유지 + 실제 부대원 보존). */
	void SyncPresets();
	void Commit();

	UPROPERTY(Transient) TObjectPtr<UFPGSquadronDb> Db;
	TWeakObjectPtr<const UFPGDataRegistry> TestRegistry;
	bool bPersist = true;
};
