// FPG — 플레이어가 조종하는 기체.
//
// docs/16 §16.4 클래스 구조.
//
// 역할 경계:
//   Pawn      = 입력 수집, 시뮬레이션 호출, 결과를 액터에 반영, 충돌 처리
//   Movement  = 순수 시뮬레이션 (SimulateMove) — 월드를 모릅니다
//   GameMode  = 규칙·승패·부활 (서버 전용)
// 이 분리를 M1부터 지켜야 M3에서 멀티가 "추가"가 됩니다. (docs/16 AR2)

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "Flight/FPGInputHandler.h"
#include "FPGAircraftPawn.generated.h"

class UFlightMovementComponent;
class UFPGHealthComponent;
class UFPGLoadoutComponent;
class UFPGBotPilotComponent;
class UFPGFlightGuideComponent;
class UFPGDroneCarrierComponent;
class UTextRenderComponent;
class USpringArmComponent;
class UCameraComponent;
class UStaticMeshComponent;
class UMaterialInstanceDynamic;
class UPointLightComponent;
enum class EDamageState : uint8;

UCLASS()
class FPG_API AFPGAircraftPawn : public APawn
{
	GENERATED_BODY()

public:
	AFPGAircraftPawn();

	virtual void Tick(float DeltaSeconds) override;

	UFUNCTION(BlueprintPure, Category = "FPG|Flight")
	UFlightMovementComponent* GetFlightMovement() const { return Movement; }

	UFUNCTION(BlueprintPure, Category = "FPG|Health")
	UFPGHealthComponent* GetHealth() const { return Health; }

	/**
	 * 콘솔 명령 `FPG.ResetAircraft` — HP를 채우고 스폰 지점으로 되돌립니다.
	 *
	 * 부활은 원래 GameMode의 몫이지만(docs/16 §16.4) SingleEnduranceGameMode가
	 * 아직 없습니다. 그전까지 격추되면 복구할 방법이 전혀 없어 테스트가 막히므로
	 * 개발용으로 열어 둡니다. GameMode가 생기면 제거하십시오.
	 */
	UFUNCTION(BlueprintPure, Category = "FPG|Item")
	UFPGLoadoutComponent* GetLoadout() const { return Loadout; }

	UFPGBotPilotComponent* GetBotPilot() const { return BotPilot; }
	/** 지도에서 골라 추적 비행 (D-72) — 사람이 조종하는 기체에서만 움직입니다. */
	UFPGFlightGuideComponent* GetFlightGuide() const { return FlightGuide; }
	/** 드론 운용기 (D-76) — 특수 성능 DRONE_CARRIER 기체(HIVE)에서만 드론을 띄웁니다. */
	UFPGDroneCarrierComponent* GetDroneCarrier() const { return DroneCarrier; }

	/** 봇(상대 플레이어 대역)으로 설정 — 스폰 직후, BeginPlay 전에 부릅니다. */
	void ConfigureAsBot(const FString& InName, const FLinearColor& InColor);

	/**
	 * 기체 교체 (07 §7.8) — 비행 성능(DT_Aircraft) · 최대 HP(비율 유지) · 아이템 슬롯 수 · 특수 성능 · 외형.
	 * 들고 있던 아이템은 유지, 슬롯이 줄면 사라지는 아이템은 크레딧 환급. 서버 전용 (P3).
	 */
	bool ChangeAircraft(FName NewAircraftId);
	FName GetAircraftId() const { return AircraftId; }
	/** 기체 랜덤박스 제안 수락 (F). */
	bool AcceptAircraftOffer();

	/** 콘솔 `FPGChangeAircraft AIRCRAFT_PHANTOM` — 개발용. */
	UFUNCTION(Exec)
	void FPGChangeAircraft(const FString& Id);

