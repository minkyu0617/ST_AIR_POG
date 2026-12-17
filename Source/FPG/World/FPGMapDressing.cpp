// 지형 꾸미기 (2026-12-03, docs/14 D-25) — AFPGMapBlockout 의 일부.
//
// 블록아웃(건물·강·랜드마크)이 다 선 뒤에 "땅이 땅답게" 보이도록 채웁니다.
// - 도심: 도로망은 지면 재질이 그리고(FPGRoadGrid), 여기서는 공원 블록·대로 가로수
// - 물가: 강 제방·둔치 공원·강변도로, 섬(뉴욕) 호안
// - 다리: 교각·난간·가로등·현수교 주탑과 케이블
// - 산: 경사면 숲 (수목한계선 위는 바위·눈)
// - 자연 지면: 사바나 아카시아·덤불, 도시 안 녹지(센트럴파크 등) 나무
// 치수·밀도는 아트 값이라 코드에 둡니다 (P5 는 밸런스 수치 대상).

#include "World/FPGMapBlockout.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Core/Visual/FPGMaterials.h"
#include "Engine/StaticMesh.h"
#include "World/FPGRoadGrid.h"
#include "World/FPGWorldShapes.h"

using namespace FPGMapLayout;

namespace
{
	constexpr double M = 100.0;   // 1 m = 100 cm

	using EKind = FPGMaterials::EKind;
	uint8 K(EKind Kind) { return static_cast<uint8>(Kind); }

	FVector2D Dir2D(const FVector2D& From, const FVector2D& To)
	{
		const FVector2D D = To - From;
		return D.IsNearlyZero() ? FVector2D(1.0, 0.0) : D.GetSafeNormal();
	}

	double YawOf(const FVector2D& Dir) { return FMath::RadiansToDegrees(FMath::Atan2(Dir.Y, Dir.X)); }

	float Hash2(int32 X, int32 Y, uint32 Seed)
	{
		uint32 H = (uint32)X * 374761393u + (uint32)Y * 668265263u + Seed * 2246822519u;
		H = (H ^ (H >> 13)) * 1274126177u;
		H ^= H >> 16;
		return (H & 0xFFFFFF) / float(0xFFFFFF);
	}

	/** 부드러운 값 잡음 (0~1) — 숲·덤불을 군락으로 */
	float Noise(double X, double Y, uint32 Seed)
	{
		const int32 IX = FMath::FloorToInt(X), IY = FMath::FloorToInt(Y);
		float FX = float(X - IX), FY = float(Y - IY);
		FX = FX * FX * (3.f - 2.f * FX);
		FY = FY * FY * (3.f - 2.f * FY);
		return FMath::Lerp(FMath::Lerp(Hash2(IX, IY, Seed), Hash2(IX + 1, IY, Seed), FX),
			FMath::Lerp(Hash2(IX, IY + 1, Seed), Hash2(IX + 1, IY + 1, Seed), FX), FY);
	}

	// 나무 색 — 배치 수를 줄이려고 몇 가지로 고정 (재질이 나무마다 톤을 더 흔듭니다)
	const FLinearColor StreetGreen(0.16f, 0.27f, 0.1f);
	const FLinearColor ParkGreen(0.15f, 0.25f, 0.09f);
	const FLinearColor ForestGreen(0.09f, 0.16f, 0.07f);
	const FLinearColor SavannaOlive(0.24f, 0.27f, 0.11f);
	const FLinearColor BushDry(0.26f, 0.25f, 0.12f);
	const FLinearColor Concrete(0.38f, 0.37f, 0.35f);
	const FLinearColor Asphalt(0.06f, 0.063f, 0.068f);
	const FLinearColor Lawn(0.17f, 0.27f, 0.1f);
}

// ─────────────────────────────────────────────────────────────
// 지표 지도 — 물 · 도심 · 자연
// ─────────────────────────────────────────────────────────────

bool AFPGMapBlockout::FAreaSurface::Contains(const FVector2D& Px) const
{
	if (RiverHalfPx >= 0.0) { return DistanceToPolyline(Px, Poly) <= RiverHalfPx; }
	if (EllipseR.X > 0.0)
	{
		const double X = (Px.X - EllipseC.X) / EllipseR.X, Y = (Px.Y - EllipseC.Y) / FMath::Max(EllipseR.Y, 0.01);
		return X * X + Y * Y <= 1.0;
	}
	return Poly.Num() >= 3 && PointInPolygon(Px, Poly);
}

AFPGMapBlockout::ESurface AFPGMapBlockout::SurfaceOfColor(const FLinearColor& C, bool bUrban)
{
	// 시안(sRGB) 색으로 판단 — 청록·파랑 = 물, 확실한 초록 = 녹지, 나머지 = 도시 맵이면 시가지
	const FColor S = C.ToFColor(true);
	if (S.B > S.G * 1.05f && S.G > S.R * 1.1f) { return ESurface::Water; }
	if (!bUrban) { return ESurface::Natural; }
	if (S.G > S.R * 1.15f && S.G > S.B * 1.15f) { return ESurface::Natural; }
	return ESurface::Urban;
}

void AFPGMapBlockout::CollectSurfaces()
{
	AreaSurfaces.Reset();
	bUrbanMap = false;
	for (const FFPGMapLayoutRow& Row : Data.Rows)
	{
		if (Row.Kind == KindCluster && (Row.Shape == TEXT("Box") || Row.Shape.IsNone())) { bUrbanMap = true; }
	}
	BaseSurface = SurfaceOfColor(Data.GroundColor, bUrbanMap);

	for (const FFPGMapLayoutRow& Row : Data.Rows)
	{
		if (Row.Kind != KindArea) { continue; }
		TArray<FVector2D> Pts;
		ParsePoints(Row.Points, Pts);   // 실패해도 층 번호를 맞추려고 자리는 남깁니다
		FAreaSurface& A = AreaSurfaces.AddDefaulted_GetRef();
		const FLinearColor Color = ParseColor(Row.Color);
		A.Type = SurfaceOfColor(Color, bUrbanMap);
		if (Row.Shape == TEXT("River"))
		{
			A.Poly = Pts;
			A.RiverHalfPx = MetersToPx(Row.Width * 0.5);
			A.Type = ESurface::Water;
		}
		else if (Row.Shape == TEXT("Ellipse") && Pts.Num() >= 2)
		{
			A.EllipseC = Pts[0];
			A.EllipseR = Pts[1];
		}
		else if (Row.Shape == TEXT("Polygon"))
		{
			A.Poly = Pts;
		}
	}
}

AFPGMapBlockout::ESurface AFPGMapBlockout::SurfaceAt(const FVector2D& Px) const
{
	for (int32 i = AreaSurfaces.Num() - 1; i >= 0; --i)
	{
		if (AreaSurfaces[i].Contains(Px)) { return AreaSurfaces[i].Type; }
	}
	return BaseSurface;
}

