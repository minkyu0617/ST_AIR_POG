// FPG — 팀전 아군 시점 보기 (D-43). 숫자 키 1~4 로 아군 한 명의 화면을 오른쪽 작은 창(PIP)에 띄웁니다.
//
//   살아 있을 때 : 내 기체는 계속 조종하고, 오른쪽 창에 아군 시점이 나옵니다. 같은 키 또는 0 = 닫기.
//   격추됐을 때  : 창 대신 화면 전체가 그 아군 시점으로 바뀝니다 (AFPGTeamMatchDirector::ViewAlly).
//   아군이 격추되면 창에 '격추됨' 을 1.5초 보여 주고 닫습니다.
//
// 창의 그림 = 아군 기체의 카메라(AActor::CalcCamera — 그 기체가 쓰는 시점 그대로, 조종석 시점이 생기면 그것도 따라감)를
// 장면 캡처로 렌더 타깃에 찍은 것. 창이 닫혀 있으면 캡처하지 않습니다(비용 0).
// 🔴 P3 — 화면 전용입니다. 판정·상태는 바꾸지 않습니다.
// M3(온라인): 다른 사람 기체의 카메라 설정은 복제되지 않으므로 그 기체의 기본 추적 카메라로 보입니다.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "FPGAllyView.generated.h"

class AFPGAircraftPawn;
class USceneCaptureComponent2D;
class UTextureRenderTarget2D;

UCLASS(NotPlaceable)
class FPG_API AFPGAllyView : public AActor
{
	GENERATED_BODY()

public:
	AFPGAllyView();
	virtual void Tick(float DeltaSeconds) override;

	/** 월드에 하나 — 없으면 nullptr (팀전 진행자가 만듭니다). */
	static AFPGAllyView* Get(UWorld* World);

	/** 창 크기 (px, 16:9). UX 상수 — 밸런스 수치 아님. */
	static constexpr int32 FeedWidth = 640;
	static constexpr int32 FeedHeight = 360;

	/** Target 시점을 창에 띄웁니다. Slot = 화면에 적는 번호 (1~4). */
	void Show(AFPGAircraftPawn* Target, int32 Slot);
	void Hide();

	bool IsShowing() const { return Target.IsValid(); }
	AFPGAircraftPawn* GetTarget() const { return Target.Get(); }
	int32 GetSlot() const { return Slot; }
	/** 보던 아군이 막 격추돼 '격추됨' 을 보여 주는 중. */
	bool IsTargetDown() const { return DownSince >= 0.f; }
	UTextureRenderTarget2D* GetRenderTarget() const { return RenderTarget; }

private:
	void UpdateCapture(float DeltaSeconds);

	UPROPERTY(VisibleAnywhere, Category = "FPG")
	TObjectPtr<USceneCaptureComponent2D> Capture;

	UPROPERTY(Transient)
	TObjectPtr<UTextureRenderTarget2D> RenderTarget;

	TWeakObjectPtr<AFPGAircraftPawn> Target;
	int32 Slot = 0;
	float DownSince = -1.f;
};
