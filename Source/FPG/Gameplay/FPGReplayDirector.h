// FPG — 챌린지 리플레이 재생 (D-74, docs/23 §5).
//
// 녹화한 기체 궤적(FFPGReplay)을 같은 맵에서 다시 돌립니다.
//   - 내 기체(로컬 폰)는 기록 주인의 궤적을 따라 움직입니다 → 평소 추적/조종석 카메라가 그대로 따라감
//   - 적 기체는 등장 시각에 꼭두각시로 세우고(조종·충돌 없음), 격추 시각에 폭발 연출 후 숨깁니다
//   - 발사 중인 프레임은 예광탄만 그립니다 (판정 없음)
//   - 조작: Space 일시정지 · ←/→ 10초 이동 · ↑/↓ 배속(0.25~4) · R 처음부터 · Esc 메뉴
//
// 자동 테스트 (`-FPGReplayTest -FPGReplayFile=<경로>`) — 4배속으로 끝까지 돌리며 장면 3장 촬영 → "리플레이 보고서" → 종료.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Gameplay/FPGChallenge.h"
#include "FPGReplayDirector.generated.h"

class AFPGAircraftPawn;

UCLASS(NotPlaceable)
class FPG_API AFPGReplayDirector : public AActor
{
	GENERATED_BODY()

public:
	AFPGReplayDirector();
	virtual void Tick(float DeltaSeconds) override;

	static AFPGReplayDirector* Get(UWorld* World);

	/** 파일을 읽어 재생 시작. 실패하면 false. */
	bool StartReplay(AFPGAircraftPawn* LocalPawn, const FString& Path, bool bTest);

	// ── 조작 (화면이 부름) ──
	void TogglePause() { bPaused = !bPaused; }
	void Seek(float DeltaSec);
	void StepSpeed(int32 Dir);
	void Restart();

	// ── 조회 ──
	const FFPGReplay& GetReplay() const { return Replay; }
	float GetTime() const { return Time; }
	float GetDuration() const { return Replay.Duration(); }
	float GetSpeed() const;
	bool IsPaused() const { return bPaused; }
	bool IsEnded() const { return Time >= Replay.Duration() - KINDA_SMALL_NUMBER; }
	/** 지금 시각까지 기록 주인이 격추한 수. */
	int32 GetKillsSoFar() const;
	/** 지금 살아 있는 적 수. */
	int32 GetEnemiesAt() const;

private:
	void Apply(bool bJumped);
	AFPGAircraftPawn* EnsurePuppet(int32 Id);
	void SetShown(int32 Id, bool bShown);

	FFPGReplay Replay;
	TWeakObjectPtr<AFPGAircraftPawn> Local;
	/** Replay.Actors 자리마다 꼭두각시 (0 = 로컬 폰). */
	TArray<TWeakObjectPtr<AFPGAircraftPawn>> Puppets;
	TArray<bool> Shown;
	TArray<float> LastTracer;
	float Time = 0.f;
	float PrevTime = 0.f;
	int32 SpeedIndex = 2;
	bool bPaused = false;
	bool bStarted = false;

	// 자동 테스트
	bool bTestMode = false;
	int32 TestShots = 0;
	bool bReported = false;
	int32 MaxPuppets = 0;
};