bool AFPGMapBlockout::IsParkBlock(const FIntPoint& Block) const
{
	return bUrbanMap && FPGRoadGrid::BlockHash(Block, 11u) < 0.07f;
}

// ─────────────────────────────────────────────────────────────
// 나무
// ─────────────────────────────────────────────────────────────

void AFPGMapBlockout::LoadTreeMeshes()
{
	if (TreeMeshes.Num() == TreeCount) { return; }
	TreeMeshes.Reset();
	static const TCHAR* Names[TreeCount] = { TEXT("Broad"), TEXT("Conifer"), TEXT("Acacia"), TEXT("Bush") };
	for (const TCHAR* N : Names)
	{
		const FString Path = FString::Printf(TEXT("/Game/FPG/Meshes/Props/SM_FPG_Tree_%s.SM_FPG_Tree_%s"), N, N);
		UStaticMesh* Mesh = Cast<UStaticMesh>(StaticLoadObject(UStaticMesh::StaticClass(), nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet));
		if (!Mesh) { TreeMeshes.Reset(); return; }   // 하나라도 없으면 나무를 심지 않습니다 (에셋 생성 전)
		TreeMeshes.Add(Mesh);
	}
}

void AFPGMapBlockout::AddTree(int32 Type, const FVector& Base, double Scale, const FLinearColor& Color, FRandomStream& Stream)
{
	if (TreeMeshes.Num() != TreeCount || !TreeMeshes.IsValidIndex(Type)) { return; }
	UStaticMesh* Mesh = TreeMeshes[Type];
	const FVector Size = Mesh->GetBounds().BoxExtent * 2.0 * Scale * FVector(Stream.FRandRange(0.9f, 1.1f), Stream.FRandRange(0.9f, 1.1f), 1.0);
	TGuardValue<uint8> G(CurrentKind, K(EKind::Foliage));
	AddShape(Mesh, Color, FVector2D(Base), Base.Z - 0.4 * M * Scale, Size, Stream.FRandRange(0.f, 360.f));
}

void AFPGMapBlockout::AddStrip(UStaticMesh* Mesh, const FLinearColor& Color, const FVector2D& A, const FVector2D& B,
	double Offset, double Width, double TopZ, double Thick, double Pitch)
{
	const FVector2D Dir = Dir2D(A, B);
	const FVector2D Nrm(-Dir.Y, Dir.X);
	const double Len = FVector2D::Distance(A, B);
	AddShape(Mesh, Color, (A + B) * 0.5 + Nrm * Offset, TopZ - Thick, FVector(Len * 1.03, Width, Thick), YawOf(Dir), false, Pitch);
}

// ─────────────────────────────────────────────────────────────
// 도심 — 공원 블록 · 대로 가로수
// ─────────────────────────────────────────────────────────────

void AFPGMapBlockout::DressCity(FRandomStream& Stream)
{
	using namespace FPGRoadGrid;
	// 캔버스 네 모서리를 격자 좌표(로컬)로 — 격자가 돌아가 있을 수 있습니다 (D-26)
	FBox2D Bounds(ForceInit);
	for (const FVector2D& Corner : { FVector2D(0.0, 0.0), FVector2D(Data.CanvasPx.X, 0.0), FVector2D(0.0, Data.CanvasPx.Y), Data.CanvasPx })
	{
		Bounds += ToLocal(PxToWorld(Corner) / M);
	}
	const double GridYaw = Current().AngleDeg;
	auto InCanvas = [this](const FVector2D& Px) { return Px.X >= 0.0 && Px.Y >= 0.0 && Px.X <= Data.CanvasPx.X && Px.Y <= Data.CanvasPx.Y; };
	// 도시 바닥 위 높이 — 가장 위 Area 의 윗면 (BuildArea 의 층 공식과 같음)
	auto TopAt = [this](const FVector2D& Px)
	{
		for (int32 i = AreaSurfaces.Num() - 1; i >= 0; --i)
		{
			if (AreaSurfaces[i].Contains(Px)) { return (0.5 + i * 0.4) * M; }
		}
		return 0.0;
	};
	const double OverlayZ = (0.5 + AreaSurfaces.Num() * 0.4 + 0.15) * M;   // 모든 Area 위

	int32 Parks = 0, Trees = 0, Fill = 0;

	// 1) 공원 블록 — 잔디 + 나무 무리 + 덤불
	const FIntPoint B0 = Block(Bounds.Min), B1 = Block(Bounds.Max);
	for (int32 bx = B0.X; bx <= B1.X; ++bx)
	{
		for (int32 by = B0.Y; by <= B1.Y; ++by)
		{
			const FIntPoint Blk(bx, by);
			if (!IsParkBlock(Blk)) { Fill += FillBlock(Blk, Stream); continue; }
			const FBox2D In = BlockInterior(Blk);
			const FVector2D CPx = Data.Frame.ToPx(ToWorld(In.GetCenter()) * M);
			if (!InCanvas(CPx) || SurfaceAt(CPx) != ESurface::Urban) { continue; }
			if (IsBlockedForScatter(CPx, MetersToPx(In.GetExtent().GetMax()))) { continue; }
			{
				TGuardValue<uint8> G(CurrentKind, K(EKind::Ground));
				AddShape(CubeMesh, Lawn, ToWorld(In.GetCenter()) * M, OverlayZ - 0.3 * M, FVector(In.GetSize().X * M, In.GetSize().Y * M, 0.3 * M), GridYaw);
			}
			++Parks;
			ParkBlocks.Add(Blk);   // 전체 지도에도 공원으로 (D-69)
			const int32 N = Stream.RandRange(14, 26);
			for (int32 i = 0; i < N; ++i)
			{
				// 가운데 십자 산책로는 비웁니다
				FVector2D P(Stream.FRandRange(In.Min.X + 4.0, In.Max.X - 4.0), Stream.FRandRange(In.Min.Y + 4.0, In.Max.Y - 4.0));
				if (FMath::Abs(P.X - In.GetCenter().X) < 5.0 || FMath::Abs(P.Y - In.GetCenter().Y) < 5.0) { continue; }
				const bool bBush = Stream.FRand() < 0.2f;
				AddTree(bBush ? TreeBush : (Stream.FRand() < 0.8f ? TreeBroad : TreeConifer), FVector(ToWorld(P) * M, OverlayZ),
					bBush ? Stream.FRandRange(0.9f, 1.4f) : Stream.FRandRange(0.9f, 1.4f), bBush ? BushDry : ParkGreen, Stream);
				++Trees;
			}
		}
	}

	// 2) 대로 가로수 — 양쪽 인도 가운데, 24 m 간격. 교차로·강·랜드마크 주변은 비웁니다.
	constexpr double Spacing = 24.0;
	for (int32 AxisIdx = 0; AxisIdx < 2; ++AxisIdx)
	{
		const double LoAcross = AxisIdx == 0 ? Bounds.Min.X : Bounds.Min.Y, HiAcross = AxisIdx == 0 ? Bounds.Max.X : Bounds.Max.Y;
		const double LoAlong = AxisIdx == 0 ? Bounds.Min.Y : Bounds.Min.X, HiAlong = AxisIdx == 0 ? Bounds.Max.Y : Bounds.Max.X;
		const int32 OtherAx = 1 - AxisIdx;
		for (int64 Kl = FMath::FloorToInt64(LoAcross / PitchOf(AxisIdx)) - 1; LineAt(Kl, AxisIdx) <= HiAcross; ++Kl)
		{
			if (!IsMajor(Kl, AxisIdx) || LineAt(Kl, AxisIdx) < LoAcross) { continue; }
			const double Off = RoadHalfOf(Kl, AxisIdx) + (WalkHalfOf(Kl, AxisIdx) - RoadHalfOf(Kl, AxisIdx)) * 0.5;
			for (double S = LoAlong + Stream.FRandRange(0.f, (float)Spacing); S < HiAlong; S += Spacing)
			{
				const FAxis Cross = Axis(S, OtherAx);
				if (Cross.Dist < Cross.WalkHalf + 5.0) { continue; }
				for (const double Side : { -1.0, 1.0 })
				{
					const double Across = LineAt(Kl, AxisIdx) + Side * Off;
					const FVector2D Pm = ToWorld(AxisIdx == 0 ? FVector2D(Across, S) : FVector2D(S, Across));
					const FVector2D Px = Data.Frame.ToPx(Pm * M);
					if (!InCanvas(Px) || SurfaceAt(Px) != ESurface::Urban || IsBlockedForScatter(Px, MetersToPx(4.0))) { continue; }
					AddTree(TreeBroad, FVector(Pm * M, TopAt(Px)), Stream.FRandRange(0.7f, 0.95f), StreetGreen, Stream);
					++Trees;
				}
			}
		}
	}
	UE_LOG(LogTemp, Log, TEXT("FPG 도심 꾸미기: 공원 %d 블록, 채움 건물 %d, 나무 %d 그루"), Parks, Fill, Trees);
}

