// FPG — 맵 블록아웃 생성기 (docs/05 §5.6, D-17).
//
// Config/DataTables/DT_MapLayout.csv 를 읽어 엔진 기본 도형으로 맵을 세웁니다.
// 좌표는 Claude Design 캔버스의 맵 시안 픽셀 그대로라서, 시안을 고치면 CSV 만
// 고치면 됩니다 — 코드는 손대지 않습니다.
//
// 이것은 레벨 디자인 확정 전의 **블록아웃**입니다. 강·섬·랜드마크·경로·게이트·POI 의
// 위치와 스케일을 날아보며 검증하는 용도이고, 아트는 M2 이후 Content/ 로 대체됩니다.
//
// 사용법
//   - 에디터: 빈 레벨에 배치 → MapId 선택. 속성을 바꾸면 즉시 다시 세웁니다.
//   - 플레이 중: 콘솔 `FPGLoadMap MAP_SEOUL` — 생성 + 시작 게이트로 이동.
//   - 명령줄: `-FPGMap=MAP_SEOUL` (자동 스크린샷 테스트용 `-FPGAutoShot` 과 함께)

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "World/FPGMapCartography.h"
#include "World/FPGMapLayout.h"
#include "FPGMapBlockout.generated.h"

class UInstancedStaticMeshComponent;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class UStaticMesh;
class UTextRenderComponent;

UCLASS(meta = (DisplayName = "FPG Map Blockout"))
class FPG_API AFPGMapBlockout : public AActor
{
	GENERATED_BODY()

public:
	AFPGMapBlockout();

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;

	/** 맵별 분위기(태양·안개·하늘빛)를 월드에 적용합니다. 디자인 캔버스의 맵별 색 스크립트 (docs/05 §5.6). */
	void ApplyMood();

private:
	void ApplyLocalMood();

public:

	/** 현재 MapId 로 전부 다시 세웁니다. 성공 시 true. */
	bool Build();

	void SetMapId(FName InMapId) { MapId = InMapId; }
	/** 스폰할 때 기본 맵을 짓지 않게 — 곧바로 SetMapId + Build 할 때 (로딩 시간 절약, D-69) */
	bool bDeferBuild = false;
	FName GetMapId() const { return MapId; }

	/** Start 게이트 — 위치(cm)와 진행 방향. Build() 후에 유효. */
	bool GetStartTransform(FVector& OutLocation, FRotator& OutRotation) const;

	/** 맵 바닥의 중심(월드)과 반폭(cm). 전경 촬영용. */
	FVector GetMapCenter() const { return MapCenter; }
	FVector2D GetMapHalfExtent() const { return MapHalfExtent; }

	/** 생성된 인스턴스 수 (테스트·로그용). */
	int32 GetInstanceCount() const;

	/** POI 정보 (월드 좌표). 상점·정비소 정박 판정용 (docs/05 §5.2). */
	struct FPoiInfo
	{
		FName Type;        // WeaponShop / RepairBay / AircraftStore
		FString Label;
		FVector Center;    // 정박 구의 중심 (플랫폼 위)
		double Radius = 0; // 정박 구 반경 (cm)
	};

	/** 경로(Route) 행들의 월드 폴리라인 — 고도는 행의 Altitude. Build() 후에 유효. */
	void GetRoutePaths(TArray<TArray<FVector>>& Out) const;
	void GetPois(TArray<FPoiInfo>& Out) const;
	/** 실제 형태 모델로 세운 랜드마크 (바닥 중심, 높이 cm) — 자동 촬영용 (D-26) */
	const TArray<TPair<FVector, double>>& GetLandmarkSpots() const { return LandmarkSpots; }
	/** 전투 공역 경계 (Zone/Boundary). 없으면 false. */
	bool GetBoundary(FVector& OutCenter, double& OutRadius) const;

