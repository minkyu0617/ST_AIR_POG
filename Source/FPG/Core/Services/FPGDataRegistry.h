// FPG — 모든 DataTable 접근을 모으는 곳.
//
// docs/16 §16.10 — "게임플레이 코드는 UDataTable을 직접 들지 않습니다.
// 로딩 방식이 바뀌어도(예: 나중에 서버에서 내려받기) 여기만 고칩니다."
//
// 🔴 P5 — 이 클래스가 있어야 P5(밸런스 수치를 코드에 하드코딩하지 않는다)가
//    실제로 성립합니다. 이게 없으면 CSV는 죽은 데이터이고 값은 C++ 기본값으로
//    돕니다. 밸런싱은 출시 후 수백 번 반복되므로 매번 재컴파일하면 패치 주기가
//    주 단위가 되고 그동안 유저는 떠납니다.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Core/Types/FPGDataRowTypes.h"
#include "Flight/FlightTypes.h"
#include "FPGDataRegistry.generated.h"

class UDataTable;

UCLASS()
class FPG_API UFPGDataRegistry : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;

	// ── 조회 (docs/16 §16.10 시그니처) ───────────────────────
	const FFPGAircraftRow* FindAircraft(FName Id) const;
	const FFPGItemRow*     FindItem(FName Id) const;
	const FFPGModuleRow*   FindModule(FName Id) const;
	const FFPGPilotRow*    FindPilot(FName Id) const;
	const FFPGPilotGearRow* FindPilotGear(FName Id) const;
	/** 부대 엠블럼 조각 · 팀 색 · 시안 부대 (D-35). */
	const FFPGEmblemPartRow* FindEmblemPart(FName Id) const;
	const FFPGTeamRow* FindTeam(FName Id) const;
	/** DT_TeamRole (D-40) */
	const FFPGTeamRoleRow* FindTeamRole(FName Id) const;
	/** 역할 ID — Order 순서 */
	TArray<FName> GetTeamRoleIds() const;
	const FFPGSquadronPresetRow* FindSquadronPreset(FName Id) const;
	/** 기체 도장 (D-38). */
	const FFPGPaintRow* FindPaint(FName Id) const;

	/** DT_Flight 등 `Id,Value` 표의 값. 없으면 Fallback을 돌려줍니다. */
	float GetFlightValue(FName Key, float Fallback) const;

	float GetHealthValue(FName Key, float Fallback) const;

	/** DT_Economy — 크레딧·코인·랜덤박스 수치 (docs/07, docs/06 §6.4). */
	float GetEconomyValue(FName Key, float Fallback) const;

	/** DT_Progression — 경기 보상 XP · Sky Coin (docs/07 §7.4~7.5). */
	float GetProgressionValue(FName Key, float Fallback) const;

	/**
	 * DT_LevelCurve 의 누적 XP — [0] = L1(0), [1] = L2 도달 누적, ... 레벨 순.
	 * 비어 있으면 빈 배열 (진행도는 레벨 1 고정으로 표시됩니다).
	 */
	TArray<int64> GetLevelCurve() const;

	/** DT_CombatTuning — 아이템 효과·봇 조종 세부 수치 (docs/06 §6.9). DT_Item 에 열이 없는 값. */
	float GetCombatValue(FName Key, float Fallback) const;

	const FFPGItemDropRateRow* FindDropRate(FName Context) const;
	/** Type(WeaponShop 등)으로 찾습니다. */
	const FFPGPoiRow* FindPoiByType(FName Type) const;
	const FFPGModeRow* FindMode(FName Id) const;

	/** DT_Item 의 모든 행 ID. */
	TArray<FName> GetItemIds() const;
	/** DT_Aircraft 의 모든 행 ID. */
	TArray<FName> GetAircraftIds() const;
	/** DT_Mode 의 모든 행 ID — 홈 화면 모드 선택 (docs/04). */
	TArray<FName> GetModeIds() const;
	/** DT_Module 의 모든 행 ID — 홈 화면 로드아웃 (docs/07 §7.3). */
	TArray<FName> GetModuleIds() const;
	/** DT_Pilot 의 모든 행 ID (CSV 순서) — 홈 화면 조종사 탭 (D-34). */
	TArray<FName> GetPilotIds() const;
	/** DT_PilotGear 중 Slot(Helmet·Suit) 이 같은 행 ID (CSV 순서). */
	TArray<FName> GetPilotGearIds(FName Slot) const;
	/** DT_Emblem 중 Kind(Frame·Symbol·Color) 가 같은 행 ID (CSV 순서). */
	TArray<FName> GetEmblemPartIds(FName Kind) const;
	/** DT_Team 행 ID (CSV 순서 = 팀 번호). */
	TArray<FName> GetTeamIds() const;
	/** 팀 번호(0부터)의 색. 없으면 회색. */
	FLinearColor GetTeamColor(int32 TeamIndex) const;
	/** 팀 번호의 짧은 표기(RED·BLUE…). 없으면 "T<n>". */
	FString GetTeamLabel(int32 TeamIndex) const;
	/** DT_Paint 행 ID (CSV 순서 — 첫 행이 기본 도장). */
	TArray<FName> GetPaintIds() const;
	/** 도장 색 (선형). Color 가 비었거나 모르는 ID 면 false (기본 도장). */
	bool GetPaintColor(FName PaintId, FLinearColor& OutLinear) const;
	/** DT_Squadron 행 ID (CSV 순서). */
	TArray<FName> GetSquadronPresetIds() const;

	// ── 시나리오 모드 (D-42, docs/19) ──
	const FFPGScenarioRow* FindScenario(FName Id) const;
	/** 미션 ID — 막(Act) · 순서(Order) 순. 해금 순서가 곧 이 순서입니다. */
	TArray<FName> GetScenarioIds() const;
	const FFPGScenarioCastRow* FindScenarioCast(FName Id) const;
	/** 소속 부대 (D-44) — HAWKS · EAGLES. Order 순. */
	const FFPGScenarioFactionRow* FindScenarioFaction(FName Id) const;
	TArray<FName> GetScenarioFactionIds() const;
	/** 한 미션의 대사 — Trigger 가 같은 행만, CSV 순서. Trigger 가 None 이면 그 미션 전부, MissionId 도 None 이면 표 전체. */
	TArray<const FFPGScenarioLineRow*> GetScenarioLines(FName MissionId, FName Trigger) const;

	/** DT_Health를 읽어 손상 상태 효과 수치를 만듭니다. 값이 없으면 인자의 기존 값 유지. */
	void BuildHealthTuning(struct FFPGHealthTuning& Out) const;

	/**
	 * 시뮬레이션 파라미터를 만듭니다 — 이 클래스의 존재 이유.
	 *
	 * 기체별 값(DT_Aircraft)과 기체 공통 값(DT_Flight)을 합쳐
	 * `FFPGFlightParams` 하나로 만들어 `UFlightMovementComponent`에 넘깁니다.
	 *
	 * 값이 없으면 인자로 받은 구조체의 기존 값(= C++ 기본값)을 유지합니다.
	 * 즉 **CSV가 비어도 비행은 되지만, 그건 P5가 깨진 상태**입니다.
	 * 그래서 누락은 조용히 넘기지 않고 ValidateAll()이 잡습니다.
	 *
	 * @return 기체를 찾았으면 true. false면 Out은 손대지 않습니다.
	 */
	bool BuildFlightParams(FName AircraftId, FFPGFlightParams& Out) const;

	/**
	 * 참조 무결성 검사 — docs/17 §17.14의 규칙 중 **런타임에서 가능한 것**.
	 *
	 * 에셋·문자열 테이블이 필요한 V3·V4·V7은 여기서 하지 않습니다.
	 * CSV 단계 검사는 이미 `Tools/validate_data.py`가 CI에서 수행하며,
	 * 이 함수는 **실제로 로드된 결과**에 대한 2차 방어선입니다.
	 * (CSV는 멀쩡한데 열 이름 불일치로 값이 안 들어온 경우 등)
	 */
	bool ValidateAll(TArray<FString>& OutErrors) const;

	/**
	 * 임의 디렉터리에서 다시 읽습니다. 테스트·툴 전용.
	 * @return 치명적 오류 없이 읽었으면 true.
	 */
	bool LoadFromDirectory(const FString& Directory, TArray<FString>& OutProblems);

	/** 기본 경로 = `<Project>/Config/DataTables`. */
	static FString GetDefaultDataDirectory();

