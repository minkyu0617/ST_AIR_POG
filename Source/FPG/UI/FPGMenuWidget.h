// FPG — 홈 화면(메인 메뉴) (docs/09 §9.1).
//
// 페이지
//   출격      — 모드 선택(DT_Mode) · 맵 선택(DT_MapLayout Meta 행) · 봇 수 → 경기 레벨로 이동
//   개인 설정 — 프로필(콜사인) · 조종사(DT_Pilot 8명 + 헬멧·옷 DT_PilotGear, 3D 미리보기 D-34)
//              · 기체(DT_Aircraft, 격납고 기체) · 로드아웃(DT_Module 부품 2칸)
//              · 부대(결성·가입·엠블럼 조합 DT_Emblem, 시안 부대 DT_Squadron — D-35)
//   환경 설정 — 그래픽(UGameUserSettings) · 사운드 · 조작
//
// 인게임 HUD(UFPGHudWidget)와 같은 방식으로 .uasset 없이 C++ 로 위젯 트리를 만들고,
// 색·폰트는 FPGHudStyle.h 토큰을 그대로 씁니다. 배경 하늘은 UFPGMenuBackdrop 이 벡터로 그립니다.
//
// 🔴 P5 — 모드 규칙·기체 스탯·부품 효과는 전부 CSV 에서 읽어 "보여주기만" 합니다.
// 🔴 P8 — 기체 스탯은 합계 100 을 그대로 표시합니다. 해금·구매로 스탯이 바뀌지 않습니다.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Components/Button.h"
#include "Squadron/FPGEmblem.h"
#include "Core/Audio/FPGSounds.h"
#include "FPGMenuWidget.generated.h"

class UBorder;
class UEditableTextBox;
class UProgressBar;
class UTextBlock;
class UWidgetSwitcher;
class UFPGProfileSubsystem;
class UFPGDataRegistry;
class UFPGLobbyWidget;
class UFPGScenarioMenuWidget;
class UFPGChallengeMenuWidget;
class UFPGPilotPreview;
class UImage;
class UFPGSquadronSubsystem;

/** 람다를 받는 버튼 — 버튼마다 UFUNCTION 을 따로 만들지 않기 위해 씁니다. */
UCLASS()
class FPG_API UFPGMenuButton : public UButton
{
	GENERATED_BODY()

public:
	void Bind(TFunction<void()> InOnClick);
	/** 누를 때 효과음 (docs/18 UI). 기본 확인음 — 뒤로·닫기는 UI_Back, 설정 변경은 UI_Toggle 등. */
	void SetClickSound(EFPGSfx Sfx) { ClickSfx = Sfx; }

private:
	UFUNCTION()
	void HandleClicked();
	UFUNCTION()
	void HandleHovered();

	TFunction<void()> OnClickFn;
	EFPGSfx ClickSfx = EFPGSfx::UI_Click;
};

/** 홈 화면 배경 — 구름 위 새벽 하늘. 자식이 없고 NativePaint 로만 그립니다. */
UCLASS()
class FPG_API UFPGMenuBackdrop : public UUserWidget
{
	GENERATED_BODY()

protected:
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry,
		const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements,
		int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
};

UCLASS()
class FPG_API UFPGMenuWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Scenario = "개인 모드" 페이지 (시나리오 | 챌린지 탭, D-74). */
	enum class EPage : uint8 { Play, Pilot, Env, Lobby, Scenario };   // = 페이지 전환기 순서

	/** 자동 촬영용 — 0 출격 · 1~3 개인 설정(프로필·기체·로드아웃) · 4~6 환경 설정(그래픽·사운드·조작)
	 *  · 7 멀티 방 목록 · 8 방 로비(맵 변경 토스트) · 9 첫 출격 "조작 연습" 선택창 · 10 개인 설정 조종사 탭
	 *  · 11 개인 설정 부대 탭 · 12~13 팀전 출격 준비 · 14~16 개인 모드 시나리오 탭 · 17 출격 팀전
	 *  · 18~19 개인 모드 챌린지 탭(주간 · 전체). */
	void ShowPageForCapture(int32 Index);

	/** 자동 촬영용 — 조종사 탭에서 조종사·헬멧·옷(None = DT_Pilot 기본값)·시점을 바꿉니다.
	 *  bCommit = false 면 세이브에 쓰지 않습니다 (메모리의 프로필만 바뀜). */
	void ShowPilotForCapture(FName PilotId, FName HelmetId, FName SuitId, bool bCloseUp, float Yaw, bool bCommit);

	/** 멀티 페이지로 (경기 결과의 "로비로"). 방이 있으면 방 로비로 돌아갑니다. */
	void OpenLobby();

	/** 개인 모드 → 시나리오 탭으로 (시나리오 결과의 "시나리오로", D-42). */
	void OpenScenario();

	/** 개인 모드 → 챌린지 탭으로 (챌린지 결과의 "순위표", D-74). */
	void OpenChallenge();

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual FReply NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;