	/**
	 * 부대 엠블럼 · 팀 색 (D-35) — 외형 전용 (P8).
	 *   EmblemCode  FFPGEmblem::ToCode() — 비면 엠블럼 없음. 꼬리날개 양쪽(꼬리가 없으면 날개 윗면)에 붙습니다.
	 *   TeamIndex   DT_Team 행 순서. 0 이상이면 기체 강조색(Accent)·이름표가 팀 색. -1 = 기체 고유 색.
	 *   Tag         부대 태그 — 이름표 앞에 [TAG].
	 * 기체를 바꿔도 유지됩니다 (BuildBody 가 다시 붙임).
	 */
	void SetInsignia(const FString& InEmblemCode, int32 InTeamIndex, const FString& InTag);
	const FString& GetEmblemCode() const { return EmblemCode; }
	/** 팀 (DT_Team 행 순서, -1 = 개인전). 팀전 규칙(아군 오사 없음·적 판별)도 이 값을 씁니다. */
	int32 GetTeam() const { return TeamIndex; }
	/** 팀만 바꿉니다 (엠블럼·태그 유지) — 매치 진행자가 스폰 직후 부릅니다. 강조색·이름표가 팀 색이 됩니다. */
	void SetTeam(int32 InTeamIndex) { SetInsignia(EmblemCode, InTeamIndex, SquadronTag); }
	const FString& GetSquadronTag() const { return SquadronTag; }

	/** 콘솔 `FPGSetTeam 1` (−1 = 팀 없음) — 개발용. 팀전 규칙(M3) 전에 팀 색을 눈으로 확인합니다. */
	UFUNCTION(Exec)
	void FPGSetTeam(int32 InTeamIndex);
	/** 콘솔 `FPGSetEmblem SQ_HAWK` (시안 부대) 또는 엠블럼 코드, `none` = 지움 — 개발용. */
	UFUNCTION(Exec)
	void FPGSetEmblem(const FString& CodeOrPreset);

	/**
	 * 기체 도장 (D-38) — DT_Paint 행. 몸통·날개 색만 바뀌고 패널선·때는 그대로. 외형 전용 (P8).
	 * 모르는 ID 는 PAINT_DEFAULT. 기체를 바꿔도 유지됩니다. 실사화 텍스처가 없는 기체는 단색 재질 색을 바꿉니다.
	 */
	void SetPaint(FName InPaintId);
	FName GetPaint() const { return PaintId; }
	/** 콘솔 `FPGSetPaint PAINT_DESERT` (`DESERT` 도 됨) — 개발용. */
	UFUNCTION(Exec)
	void FPGSetPaint(const FString& Id);
	/** 이름표 보이기 (팀전 탐지, D-40 — 우리 레이더에 안 잡힌 적은 숨김). */
	void SetNameTagVisible(bool bVisible);
	bool IsBot() const { return bIsBot; }
	/** 봇이거나 자동 조종(테스트) 중 — 무기점에서 자동 구매. */
	bool IsAutoPiloted() const;
	/** 테스트용 자동 조종 켜기 (플레이어 기체). */
	void SetAutopilot(bool bOn);

	/** 시뮬레이션 정지 (아이템 실험실 테스트). 입력·아이템은 계속 처리. */
	void SetFrozen(bool bInFrozen) { bFrozen = bInFrozen; }
	/** 촬영용 (-FPGHudShot) — 우클릭 없이 조준경을 켭니다. */
	void SetDevForceAim(bool b) { bDevForceAim = b; }

	/** 경기 전 대기 (카운트다운) — 비행·발사·아이템 입력을 모두 막습니다. 서버. */
	void SetPreMatchHold(bool bInHold) { bPreMatchHold = bInHold; }
	bool IsInPreMatchHold() const { return bPreMatchHold; }

