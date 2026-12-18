// FPG — 전체 지도 (M, D-50). 배틀그라운드처럼 M 으로 열고 닫습니다.
//
// docs/05 §5.4 · docs/09 §9.5 · docs/03 C-4 의 사양을 따르되 키만 Tab 홀드 → M 토글로 바꿨습니다 (D-50).
//   - 미니맵과 같은 레이더 표식(UFPGHudWidget::GetMinimapMarks)을 맵 전체 크기로 다시 그립니다.
//     팀전 = 아군 · 우리 팀 레이더에 잡힌 적 · 거점 / 시나리오 = 아군 · 적 · 거점 · 다음 링.
//   - 맵 데이터(AFPGMapBlockout)의 공역 경계 · 경로 · POI(고도 포함) · 랜드마크를 깔고,
//     팀전 역할이 있으면 아군 탐지 반경(팀 레이더 범위)을 원으로 보여 줍니다.
//   - 지명 데이터가 있는 맵은 네이버·구글 지도 같은 바탕(도로·강·녹지·건물·지명)을 깝니다 (D-69, World/FPGMapCartography).
//     바탕 그림은 작업 스레드에서 그리고, 확대하면 그 범위를 다시 그려 또렷합니다. 글자는 그 위에 벡터로.
//   - 지도가 열려도 게임은 계속 진행. 지도 바탕이 없는 맵은 화면 중앙 30% 를 옅게 둡니다 (C-4).
//     열린 동안 비행 HUD 는 숨기고 속도·고도·HP·경고를 지도가 대신 보여 줍니다 (겹침 방지, D-69).
//     키보드 비행 조작은 그대로 받고, 왼쪽 클릭(사격)만 지도가 가져갑니다.
//   - 우클릭 = 기본 핑, 우클릭 길게 / G 홀드 = 신호 휠, 휠 = 확대, 왼쪽 드래그 = 이동.
//   - 왼쪽 클릭(끌지 않고) = 추적 비행 (D-72): 지역 → 그 지점으로 · 전투기 표식(아군·적) → 그 기체를 따라 · 내 기체 → 해제.
//     추적 비행 자체는 기체의 UFPGFlightGuideComponent 가 입력 플래그로 합니다 — 지도는 목표만 넘깁니다.
//
// 🔴 P3 — 이 위젯은 보여 주기만 합니다. 신호는 AFPGHUD 를 거쳐 UFPGSignalSubsystem::RequestSignal(검증)로 갑니다.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Gameplay/FPGSignals.h"
#include "Styling/SlateBrush.h"
#include "World/FPGMapBlockout.h"
#include "FPGFullMapWidget.generated.h"

class UFPGHudWidget;
class UTexture2D;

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
	/** 개발용 촬영 — 배율(맞춤 = 1)과 가운데(월드 cm). */
	void DebugSetView(double Zoom, const FVector2D& CenterCm);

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
	FVector2f MapSize = FVector2f(1136.f, 900.f);
	float PixelScale = 1.f;   // 위젯 px → 화면 px
	FVector2f MapCenterPx() const { return MapPos + MapSize * 0.5f; }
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
	/** 지도 위 한 점의 기체 표식 (아군·적, 격추 아님). 없으면 null. */
	const struct FFPGMinimapMark* PickMarkAt(const FVector2f& MapPx) const;
	/** 지도 위 한 점 → 월드 지점 (고도: 가까운 POI 고도 또는 내 고도). OutLabel = POI 이름 · 작전 격자 · "지정 지점" */
	FVector SnapPoint(const FVector2f& MapPx, FString* OutLabel = nullptr) const;

	// ── 추적 비행 (D-72) ──
	/** 왼쪽 클릭 한 번 (끌지 않음) → 추적 비행 목표 */
	void GuideAt(const FVector2f& MapPx);
	void PaintGuide(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const;
	bool bLmbDown = false;

	// ── 피격 시 자동 닫힘 (docs/03 C-4) ──
	float LastHp = -1.f;

	// ── 지도 바탕 (D-69) ──
	struct FCartoJob
	{
		TSharedPtr<const FPGMapCarto::FMapScene> Scene;
		FBox2D RectM = FBox2D(ForceInit);
		int32 W = 0, H = 0;
		bool bOverview = false;
		TArray<FColor> Pixels;
		TAtomic<bool> bDone{ false };
	};
	struct FCartoTile { FSlateBrush Brush; FBox2D RectM = FBox2D(ForceInit); double Mpp = 0.0; };
	TSharedPtr<FCartoJob> CartoJob;
	/** 확대한 부분 그림 두 장을 번갈아 — 새로 그리는 동안 앞 그림을 계속 보여 줍니다 */
	UPROPERTY(Transient) TObjectPtr<UTexture2D> DetailTex[2];
	FCartoTile Detail[2];
	FCartoTile Overview;
	int32 DetailFront = -1;
	TArray<AFPGMapBlockout::FMapLabel> Labels;
	bool HasCarto() const { return Blockout.IsValid() && Blockout->GetCartoScene().IsValid(); }
	/** 지금 보이는 범위 (월드 m) */
	FBox2D ViewRectM() const;
	void TickCarto();
	void StartCartoJob(const FBox2D& RectM, double Mpp, bool bOverview);
	/** 지명 자리 다툼 — 먼저 잡은 쪽이 이깁니다 (표식 → 본부 → 지명 순). 페인트 한 번 동안만. */
	mutable TArray<FBox2f> Taken;
	bool Claim(const FVector2f& Center, const FVector2f& Extent, bool bForce = false) const;
	void PaintCarto(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const;
	void PaintLabels(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const;
	void PaintPois(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const;
	/** 팀 본부 — 팀 색 깃발 핀 + 이름판 */
	void PaintBase(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer, const FVector2f& C, const struct FFPGMinimapMark& Mk, bool bEdge) const;

	// ── 그리기 ──
	void PaintBackground(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const;
	void PaintTerrain(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const;
	/** 작전 격자 이름 — 위쪽 띠 A·B·C, 왼쪽 띠 1·2·3 (D-71) */
	void PaintGridRuler(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const;
	FString SectorName(const FVector& W) const;
	void PaintRadar(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const;
	void PaintMarks(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const;
	void PaintPanels(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const;
};