bool AFPGMapBlockout::StyleWallColor(int32 Class, FRandomStream& Stream, FLinearColor& Out) const
{
	// 실제 사진 참고 외벽 색 (배치 수를 줄이려고 몇 가지로 고정)
	// 런던: 런던 스톡 벽돌(누런 갈색) · 붉은 벽돌 · 흰 스투코 / 뉴욕: 브라운스톤 · 붉은 벽돌 · 황갈 벽돌·석회암 / 와이탄: 화강암·석회암
	static const FLinearColor London[] = { FLinearColor(0.5f, 0.4f, 0.28f), FLinearColor(0.46f, 0.22f, 0.16f), FLinearColor(0.76f, 0.74f, 0.68f), FLinearColor(0.42f, 0.34f, 0.25f) };
	static const FLinearColor NewYork[] = { FLinearColor(0.32f, 0.2f, 0.15f), FLinearColor(0.44f, 0.22f, 0.16f), FLinearColor(0.58f, 0.48f, 0.36f), FLinearColor(0.66f, 0.62f, 0.54f) };
	static const FLinearColor Stone[] = { FLinearColor(0.66f, 0.62f, 0.54f), FLinearColor(0.58f, 0.55f, 0.5f), FLinearColor(0.72f, 0.68f, 0.6f) };
	switch (Class)
	{
	case ClassTerrace:    Out = London[Stream.RandRange(0, 3)]; return true;
	case ClassBrownstone: Out = NewYork[Stream.RandRange(0, 2)]; return true;
	case ClassDeco:       Out = NewYork[Stream.RandRange(1, 3)]; return true;
	case ClassClassic:    Out = Stone[Stream.RandRange(0, 2)]; return true;
	default:              return false;
	}
}

bool AFPGMapBlockout::IsOccupied(const FIntPoint& Blk, const FVector2D& LocalM, double RadiusM) const
{
	if (const TArray<FBox2D>* Taken = Occupied.Find(Blk))
	{
		const FBox2D Probe(LocalM - FVector2D(RadiusM), LocalM + FVector2D(RadiusM));
		for (const FBox2D& T : *Taken) { if (T.Intersect(Probe)) { return true; } }
	}
	return false;
}

bool AFPGMapBlockout::PlaceModelAt(const FBuildingModel& Model, const FVector2D& CenterM, int32 Quarter, double Scale, const FLinearColor& Color, double GapM)
{
	const FVector Ext = Model.Mesh->GetBounds().BoxExtent * Scale / M;   // m
	const FVector2D HalfM = (Quarter % 2 == 0) ? FVector2D(Ext.X, Ext.Y) : FVector2D(Ext.Y, Ext.X);
	// CenterM 은 격자 좌표(로컬 m, D-26)
	const FIntPoint Blk = FPGRoadGrid::Block(CenterM);
	const FBox2D In = FPGRoadGrid::BlockInterior(Blk).ExpandBy(-1.5);
	const FVector2D WorldM = FPGRoadGrid::ToWorld(CenterM);
	const FBox2D Foot(CenterM - HalfM, CenterM + HalfM);
	if (!In.IsInside(Foot.Min) || !In.IsInside(Foot.Max)) { return false; }
	const FBox2D Gap = Foot.ExpandBy(GapM);   // 줄집은 벽을 맞대도록 작게 (예전 2.5 m 면 하나 건너 하나씩 빠졌습니다)
	TArray<FBox2D>& Taken = Occupied.FindOrAdd(Blk);
	for (const FBox2D& T : Taken) { if (T.Intersect(Gap)) { return false; } }
	if (IsBlockedForScatter(Data.Frame.ToPx(WorldM * M), MetersToPx(HalfM.GetMax()))) { return false; }
	Taken.Add(Gap);
	OccupiedHeights.FindOrAdd(Blk).Add(float(Ext.Z * 2.0));
	TGuardValue<uint8> G(CurrentKind, K(EKind::Facade));
	AddShape(Model.Mesh, Color, WorldM * M, 0.0, Model.Mesh->GetBounds().BoxExtent * 2.0 * Scale, 90.0 * Quarter + FPGRoadGrid::Current().AngleDeg);
	return true;
}

bool AFPGMapBlockout::SkipFarBlock(const FIntPoint& Blk, const FVector2D& WorldM) const
{
	// 전투는 두 본부를 잇는 축 둘레에서 벌어집니다. 축에서 4 km 까지는 전부, 12 km 밖은 12% 만 채웁니다 (아트·성능 값).
	// 맵이 작으면(폭 25 km 이하) 예전처럼 전부 채웁니다.
	if (Data.CanvasPx.X * Data.Frame.MetersPerPx <= 25000.0) { return false; }
	if (FarAxis.Num() != 2) { return false; }
	const double D = DistanceToPolyline(WorldM, FarAxis);
	const double Keep = FMath::Lerp(1.0, 0.12, FMath::SmoothStep(4000.0, 12000.0, D));
	return FPGRoadGrid::BlockHash(Blk, 37u) > Keep;
}

