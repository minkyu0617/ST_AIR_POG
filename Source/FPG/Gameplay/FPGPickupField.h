// FPG — 맵 위 획득 요소: 코인 · 랜덤박스 · 무기점 · 정비소 (docs/06 §6.4, docs/04 §4.4).
//
//   코인       경로를 따라(경로가 없는 전투 맵은 공역 안 고리 모양으로) 늘어서 있고, 지나가면 크레딧.
//   랜덤박스   통과하면 DT_ItemDropRate 확률로 아이템 1개. 슬롯이 가득 차면 크레딧 (D-18② 잠정).
//   무기점     POI 링 안에서 속도를 줄여 DockTimeSec 머물면 정박 → 등급별 4종 진열, 코인으로 구매.
//   정비소     정박하면 수리비를 내고 HP 전량 회복. 방문마다 수리비 ×RepairCostMultiplier.
//
// 🔴 P3 — 획득·구매·수리는 전부 서버에서 판정합니다. 클라이언트는 결과(크레딧·슬롯)를 복제받아 표시만 합니다.
// 🔴 P5 — 간격·반경·가격·확률은 DT_Economy · DT_Item · DT_ItemDropRate · DT_Poi 에서 읽습니다.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "FPGPickupField.generated.h"

class AFPGAircraftPawn;
class AFPGItemModel;
class AFPGMapBlockout;
class UInstancedStaticMeshComponent;

/** HUD 가 읽는 정박 상태. */
struct FFPGDockView
{
	bool bInZone = false;       // 링 안
	bool bDocked = false;       // 정박 완료
	FName Type;                 // WeaponShop / RepairBay
	float Progress = 0.f;       // 0~1
	bool bTooFast = false;      // 속도 초과
	TArray<FName> Offers;       // 무기점 진열
	TArray<int32> Prices;
	int32 RepairCost = 0;
};

UCLASS(NotPlaceable)
class FPG_API AFPGPickupField : public AActor
{
	GENERATED_BODY()

public:
	AFPGPickupField();
	virtual void Tick(float DeltaSeconds) override;

	static AFPGPickupField* Get(UWorld* World);

	/** 맵 블록아웃을 읽어 코인·박스·POI 를 배치합니다 (서버). */
	void Populate(AFPGMapBlockout* Map, bool bRaceMode, int32 Seed);

	// ── 봇·HUD 조회 ──
	/** 가장 가까운 활성 코인/박스. */
	bool FindNearestPickup(const FVector& From, double MaxDistCm, bool bBoxesOnly, FVector& OutLocation) const;
	/** 가장 가까운 POI (Type). */
	bool FindNearestPoi(FName Type, const FVector& From, FVector& OutCenter, double& OutRadius) const;
	FFPGDockView GetDockView(const AFPGAircraftPawn* Pawn) const;
	int32 GetCheapestPrice() const;
	int32 GetRepairCost(const AFPGAircraftPawn* Pawn) const;
	int32 GetCoinCount() const { return Coins.Num(); }
	int32 GetBoxCount() const { return Boxes.Num(); }
	/** 진열장 촬영용 — 첫 번째 활성 박스 위치. */
	bool GetAnyBox(FVector& Out) const;
	/** 기체 랜덤박스 위치 (테스트·봇). */
	bool GetAircraftBox(FVector& Out) const;
	/** 가장 가까운 활성 코인 (촬영·테스트). */
	bool GetNearestCoin(const FVector& From, FVector& Out) const;
	/** 기체 등급 순위 — Base 0 · Upper 1 · Premium 2. */
	static int32 TierRank(FName Tier);

	/** 플레이어 구매 요청 (정박 중, 진열 번호 0~3). 서버에서 처리. */
	bool RequestPurchase(AFPGAircraftPawn* Pawn, int32 OfferIndex);

private:
	struct FCoin { FVector Location; float RespawnAt = -1.f; float Yaw = 0.f; float Seed = 0.f; };
	struct FPickupBox { FVector Location; float RespawnAt = -1.f; TWeakObjectPtr<AFPGItemModel> Model; bool bAircraft = false; };
	struct FPoi { FName Type; FVector Center; double Radius; };
	struct FDock { int32 Poi = -1; float Time = 0.f; bool bDone = false; TArray<FName> Offers; };

	void AddCoinLine(const TArray<FVector>& Path, double SpacingCm, double Phase);
	void AddCoin(const FVector& At);
	void AddBox(const FVector& At, bool bAircraft = false);
	/** 비행기 마켓 진열 — 지금 기체를 뺀 동급 1 · 상위 1 · 프리미엄 1 (07 §7.8). */
	TArray<FName> AircraftOffers(FName Current);
	FName RollAircraftBox(FName Current);
	void AutoAircraft(AFPGAircraftPawn* Pawn, FDock& Dock);
	void SetCoinVisible(int32 Index, bool bVisible);
	void BuildCoinMeshes();
	void UpdateCoinInstances(int32 Index, float Yaw, float Bob, bool bVisible);
	void TickCoinVisuals(float Dt);

	TArray<int32> NearCoins;     // 회전·발광 대상 (시점 2.5 km 안)
	TArray<int32> GlowCoin;      // 발광 슬롯 → 코인 번호 (−1 = 비어 있음)
	float CoinClock = 0.f;
	/** 로컬 플레이어 코인 콤보 — 1.5 초 안에 연달아 먹으면 효과음이 반음씩 올라감. */
	int32 CoinCombo = 0;
	float LastCoinSoundAt = -10.f;
	float NearRefreshIn = 0.f;
	void TickPickups(AFPGAircraftPawn* Pawn);
	void TickDock(AFPGAircraftPawn* Pawn, float Dt);
	void AutoShop(AFPGAircraftPawn* Pawn, FDock& Dock);
	bool Buy(AFPGAircraftPawn* Pawn, FDock& Dock, int32 OfferIndex);
	void TryRepair(AFPGAircraftPawn* Pawn);
	float Now() const;

	UPROPERTY() TObjectPtr<USceneComponent> Root;
	/** 코인 부품 인스턴스 — 0 테두리 · 1 면 · 2~4 문양(몸통·날개·꼬리, 앞뒤 2개씩). 디자인 캔버스 "코인" 보드. */
	UPROPERTY() TArray<TObjectPtr<UInstancedStaticMeshComponent>> CoinParts;
	/** 가까운 코인에만 붙이는 발광 테두리·후광 (인스턴스 메시는 발광 재질을 못 씀). */
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> GlowRims;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> GlowHalos;

	TArray<FCoin> Coins;
	TArray<FPickupBox> Boxes;
	TArray<FPoi> Pois;
	TMap<TWeakObjectPtr<AFPGAircraftPawn>, FDock> Docks;
	TMap<TWeakObjectPtr<AFPGAircraftPawn>, int32> RepairVisits;
	FRandomStream Stream;
	bool bRace = false;

	// DT_Economy 캐시
	int32 CoinValue = 10;
	float CoinRadius = 4000.f;
	float CoinRespawn = 20.f;
	float BoxRadius = 4500.f;
	float BoxRespawn = 15.f;
};