	/**
	 * 시점 모드 (D-57) — false = 추적(3인칭, 내 기체가 보임) · true = 조종석(1인칭).
	 * 화면 표시 전용 (P3). 조종석에서는 내 화면에서만 내 기체를 숨기고(bOwnerNoSee) 조종석 카메라로 봅니다.
	 * 다른 사람·관전 화면에는 영향이 없습니다. 격추된 동안은 폭발이 보이도록 추적 시점으로 잠시 돌아갑니다.
	 */
	void SetCockpitView(bool bOn);
	bool IsCockpitView() const { return bCockpitView; }
	/** 실제로 조종석 카메라를 쓰는 중인가 (조종석 모드 && 살아 있음). HUD 가 조종석 틀을 그릴지 정합니다. */
	bool IsCockpitCameraActive() const { return bCockpitCamActive; }
	/** 시점 전환 키(기본 V · 패드 왼쪽 스틱 누르기) — 프로필에 저장합니다. */
	void ToggleViewMode();
	/** 콘솔 `FPGSetView cockpit` / `chase` — 개발용. 명령줄 `-FPGView=Cockpit` 로도 시작 시 켭니다. */
	UFUNCTION(Exec)
	void FPGSetView(const FString& Mode);

	/** 마지막 프레임의 입력 플래그 (EFPGInputFlags) — 튜토리얼이 "해 봤는지" 확인하는 데 씁니다. */
	uint8 GetLastInputFlags() const { return LastInputFlags; }

	// 아이템 효과가 비행 상태를 건드릴 때 — 서버 (P3)
	void ApplySpin(float YawDeg);
	void ScaleSpeed(float Mult);
	void ResetBoostCooldown();

	/** 화면 흔들림 (D-54) — 강한 무기 발사. 0~1, 내 조종석 카메라만. 판정과 무관. */
	void AddCameraKick(float Strength);
	/** 리플레이 재생 배속 (D-74) — 추적 카메라 지연·모션 블러를 배속에 맞춰, 4배속에서도 실시간과 같은 거리로 따라갑니다. */
	void SetReplayPlaybackSpeed(float PlaybackSpeed);
	void TeleportAircraft(const FVector& Location, const FRotator& Rotation);
	/** 부활 — 위치·HP·아이템 초기화 (크레딧 유지). */
	void RespawnAt(const FVector& Location, const FRotator& Rotation);

	UFUNCTION(Exec)
	void FPGResetAircraft();

	/**
	 * 콘솔 명령 `FPGLoadMap MAP_SEOUL` — DT_MapLayout 으로 맵 블록아웃을 세우고
	 * 시작 게이트로 이동합니다 (docs/05 §5.6). 기존 도심 배경(FPGCityBlockGenerator)은 숨깁니다.
	 * 명령줄 `-FPGMap=MAP_SEOUL` 로도 시작 시 자동 실행됩니다.
	 */
	UFUNCTION(Exec)
	void FPGLoadMap(const FString& InMapId);

	/**
	 * 콘솔 `FPGStartMatch 3` — 전투 개인전 시작: 코인·랜덤박스·무기점 배치 + 봇 N기 (docs/06 §6.9).
	 * 맵이 없으면 MAP_SHANGHAI 를 세웁니다. 명령줄 `-FPGMatchTest` 는 자동 테스트판.
	 */
	UFUNCTION(Exec)
	void FPGStartMatch(int32 Bots);

protected:
	virtual void BeginPlay() override;

	/** 손상 상태가 바뀌면 비행 성능 배율을 다시 계산합니다 (docs/02 §2.5). */
	UFUNCTION()
	void HandleDamageStateChanged(EDamageState NewState);

	UFUNCTION()
	void HandleDeath(AActor* Killer);

	/** 루트. 충돌은 여기서 봅니다. */
	UPROPERTY(VisibleAnywhere, Category = "FPG")
	TObjectPtr<UStaticMeshComponent> Hull;

	UPROPERTY(VisibleAnywhere, Category = "FPG")
	TObjectPtr<USpringArmComponent> SpringArm;

	UPROPERTY(VisibleAnywhere, Category = "FPG")
	TObjectPtr<UCameraComponent> Camera;

	/** 조종석 카메라 (D-57) — 조종사 눈높이. 시점 모드에 따라 Camera 와 번갈아 켭니다. */
	UPROPERTY(VisibleAnywhere, Category = "FPG")
	TObjectPtr<UCameraComponent> CockpitCamera;

