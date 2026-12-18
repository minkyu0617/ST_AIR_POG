// FPG — 기체 효과음 (docs/18). 기체마다 하나, AFPGAircraftPawn::BeginPlay 가 붙입니다.
//
// 내 기체(로컬 플레이어가 조종)  — Cockpit 스테레오 2D
//   엔진 3단 루프(아이들·순항·애프터버너) + 애프터버너 점화 · 기관포 3단(버스트→연사 루프→스핀다운)
//   미사일·플레어 · 록온 톤 · 미사일 경보 · 실속 경고 · 피격(원인별 4종)
//   긴급 경보 음성 (D-75) — "Warning" × 3 → 위협 종류. 같은 상태를 HUD 가 읽어 화면 경보를 그립니다.
// 다른 기체 — World 모노 3D
//   원거리 제트 루프 · 근접 통과(플라이바이, 애프터버너 중이면 소닉붐) · 기관포(근거리/원거리) · 미사일·플레어
// 모든 기체 — 격추 폭발(근거리/원거리 크로스페이드)
//
// 소리만 냅니다 — 판정·자원은 건드리지 않습니다 (P3). 데디케이티드 서버에서는 아무것도 하지 않습니다.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Core/Audio/FPGSounds.h"
#include "Gameplay/FPGThreatAlert.h"
#include "FPGAircraftAudio.generated.h"

class AFPGAircraftPawn;
class UAudioComponent;

UCLASS(ClassGroup = (FPG))
class FPG_API UFPGAircraftAudioComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UFPGAircraftAudioComponent();

	static UFPGAircraftAudioComponent* Of(const AActor* Actor);

	// ── 무기 사건 (UFPGLoadoutComponent 가 발사 직후 부릅니다) ──
	void OnGunFired();
	void OnMissileFired();
	void OnFlare();
	/** 피격 — Health OnDamaged. */
	void OnDamaged(float Amount, AActor* Instigator);
	/** 격추 — 폭발음. */
	void OnDestroyed();

	/** 내 기체(조종석 소리)인지. */
	bool IsCockpit() const;

	/** 긴급 경보 상태 (D-75) — 조종석일 때만 움직입니다. HUD 가 화면 경보를 그릴 때 읽습니다. */
	const FFPGThreatAlert& GetThreatAlert() const { return ThreatAlert; }

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	AFPGAircraftPawn* Pawn() const;
	float Now() const;
	UAudioComponent* Loop(EFPGSfx Sfx, bool b3D);
	/** 반복음 켜기/끄기 (볼륨 Volume, 꺼질 때 FadeSec 로 페이드). */
	void SetLoop(EFPGSfx Sfx, bool b3D, bool bOn, float Volume = 1.f, float Pitch = 1.f, float FadeSec = 0.1f);
	void StopAllLoops();
	void TickEngine(float DeltaTime, bool bCockpit, bool bAlive);
	void TickGun(bool bCockpit);
	void TickWarnings(bool bCockpit, bool bAlive);
	void TickFlyby(bool bCockpit, bool bAlive);
	void TickThreatAlert(bool bCockpit, bool bAlive);

	UPROPERTY(Transient)
	TMap<uint8, TObjectPtr<UAudioComponent>> Loops;

	/** 기관포 상태 — 마지막 발사 시각 · 연사 시작 시각 · 버스트 컴포넌트. */
	float LastGunShot = -100.f;
	float GunStart = -100.f;
	bool bGunActive = false;
	TWeakObjectPtr<UAudioComponent> GunBurst;

	float SmoothAB = 0.f;
	bool bWasBoosting = false;
	bool bWasCockpit = false;
	float NextFlyby = 0.f;
	float LastHitSound[4] = { -100.f, -100.f, -100.f, -100.f };

	FFPGThreatAlert ThreatAlert;
	bool bThreatTuned = false;
	/** 지금 나오는 경보 음성 — 더 급한 경보가 끼어들면 끊습니다. */
	TWeakObjectPtr<UAudioComponent> ThreatVoice;
};
