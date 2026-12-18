// FPG — 챌린지 모드 규칙 (D-74, docs/23).
//
// 목숨 1개 · 계속 생겨나는 적 · 가장 오래 살아남기. 기록 = 생존 시간 (같으면 격추 수, 그다음 먼저 낸 기록).
// 기록은 주(ISO 주, 월요일 시작)·월·년 기간마다 순위를 매기고, 기간 Top 10 안에 든 기록은 명예의 전당에 남습니다.
//
// 이 파일은 엔진 월드 없이 돌아가는 순수 규칙만 둡니다 (자동 테스트 FPG.Gameplay.Challenge.*).
//   - 기간 키   "W2026-51" · "M2026-12" · "Y2026" · "ALL"
//   - 순위 비교 IsBetter / RankOf / QualifiesTop
//   - 위협 곡선 ThreatAt — 경과 시간 → 동시 적 수 · 적 체력 · 생성 간격 (수치는 DT_CombatTuning CHL_*, P5)
//   - 리플레이  FFPGReplay — 녹화 데이터와 파일 저장·읽기 (압축)
//
// 🔴 P3 — 순위·명예의 전당 판정은 기록 저장소(UFPGChallengeSubsystem, 나중에 서버)가 합니다. 화면은 받은 값만 그립니다.

#pragma once

#include "CoreMinimal.h"
#include "FPGChallenge.generated.h"

/** 챌린지 한 판의 기록 — 기록 저장소·결과 화면·명예의 전당이 같은 줄을 씁니다. */
USTRUCT()
struct FPG_API FFPGChallengeRun
{
	GENERATED_BODY()

	/** 기록 고유 ID (GUID 문자열). 리플레이 파일 이름도 이것. */
	UPROPERTY() FString RunId;
	/** 콜사인 (프로필 PilotName, 비면 "PILOT"). */
	UPROPERTY() FString PlayerName;
	/** 기록 주인 — 로컬은 "LOCAL", 서버 연동 뒤에는 플랫폼 사용자 ID. */
	UPROPERTY() FString PlayerId;
	UPROPERTY() FName AircraftId;
	UPROPERTY() FName MapId;
	/** 생존 시간 (초) — 순위 기준. */
	UPROPERTY() float SurviveSec = 0.f;
	UPROPERTY() int32 Kills = 0;
	/** 도달한 최고 위협 단계 (1 부터). */
	UPROPERTY() int32 MaxThreat = 1;
	/** 끝난 시각 (UTC). */
	UPROPERTY() FDateTime PlayedAtUtc;
	/** 리플레이가 있으면 파일 이름 (Saved/Challenge/Replays/ 아래). 지워졌으면 빈 값. */
	UPROPERTY() FString ReplayFile;
};

namespace FPGChallenge
{
	/** URL `?FPGPlayMode=` 값. DT_Mode 행이 아니라 시나리오처럼 코드 모드입니다. */
	inline const TCHAR* ModeId() { return TEXT("Challenge"); }
	inline const TCHAR* ReplayModeId() { return TEXT("ChallengeReplay"); }

	/** 순위 기간. */
	enum class EPeriod : uint8 { Week, Month, Year, AllTime };
	constexpr int32 NumPeriods = 4;
	/** 명예의 전당 크기 — 사용자 요구 "Top 10". */
	constexpr int32 HallSize = 10;

	// ── 기간 ──
	/** 기록 시각(UTC) + 기준 시간대(시) → 기간 키. 주는 ISO 8601 (월요일 시작, 1월 4일이 든 주가 1주). */
	FPG_API FString PeriodKey(EPeriod Period, const FDateTime& Utc, int32 UtcOffsetHours);
	/** 기간 키를 Delta 만큼 앞뒤로 (지난주·다음 달 …). AllTime 은 그대로. 잘못된 키면 빈 값. */
	FPG_API FString ShiftPeriodKey(EPeriod Period, const FString& Key, int32 Delta);
	/** "2026년 51주차" · "2026년 12월" · "2026년" · "전체". */
	FPG_API FText PeriodLabel(EPeriod Period, const FString& Key);
	FPG_API FText PeriodName(EPeriod Period);
	/** ISO 주 번호 — OutIsoYear 는 그 주가 속한 해 (12월 말·1월 초는 다를 수 있음). */
	FPG_API int32 IsoWeek(const FDateTime& Date, int32& OutIsoYear);

	// ── 순위 ──
	/** A 가 B 보다 앞인가 — 생존 시간 ↓ · 격추 ↓ · 먼저 낸 기록. */
	FPG_API bool IsBetter(const FFPGChallengeRun& A, const FFPGChallengeRun& B);
	/** Runs 가운데 Run 의 순위 (1 부터). Run 자신(같은 RunId)은 세지 않습니다. */
	FPG_API int32 RankOf(const FFPGChallengeRun& Run, const TArray<FFPGChallengeRun>& Runs);
	/** 앞에서부터 순위 순으로 정렬. */
	FPG_API void SortRuns(TArray<FFPGChallengeRun>& Runs);

