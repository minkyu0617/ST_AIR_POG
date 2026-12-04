// FPG — 첫 플레이 안내 (FTUE, docs/09 §9.7).
//
// 별도 튜토리얼 스테이지 없이 **첫 출격에 내장**합니다. 프로필 bTutorialDone 이 false 면
// 카운트다운이 끝나는 순간(UFPGMatchFlowSubsystem::OnPlaying) AFPGHUD 가 띄웁니다.
//
// 단계마다 실제로 해 봐야 넘어갑니다 — 기체의 입력 플래그(GetLastInputFlags)를 봅니다.
//   1 가속(W) · 2 롤(A/D) · 3 벡터 기동(Space+방향) · 4 부스트(Ctrl) · 5 사격(LMB)
//   6 아이템 변경(Q) · 7 코인·무기점 안내(전투) · 8 완료
// 문서의 링 게이트·표적 드론·POI·지도 단계는 해당 기능이 생기면(M1~M2) 단계를 더합니다.
//
// "모든 프롬프트는 스킵 가능" — Enter: 이 단계 넘기기 · Backspace: 튜토리얼 끄기.
// 다시 보기: 일시정지 → 조작법, 또는 홈 → 환경 설정 → 조작.
//
// 🔴 P6 — 화면 중앙 60% 를 비우기 위해 오른쪽 가장자리에 붙입니다.

#pragma once

#include "CoreMinimal.h"
#include "UI/FPGUiKit.h"
#include "FPGTutorialWidget.generated.h"

UCLASS()
class FPG_API UFPGTutorialWidget : public UFPGScreenWidget
{
	GENERATED_BODY()

public:
	/** 전투 모드면 코인·무기점 단계를 넣습니다. BuildTree 전에 정하십시오. */
	bool bBattle = false;

	/** 자동 촬영용 — 해당 단계로 바로 이동. */
	void JumpToStep(int32 Index);

protected:
	virtual void BuildTree() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
	enum class EStep : uint8 { Thrust, Roll, Vector, Boost, Fire, Item, Shop, Done };
	struct FStep { EStep Kind; FText Title; FText Body; FText Keys; float Need; };

	void Advance();
	void Finish(bool bSkipped);
	bool KeyEdge(const FKey& Key, bool& bWasDown) const;

	TArray<FStep> Steps;
	int32 Index = 0;
	float Progress = 0.f;
	float StepTime = 0.f;
	float DoneFor = 0.f;
	bool bFinished = false;
	bool bPrevCycle = false;
	bool bPrevEnter = false;
	bool bPrevBack = false;
};
