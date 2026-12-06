// FPG — 전투기 초상 스튜디오 (전투기 선택 화면, D-40).
//
// 기체 아이콘 그림 파일이 아직 없으므로(DT_Aircraft IconPath 비어 있음) 실제 기체 메시를 멀리 떨어진 상공에 세우고
// 장면 캡처로 찍어 렌더 타깃을 아이콘처럼 씁니다.
//   - 초상(Portrait): 기체마다 정사각형 하나. 처음 요청 때 세우고, 텍스처가 다 올라올 때까지 몇 번 다시 찍은 뒤 멈춥니다.
//   - 대표 그림(Hero): 지금 고른 기체를 크게 — 선택 화면 가운데 배경. 기체가 바뀔 때만 다시 찍습니다.
// 조종사 스튜디오(AFPGPilotStudio)와 같은 방식 — 점광원만 쓰고(태양·하늘 끔) 장면 캡처는 자기 부품만 그립니다(ShowOnly).
// 크기·각도·조명은 아트 값이라 코드에 둡니다 (P5 는 밸런스 수치 대상).

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "FPGAircraftPortraits.generated.h"

class USceneCaptureComponent2D;
class UStaticMeshComponent;
class UTextureRenderTarget2D;

UCLASS(NotPlaceable)
class FPG_API AFPGAircraftPortraits : public AActor
{
	GENERATED_BODY()

public:
	AFPGAircraftPortraits();

	/** 월드의 스튜디오를 찾거나 세웁니다. */
	static AFPGAircraftPortraits* Get(UWorld* World);

	/** 기체 초상 (정사각형). 처음 부르면 기체를 세우고 찍기 시작합니다. */
	UTextureRenderTarget2D* GetPortrait(FName AircraftId);

	/** 대표 그림 — 이 기체를 크게 찍습니다. 같은 기체면 아무것도 안 합니다. */
	UTextureRenderTarget2D* ShowHero(FName AircraftId);

	static constexpr int32 PortraitSize = 256;
	static constexpr int32 HeroWidth = 1600;
	static constexpr int32 HeroHeight = 800;

protected:
	virtual void Tick(float DeltaSeconds) override;

private:
	struct FBay
	{
		TObjectPtr<UStaticMeshComponent> Body = nullptr;
		TObjectPtr<UStaticMeshComponent> Backdrop = nullptr;
		TObjectPtr<USceneCaptureComponent2D> Capture = nullptr;
		TObjectPtr<UTextureRenderTarget2D> Target = nullptr;
		FVector Center = FVector::ZeroVector;
		float Radius = 800.f;
		float Shots = 0.f;   // 남은 다시 찍기 시간 (초)
	};

	FBay* EnsureBay(FName AircraftId);
	USceneCaptureComponent2D* MakeCapture(UTextureRenderTarget2D* Target, float Fov);
	void AimHero();

	TMap<FName, FBay> Bays;
	/** 아무 UPROPERTY 도 없는 구조체 안의 객체를 GC 에서 지키기 위한 목록. */
	UPROPERTY(Transient) TArray<TObjectPtr<UObject>> Keep;
	UPROPERTY(Transient) TObjectPtr<USceneCaptureComponent2D> HeroCapture;
	UPROPERTY(Transient) TObjectPtr<UTextureRenderTarget2D> HeroTarget;
	/** 대표 그림 뒷판 — 없으면 캡처에 하늘이 비칩니다. */
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> HeroBackdrop;
	FName HeroId;
	float HeroShots = 0.f;
	float ShotClock = 0.f;
};
