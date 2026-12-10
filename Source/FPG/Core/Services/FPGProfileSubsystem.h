// FPG — 프로필 세이브 읽기·쓰기·적용.
//
// 게임 시작 시 세이브를 읽어 사운드·화면 효과를 바로 적용합니다 (홈 화면을 거치지 않는 테스트 실행 포함).
// 홈 화면(UFPGMenuWidget)은 이 서브시스템을 통해서만 값을 바꿉니다.
//
// 홈 → 경기 진입은 맵 URL 옵션으로 넘깁니다 (BuildPlayUrlOptions). 경기 쪽(AFPGAircraftPawn)은
// URL 옵션을 읽습니다 — 세이브를 직접 읽지 않으므로 M3 에서 서버가 옵션만 검증하면 됩니다.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Core/Services/FPGProfileSave.h"
#include "Core/Services/FPGProgression.h"
#include "FPGProfileSubsystem.generated.h"

UCLASS()
class FPG_API UFPGProfileSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	static constexpr const TCHAR* SlotName = TEXT("FPGProfile");

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;

	static UFPGProfileSubsystem* Get(const UObject* WorldContext);

	/** 항상 유효합니다 (없으면 기본값으로 만듭니다). 값을 바꾼 뒤 Save() 를 부르십시오. */
	UFPGProfileSave* GetProfile() const { return Profile; }

	bool Save();

	/** 사운드 마스터 볼륨 · 화면 효과(모션 블러·색수차·그레인)를 엔진에 적용합니다. */
	void ApplyRuntimeSettings() const;

	/** 환경 설정만 기본값으로 (프로필·기체는 유지). */
	void ResetSettingsToDefault();

	/** 현재 기체의 부품 구성. 없으면 빈 슬롯 2개. */
	FFPGLoadout GetLoadout(FName AircraftId) const;
	void SetLoadoutModule(FName AircraftId, int32 SlotIndex, FName ModuleId);

	/** 홈 → 경기 URL 옵션 — "?FPGPlayMode=BattleFFA?FPGPlayMap=MAP_SEOUL?FPGPlayAircraft=...?FPGPlayBots=3" */
	FString BuildPlayUrlOptions() const;

	static constexpr int32 ModuleSlotCount = 2;

	// ── 조종사 · 착용 장비 (D-34) — 외형 전용 (P8) ──
	/** 저장된 장비에 DT_Pilot 기본값·잠금을 반영한 실제 착용 상태. */
	FFPGPilotOutfit GetOutfit(FName PilotId) const;
	/** Slot = Helmet · Suit. 다른 슬롯의 장비·잠긴 장비는 무시합니다. 저장은 호출자가. */
	void SetPilotGear(FName PilotId, FName GearId);
	bool IsPilotUnlocked(FName PilotId) const;
	bool IsPilotGearUnlocked(FName GearId) const;

	/** 기체 도장 (D-38) — 모든 기체 공통. 없거나 잠긴 도장이면 PAINT_DEFAULT. 외형 전용 (P8). */
	FName GetPaint() const;
	/** 해금된 도장만 받습니다. 저장은 부르는 쪽이 Save(). */
	void SetPaint(FName PaintId);
	bool IsPaintUnlocked(FName PaintId) const;

	// ── 진행도 (docs/07 §7.4~7.5) ──
	/** 현재 레벨 (DT_LevelCurve). */
	int32 GetLevel() const;
	/** 현재 레벨 안 진행률 0~1 — OutInto/OutNeed 는 "다음 레벨까지 n XP" 표시용. */
	float GetLevelProgress(int64& OutInto, int64& OutNeed) const;
	/** DT_Aircraft · DT_Module 의 UnlockLevel 이하인가. 프리미엄·기본(0) 은 항상 true. */
	bool IsAircraftUnlocked(FName AircraftId) const;
	bool IsModuleUnlocked(FName ModuleId) const;
	int32 GetUnlockLevel(FName AircraftId) const;

	/**
	 * 경기 보상 지급 — 프로필을 바꾸는 유일한 진행도 경로 (P3). 저장까지 합니다.
	 * 호출자는 경기 결과를 가진 서버(AFPGMatchDirector)입니다.
	 * bCommit=false 면 계산만 하고 세이브를 바꾸지 않습니다 (개발용 촬영).
	 */
	FFPGMatchRewards GrantMatchRewards(const FFPGRewardInput& Input, bool bCommit = true);   // docs/07 §7.3 — 기체당 부품 슬롯 2개 (설계 규칙)

	// ── 시나리오 모드 (D-42, docs/19) ──
	struct FScenarioClear
	{
		bool bFirstClear = false;
		bool bNewBestTime = false;
		/** 이번 클리어로 새로 열린 미션 (없으면 None). */
		FName NewlyUnlocked;
	};
	bool IsScenarioCleared(FName MissionId) const;
	/** 막·순서 순으로 바로 앞 미션을 깼으면 열림 (FPGScenario::IsUnlocked). */
	bool IsScenarioUnlocked(FName MissionId) const;
	TSet<FName> GetClearedScenarios() const;
	const FFPGScenarioRecord* GetScenarioRecord(FName MissionId) const;
	/**
	 * 미션 성공 기록 — 시나리오 진행도를 바꾸는 유일한 경로 (P3). 호출자는 AFPGScenarioDirector(서버).
	 * bCommit=false 면 계산만 (자동 테스트·촬영). 저장까지 합니다.
	 */
	FScenarioClear RecordScenarioClear(FName MissionId, float TimeSec, int32 Kills, bool bCommit = true);
	/** 시나리오 소속 부대 (D-44). 아직 안 골랐으면 None. 외형·문구만 바뀌고 진행 기록은 부대와 상관없이 하나입니다. */
	FName GetScenarioFaction() const;
	/** DT_ScenarioFaction 에 있는 행만 받고 저장까지 합니다. */
	void SetScenarioFaction(FName FactionId);

private:
	void Migrate(UFPGProfileSave& InOut) const;

	UPROPERTY(Transient)
	TObjectPtr<UFPGProfileSave> Profile;
};