	/** 팀전 거점 링 (DT_MapLayout Zone/TeamBase, D-37). 월드 cm. 맵이 팀전 거점을 갖지 않으면 false. */
	struct FTeamBase
	{
		int32 Team = 0;
		FVector Center = FVector::ZeroVector;
		double Radius = 0.0;
		double HalfHeight = 0.0;
		FString Label;
	};
	bool GetTeamBases(TArray<FTeamBase>& Out) const;
	/** 두 본부를 잇는 축에서 먼 블록은 일부만 건물로 채웁니다 (D-69) — 도시 전체 크기에서도 인스턴스 수를 지키려고. */
	bool SkipFarBlock(const FIntPoint& Blk, const FVector2D& WorldM) const;

	// ── 전체 지도 바탕 (D-69) — FPGMapCartography.cpp ──
	/** 지명 (DT_MapLayout Kind=Label). Rank 0 = 늘 보임, 클수록 확대해야 보임. */
	struct FMapLabel
	{
		FName Type;        // District / Town / Water / Peak / Sight / Park / Road / Bridge
		FString Text;
		FVector World = FVector::ZeroVector;
		/** 화면에서 글자 기울기 (도, 시계 방향) — 길·강 이름 */
		float AngleDeg = 0.f;
		int32 Rank = 0;
		bool bRoad = false;
	};
	void GetMapLabels(TArray<FMapLabel>& Out) const;
	/** 지명 데이터가 있는 맵만 지도 바탕을 그립니다. 없으면 nullptr (전체 지도는 예전 어두운 판). Build() 후에 유효. */
	TSharedPtr<const FPGMapCarto::FMapScene> GetCartoScene() const { return CartoScene; }
	/** 맵 전체 그림 — 지도를 다시 열 때 바로 보이게 여기 둡니다. 범위는 월드 m. */
	UPROPERTY(Transient) TObjectPtr<class UTexture2D> CartoOverview;
	FBox2D CartoOverviewM = FBox2D(ForceInit);

	/** 우주 맵인가 (DT_MapLayout 에 Zone/Space 행이 있음, D-36). Build() 후에 유효. */
	bool IsSpaceMap() const { return bSpaceMap; }
	/** 이 맵의 태양(항성) 방향광 회전 — ApplyMood 와 같은 값 */
	FRotator GetSunRotation() const;

protected:
	/** D-17 예약 ID — MAP_NEW_YORK / MAP_LONDON / MAP_SHANGHAI / MAP_KENYA / MAP_SEOUL · 우주 MAP_SPACE (D-36) */
	UPROPERTY(EditAnywhere, Category = "FPG|Map")
	FName MapId = TEXT("MAP_SEOUL");

	/**
	 * 건물·랜드마크 충돌. **기본 꺼짐.** 바닥은 항상 충돌합니다.
	 * 블록아웃 단계라 docs/02 §2.4 인지 거리 규칙에 맞춘 배치가 아닙니다.
	 * 장애물 코스로 검증할 때만 켜십시오.
	 */
	UPROPERTY(EditAnywhere, Category = "FPG|Map")
	bool bObstacleCollision = false;

	/** 랜드마크·게이트·POI 이름표 표시. */
	UPROPERTY(EditAnywhere, Category = "FPG|Map")
	bool bShowLabels = true;

	/** 경로 안내 구슬 표시 (설계 경로 A·B 확인용). */
	UPROPERTY(EditAnywhere, Category = "FPG|Map")
	bool bShowRoutes = true;

	/** 노출 보정(EV). 음수일수록 어둡게. 블록아웃 색을 시안과 비교하기 위한 값입니다. */
	UPROPERTY(EditAnywhere, Category = "FPG|Map")
	float ExposureBias = -1.5f;

	UPROPERTY(VisibleAnywhere, Category = "FPG|Map")
	TObjectPtr<class UPostProcessComponent> PostProcess;

