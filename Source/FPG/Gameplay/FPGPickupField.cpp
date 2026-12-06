#include "Gameplay/FPGPickupField.h"
#include "Core/FPGActorIterator.h"

#include "Gameplay/FPGItemRules.h"
#include "Gameplay/FPGCombatActors.h"
#include "Gameplay/FPGCoinFeedback.h"
#include "Gameplay/FPGLoadoutComponent.h"
#include "Gameplay/FPGMatchStats.h"
#include "Combat/FPGHealthComponent.h"
#include "Core/Services/FPGDataRegistry.h"
#include "Flight/FPGAircraftPawn.h"
#include "Flight/FlightMovementComponent.h"
#include "Items/FPGItemModel.h"
#include "Items/FPGItemVisuals.h"
#include "World/FPGMapBlockout.h"
#include "Core/Visual/FPGMaterials.h"
#include "Core/Visual/FPGMeshBuilder.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"

namespace
{
	constexpr double M = 100.0;

	const TCHAR* GradeLabel(EItemGrade G)
	{
		switch (G)
		{
		case EItemGrade::Rare: return TEXT("고급");
		case EItemGrade::Epic: return TEXT("희귀");
		case EItemGrade::Legendary: return TEXT("전설");
		default: return TEXT("일반");
		}
	}
}

AFPGPickupField::AFPGPickupField()
{
	PrimaryActorTick.bCanEverTick = true;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
}

AFPGPickupField* AFPGPickupField::Get(UWorld* World)
{
	if (!World) { return nullptr; }
	for (TFPGActorIterator<AFPGPickupField> It(World); It; ++It) { return *It; }
	return nullptr;
}

float AFPGPickupField::Now() const { return GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f; }

void AFPGPickupField::Populate(AFPGMapBlockout* Map, bool bRaceMode, int32 Seed)
{
	if (!Map) { return; }
	bRace = bRaceMode;
	Stream.Initialize(Seed);

	CoinValue   = FMath::RoundToInt(FPGItems::Economy(this, TEXT("CREDIT_PER_COIN"), 10.f));
	CoinRadius  = FPGItems::Economy(this, TEXT("COIN_PICKUP_RADIUS_M"), 40.f) * M;
	CoinRespawn = FPGItems::Economy(this, TEXT("COIN_RESPAWN_SEC"), 20.f);
	BoxRadius   = FPGItems::Economy(this, TEXT("BOX_PICKUP_RADIUS_M"), 45.f) * M;
	BoxRespawn  = FPGItems::Economy(this, TEXT("BOX_RESPAWN_SEC"), 15.f);
	const double CoinSpacing = FPGItems::Economy(this, TEXT("COIN_SPACING_M"), 220.f) * M;
	const double BoxSpacing  = FPGItems::Economy(this, TEXT("BOX_SPACING_M"), 1100.f) * M;

	BuildCoinMeshes();

	// 1) 경로를 따라 코인 줄 + 일정 간격 랜덤박스 (레이스 맵)
	TArray<TArray<FVector>> Paths;
	Map->GetRoutePaths(Paths);

	// 2) 경로가 없는 전투 맵 — 공역 안에 고도가 다른 고리 3개
	if (Paths.Num() == 0)
	{
		FVector Center;
		double Radius = 0.0;
		if (!Map->GetBoundary(Center, Radius))
		{
			Center = Map->GetMapCenter();
			Radius = FMath::Min(Map->GetMapHalfExtent().X, Map->GetMapHalfExtent().Y);
		}
		const double Fractions[] = { 0.28, 0.52, 0.76 };
		const double Altitudes[] = { 600.0, 1300.0, 2200.0 };
		for (int32 r = 0; r < 3; ++r)
		{
			TArray<FVector>& Ring = Paths.AddDefaulted_GetRef();
			const int32 N = 64;
			for (int32 i = 0; i <= N; ++i)
			{
				const double A = 2.0 * PI * i / N + r * 0.7;
				// 고도를 완만하게 오르내려 3차원 동선이 되게
				const double Z = (Altitudes[r] + 250.0 * FMath::Sin(A * 3.0)) * M;
				Ring.Add(FVector(Center.X + FMath::Cos(A) * Radius * Fractions[r], Center.Y + FMath::Sin(A) * Radius * Fractions[r], Z));
			}
		}
	}

	for (const TArray<FVector>& Path : Paths)
	{
		AddCoinLine(Path, CoinSpacing, 0.0);
		// 박스 — 같은 경로를 BoxSpacing 간격으로 (첫 박스는 반 간격 뒤)
		double Carry = BoxSpacing * 0.5;
		for (int32 i = 0; i + 1 < Path.Num(); ++i)
		{
			const FVector A = Path[i], B = Path[i + 1];
			const double Len = FVector::Dist(A, B);
			double D = Carry;
			for (; D < Len; D += BoxSpacing) { AddBox(FMath::Lerp(A, B, D / Len) + FVector(0, 0, 3000.0)); }
			Carry = D - Len;
		}
	}

	// 3) POI — 무기점·정비소. 구름 위(L2)로 올라가는 코인 사다리를 깔아 둡니다.
	TArray<AFPGMapBlockout::FPoiInfo> Infos;
	Map->GetPois(Infos);
	const FVector MapCenter = Map->GetMapCenter();
	for (const AFPGMapBlockout::FPoiInfo& Info : Infos)
	{
		if (Info.Type != TEXT("WeaponShop") && Info.Type != TEXT("RepairBay") && Info.Type != TEXT("AircraftStore")) { continue; }
		Pois.Add({ Info.Type, Info.Center, Info.Radius });

		const FVector Dir = (FVector(MapCenter.X, MapCenter.Y, 0) - FVector(Info.Center.X, Info.Center.Y, 0)).GetSafeNormal();
		const FVector Foot = Info.Center + Dir * 4000.0 * M;
		TArray<FVector> Ladder = { FVector(Foot.X, Foot.Y, 1300.0 * M), Info.Center - Dir * 0.0 + FVector(0, 0, -Info.Radius * 0.5) };
		AddCoinLine(Ladder, CoinSpacing * 1.6, 0.0);
	}

	// 4) 기체 랜덤박스 — 경로(또는 고리)를 고르게 나눈 지점에 N개 (07 §7.8)
	const int32 AircraftBoxes = FMath::RoundToInt(FPGItems::Economy(this, TEXT("AIRCRAFT_BOX_COUNT"), 3.f));
	for (int32 i = 0; i < AircraftBoxes && Paths.Num() > 0; ++i)
	{
		const TArray<FVector>& Path = Paths[i % Paths.Num()];
		const int32 Idx = FMath::Clamp(FMath::RoundToInt((i + 0.5f) / AircraftBoxes * (Path.Num() - 1)), 0, Path.Num() - 1);
		AddBox(Path[Idx] + FVector(0, 0, 4500.0), /*bAircraft=*/true);
	}

	UE_LOG(LogTemp, Display, TEXT("FPGPickupField: 코인 %d · 랜덤박스 %d · POI %d (경로 %d)"), Coins.Num(), Boxes.Num(), Pois.Num(), Paths.Num());
}

