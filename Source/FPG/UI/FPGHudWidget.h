// FPG — 인게임 HUD (docs/09 §9.4).
//
// 디자인: Claude Design 캔버스 "FPG HUD 디자인" → 인게임 HUD (2026-11-24).
// D-51 (2026-12-08) 계기형 HUD 로 정리:
//   - 속도(왼쪽)·고도(오른쪽) 세로 테이프를 중앙 60% 경계 바로 바깥에, 방위 테이프를 위 가운데에
//   - 고도가 두 번 나오던 것(왼쪽 위 판 + 미니맵 옆 테이프)을 하나로, 오른쪽 아래 속도 판 제거
//   - 아래 가운데는 HP 만, 무장 칸은 오른쪽 아래, 키 안내는 출격 10초 뒤 옅게
//   - 선 색은 계기 민트(FPGHud::Gauge) 하나, 경고 색은 상태에만
//
// .uasset(위젯 블루프린트) 없이 C++ 만으로 위젯 트리를 만듭니다.
//   - 텍스트·패널·게이지  → UMG 위젯 (RebuildWidget 에서 트리 구성)
//   - 조준점·수평선·롤 아크·미니맵·고도 테이프 → NativePaint 에서 벡터로 그림
// 이유: 바이너리 에셋은 diff·리뷰가 안 되고, M1 단계에서 레이아웃이 자주 바뀝니다.
//       아트 폰트·아이콘이 들어오는 M2 에 블루프린트 서브클래스로 옮겨도 이 클래스가 부모로 남습니다.
//
// 🔴 docs/09 §9.4 — 화면 중앙 60%는 비웁니다. 중앙에는 조준점·수평선만 그립니다.
// 🔴 P3 — 이 위젯은 값을 "보여주기만" 합니다. HP 등 자원은 컴포넌트에서 읽기만 하고 절대 쓰지 않습니다.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Gameplay/FPGSignals.h"
#include "Gameplay/FPGThreatAlert.h"
#include "FPGHudWidget.generated.h"

class UBorder;
class UImage;
class UProgressBar;
class UTexture;
class UTextureRenderTarget2D;
class USizeBox;
class UTextBlock;
class UFlightMovementComponent;
class UFPGHealthComponent;

/** 아이템 슬롯 표시용 뷰 모델. WeaponSlotComponent(M1 미구현)가 채웁니다. */
struct FFPGHudSlotView
{
	FText Name;
	/** -1 = 무한(∞). */
	int32 Count = 0;
	/** 0 = 사용 가능, 1 = 막 사용함. */
	float CooldownRatio = 0.f;
	float CooldownSeconds = 0.f;
	bool bEmpty = true;
	/** 아이템 썸네일 (AFPGItemPhotoBooth 렌더 타깃). 없으면 이름만 표시. */
	TWeakObjectPtr<UTexture> Icon;
	/** 슬롯 하단 등급 띠 색 (docs/06 §6.8). 투명이면 띠 없음. */
	FLinearColor GradeColor = FLinearColor::Transparent;
};

/** 지도 마크의 모양 = 전투 역할 (D-70). None = 역할 없는 모드 (삼각형). */
enum class EFPGMarkRole : uint8 { None, Unknown, Sentinel, Wraith, Hailstorm, Vanguard, Aegis };

/** 역할 마크의 상태 (D-70). 그리기는 UI/FPGRoleMarks.h. */
struct FFPGRoleMarkState
{
	EFPGMarkRole Role = EFPGMarkRole::None;
	/** 기수 방향을 아는가 (적은 우리 편이 눈으로 볼 때만) */
	bool bHeading = true;
	/** 우리 편 스텔스 기체 — 흐리게 + 점선 고리 */
	bool bStealth = false;
	/** 스텔스인데 드러난 적 — 파동 */
	bool bRevealed = false;
	bool bDead = false;
	/** 특수 무기 충전 0~1, 음수 = 표시 안 함 */
	float Recharge = -1.f;
};

