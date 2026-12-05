#include "UI/FPGPilotPreview.h"

#include "Pilots/FPGPilotStudio.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Image.h"
#include "Engine/TextureRenderTarget2D.h"

namespace
{
	/** 드래그 1 px 당 회전 (도). */
	constexpr float YawPerPixel = 0.45f;
}

TSharedRef<SWidget> UFPGPilotPreview::RebuildWidget()
{
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		Image = WidgetTree->ConstructWidget<UImage>();
		// 그림이 마우스를 받아 이 위젯으로 올려 보냅니다 (드래그 회전).
		Image->SetVisibility(ESlateVisibility::Visible);
		WidgetTree->RootWidget = Image;
		SetVisibility(ESlateVisibility::Visible);
		SetStudio(Studio.Get());
	}
	return Super::RebuildWidget();
}

void UFPGPilotPreview::SetStudio(AFPGPilotStudio* InStudio)
{
	Studio = InStudio;
	if (Image && InStudio && InStudio->GetRenderTarget())
	{
		Image->SetBrushResourceObject(InStudio->GetRenderTarget());
		Image->SetDesiredSizeOverride(FVector2D(AFPGPilotStudio::TargetWidth, AFPGPilotStudio::TargetHeight) * 0.5);
	}
}

FReply UFPGPilotPreview::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		return FReply::Handled().CaptureMouse(TakeWidget());
	}
	return Super::NativeOnMouseButtonDown(InGeometry, InMouseEvent);
}

FReply UFPGPilotPreview::NativeOnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (HasMouseCapture()) { return FReply::Handled().ReleaseMouseCapture(); }
	return Super::NativeOnMouseButtonUp(InGeometry, InMouseEvent);
}

FReply UFPGPilotPreview::NativeOnMouseMove(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (HasMouseCapture() && Studio.IsValid())
	{
		Studio->AddYaw(InMouseEvent.GetCursorDelta().X * YawPerPixel);
		return FReply::Handled();
	}
	return Super::NativeOnMouseMove(InGeometry, InMouseEvent);
}

FReply UFPGPilotPreview::NativeOnMouseWheel(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (Studio.IsValid())
	{
		Studio->SetCloseUp(InMouseEvent.GetWheelDelta() > 0.f);
		if (OnViewChanged) { OnViewChanged(); }
		return FReply::Handled();
	}
	return Super::NativeOnMouseWheel(InGeometry, InMouseEvent);
}
