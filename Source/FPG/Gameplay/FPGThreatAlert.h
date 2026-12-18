// FPG — 긴급 위협 경보 (D-75). 영화 속 조종석처럼 "Warning, Warning, Warning — Missile incoming".
//
//   위협 판정 (Sense)  미사일 접근 > 록온·조준 당함 > 적기 접근 — 가장 높은 한 가지만
//   경보 순서 (FFPGThreatAlert)  "Warning" × N(기본 3, 0.8초 간격) → 0.7초 뒤 위협 종류 한 마디 (합 2.3초)
//     · 경고 중 더 높은 위협이 생기면 마지막 한 마디가 그 위협으로 바뀝니다 (처음부터 다시 세지 않음)
//     · 위협이 0.6 초 넘게 사라지면 남은 말은 하지 않습니다 (피한 미사일을 뒤늦게 외치지 않게)
//     · 같은 위협은 다시 사라졌다 돌아와야(THREAT_REARM_SEC) 또 외칩니다 + 종류별 최소 간격
//   화면 (Pulse)  말 한 마디마다 가장자리 빨간 필터가 천천히 차올랐다 빠짐 · 경보 뒤엔 느린 숨쉬기
//
// 🔴 P3 — 연출만 합니다. 판정은 서버가 이미 정한 값(록온 경고·미사일 표적)을 읽기만 합니다.
// FFPGThreatAlert 는 UObject 가 아닌 순수 상태 기계라 자동 테스트(FPG.Gameplay.ThreatAlert)로 확인합니다.

#pragma once

#include "CoreMinimal.h"

class AFPGAircraftPawn;
class UObject;

/** 위협 종류 — 숫자가 클수록 급함 (비교 연산으로 우선순위를 씁니다). */
enum class EFPGThreatKind : uint8
{
	None = 0,
	EnemyApproach = 1,     // "Enemy aircraft approaching"
	EnemyLock = 2,         // "Enemy lock detected" — 추적·록온·조준 경고 (W1·W2)
	MissileIncoming = 3,   // "Missile incoming"
	Count
};

/** 경보 음성 한 마디. */
enum class EFPGThreatVoice : uint8 { Warning, Callout };

/** 연출값 — DT_CombatTuning 의 THREAT_* (없으면 아래 기본값). */
struct FPG_API FFPGThreatAlertTuning
{
	int32 WarningCount = 3;            // THREAT_WARNING_COUNT
	float WarningGapSec = 0.8f;        // THREAT_WARNING_GAP_SEC — "Warning" 사이 간격 (유도탄 비행 1~2초 안에 종류까지 말하도록)
	float CalloutGapSec = 0.7f;        // THREAT_CALLOUT_GAP_SEC — 마지막 "Warning" 뒤 종류를 말하기까지
	float CalloutHoldSec = 1.8f;       // THREAT_CALLOUT_HOLD_SEC — 종류 한 마디의 화면 펄스 길이
	float AbortGraceSec = 0.6f;        // THREAT_ABORT_GRACE_SEC — 위협이 이만큼 사라지면 남은 말 취소
	float RearmSec = 3.0f;             // THREAT_REARM_SEC — 위협이 이만큼 사라져야 다시 외침
	float CooldownSec[static_cast<int32>(EFPGThreatKind::Count)] = { 0.f, 15.f, 8.f, 4.f };   // THREAT_COOLDOWN_*_SEC
	float EdgeMaxAlpha = 0.55f;        // THREAT_EDGE_MAX_ALPHA — 가장자리 빨간 필터 최대 불투명도
	float BreathFloor = 0.22f;         // 경보 뒤 위협이 남아 있을 때 숨쉬기 최저·최고 (펄스 0..1 기준)
	float BreathPeak = 0.45f;
	float BreathPeriodSec = 2.0f;
	// 판정
	float ApproachRangeM = 1500.f;     // THREAT_APPROACH_RANGE_M
	float ApproachClosingMps = 25.f;   // THREAT_APPROACH_CLOSING_MPS — 이보다 빨리 거리가 줄어야 "접근"
	float ApproachConeDeg = 60.f;      // THREAT_APPROACH_CONE_DEG — 적 기수가 나를 이 각도 안으로 향할 때

	static FFPGThreatAlertTuning FromData(const UObject* WorldContext);
};

/** 경보 순서 상태 기계. 조종석(내 기체) 하나에 하나. */
class FPG_API FFPGThreatAlert
{
public:
	struct FCue
	{
		EFPGThreatVoice Voice = EFPGThreatVoice::Warning;
		EFPGThreatKind Kind = EFPGThreatKind::None;
		int32 Index = 0;   // Warning 이면 몇 번째(0부터)
	};