	// ── 위협 곡선 ──
	/** 위협 곡선 수치 (DT_CombatTuning CHL_*). 기본값 = CSV 값과 같게. */
	struct FPG_API FTuning
	{
		int32 StartAlive = 2;        // CHL_START_ALIVE — 시작 동시 적 수
		int32 MaxAlive = 9;          // CHL_MAX_ALIVE — 동시 적 수 상한
		float RampSec = 40.f;        // CHL_RAMP_SEC — 이 간격마다 위협 단계 +1 (동시 적 +1)
		float StartHpPct = 45.f;     // CHL_START_HP_PCT — 적 체력 (기체 기본 대비 %)
		float HpPctPerMin = 12.f;    // CHL_HP_PCT_PER_MIN
		float MaxHpPct = 160.f;      // CHL_MAX_HP_PCT
		float StartGapSec = 6.f;     // CHL_START_GAP_SEC — 빈자리 채우는 간격
		float MinGapSec = 1.5f;      // CHL_MIN_GAP_SEC
		float GapCutPerMin = 1.2f;   // CHL_GAP_CUT_PER_MIN
		float AceEverySec = 90.f;    // CHL_ACE_EVERY_SEC — 에이스 등장 주기 (0 = 없음)
		float AceHpMult = 2.5f;      // CHL_ACE_HP_MULT
	};
	struct FPG_API FThreat
	{
		int32 Level = 1;
		int32 MaxAlive = 2;
		float HpPct = 45.f;
		float GapSec = 6.f;
	};
	FPG_API FThreat ThreatAt(float ElapsedSec, const FTuning& T);
}

// ─────────────────────────────────────────────────────────────
// 리플레이 (D-74) — 영상 대신 기체 궤적을 녹화합니다.
//   10 Hz 로 모든 기체의 위치·자세·발사 여부를 적고, 격추·등장 사건을 남깁니다.
//   재생은 같은 맵을 열어 기체를 그 궤적대로 움직입니다 (AFPGChallengeReplayDirector).
//   10분 · 기체 12대 기준 압축 전 약 1.7 MB — 서버 업로드·공유용으로 작습니다.
//   커뮤니티용 mp4 영상은 이 리플레이를 렌더해서 만드는 것을 전제로 합니다 (docs/23 §5).
// ─────────────────────────────────────────────────────────────

struct FPG_API FFPGReplayActor
{
	FString Name;
	FName AircraftId;
	FName Paint;
	int32 Team = -1;
	FString Emblem;
	FString Tag;
	bool bPlayer = false;
	bool bAce = false;
	float SpawnT = 0.f;
	/** 격추된 시각 (없으면 −1). */
	float DeathT = -1.f;
};

struct FPG_API FFPGReplaySample
{
	uint16 Id = 0;
	FVector3f Loc = FVector3f::ZeroVector;
	FRotator3f Rot = FRotator3f::ZeroRotator;
	/** 1 = 발사 중. */
	uint8 Flags = 0;
};

struct FPG_API FFPGReplayFrame
{
	float T = 0.f;
	TArray<FFPGReplaySample> Samples;
};

struct FPG_API FFPGReplayEvent
{
	enum class EKind : uint8 { Kill = 0, Info = 1 };
	float T = 0.f;
	EKind Kind = EKind::Kill;
	/** Kill: 격추한 기체 (없으면 0xFFFF) · Victim: 격추된 기체. */
	uint16 Killer = 0xFFFF;
	uint16 Victim = 0xFFFF;
};

struct FPG_API FFPGReplay
{
	static constexpr int32 CurrentVersion = 1;
	static constexpr uint32 Magic = 0x52475046;   // "FPGR"

	int32 Version = CurrentVersion;
	FFPGChallengeRun Run;
	float SampleHz = 10.f;
	TArray<FFPGReplayActor> Actors;
	TArray<FFPGReplayFrame> Frames;
	TArray<FFPGReplayEvent> Events;

	float Duration() const { return Frames.Num() ? Frames.Last().T : 0.f; }

	/** 원본 바이트 (압축 전). */
	void Serialize(FArchive& Ar);
	/** 파일 = 머리(Magic·버전·원본 크기) + zlib 압축 본문. */
	bool SaveToFile(const FString& Path) const;
	bool LoadFromFile(const FString& Path);

	/** 시각 T 의 프레임 위치 — Frames[OutA] ≤ T < Frames[OutB], Alpha 는 둘 사이 (0~1). 프레임이 없으면 false. */
	bool Locate(float T, int32& OutA, int32& OutB, float& OutAlpha) const;
};
