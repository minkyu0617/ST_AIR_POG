// FPG — 조종사 미리보기 스튜디오 (홈 화면 조종사 탭, D-34).
//
// 맵에서 멀리 떨어진 상공에 바닥·뒷벽·조명을 세우고 메타휴먼 조종사를 세워 장면 캡처로 찍습니다.
// UI(UFPGPilotPreview)는 렌더 타깃을 그림으로 보여 주고, 드래그로 돌리기만 요청합니다.
//
// - 조종사 캐릭터는 처음 볼 때 한 번 만들고 숨겨 둡니다 (메타휴먼 로드가 무거움).
// - 화면에 보일 때만 매 프레임 찍습니다 (SetLive).
// - 장면 캡처는 이 스튜디오와 지금 조종사만 그립니다 (ShowOnly) — 태양·하늘은 꺼서 맵과 무관.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "FPGPilotStudio.generated.h"

class USceneCaptureComponent2D;
class UTextureRenderTarget2D;
struct FFPGPilotOutfit;

UCLASS(NotPlaceable)
class FPG_API AFPGPilotStudio : public AActor
{
	GENERATED_BODY()

public:
	AFPGPilotStudio();

	/** 월드의 스튜디오를 찾거나 세웁니다. */
	static AFPGPilotStudio* Get(UWorld* World);

	/** 조종사를 세우고 장비를 입힙니다. 같은 조종사면 장비만 다시 입힙니다. */
	void ShowPilot(FName PilotId, const FFPGPilotOutfit& Outfit);

	/** 턴테이블 회전 (도). */
	void AddYaw(float Degrees);
	/** 턴테이블 각도 지정 (도, 0 = 정면). */
	void SetYaw(float Degrees);

	/** true = 얼굴·헬멧 가까이, false = 전신. */
	void SetCloseUp(bool bClose);
	bool IsCloseUp() const { return bCloseUp; }

	/** 화면에 보일 때만 매 프레임 찍습니다. */
	void SetLive(bool bLive);

	UTextureRenderTarget2D* GetRenderTarget() const { return Target; }

	/** 지금 보이는 조종사의 캐릭터가 없는가 (메타휴먼 에셋 없음). */
	bool IsMissing() const { return bMissing; }

	static constexpr int32 TargetWidth = 1000;
	static constexpr int32 TargetHeight = 1500;   // 미리보기 칸(세로로 긴 판) 비율에 맞춤 — 위아래 빈 띠 없음

protected:
	virtual void BeginPlay() override;

private:
	void BuildSet();
	void Frame();
	void RefreshShowOnly();

	UPROPERTY(Transient) TObjectPtr<USceneComponent> SceneRoot;
	/** 조종사가 올라서는 회전판. */
	UPROPERTY(Transient) TObjectPtr<USceneComponent> Turntable;
	UPROPERTY(Transient) TObjectPtr<USceneCaptureComponent2D> Capture;
	UPROPERTY(Transient) TObjectPtr<UTextureRenderTarget2D> Target;
	UPROPERTY(Transient) TArray<TObjectPtr<UPrimitiveComponent>> SetParts;

	/** 조종사 ID → 캐릭터 (만든 것만). */
	UPROPERTY(Transient) TMap<FName, TObjectPtr<AActor>> Characters;

	FName Current;
	float Height = 180.f;
	bool bCloseUp = false;
	bool bMissing = false;
};
