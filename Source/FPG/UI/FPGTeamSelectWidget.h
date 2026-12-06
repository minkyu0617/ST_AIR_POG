// FPG — 팀전 출격 준비 화면 = 전투기 선택 화면 (D-37 → D-40 개편).
//
// 화면 전체를 덮는 "챔피언 선택"형 배치 (AOS 장르의 흔한 구성 — 아트·문구는 이 게임 것만 씁니다):
//   위 가운데   — "전투기를 선택하세요!" · 남은 초
//   왼쪽        — 우리 팀 5자리: 원형 초상(고른 기체 / 역할 아이콘) · 역할(DT_TeamRole) · 이름 · 확정 표시
//   오른쪽      — 상대 팀 5자리 (확정 전까지 고른 기체를 숨김 — 카운터 픽 방지)
//   가운데      — 역할 아이콘 줄 · 검색 · 전투기 초상 격자 (아이템 칸을 누르면 아이템 격자로 바뀜) · 역할 설명
//   아래 가운데 — 조종사 3D 미리보기 · 조종사 고르기 · 고른 기체 요약 · 최초 아이템 칸 · [확정]
//
// 상태는 UFPGRoomSubsystem(Selecting) 에 있고, 이 화면은 요청(RequestSetPick·RequestConfirmPick)만 보냅니다 (P3).
// 로비(UFPGLobbyWidget)가 방이 Selecting 일 때 뷰포트 위에 띄웁니다 — 홈 메뉴의 왼쪽 탐색 줄까지 덮습니다.
// 역할은 자리 순서로 정해집니다 (자리 k → DT_TeamRole k 번째 행). 역할 능력은 아직 게임 규칙에 반영 전 (D-40).

#pragma once

#include "CoreMinimal.h"
#include "UI/FPGUiKit.h"
#include "FPGTeamSelectWidget.generated.h"

class UFPGPilotPreview;
class UFPGRoomSubsystem;
class UImage;
class UWidgetSwitcher;
struct FFPGRoomPlayer;

UCLASS()
class FPG_API UFPGTeamSelectWidget : public UFPGScreenWidget
{
	GENERATED_BODY()

public:
	/** 로비가 Selecting 일 때만 true — 미리보기 스튜디오를 켜고 끕니다. */
	void SetActive(bool bInActive);
	/** 자동 촬영용 — 아이템 칸 하나를 바꾸는 격자를 엽니다 (-1 = 닫기). */
	void DemoItemPicker(int32 ItemSlot) { ItemSlotEditing = ItemSlot; }

protected:
	virtual void BuildTree() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual void NativeDestruct() override;

private:
	UWidget* BuildHeader();
	UWidget* BuildTeamColumn(bool bMine);
	UWidget* BuildSlot(bool bMine, int32 k);
	UWidget* BuildCenter();
	UWidget* BuildAircraftGrid();
	UWidget* BuildItemGrid();
	UWidget* BuildRoleCard();
	UWidget* BuildBottomBar();

	UFPGRoomSubsystem* Room() const;
	const FFPGRoomPlayer* Me() const;
	/** 팀의 k 번째 참가자 (방 목록 순서). */
	const FFPGRoomPlayer* NthOfTeam(int32 Team, int32 k) const;
	/** 팀 안 자리 번호 (= 역할 순서). */
	int32 SlotOf(const FFPGRoomPlayer& P) const;
	FName RoleOf(const FFPGRoomPlayer* P) const;
	int32 MyTeam() const;
	bool CanEdit() const;
	void PickItemInto(int32 ItemSlot, FName ItemId);
	void StepPilot(int32 Dir);
	void SyncStudio();

	/** 자리 원형 초상에 쓸 브러시 — 렌더 타깃(기체 초상)을 원 모양으로. */
	FSlateBrush CircleBrush(UObject* Texture, float Size, const FLinearColor& Outline, float OutlineWidth) const;

	UFUNCTION() void OnSearchChanged(const FText& Text);

	TArray<FName> PilotIds;
	TArray<FName> AircraftIds;
	TArray<FName> ItemIds;
	int32 ItemCount = 2;
	bool bActive = false;
	FString StudioShown;
	FString SearchText;
	/** 역할 설명 칸에 보이는 역할 — 처음엔 내 역할, 역할 아이콘을 누르면 그 역할. */
	FName InfoRole;
	/** -1 = 전투기 격자, 0 이상 = 그 번호의 아이템 칸을 바꾸는 중 (아이템 격자). */
	int32 ItemSlotEditing = -1;

	/** 매 틱 다시 그리는 것들 (초상 그림·보이기·투명도). */
	TArray<TFunction<void()>> Updaters;
	/** 검색으로 숨길 전투기 타일. */
	TArray<TPair<FName, TObjectPtr<UWidget>>> AircraftTiles;

	UPROPERTY(Transient) TObjectPtr<UFPGPilotPreview> Preview;
	UPROPERTY(Transient) TObjectPtr<UWidgetSwitcher> CenterSwitch;
	UPROPERTY(Transient) TObjectPtr<UImage> HeroImage;
	FName HeroShown;
};