int32 AFPGMapBlockout::FillBlock(const FIntPoint& Blk, FRandomStream& Stream)
{
	if (BuildingModels.Num() == 0) { return 0; }
	const FBox2D In = FPGRoadGrid::BlockInterior(Blk);
	const FVector2D CPx = Data.Frame.ToPx(FPGRoadGrid::ToWorld(In.GetCenter()) * M);
	if (CPx.X < 0.0 || CPx.Y < 0.0 || CPx.X > Data.CanvasPx.X || CPx.Y > Data.CanvasPx.Y) { return 0; }
	if (SurfaceAt(CPx) != ESurface::Urban) { return 0; }
	if (SkipFarBlock(Blk, FPGRoadGrid::ToWorld(In.GetCenter()))) { return 0; }

	TArray<const FBuildingModel*> Shops, Apts;
	// 가장자리 저층: 런던은 벽돌 테라스, 뉴욕은 브라운스톤 줄집 — 벽을 맞대고 이어짐 (D-26, 실제 사진 참고)
	const int32 EdgeClass = MapId == TEXT("MAP_LONDON") ? ClassTerrace : (MapId == TEXT("MAP_NEW_YORK") ? ClassBrownstone : ClassShop);
	for (const FBuildingModel& B : BuildingModels)
	{
		if (B.Class == EdgeClass) { Shops.Add(&B); }
		if (B.Class == 1) { Apts.Add(&B); }
	}
	if (Shops.Num() == 0) { for (const FBuildingModel& B : BuildingModels) { if (B.Class == ClassShop) { Shops.Add(&B); } } }
	const bool bRow = Shops.Num() > 0 && Shops[0]->Class != ClassShop;
	// 외벽 색 — 콘크리트·베이지·회백 몇 가지 (배치 수 절약)
	static const FLinearColor Walls[] = { FLinearColor(0.52f, 0.5f, 0.47f), FLinearColor(0.6f, 0.55f, 0.48f), FLinearColor(0.46f, 0.46f, 0.48f), FLinearColor(0.68f, 0.66f, 0.62f) };
	int32 Placed = 0;

	// (서울) 아파트 단지 — 판상형 동이 같은 방향으로 줄지어
	if (MapId == TEXT("MAP_SEOUL") && Apts.Num() > 0 && FPGRoadGrid::BlockHash(Blk, 23u) < 0.22f)
	{
		const bool bAlongX = FPGRoadGrid::BlockHash(Blk, 29u) < 0.5f;
		const int32 Quarter = bAlongX ? 1 : 0;   // 긴 변이 블록의 긴 축을 따라
		const double Step = 34.0;
		const double Lo = (bAlongX ? In.Min.X : In.Min.Y) + 12.0, Hi = (bAlongX ? In.Max.X : In.Max.Y) - 12.0;
		const FLinearColor White(0.8f, 0.78f, 0.74f);
		for (double T = Lo; T <= Hi; T += Step)
		{
			const FBuildingModel* A = Apts[Stream.RandRange(0, Apts.Num() - 1)];
			const FVector2D C = bAlongX ? FVector2D(T, In.GetCenter().Y + Stream.FRandRange(-8.f, 8.f)) : FVector2D(In.GetCenter().X + Stream.FRandRange(-8.f, 8.f), T);
			Placed += PlaceModelAt(*A, C, Quarter, Stream.FRandRange(0.85f, 1.1f), White) ? 1 : 0;
		}
		// 동 사이 단지 조경 (실제 단지 사진: 동 사이 나무·놀이터)
		const double OverlayZ = (0.5 + AreaSurfaces.Num() * 0.4 + 0.15) * M;
		for (int32 i = 0; i < 40; ++i)
		{
			const FVector2D P(Stream.FRandRange(In.Min.X + 4.0, In.Max.X - 4.0), Stream.FRandRange(In.Min.Y + 4.0, In.Max.Y - 4.0));
			if (IsOccupied(Blk, P, 2.0) || IsBlockedForScatter(Data.Frame.ToPx(FPGRoadGrid::ToWorld(P) * M), MetersToPx(4.0))) { continue; }
			AddTree(Stream.FRand() < 0.7f ? TreeBroad : TreeConifer, FVector(FPGRoadGrid::ToWorld(P) * M, OverlayZ), Stream.FRandRange(0.7f, 1.05f), ParkGreen, Stream);
		}
		return Placed;
	}

	// 가장자리 저층 상가 — 블록 둘레를 따라 (도로 쪽으로 면함)
	if (Shops.Num() == 0) { return 0; }
	for (int32 Edge = 0; Edge < 4; ++Edge)
	{
		const bool bX = Edge < 2;                         // X 축을 따라가는 변
		const double Fixed = bX ? (Edge == 0 ? In.Min.Y : In.Max.Y) : (Edge == 2 ? In.Min.X : In.Max.X);
		// 줄집: X 변이 모서리까지, Y 변은 모서리 줄집 깊이만큼 비켜서 시작 (겹쳐서 빠지지 않게)
		const double Lo = (bX ? In.Min.X : In.Min.Y) + (bRow && !bX ? 13.0 : 0.0), Hi = (bX ? In.Max.X : In.Max.Y) - (bRow && !bX ? 13.0 : 0.0);
		double T = Lo + (bRow ? 1.0 : Stream.FRandRange(4.f, 14.f));
		while (T < Hi - 8.0)
		{
			const FBuildingModel* S = Shops[Stream.RandRange(0, Shops.Num() - 1)];
			const double Scale = bRow ? Stream.FRandRange(0.92f, 1.05f) : Stream.FRandRange(0.75f, 1.35f);
			const FVector Ext = S->Mesh->GetBounds().BoxExtent * Scale / M;
			const double Here = T + (bRow ? Ext.X : 0.0);
			T += bRow ? Ext.X * 2.0 + 0.4 : Stream.FRandRange(16.f, 24.f);
			if (Stream.FRand() < (bRow ? 0.04f : 0.1f)) { continue; }   // 빈 터·골목
			// 줄집은 정면(모델 로컬 +Y — Blender −Y 가 뒤집힘)이 도로를 보게
			const int32 Quarter = bRow ? (Edge == 0 ? 2 : (Edge == 1 ? 0 : (Edge == 2 ? 1 : 3))) : (bX ? 0 : 1);
			const double Inset = Ext.Y + 2.5;   // PlaceModelAt 이 인도에서 1.5 m 를 더 띄웁니다
			const double Sign = (Edge == 0 || Edge == 2) ? 1.0 : -1.0;
			const FVector2D C = bX ? FVector2D(Here, Fixed + Sign * Inset) : FVector2D(Fixed + Sign * Inset, Here);
			FLinearColor Wall = Walls[Stream.RandRange(0, 3)];
			StyleWallColor(S->Class, Stream, Wall);
			Placed += PlaceModelAt(*S, C, Quarter, Scale, Wall, bRow ? 0.2 : 1.5) ? 1 : 0;
		}
	}
	return Placed + FillBlockInterior(Blk, bRow, Stream);
}

