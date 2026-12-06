// FPG — 팀전 출격 준비 화면 (D-37 → D-40 개편). 방에서 전원이 준비하면 1분 동안 뜹니다.
//
// 배치는 MOBA 챔피언 선택 화면 구성을 따릅니다 (사용자 요청 2026-12-06 — 배치만 참고, 그림·아트는 우리 것):
//
//   ┌ 출격 준비 ────────────── 0:47 ─────────────── 5 : 5 · 7판 4선승 ┐
//   │ 우리 팀 5칸      │ 역할 5개 (선택)                  │ 상대 팀 5칸 │
//   │ (역할 색 띠 ·    │ 고른 역할 설명                   │ (확정 전엔  │
//   │  전투기 초상 ·   │ 전투기 초상 격자                 │  숨김)      │
//   │  이름 · 고른 것) │                                  │ 조종사 3D   │
//   │                  │ [아이템 2칸] [조종사 8명] [출격 확정] │             │
//   └──────────────────────────────────────────────────────────────────┘
//
// 상태는 UFPGRoomSubsystem(Selecting) 에 있고, 이 화면은 요청(RequestSetRole·RequestSetPick·RequestConfirmPick)만 보냅니다 (P3).
// 고른 것은 경기 내내 바꿀 수 없고, 아이템만 판 사이 대기(15초)에 바꿀 수 있습니다.

#pragma once

#include "CoreMinimal.h"
#include "UI/FPGUiKit.h"
#include "FPGTeamSelectWidget.generated.h"

class UFPGPilotPreview;
class UFPGRoomSubsystem;
class UImage;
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
	UWidget* BuildTeamColumn(bool bMine);
	UWidget* BuildCenter();
	UWidget* BuildBottomBar();
	UWidget* BuildRoleRow();
	/** 팀(내 팀이면 true)의 k 번째 참가자. */
	const FFPGRoomPlayer* NthOf(bool bMine, int32 k) const;
	UFPGRoomSubsystem* Room() const;
	const FFPGRoomPlayer* Me() const;
	bool CanEdit() const;
	/** 팀원이 이미 가져서 바꿀 수 없는 역할인가 (사람 · 확정한 봇). */
	bool IsRoleLocked(FName RoleId) const;
	void ToggleItem(FName ItemId);
	void SyncStudio();
	/** 사진 부스 초상(전투기·아이템)을 붙인 그림. Getter 가 돌려주는 ID 가 바뀌면 다시 붙입니다. */
	UImage* MakeThumb(TFunction<FName()> Getter, float W, float H);
	void RefreshThumbs();

	TArray<FName> PilotIds;
	TArray<FName> AircraftIds;
	TArray<FName> ItemIds;
	TArray<FName> RoleIds;
	int32 ItemCount = 2;
	bool bActive = false;
	FString StudioShown;
	/** 아이템 칸을 누르면 "바꿀 자리"로 표시하고, 다음에 누르는 아이템이 그 자리에 들어갑니다. */
	FName PendingRemove;

	struct FThumb { TObjectPtr<UImage> Image = nullptr; TFunction<FName()> Get; FName Shown; };
	TArray<FThumb> Thumbs;
	/** 매 틱 부르는 작은 갱신 (역할 색 띠·내 칸 테두리 등). */
	TArray<TFunction<void()>> TickHooks;

	UPROPERTY(Transient) TObjectPtr<UFPGPilotPreview> Preview;
};