void AFPGPickupField::AddCoinLine(const TArray<FVector>& Path, double SpacingCm, double Phase)
{
	double Carry = Phase;
	for (int32 i = 0; i + 1 < Path.Num(); ++i)
	{
		const FVector A = Path[i], B = Path[i + 1];
		const double Len = FVector::Dist(A, B);
		if (Len < 1.0) { continue; }
		double D = Carry;
		for (; D < Len; D += SpacingCm) { AddCoin(FMath::Lerp(A, B, D / Len)); }
		Carry = D - Len;
	}
}

void AFPGPickupField::AddCoin(const FVector& At)
{
	FCoin& C = Coins.AddDefaulted_GetRef();
	C.Location = At;
	C.Seed = Stream.FRandRange(0.f, 2.f * PI);
	C.Yaw = Stream.FRandRange(0.f, 360.f);
	const int32 Index = Coins.Num() - 1;
	// 인스턴스 번호를 코인 번호와 맞춥니다.
	for (int32 P = 0; P < CoinParts.Num(); ++P)
	{
		if (!CoinParts[P]) { continue; }
		const int32 Copies = 1;   // 코인 1개 = 인스턴스 1개 (곡면 메시 한 장)
		for (int32 k = 0; k < Copies; ++k) { CoinParts[P]->AddInstance(FTransform::Identity, /*bWorldSpace=*/true); }
	}
	UpdateCoinInstances(Index, C.Yaw, 0.f, true);
}

void AFPGPickupField::AddBox(const FVector& At, bool bAircraft)
{
	FPickupBox& B = Boxes.AddDefaulted_GetRef();
	B.Location = At;
	B.bAircraft = bAircraft;
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	if (AFPGItemModel* Model = GetWorld()->SpawnActor<AFPGItemModel>(At - FVector(0, 0, 400.0), FRotator::ZeroRotator, P))
	{
		// 보급 상자 블록아웃 ×5 — 상자 4 m, 낙하산 12 m
		Model->Setup(bAircraft ? FPGItemVisuals::AircraftCrateId : FPGItemVisuals::PickupCrateId, bAircraft ? 7.f : 5.f, /*bLights=*/true, /*Spin=*/25.f);
		B.Model = Model;
	}
}

void AFPGPickupField::SetCoinVisible(int32 Index, bool bVisible)
{
	if (!Coins.IsValidIndex(Index)) { return; }
	UpdateCoinInstances(Index, Coins[Index].Yaw, 0.f, bVisible);
	for (UInstancedStaticMeshComponent* P : CoinParts) { if (P) { P->MarkRenderStateDirty(); } }
}

bool AFPGPickupField::FindNearestPickup(const FVector& From, double MaxDistCm, bool bBoxesOnly, FVector& OutLocation) const
{
	double Best = MaxDistCm * MaxDistCm;
	bool bFound = false;
	if (!bBoxesOnly)
	{
		for (const FCoin& C : Coins)
		{
			if (C.RespawnAt >= 0.f) { continue; }
			const double D = FVector::DistSquared(C.Location, From);
			if (D < Best) { Best = D; OutLocation = C.Location; bFound = true; }
		}
	}
	for (const FPickupBox& B : Boxes)
	{
		if (B.RespawnAt >= 0.f) { continue; }
		// 박스는 코인보다 가치가 커 거리를 절반으로, 기체 랜덤박스는 1/4 로 칩니다.
		const double D = FVector::DistSquared(B.Location, From) * (B.bAircraft ? 0.0625 : 0.25);
		if (D < Best) { Best = D; OutLocation = B.Location; bFound = true; }
	}
	return bFound;
}

bool AFPGPickupField::GetAnyBox(FVector& Out) const
{
	for (const FPickupBox& B : Boxes) { if (B.RespawnAt < 0.f) { Out = B.Location; return true; } }
	return false;
}

bool AFPGPickupField::FindNearestPoi(FName Type, const FVector& From, FVector& OutCenter, double& OutRadius) const
{
	double Best = TNumericLimits<double>::Max();
	bool bFound = false;
	for (const FPoi& P : Pois)
	{
		if (P.Type != Type) { continue; }
		const double D = FVector::DistSquared(P.Center, From);
		if (D < Best) { Best = D; OutCenter = P.Center; OutRadius = P.Radius; bFound = true; }
	}
	return bFound;
}

