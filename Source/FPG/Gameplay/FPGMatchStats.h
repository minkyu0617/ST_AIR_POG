// FPG — 경기 기록 (서버). 획득·구매·아이템 사용·피해·격추를 한곳에 모읍니다.
//
// 쓰임새
//   - HUD: 내 기체 관련 최근 알림(토스트), 킬 피드 · 연속 격추 알림 · 스코어보드 (D-72)
//   - 자동 테스트: 경기 끝에 보고서(Saved/Logs/FPGMatchReport_<맵>.txt)로 씀
//
// 전투 집계 (D-72, FPGKillTally.h) — 격추(Kill)·피해(Damage) 사건이 들어오면 여기서 바로 집계합니다.
//   사람마다 처치·격추당함·도움·피해·연승·연속 격추 단계를 기록하고, 격추 사건에 도움 명단·연속 단계를 붙이며,
//   도움마다 Assist 사건을 하나씩 더 남깁니다. 모든 모드(아이템전·팀전·시나리오)가 같은 규칙을 씁니다.
//
// 🔴 P3 — 기록은 서버에서 일어난 일만 받습니다. 클라이언트 예측 결과를 넣지 않습니다.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Gameplay/FPGKillTally.h"
#include "FPGMatchStats.generated.h"

UENUM()
enum class EFPGMatchEvent : uint8
{
	Coin, Box, BoxFullCredit, Purchase, Repair, ItemUse, ItemEffect, Damage, Kill, Death, Respawn, Eliminated, Info, AircraftSwap, AircraftOffer,
	/** 도움 (D-72) — Subject = 도운 사람, Other = 격추된 기체. 격추 사건 바로 뒤에 붙습니다. */
	Assist
};

struct FFPGMatchEventRecord
{
	double Time = 0.0;
	EFPGMatchEvent Kind = EFPGMatchEvent::Info;
	TWeakObjectPtr<AActor> Subject;   // 주체 (획득자·사용자·격추자)
	TWeakObjectPtr<AActor> Other;     // 대상 (피격자 등)
	FName ItemId;
	float Amount = 0.f;
	FString Text;                     // 화면·보고서용 한 줄

	// ── 격추 사건에만 (D-72, Record 가 채움) ──
	/** 도움 — 격추 전 ASSIST_WINDOW_SEC 안에 피해를 준 다른 상대. */
	TArray<TWeakObjectPtr<AActor>> Assisters;
	/** 격추한 사람의 연속 격추 단계 (1 = 한 번). 격추자 없음·아군 격추면 0. */
	int32 Multi = 0;
	/** 알림 단계 (FPGKillTally::AnnounceTier) — 0 없음 · 1 선제 격추 · 2~6 연속. */
	int32 Tier = 0;
	/** 아군을 격추함 (헤일스톰 광역 피해 등) — 처치로 치지 않습니다. */
	bool bTeamKill = false;
};

UCLASS()
class FPG_API UFPGMatchStats : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	static UFPGMatchStats* Get(const UObject* WorldContext);

	void Record(EFPGMatchEvent Kind, AActor* Subject, AActor* Other, FName ItemId, float Amount, const FString& Text);

	/** 이 기체에 관련된 최근 Seconds 초의 알림 (최신이 마지막). */
	TArray<FString> RecentFor(const AActor* Pawn, double Seconds, int32 Max) const;
	/** 최근 격추 Max 개 (최신이 마지막). */
	TArray<FString> RecentKills(double Seconds, int32 Max) const;

	const TArray<FFPGMatchEventRecord>& GetEvents() const { return Events; }

	/** 종류별 횟수. */
	int32 Count(EFPGMatchEvent Kind) const;
	/** 아이템별 사용 횟수. */
	TMap<FName, int32> ItemUseCounts() const;

	/** 전투 기록 (D-72) — 처치·격추당함·도움·피해·연속. 기록이 없으면 nullptr. */
	const FFPGCombatTally* FindTally(const AActor* Actor) const;
	/** FindTally 의 값 복사 (없으면 0). */
	FFPGCombatTally GetTally(const AActor* Actor) const;

	/** 사람이 읽는 표시 이름 (봇 이름표와 같은 것). */
	static FString NameOf(const AActor* Actor);

	/** 보고서를 파일로 씁니다. 반환: 경로. */
	FString WriteReport(const FString& MapId, const FString& Extra) const;

private:
	TArray<FFPGMatchEventRecord> Events;

	/** 전투 집계 (D-72). 키는 기체 — 아이템전 부활은 같은 기체를 다시 쓰므로 기록이 이어집니다. */
	TMap<TWeakObjectPtr<AActor>, FFPGCombatTally> Tallies;
	/** 이 경기의 처치 수 (선제 격추 판정). */
	int32 TotalKills = 0;
	/** 방금 넣은 격추 사건(Index)에 집계를 반영하고 도움 사건을 덧붙입니다. */
	void TallyKill(int32 Index);
};