	/** 지평선을 하늘과 섞는 높이 안개 — 맵별 색·농도 (ApplyMood). */
	UPROPERTY(VisibleAnywhere, Category = "FPG|Map")
	TObjectPtr<class UExponentialHeightFogComponent> Fog;

private:
	TSharedPtr<const FPGMapCarto::FMapScene> CartoScene;
	TSharedPtr<const FPGMapCarto::FMapScene> BuildCartoScene() const;
	FPGRoadGrid::FConfig GridConfig() const;
	/** Road 이름을 가장 가까운 대로 선에 붙입니다 (월드 cm). 길 이름이 아니면 false. */
	bool SnapRoadLabel(const FFPGMapLayoutRow& Row, FVector2D& InOutA, FVector2D& InOutB, int32& OutAxis, int64& OutLine) const;
	/** 실제로 공원으로 꾸민 블록 (DressCity) */
	TSet<FIntPoint> ParkBlocks;

	// 형태별 생성
	void BuildGround();
	void BuildArea(const FFPGMapLayoutRow& Row, int32 LayerIndex);
	void BuildCluster(const FFPGMapLayoutRow& Row, FRandomStream& Stream);
	void BuildLandmark(const FFPGMapLayoutRow& Row);
	void BuildWall(const FFPGMapLayoutRow& Row);
	void BuildGate(const FFPGMapLayoutRow& Row);
	void BuildRoute(const FFPGMapLayoutRow& Row);
	void BuildPoi(const FFPGMapLayoutRow& Row);
	void BuildZone(const FFPGMapLayoutRow& Row);

	/** 메시를 바닥 중심 기준으로 놓습니다. Center = XY(cm), BaseZ = 바닥(cm), Size = 실제 치수(cm). */
	void AddShape(UStaticMesh* Mesh, const FLinearColor& Color, const FVector2D& Center, double BaseZ,
		const FVector& Size, double YawDeg = 0.0, bool bSolid = false, double PitchDeg = 0.0, double RollDeg = 0.0);

	/** 중심 기준 배치 (링 조각 등). */
	void AddShapeCentered(UStaticMesh* Mesh, const FLinearColor& Color, const FVector& Center,
		const FVector& Size, const FRotator& Rotation, bool bSolid = false);

	void AddRing(const FLinearColor& Color, const FVector& Center, double Diameter, double Thickness, double NormalYawDeg);
	/** 건물 하나 (기단·몸체·셋백·옥상 설비). Foot·H 는 cm. 세웠으면 true (도로·공원·다른 건물과 겹치면 false). */
	bool AddBuilding(const FLinearColor& RowColor, const FVector2D& Center, double Foot, double H, double Yaw, FRandomStream& Stream);
	/** 구름 위 부유 플랫폼 + 착륙등·관제탑·추진기·격납 링. DeckCenter = 갑판 윗면 중심 (cm). */
	void BuildSkyPlatform(const FVector& DeckCenter, double Diameter, const FLinearColor& Accent);
	/** 보이지 않는 충돌 전용 배치의 재질 종류 표시 */
	static constexpr uint8 ColliderKind = 250;
	/** 랜드마크 모델 배치 — 슬롯 이름(Main·Glass·Trim·Accent·Stone)으로 재질을 겁니다 (D-26) */
	static constexpr uint8 LandmarkKind = 251;
	/** 지금 세우는 행의 데이터 ID (Build 루프가 정함) */
	FName CurrentRowId;
	/** 랜드마크 Accent 슬롯 색 (GetBatch 가 읽음) */
	FLinearColor LandmarkAccent = FLinearColor::White;
	UPROPERTY(Transient) TMap<FName, TObjectPtr<UStaticMesh>> LandmarkMeshes;
	TArray<TPair<FVector, double>> LandmarkSpots;
	/** /Game/FPG/Meshes/Landmarks/SM_FPG_LM_<Name> — 없으면 nullptr (Tools/blender/make_landmarks.py) */
	UStaticMesh* LoadLandmark(const FString& Name);
	/** 모델 원점 기준 배치. Origin = 월드(cm), Scale = 균일 배율 */
	void AddLandmarkModel(UStaticMesh* Mesh, const FLinearColor& Color, const FLinearColor& Accent, const FVector& Origin, double Scale, double YawDeg);
	/** 실제 형태 모델로 랜드마크를 세웠으면 true */
	bool BuildLandmarkModel(const FFPGMapLayoutRow& Row, const FVector2D& P0, double Base, double W, double H);
	/** 이번 Build 에서 세운 산의 중심 (만년설 원뿔 중복 제거용) */
	TArray<FVector2D> MountainPeaks;
	void AddLabel(const FString& Text, const FVector& Location, const FLinearColor& Color);
	/** 지도 글자를 보는 카메라 쪽으로 돌립니다 (게임 중 0.1초마다) — 고정하면 반대편에서 거울 글자. */
	void FaceLabels();
	TArray<TWeakObjectPtr<UTextRenderComponent>> LabelTexts;
	FTimerHandle LabelTimer;
	/** 레벨의 하늘 구를 지도보다 훨씬 크게 — 원래 반경 16.4 km 라 도시 크기 맵(D-69) 본부에서 하늘 밖으로 나갔습니다. */
	void EnlargeSkyDome();