int32 AFPGMapBlockout::FillBlockInterior(const FIntPoint& Blk, bool bRowEdges, FRandomStream& Stream)
{
	// 실제 사진 기준 블록 안쪽:
	//  런던 — 줄집 뒤 길쭉한 뒷마당(잔디·정원수) + 군데군데 맨션 블록
	//  뉴욕 — 블록이 꽉 참: 브라운스톤과 벽돌 고층(아르데코)
	//  서울·상하이 — 다가구·빌라(저층)가 빼곡, 사이사이 아파트·작은 오피스, 빈 곳은 나무
	const bool bLondon = MapId == TEXT("MAP_LONDON"), bNY = MapId == TEXT("MAP_NEW_YORK");
	TArray<const FBuildingModel*> Inner;
	for (const FBuildingModel& B : BuildingModels)
	{
		const bool bWant = bLondon ? (B.Class == ClassClassic)
			: bNY ? (B.Class == ClassBrownstone || B.Class == ClassDeco)
			: (B.Class == ClassShop || B.Class == ClassApt || (B.Class == ClassOffice && B.Height < 70.0));
		if (bWant) { Inner.Add(&B); }
	}
	const FBox2D In = FPGRoadGrid::BlockInterior(Blk);
	const FBox2D Core = In.ExpandBy(bRowEdges ? -15.0 : -12.0);
	if (Core.GetSize().X < 8.0 || Core.GetSize().Y < 8.0) { return 0; }
	const double OverlayZ = (0.5 + AreaSurfaces.Num() * 0.4 + 0.15) * M;
	static const FLinearColor Walls[] = { FLinearColor(0.52f, 0.5f, 0.47f), FLinearColor(0.6f, 0.55f, 0.48f), FLinearColor(0.46f, 0.46f, 0.48f), FLinearColor(0.68f, 0.66f, 0.62f), FLinearColor(0.56f, 0.42f, 0.34f) };
	if (bLondon)
	{
		TGuardValue<uint8> G(CurrentKind, K(EKind::Ground));
		AddShape(CubeMesh, Lawn, FPGRoadGrid::ToWorld(Core.GetCenter()) * M, OverlayZ - 0.3 * M,
			FVector(Core.GetSize().X * M, Core.GetSize().Y * M, 0.3 * M), FPGRoadGrid::Current().AngleDeg);
	}
	int32 Placed = 0;
	const double Step = bLondon ? 30.0 : 22.0;
	for (double X = Core.Min.X + Step * 0.5; X < Core.Max.X; X += Step)
	{
		for (double Y = Core.Min.Y + Step * 0.5; Y < Core.Max.Y; Y += Step)
		{
			const FVector2D C(X + Stream.FRandRange(-3.f, 3.f), Y + Stream.FRandRange(-3.f, 3.f));
			bool bBuilt = false;
			if (Inner.Num() > 0 && Stream.FRand() < (bLondon ? 0.25f : 0.9f))
			{
				for (int32 Try = 0; Try < 3 && !bBuilt; ++Try)
				{
					const FBuildingModel* Mdl = Inner[Stream.RandRange(0, Inner.Num() - 1)];
					FLinearColor Wall = Walls[Stream.RandRange(0, 4)];
					StyleWallColor(Mdl->Class, Stream, Wall);
					bBuilt = PlaceModelAt(*Mdl, C, Stream.RandRange(0, 3), Stream.FRandRange(0.75f, 1.1f), Wall, 1.5);
				}
			}
			if (bBuilt) { ++Placed; continue; }
			// 못 지은 자리는 정원수 몇 그루 (맨땅 대신)
			const int32 NT = bLondon ? Stream.RandRange(2, 4) : Stream.RandRange(1, 2);
			for (int32 t = 0; t < NT; ++t)
			{
				const FVector2D P = C + FVector2D(Stream.FRandRange(-Step * 0.4f, Step * 0.4f), Stream.FRandRange(-Step * 0.4f, Step * 0.4f));
				if (!Core.IsInside(P) || IsOccupied(Blk, P, 3.0)) { continue; }
				if (IsBlockedForScatter(Data.Frame.ToPx(FPGRoadGrid::ToWorld(P) * M), MetersToPx(4.0))) { continue; }   // 랜드마크(경복궁 등) 안은 비움
				AddTree(Stream.FRand() < 0.8f ? TreeBroad : TreeConifer, FVector(FPGRoadGrid::ToWorld(P) * M, OverlayZ), Stream.FRandRange(0.7f, 1.15f), ParkGreen, Stream);
			}
		}
	}
	return Placed;
}

// ─────────────────────────────────────────────────────────────
// 자연 지면 — 사바나 나무·덤불, 도시 안 녹지 나무
// ─────────────────────────────────────────────────────────────

