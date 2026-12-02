// FPG — 경기 기록 (서버). 획득·구매·아이템 사용·피해·격추를 한곳에 모읍니다.
//
// 쓰임새
//   - HUD: 내 기체 관련 최근 알림(토스트), 킬 피드
//   - 자동 테스트: 경기 끝에 보고서(Saved/Logs/FPGMatchReport_<맵>.txt)로 씀
//
// 🔴 P3 — 기록은 서버에서 일어난 일만 받습니다. 클라이언트 예측 결과를 넣지 않습니다.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "FPGMatchStats.generated.h"

UENUM()
enum class EFPGMatchEvent : uint8
{
	Coin, Box, BoxFullCredit, Purchase, Repair, ItemUse, ItemEffect, Damage, Kill, Death, Respawn, Eliminated, Info, AircraftSwap, AircraftOffer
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

	/** 사람이 읽는 표시 이름 (봇 이름표와 같은 것). */
	static FString NameOf(const AActor* Actor);

	/** 보고서를 파일로 씁니다. 반환: 경로. */
	FString WriteReport(const FString& MapId, const FString& Extra) const;

private:
	TArray<FFPGMatchEventRecord> Events;
};