	UPROPERTY(VisibleAnywhere, Category = "FPG")
	TObjectPtr<UFlightMovementComponent> Movement;

	UPROPERTY(VisibleAnywhere, Category = "FPG")
	TObjectPtr<UFPGHealthComponent> Health;

	UPROPERTY(VisibleAnywhere, Category = "FPG")
	TObjectPtr<UFPGLoadoutComponent> Loadout;

	UPROPERTY(VisibleAnywhere, Category = "FPG")
	TObjectPtr<UFPGBotPilotComponent> BotPilot;

	UPROPERTY(VisibleAnywhere, Category = "FPG")
	TObjectPtr<UFPGFlightGuideComponent> FlightGuide;

	UPROPERTY(VisibleAnywhere, Category = "FPG")
	TObjectPtr<UFPGDroneCarrierComponent> DroneCarrier;

	/** 차폐 필드 표시 (반투명 구). */
	UPROPERTY(VisibleAnywhere, Category = "FPG")
	TObjectPtr<UStaticMeshComponent> ShieldBubble;

	UPROPERTY(Transient)
	TObjectPtr<UTextRenderComponent> NameTag;

	/** 기체 블록아웃 외형 (길이 10 m). 충돌은 Hull 그대로 — 보이는 크기만 키웁니다. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> BodyParts;

	/** 기체별 블록아웃 외형 — 디자인 캔버스 "전투기" 렌더와 같은 파라미터 (07 §7.8). */
	void BuildBody(FName ForAircraft);
	/** 부대 엠블럼 메시를 기체 표면에 붙입니다 (D-35). Body = 기체 메시 컴포넌트. */
	void AttachEmblems(UStaticMeshComponent* Body, FName ForAircraft);

	/** 엔진 화염·애프터버너 (D-39) — 노즐마다 바깥 불꽃·안쪽 심·충격파 마디 + 노즐 발광. 기체 메시에 붙습니다. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> ExhaustParts;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> ExhaustMats;
	UPROPERTY(Transient)
	TObjectPtr<UPointLightComponent> ExhaustLight;
	/** ExhaustParts 와 같은 순서 — 종류(0 노즐 발광 · 1 불꽃 · 2 심 · 3+ 충격파 마디 번호+3) · 노즐 위치. */
	TArray<uint8> ExhaustKind;
	TArray<FVector> ExhaustNozzle;
	float ExhaustNozzleR = 30.f;
	/** 부드럽게 따라가는 출력(0~1)·애프터버너(0~1). */
	float ExhaustBurn = 0.f;
	float ExhaustAB = 0.f;
	/** 촬영용 강제 상태 (-FPGExhaustShot) — 음수면 끔, 0 공회전 · 1 최대 출력 · 2 애프터버너. */
	float ExhaustPreview = -1.f;
	void BuildExhaust(UStaticMeshComponent* Body, FName ForAircraft);
	void UpdateExhaust(float DeltaSeconds);
	/** 이름표 글자·색 (부대 태그·팀 색 반영). */
	void RefreshNameTag();

	FString EmblemCode;
	int32 TeamIndex = -1;
	FName PaintId = TEXT("PAINT_DEFAULT");
	FString SquadronTag;
	/** 이름표 기본 글자 (ConfigureAsBot). */
	FString NameTagBase;
	FLinearColor NameTagColor = FLinearColor::White;

	/** docs/03 §3.5 — 리바인딩 가능해야 하므로 데이터로 둡니다. */
	UPROPERTY(EditAnywhere, Config, Category = "FPG|Input")
	FFPGKeyBindings KeyBindings;