void AFPGMapBlockout::DressNature(FRandomStream& Stream)
{
	if (TreeMeshes.Num() != TreeCount) { return; }
	const uint32 Seed = (uint32)Data.Seed;
	auto TopAt = [this](const FVector2D& Px)
	{
		for (int32 i = AreaSurfaces.Num() - 1; i >= 0; --i)
		{
			if (AreaSurfaces[i].Contains(Px)) { return (0.5 + i * 0.4) * M; }
		}
		return 0.0;
	};

	if (!bUrbanMap)
	{
		// 사바나: 아카시아는 띄엄띄엄 군락, 덤불은 더 촘촘히. 잡음으로 성긴 곳·빽빽한 곳을 나눕니다.
		const double AreaM2 = Data.CanvasPx.X * Data.CanvasPx.Y * FMath::Square(Data.Frame.MetersPerPx);
		// 2026-12-04: 사바나가 비어 보여 밀도를 올림 (마사이마라 사진 — 아카시아가 듬성듬성 이어지고 덤불이 깔림)
		const int32 NAcacia = FMath::Min(30000, int32(AreaM2 / 3200.0));
		const int32 NBush = FMath::Min(70000, int32(AreaM2 / 1300.0));
		int32 Placed = 0;
		for (int32 i = 0; i < (NAcacia + NBush) * 3 && Placed < NAcacia + NBush; ++i)
		{
			const FVector2D Px(Stream.FRandRange(0.f, (float)Data.CanvasPx.X), Stream.FRandRange(0.f, (float)Data.CanvasPx.Y));
			const FVector2D Pm = PxToWorld(Px) / M;
			const float Clump = Noise(Pm.X / 700.0, Pm.Y / 700.0, Seed) * 0.7f + Noise(Pm.X / 160.0, Pm.Y / 160.0, Seed + 9u) * 0.3f;
			if (Stream.FRand() > FMath::SmoothStep(0.3f, 0.75f, Clump)) { continue; }
			if (SurfaceAt(Px) != ESurface::Natural || IsBlockedForScatter(Px, MetersToPx(6.0))) { continue; }
			const bool bTree = Placed < NAcacia;
			AddTree(bTree ? TreeAcacia : TreeBush, FVector(Pm * M, TopAt(Px)),
				bTree ? Stream.FRandRange(0.8f, 1.5f) : Stream.FRandRange(0.8f, 1.6f), bTree ? SavannaOlive : BushDry, Stream);
			++Placed;
		}
		// 코피 (화강암 바위 언덕) — 사바나에 드문드문 솟은 둥근 바위 무더기 (세렝게티·마사이마라 사진)
		int32 Kopjes = 0;
		const FLinearColor Granite(0.36f, 0.31f, 0.25f), Granite2(0.42f, 0.37f, 0.3f);
		const int32 NKopje = FMath::Clamp(int32(AreaM2 / 400000.0), 20, 400);
		for (int32 i = 0; i < NKopje * 4 && Kopjes < NKopje; ++i)
		{
			const FVector2D Px(Stream.FRandRange(0.f, (float)Data.CanvasPx.X), Stream.FRandRange(0.f, (float)Data.CanvasPx.Y));
			if (SurfaceAt(Px) != ESurface::Natural || IsBlockedForScatter(Px, MetersToPx(40.0))) { continue; }
			const FVector2D Pm = PxToWorld(Px) / M;
			const int32 NB = Stream.RandRange(4, 11);
			TGuardValue<uint8> G(CurrentKind, K(EKind::Terrain));
			for (int32 b = 0; b < NB; ++b)
			{
				const double R = Stream.FRandRange(4.f, 16.f) * (b == 0 ? 1.6 : 1.0);
				const FVector2D Off(Stream.FRandRange(-22.f, 22.f), Stream.FRandRange(-22.f, 22.f));
				AddShape(SphereMesh, Stream.FRand() < 0.5f ? Granite : Granite2, (Pm + Off * (b == 0 ? 0.2 : 1.0)) * M, TopAt(Px) - R * 0.35 * M,
					FVector(R * 2.0, R * Stream.FRandRange(1.4f, 2.0f), R * Stream.FRandRange(0.9f, 1.4f)) * M, Stream.FRandRange(0.f, 360.f));
			}
			for (int32 t = 0; t < 3; ++t)
			{
				AddTree(TreeAcacia, FVector((Pm + FVector2D(Stream.FRandRange(-30.f, 30.f), Stream.FRandRange(-30.f, 30.f))) * M, TopAt(Px)), Stream.FRandRange(0.8f, 1.3f), SavannaOlive, Stream);
			}
			++Kopjes;
		}
		UE_LOG(LogTemp, Log, TEXT("FPG 자연 꾸미기: 나무·덤불 %d, 바위 언덕 %d"), Placed, Kopjes);
		return;
	}

	// 도시 안 녹지 (센트럴파크 등) — 활엽수 숲
	int32 Placed = 0;
	for (const FAreaSurface& A : AreaSurfaces)
	{
		if (A.Type != ESurface::Natural) { continue; }
		FBox2D Box(ForceInit);
		if (A.EllipseR.X > 0.0) { Box += A.EllipseC - A.EllipseR; Box += A.EllipseC + A.EllipseR; }
		for (const FVector2D& P : A.Poly) { Box += P; }
		if (!Box.bIsValid) { continue; }
		const double AreaM2 = Box.GetArea() * FMath::Square(Data.Frame.MetersPerPx);
		const int32 N = FMath::Clamp(int32(AreaM2 / 650.0), 10, 8000);
		for (int32 i = 0; i < N * 2; ++i)
		{
			const FVector2D Px(Stream.FRandRange(Box.Min.X, Box.Max.X), Stream.FRandRange(Box.Min.Y, Box.Max.Y));
			if (!A.Contains(Px) || SurfaceAt(Px) != ESurface::Natural) { continue; }
			const FVector2D Pm = PxToWorld(Px) / M;
			if (Noise(Pm.X / 120.0, Pm.Y / 120.0, Seed + 3u) < 0.35f) { continue; }   // 잔디밭 빈터
			AddTree(Stream.FRand() < 0.75f ? TreeBroad : TreeConifer, FVector(Pm * M, TopAt(Px)), Stream.FRandRange(0.9f, 1.5f), ParkGreen, Stream);
			++Placed;
		}
	}
	UE_LOG(LogTemp, Log, TEXT("FPG 녹지 나무: %d"), Placed);
}

// ─────────────────────────────────────────────────────────────
// 산 — 경사면 숲
// ─────────────────────────────────────────────────────────────

void AFPGMapBlockout::DressMountain(uint32 Seed, const FVector2D& P0, double Base, double W, double H, const FLinearColor& Color)
{
	if (TreeMeshes.Num() != TreeCount) { return; }
	FRandomStream Stream((int32)Seed);
	const double R = W * 0.5;
	const double AreaKm2 = PI * FMath::Square(R / (1000.0 * M));
	const int32 N = FMath::Clamp(int32(AreaKm2 * 1100.0), 150, 12000);

	// 숲의 높이 띠 — 케냐산은 산기슭 사바나 위 1.4~3.3 km 의 산지림, 나머지(서울 산)는 바위 봉우리 아래 전부
	const bool bAlpine = MapId == TEXT("MAP_KENYA");   // 만년설 고산 (SnowLineMeters 와 같은 기준)
	const double Lo = bAlpine ? 1400.0 * M : 0.0;
	const double Hi = bAlpine ? FMath::Min(3300.0 * M, H * 0.7) : H * 0.9;

	int32 Placed = 0;
	for (int32 i = 0; i < N * 3 && Placed < N; ++i)
	{
		const double Rr = FMath::Sqrt(Stream.FRand()) * 0.97;
		const double A = Stream.FRandRange(0.f, 2.f * PI);
		const float X = float(FMath::Cos(A) * Rr), Y = float(FMath::Sin(A) * Rr);
		const double Z = FPGWorldShapes::SampleMountain(Seed, X, Y) * H;
		if (Z < Lo || Z > Hi) { continue; }
		// 경사: 가파른 바위 사면은 비웁니다
		const float E = 0.01f;
		const double Gx = (FPGWorldShapes::SampleMountain(Seed, X + E, Y) - FPGWorldShapes::SampleMountain(Seed, X - E, Y)) * H / (2.0 * E * R);
		const double Gy = (FPGWorldShapes::SampleMountain(Seed, X, Y + E) - FPGWorldShapes::SampleMountain(Seed, X, Y - E)) * H / (2.0 * E * R);
		const double Slope = FMath::Sqrt(Gx * Gx + Gy * Gy);
		// 가파른 산(케냐산은 데이터상 높이/반지름이 3 이 넘습니다)은 기준을 산 평균 경사에 맞춥니다
		const double SlopeRef = FMath::Max(1.0, H / R * 0.8);
		if (Slope > 1.1 * SlopeRef || Stream.FRand() < Slope / SlopeRef * 0.5) { continue; }
		// 위로 갈수록 성기게, 군락은 잡음으로
		const double T = (Z - Lo) / FMath::Max(1.0, Hi - Lo);
		if (Stream.FRand() < T * 0.6) { continue; }
		if (Noise(X * 14.0, Y * 14.0, Seed) < 0.3f) { continue; }
		const FVector2D Pos = P0 + FVector2D(X, Y) * R;
		AddTree(Stream.FRand() < (bAlpine ? 0.5f : 0.55f) ? TreeConifer : TreeBroad, FVector(Pos, Base + Z),
			Stream.FRandRange(1.3f, 2.3f), ForestGreen, Stream);
		++Placed;
	}
}

