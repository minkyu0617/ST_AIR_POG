// FPG — 팀 신호 (D-50). 지도 핑과 LoL 식 신호 휠을 하나로 묶은 체계.
//
//   - 전체 지도(M)에서 우클릭        → 기본 핑 (지점 공유, docs/05 §5.4)
//   - 지도에서 우클릭 길게 · G 홀드  → 신호 휠: 공격 / 위험 / 이동 중 / 지원 요청
//   - 비행 중 G 홀드                 → 같은 휠, 지점 = 조준선 앞 (적이 조준선 근처면 그 적에 붙음)
//   - 게임패드 D-패드                → 휠 네 방향과 같은 신호를 바로
//
// 받는 사람: 팀전·시나리오 = 같은 팀 전원 (아군 봇은 가까운 몇 명이 신호대로 움직임),
//            개인전 = 보낸 사람 자신만 (경로 메모용, docs/05 §5.4).
//
// 🔴 P3 — 요청(RequestSignal)이 쿨다운·스팸·개수 제한을 검사하는 "서버 권위" 모양입니다.
//          M3 에서는 이 함수가 호스트에서 돌고 신호가 신뢰성 이벤트로 복제됩니다 (docs/08 §8.3).
// 🔴 P5 — 지속 시간·제한·봇 반응 수치는 DT_CombatTuning 의 SIGNAL_* 행.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "FPGSignals.generated.h"

class AFPGAircraftPawn;

/** 신호 종류. 휠 방향: 위 = 공격 · 오른쪽 = 이동 중 · 아래 = 지원 요청 · 왼쪽 = 위험 · 가운데 = 기본 핑. */
enum class EFPGSignal : uint8 { Ping, Attack, Danger, OnMyWay, Assist, Count };

/** 요청 거부 사유. */
enum class EFPGSignalReject : uint8 { None, NoSender, Cooldown, Muted };

struct FPG_API FFPGSignal
{
	int32 Id = 0;
	EFPGSignal Kind = EFPGSignal::Ping;
	/** 지점 (월드 cm). Target 이 있으면 따라가되, 적이 팀 레이더에서 사라지면 마지막으로 본 자리에 멈춥니다 (스텔스 추적 방지). */
	FVector Location = FVector::ZeroVector;
	TWeakObjectPtr<AActor> Target;
	TWeakObjectPtr<AFPGAircraftPawn> Sender;
	FString SenderName;
	/** −1 = 개인전 (보낸 사람만 봄). */
	int32 Team = -1;
	FLinearColor Color = FLinearColor::White;
	float StartTime = 0.f;
	float EndTime = 0.f;

	FVector GetLocation() const { return Location; }
};

namespace FPGSignals
{
	FPG_API FText Label(EFPGSignal Kind);
	/** 신호 고유색 — 기본 핑은 보낸 사람 색을 씁니다. */
	FPG_API FLinearColor KindColor(EFPGSignal Kind, const FLinearColor& SenderColor);
}

DECLARE_MULTICAST_DELEGATE_OneParam(FOnFPGSignal, const FFPGSignal&);

UCLASS()
class FPG_API UFPGSignalSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	static UFPGSignalSubsystem* Get(const UObject* WorldContext);

	/**
	 * 신호 요청 (서버 검증). Location = 지점, Target = 붙을 액터(적 기체 · 지원 요청이면 보낸 기체 자신).
	 * 통과하면 신호를 만들고 OnSignal 을 부르며, 팀 모드면 아군 봇 몇 명에게 명령을 줍니다.
	 */
	EFPGSignalReject RequestSignal(AFPGAircraftPawn* Sender, EFPGSignal Kind, const FVector& Location, AActor* Target);

	/** Viewer(보는 사람 기체)가 받는 살아 있는 신호들. */
	void GetVisibleSignals(const AFPGAircraftPawn* Viewer, TArray<FFPGSignal>& Out) const;

	/** 도배 제한으로 막힌 남은 시간 (초). */
	float GetMutedRemaining(const AFPGAircraftPawn* Sender) const;

	/** 신호 하나가 새로 생김 (받는 사람 판정은 듣는 쪽이 IsVisibleTo 로). */
	FOnFPGSignal OnSignal;

	static bool IsVisibleTo(const FFPGSignal& S, const AFPGAircraftPawn* Viewer);

private:
	struct FSenderState
	{
		float LastAt = -100.f;
		TArray<float> Recent;
		float MutedUntil = -1.f;
	};

	bool IsTeamContext() const;
	FString NameOf(const AFPGAircraftPawn* P) const;
	FLinearColor ColorOf(const AFPGAircraftPawn* P) const;
	void OrderBots(const FFPGSignal& S);
	void Prune(float Now);
	/** 대상이 붙은 신호의 지점을 갱신 — 보낸 팀이 지금 볼 수 있는 대상만. 읽을 때마다 부릅니다. */
	void FollowTargets() const;
	float Tune(const TCHAR* Key, float Fallback) const;

	mutable TArray<FFPGSignal> Signals;
	TMap<TWeakObjectPtr<AFPGAircraftPawn>, FSenderState> SenderStates;
	int32 NextId = 1;
};