/** 미니맵 표식 (팀전 아군·거점, D-37). 위치는 월드 cm. */
struct FFPGMinimapMark
{
	enum class EKind : uint8 { Ally, Enemy, Base, TargetBase };
	EKind Kind = EKind::Ally;
	FVector World = FVector::ZeroVector;
	float YawDeg = 0.f;
	FLinearColor Color = FLinearColor::White;
	/** 아군 콜사인 앞글자 · 거점 이름. */
	FString Label;
	/** 범위 밖이면 테두리에 붙여 방향만 보여 줌 (거점). */
	bool bClampToEdge = false;
	/** 역할 마크 (D-70) — Role 이 None 이면 예전 삼각형 */
	FFPGRoleMarkState Role;
	/** 표식의 주인 (기체). 전체 지도에서 이 적에 "공격" 신호를 붙일 때 씁니다 (D-50). */
	TWeakObjectPtr<AActor> Actor;
};

/** 왼쪽 아군 현황 한 줄 (D-53) — 팀전 팀원·시나리오 윙맨. 값은 읽기만 합니다 (P3). */
struct FFPGHudMate
{
	/** 콜사인/이름 */
	FString Name;
	/** 칸 머리 글자 — 팀전 역할 약칭, 없으면 이름 앞글자 */
	FString Badge;
	/** 칸 머리 색 — 역할 색, 없으면 팀 색 */
	FLinearColor BadgeColor = FLinearColor::White;
	float HpRatio = 1.f;
	/** 0 정상 · 1 손상 · 2 심각 — 체력 컴포넌트의 손상 단계 그대로 (막대 색, 내 HP 막대와 같은 기준) */
	uint8 DamageLevel = 0;
	bool bAlive = true;
	/** 나와의 거리 (m). 음수면 표시 안 함 */
	float DistanceM = -1.f;
	/** 관전 중인 기체 — 테두리 강조 */
	bool bFocus = false;
	/** 아군 시점 숫자 키 (D-63) — 1~4 면 칸 머리 왼쪽 위에 작은 키 번호, 0 이면 없음 */
	int32 ViewKey = 0;
};

