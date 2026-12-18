// FPG — 격추 · 도움 · 연속 격추 집계 규칙 (D-72).
//
//   한 사람의 전투 기록(FFPGCombatTally)과, 그것을 갱신하는 순수 규칙을 둡니다.
//   경기 기록(UFPGMatchStats)이 격추·피해 사건을 받을 때 이 규칙으로 집계하고,
//   HUD(킬 피드 · 연속 격추 알림 · 스코어보드)와 결과 화면은 그 값을 읽기만 합니다.
//
//   도움   — 격추되기 전 ASSIST_WINDOW_SEC 안에 그 기체에 피해를 준 다른 상대 (격추한 사람 · 아군 · 자기 자신 제외).
//            그 창 안에 그 기체가 받은 피해 중 ASSIST_MIN_SHARE(25%) 이상을 준 사람만 (docs/06 §6.6 "데미지 25% 이상 기여").
//   연속   — 직전 격추에서 MULTIKILL_WINDOW_SEC 안에 또 격추하면 단계가 오릅니다 (2 더블 · 3 트리플 · 4 쿼드 · 5 에이스 · 6+ 레전드)
//   연승   — 격추당하지 않고 이어 간 격추 수 (Streak). 격추당하면 0
//   첫 격추 — 경기에서 처음 나온 격추 (선제 격추)
//
// 🔴 P3 — 집계는 서버에서 일어난 사건으로만 합니다. 화면은 계산하지 않습니다.
// 🔴 P5 — 수치는 DT_CombatTuning (ASSIST_WINDOW_SEC · ASSIST_MIN_SHARE · MULTIKILL_WINDOW_SEC), 도움 크레딧은 DT_Economy ASSIST_CREDIT_SHARE.

#pragma once

#include "CoreMinimal.h"
#include "Templates/Function.h"

/** 한 사람(기체)의 경기 전투 기록. */
struct FPG_API FFPGCombatTally
{
	int32 Kills = 0;
	int32 Deaths = 0;
	int32 Assists = 0;
	/** 상대에게 준 피해 합 (아군·자기 자신 제외). */
	float Damage = 0.f;
	/** 격추당하지 않고 이어 간 격추 수. */
	int32 Streak = 0;
	int32 BestStreak = 0;
	/** 지금 연속 격추 단계 (1 = 한 번, 2 = 더블 …). */
	int32 Multi = 0;
	int32 BestMulti = 0;
	double LastKillAt = -1.0e9;
};

namespace FPGKillTally
{
	/** 연속 격추 단계 — 직전 격추가 Window 초 안이면 Prev+1, 아니면 1. */
	FPG_API int32 NextMulti(double LastKillAt, int32 PrevMulti, double Now, float Window);

	/** 격추 한 번을 기록에 반영합니다 — Kills · Streak · Multi · Best*. 반환: 이번 연속 단계. */
	FPG_API int32 ApplyKill(FFPGCombatTally& Killer, double Now, float MultiWindow);

	/** 격추당함을 반영합니다 — Deaths++, Streak = 0. */
	FPG_API void ApplyDeath(FFPGCombatTally& Victim);

	/** 피해 기록 한 줄 (도움 판정용). Attacker/Victim 은 호출하는 쪽이 정한 번호. */
	struct FHit { int32 Attacker = -1; int32 Victim = -1; double Time = 0.0; float Amount = 0.f; };

	/**
	 * 도움 — Victim 이 격추된 시각 Now 기준 Window 초 안에 Victim 을 때린 사람들 (중복 없이, 처음 때린 순서).
	 * Killer · Victim 자신은 빼고, IsAlly(공격자, 피격자) 가 참이면 뺍니다.
	 * MinShare > 0 이면 그 창 안에 Victim 이 받은 피해 합(누구에게서든) 중 MinShare 이상을 준 사람만.
	 */
	FPG_API TArray<int32> SelectAssisters(const TArray<FHit>& Hits, int32 Victim, int32 Killer, double Now, float Window,
		TFunctionRef<bool(int32 /*Attacker*/, int32 /*Victim*/)> IsAlly, float MinShare = 0.f);

	/** 연속 격추 알림 단계 — 0 없음 · 1 첫 격추(선제) · 2~5 · 6 이상은 6. */
	FPG_API int32 AnnounceTier(int32 Multi, bool bFirstOfMatch);

	/** 알림 큰 글자 (영문, 공군 무전 말투) — "DOUBLE SPLASH" 등. Tier 0 이면 빈 글자. */
	FPG_API FText AnnounceTitle(int32 Tier);
	/** 알림 작은 글자 (한글) — "더블 스플래시 · 2연속 격추" 등. */
	FPG_API FText AnnounceSub(int32 Tier);
	/** 결과 화면 배지 짧은 이름 — 최고 연속 단계 (2 미만이면 빈 글자). */
	FPG_API FText BadgeName(int32 BestMulti);

	/** (처치 + 도움) / max(격추당함, 1) — 결과 화면 KDA. */
	FPG_API float KdaRatio(int32 Kills, int32 Deaths, int32 Assists);
}
