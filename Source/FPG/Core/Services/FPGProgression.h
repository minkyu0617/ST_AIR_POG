// FPG — 경기 보상 · 레벨 계산 (docs/07 §7.4~7.5).
//
// 순수 함수만 둡니다 (UObject·월드 없음) — 자동화 테스트가 수치를 직접 검증합니다.
// 값은 전부 DT_Progression · DT_LevelCurve 에서 옵니다 (P5). 여기 숫자는 CSV 가 비었을 때의 대비값입니다.
//
// 🔴 P3 — 보상은 경기 결과를 가진 쪽(서버 = 매치 진행자)이 계산해 프로필에 넣습니다.
//    지금은 싱글(리슨 서버 1인)이라 로컬 세이브에 바로 씁니다. M3 에서 멀티 경기 보상은
//    서버가 계산한 값을 클라이언트에 내려 주는 형태로 바뀌어야 합니다 (클라이언트가 계산하지 않음).
// 🔴 P8 — 레벨·Sky Coin 은 해금·꾸미기에만 쓰입니다. 기체 성능을 올리지 않습니다.

#pragma once

#include "CoreMinimal.h"

class UFPGDataRegistry;

/** 한 경기에서 보상 계산에 필요한 사실. */
struct FFPGRewardInput
{
	/** 1 부터. 0 = 순위 없음(자유 비행). */
	int32 Rank = 0;
	int32 NumPlayers = 1;
	int32 Kills = 0;
	/** 끝까지 치렀는가 (중간에 나가면 보상 없음). */
	bool bCompleted = true;
	/** 싱글 거리 도전 진행 거리. */
	float DistanceKm = 0.f;
	bool bNewRecord = false;
	/** 오늘 첫 승리인가 (호출자가 날짜를 보고 정함). */
	bool bFirstWinToday = false;
	/** 시나리오 미션 첫 클리어 보너스 (DT_Scenario, D-42) — XP 항목 "MISSION". */
	int32 BonusXp = 0;
	int32 BonusSkyCoin = 0;
};

/** DT_Progression 값 묶음. */
struct FFPGRewardTable
{
	int32 XpMatchComplete = 100;
	int32 XpWin = 150;
	int32 XpPerKill = 25;
	float XpPerKmSingle = 6.f;
	int32 XpNewRecord = 200;
	int32 XpDailyFirstWin = 300;
	int32 SkyCoinMatchMin = 50;
	int32 SkyCoinMatchMax = 150;

	static FFPGRewardTable FromRegistry(const UFPGDataRegistry* Registry);
};

/** 결과 화면에 그대로 보여 줄 보상 내역. */
struct FFPGMatchRewards
{
	/** (항목 ID, XP) — COMPLETE · WIN · KILLS · DISTANCE · RECORD · DAILY_WIN · MISSION. 0 인 항목은 빠집니다. */
	TArray<TPair<FName, int32>> XpLines;
	int32 TotalXp = 0;
	int32 SkyCoin = 0;

	int64 XpBefore = 0;
	int64 XpAfter = 0;
	int32 LevelBefore = 1;
	int32 LevelAfter = 1;

	/** 이번에 레벨이 올라 새로 쓸 수 있게 된 것 (DT_Aircraft · DT_Module UnlockLevel). */
	TArray<FName> UnlockedAircraft;
	TArray<FName> UnlockedModules;
};

namespace FPGProgression
{
	/** XP · Sky Coin 만 계산합니다 (레벨·해금은 ApplyLevels). */
	FPG_API FFPGMatchRewards ComputeRewards(const FFPGRewardTable& Table, const FFPGRewardInput& In);

	/**
	 * 누적 XP → 레벨. Curve[i] = 레벨 i+1 에 도달하는 누적 XP (Curve[0] = 0).
	 * 곡선이 비면 1. 마지막 레벨 이후는 마지막 레벨에 머뭅니다 (docs/07 — 프레스티지 없음).
	 */
	FPG_API int32 LevelForXp(const TArray<int64>& Curve, int64 Xp);

	/** 현재 레벨 안에서의 진행 (0~1). 만렙이면 1. OutInto / OutNeed 는 표시용. */
	FPG_API float LevelProgress(const TArray<int64>& Curve, int64 Xp, int64& OutInto, int64& OutNeed);

	/** XpBefore/XpAfter 로 레벨 전후를 채웁니다. */
	FPG_API void ApplyLevels(const TArray<int64>& Curve, FFPGMatchRewards& InOut);
}