UCLASS()
class FPG_API UFPGHudWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	static constexpr int32 NumSlots = 4;

	/** 무기 슬롯 시스템이 생기면 매 프레임(또는 변경 시) 호출합니다. */
	void SetItemSlots(const TArray<FFPGHudSlotView>& InSlots, int32 InSelectedIndex);

	/** 락온 표시. 타기팅 시스템(M2)이 호출합니다. */
	void SetLockOn(bool bInLocked, float InDistanceMeters = 0.f);

	/** 최고 기록(km). 0 이하면 "—" 로 표시합니다. 저장 시스템이 생기면 연결합니다. */
	void SetBestRecordKm(float InBestKm);

	/** 비행 거리 표시를 0으로. 리스폰 시 호출합니다. */
	void ResetDistance();

	/** 상단 중앙 "비행 거리 / 최고 기록" 판. 팀전은 같은 자리에 점수판을 그리므로 숨깁니다 (D-37). */
	/** InTopCenterHalfWidth > 0 이면 그 자리 판의 반폭(px) — 속도·고도 수치를 그 바깥 양옆에 둡니다 (D-55). */
	void SetDistancePanelVisible(bool bVisible, float InTopCenterHalfWidth = 0.f);

	/** 개발용 예시 슬롯(FPGDemoItems)을 쓰는 중이면 로드아웃으로 덮어쓰지 않습니다. */
	void SetDemoSlots(bool bInDemo) { bDemoSlots = bInDemo; }

	/** 개발용: 중앙 60% 금지 영역 가이드. */
	void SetShowSafeZone(bool bShow) { bShowSafeZone = bShow; }
	bool IsShowingSafeZone() const { return bShowSafeZone; }

	/** docs/05 §5.3 — 미니맵 방향. 기본은 기수 정렬(false). 설정 메뉴가 생기면 연결합니다. */
	void SetMinimapNorthUp(bool bNorthUp) { bMinimapNorthUp = bNorthUp; }
	bool IsMinimapNorthUp() const { return bMinimapNorthUp; }

	/**
	 * 미니맵 표식 (팀전 — 아군 위치·우리 거점·목표 거점). 매 틱 다시 넣습니다.
	 * Self = 내 기체 위치, RangeM = 미니맵 반지름이 나타내는 거리, SelfColor = 내 화살표 색(투명이면 기본).
	 */
	void SetMinimapMarks(TArray<FFPGMinimapMark>&& InMarks, const FVector& Self, float RangeM, const FLinearColor& SelfColor, const FFPGRoleMarkState& SelfRole = FFPGRoleMarkState())
	{
		MinimapSelfRole = SelfRole;
		MinimapMarks = MoveTemp(InMarks);
		MinimapSelf = Self;
		MinimapRangeM = FMath::Max(RangeM, 100.f);
		MinimapSelfColor = SelfColor;
		bMinimapFed = true;
	}

	/**
	 * 관전자 (D-62) — 계기(고도·속도·HP·아이템)와 지도 방향을 이 기체 기준으로 그립니다. nullptr = 내 기체.
	 * 팀전 관전 화면(UFPGTeamHudWidget)이 매 틱 넘깁니다.
	 */
	void SetViewPawnOverride(class AFPGAircraftPawn* InPawn) { ViewPawnOverride = InPawn; }
	/** 왼쪽 아군 현황 (D-53). 팀전·시나리오 HUD 가 매 틱 다시 넣습니다 — 몇 프레임 넘게 안 들어오면 숨깁니다 (멈칫한 프레임에도 깜빡이지 않게 시간 대신 프레임 수). */
	void SetTeamRoster(TArray<FFPGHudMate>&& InMates, const FString& InTitle = FString())
	{
		Roster = MoveTemp(InMates);
		RosterTitle = InTitle;   // 비면 "아군" — 관전자(D-62)는 보고 있는 팀 이름
		RosterFedFrame = GFrameCounter;
	}
	/** 기체에서 체력·손상 단계·거리(From 기준)를 읽어 채웁니다. 기체가 없으면 격추로. */
	static void FillMateFromPawn(FFPGHudMate& Mate, const AActor* Pawn, const FVector& From);

	// ── 전체 지도(M, D-50)가 같은 레이더 표식을 다시 씁니다 ──
	const TArray<FFPGMinimapMark>& GetMinimapMarks() const { return MinimapMarks; }
	FVector GetMinimapSelf() const { return MinimapSelf; }
	FLinearColor GetMinimapSelfColor() const { return MinimapSelfColor; }
	const FFPGRoleMarkState& GetMinimapSelfRole() const { return MinimapSelfRole; }
	float GetHeadingDeg() const { return CachedYawDeg; }
	float GetSpeedKmh() const { return CachedSpeedKmh; }
	float GetAltitudeM() const { return CachedAltitudeM; }
	/** 전체 지도가 열린 동안 비행 HUD 를 그리지 않습니다 (D-69) — 값 갱신은 계속. 속도·고도·HP·경고는 지도가 대신 보여 줍니다. */
	void SetMapOpen(bool bOpen);
	/** 지금 떠 있는 경고 문구 (록온·조준 등). 없으면 빈 글자. */
	FString GetWarningText(FLinearColor& OutColor) const;

	// ── 팀 신호 (D-50) ──
	/** 비행 중 신호 휠 (G 홀드). 마우스 움직임으로 방향을 고릅니다 — 비행 조작은 키보드라 마우스가 비어 있습니다. */
	void BeginSignalWheel();
	/** 휠을 닫고 고른 신호를 돌려줌. false = 취소. bTap = 짧게 눌렀다 뗌 (기본 핑). */
	bool EndSignalWheel(EFPGSignal& OutKind);
	bool IsSignalWheelOpen() const { return bWheelOpen; }
	/** 신호 알림 한 줄 (보낸 사람 · 종류). 신호 거부 알림도 여기로. */
	void PushSignalFeed(const FString& Line, const FLinearColor& Color, EFPGSignal Kind);

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry,
		const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements,
		int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