	void SetTuning(const FFPGThreatAlertTuning& In) { Tuning = In; }
	const FFPGThreatAlertTuning& GetTuning() const { return Tuning; }

	/** 매 틱. Current = 지금 가장 급한 위협. 이번 틱에 말할 것을 OutCues 에 붙입니다. */
	void Update(float Now, EFPGThreatKind Current, TArray<FCue>& OutCues);
	/** 격추·기체 교체 — 말·화면 모두 끔. */
	void Reset();

	/** 경보 음성이 나오는 중인가 ("Warning"…종류 한 마디가 끝날 때까지) — 경보음 루프를 낮출 때. */
	bool IsSpeaking(float Now) const { return SeqKind != EFPGThreatKind::None || (bLastCueCallout && Now - LastCueAt < Tuning.CalloutHoldSec); }
	/** 화면에 띄울 위협 (없으면 None). 순서 진행 중이면 그 위협, 아니면 지금 위협, 사라진 직후엔 잠깐 남김. */
	EFPGThreatKind GetShownKind(float Now) const;
	/** 가장자리 빨간 필터 세기 0..1 (EdgeMaxAlpha 를 곱하기 전). */
	float GetPulse(float Now) const;
	/** 화면 문구 불투명도 0..1 — 사라질 때 서서히. */
	float GetBannerAlpha(float Now) const;
	/** 지금까지 한 "Warning" 수 (이번 순서). */
	int32 GetWarningsSpoken() const { return SeqStep < Tuning.WarningCount ? SeqStep : Tuning.WarningCount; }

	/** 화면·로그용 영어 문구 ("MISSILE INCOMING") · 한국어 부제 ("미사일 접근"). */
	static const TCHAR* CalloutText(EFPGThreatKind Kind);
	static const TCHAR* CalloutSubtext(EFPGThreatKind Kind);

private:
	static int32 Idx(EFPGThreatKind K) { return static_cast<int32>(K); }
	void Start(float Now, EFPGThreatKind Kind);
	void Disarm(EFPGThreatKind UpTo);
	/** 화면 위협 — 사라진 뒤 남김(페이드)은 빼고. */
	EFPGThreatKind LiveShownKind(float Now) const;
	/** 말 한 마디의 펄스 (0..1). */
	float CueEnvelope(float Now) const;

	static constexpr float AttackSec = 0.18f;   // 펄스가 차오르는 시간
	static constexpr float FadeSec = 0.8f;      // 위협이 사라진 뒤 화면이 빠지는 시간

	FFPGThreatAlertTuning Tuning;

	// 진행 중인 순서
	EFPGThreatKind SeqKind = EFPGThreatKind::None;
	int32 SeqStep = 0;          // 낸 말 수 (0..WarningCount = Warning, WarningCount = 종류 한 마디 낼 차례)
	float NextCueAt = 0.f;

	// 마지막 말 — 화면 펄스용
	float LastCueAt = -100.f;
	bool bLastCueCallout = false;

	// 위협별 기록
	float LastSeenAt[static_cast<int32>(EFPGThreatKind::Count)] = { -100.f, -100.f, -100.f, -100.f };
	float LastAlertAt[static_cast<int32>(EFPGThreatKind::Count)] = { -100.f, -100.f, -100.f, -100.f };
	bool bArmed[static_cast<int32>(EFPGThreatKind::Count)] = { false, true, true, true };

	// 이번 위협 구간에서 외친 가장 급한 위협 — 그 위협이 다시 무장될 때(사라진 지 RearmSec)까지
	EFPGThreatKind EpisodeKind = EFPGThreatKind::None;

	// 화면
	EFPGThreatKind Current = EFPGThreatKind::None;
	EFPGThreatKind LastShown = EFPGThreatKind::None;
	float LastThreatAt = -100.f;
	float LastLiveAt = -100.f;   // 화면 경보가 마지막으로 살아 있던 때 (페이드 기준)
};

namespace FPGThreat
{
	/** 내 기체에 지금 가장 급한 위협. 서버가 정한 값(미사일 표적·록온 경고)과 적 위치만 읽습니다. */
	FPG_API EFPGThreatKind Sense(const AFPGAircraftPawn* Me, const FFPGThreatAlertTuning& Tuning);

	/**
	 * 적기 접근 판정 (순수 함수 — 테스트용으로 따로).
	 * ToEnemyCm = 적 위치 - 내 위치, RelVelCmps = 적 속도 - 내 속도, EnemyForward = 적 기수 방향.
	 */
	FPG_API bool IsApproaching(const FVector& ToEnemyCm, const FVector& RelVelCmps, const FVector& EnemyForward, const FFPGThreatAlertTuning& Tuning);
}
