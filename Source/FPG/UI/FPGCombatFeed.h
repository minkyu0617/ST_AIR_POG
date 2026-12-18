// FPG — 전투 알림 화면 (D-73). 인게임 HUD 위에 겹쳐 그립니다 (그리기 전용, 입력 없음).
//
//   ① 피해 숫자   — 내가 맞힌 기체 머리 위에 준 피해(0.4초 안의 연타는 합산)가 떠올랐다 사라짐. 격추 타는 빨강.
//                   (조준점의 흰 X · 빨간 X 명중 표시는 UFPGHudWidget::PaintCombat, D-54)
//   ② 내 격추·도움 — 화면 위 가운데 띠 아래에 "격추 ▸ 상대 · 무기" / "도움 ▸ 상대" 한 줄씩 (2.4초)
//   ③ 킬 피드     — 오른쪽 위. 격추한 사람(팀 색) · 도움 · 무기 · 격추된 사람(팀 색). 내가 낀 줄은 금색 테두리, 내가 당한 줄은 빨강.
//   ④ 연속 격추 알림 — 화면 위 가운데 큰 글자. FIRST SPLASH(선제) · DOUBLE · TRIPLE · QUAD SPLASH · ACE(5) · LEGEND(6+).
//                   누가 했든 모두에게 보이고, 내 것은 금색. 규칙은 FPGKillTally.
//   ⑤ 스코어보드  — Tab(패드 B) 누르고 있는 동안. 팀전은 두 팀 나란히(역할 · 이름/조종사/기체 · 처치/격추당함/도움 · 피해 · 골인 · 아군 아이템),
//                   아이템전은 순위표. 콘솔 `FPG.ShowScoreboard 1` 로 고정(자동 촬영).
//
// 🔴 P3 — 값은 경기 기록(UFPGMatchStats)·진행자(AFPGTeamMatchDirector / AFPGMatchDirector)에서 읽기만 합니다.
// 크기는 1080p 기준 px (FPGHudStyle.h 규약). 화면 중앙 60% 는 피해 숫자(맞힌 기체 위)만 지나갑니다 (docs/09 §9.4).

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "FPGCombatFeed.generated.h"

class AActor;
class AFPGTeamMatchDirector;
class AFPGMatchDirector;
class UFPGHudWidget;

UCLASS()
class FPG_API UFPGCombatFeedWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** 인게임 HUD 가 숨으면(결과 화면 · FPGToggleHud) 같이 숨습니다. */
	void SetHudWidget(UFPGHudWidget* InHud) { HudWidget = InHud; }

	/** 스코어보드가 펼쳐져 있는가. */
	bool IsBoardOpen() const { return bBoard; }

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry,
		const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements,
		int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

private:
	/** 경기 기록의 새 사건을 읽어 알림을 만듭니다. */
	void ConsumeEvents(const AActor* Me);
	/** 스코어보드 줄을 다시 모읍니다 (펼쳐져 있을 때만). */
	void BuildBoard(const AActor* Me);
	FLinearColor NameColor(const AActor* Actor, const AActor* Me) const;

	void PaintDamageNumbers(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const;
	void PaintCallout(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const;
	void PaintKillFeed(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const;
	void PaintBoard(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const;

	TWeakObjectPtr<UFPGHudWidget> HudWidget;
	TWeakObjectPtr<AFPGTeamMatchDirector> TeamDirector;
	TWeakObjectPtr<AFPGMatchDirector> FfaDirector;
	float NextLookup = 0.f;
	float Time = 0.f;
	bool bShow = true;
	bool bBoard = false;
	int32 SeenEvents = 0;
	float LastHitSound = -100.f;

	// ③ 킬 피드
	struct FFeedLine
	{
		FString Killer;
		FString Victim;
		FString Weapon;
		FString Assists;          // "JIN · MOK" (없으면 빈 글자)
		FString Badge;            // 연속 격추 짧은 이름 (더블 …)
		FLinearColor KillerColor = FLinearColor::White;
		FLinearColor VictimColor = FLinearColor::White;
		bool bInvolved = false;   // 내가 격추 또는 도움
		bool bMeVictim = false;
		bool bNoKiller = false;   // 추락
		float At = 0.f;
	};
	TArray<FFeedLine> Feed;

	// ② 내 격추·도움 한 줄
	struct FBanner { FString Text; FLinearColor Color = FLinearColor::White; float At = 0.f; bool bKill = false; };
	TArray<FBanner> Banners;

	// ④ 연속 격추 알림 (새 알림이 오면 바로 바뀜)
	struct FCallout { FString Title; FString Sub; FLinearColor Color = FLinearColor::White; float At = -100.f; int32 Tier = 0; bool bMine = false; };
	FCallout Callout;

	// ① 피해 숫자
	struct FDamageNumber
	{
		TWeakObjectPtr<AActor> Target;
		FVector World = FVector::ZeroVector;
		FVector2f Screen = FVector2f::ZeroVector;
		bool bOnScreen = false;
		float Amount = 0.f;
		float At = 0.f;
		float LastAddAt = 0.f;
		bool bLethal = false;
	};
	TArray<FDamageNumber> Numbers;

	// ⑤ 스코어보드
	struct FBoardRow
	{
		FString Name;
		FString Sub;              // "콜사인 · 기체"
		FString Items;            // 아군만 — "유도 미사일 · 플레어"
		FName RoleId;
		bool bRoleKnown = true;
		int32 Team = -1;
		int32 Kills = 0, Deaths = 0, Assists = 0, Captures = 0, Lives = -1;
		float Damage = 0.f;
		FString Badge;
		bool bMe = false;
		bool bAlive = true;
	};
	TArray<FBoardRow> Board;
	bool bBoardTeams = false;
	int32 BoardMyTeam = 0;
	float BoardMaxDamage = 1.f;
	FString BoardTeamName[2];
	FLinearColor BoardTeamColor[2];
	int32 BoardTeamKills[2] = { 0, 0 };
	int32 BoardTeamWins[2] = { 0, 0 };
	FString BoardCenter;      // "3판 · 4선승   2:41"
};