int32 AFPGPickupField::GetCheapestPrice() const
{
	const UFPGDataRegistry* Reg = FPGItems::Registry(this);
	int32 Cheapest = TNumericLimits<int32>::Max();
	if (Reg)
	{
		for (const FName& Id : Reg->GetItemIds())
		{
			const FFPGItemRow* Row = Reg->FindItem(Id);
			if (Row && Row->ShopPrice > 0 && Row->Category != EItemCategory::Gun && Row->Category != EItemCategory::Role && FPGItems::IsAllowedInMode(*Row, bRace))
			{
				Cheapest = FMath::Min(Cheapest, Row->ShopPrice);
			}
		}
	}
	return Cheapest == TNumericLimits<int32>::Max() ? 0 : Cheapest;
}

int32 AFPGPickupField::GetRepairCost(const AFPGAircraftPawn* Pawn) const
{
	const UFPGDataRegistry* Reg = FPGItems::Registry(this);
	const FFPGPoiRow* Row = Reg ? Reg->FindPoiByType(TEXT("RepairBay")) : nullptr;
	if (!Row) { return 0; }
	const int32* Visits = RepairVisits.Find(const_cast<AFPGAircraftPawn*>(Pawn));
	return FMath::RoundToInt(Row->BaseRepairCost * FMath::Pow(Row->RepairCostMultiplier, Visits ? *Visits : 0));
}

void AFPGPickupField::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	TickCoinVisuals(DeltaSeconds);
	if (!HasAuthority()) { return; }
	const float T = Now();

	for (int32 i = 0; i < Coins.Num(); ++i)
	{
		if (Coins[i].RespawnAt >= 0.f && T >= Coins[i].RespawnAt) { Coins[i].RespawnAt = -1.f; SetCoinVisible(i, true); }
	}
	for (FPickupBox& B : Boxes)
	{
		if (B.RespawnAt >= 0.f && T >= B.RespawnAt)
		{
			B.RespawnAt = -1.f;
			if (AFPGItemModel* Model = B.Model.Get()) { Model->SetActorHiddenInGame(false); }
		}
	}

	for (TFPGActorIterator<AFPGAircraftPawn> It(GetWorld()); It; ++It)
	{
		AFPGAircraftPawn* P = *It;
		if (!P->GetHealth() || P->GetHealth()->IsDead() || P->IsHidden()) { Docks.Remove(P); continue; }
		TickPickups(P);
		TickDock(P, DeltaSeconds);
	}
}

void AFPGPickupField::TickPickups(AFPGAircraftPawn* Pawn)
{
	UFPGLoadoutComponent* L = Pawn->GetLoadout();
	if (!L) { return; }
	const FVector Loc = Pawn->GetActorLocation();
	const float T = Now();
	UFPGMatchStats* Stats = UFPGMatchStats::Get(this);

	for (int32 i = 0; i < Coins.Num(); ++i)
	{
		FCoin& C = Coins[i];
		if (C.RespawnAt >= 0.f || FVector::DistSquared(C.Location, Loc) > CoinRadius * CoinRadius) { continue; }
		C.RespawnAt = T + CoinRespawn;
		SetCoinVisible(i, false);
		const APlayerController* OwnerPC = Cast<APlayerController>(Pawn->GetController());
		const bool bMine = OwnerPC && OwnerPC->IsLocalController();
		// 획득 — 남이 먹은 건 멀리서 보이게 금빛 섬광 + 퍼지는 고리 (디자인 "코인" 보드 ③).
		// 내가 먹은 건 카메라 바로 앞이라 큰 섬광이 화면 중앙을 덮었습니다 (1차 실기 촬영) → 생략하고 작은 연출만.
		if (!bMine)
		{
			AFPGFx::Flash(GetWorld(), C.Location, 2200.f, FPGItemVisuals::Hex(TEXT("FFD27A")) * 10.f, 0.3f);
			AFPGFx::Burst(GetWorld(), C.Location, 3600.f, FLinearColor(1.f, 0.82f, 0.35f, 0.45f), 0.5f);
		}
		// 액션 — 코인이 돌며 기체로 빨려 들어감
		FActorSpawnParameters FxParams;
		FxParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		if (AFPGCoinFlyFx* Fly = GetWorld()->SpawnActor<AFPGCoinFlyFx>(C.Location, FRotator::ZeroRotator, FxParams)) { Fly->Start(C.Location, Pawn, bMine); }
		// 효과음 — 내 기체가 먹었을 때만 (2D). 연달아 먹으면 반음씩 올라감.
		if (bMine)
		{
			CoinCombo = (T - LastCoinSoundAt <= 1.5f) ? FMath::Min(CoinCombo + 1, FPGCoinFeedback::MaxCombo) : 0;
			LastCoinSoundAt = T;
			FPGCoinFeedback::PlayChime(this, CoinCombo);
		}
		L->AddCredits(CoinValue);
		if (Stats)
		{
			Stats->Record(EFPGMatchEvent::Coin, Pawn, nullptr, NAME_None, CoinValue,
				FString::Printf(TEXT("코인 +%d  (보유 %d)"), CoinValue, L->GetCredits()));
		}
	}

	for (FPickupBox& B : Boxes)
	{
		if (B.RespawnAt >= 0.f) { continue; }
		if (!B.bAircraft && FVector::DistSquared(B.Location, Loc) > BoxRadius * BoxRadius) { continue; }
		if (B.bAircraft)
		{
			if (FVector::DistSquared(B.Location, Loc) > FMath::Square(FPGItems::Economy(this, TEXT("AIRCRAFT_BOX_PICKUP_RADIUS_M"), 60.f) * M)) { continue; }
			B.RespawnAt = T + FPGItems::Economy(this, TEXT("AIRCRAFT_BOX_RESPAWN_SEC"), 45.f);
			if (AFPGItemModel* Model = B.Model.Get()) { Model->SetActorHiddenInGame(true); }
			const FName Offer = RollAircraftBox(Pawn->GetAircraftId());
			if (Offer.IsNone()) { continue; }
			L->OfferAircraft(Offer, FPGItems::Economy(this, TEXT("AIRCRAFT_OFFER_SEC"), 10.f));
			if (Stats)
			{
				Stats->Record(EFPGMatchEvent::AircraftOffer, Pawn, nullptr, Offer, 0.f,
					FString::Printf(TEXT("%s 기체 랜덤박스 ▸ %s 제안"), *UFPGMatchStats::NameOf(Pawn), *Offer.ToString().Replace(TEXT("AIRCRAFT_"), TEXT(""))));
			}
			// 봇·자동 조종: 지금보다 등급이 낮지 않으면 탑승
			const UFPGDataRegistry* Reg = FPGItems::Registry(this);
			const FFPGAircraftRow* Cur = Reg ? Reg->FindAircraft(Pawn->GetAircraftId()) : nullptr;
			const FFPGAircraftRow* New = Reg ? Reg->FindAircraft(Offer) : nullptr;
			if (Pawn->IsAutoPiloted() && Cur && New && TierRank(New->Tier) >= TierRank(Cur->Tier)) { Pawn->AcceptAircraftOffer(); }
			continue;
		}
		B.RespawnAt = T + BoxRespawn;
		if (AFPGItemModel* Model = B.Model.Get()) { Model->SetActorHiddenInGame(true); }

		const UFPGDataRegistry* Reg = FPGItems::Registry(this);
		const FName Id = Reg ? FPGItems::RollBoxItem(*Reg, TEXT("DEFAULT"), bRace, Stream) : NAME_None;
		const FFPGItemRow* Row = Reg ? Reg->FindItem(Id) : nullptr;
		if (!Row) { continue; }

		const UFPGLoadoutComponent::EGive Result = L->GiveItem(Id, /*bConvertIfFull=*/true);
		if (Stats)
		{
			const FString Who = UFPGMatchStats::NameOf(Pawn);
			const FString What = FString::Printf(TEXT("%s · %s"), GradeLabel(Row->Grade), *FPGItemVisuals::GetDisplayName(Id).ToString());
			if (Result == UFPGLoadoutComponent::EGive::Converted)
			{
				Stats->Record(EFPGMatchEvent::BoxFullCredit, Pawn, nullptr, Id, 0.f,
					FString::Printf(TEXT("%s 랜덤박스 %s — 슬롯 가득, 크레딧 전환"), *Who, *What));
			}
			else
			{
				Stats->Record(EFPGMatchEvent::Box, Pawn, nullptr, Id, 0.f,
					FString::Printf(TEXT("%s 랜덤박스 ▸ %s%s"), *Who, *What, Result == UFPGLoadoutComponent::EGive::Refilled ? TEXT(" (탄 +1)") : TEXT("")));
			}
		}
	}
}

