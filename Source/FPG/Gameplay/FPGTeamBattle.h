// FPG — 5:5 라운드제 팀전 규칙 (D-37). 월드·액터에 의존하지 않는 순수 함수만 둡니다 — 자동 테스트가 월드 없이 돕니다.
//
//   한 판   : 리스폰 없음. 상대 전멸 또는 상대 거점(주요지 위 링)에 기체로 골인하면 승리.
//             시간 종료(판당 10분) 시 생존 수가 많은 팀 승리, 같으면 무승부 → 재대결(다시 함).
//   경기    : DT_Mode.RoundsToWin 판을 먼저 이기면 승리 (BattleTeam = 7판 4선승).
//   아이템  : 최초 2개(DT_Mode.StartItemCount) — 선택 화면과 판 사이 대기에서만 바꿀 수 있음.
//
// 🔴 P5 — 수치는 DT_Mode(BattleTeam) · DT_CombatTuning(TEAM_*) 에서 읽습니다.

#pragma once

#include "CoreMinimal.h"

struct FFPGItemRow;
class UFPGDataRegistry;

namespace FPGTeamBattle
{
	constexpr int32 NumTeams = 2;
	inline FName ModeId() { return FName(TEXT("BattleTeam")); }

	/** 판 결과. Winner = 0/1, −1 = 무승부. */
	enum class ERoundEnd : uint8 { None, Elimination, BaseCapture, TimeUp };

	struct FRoundResult
	{
		ERoundEnd How = ERoundEnd::None;
		int32 Winner = -1;
	};

	/** 7판 4선승 진행 상태. */
	struct FPG_API FSeries
	{
		int32 RoundsToWin = 4;
		int32 MaxRounds = 7;
		int32 Wins[NumTeams] = { 0, 0 };
		/** 무승부 포함 치른 판 수. */
		int32 RoundsPlayed = 0;
		int32 Draws = 0;

		/** 판 결과 기록. 무승부는 판 수에 넣지 않고 다시 합니다 (승부가 7판 안에 반드시 남). */
		void Record(int32 Winner);
		bool IsOver() const;
		/** 경기 승리 팀 (끝나지 않았으면 −1). */
		int32 GetWinner() const;
		/** 다음(또는 진행 중인) 판 번호 — 1 부터, 무승부 재경기는 같은 번호. */
		int32 GetRoundNumber() const { return Wins[0] + Wins[1] + 1; }
		/** 무승부가 끝없이 나는 경우의 안전장치 — MaxRounds + 3 판을 넘기면 승수 우세로 끝냄. */
		static constexpr int32 ExtraDrawRounds = 3;
	};

	/** 전멸 판정 — 진행 중이면 How=None. 둘 다 0 이면 무승부. */
	FPG_API FRoundResult DecideElimination(int32 AliveRed, int32 AliveBlue);

	/** 시간 종료 판정 — 생존 수가 많은 팀 승리, 같으면 무승부(재대결). 사용자 결정 2026-12-05. */
	FPG_API FRoundResult DecideTimeUp(int32 AliveRed, int32 AliveBlue);

	/** 레이더 탐지 (D-40). Stealth: 0 없음 · 1 부분(선봉) · 2 완전(암살). */
	struct FDetectTarget { FVector Location; int32 Stealth = 0; float RevealNearEnemyBaseCm = 0.f; };
	struct FDetectObserver { FVector Location; float RangeCm = 1000000.f; bool bSeesPartialStealth = false; };
	/** 관측 팀(살아 있는 기체들 + 그 팀 거점 중심)이 적 하나를 보는가.
	 *  완전 스텔스는 절대 안 보임 · 부분 스텔스는 정찰기 범위 또는 관측 팀 거점 근처에서만 · 그 밖은 누구든 범위 안이면. */
	FPG_API bool CanTeamDetect(const FDetectTarget& Target, const TArray<FDetectObserver>& Observers, const FVector& ObserverBase);

	/** 거점 골인 — 링 중심에서 수평 반경 안, 수직 ±HalfHeight 안. 단위 cm. */
	FPG_API bool IsInsideBase(const FVector& Location, const FVector& BaseCenter, double Radius, double HalfHeight);

	/** 선택 화면에 올릴 수 있는 아이템인가 — 기총·레이스 전용 제외, 모든 모드용(ModeMask=All). */
	FPG_API bool IsSelectableItem(const FFPGItemRow& Row);
	/** DT_Item 순서대로 고를 수 있는 아이템 목록. */
	FPG_API TArray<FName> SelectableItems(const UFPGDataRegistry& Reg);
	/** 최초 아이템 묶음이 규칙에 맞는가 — Count 개, 서로 다름, 모두 고를 수 있는 것. */
	FPG_API bool IsValidItemSet(const UFPGDataRegistry& Reg, const TArray<FName>& Items, int32 Count);

	/** 고르지 않았을 때의 기본 묶음 — 공격 1 + 방어 1 (UX 기본값, 밸런스 수치 아님). */
	FPG_API TArray<FName> DefaultItems(const UFPGDataRegistry& Reg, int32 Count);

	// ── 경기 스탯 (스탯보기 화면) ──
	struct FPG_API FPlayerStats
	{
		float DistanceM = 0.f;      // 주행거리
		float Damage = 0.f;         // 딜 (상대에게 준 피해)
		int32 Evades = 0;           // 회피 — 락온·조준 경고를 받았는데 피해 없이 넘김
		float Blocked = 0.f;        // 방어 — 차폐 필드로 막은 피해
		int32 DefenseKills = 0;     // 방어 — 우리 거점 근처에서 처치
		int32 Assists = 0;          // 도움
		int32 Kills = 0;            // 처치
		int32 Deaths = 0;
		int32 Captures = 0;         // 거점 골인
		int32 RoundsSurvived = 0;

		/** MVP 점수 — 화면 표시 규칙(잠정). */
		float MvpScore() const;
	};

	/** 스탯 항목 — 화면 표와 분석이 같은 순서를 씁니다. */
	enum class EStat : uint8 { Distance, Damage, Evades, Defense, Assists, Kills, Count };
	FPG_API float StatValue(const FPlayerStats& S, EStat Stat);
	/** 방어 점수 = 막은 피해 + 거점 방어 처치 × 100 (한 값으로 비교하기 위한 표시 규칙). */
	FPG_API float DefenseScore(const FPlayerStats& S);

	// ── 승리 폭죽 글자 ──
	/** 5×7 점 글꼴로 글자 점을 만듭니다. 결과는 (열, 행) — 왼쪽 위 (0,0), 글자 사이 1칸. 모르는 글자는 빈칸. */
	FPG_API TArray<FIntPoint> DotText(const FString& Text, int32& OutWidth);
}
