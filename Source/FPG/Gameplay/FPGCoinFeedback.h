// FPG — 코인 획득 피드백: 빨려 들어가는 액션 + 차임 효과음 (디자인 캔버스 "코인" 보드 ③).
//
// 효과음은 아직 오디오 에셋이 없어 **코드로 합성**합니다 (USoundWaveProcedural).
//   "띠-링" 두 음 — B5(987.8 Hz) 70 ms → E6(1318.5 Hz) 감쇠. 2배음을 섞어 종소리 느낌.
//   1.5 초 안에 연달아 먹으면 반음씩 올라갑니다 (최대 +7, 콤보감).
// M2 에 사운드 디자이너의 에셋이 들어오면 PlayChime 만 에셋 재생으로 바꾸면 됩니다.
//
// 🔴 P3 — 획득 판정은 서버(AFPGPickupField). 여기는 결과를 보여주고 들려주기만 합니다.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "FPGCoinFeedback.generated.h"

class UStaticMeshComponent;

namespace FPGCoinFeedback
{
	constexpr int32 SampleRate = 44100;
	constexpr float BaseLowHz = 987.77f;    // B5
	constexpr float BaseHighHz = 1318.51f;  // E6
	constexpr float FirstToneSec = 0.07f;
	constexpr float TotalSec = 0.42f;
	constexpr int32 MaxCombo = 7;

	/** 콤보 단계(0~7)의 두 음 주파수. */
	void ToneFrequencies(int32 Combo, float& OutLow, float& OutHigh);

	/** 16-bit 모노 PCM 합성. */
	void GenerateChime(int32 Combo, TArray<int16>& OutSamples);

	/** 로컬 플레이어에게 2D 로 재생. */
	void PlayChime(UObject* WorldContext, int32 Combo, float Volume = 0.6f);

	/** 검토용 WAV 저장 (Saved/Audio). */
	bool WriteWav(const FString& Path, const TArray<int16>& Samples);
}

/** 먹힌 코인이 회전하며 기체로 빨려 들어가는 연출 (0.28 초). 판정 없음. */
UCLASS(NotPlaceable)
class FPG_API AFPGCoinFlyFx : public AActor
{
	GENERATED_BODY()

public:
	AFPGCoinFlyFx();
	virtual void Tick(float DeltaSeconds) override;

	/** bSmall = 내 기체가 먹은 것 — 카메라 바로 앞이라 작게(0.35 배) 시작하고 마지막 반짝임도 작게. */
	void Start(const FVector& From, AActor* InTarget, bool bInSmall = false);

private:
	UPROPERTY() TObjectPtr<USceneComponent> Root;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Rim;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Face;
	TWeakObjectPtr<AActor> Target;
	FVector StartLoc = FVector::ZeroVector;
	float Age = 0.f;
	float StartScale = 1.f;
	bool bSmall = false;
	static constexpr float Duration = 0.28f;
};