void AFPGPickupField::TickDock(AFPGAircraftPawn* Pawn, float Dt)
{
	const FVector Loc = Pawn->GetActorLocation();
	int32 Inside = -1;
	for (int32 i = 0; i < Pois.Num(); ++i)
	{
		if (FVector::DistSquared(Pois[i].Center, Loc) <= FMath::Square(Pois[i].Radius)) { Inside = i; break; }
	}
	if (Inside < 0) { Docks.Remove(Pawn); return; }

	FDock& Dock = Docks.FindOrAdd(Pawn);
	if (Dock.Poi != Inside) { Dock = FDock(); Dock.Poi = Inside; }

	const UFPGDataRegistry* Reg = FPGItems::Registry(this);
	const FFPGPoiRow* Row = Reg ? Reg->FindPoiByType(Pois[Inside].Type) : nullptr;
	const float Limit = Row ? Row->DockSpeedLimit : 20000.f;
	const float Need = Row ? Row->DockTimeSec : 3.f;
	const float Speed = Pawn->GetFlightMovement() ? Pawn->GetFlightMovement()->GetSpeed() : 0.f;

	if (Dock.bDone) { return; }
	Dock.Time = (Speed <= Limit) ? Dock.Time + Dt : FMath::Max(0.f, Dock.Time - Dt);
	if (Dock.Time < Need) { return; }

	Dock.bDone = true;
	UFPGMatchStats* Stats = UFPGMatchStats::Get(this);
	if (Pois[Inside].Type == TEXT("AircraftStore"))
	{
		Dock.Offers = AircraftOffers(Pawn->GetAircraftId());
		if (Stats)
		{
			Stats->Record(EFPGMatchEvent::Info, Pawn, nullptr, NAME_None, 0.f,
				FString::Printf(TEXT("%s 비행기 마켓 정박 (보유 %d)"), *UFPGMatchStats::NameOf(Pawn), Pawn->GetLoadout() ? Pawn->GetLoadout()->GetCredits() : 0));
		}
		if (Pawn->IsAutoPiloted()) { AutoAircraft(Pawn, Dock); }
	}
	else if (Pois[Inside].Type == TEXT("WeaponShop"))
	{
		Dock.Offers = Reg ? FPGItems::ShopOffers(*Reg, bRace, Stream) : TArray<FName>();
		if (Stats)
		{
			Stats->Record(EFPGMatchEvent::Info, Pawn, nullptr, NAME_None, 0.f,
				FString::Printf(TEXT("%s 무기점 정박 (보유 %d)"), *UFPGMatchStats::NameOf(Pawn), Pawn->GetLoadout() ? Pawn->GetLoadout()->GetCredits() : 0));
		}
		if (Pawn->IsAutoPiloted()) { AutoShop(Pawn, Dock); }
	}
	else
	{
		TryRepair(Pawn);
	}
}

