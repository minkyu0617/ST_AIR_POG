// FPG — 지도에서 골라 추적 비행 (D-72).
//
// 전체 지도(M)에서 왼쪽 클릭으로 목표를 고르면 내 기체가 알아서 날아갑니다.
//   - 빈 지역(지점)  → 그 지점으로 날아가고, 도착하면 그 위를 선회하며 기다립니다.
//   - 전투기 표식    → 아군·적군 모두 — 그 기체 뒤에 붙어 따라갑니다. 멀면 부스트로 따라잡고, 가까우면 속도를 맞춥니다.
//   - 내 기체 표식   → 추적 비행 해제.
//
// 사람 입력과 같은 길을 씁니다: 봇 조종사(UFPGBotPilotComponent)의 조향으로 **입력 플래그(W/S/A/D/Space/Ctrl)** 를 만들어
// 기체에 넣습니다. 그래서 비행 모델·제약(손상·EMP 봉인·지면 회피)이 그대로 적용되고, 위치를 직접 옮기지 않습니다 (P3).
//
// 해제: 비행 조작 키(W·S·A·D·Space·Ctrl, 패드 같은 키)를 **새로 누르면** 바로 해제 — 고를 때 누르고 있던 키는 떼었다 눌러야 해제.
//       사격(왼쪽 클릭·패드 RB)은 해제하지 않습니다 — 적을 따라가며 쏠 수 있게.
//       추적 대상이 격추·사라짐 → 해제. 적이 우리 팀 레이더에서 사라지면 마지막 위치로 가는 지점 추적으로 바뀝니다.
//       내가 격추·부활 → 해제.
//
// 수치는 DT_CombatTuning 의 GUIDE_* (P5).

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "FPGFlightGuide.generated.h"

class AFPGAircraftPawn;

UENUM()
enum class EFPGGuideMode : uint8
{
	None,
	/** 지도에서 고른 지점으로 */
	Point,
	/** 고른 기체를 따라 */
	Follow,
};

UCLASS(ClassGroup = (FPG), meta = (BlueprintSpawnableComponent))
class FPG_API UFPGFlightGuideComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UFPGFlightGuideComponent();

	/** 지점 추적 — Location.Z 가 목표 고도 (지도에서 고를 때 POI 고도 또는 내 고도). */
	void GuideToPoint(const FVector& Location, const FString& InLabel);
	/** 기체 추적 — 아군·적군 모두. bEnemy 는 표시 색·"놓침" 판정에만 씁니다. */
	void GuideFollow(AActor* Target, const FString& InLabel, bool bEnemy);
	/** 해제. Reason 은 HUD 에 잠깐 보입니다 (빈 글자면 표시 안 함). */
	void Cancel(const FString& Reason);

	/**
	 * 기체 Tick 이 사람 입력 플래그를 만든 직후에 부릅니다.
	 * 추적 중이면 조종 키를 새로 눌렀는지 보고(해제), 아니면 조향 플래그로 바꿔 넣습니다 — 사격 비트는 사람 것을 그대로 둡니다.
	 * 추적 중이면 true.
	 */
	bool ApplyToFlags(uint8& InOutFlags, float DeltaSeconds);

	/** HUD 가 적 표식을 이번 틱에 봤다고 알려 줌 — 일정 시간 안 보이면 마지막 위치로 바꿉니다. */
	void NoteTargetSeen();

	// ── 표시용 (HUD · 전체 지도) ──
	EFPGGuideMode GetMode() const { return Mode; }
	bool IsActive() const { return Mode != EFPGGuideMode::None; }
	AActor* GetFollowTarget() const { return FollowTarget.Get(); }
	bool IsFollowingEnemy() const { return Mode == EFPGGuideMode::Follow && bFollowEnemy; }
	/** 지점 추적의 지점 · 기체 추적이면 그 기체 위치. */
	FVector GetGoalLocation() const;
	const FString& GetLabel() const { return Label; }
	/** 지점에 도착해 선회 중 */
	bool HasArrived() const { return bArrived; }
	/** 마지막 알림(해제 이유 · 놓침)과 그 시각 (월드 초) — HUD 가 잠깐 보여 줍니다 */
	const FString& GetNotice() const { return Notice; }
	float GetNoticeTime() const { return NoticeTime; }
	float GetWorldTime() const { return Now(); }
	/** 화면 한 줄 — "추적 비행 · KAI 따라가는 중 · 1.2 km" */
	FString GetStatusLine() const;

private:
	AFPGAircraftPawn* GetPawn() const;
	float Tune(const TCHAR* Key, float Fallback) const;
	float Now() const;
	void Begin();
	void SetNotice(const FString& Text);

	EFPGGuideMode Mode = EFPGGuideMode::None;
	FVector PointGoal = FVector::ZeroVector;
	TWeakObjectPtr<AActor> FollowTarget;
	bool bFollowEnemy = false;
	FString Label;
	bool bArrived = false;
	float LastSeenAt = 0.f;
	FVector LastSeenLocation = FVector::ZeroVector;
	/** 첫 프레임에 지금 눌린 조종 키를 기억 — 고를 때 누르고 있던 키는 해제로 치지 않습니다 */
	bool bPrimed = false;
	uint8 PrevManual = 0;
	FString Notice;
	float NoticeTime = -100.f;
};
