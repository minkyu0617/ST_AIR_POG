// FPG 효과음 라이브러리 — /Game/FPG/Audio/SFX (Tools/import_sfx.ps1 가 SourceArt/Audio/SFX 에서 임포트).
//
// 목록·용도·사용 규칙의 정본은 docs/18. 이 파일은 그 목록을 코드로 옮긴 것입니다.
//   Cockpit/  자기 기체 — 스테레오 2D
//   World/    다른 기체·폭발 — 모노 3D (거리 감쇠 + 로우패스 + 근거리/원거리 크로스페이드, docs/18 §18.3)
//   UI/       메뉴 — 스테레오 2D, 일시정지 중에도 재생
//   Voice/    조종석 경보 음성 (D-75 "Warning" × 3 → 위협 종류) — 스테레오 2D. 지금은 임시 TTS(docs/18 §18.7)
//
// 에셋이 없으면(임포트 전, 테스트 환경) 조용히 아무것도 재생하지 않습니다 (재질 라이브러리와 같은 규칙).
// 효과음 볼륨 설정(FFPGUserSettings::SfxVolume)은 재생할 때마다 곱합니다 — 사운드 클래스는 M2.
//
// 🔴 P3 — 효과음은 결과를 들려주기만 합니다. 판정은 서버 코드가 이미 끝낸 뒤에 부릅니다.

#pragma once

#include "CoreMinimal.h"

class AActor;
class UAudioComponent;
class USoundBase;
class UObject;
struct FSoundAttenuationSettings;

// X(이름, 폴더) — 이름은 파일명에서 S_FPG_ 를 뺀 것.
#define FPG_SFX_LIST(X) \
	X(Afterburner_Ignite,          Cockpit) \
	X(Cannon_Burst,                Cockpit) \
	X(Cannon_Fire_Loop,            Cockpit) \
	X(Cannon_Spindown,             Cockpit) \
	X(Engine_Afterburner_Loop,     Cockpit) \
	X(Engine_Cruise_Loop,          Cockpit) \
	X(Engine_Idle_Loop,            Cockpit) \
	X(Flare_Dispense,              Cockpit) \
	X(Hit_Bullet,                  Cockpit) \
	X(Hit_Collision,               Cockpit) \
	X(Hit_Flak,                    Cockpit) \
	X(Hit_Missile_Proximity,       Cockpit) \
	X(Lockon_Tone_Loop,            Cockpit) \
	X(Missile_Launch,              Cockpit) \
	X(Missile_Warning_Loop,        Cockpit) \
	X(Radio_Squelch,               Cockpit) \
	X(Stall_Warning_Loop,          Cockpit) \
	X(Cannon_Burst_World,          World) \
	X(Cannon_Far,                  World) \
	X(Cannon_Fire_Loop_World,      World) \
	X(Explosion_Air_Far,           World) \
	X(Explosion_Air_Near,          World) \
	X(Flare_Dispense_World,        World) \
	X(Flyby_Jet,                   World) \
	X(Jet_Far_Loop,                World) \
	X(Missile_Launch_World,        World) \
	X(Sonic_Boom,                  World) \
	X(UI_Back,                     UI) \
	X(UI_Click,                    UI) \
	X(UI_Error,                    UI) \
	X(UI_Hover_Low,                UI) \
	X(UI_Hover_MFD,                UI) \
	X(UI_Hover_Mech,               UI) \
	X(UI_Hover_Radar,              UI) \
	X(UI_Panel_Open_Canopy,        UI) \
	X(UI_Panel_Open_HUD,           UI) \
	X(UI_Save,                     UI) \
	X(UI_Scan_Data,                UI) \
	X(UI_Scan_HUD,                 UI) \
	X(UI_Scan_Laser,               UI) \
	X(UI_Slider_Tick_Detent,       UI) \
	X(UI_Slider_Tick_Digital,      UI) \
	X(UI_Toggle,                   UI) \
	X(Pilot_G_Breath_Temp,         _Provisional) \
	X(VO_Warning,                  Voice) \
	X(VO_Missile_Incoming,         Voice) \
	X(VO_Enemy_Lock,               Voice) \
	X(VO_Enemy_Approaching,        Voice)

enum class EFPGSfx : uint8
{
#define FPG_SFX_ENUM(Name, Folder) Name,
	FPG_SFX_LIST(FPG_SFX_ENUM)
#undef FPG_SFX_ENUM
	Count
};