	UInstancedStaticMeshComponent* GetBatch(UStaticMesh* Mesh, const FLinearColor& Color, bool bSolid);
	UMaterialInstanceDynamic* GetMaterial(const FLinearColor& Color);

	/** 지금 세우는 것의 재질 종류 (FPGMaterials::EKind). Build 함수들이 TGuardValue 로 바꿉니다. */
	uint8 CurrentKind = 0;
	/** 야간 맵이면 창문 불빛을 세게 (ApplyMood 와 같은 표). */
	float WindowStrength = 1.5f;
	float WindowLitRatio = 0.25f;
	void ClearGenerated();

	FVector2D PxToWorld(const FVector2D& Px) const { return Data.Frame.ToWorld(Px); }
	double MetersToPx(double Meters) const { return Meters / Data.Frame.MetersPerPx; }
	bool IsBlockedForScatter(const FVector2D& Px, double FootprintPx) const;

	UPROPERTY(VisibleAnywhere, Category = "FPG|Map")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY() TObjectPtr<UStaticMesh> CubeMesh;
	UPROPERTY() TObjectPtr<UStaticMesh> CylinderMesh;
	UPROPERTY() TObjectPtr<UStaticMesh> ConeMesh;
	UPROPERTY() TObjectPtr<UStaticMesh> SphereMesh;
	UPROPERTY() TObjectPtr<UMaterialInterface> BaseMaterial;

	/** Blender 로 만든 건물 모델 (Tools/blender/make_buildings.ps1, D-24). 없으면 상자 조합으로 되돌아갑니다. */
	// Class: 0 상가 1 아파트 2 오피스 3 초고층 · 도시 양식(D-26) 4 런던 테라스 5 뉴욕 브라운스톤 6 뉴욕 벽돌 고층(아르데코) 7 신고전 석조
	struct FBuildingModel { UStaticMesh* Mesh = nullptr; double Height = 0.0; int32 Class = 0; };
	enum : int32 { ClassShop = 0, ClassApt = 1, ClassOffice = 2, ClassTower = 3, ClassTerrace = 4, ClassBrownstone = 5, ClassDeco = 6, ClassClassic = 7 };
	/** 도시 양식 외벽 색 (실제 사진 참고) — 없으면 false */
	bool StyleWallColor(int32 Class, FRandomStream& Stream, FLinearColor& Out) const;
	TArray<FBuildingModel> BuildingModels;
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMesh>> BuildingModelRefs;
	void LoadBuildingModels();
	/** 모델 하나로 건물을 세웁니다. 맞는 모델이 없으면 false. */
	bool AddBuildingModel(const FLinearColor& RowColor, const FVector2D& Center, double Foot, double H, double Yaw, FRandomStream& Stream, bool& bOutPlaced);