private:
	// ── 트리 구성 ──
	void BuildTree();
	UWidget* BuildNav();
	UWidget* BuildPilotCard();
	UWidget* BuildPlayPage();
	UWidget* BuildPilotPage();
	UWidget* BuildEnvPage();
	/** 개인 모드 (D-74) — 시나리오 | 챌린지 탭. */
	UWidget* BuildSoloPage();
	UWidget* BuildProfileTab();
	UWidget* BuildPilotSelectTab();
	/** 조종사 탭이 보이면 스튜디오를 켜고 지금 고른 조종사·장비를 세웁니다. */
	void SyncPilotStudio();
	UWidget* BuildAircraftTab();
	UWidget* BuildLoadoutTab();
	/** 부대 탭 (D-35) — 소속 부대 · 엠블럼 조합 · 결성 · 시안 부대 가입. */
	UWidget* BuildSquadronTab();
	/** 엠블럼 그림 (Refresh 가 Get() 의 코드가 바뀔 때만 다시 칠함). */
	UImage* MakeEmblemImage(TFunction<FFPGEmblem()> Get, float SizePx);
	/** Refresh 때 Visible() 로 보이기/접기. 감싼 위젯을 그대로 돌려줍니다. */
	UWidget* ShowIf(UWidget* W, TFunction<bool()> Visible);
	class UEditableTextBox* MakeInputBox(const FText& Hint, float FontPx);
	UFPGSquadronSubsystem* Squadrons() const;
	UWidget* BuildGraphicsTab();
	UWidget* BuildSoundTab();
	UWidget* BuildControlsTab();
	UWidget* BuildPracticeModal();

	/** 출격. bAskPractice 면 첫 출격에 "조작 연습" 여부를 먼저 묻습니다 (docs/09 §9.7). */
	void Launch(bool bAskPractice);

	// ── 부품 ──
	enum class EButtonKind : uint8 { Normal, Primary };
	UFPGMenuButton* MakeButton(UWidget* Content, TFunction<void()> OnClick,
		TFunction<bool()> IsSelected = nullptr, TFunction<bool()> IsEnabled = nullptr,
		EButtonKind Kind = EButtonKind::Normal, const FMargin& ContentPadding = FMargin(18.f, 12.f));
	UTextBlock* MakeDynText(TFunction<FText()> Getter, const struct FSlateFontInfo& Font, const FLinearColor& Color);
	UProgressBar* MakeDynBar(TFunction<float()> Getter, const FLinearColor& Fill, float Height);
	UWidget* MakeTabs(const TArray<FText>& Labels, int32* Index);
	/** 라벨 · ‹ 값 › · (선택) 막대 · (선택) 설명 — 모든 설정 줄의 공통 형태. */
	UWidget* MakeStepperRow(const FText& Label, TFunction<FText()> Value, TFunction<void(int32)> OnStep,
		TFunction<float()> Bar = nullptr, TFunction<FText()> Note = nullptr);
	UWidget* MakeHeader(const FText& Title, const FText& Sub);
	UWidget* MakeSectionLabel(const FText& Label);

	UFUNCTION()
	void HandleCallsignCommitted(const FText& Text, ETextCommit::Type Method);

	// ── 상태 ──
	void Refresh();
	/** 프로필 저장 + 런타임 적용 + 화면 갱신. 값을 바꾸는 모든 버튼이 마지막에 부릅니다. */
	void Commit();
	void GoBack();

	UFPGProfileSubsystem* Profiles() const;
	const UFPGDataRegistry* Registry() const;

	/** 지금 빌드에서 실제로 시작할 수 있는 모드인가 (나머지는 "준비 중"·"멀티 M3"). */
	static bool IsModePlayable(FName ModeId);
	static bool IsBattleMode(FName ModeId);

	TArray<FName> ModeIds;
	TArray<FName> MapIds;
	TArray<FString> MapLabels;
	TArray<FLinearColor> MapColors;
	TArray<FName> HangarAircraft;
	TArray<FName> ModuleIds;
	TArray<FName> PilotIds;
	TArray<FName> HelmetIds;
	TArray<FName> SuitIds;
	TArray<FIntPoint> Resolutions;

	EPage Page = EPage::Play;
	int32 PilotTab = 1;
	/** 개인 모드 탭: 0 시나리오 · 1 챌린지. */
	int32 SoloTab = 0;
	int32 EnvTab = 0;
	/** 기체 탭에서 들여다보는 기체 (탑승 전 미리보기). */
	FName InspectAircraft;
	/** 조종사 탭에서 들여다보는 조종사 — 헬멧·옷은 이 조종사에게 입힙니다. */
	FName InspectPilot;
	/** 스튜디오에 마지막으로 세운 상태 (같으면 다시 입히지 않음). */
	FString StudioShown;
	/** 탭 순서: 프로필 · 조종사 · 기체 · 로드아웃 · 부대. */
	static constexpr int32 PilotTabIndex = 1;
	static constexpr int32 SquadronTabIndex = 4;

	/** 부대 탭 — 만들고 있는 엠블럼 · 안내 문구 · 탈퇴 확인 대기. */
	FFPGEmblem DraftEmblem;
	FText SquadronMsg;
	bool bConfirmLeave = false;

	struct FDynText { UTextBlock* Widget = nullptr; TFunction<FText()> Get; };
	struct FDynBar { UProgressBar* Widget = nullptr; TFunction<float()> Get; };
	struct FSelectable
	{
		UFPGMenuButton* Button = nullptr;
		TFunction<bool()> IsSelected;
		TFunction<bool()> IsEnabled;
		EButtonKind Kind = EButtonKind::Normal;
		int8 LastState = -1;
	};
	TArray<FDynText> DynTexts;
	TArray<FDynBar> DynBars;
	TArray<FSelectable> Selectables;
	struct FDynVis { UWidget* Widget = nullptr; TFunction<bool()> Visible; };
	struct FDynEmblem { UImage* Widget = nullptr; TFunction<FFPGEmblem()> Get; FString Last; float Size = 128.f; };
	TArray<FDynVis> DynVis;
	TArray<FDynEmblem> DynEmblems;

	UPROPERTY(Transient) TObjectPtr<UWidgetSwitcher> PageSwitcher;
	UPROPERTY(Transient) TObjectPtr<UWidgetSwitcher> PilotSwitcher;
	UPROPERTY(Transient) TObjectPtr<UWidgetSwitcher> EnvSwitcher;
	UPROPERTY(Transient) TObjectPtr<UEditableTextBox> CallsignBox;
	UPROPERTY(Transient) TObjectPtr<UEditableTextBox> SquadronNameBox;
	UPROPERTY(Transient) TObjectPtr<UEditableTextBox> SquadronTagBox;
	UPROPERTY(Transient) TObjectPtr<UWidget> PracticeModal;
	UPROPERTY(Transient) TObjectPtr<UFPGLobbyWidget> Lobby;
	UPROPERTY(Transient) TObjectPtr<UFPGScenarioMenuWidget> ScenarioPage;
	UPROPERTY(Transient) TObjectPtr<UFPGChallengeMenuWidget> ChallengePage;
	UPROPERTY(Transient) TObjectPtr<UWidgetSwitcher> SoloSwitcher;
	UPROPERTY(Transient) TObjectPtr<UFPGPilotPreview> PilotPreview;
};
