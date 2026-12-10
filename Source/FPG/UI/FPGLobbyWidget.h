// FPG — 멀티플레이: 방 목록 · 방 로비 · 토스트 (docs/09 §9.2~9.3).
//
// 홈 화면(UFPGMenuWidget)의 네 번째 페이지로 들어갑니다.
//   방 밖 — 방 목록. 온라인 목록·빠른 시작·코드 입장은 M3(Steam 로비)라 비활성, "방 만들기"로 봇 방을 엽니다.
//   방 안 — 맵·모드(방장만, OPEN 일 때만) · 참가자 · 관전석(팀전, 최대 4명, D-58) · 준비 · 게임 시작(전원 준비 후 방장) · 5초 카운트다운.
//
// 상태는 전부 UFPGRoomSubsystem 에 있고, 이 화면은 요청을 보내고 결과를 그리기만 합니다.
// 🔴 P3 — 버튼 비활성은 편의. 거부는 방 서브시스템이 합니다 (docs/08 §8.4).

#pragma once

#include "CoreMinimal.h"
#include "UI/FPGUiKit.h"
#include "FPGLobbyWidget.generated.h"

class UBorder;
class UTextBlock;
class UVerticalBox;
class UWidgetSwitcher;
struct FFPGRoomToast;

UCLASS()
class FPG_API UFPGLobbyWidget : public UFPGScreenWidget
{
	GENERATED_BODY()

public:
	/** 방이 없으면 봇 방을 만듭니다 (자동 촬영·"방 만들기"). */
	void CreateRoom();
	/** 자동 촬영용 — 방장이 맵을 바꿔 토스트를 띄웁니다. */
	void DemoChangeMap();
	/** 자동 촬영용 — 떠 있는 토스트를 바로 지웁니다 (출격 준비 화면을 가리지 않게). */
	void ClearToasts() { Toasts.Reset(); RebuildToasts(); }
	/** 팀전 전투기 선택 화면 (자동 촬영용). */
	class UFPGTeamSelectWidget* GetTeamSelect() const { return TeamSelect; }

protected:
	virtual void BuildTree() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
	UWidget* BuildBrowser();
	UWidget* BuildRoom();
	UWidget* BuildPlayerRow(int32 SeatIndex);
	/** 관전석 4칸 + 관전하기/선수로 참가 + (방장) 가짜 관전자 ＋/－ (D-58). */
	UWidget* BuildSpectatorRow();
	/** 관전자의 출격 준비 대기 화면 (D-58). */
	UWidget* BuildSpectatorWait();

	void HandleToast(const FFPGRoomToast& Toast);
	void HandleStartMatch();
	void RebuildToasts();
	void UpdateRows();

	class UFPGRoomSubsystem* Room() const;
	bool CanEditSettings() const;
	void StepMap(int32 Dir);

	TArray<FName> MapIds;
	TArray<FString> MapLabels;
	TArray<FLinearColor> MapColors;

	struct FRowWidgets
	{
		TObjectPtr<UWidget> Root = nullptr;
		TObjectPtr<UTextBlock> Status = nullptr;
		TObjectPtr<UTextBlock> Team = nullptr;
	};
	TArray<FRowWidgets> Rows;
	TArray<TObjectPtr<UBorder>> Swatches;
	TArray<TObjectPtr<UBorder>> SpectatorSeats;
	UPROPERTY(Transient) TObjectPtr<UWidget> SpectatorRow;

	struct FToastEntry
	{
		FName Type;
		FText Title;
		FText Body;
		FLinearColor Color;
		float TimeLeft = 0.f;
	};
	TArray<FToastEntry> Toasts;

	FDelegateHandle ToastHandle;
	FDelegateHandle StartHandle;

	UPROPERTY(Transient) TObjectPtr<UWidgetSwitcher> StateSwitcher;
	UPROPERTY(Transient) TObjectPtr<UVerticalBox> ToastBox;
	UPROPERTY(Transient) TObjectPtr<class UFPGTeamSelectWidget> TeamSelect;
};