	/**
	 * 이 폰이 사용할 기체의 데이터 ID (DT_Aircraft.csv의 행 이름).
	 *
	 * M1은 기본기 Falcon 하나만 씁니다. 기체 선택·교체(POI 상점)가 생기면
	 * GameMode나 PlayerState가 이 값을 정해 주게 됩니다 — 킬 수·크레딧처럼
	 * Pawn이 파괴돼도 남아야 하는 값은 PlayerState에 둡니다 (docs/16 §16.3).
	 */
	UPROPERTY(EditAnywhere, Category = "FPG|Flight")
	FName AircraftId = TEXT("AIRCRAFT_FALCON");

private:
	/** 스폰 위치·자세. `FPG.ResetAircraft` 로 되돌아갈 지점입니다. */
	FVector SpawnLocation = FVector::ZeroVector;
	FRotator SpawnRotation = FRotator::ZeroRotator;

	/**
	 * 시뮬레이션 시각.
	 *
	 * `GetWorld()->GetTimeSeconds()`를 쓰지 않고 직접 누적합니다.
	 * 월드 시각은 일시정지·슬로모션·레벨 전환에 영향을 받아
	 * Move의 타임스탬프가 단조롭지 않게 될 수 있습니다.
	 */
	float SimTime = 0.f;

	/**
	 * 개발용 자동 촬영 — 명령줄 `-FPGAutoShot`.
	 * 조종석 → 사선 전경 → 수직 전경 순으로 스크린샷을 찍고 게임을 종료합니다.
	 * 사람이 화면을 보지 않고도 맵 블록아웃을 검증하기 위한 것입니다. Shipping 에서는 무시.
	 */
	void StartAutoShotSequence();
	/** 개발용 기체 도장 촬영 — 명령줄 `-FPGPaintShot`. 기본 → DESERT 도장 → 팀 0 → 엠블럼 SQ_HAWK 를 근접 카메라로 찍고 종료 (D-38). */
	void StartPaintShotSequence();
	void TakeShot(const FString& Suffix, bool bShowUI);

	/**
	 * 아이템 화면 테스트 — 명령줄 `-FPGItemTest` (docs/06 §6.8).
	 * HUD 슬롯 썸네일 → 썸네일 전체 격자 → 월드 진열장(전경·근접) → 보급 상자 순으로 찍고 종료합니다.
	 * 결과: Saved/Screenshots/WindowsEditor/FPG_ITEMS_<n>_<view>.png
	 */
	void StartItemTestSequence();

	/** 시작 로딩 화면(UI/FPGLoadingScreen)이 걷힌 뒤 — 자동 촬영·전투·아이템 테스트 시퀀스를 시작합니다. */
	void StartAfterLoading(bool bFromCommandLineMap);

	FString LoadedMapId;

	bool bIsBot = false;
	bool bFrozen = false;
	bool bDevForceAim = false;

	// ── 시점 모드 (D-57) ──
	bool bCockpitView = false;
	bool bCockpitCamActive = false;
	/** 로컬 플레이어가 빙의한 뒤 프로필의 시점 설정을 한 번 읽었는가. */
	bool bViewModeLoaded = false;
	/** 조종석 카메라 위치를 기체 모양에 맞추고, 카메라·내 기체 숨김을 현재 상태에 맞춥니다. BuildBody 뒤에도 부릅니다. */
	void ApplyViewMode();
	/** 매 틱 — 프로필 읽기 · 전환 키 · 격추 시 추적 시점 복귀. */
	void TickViewMode();
	bool bPreMatchHold = false;
	uint8 LastInputFlags = 0;
	bool bPrevFire = false;

	/** 조준경 줌·니트로 시야·발사 흔들림 (D-54) — 카메라 표시만 */
	void UpdateCameraFx(float DeltaSeconds);
	float DefaultFov = 95.f;
	/** 조종석 카메라 기본 시야 (D-57) — 조준경 줌·니트로는 두 카메라에 같이 겁니다. */
	float CockpitDefaultFov = 90.f;
	float CameraKick = 0.f;
	FVector CameraBaseOffset = FVector::ZeroVector;
	bool bCameraBaseSaved = false;

	/** 아이템·입력 처리 (시뮬레이션 직전). */
	void TickItems(uint8& InOutFlags, float DeltaSeconds);
	void UpdateStatusVisuals();
};
