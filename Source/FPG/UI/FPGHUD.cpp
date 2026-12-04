#include "UI/FPGHUD.h"

#include "Blueprint/UserWidget.h"
#include "GameFramework/PlayerController.h"
#include "UI/FPGHudWidget.h"
#include "Core/Services/FPGProfileSubsystem.h"
#include "Modes/FPGFrontEndGameMode.h"
#include "Items/FPGItemPhotoBooth.h"
#include "Items/FPGItemVisuals.h"

#include "CanvasItem.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Texture.h"

AFPGHUD::AFPGHUD()
{
	// 실제 HUD 가 생겼으므로 계측 오버레이는 필요할 때만 켭니다.
	bVisible = false;
}

void AFPGHUD::BeginPlay()
{
	Super::BeginPlay();

	APlayerController* PC = GetOwningPlayerController();
	if (!PC || !PC->IsLocalController()) { return; }

	HudWidget = CreateWidget<UFPGHudWidget>(PC, UFPGHudWidget::StaticClass(), TEXT("FPGHud"));
	if (HudWidget)
	{
		// 입력을 가로채지 않도록 — 비행 조작은 전부 PlayerController 가 받습니다.
		HudWidget->SetVisibility(ESlateVisibility::HitTestInvisible);
		HudWidget->AddToViewport(0);

		// 홈 화면 환경 설정 → 조작 → 미니맵 방향 (docs/05 §5.3)
		if (const UFPGProfileSubsystem* Profiles = UFPGProfileSubsystem::Get(this))
		{
			HudWidget->SetMinimapNorthUp(Profiles->GetProfile()->Settings.bMinimapNorthUp);
		}
	}
}

void AFPGHUD::FPGHome()
{
	AFPGFrontEndGameMode::OpenHome(this);
}

void AFPGHUD::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (HudWidget)
	{
		HudWidget->RemoveFromParent();
		HudWidget = nullptr;
	}
	Super::EndPlay(EndPlayReason);
}

void AFPGHUD::FPGToggleHud()
{
	if (!HudWidget) { return; }
	HudWidget->SetVisibility(HudWidget->IsVisible() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
}

void AFPGHUD::FPGToggleSafeZone()
{
	if (HudWidget) { HudWidget->SetShowSafeZone(!HudWidget->IsShowingSafeZone()); }
}

void AFPGHUD::FPGToggleNorthUp()
{
	if (HudWidget) { HudWidget->SetMinimapNorthUp(!HudWidget->IsMinimapNorthUp()); }
}

void AFPGHUD::FPGDemoItems()
{
	AFPGItemPhotoBooth* Booth = AFPGItemPhotoBooth::Get(GetWorld());
	if (!HudWidget || !Booth) { return; }

	auto Make = [Booth](FName Id, int32 Count, float CdRatio = 0.f, float CdSeconds = 0.f)
	{
		FFPGHudSlotView V;
		V.bEmpty = false;
		V.Name = FPGItemVisuals::GetDisplayName(Id);
		V.Count = Count;
		V.CooldownRatio = CdRatio;
		V.CooldownSeconds = CdSeconds;
		V.Icon = Booth->GetThumbnail(Id);
		V.GradeColor = Booth->GetGradeColor(Id);
		return V;
	};

	// 탄수는 DT_Item 의 Ammo 와 같은 값으로 둡니다 (표시 예시일 뿐 판정에 쓰이지 않음).
	TArray<FFPGHudSlotView> Demo;
	Demo.Add(Make(TEXT("ITEM_VULCAN"), -1));
	Demo.Add(Make(TEXT("ITEM_GUIDED_MISSILE"), 3));
	Demo.Add(Make(TEXT("ITEM_ROCKET_POD"), 2, 0.47f, 1.4f));
	Demo.Add(FFPGHudSlotView());
	HudWidget->SetDemoSlots(true);
	HudWidget->SetItemSlots(Demo, 1);
}

void AFPGHUD::FPGShowThumbs()
{
	bShowThumbs = !bShowThumbs;
	if (bShowThumbs)
	{
		if (AFPGItemPhotoBooth* Booth = AFPGItemPhotoBooth::Get(GetWorld()))
		{
			for (const FName Id : FPGItemVisuals::AllVisualIds()) { Booth->GetThumbnail(Id); }
		}
	}
}

void AFPGHUD::DrawHUD()
{
	Super::DrawHUD();
	if (!bShowThumbs || !Canvas) { return; }

	AFPGItemPhotoBooth* Booth = AFPGItemPhotoBooth::Get(GetWorld());
	if (!Booth) { return; }

	// 6열 격자 — 화면 중앙에 크게. 개발용이라 중앙 60% 규칙과 무관합니다.
	const TArray<FName>& Ids = FPGItemVisuals::AllVisualIds();
	constexpr int32 Cols = 6;
	const float Scale = Canvas->ClipY / 1080.f;
	const float W = 260.f * Scale, H = W * 0.7f, Gap = 14.f * Scale, Label = 30.f * Scale;
	const int32 Rows = (Ids.Num() + Cols - 1) / Cols;
	const float X0 = (Canvas->ClipX - (Cols * W + (Cols - 1) * Gap)) * 0.5f;
	const float Y0 = (Canvas->ClipY - (Rows * (H + Label) + (Rows - 1) * Gap)) * 0.5f;

	FCanvasTileItem Bg(FVector2D(X0 - 24 * Scale, Y0 - 24 * Scale),
		FVector2D(Cols * W + (Cols - 1) * Gap + 48 * Scale, Rows * (H + Label) + (Rows - 1) * Gap + 48 * Scale),
		FPGItemVisuals::Hex(TEXT("0B1A2C")));
	Bg.BlendMode = SE_BLEND_Translucent;
	Canvas->DrawItem(Bg);

	for (int32 i = 0; i < Ids.Num(); ++i)
	{
		const float X = X0 + (i % Cols) * (W + Gap);
		const float Y = Y0 + (i / Cols) * (H + Label + Gap);
		if (UTexture* Tex = Booth->GetThumbnail(Ids[i]))
		{
			FCanvasTileItem Tile(FVector2D(X, Y), Tex->GetResource(), FVector2D(W, H), FLinearColor::White);
			Tile.BlendMode = SE_BLEND_Opaque;
			Canvas->DrawItem(Tile);
		}
		FCanvasTileItem Bar(FVector2D(X, Y + H - 5 * Scale), FVector2D(W, 5 * Scale), Booth->GetGradeColor(Ids[i]));
		Canvas->DrawItem(Bar);

		// 캔버스 기본 폰트에 한글 글리프가 없어 ID 로 표시합니다.
		FCanvasTextItem Text(FVector2D(X + 4, Y + H + 4 * Scale),
			FText::FromString(Ids[i].ToString().Replace(TEXT("ITEM_"), TEXT(""))), GEngine->GetMediumFont(), FLinearColor::White);
		Text.Scale = FVector2D(Scale * 1.2f);
		Canvas->DrawItem(Text);
	}
}