void AFPGPickupField::AutoShop(AFPGAircraftPawn* Pawn, FDock& Dock)
{
	// 봇·자동 조종: 살 수 있는 것 중 가장 비싼 것부터 (최대 2개)
	const UFPGDataRegistry* Reg = FPGItems::Registry(this);
	if (!Reg) { return; }
	for (int32 Round = 0; Round < 2; ++Round)
	{
		int32 Best = -1;
		int32 BestPrice = -1;
		for (int32 i = 0; i < Dock.Offers.Num(); ++i)
		{
			const FFPGItemRow* Row = Reg->FindItem(Dock.Offers[i]);
			UFPGLoadoutComponent* L = Pawn->GetLoadout();
			if (!Row || !L || Row->ShopPrice > L->GetCredits()) { continue; }
			if (!L->HasFreeItemSlot() && !L->HasItem(Dock.Offers[i])) { continue; }
			if (Row->ShopPrice > BestPrice) { BestPrice = Row->ShopPrice; Best = i; }
		}
		if (Best < 0 || !Buy(Pawn, Dock, Best)) { break; }
	}
}

bool AFPGPickupField::RequestPurchase(AFPGAircraftPawn* Pawn, int32 OfferIndex)
{
	FDock* Dock = Docks.Find(Pawn);
	return Dock && Dock->bDone && Buy(Pawn, *Dock, OfferIndex);
}

bool AFPGPickupField::Buy(AFPGAircraftPawn* Pawn, FDock& Dock, int32 OfferIndex)
{
	if (!HasAuthority() || !Dock.Offers.IsValidIndex(OfferIndex)) { return false; }
	if (Pois.IsValidIndex(Dock.Poi) && Pois[Dock.Poi].Type == TEXT("AircraftStore"))
	{
		const FName Id = Dock.Offers[OfferIndex];
		const UFPGDataRegistry* Reg = FPGItems::Registry(this);
		const FFPGAircraftRow* Row = Reg ? Reg->FindAircraft(Id) : nullptr;
		UFPGLoadoutComponent* L = Pawn->GetLoadout();
		if (!Row || !L || Id == Pawn->GetAircraftId() || !L->TrySpend(Row->MarketPrice)) { return false; }
		const FName Old = Pawn->GetAircraftId();
		if (!Pawn->ChangeAircraft(Id)) { L->AddCredits(Row->MarketPrice); return false; }
		Dock.Offers = AircraftOffers(Id);   // 진열 갱신
		if (UFPGMatchStats* S = UFPGMatchStats::Get(this))
		{
			S->Record(EFPGMatchEvent::AircraftSwap, Pawn, nullptr, Id, Row->MarketPrice,
				FString::Printf(TEXT("%s 비행기 마켓 교체 ▸ %s → %s  −%d  (남은 %d)"), *UFPGMatchStats::NameOf(Pawn),
					*Old.ToString().Replace(TEXT("AIRCRAFT_"), TEXT("")), *Id.ToString().Replace(TEXT("AIRCRAFT_"), TEXT("")), Row->MarketPrice, L->GetCredits()));
		}
		return true;
	}
	const FName Id = Dock.Offers[OfferIndex];
	const UFPGDataRegistry* Reg = FPGItems::Registry(this);
	const FFPGItemRow* Row = Reg ? Reg->FindItem(Id) : nullptr;
	UFPGLoadoutComponent* L = Pawn->GetLoadout();
	if (!Row || !L) { return false; }
	if (!L->HasFreeItemSlot() && !L->HasItem(Id)) { return false; }
	if (!L->TrySpend(Row->ShopPrice)) { return false; }
	if (L->GiveItem(Id, /*bConvertIfFull=*/false) == UFPGLoadoutComponent::EGive::Failed)
	{
		L->AddCredits(Row->ShopPrice);   // 되돌림
		return false;
	}
	if (UFPGMatchStats* S = UFPGMatchStats::Get(this))
	{
		S->Record(EFPGMatchEvent::Purchase, Pawn, nullptr, Id, Row->ShopPrice,
			FString::Printf(TEXT("%s 구매 ▸ %s · %s  −%d  (남은 %d)"), *UFPGMatchStats::NameOf(Pawn), GradeLabel(Row->Grade),
				*FPGItemVisuals::GetDisplayName(Id).ToString(), Row->ShopPrice, L->GetCredits()));
	}
	return true;
}

void AFPGPickupField::TryRepair(AFPGAircraftPawn* Pawn)
{
	UFPGHealthComponent* H = Pawn->GetHealth();
	UFPGLoadoutComponent* L = Pawn->GetLoadout();
	if (!H || !L || H->GetCurrentHP() >= H->GetMaxHP()) { return; }
	const int32 Cost = GetRepairCost(Pawn);
	if (!L->TrySpend(Cost)) { return; }
	const float Healed = H->Heal(H->GetMaxHP());
	RepairVisits.FindOrAdd(Pawn)++;
	if (UFPGMatchStats* S = UFPGMatchStats::Get(this))
	{
		S->Record(EFPGMatchEvent::Repair, Pawn, nullptr, NAME_None, Healed,
			FString::Printf(TEXT("%s 정비소 수리 +%.0f HP  −%d"), *UFPGMatchStats::NameOf(Pawn), Healed, Cost));
	}
}

FFPGDockView AFPGPickupField::GetDockView(const AFPGAircraftPawn* Pawn) const
{
	FFPGDockView V;
	const FDock* Dock = Docks.Find(const_cast<AFPGAircraftPawn*>(Pawn));
	if (!Dock || !Pois.IsValidIndex(Dock->Poi)) { return V; }
	const UFPGDataRegistry* Reg = FPGItems::Registry(this);
	const FFPGPoiRow* Row = Reg ? Reg->FindPoiByType(Pois[Dock->Poi].Type) : nullptr;
	V.bInZone = true;
	V.bDocked = Dock->bDone;
	V.Type = Pois[Dock->Poi].Type;
	V.Progress = Row && Row->DockTimeSec > 0.f ? FMath::Clamp(Dock->Time / Row->DockTimeSec, 0.f, 1.f) : 1.f;
	const float Speed = Pawn->GetFlightMovement() ? Pawn->GetFlightMovement()->GetSpeed() : 0.f;
	V.bTooFast = Row && Speed > Row->DockSpeedLimit;
	V.Offers = Dock->Offers;
	for (const FName& Id : V.Offers)
	{
		const FFPGItemRow* IR = Reg ? Reg->FindItem(Id) : nullptr;
		const FFPGAircraftRow* AR = (!IR && Reg) ? Reg->FindAircraft(Id) : nullptr;
		V.Prices.Add(IR ? IR->ShopPrice : (AR ? AR->MarketPrice : 0));
	}
	V.RepairCost = GetRepairCost(Pawn);
	return V;
}