// ─────────────────────────────────────────────────────────────
// 물가 — 강 제방·둔치·강변도로, 섬 호안
// ─────────────────────────────────────────────────────────────

void AFPGMapBlockout::BuildRiverBanks(const TArray<FVector2D>& PtsPx, double HalfWidthM)
{
	// 강가 단면 (물 가장자리부터): 제방 10 m · 둔치 공원 50 m · 강변도로 22 m — 건물은 RiverLines 여유(95 m) 밖
	const double Half = HalfWidthM * M;
	FRandomStream Stream(int32(HalfWidthM * 31.0) + PtsPx.Num());
	TArray<FVector2D> Pts;
	for (const FVector2D& P : PtsPx) { Pts.Add(PxToWorld(P)); }
	const double OverlayZ = (0.5 + AreaSurfaces.Num() * 0.4 + 0.1) * M;

	for (int32 i = 0; i + 1 < Pts.Num(); ++i)
	{
		const double Len = FVector2D::Distance(Pts[i], Pts[i + 1]);
		const int32 Pieces = FMath::Max(1, FMath::CeilToInt(Len / (140.0 * M)));
		for (int32 p = 0; p < Pieces; ++p)
		{
			const FVector2D A = FMath::Lerp(Pts[i], Pts[i + 1], double(p) / Pieces);
			const FVector2D B = FMath::Lerp(Pts[i], Pts[i + 1], double(p + 1) / Pieces);
			for (const double S : { -1.0, 1.0 })
			{
				{
					TGuardValue<uint8> G(CurrentKind, K(EKind::Facade));
					AddStrip(CubeMesh, Concrete, A, B, S * (Half + 5.0 * M), 10.0 * M, OverlayZ + 0.6 * M, 4.0 * M);
					AddStrip(CubeMesh, Asphalt, A, B, S * (Half + 71.0 * M), 22.0 * M, OverlayZ + 0.2 * M, 1.0 * M);
				}
				{
					TGuardValue<uint8> G(CurrentKind, K(EKind::Ground));
					AddStrip(CubeMesh, Lawn, A, B, S * (Half + 35.0 * M), 50.0 * M, OverlayZ, 1.0 * M);
				}
				// 둔치 나무 — 띄엄띄엄 무리
				const FVector2D Dir = Dir2D(A, B), Nrm(-Dir.Y, Dir.X);
				const double SegLen = FVector2D::Distance(A, B);
				for (double D = Stream.FRandRange(0.f, 30.f) * M; D < SegLen; D += Stream.FRandRange(18.f, 40.f) * M)
				{
					const FVector2D P = A + Dir * D + Nrm * S * (Half + Stream.FRandRange(18.f, 55.f) * M);
					const FVector2D Px = Data.Frame.ToPx(P);
					if (SurfaceAt(Px) == ESurface::Water) { continue; }
					AddTree(Stream.FRand() < 0.8f ? TreeBroad : TreeConifer, FVector(P, OverlayZ), Stream.FRandRange(0.9f, 1.3f), ParkGreen, Stream);
				}
			}
		}
	}
}

void AFPGMapBlockout::BuildShoreline(const TArray<FVector2D>& PolyPx)
{
	// 물 위 땅(뉴욕 섬) 가장자리 — 콘크리트 호안. 캔버스 테두리를 따라가는 변은 건너뜁니다.
	auto OnBorder = [this](const FVector2D& P)
	{
		return P.X <= 1.0 || P.Y <= 1.0 || P.X >= Data.CanvasPx.X - 1.0 || P.Y >= Data.CanvasPx.Y - 1.0;
	};
	const double TopZ = (0.5 + AreaSurfaces.Num() * 0.4 + 0.8) * M;
	TGuardValue<uint8> G(CurrentKind, K(EKind::Facade));
	for (int32 i = 0; i < PolyPx.Num(); ++i)
	{
		const FVector2D& PA = PolyPx[i];
		const FVector2D& PB = PolyPx[(i + 1) % PolyPx.Num()];
		if (OnBorder(PA) && OnBorder(PB)) { continue; }
		AddStrip(CubeMesh, Concrete, PxToWorld(PA), PxToWorld(PB), 0.0, 8.0 * M, TopZ, 6.0 * M);
	}
}

// ─────────────────────────────────────────────────────────────
// 다리
// ─────────────────────────────────────────────────────────────