private:
	/** CSV 한 장을 읽어 전이(transient) DataTable로 만듭니다. */
	UDataTable* LoadTable(const FString& Directory, const FString& TableName,
	                      const UScriptStruct* RowStruct, TArray<FString>& OutProblems);

	UPROPERTY(Transient) TObjectPtr<UDataTable> AircraftTable;
	UPROPERTY(Transient) TObjectPtr<UDataTable> ItemTable;
	UPROPERTY(Transient) TObjectPtr<UDataTable> ModuleTable;
	UPROPERTY(Transient) TObjectPtr<UDataTable> FlightTable;
	UPROPERTY(Transient) TObjectPtr<UDataTable> HealthTable;
	UPROPERTY(Transient) TObjectPtr<UDataTable> EconomyTable;
	UPROPERTY(Transient) TObjectPtr<UDataTable> CombatTable;
	UPROPERTY(Transient) TObjectPtr<UDataTable> DropRateTable;
	UPROPERTY(Transient) TObjectPtr<UDataTable> PoiTable;
	UPROPERTY(Transient) TObjectPtr<UDataTable> ModeTable;
	UPROPERTY(Transient) TObjectPtr<UDataTable> ProgressionTable;
	UPROPERTY(Transient) TObjectPtr<UDataTable> LevelCurveTable;
	UPROPERTY(Transient) TObjectPtr<UDataTable> PilotTable;
	UPROPERTY(Transient) TObjectPtr<UDataTable> PilotGearTable;
	UPROPERTY(Transient) TObjectPtr<UDataTable> EmblemTable;
	UPROPERTY(Transient) TObjectPtr<UDataTable> TeamTable;
	UPROPERTY(Transient) TObjectPtr<UDataTable> TeamRoleTable;
	UPROPERTY(Transient) TObjectPtr<UDataTable> SquadronTable;
	UPROPERTY(Transient) TObjectPtr<UDataTable> PaintTable;
	UPROPERTY(Transient) TObjectPtr<UDataTable> ScenarioTable;
	UPROPERTY(Transient) TObjectPtr<UDataTable> ScenarioCastTable;
	UPROPERTY(Transient) TObjectPtr<UDataTable> ScenarioLineTable;
	UPROPERTY(Transient) TObjectPtr<UDataTable> ScenarioFactionTable;
};