// ─────────────────────────────────────────────────────────────
// 기체 (07 §7.8)
// ─────────────────────────────────────────────────────────────

int32 AFPGPickupField::TierRank(FName Tier)
{
	if (Tier == TEXT("Premium")) { return 2; }
	if (Tier == TEXT("Upper")) { return 1; }
	return 0;
}

bool AFPGPickupField::GetAircraftBox(FVector& Out) const
{
	for (const FPickupBox& B : Boxes) { if (B.bAircraft && B.RespawnAt < 0.f) { Out = B.Location; return true; } }
	return false;
}

TArray<FName> AFPGPickupField::AircraftOffers(FName Current)
{
	TArray<FName> Out;
	const UFPGDataRegistry* Reg = FPGItems::Registry(this);
	if (!Reg) { return Out; }
	const FFPGAircraftRow* Cur = Reg->FindAircraft(Current);
	const int32 CurRank = Cur ? TierRank(Cur->Tier) : 0;
	// 동급 · 상위 · 프리미엄 — 각 등급에서 지금 기체를 뺀 무작위 1종
	const int32 Wanted[3] = { CurRank, FMath::Min(CurRank + 1, 1), 2 };
	TArray<FName> All = Reg->GetAircraftIds();
	for (int32 W : Wanted)
	{
		TArray<FName> Pool;
		for (const FName& Id : All)
		{
			const FFPGAircraftRow* R = Reg->FindAircraft(Id);
			if (R && Id != Current && TierRank(R->Tier) == W && R->MarketPrice > 0 && !Out.Contains(Id)) { Pool.Add(Id); }
		}
		if (Pool.Num() > 0) { Out.Add(Pool[Stream.RandRange(0, Pool.Num() - 1)]); }
	}
	return Out;
}

FName AFPGPickupField::RollAircraftBox(FName Current)
{
	const UFPGDataRegistry* Reg = FPGItems::Registry(this);
	if (!Reg) { return NAME_None; }
	const bool bPremium = Stream.FRandRange(0.f, 100.f) < FPGItems::Economy(this, TEXT("AIRCRAFT_BOX_PREMIUM_PCT"), 15.f);
	TArray<FName> Pool;
	for (const FName& Id : Reg->GetAircraftIds())
	{
		const FFPGAircraftRow* R = Reg->FindAircraft(Id);
		if (R && Id != Current && (TierRank(R->Tier) == 2) == bPremium) { Pool.Add(Id); }
	}
	return Pool.Num() > 0 ? Pool[Stream.RandRange(0, Pool.Num() - 1)] : NAME_None;
}

void AFPGPickupField::AutoAircraft(AFPGAircraftPawn* Pawn, FDock& Dock)
{
	// 봇: 살 수 있는 것 중 지금보다 등급이 높은 가장 비싼 기체
	const UFPGDataRegistry* Reg = FPGItems::Registry(this);
	UFPGLoadoutComponent* L = Pawn->GetLoadout();
	const FFPGAircraftRow* Cur = Reg ? Reg->FindAircraft(Pawn->GetAircraftId()) : nullptr;
	if (!Reg || !L || !Cur) { return; }
	int32 Best = -1, BestPrice = -1;
	for (int32 i = 0; i < Dock.Offers.Num(); ++i)
	{
		const FFPGAircraftRow* R = Reg->FindAircraft(Dock.Offers[i]);
		if (!R || R->MarketPrice > L->GetCredits() || TierRank(R->Tier) <= TierRank(Cur->Tier)) { continue; }
		if (R->MarketPrice > BestPrice) { BestPrice = R->MarketPrice; Best = i; }
	}
	if (Best >= 0) { Buy(Pawn, Dock, Best); }
}

// ─────────────────────────────────────────────────────────────
// 코인 외형 — 디자인 캔버스 "코인" 보드 (2026-12-02, 2차 2026-12-02 곡면·금속화)
//   지름 12 m · 두께 1.8 m. 솟은 테두리 + 오목한 면 + 양면 양각 비행기 문양 — 한 장의 절차적 메시.
//   금속 금 재질(가장자리 빛)이라 하늘을 비추며 반짝입니다. 2.5 km 안에서 회전(90°/s)·상하(±1.5 m).
//   가까운 48개만 발광 테두리 + 후광을 덧붙입니다.
// ─────────────────────────────────────────────────────────────

namespace
{
	constexpr int32 GlowPool = 48;
	constexpr double SpinRadius = 250000.0;   // 2.5 km
	constexpr float SpinDegPerSec = 90.f;
	constexpr float BobCm = 150.f;

	enum ECoinSection : int32 { CoinField, CoinEmblem, CoinRim, CoinSecCount };

