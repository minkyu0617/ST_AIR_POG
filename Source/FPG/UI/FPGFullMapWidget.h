// FPG — 전체 지도 (M, D-50). 배틀그라운드처럼 M 으로 열고 닫습니다.
//
// docs/05 §5.4 · docs/09 §9.5 · docs/03 C-4 의 사양을 따르되 키만 Tab 홀드 → M 토글로 바꿨습니다 (D-50).
//   - 미니맵과 같은 레이더 표식(UFPGHudWidget::GetMinimapMarks)을 맵 전체 크기로 다시 그립니다.
//     팀전 = 아군 · 우리 팀 레이더에 잡힌 적 · 거점 / 시나리오 = 아군 · 적 · 거점 · 다음 링.
//   - 맵 데이터(AFPGMapBlockout)의 공역 경계 · 경로 · POI(고도 포함) · 랜드마크를 깔고,
//     팀전 역할이 있으면 아군 탐지 반경(팀 레이더 범위)을 원으로 보여 줍니다.
//   - 지도가 열려도 게임은 계속 진행 — 화면 중앙 30% 는 옅게 두어 전방이 보입니다 (C-4).
//     키보드 비행 조작은 그대로 받고, 왼쪽 클릭(사격)만 지도가 가져갑니다.
//   - 우클릭 = 기본 핑, 우클릭 길게 / G 홀드 = 신호 휠, 휠 = 확대, 왼쪽 드래그 = 이동.
//
// 🔴 P3 — 이 위젯은 보여 주기만 합니다. 신호는 AFPGHUD 를 거쳐 UFPGSignalSubsystem::RequestSignal(검증)로 갑니다.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Gameplay/FPGSignals.h"
#include "FPGFullMapWidget.generated.h"

class UFPGHudWidget;
class AFPGMapBlockout;

UCLASS()
class FPG_API UFPGFullMapWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** 신호를 보내 달라는 요청 (AFPGHUD 가 검증 서브시스템으로 넘김). */
	TFunction<void(EFPGSignal, const FVector&, AActor*)> OnRequestSignal;
	/** 닫아 달라는 요청 (피격 자동 닫힘 등). */
	TFunction<void()> OnRequestClose;

	void SetHud(UFPGHudWidget* InHud) { Hud = InHud; }

	/** G 홀드 — 커서 위치에 신호 휠. */
	void BeginKeyWheel();
	void EndKeyWheel();
	/** 게임패드 D-패드 — 커서 위치에 바로 신호. */
	void QuickSignal(EFPGSignal Kind);

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry,
		const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements,
		int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

	virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnMouseMove(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnMouseWheel(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;

private:
	TWeakObjectPtr<UFPGHudWidget> Hud;
	TWeakObjectPtr<AFPGMapBlockout> Blockout;

	// ── 보기 (월드 cm, 북 = +X 가 화면 위) ──
	FVector2D WorldMin = FVector2D(-200000.0), WorldMax = FVector2D(200000.0);
	FVector2D ViewCenter = FVector2D::ZeroVector;
	double PxPerCm = 0.001;
	double FitPxPerCm = 0.001;
	bool bFitted = false;

	// ── 레이아웃 (위젯 좌표) ──
	FVector2f Size = FVector2f(1920.f, 1080.f);
	FVector2f MapPos = FVector2f::ZeroVector;
	float MapSide = 900.f;
	FVector2f MapCenterPx() const { return MapPos + FVector2f(MapSide * 0.5f, MapSide * 0.5f); }
	bool InMap(const FVector2f& P) const;
	void Layout(const FVector2f& InSize);
	void FitView();
	void ClampView();

	FVector2f ToMap(const FVector& World) const;
	FVector ToWorld(const FVector2f& MapPx) const;

	// ── 입력 ──
	FVector2f Mouse = FVector2f::ZeroVector;
	bool bDragging = false;
	FVector2f DragStartMouse = FVector2f::ZeroVector;
	FVector2D DragStartCenter = FVector2D::ZeroVector;
	bool bRmbDown = false;
	float RmbDownAt = 0.f;
	bool bWheelOpen = false;
	bool bWheelFromKey = false;
	FVector2f WheelCenter = FVector2f::ZeroVector;
	float Time = 0.f;

	/** 지도 위 한 점 → 신호 (가까운 기체 표식이 있으면 그 기체에 붙임, 고도는 POI 스냅 또는 내 고도). */
	void SendAt(EFPGSignal Kind, const FVector2f& MapPx);
	AActor* PickActorAt(const FVector2f& MapPx) const;

	// ── 피격 시 자동 닫힘 (docs/03 C-4) ──
	float LastHp = -1.f;

	// ── 그리기 ──
	void PaintBackground(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const;
	void PaintTerrain(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const;
	void PaintRadar(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const;
	void PaintMarks(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const;
	void PaintPanels(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const;
};
