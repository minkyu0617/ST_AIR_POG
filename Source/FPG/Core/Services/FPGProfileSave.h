// FPG — 로컬 프로필 세이브 (docs/17 §17.9 의 일부).
//
// 홈 화면의 "개인 설정"(프로필·기체·로드아웃)과 "환경 설정"(사운드·조작·화면 효과)을 담습니다.
// 그래픽 품질·해상도·창 모드·VSync·프레임 제한은 엔진의 UGameUserSettings(GameUserSettings.ini)가
// 이미 저장하므로 여기 중복해 두지 않습니다.
//
// 🔴 docs/17 §17.9 — SaveVersion 은 반드시 첫 필드. 필드를 추가하면 버전을 올리고
//    UFPGProfileSubsystem::Migrate 에 단계를 더하십시오.
// 🔴 P3 — 진행도(레벨·XP·Sky Coin·해금)는 아직 없습니다. 생기면 이 파일이 아니라
//    서버 권한 경로로 바뀌는 값인지 먼저 확인하십시오. 여기 있는 값은 전부 "취향"입니다.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "FPGProfileSave.generated.h"

/** 기체 한 대의 부품 구성 — 슬롯 2개 (docs/07 §7.3). 빈 슬롯은 NAME_None. */
USTRUCT()
struct FFPGLoadout
{
	GENERATED_BODY()

	UPROPERTY() TArray<FName> Modules;
};

/** 환경 설정 중 FPG 가 직접 관리하는 값. */
USTRUCT()
struct FFPGUserSettings
{
	GENERATED_BODY()

	// ── 사운드 (0~1) ──
	UPROPERTY() float MasterVolume = 0.8f;
	/** 음악·효과음 사운드 클래스가 아직 없습니다(M2). 값만 저장합니다. */
	UPROPERTY() float MusicVolume = 0.7f;
	UPROPERTY() float SfxVolume = 0.9f;

	// ── 조작 ── (키 리바인딩은 M2 — FFPGKeyBindings 가 Config 라 그때 여기서 덮어씁니다)
	/** docs/05 §5.3 — 미니맵 북쪽 고정. 기본은 기수 정렬. */
	UPROPERTY() bool bMinimapNorthUp = false;

	// ── 화면 효과 (D-22 영화 톤 끄기 옵션) ──
	UPROPERTY() bool bMotionBlur = true;
	UPROPERTY() bool bChromaticAberration = true;
	UPROPERTY() bool bFilmGrain = true;
};

UCLASS()
class FPG_API UFPGProfileSave : public USaveGame
{
	GENERATED_BODY()

public:
	static constexpr int32 CurrentVersion = 1;

	/** 반드시 첫 필드 (docs/17 §17.9). */
	UPROPERTY() int32 SaveVersion = CurrentVersion;

	// ── 프로필 ──
	UPROPERTY() FString PilotName;

	// ── 기체 · 로드아웃 ──
	UPROPERTY() FName AircraftId = TEXT("AIRCRAFT_FALCON");
	/** 기체별 부품 구성 (docs/17 §17.9 `Loadouts`). */
	UPROPERTY() TMap<FName, FFPGLoadout> Loadouts;

	// ── 마지막으로 고른 출격 설정 ──
	UPROPERTY() FName LastModeId = TEXT("BattleFFA");
	UPROPERTY() FName LastMapId = TEXT("MAP_SEOUL");
	UPROPERTY() int32 BotCount = 3;

	UPROPERTY() FFPGUserSettings Settings;
};