	/** 코인 메시 (cm). 축 = Y (두께 방향), 문양은 XZ 면에서 기수가 +Z. */
	UStaticMesh* CoinMesh()
	{
		static UStaticMesh* Mesh = nullptr;
		if (Mesh) { return Mesh; }
		FFPGMeshBuilder B(CoinSecCount);

		// 단면 (반지름, 두께 방향 y). 면은 가운데가 살짝 오목한 접시 — 회전할 때 반사가 흘러 입체로 읽힙니다.
		constexpr int32 Seg = 48;
		auto Lathe = [&](int32 Section, const TArray<FVector2f>& Profile)
		{
			TArray<TArray<FVector3f>> Rings;
			for (const FVector2f& P : Profile)
			{
				TArray<FVector3f> Ring;
				for (int32 j = 0; j < Seg; ++j)
				{
					const float A = 2.f * PI * j / Seg;
					Ring.Add(FVector3f(P.X * FMath::Cos(A), P.Y, P.X * FMath::Sin(A)));
				}
				Rings.Add(Ring);
			}
			B.AddLoft(Section, Rings, false, false);
		};
		TArray<FVector2f> Field;
		for (const float Rr : { 1.f, 120.f, 240.f, 360.f, 470.f }) { Field.Add({ Rr, 68.f + 12.f * FMath::Square(Rr / 470.f) }); }
		TArray<FVector2f> FieldBack;
		for (int32 i = Field.Num() - 1; i >= 0; --i) { FieldBack.Add({ Field[i].X, -Field[i].Y }); }
		Lathe(CoinField, Field);
		Lathe(CoinField, FieldBack);
		// 테두리 — 면 가장자리에서 솟아 둥글게 넘어가 반대 면까지
		const FVector2f RimHalf[] = { { 470, 80 }, { 495, 86 }, { 512, 102 }, { 528, 110 }, { 578, 110 }, { 596, 98 }, { 600, 80 }, { 600, 0 } };
		TArray<FVector2f> Rim;
		for (const FVector2f& P : RimHalf) { Rim.Add(P); }
		for (int32 i = UE_ARRAY_COUNT(RimHalf) - 2; i >= 0; --i) { Rim.Add({ RimHalf[i].X, -RimHalf[i].Y }); }
		Lathe(CoinRim, Rim);

		// 양면 양각 문양 — 위에서 본 비행기 (볼록 조각들로 나눠 돌출)
		const TArray<TArray<FVector2f>> Emblem = {
			{ { -55, -300 }, { 55, -300 }, { 55, 200 }, { 0, 330 }, { -55, 200 } },          // 동체
			{ { 40, 110 }, { 320, -10 }, { 320, -90 }, { 40, 0 } },                          // 오른날개
			{ { -40, 110 }, { -40, 0 }, { -320, -90 }, { -320, -10 } },                      // 왼날개
			{ { 30, -200 }, { 150, -270 }, { 150, -315 }, { 30, -290 } },                    // 오른 꼬리
			{ { -30, -200 }, { -30, -290 }, { -150, -315 }, { -150, -270 } },                // 왼 꼬리
		};
		for (const float Side : { 1.f, -1.f })
		{
			for (const TArray<FVector2f>& Poly : Emblem)
			{
				TArray<FVector3f> Loop;
				for (const FVector2f& P : Poly) { Loop.Add(FVector3f(P.X * Side, 70.f * Side, P.Y)); }
				B.AddExtrudedPolygon(CoinEmblem, Loop, FVector3f(0, Side, 0), 40.f);
			}
		}
		Mesh = B.Build(TEXT("FPGCoin"));
		return Mesh;
	}
}

void AFPGPickupField::BuildCoinMeshes()
{
	UStaticMesh* Cyl = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	using namespace FPGMaterials;

	{
		UInstancedStaticMeshComponent* P = NewObject<UInstancedStaticMeshComponent>(this);
		P->SetupAttachment(Root);
		P->SetStaticMesh(CoinMesh());
		P->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		P->SetCastShadow(false);
		// 3톤 금 — 면은 진하고 살짝 거칠게, 테두리·문양은 밝고 매끈하게 (디자인 캔버스 코인 보드의 테두리/면/문양).
		// 순수 금속은 야간 맵에서 어두운 하늘만 비춰 검게 보였습니다 (2026-12-02 상하이 촬영) — 코인은 "빛나는 금화"라
		// 자체 발광을 넉넉히 줍니다. 밝기 순서: 문양 > 테두리 > 면 (문양이 면 위에서 읽히도록).
		FPaint Field = FPaint::Gold();
		Field.Metallic = 0.6f;
		Field.Roughness = 0.4f;
		Field.Rim = FLinearColor::Black;
		Field.Emissive = FPGItemVisuals::Hex(TEXT("D9921E")) * 0.35f;
		P->SetMaterial(CoinField, MakeSurface(this, FPGItemVisuals::Hex(TEXT("D9921E")), Field));
		FPaint Bright = FPaint::Gold();
		Bright.Roughness = 0.18f;
		Bright.Emissive = FPGItemVisuals::Hex(TEXT("FFD27A")) * 0.6f;
		P->SetMaterial(CoinRim, MakeSurface(this, FPGItemVisuals::Hex(TEXT("FFD98A")), Bright));
		FPaint Emblem = Bright;
		Emblem.Emissive = FPGItemVisuals::Hex(TEXT("FFE9B0")) * 0.95f;
		P->SetMaterial(CoinEmblem, MakeSurface(this, FPGItemVisuals::Hex(TEXT("FFE3A0")), Emblem));
		P->RegisterComponent();
		AddInstanceComponent(P);
		CoinParts.Add(P);
	}

	// 발광 풀 — 테두리 바깥 띠(발광 금) + 후광(반투명 금 구)
	for (int32 i = 0; i < GlowPool; ++i)
	{
		auto Make = [&](UStaticMesh* Mesh, UMaterialInstanceDynamic* Mid) -> UStaticMeshComponent*
		{
			if (!Mesh || !Mid) { return nullptr; }
			UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
			C->SetupAttachment(Root);
			C->SetUsingAbsoluteLocation(true);
			C->SetUsingAbsoluteRotation(true);
			C->SetUsingAbsoluteScale(true);
			C->SetStaticMesh(Mesh);
			C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			C->SetCastShadow(false);
			C->SetMaterial(0, Mid);
			C->SetVisibility(false);
			C->RegisterComponent();
			AddInstanceComponent(C);
			return C;
		};
		GlowRims.Add(Make(Cyl, FPGMaterials::Make(this, EKind::Glow, FPGItemVisuals::Hex(TEXT("FFD27A")) * 2.2f)));
		GlowHalos.Add(Make(Sphere, FPGMaterials::Make(this, EKind::Glass, FLinearColor(1.f, 0.78f, 0.24f, 0.10f))));
		GlowCoin.Add(-1);
	}
}

