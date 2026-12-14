// FPG — 로컬 프로필 세이브 (docs/17 §17.9 의 일부).
//
// 홈 화면의 "개인 설정"(프로필·기체·로드아웃)과 "환경 설정"(사운드·조작·화면 효과)을 담습니다.
// 그래픽 품질·해상도·창 모드·VSync·프레임 제한은 엔진의 UGameUserSettings(GameUserSettings.ini)가
// 이미 저장하므로 여기 중복해 두지 않습니다.
//
// 🔴 docs/17 §17.9 — SaveVersion 은 반드시 첫 필드. 필드를 추가하면 버전을 올리고
//    UFPGProfileSubsystem::Migrate 에 단계를 더하십시오.
// 🔴 P3 — 진행도(XP·Sky Coin)는 v2 에서 추가됐습니다 (docs/17 §17.9). 값을 바꾸는 곳은
//    UFPGProfileSubsystem::GrantMatchRewards 하나뿐이고, 그 입력은 매치 진행자(서버)가 만듭니다.
//    UI 가 이 값을 직접 쓰면 안 됩니다. M3 멀티에서는 서버가 계산한 보상을 받아 넣는 형태로 바뀝니다.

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
	/** 배경 음악이 아직 없습니다(M2). 값만 저장합니다. */
	UPROPERTY() float MusicVolume = 0.7f;
	/** 효과음 — FPGSounds 가 재생할 때마다 곱합니다 (사운드 클래스는 M2). */
	UPROPERTY() float SfxVolume = 0.9f;

	// ── 조작 ── (키 리바인딩은 M2 — FFPGKeyBindings 가 Config 라 그때 여기서 덮어씁니다)
	/** docs/05 §5.3 — 미니맵 북쪽 고정. 기본은 기수 정렬. */
	UPROPERTY() bool bMinimapNorthUp = false;
	/** v7: 시점 모드 (D-57) — false = 추적(3인칭) · true = 조종석(1인칭). 경기 중 V 로 바꾸면 여기 저장됩니다. */
	UPROPERTY() bool bCockpitView = false;

	// ── 화면 효과 (D-22 영화 톤 끄기 옵션) ──
	UPROPERTY() bool bMotionBlur = true;
	UPROPERTY() bool bChromaticAberration = true;
	UPROPERTY() bool bFilmGrain = true;
};

/** 조종사 한 명의 착용 장비 (D-34). NAME_None = DT_Pilot 의 기본값. 외형 전용 (P8). */
USTRUCT()
struct FFPGPilotOutfit
{
	GENERATED_BODY()

	UPROPERTY() FName HelmetId;
	UPROPERTY() FName SuitId;
};

/** 시나리오 미션 하나의 기록 (D-42, docs/19). 클리어 1회 이상이면 다음 미션이 열립니다. */
USTRUCT()
struct FFPGScenarioRecord
{
	GENERATED_BODY()

	UPROPERTY() int32 Clears = 0;
	/** 최단 성공 시간 (초). 0 = 기록 없음. */
	UPROPERTY() float BestTimeSec = 0.f;
	UPROPERTY() int32 BestKills = 0;
};

UCLASS()
class FPG_API UFPGProfileSave : public USaveGame
{
	GENERATED_BODY()

public:
	static constexpr int32 CurrentVersion = 7;

	/** 반드시 첫 필드 (docs/17 §17.9). */
	UPROPERTY() int32 SaveVersion = CurrentVersion;

	// ── 프로필 ──
	UPROPERTY() FString PilotName;

	// ── 기체 · 로드아웃 ──
	UPROPERTY() FName AircraftId = TEXT("AIRCRAFT_FALCON");
	/** 기체별 부품 구성 (docs/17 §17.9 `Loadouts`). */
	UPROPERTY() TMap<FName, FFPGLoadout> Loadouts;

	// ── v3: 조종사 · 착용 장비 (D-34, docs/17 §17.15) ──
	UPROPERTY() FName PilotId = TEXT("PILOT_VEGA");
	/** 조종사별 헬멧·옷. 조종사를 바꿔도 각자 입힌 장비가 남습니다. */
	UPROPERTY() TMap<FName, FFPGPilotOutfit> PilotOutfits;

	// ── v4: 기체 도장 (D-38, docs/17 §17.17) — 모든 기체 공통 한 가지. 외형 전용 (P8) ──
	UPROPERTY() FName PaintId = TEXT("PAINT_DEFAULT");

	// ── 마지막으로 고른 출격 설정 ──
	UPROPERTY() FName LastModeId = TEXT("BattleFFA");
	UPROPERTY() FName LastMapId = TEXT("MAP_SEOUL");
	UPROPERTY() int32 BotCount = 3;

	UPROPERTY() FFPGUserSettings Settings;

	// ── v2: 진행도 (docs/07 §7.4~7.5, docs/17 §17.9) ──
	/** 누적 XP. 레벨은 DT_LevelCurve 로 계산합니다 (저장하지 않음 — 곡선을 고치면 레벨이 따라감). */
	UPROPERTY() int64 TotalXP = 0;
	UPROPERTY() int64 SkyCoin = 0;
	UPROPERTY() int32 MatchesPlayed = 0;
	UPROPERTY() int32 Wins = 0;
	UPROPERTY() int32 TotalKills = 0;
	/** 일일 첫 승리 판정용 — 마지막 승리 날짜 (UTC, yyyy-mm-dd). */
	UPROPERTY() FString LastWinDate;

	// ── v2: 온보딩 (docs/09 §9.7) ──
	/** 인게임 튜토리얼을 끝냈거나 건너뛰었는가. 환경 설정 → 조작에서 다시 켭니다. */
	UPROPERTY() bool bTutorialDone = false;
	/** 첫 출격 때 "조작 연습" 여부를 이미 물었는가. */
	UPROPERTY() bool bAskedPractice = false;

	// ── v5: 시나리오 모드 진행 (D-42, docs/19) — 값을 바꾸는 곳은 UFPGProfileSubsystem::RecordScenarioClear 하나 (P3) ──
	UPROPERTY() TMap<FName, FFPGScenarioRecord> ScenarioRecords;
	/** 시나리오 화면을 다시 열 때 고르고 있던 미션. */
	UPROPERTY() FName LastScenarioMission;

	// ── v6: 시나리오 소속 부대 (D-44) — DT_ScenarioFaction 행 ID(HAWKS·EAGLES). None = 아직 안 고름 → 시나리오 첫 화면에서 고르게 함 ──
	UPROPERTY() FName ScenarioFaction;

	// ── v8: 홈 화면 팀전 출격 (D-68) — 방 없이 봇과 팀을 짜서 나갈 때의 구성 ──
	/** 팀당 인원 (나 포함). 아군 봇 = 이 값 − 1, 적 봇 = 이 값. 위로는 DT_Mode(BattleTeam).TeamSize 로 자릅니다. */
	UPROPERTY() int32 TeamBattleSize = 5;
	/** 내 역할 (DT_TeamRole 행 ID). None = 자동 (남은 역할을 받음). */
	UPROPERTY() FName TeamBattleRole;
};
