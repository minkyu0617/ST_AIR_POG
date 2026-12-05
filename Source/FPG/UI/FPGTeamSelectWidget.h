// FPG — 팀전 출격 준비 화면 (D-36). 방에서 전원이 준비하면 1분 동안 뜹니다.
//
//   왼쪽 레드 · 오른쪽 블루 참가자 (조종사·전투기·확정 여부)
//   가운데 조종사 3D 미리보기(홈 조종사 탭과 같은 AFPGPilotStudio) · 조종사 8명 · 전투기 · 최초 아이템 2개 · [확정]
//
// 상태는 UFPGRoomSubsystem(Selecting) 에 있고, 이 화면은 요청(RequestSetPick·RequestConfirmPick)만 보냅니다 (P3).
// 고른 것은 경기 내내 바꿀 수 없고, 아이템만 판 사이 대기(15초)에 바꿀 수 있습니다.

#pragma once

#include "CoreMinimal.h"
#include "UI/FPGUiKit.h"
#include "FPGTeamSelectWidget.generated.h"

class UFPGPilotPreview;
class UFPGRoomSubsystem;
class UVerticalBox;
struct FFPGRoomPlayer;

UCLASS()
class FPG_API UFPGTeamSelectWidget : public UFPGScreenWidget
{
	GENERATED_BODY()

public:
	/** 로비가 Selecting 일 때만 true — 미리보기 스튜디오를 켜고 끕니다. */
	void SetActive(bool bInActive);

protected:
	virtual void BuildTree() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual void NativeDestruct() override;

private:
	UWidget* BuildRoster(int32 Team);
	UWidget* BuildPickers();
	UFPGRoomSubsystem* Room() const;
	const FFPGRoomPlayer* Me() const;
	bool CanEdit() const;
	void ToggleItem(FName ItemId);
	void SyncStudio();

	TArray<FName> PilotIds;
	TArray<FName> AircraftIds;
	TArray<FName> ItemIds;
	int32 ItemCount = 2;
	bool bActive = false;
	FString StudioShown;
	/** 고른 아이템을 한 번 누르면 "바꿀 자리"로 표시하고, 다음에 누르는 아이템이 그 자리에 들어갑니다. */
	FName PendingRemove;

	UPROPERTY(Transient) TObjectPtr<UFPGPilotPreview> Preview;
};