void AFPGPickupField::UpdateCoinInstances(int32 Index, float Yaw, float Bob, bool bVisible)
{
	if (!Coins.IsValidIndex(Index)) { return; }
	const FCoin& C = Coins[Index];
	const FTransform Base(FRotator(0.f, Yaw, 0.f), C.Location + FVector(0, 0, Bob), bVisible ? FVector(1.0) : FVector(0.0001));
	for (UInstancedStaticMeshComponent* Ism : CoinParts)
	{
		if (Ism) { Ism->UpdateInstanceTransform(Index, Base, /*bWorldSpace=*/true, /*bMarkRenderStateDirty=*/false, /*bTeleport=*/true); }
	}
}

void AFPGPickupField::TickCoinVisuals(float Dt)
{
	CoinClock += Dt;
	UWorld* World = GetWorld();
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	if (!PC || !PC->PlayerCameraManager || Coins.Num() == 0) { return; }
	const FVector Eye = PC->PlayerCameraManager->GetCameraLocation();

	// 0.25 초마다 시점 가까운 코인 다시 고르기
	NearRefreshIn -= Dt;
	if (NearRefreshIn <= 0.f)
	{
		NearRefreshIn = 0.25f;
		NearCoins.Reset();
		TArray<TPair<double, int32>> ByDist;
		for (int32 i = 0; i < Coins.Num(); ++i)
		{
			if (Coins[i].RespawnAt >= 0.f) { continue; }
			const double D = FVector::DistSquared(Coins[i].Location, Eye);
			if (D <= SpinRadius * SpinRadius) { ByDist.Add({ D, i }); }
		}
		ByDist.Sort([](const TPair<double, int32>& A, const TPair<double, int32>& B) { return A.Key < B.Key; });
		for (const auto& P : ByDist) { NearCoins.Add(P.Value); }
		for (int32 s = 0; s < GlowCoin.Num(); ++s) { GlowCoin[s] = s < NearCoins.Num() ? NearCoins[s] : -1; }
	}

	// 가까운 코인만 회전·상하 운동 (멀리 있는 코인은 정지 — 인스턴스 갱신 비용 절약)
	for (const int32 i : NearCoins)
	{
		FCoin& C = Coins[i];
		if (C.RespawnAt >= 0.f) { continue; }
		C.Yaw = FRotator::NormalizeAxis(C.Yaw + SpinDegPerSec * Dt);
		UpdateCoinInstances(i, C.Yaw, BobCm * FMath::Sin(CoinClock * PI + C.Seed), true);
	}
	if (NearCoins.Num() > 0) { for (UInstancedStaticMeshComponent* P : CoinParts) { if (P) { P->MarkRenderStateDirty(); } } }

	// 발광 풀 — 같은 자리·같은 회전
	for (int32 s = 0; s < GlowCoin.Num(); ++s)
	{
		const int32 i = GlowCoin[s];
		const bool bOn = Coins.IsValidIndex(i) && Coins[i].RespawnAt < 0.f;
		UStaticMeshComponent* Rim = GlowRims[s];
		UStaticMeshComponent* Halo = GlowHalos[s];
		if (Rim) { Rim->SetVisibility(bOn); }
		if (Halo) { Halo->SetVisibility(bOn); }
		if (!bOn) { continue; }
		const FCoin& C = Coins[i];
		const FVector At = C.Location + FVector(0, 0, BobCm * FMath::Sin(CoinClock * PI + C.Seed));
		if (Rim && Rim->GetStaticMesh())
		{
			const FVector Unit = Rim->GetStaticMesh()->GetBounds().BoxExtent * 2.0;
			// 테두리보다 살짝 크고 얇게 — 면(진한 금)은 안쪽에 그대로 보입니다.
			Rim->SetWorldTransform(FTransform(FRotator(0, 0, 90), -FRotator(0, 0, 90).RotateVector(Rim->GetStaticMesh()->GetBounds().Origin * (FVector(1230, 1230, 110) / Unit)), FVector(1230, 1230, 110) / Unit)
				* FTransform(FRotator(0.f, C.Yaw, 0.f), At));
		}
		// 후광은 멀리서 윤곽을 키우는 용도 — 300 m 안에서는 회색 원판처럼 보여 끕니다 (1차 실기 촬영).
		if (Halo && FVector::DistSquared(At, Eye) < FMath::Square(30000.0)) { Halo->SetVisibility(false); }
		else if (Halo && Halo->GetStaticMesh())
		{
			const FVector Unit = Halo->GetStaticMesh()->GetBounds().BoxExtent * 2.0;
			Halo->SetWorldLocationAndRotation(At, FRotator::ZeroRotator);
			Halo->SetWorldScale3D(FVector(2600.0) / Unit);
		}
	}
}

bool AFPGPickupField::GetNearestCoin(const FVector& From, FVector& Out) const
{
	double Best = TNumericLimits<double>::Max();
	for (const FCoin& C : Coins)
	{
		if (C.RespawnAt >= 0.f) { continue; }
		const double D = FVector::DistSquared(C.Location, From);
		if (D < Best) { Best = D; Out = C.Location; }
	}
	return Best < TNumericLimits<double>::Max();
}