void AFPGMapBlockout::BuildBridge(const FFPGMapLayoutRow& Row, const TArray<FVector2D>& Pts)
{
	const FLinearColor Color = ParseColor(Row.Color, FLinearColor::White);
	const FVector2D P0 = PxToWorld(Pts[0]), P1 = PxToWorld(Pts[1]);
	const FVector2D Dir = Dir2D(P0, P1), Nrm(-Dir.Y, Dir.X);
	const double Len = FVector2D::Distance(P0, P1);
	const double Yaw = YawOf(Dir);
	const double Deck = Row.Altitude * M;               // 노면 높이
	const double W = FMath::Max(10.0, (double)Row.Width) * M;
	const double H = Row.Height * M;                    // 주탑 높이 (0 = 거더교)
	const FVector2D Mid = (P0 + P1) * 0.5;
	const double Girder = 3.5 * M;

	// 상판 · 노면 · 난간 · 가로등
	AddShape(CubeMesh, Color, Mid, Deck - Girder, FVector(Len, W, Girder), Yaw);
	{
		TGuardValue<uint8> G(CurrentKind, K(EKind::Facade));
		AddShape(CubeMesh, Asphalt, Mid, Deck, FVector(Len, W * 0.84, 0.25 * M), Yaw);
		for (const double S : { -1.0, 1.0 })
		{
			AddShape(CubeMesh, Color * 0.9f, Mid + Nrm * S * (W * 0.5 - 0.4 * M), Deck, FVector(Len, 0.6 * M, 1.3 * M), Yaw);
			for (double D = 20.0 * M; D < Len - 10.0 * M; D += 45.0 * M)
			{
				AddShape(CubeMesh, FLinearColor(0.2f, 0.21f, 0.22f), P0 + Dir * D + Nrm * S * (W * 0.5 - 0.7 * M), Deck, FVector(0.4 * M, 0.4 * M, 9.0 * M), Yaw);
			}
		}
	}

	// 교각 — 쌍기둥 + 머리 보. 주탑이 있으면 주탑 사이 큰 경간은 비웁니다.
	const int32 Spans = FMath::Max(2, FMath::RoundToInt(Len / (110.0 * M)));
	for (int32 i = 1; i < Spans; ++i)
	{
		const double F = double(i) / Spans;
		if (H > 0.0 && F > 0.32 && F < 0.68) { continue; }
		const FVector2D C = P0 + Dir * Len * F;
		AddShape(CubeMesh, Color * 0.8f, C, Deck - Girder - 3.0 * M, FVector(6.0 * M, W * 0.95, 3.0 * M), Yaw);
		for (const double S : { -1.0, 1.0 })
		{
			AddShape(CylinderMesh, Color * 0.8f, C + Nrm * S * W * 0.3, -2.0 * M, FVector(5.0 * M, 5.0 * M, Deck - Girder - 1.0 * M), Yaw);
		}
	}

	if (H > 0.0)
	{
		// 다리 양식 (실제 사진 참고, D-26):
		// - 타워 브리지: 고딕 석탑 2 기가 가깝게, 탑 사이 위쪽 보행 통로 2 줄, 현수 사슬은 바깥 경간에만
		// - 난푸 대교: 사장교 — H 형 주탑에서 부채꼴 직선 케이블
		// - 그 밖(브루클린·조지 워싱턴): 현수교 — 주탑 모델(<ID>_Tower)이 있으면 그것으로
		const bool bTowerBridge = CurrentRowId == TEXT("LDN_TOWER_BRIDGE");
		const bool bStayed = CurrentRowId == TEXT("SH_NANPU_BRIDGE");
		const double FA = bTowerBridge ? 0.4 : 0.3, FB = bTowerBridge ? 0.6 : 0.7;
		const double CableOff = W * 0.5 + 1.0 * M;
		UStaticMesh* TowerMesh = CurrentRowId.IsNone() ? nullptr : LoadLandmark(CurrentRowId.ToString() + TEXT("_Tower"));
		for (const double F : { FA, FB })
		{
			const FVector2D C = P0 + Dir * Len * F;
			if (TowerMesh)
			{
				const FBoxSphereBounds TB = TowerMesh->GetBounds();
				const double TS = H / FMath::Max(1.0, TB.Origin.Z + TB.BoxExtent.Z);
				AddLandmarkModel(TowerMesh, Color, FLinearColor(1.f, 0.82f, 0.55f), FVector(C, 0.0), TS, Yaw);
				continue;
			}
			for (const double S : { -1.0, 1.0 })
			{
				AddShape(CubeMesh, Color, C + Nrm * S * CableOff, 0.0, FVector(7.0 * M, 5.0 * M, H), Yaw);
			}
			for (const double Hb : { 0.55, 0.96 })
			{
				AddShape(CubeMesh, Color, C, H * Hb - 4.0 * M, FVector(5.0 * M, CableOff * 2.0 + 5.0 * M, 4.0 * M), Yaw);
			}
		}
		if (bTowerBridge)
		{
			// 위쪽 보행 통로 (하늘색 철골)
			const FVector2D A = P0 + Dir * Len * FA, Bp = P0 + Dir * Len * FB;
			for (const double S : { -1.0, 1.0 })
			{
				AddShape(CubeMesh, Color, (A + Bp) * 0.5 + Nrm * S * W * 0.28, H * 0.68, FVector(FVector2D::Distance(A, Bp), 3.5 * M, 5.5 * M), Yaw);
			}
		}
		if (bStayed)
		{
			// 사장교 부채꼴 케이블 — 탑 위쪽에서 상판으로 곧게
			for (const double F : { FA, FB })
			{
				const FVector2D C = P0 + Dir * Len * F;
				for (const double S : { -1.0, 1.0 })
				{
					for (int32 k = 1; k <= 9; ++k)
					{
						for (const double Side : { -1.0, 1.0 })
						{
							const FVector Top(C + Nrm * S * CableOff, H * (0.96 - 0.035 * k));
							const FVector Dk(C + Dir * Side * Len * 0.2 * k / 9.0 + Nrm * S * CableOff, Deck + 1.0 * M);
							const FVector D = Dk - Top;
							AddShapeCentered(CubeMesh, Color * 0.9f, (Top + Dk) * 0.5, FVector(D.Size(), 0.5 * M, 0.5 * M), FRotationMatrix::MakeFromX(D).Rotator());
						}
					}
				}
			}
			AddLabel(Row.Label, FVector(Mid, Deck + FMath::Max(H, 40.0 * M) + 20.0 * M), FLinearColor::White);
			return;
		}
		const double CableTop = bTowerBridge ? H * 0.7 : H;   // 타워 브리지의 사슬은 보행 통로 높이에서 내려옵니다
		auto CableZ = [&](double F)
		{
			if (F < FA) { return FMath::Lerp(Deck + 2.0 * M, CableTop, F / FA); }
			if (F > FB) { return FMath::Lerp(CableTop, Deck + 2.0 * M, (F - FB) / (1.0 - FB)); }
			const double T = (F - FA) / (FB - FA) * 2.0 - 1.0;
			return Deck + 4.0 * M + (H - Deck - 4.0 * M) * T * T;
		};
		const int32 Segs = 48;
		for (const double S : { -1.0, 1.0 })
		{
			for (int32 i = 0; i < Segs; ++i)
			{
				const double Fa = double(i) / Segs, Fb = double(i + 1) / Segs;
				if (bTowerBridge && Fb > FA && Fa < FB) { continue; }   // 탑 사이엔 주케이블 없음 (보행 통로가 대신)
				const FVector A(P0 + Dir * Len * Fa + Nrm * S * CableOff, CableZ(Fa));
				const FVector B(P0 + Dir * Len * Fb + Nrm * S * CableOff, CableZ(Fb));
				const FVector D = B - A;
				AddShapeCentered(CubeMesh, Color * 0.85f, (A + B) * 0.5, FVector(D.Size() * 1.02, 1.0 * M, 1.0 * M), FRotationMatrix::MakeFromX(D).Rotator());
			}
			for (double D = 15.0 * M; D < Len - 15.0 * M; D += 15.0 * M)
			{
				const double F = D / Len;
				if (bTowerBridge && F > FA && F < FB) { continue; }   // 가운데는 도개교 — 행어 없음
				const double Top = CableZ(F);
				if (Top - Deck < 3.0 * M) { continue; }
				AddShape(CubeMesh, Color * 0.85f, P0 + Dir * D + Nrm * S * CableOff, Deck, FVector(0.3 * M, 0.3 * M, Top - Deck), Yaw);
			}
		}
	}
	AddLabel(Row.Label, FVector(Mid, Deck + FMath::Max(H, 40.0 * M) + 20.0 * M), FLinearColor::White);
}