	// ── 지형 꾸미기 (2026-12-03, D-25) — FPGMapDressing.cpp ──
	enum class ESurface : uint8 { Water, Urban, Natural };
	struct FAreaSurface { TArray<FVector2D> Poly; FVector2D EllipseC = FVector2D::ZeroVector, EllipseR = FVector2D::ZeroVector; double RiverHalfPx = -1.0; ESurface Type = ESurface::Urban; bool Contains(const FVector2D& Px) const; };
	TArray<FAreaSurface> AreaSurfaces;
	ESurface BaseSurface = ESurface::Urban;
	/** 도시 맵 (Box 건물 군집이 있는 맵) — 도로망·가로수·공원 */
	bool bUrbanMap = false;
	/** 그 지점의 지표 (나중 Area 행이 위) */
	ESurface SurfaceAt(const FVector2D& Px) const;
	static ESurface SurfaceOfColor(const FLinearColor& C, bool bUrban);
	void CollectSurfaces();
	/** 공원 블록 (건물 없음, 잔디 + 나무) */
	bool IsParkBlock(const FIntPoint& Block) const;
	/** 블록 안 건물 자리 (겹침 방지, m) */
	TMap<FIntPoint, TArray<FBox2D>> Occupied;
	/** Occupied 와 같은 순서의 건물 높이 (m) — 전체 지도를 입체로 그릴 때 (D-70) */
	TMap<FIntPoint, TArray<float>> OccupiedHeights;

	enum ETree : int32 { TreeBroad, TreeConifer, TreeAcacia, TreeBush, TreeCount };
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMesh>> TreeMeshes;
	void LoadTreeMeshes();
	/** 나무 하나. Base = 밑동 (cm), Scale = 모델 대비 배율. 모델이 없으면 아무것도 안 합니다. */
	void AddTree(int32 Type, const FVector& Base, double Scale, const FLinearColor& Color, FRandomStream& Stream);
	/** 선분 A→B 를 따라 옆으로 Offset(cm) 떨어진 띠 상자 (강변 둔치·도로 등). */
	void AddStrip(UStaticMesh* Mesh, const FLinearColor& Color, const FVector2D& A, const FVector2D& B, double Offset, double Width, double TopZ, double Thick, double Pitch = 0.0);

	void DressCity(FRandomStream& Stream);
	/** 블록 채우기 — 가장자리 저층 상가, (서울) 아파트 단지. 큰 건물이 선 뒤 빈자리에. */
	int32 FillBlock(const FIntPoint& Block, FRandomStream& Stream);
	/** 모델 하나를 블록 안 지정 위치에 (겹치면 false). CenterM = m, Quarter = 90° 단위 회전. */
	bool PlaceModelAt(const FBuildingModel& Model, const FVector2D& CenterM, int32 Quarter, double Scale, const FLinearColor& Color, double GapM = 2.5);
	/** 블록 안쪽 채우기 (2026-12-04) — 가장자리만 채우면 블록 가운데가 맨땅으로 비어 보였습니다 */
	int32 FillBlockInterior(const FIntPoint& Block, bool bRowEdges, FRandomStream& Stream);
	bool IsOccupied(const FIntPoint& Block, const FVector2D& LocalM, double RadiusM) const;
	void DressNature(FRandomStream& Stream);
	void DressMountain(uint32 Seed, const FVector2D& P0, double Base, double W, double H, const FLinearColor& Color);
	void BuildRiverBanks(const TArray<FVector2D>& PtsPx, double HalfWidthM);
	void BuildShoreline(const TArray<FVector2D>& PolyPx);
	void BuildBridge(const FFPGMapLayoutRow& Row, const TArray<FVector2D>& Pts);
	/** 케냐 대지구대 단층애 — 평평한 대지 + 수직 암벽 + 너덜 사면 모델을 이어 붙임 (D-26). 모델이 없으면 false */
	bool BuildEscarpment(const FFPGMapLayoutRow& Row, const TArray<FVector2D>& Pts);

