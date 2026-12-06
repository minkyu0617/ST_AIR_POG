// FPG — 아이템 규칙: 효과 종류 · 랜덤박스 추첨 · 무기점 진열 (docs/06 §6.3·§6.4·§6.9).
//
// 수치는 전부 데이터에서 읽습니다 (P5):
//   - 아이템별 피해·탄수·쿨다운·사거리 …  DT_Item.csv
//   - 등급 확률                           DT_ItemDropRate.csv
//   - DT_Item 에 열이 없는 효과 세부값      DT_CombatTuning.csv
//
// 효과 종류는 DT_Item.EffectClass 의 에셋 이름(BP_Projectile 등)으로 정합니다.
// M2 에 실제 블루프린트가 생기면 그 클래스를 스폰하는 쪽으로 바뀌고, 지금의 C++ 구현은
// 그 블루프린트들의 부모가 됩니다.

#pragma once

#include "CoreMinimal.h"
#include "Core/Types/FPGDataRowTypes.h"

class UFPGDataRegistry;
class UObject;
struct FRandomStream;

enum class EFPGItemEffect : uint8
{
	None,
	Gun,         // BP_HitscanGun  — 기본 기총
	Projectile,  // BP_Projectile  — 유도 미사일 · 로켓 포드
	ChargeBeam,  // BP_ChargeBeam  — 레이저 랜스
	Mine,        // BP_DeployMine  — 기뢰
	Emp,         // BP_EmpBurst    — EMP
	Drones,      // BP_DroneSwarm  — 군집 드론
	Rail,        // BP_Hitscan     — 레일건
	Flare,       // BP_Flare
	Heal,        // BP_HealOverTime — 긴급 수리 팩
	Shield,      // BP_Invuln      — 차폐 필드
	SpeedBuff,   // BP_SpeedBuff   — 니트로 · 윈드 드래프트
	Smoke,       // BP_SmokeTrail
	Rewind,      // BP_Rewind      — 텔레포트 마커
	RankSwap,    // BP_RankSwap    — 순위 도둑 (레이스 순위 시스템 필요)
	Warhead,     // BP_Warhead     — 헤일스톰 대형 미사일 (닿거나 다시 누르면 광역 폭발, 아군 피해) D-40
	Flak,        // BP_FlakMissile — 이지스 근접 폭발 미사일 (반경 피해, 적만) D-40
};

namespace FPGItems
{
	const TCHAR* EffectName(EFPGItemEffect Effect);

	/** EffectClass 경로의 에셋 이름으로 효과를 정합니다. 모르면 None. */
	EFPGItemEffect EffectOf(const FFPGItemRow& Row);

	/** 공격형(상대를 맞히는) 아이템인가 — 차폐 중 사용 불가 판정 등에 씁니다. */
	bool IsOffensive(EFPGItemEffect Effect);

	/** 이 모드에서 등장하는가. bRace = 스피드(레이스) 모드. */
	bool IsAllowedInMode(const FFPGItemRow& Row, bool bRace);

	/** 레지스트리 (월드 컨텍스트로 GameInstance 서브시스템을 찾습니다). */
	const UFPGDataRegistry* Registry(const UObject* WorldContext);

	/** DT_CombatTuning 값. 없으면 Fallback. */
	float Combat(const UObject* WorldContext, const TCHAR* Key, float Fallback);
	/** DT_Economy 값. 없으면 Fallback. */
	float Economy(const UObject* WorldContext, const TCHAR* Key, float Fallback);

	/**
	 * 랜덤박스 추첨 — DT_ItemDropRate[Context] 로 등급을 뽑고, 그 등급의 아이템 중 하나.
	 * 기본 기총(Gun)은 나오지 않습니다. 해당 등급에 후보가 없으면 한 단계씩 낮춥니다.
	 */
	FName RollBoxItem(const UFPGDataRegistry& Reg, FName Context, bool bRace, FRandomStream& Stream);

	/**
	 * 무기점 진열 — 등급마다 하나씩 (docs/06 §6.4 "등급 선택 가능"). ShopPrice > 0 인 것만.
	 * 결과는 일반 → 전설 순.
	 */
	TArray<FName> ShopOffers(const UFPGDataRegistry& Reg, bool bRace, FRandomStream& Stream);
}
