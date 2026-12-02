#include "Items/FPGItemModel.h"

#include "Items/FPGItemVisuals.h"

#include "Components/TextRenderComponent.h"

AFPGItemModel::AFPGItemModel()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(SceneRoot);
}

void AFPGItemModel::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	Rebuild();
}

void AFPGItemModel::Setup(FName InItemId, float InScale, bool bInLights, float InSpinDegPerSec)
{
	ItemId = InItemId;
	Scale = InScale;
	bLights = bInLights;
	SpinDegPerSec = InSpinDegPerSec;
	Rebuild();
}

void AFPGItemModel::Rebuild()
{
	for (USceneComponent* C : Generated)
	{
		if (C) { C->DestroyComponent(); }
	}
	Generated.Reset();
	Parts.Reset();

	// 회전용 피벗 — 부품은 여기에 붙습니다.
	Pivot = NewObject<USceneComponent>(this, NAME_None, RF_Transient);
	Pivot->CreationMethod = EComponentCreationMethod::UserConstructionScript;
	Pivot->SetupAttachment(SceneRoot);
	Pivot->RegisterComponent();
	AddInstanceComponent(Pivot);
	Generated.Add(Pivot);

	FPGItemVisuals::BuildInto(this, Pivot, ItemId, Scale, bLights, Parts, &Generated);

	SetActorTickEnabled(SpinDegPerSec != 0.f);
}

void AFPGItemModel::SetLabel(const FString& Text)
{
	UTextRenderComponent* Label = NewObject<UTextRenderComponent>(this, NAME_None, RF_Transient);
	Label->SetupAttachment(SceneRoot);
	Label->SetRelativeLocation(FVector(0.0, 60.0, -140.0) * Scale);
	Label->SetRelativeRotation(FRotator(0.0, 90.0, 0.0));
	Label->SetHorizontalAlignment(EHTA_Center);
	Label->SetWorldSize(28.f * Scale);
	Label->SetTextRenderColor(FColor::White);
	Label->SetText(FText::FromString(Text));
	Label->RegisterComponent();
	AddInstanceComponent(Label);
	Generated.Add(Label);
}

void AFPGItemModel::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (Pivot) { Pivot->AddLocalRotation(FRotator(0.f, SpinDegPerSec * DeltaSeconds, 0.f)); }
}
