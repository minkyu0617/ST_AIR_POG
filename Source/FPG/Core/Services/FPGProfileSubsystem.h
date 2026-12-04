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

	static constexpr int32 ModuleSlotCount = 2;   // docs/07 §7.3 — 기체당 부품 슬롯 2개 (설계 규칙)

private:
	void Migrate(UFPGProfileSave& InOut) const;

	UPROPERTY(Transient)
	TObjectPtr<UFPGProfileSave> Profile;
};
