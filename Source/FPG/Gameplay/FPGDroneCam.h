// FPG — 드론 카메라 (D-77). HIVE(드론 운용기, D-76) 조종사가 드론 한 기의 촬영 화면을 작은 창(PIP)으로 봅니다.
//
//   C 키 : 꺼짐 → 드론 1 → 드론 2 → 드론 3 → 꺼짐 (살아 있는 드론만 돌아감)
//   창이 열린 채 Z(자폭) : 보던 드론이 준비돼 있으면 그 드론이 돌입하고, 아니면 돌입한 드론으로 화면이 따라감 — 표적에 꽂히는 순간까지
//   보던 드론이 격추·자폭되면 '신호 끊김' 을 잠깐 보여 주고 다음 드론으로, 남은 드론이 없으면 닫힘
//
// 그림 = 드론 기수 아래 짐벌 카메라를 장면 캡처로 렌더 타깃에 찍은 것. 표적(공격·기총 대상)이 있으면 그쪽을 바라보고,
// 없으면 진행 방향을 조금 내려다봅니다. 흑백에 가까운 감시 카메라 색. 창이 닫혀 있으면 캡처하지 않습니다(비용 0).
// 팀전 아군 시점 창(D-63, AFPGAllyView)과 같은 자리라 둘 중 나중에 연 것 하나만 보입니다.
// 🔴 P3 — 화면 전용입니다. 판정·상태는 바꾸지 않습니다 (이 PC 조종사 화면에만 있음).

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "FPGDroneCam.generated.h"

class AFPGWingDrone;
class UFPGDroneCarrierComponent;
class USceneCaptureComponent2D;
class UTextureRenderTarget2D;

UCLASS(NotPlaceable)
class FPG_API AFPGDroneCam : public AActor
{
	GENERATED_BODY()

public:
	AFPGDroneCam();
	virtual void Tick(float DeltaSeconds) override;

	/** 월드에 하나 — 없으면 nullptr. */
	static AFPGDroneCam* Get(const UWorld* World);
	/** 없으면 만듭니다 (조종사가 C 를 처음 눌렀을 때). */
	static AFPGDroneCam* GetOrSpawn(UWorld* World);

	/** 렌더 타깃 크기 (px, 16:9). UX 상수 — 밸런스 수치 아님. */
	static constexpr int32 FeedWidth = 640;
	static constexpr int32 FeedHeight = 360;
	/** 카메라 화각 (°). UX 상수. */
	static constexpr float FeedFov = 70.f;

	/** C — 꺼짐 → 드론 1 → … → 꺼짐. */
	void Cycle(UFPGDroneCarrierComponent* InCarrier);
	/** 이 드론을 봄 (자폭 돌입한 드론 따라가기). */
	void Follow(UFPGDroneCarrierComponent* InCarrier, AFPGWingDrone* Drone);
	void Close();

	bool IsShowing() const { return Carrier.IsValid() && (Drone.IsValid() || LostAt >= 0.f); }
	AFPGWingDrone* GetDrone() const { return Drone.Get(); }
	UFPGDroneCarrierComponent* GetCarrier() const { return Carrier.Get(); }
	/** 화면에 적는 번호 (1~3). */
	int32 GetSlot() const { return Slot; }
	/** 보던 드론이 막 사라져 '신호 끊김' 을 보여 주는 중. */
	bool IsSignalLost() const { return LostAt >= 0.f; }
	/** 신호가 끊긴 까닭 — true 면 자폭, false 면 격추. */
	bool WasLostByStrike() const { return bLostByStrike; }
	UTextureRenderTarget2D* GetRenderTarget() const { return RenderTarget; }
	/** 마지막으로 찍은 시점 — HUD 가 적 표지를 창 위에 겹쳐 그릴 때 씀. */
	FVector GetViewLocation() const { return ViewLoc; }
	FRotator GetViewRotation() const { return ViewRot; }
	/** 지금 바라보는 표적 (없으면 nullptr). */
	AActor* GetLookTarget() const { return LookTarget.Get(); }

private:
	void EnsureTarget();
	void UpdateCapture(float DeltaSeconds, bool bSnap);
	/** From 다음 번호의 살아 있는 드론 (From = −1 이면 첫 드론). 없으면 nullptr. */
	AFPGWingDrone* NextDrone(int32 From) const;

	UPROPERTY(VisibleAnywhere, Category = "FPG")
	TObjectPtr<USceneCaptureComponent2D> Capture;

	UPROPERTY(Transient)
	TObjectPtr<UTextureRenderTarget2D> RenderTarget;

	TWeakObjectPtr<UFPGDroneCarrierComponent> Carrier;
	TWeakObjectPtr<AFPGWingDrone> Drone;
	TWeakObjectPtr<AActor> LookTarget;
	int32 Slot = 0;
	float LostAt = -1.f;
	bool bLostByStrike = false;
	bool bWasStriking = false;
	FVector ViewLoc = FVector::ZeroVector;
	FRotator ViewRot = FRotator::ZeroRotator;
};