private:
	TWeakObjectPtr<class AFPGAircraftPawn> ViewPawnOverride;
	/** 계기가 보여 줄 기체 — 관전 대상이 있으면 그 기체, 아니면 내 기체. */
	APawn* GetHudPawn() const;

	/** 매 프레임 액터 검색을 피하는 캐시 (UpdateItemHud) */
	TWeakObjectPtr<class AFPGMatchDirector> CachedDirector;
	TWeakObjectPtr<class AFPGPickupField> CachedField;
	TWeakObjectPtr<class AFPGItemPhotoBooth> CachedBooth;
	float NextActorLookup = 0.f;

	void BuildTree();
	void RefreshSlots();
	/** 아이템전 표시 갱신 — 슬롯·코인·알림·킬 피드·경고·상점 (docs/06 §6.9). 값은 읽기만 합니다 (P3). */
	void UpdateItemHud();

	UFlightMovementComponent* GetMovement() const;
	UFPGHealthComponent* GetHealthComp() const;

	// ── 벡터 그리기 (NativePaint) ──
	void PaintAttitude(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const;
	/** 전투 표시 (D-54, FPGHudCombat.cpp) — 조준점·적기 표시·록온 단계·내 미사일·피격 방향·조준경·발현 띠 */
	void TickCombat(float DeltaTime);
	void PaintCombat(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const;
	/** 긴급 경보 (D-75, FPGHudCombat.cpp) — 가장자리 빨간 필터(가운데는 투명) + 위쪽 WARNING 문구. 음성에 맞춰 천천히 깜빡임 */
	void PaintThreatEdge(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const;
	void PaintThreatBanner(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const;
	void PaintMinimap(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const;
	/** D-51 계기 테이프 — 속도(왼쪽)·고도(오른쪽)·방위(위), 부스트 막대. */
	void PaintGaugeTapes(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const;
	void PaintHeadingTape(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const;
	/** D-53 왼쪽 아군 현황 카드 */
	void PaintRoster(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const;
	/** 왼쪽 칸들이 차지한 자리 (아군 현황 · 미니맵) — 화면 가장자리 표시가 비켜 갑니다. */
	void GetLeftPanelBoxes(const FVector2f& Size, TArray<FBox2f>& Out) const;
	/**
	 * 가장자리 표시(반지름 R + Dir 반대쪽 LabelBack 만큼 떨어진 글자)를 Taken 과 겹치지 않을 때까지 화면 가운데 쪽으로 당깁니다.
	 * 방향은 그대로입니다. OutBounds: 표시와 글자를 감싼 상자.
	 */
	static FVector2f PullClear(const TArray<FBox2f>& Taken, FVector2f At, const FVector2f& Dir, float R, float LabelBack, const FVector2f& LabelHalf, FBox2f* OutBounds = nullptr);
	void PaintCriticalFrame(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const;
	void PaintSafeZone(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const;
	void PaintSignals(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const;
	void TickSignals(float DeltaTime);
	/** 추적 비행 (D-72) — 목표의 화면 위치 · 적 표식이 아직 레이더에 있는지 알려 줌 */
	void TickGuide();
	void PaintGuide(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const;
	/** 드론 운용기 (D-76) — 드론 수·명령·재생산 판, 미니맵의 내 드론·정찰된 적 */
	void TickDrones();
	void PaintDrones(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const;
	/** 드론 카메라 창 (D-77) — 오른쪽 가운데. */
	void PaintDroneCam(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const;
	void HandleSignal(const FFPGSignal& S);
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	// ── 위젯 참조 ──
	UPROPERTY(Transient) TObjectPtr<UTextBlock> DistanceText;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> BestText;
	UPROPERTY(Transient) TObjectPtr<UProgressBar> RecordBar;
	UPROPERTY(Transient) TObjectPtr<UWidget> DistancePanel;
	bool bDistancePanelHidden = false;
	/** 상단 가운데 판 반폭 — 비행 거리 판 440px 의 반 (D-55). */
	float TopCenterHalfWidth = 220.f;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> HpStateText;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> HpValueText;
	UPROPERTY(Transient) TObjectPtr<UProgressBar> HpBar;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> HpPenaltyText;
	/** 키 안내 — 출격 10초 뒤 옅어짐 (D-51). */
	UPROPERTY(Transient) TObjectPtr<UWidget> PauseHint;
	UPROPERTY(Transient) TObjectPtr<UWidget> WeaponHint;

	UPROPERTY(Transient) TArray<TObjectPtr<USizeBox>> SlotBoxes;
	UPROPERTY(Transient) TArray<TObjectPtr<UBorder>> SlotBorders;
	UPROPERTY(Transient) TArray<TObjectPtr<UTextBlock>> SlotNameTexts;
	UPROPERTY(Transient) TArray<TObjectPtr<UTextBlock>> SlotCountTexts;
	UPROPERTY(Transient) TArray<TObjectPtr<UTextBlock>> SlotCooldownTexts;
	UPROPERTY(Transient) TArray<TObjectPtr<USizeBox>> SlotCooldownShades;
	UPROPERTY(Transient) TArray<TObjectPtr<UImage>> SlotIcons;
	UPROPERTY(Transient) TArray<TObjectPtr<UImage>> SlotGradeBars;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> SlotSelectedText;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> CreditsText;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> CoinGainText;
	UPROPERTY(Transient) TObjectPtr<UImage> CoinIcon;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> MatchText;
	UPROPERTY(Transient) TObjectPtr<UBorder> CreditsPlate;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> ToastText;
	UPROPERTY(Transient) TObjectPtr<UBorder> ToastPlate;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> KillFeedText;
	UPROPERTY(Transient) TObjectPtr<UBorder> KillPlate;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> WarnText;
	UPROPERTY(Transient) TObjectPtr<UBorder> WarnPlate;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> ShopTitle;
	UPROPERTY(Transient) TArray<TObjectPtr<UTextBlock>> ShopLines;
	UPROPERTY(Transient) TObjectPtr<UBorder> ShopPlate;

	// ── 표시 상태 ──
	TArray<FFPGHudSlotView> Slots;
	int32 SelectedSlot = 0;
	bool bLockOn = false;
	float LockDistanceM = 0.f;
	float BestKm = 0.f;
	bool bShowSafeZone = false;
	bool bMinimapNorthUp = false;
	bool bDemoSlots = false;
	TArray<FFPGMinimapMark> MinimapMarks;
	FVector MinimapSelf = FVector::ZeroVector;
	float MinimapRangeM = 4000.f;
	FLinearColor MinimapSelfColor = FLinearColor::Transparent;
	FFPGRoleMarkState MinimapSelfRole;
	bool bMinimapFed = false;
	TArray<FFPGHudMate> Roster;
	FString RosterTitle;
	uint64 RosterFedFrame = 0;

	// 팀 신호 (D-50)
	struct FSignalView
	{
		FFPGSignal Signal;
		FVector World = FVector::ZeroVector;
		/** 화면 위치 (위젯 좌표). bOnScreen=false 면 화면 가장자리 방향 화살표용 방향. */
		FVector2f Screen = FVector2f::ZeroVector;
		bool bOnScreen = false;
		float DistanceM = 0.f;
	};
	TArray<FSignalView> SignalViews;
	/** 추적 비행 (D-72) 표시 — TickGuide 가 채움 */
	struct FGuideView
	{
		bool bActive = false;
		FVector World = FVector::ZeroVector;
		FVector2f Screen = FVector2f::ZeroVector;
		bool bOnScreen = false;
		float DistanceM = 0.f;
		FLinearColor Color = FLinearColor::White;
		FString Line;
		FString Label;
		FString Notice;
	} GuideView;
	/** 드론 운용기 (D-76) 표시 — TickDrones 가 채움 (값은 읽기만, P3) */
	struct FDroneView
	{
		bool bActive = false;
		int32 Alive = 0;
		int32 Capacity = 0;
		/** 0 호위 · 1 공격 · 2 정찰 (EFPGDroneMode) */
		uint8 Mode = 0;
		float RebuildLeft = 0.f;
		float RebuildTotal = 1.f;
		TArray<FVector> Drones;
		TArray<bool> Striking;
		/** 우리 편 드론이 정찰 중인 적 위치 */
		TArray<FVector> Spotted;
		FString Order;
		float OrderAge = 99.f;
		FString ModeKey;
		FString StrikeKey;
		FString CamKey;

		// ── 드론 카메라 (D-77) ──
		bool bCam = false;
		int32 CamSlot = 0;
		bool bCamLost = false;
		bool bCamLostByStrike = false;
		bool bCamStriking = false;
		/** 돌입 중 표적까지 (m), 표적 없으면 −1 */
		float CamStrikeDistM = -1.f;
		/** 창 위 적 표지 — UV(0~1) · 거리 · 카메라가 따라가는 표적인가 */
		struct FCamMark { FVector2f UV; float DistM = 0.f; bool bLook = false; };
		TArray<FCamMark> CamMarks;
	} DroneView;
	UPROPERTY(Transient) TObjectPtr<UTextureRenderTarget2D> DroneCamTexture;
	FSlateBrush DroneCamBrush;
	struct FFeedLine { FString Text; FLinearColor Color; EFPGSignal Kind; float At; };
	TArray<FFeedLine> SignalFeed;
	FDelegateHandle SignalHandle;
	bool bWheelOpen = false;
	float WheelOpenedAt = 0.f;
	FVector2f WheelDelta = FVector2f::ZeroVector;
	int32 LastCredits = -1;
	int32 GainAmount = 0;
	float GainUntil = -1.f;

	/** 비행 거리 누적(cm). M1 은 표시 전용 — 기록 판정은 SingleEnduranceGameMode(서버)가 합니다. */
	double DistanceCm = 0.0;
	FVector LastPawnLocation = FVector::ZeroVector;
	TWeakObjectPtr<APawn> TrackedPawn;

	// 페인트용 캐시 (NativeTick 에서 갱신)
	float CachedRollDeg = 0.f;
	float CachedPitchDeg = 0.f;
	float CachedYawDeg = 0.f;
	float CachedAltitudeM = 0.f;
	float CachedClimbMs = 0.f;
	float CachedSpeedKmh = 0.f;
	/** 부스트 막대 — 0 준비 · 1 사용 중 · 2 재충전. */
	int32 CachedBoostState = 0;
	float CachedBoostRatio = 1.f;
	float CachedBoostSeconds = 0.f;
	/** 이 기체로 출격한 시각 (PaintTime) — 키 안내를 옅게 할 때 씁니다. */
	float SpawnedAt = 0.f;
	bool bCachedCritical = false;
	bool bMapOpen = false;
	float PaintTime = 0.f;

	// ── 전투 표시 (D-54) — NativeTick 에서 만들고 NativePaint 에서 읽기만 ──
	struct FCombatPoint
	{
		FVector2f Screen = FVector2f::ZeroVector;
		/** 화면 밖이면 화면 가운데에서 본 방향(단위). */
		FVector2f Dir = FVector2f(0.f, 1.f);
		bool bOnScreen = false;
		float DistM = 0.f;
	};
	struct FCombatEnemy { FCombatPoint P; bool bInSolution = false; bool bTracked = false; };
	struct FCombatMissile { FCombatPoint P; bool bLost = false; float TimeToHit = -1.f; };
	struct FCombatThreat { FCombatPoint P; bool bMissile = false; int32 Clock = 12; };
	struct FCombatView
	{
		bool bActive = false;
		FVector2f Boresight = FVector2f::ZeroVector;
		bool bGun = true;
		bool bLockWeapon = false;
		float SeekerRadius = 0.f;
		TArray<FCombatEnemy> Enemies;
		/** 화면 밖 적 (가까운 순, HUD_ENEMY_ARROW_COUNT 기) — 가장자리 화살표 (D-79). 록온 대상은 자기 화살표가 따로 있어 뺌. */
		TArray<FCombatPoint> OffEnemies;
		// 록온 (D-54)
		bool bHasCandidate = false;
		FCombatPoint Lock;
		float LockProgress = 0.f;
		bool bLocked = false;
		float LockedAge = 99.f;
		float LossAge = 99.f;
		FCombatPoint Loss;
		FString LossReason;
		TArray<FCombatMissile> Missiles;
		float TimeToHit = -1.f;
		int32 MissilesLeft = -1;
		// 나를 노림
		TArray<FCombatThreat> Threats;
		float MissileApproach = -1.f;
		float NearestMissileM = 0.f;
		float DamageAge = 99.f;
		FVector2f DamageDir = FVector2f(0.f, -1.f);
		// 명중
		float HitAge = 99.f;
		float KillAge = 99.f;
		// 조준경
		bool bAiming = false;
		float Zoom = 1.f;
		float ScopeRangeM = -1.f;
		// 줌 지정 (D-78)
		bool bZoomDesignated = false;
		float LockRangeM = 0.f;
		// 발현 · 상태
		float ActivationAge = 99.f;
		FString ActivationText;
		FLinearColor ActivationColor = FLinearColor::White;
		bool bNitro = false;
		bool bShield = false;
		bool bHealing = false;
		// 긴급 경보 (D-75) — UFPGAircraftAudioComponent 의 경보 상태를 옮겨 적은 것
		EFPGThreatKind ThreatKind = EFPGThreatKind::None;
		float ThreatPulse = 0.f;          // 0..1 — 가장자리 빨간 필터 세기
		float ThreatEdgeMaxAlpha = 0.55f;
		float ThreatBannerAlpha = 0.f;
		int32 ThreatWarnings = 0;         // 이번 순서에서 말한 "Warning" 수
		int32 ThreatWarningCount = 3;
		bool bThreatSpeaking = false;
	};
	FCombatView Combat;
	float NextLockBeep = 0.f;
	bool bWasLocked = false;
	float LockedSince = -100.f;
	float LastSeenHitAt = -100.f;
	TArray<float> SlotPopUntil;
};

/**
 * 조종석 틀 (D-57) — 조종석 시점일 때 HUD 아래에 깔리는 계기판·앞유리 틀·HUD 유리.
 *
 * 내 기체 3D 조종석 내부 모델이 아직 없어서 2D 벡터로 그립니다. HUD 위젯보다 아래(Z -1)에 띄워
 * 속도·HP·슬롯·미니맵 판이 계기판 위에 얹힌 모양이 됩니다.
 * 🔴 docs/09 §9.4 — 화면 중앙 60%는 비웁니다: 앞유리 기둥은 좌우 20% 밖, 계기판은 아래 20% 안,
 *    중앙에는 거의 투명한 HUD 유리 테두리만 그립니다.
 * 조종석 카메라를 쓰는 중(살아 있음)이고, 시점 대상이 내 기체일 때만 그립니다 (아군 화면 보기 중에는 숨김).
 */
UCLASS()
class FPG_API UFPGCockpitFrameWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** HUD 가 숨으면(결과 화면 등) 같이 숨습니다. */
	void SetHudWidget(UFPGHudWidget* InHud) { HudWidget = InHud; }

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry,
		const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements,
		int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

private:
	TWeakObjectPtr<UFPGHudWidget> HudWidget;
	bool bShow = false;
	/** 기체 롤 — 계기판은 기체에 붙어 있어 화면에서 움직이지 않지만, 피격·고G 흔들림을 조금 줍니다. */
	float Shake = 0.f;
	float LastHp = -1.f;
	float PaintTime = 0.f;
};

