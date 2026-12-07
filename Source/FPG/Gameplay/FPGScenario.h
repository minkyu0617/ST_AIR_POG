// FPG — 시나리오 모드 규칙 (D-42, docs/19). 순수 함수만 둡니다 — 자동화 테스트가 직접 검증합니다.
//
//   해금     — 미션 목록(막·순서 순)에서 바로 앞 미션을 깼으면 열림. 첫 미션은 항상 열림.
//   파상     — "3;3;4" → {3,3,4}
//   돌파 링  — 출발점 → 도착점 사이를 좌우로 흔든 링 위치
//   데이터   — 미션·등장인물·대사 참조 무결성 (UFPGDataRegistry::ValidateAll 과 테스트가 같이 씀)
//
// 🔴 P3 — 미션 성공·실패·보상은 AFPGScenarioDirector(서버)가 정합니다. 여기 함수는 계산만 합니다.

#pragma once

#include "CoreMinimal.h"

class UFPGDataRegistry;
struct FFPGScenarioFactionRow;
struct FFPGScenarioCastRow;

enum class EFPGScenarioObjective : uint8
{
	Destroy,   // 모든 파상 격추
	Survive,   // SurviveSec 버티기
	Boss,      // 에이스 격추
	Reach,     // 링을 순서대로 통과 (마지막 링 = 적 거점)
	Defend,    // 우리 거점 체력을 지키며 SurviveSec 버티기
	Invalid,
};

namespace FPGScenario
{
	/** 홈 → 경기 URL 의 모드 ID (`?FPGPlayMode=Scenario?FPGMission=SC_A1_M1`). DT_Mode 행은 아닙니다. */
	inline const TCHAR* ModeId() { return TEXT("Scenario"); }

	FPG_API EFPGScenarioObjective ParseObjective(FName Name);
	FPG_API FText ObjectiveName(EFPGScenarioObjective Objective);

	/** "3;3;4" → {3,3,4}. 빈 칸·음수는 0. 비면 {0}. */
	FPG_API TArray<int32> ParseWaves(const FString& Waves);

	/** "A;B;C" → {A,B,C} (공백 제거, 빈 칸 버림). */
	FPG_API TArray<FName> ParseIdList(const FString& List);

	/** Ordered = 해금 순서(막·순서). 앞 미션을 깼으면 열림. 목록에 없는 ID 는 잠김. */
	FPG_API bool IsUnlocked(const TArray<FName>& Ordered, const TSet<FName>& Cleared, FName MissionId);

	/** 다음 미션 (마지막이면 None). */
	FPG_API FName NextMission(const TArray<FName>& Ordered, FName MissionId);

	/**
	 * 돌파 링 위치 — From(우리 쪽) → To(목표) 사이 Count 개. 마지막 링이 To 입니다 (bEndAtTarget).
	 * 링마다 진행 방향의 좌우로 ±Sway 안에서 흔들고 고도는 Alt 기준 ±30%. 같은 Seed 면 같은 결과.
	 */
	FPG_API TArray<FVector> RingPath(const FVector& From, const FVector& To, int32 Count, double Sway, double Alt, int32 Seed, bool bEndAtTarget);

	/** {PLAYER} → 콜사인. */
	FPG_API FString FormatLine(const FString& Text, const FString& PlayerCallsign);

	/**
	 * 소속 부대 (D-44) — 플레이어가 고른 부대(Ally)와 나머지 부대(Rival). 시나리오 문구의 토큰을 바꿉니다:
	 *   {ALLY} {RIVAL} 부대 이름 · {ALLY_CS} {RIVAL_CS} 콜사인 앞부분 · {ALLY_NATION} {RIVAL_NATION} 진영 · {ALLY_BIRD} {RIVAL_BIRD} 상징 새
	 */
	struct FFactions
	{
		const FFPGScenarioFactionRow* Ally = nullptr;
		const FFPGScenarioFactionRow* Rival = nullptr;
	};

	/** Chosen 이 표에 없거나 None 이면 첫 행(HAWKS). Rival = 다른 첫 행. */
	FPG_API FFactions ResolveFactions(const UFPGDataRegistry& Registry, FName Chosen);

	/** 토큰 치환. 행이 없으면 그 토큰은 그대로 둡니다. */
	FPG_API FString ApplyFactions(const FString& Text, const FFactions& Factions);

	/** 인물의 꼬리 엠블럼 — ALLY 는 우리 부대, RIVAL 은 라이벌 부대 Squadron, 그 밖은 인물 행의 Squadron. */
	FPG_API FName CastSquadron(const FFPGScenarioCastRow& Cast, const FFactions& Factions);

	/** 대사 Trigger 로 쓸 수 있는 이름인가. */
	FPG_API bool IsKnownTrigger(FName Trigger);

	/**
	 * 미션·등장인물·대사 참조 검사 (맵 ID 는 DT_MapLayout 이 런타임 생성이라 KnownMaps 로 받습니다 — 비우면 건너뜀).
	 * 문제마다 한 줄. 반환 = 문제 없음.
	 */
	FPG_API bool Validate(const UFPGDataRegistry& Registry, const TSet<FName>& KnownMaps, TArray<FString>& OutErrors);
}