/** 피격음 분기 (docs/18 §18.3 "피격음은 맞은 원인으로 분기"). */
enum class EFPGHitCause : uint8 { Bullet, MissileProximity, Flak, Collision };

namespace FPGSounds
{
	constexpr int32 Count = static_cast<int32>(EFPGSfx::Count);

	/** "S_FPG_Cannon_Burst" */
	FPG_API FString AssetName(EFPGSfx Sfx);
	/** "Cockpit" · "World" · "UI" · "_Provisional" */
	FPG_API const TCHAR* Folder(EFPGSfx Sfx);
	/** "/Game/FPG/Audio/SFX/Cockpit/S_FPG_Cannon_Burst.S_FPG_Cannon_Burst" */
	FPG_API FString AssetPath(EFPGSfx Sfx);
	/** 이름이 _Loop 로 끝나는 반복음. */
	FPG_API bool IsLoop(EFPGSfx Sfx);

	/** 에셋 (없으면 nullptr — 경고 없음). */
	FPG_API USoundBase* Get(EFPGSfx Sfx);

	/** 프로필의 효과음 볼륨 (프로필이 없으면 1). */
	FPG_API float UserVolume(const UObject* WorldContext);

	/** World 음 공통 감쇠 — 거리 감쇠 + 로우패스 (docs/18 §18.3 출발점: 300 m ~ 5 km, 18 kHz → 700 Hz). */
	FPG_API const FSoundAttenuationSettings& WorldAttenuation();

	/**
	 * 근거리 ↔ 원거리 크로스페이드 가중치 (docs/18 §18.3 ③, 출발점 300 m ~ 2.5 km).
	 * 등전력(cos/sin) — 중간에서 소리가 꺼지지 않게. DistCm 은 듣는 사람까지의 거리.
	 */
	FPG_API void NearFarWeights(float DistCm, float& OutNear, float& OutFar);
	constexpr float NearFadeStartCm = 30000.f;    // 300 m
	constexpr float FarFadeEndCm = 250000.f;      // 2.5 km

	/**
	 * 엔진 3단 레이어 (docs/18 §18.3) — 스로틀 0~1, 애프터버너 0~1(부드럽게 따라간 값).
	 * Out[0] 아이들 · [1] 순항 · [2] 애프터버너 볼륨, OutPitch 는 세 루프 공통 피치.
	 */
	FPG_API void EngineMix(float Throttle, float Afterburner, float Out[3], float& OutPitch);

	/** 맞힌 아이템 효과로 피격음 원인 결정. bHasAttacker=false(지형·잔해)면 Collision. */
	FPG_API EFPGHitCause HitCause(bool bHasAttacker, uint8 /*EFPGItemEffect*/ ItemEffect);
	FPG_API EFPGSfx HitSfx(EFPGHitCause Cause);

	/** 듣는 사람(첫 로컬 플레이어 카메라) 위치. 없으면 false. */
	FPG_API bool ListenerLocation(const UObject* WorldContext, FVector& Out);

	/** 2D (자기 기체·UI). bUI = 일시정지 중에도 재생. */
	FPG_API UAudioComponent* Play2D(const UObject* WorldContext, EFPGSfx Sfx, float Volume = 1.f, float Pitch = 1.f, bool bUI = false);
	/** 3D 한 번 — AttachTo 가 있으면 따라다님. */
	FPG_API UAudioComponent* PlayAt(const UObject* WorldContext, EFPGSfx Sfx, const FVector& Location, float Volume = 1.f, AActor* AttachTo = nullptr);
	/** 3D 근거리/원거리 쌍 — 거리에 맞춰 둘을 섞어 재생 (폭발·기관포). */
	FPG_API void PlayNearFar(const UObject* WorldContext, EFPGSfx Near, EFPGSfx Far, const FVector& Location, float Volume = 1.f, AActor* AttachTo = nullptr);
	/** 반복음용 컴포넌트 (재생하지 않은 상태). b3D 면 World 감쇠. 에셋이 없으면 nullptr. */
	FPG_API UAudioComponent* MakeLoop(AActor* Owner, EFPGSfx Sfx, bool b3D);

	/** 재생 횟수 — 자동 경기 보고서가 "실제로 울렸는지" 확인하는 데 씁니다. */
	FPG_API int32 PlayCount(EFPGSfx Sfx);
	FPG_API void ResetPlayCounts();
	/** 반복음을 켤 때 부릅니다 (MakeLoop 를 쓰는 쪽이 Play 할 때). */
	FPG_API void NotePlayed(EFPGSfx Sfx);
}