	// ── 우주 맵 (2026-12-05, D-36) — FPGMapSpace.cpp ──
	/** Zone/Space 행이 있는 맵: 대기·구름·안개 끄고 바닥 대신 보이지 않는 경계 */
	bool bSpaceMap = false;
	/** 데이터에 Zone/Space 행이 있는지 */
	bool DetectSpaceMap() const;
	/** 단일 메시 컴포넌트 (행성·고리 등 인스턴스가 필요 없는 큰 것). 그림자·충돌 없음 */
	class UStaticMeshComponent* AddSingleMesh(UStaticMesh* Mesh, const FTransform& Xf);
	/** 하늘·구름·안개·보조광·노출을 우주/행성 대기 중 하나로 맞춥니다 (맵을 바꿔도 되돌아가게) */
	void ApplySpaceEnvironment(bool bSpace);
	/** 바닥 대신: 보이지 않는 충돌 경계(Z=0) + 흐린 홀로그램 격자 */
	void BuildSpaceFloor();
	/** Zone/Space — 별 수천 개 + 항성 원반 */
	void BuildStarfield(const FFPGMapLayoutRow& Row);
	/** Zone/Nebula — 겹친 반투명 발광 구름 */
	void BuildNebula(const FFPGMapLayoutRow& Row);
	/** Zone/Planet — 거대 행성 (+고리) */
	void BuildPlanet(const FFPGMapLayoutRow& Row);
	/** Zone/Wreck — 중립 난파 정거장 (거점 아님) */
	void BuildWreck(const FFPGMapLayoutRow& Row);
	/** Zone/Boundary (우주) — 기둥 대신 여러 고도의 발광 표지 */
	void BuildSpaceBoundary(const FFPGMapLayoutRow& Row);
	/** Cluster/Asteroid — 다각형 띠 안에 소행성 (충돌 있음) */
	void BuildAsteroids(const FFPGMapLayoutRow& Row, FRandomStream& Stream);
	/** Landmark/Station — 대형 우주정거장 (팀전 거점 랜드마크). Count 0 = 고리형 전진 기지, 1 = 요새형 */
	void BuildStation(const FFPGMapLayoutRow& Row);
	/** 수평 고리 (정거장 거주 고리) — 상자 조각 */
	void AddFlatRing(const FLinearColor& Color, const FVector& Center, double Diameter, double Thickness, double Height, int32 Segments = 32);
	/** 보조광 (우주 맵에서만 켬) — 항성 반대쪽에서 아주 약한 푸른 빛. 그림자 없음 */
	UPROPERTY(Transient) TObjectPtr<class UDirectionalLightComponent> SpaceFill;

	UPROPERTY(Transient) TArray<TObjectPtr<UActorComponent>> Generated;
	UPROPERTY(Transient) TMap<FString, TObjectPtr<UInstancedStaticMeshComponent>> Batches;
	UPROPERTY(Transient) TMap<FString, TObjectPtr<UMaterialInstanceDynamic>> Materials;

	FPGMapLayout::FMapData Data;
	bool bHasStart = false;
	FVector StartLocation = FVector::ZeroVector;
	FRotator StartRotation = FRotator::ZeroRotator;
	FVector MapCenter = FVector::ZeroVector;
	FVector2D MapHalfExtent = FVector2D::ZeroVector;
	/** 두 팀 본부 위치 (월드 m, D-69) — SkipFarBlock */
	TArray<FVector2D> FarAxis;

	// 산포 회피용 캐시 (px)
	TArray<TPair<TArray<FVector2D>, double>> RiverLines;   // 중심선, 반폭(px)
	TArray<TPair<TArray<FVector2D>, double>> RouteLines;   // 경로, 비울 반폭(px)
	TArray<TPair<FVector2D, double>> KeepOut;              // 점, 반경(px)
	TArray<TArray<FVector2D>> ClearPolys;                  // 건물 금지 다각형(px)
};
