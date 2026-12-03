// 실제 형태 랜드마크 · 다리 주탑 · 단층애 (2026-12-03, docs/14 D-26) — AFPGMapBlockout 의 일부.
//
// Tools/blender/make_landmarks.py 가 실제 사진을 참고해 만든 모델(/Game/FPG/Meshes/Landmarks/SM_FPG_LM_<데이터ID>)을
// DT_MapLayout 의 같은 ID 행 자리에 놓습니다. 모델이 없으면 예전 기본 도형으로 되돌아갑니다.
// 위치·높이·충돌은 데이터(게임 영향)를 그대로 따르고, 모양만 바꿉니다. 모델은 충돌이 없고,
// bObstacleCollision 이면 예전 기본 도형이 보이지 않는 충돌체로 남습니다.

#include "World/FPGMapBlockout.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Core/Visual/FPGMaterials.h"
#include "Engine/StaticMesh.h"

using namespace FPGMapLayout;

namespace FPGLandmarkLocal
{
	constexpr double M = 100.0;   // 1 m = 100 cm

	FVector2D Dir2D(const FVector2D& From, const FVector2D& To)
	{
		const FVector2D D = To - From;
		return D.IsNearlyZero() ? FVector2D(1.0, 0.0) : D.GetSafeNormal();
	}
	double YawOf(const FVector2D& Dir) { return FMath::RadiansToDegrees(FMath::Atan2(Dir.Y, Dir.X)); }

	/** 다른 행에 합쳐진 행 — 부모 모델이 있으면 따로 그리지 않습니다 (둥팡밍주의 구, 세인트 폴의 돔). */
	FName MergedInto(FName Id)
	{
		if (Id == TEXT("SH_PEARL_SPHERE_LOW") || Id == TEXT("SH_PEARL_SPHERE_HIGH")) { return TEXT("SH_PEARL_SHAFT"); }
		if (Id == TEXT("LDN_ST_PAULS_DOME")) { return TEXT("LDN_ST_PAULS"); }
		return NAME_None;
	}

	/**
	 * 모델의 "데이터 높이"에 해당하는 실제 높이(m). 없으면 모델 전체 높이.
	 * 데이터 Height 가 건물 일부만 뜻하는 행 — 국회의사당은 몸체 30 m(빅토리아 타워 98 m 는 위로 솟음),
	 * 세인트 폴은 몸체 60 m(돔은 따로 55 m 행), 경복궁은 전각 25 m.
	 */
	double RefHeightMeters(FName Id)
	{
		if (Id == TEXT("LDN_PARLIAMENT")) { return 30.0; }
		if (Id == TEXT("LDN_ST_PAULS")) { return 60.0; }
		if (Id == TEXT("SEL_GYEONGBOKGUNG")) { return 25.0; }
		return 0.0;
	}

	double ModelTopCm(const UStaticMesh* Mesh)
	{
		const FBoxSphereBounds B = Mesh->GetBounds();
		return B.Origin.Z + B.BoxExtent.Z;
	}
	double ModelBottomCm(const UStaticMesh* Mesh)
	{
		const FBoxSphereBounds B = Mesh->GetBounds();
		return B.Origin.Z - B.BoxExtent.Z;
	}
}

using namespace FPGLandmarkLocal;

UStaticMesh* AFPGMapBlockout::LoadLandmark(const FString& Name)
{
	const FName Key(*Name);
	if (TObjectPtr<UStaticMesh>* Found = LandmarkMeshes.Find(Key)) { return *Found; }
	const FString Path = FString::Printf(TEXT("/Game/FPG/Meshes/Landmarks/SM_FPG_LM_%s.SM_FPG_LM_%s"), *Name, *Name);
	UStaticMesh* Mesh = Cast<UStaticMesh>(StaticLoadObject(UStaticMesh::StaticClass(), nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet));
	LandmarkMeshes.Add(Key, Mesh);   // 없음(nullptr)도 기억 — 매번 찾지 않게
	return Mesh;
}

void AFPGMapBlockout::AddLandmarkModel(UStaticMesh* Mesh, const FLinearColor& Color, const FLinearColor& Accent, const FVector& Origin, double Scale, double YawDeg)
{
	TGuardValue<uint8> G(CurrentKind, LandmarkKind);
	TGuardValue<FLinearColor> A(LandmarkAccent, Accent);
	GetBatch(Mesh, Color, false)->AddInstance(FTransform(FRotator(0.0, YawDeg, 0.0), Origin, FVector(Scale)), /*bWorldSpace=*/false);
}

bool AFPGMapBlockout::BuildLandmarkModel(const FFPGMapLayoutRow& Row, const FVector2D& P0, double Base, double W, double H)
{
	const FLinearColor Color = ParseColor(Row.Color, FLinearColor::White);

	// 합쳐진 행: 부모 모델이 있으면 모양은 건너뛰고 (충돌체·라벨만)
	const FName Parent = MergedInto(CurrentRowId);
	if (!Parent.IsNone() && LoadLandmark(Parent.ToString()))
	{
		if (bObstacleCollision)
		{
			TGuardValue<uint8> G(CurrentKind, ColliderKind);
			UStaticMesh* Prim = Row.Shape == TEXT("Sphere") ? SphereMesh.Get() : (Row.Shape == TEXT("Cylinder") ? CylinderMesh.Get() : CubeMesh.Get());
			AddShape(Prim, Color, P0, Base, FVector(W, W, FMath::Max(H, W)), 0.0);
			if (UInstancedStaticMeshComponent* C = GetBatch(Prim, Color, false)) { C->SetVisibility(false); C->SetCastShadow(false); }
		}
		if (!Row.Label.IsEmpty()) { AddLabel(Row.Label, FVector(P0, Base + H + 30.0 * M), FLinearColor::White); }
		return true;
	}

	UStaticMesh* Mesh = CurrentRowId.IsNone() ? nullptr : LoadLandmark(CurrentRowId.ToString());
	if (!Mesh) { return false; }

	// 배율: 데이터 높이 / 모델의 기준 높이 (보통 1 — 모델이 실제 치수라서)
	const double RefCm = RefHeightMeters(CurrentRowId) > 0.0 ? RefHeightMeters(CurrentRowId) * M : ModelTopCm(Mesh);
	const double Scale = (H > 0.0 && RefCm > 0.0) ? H / RefCm : 1.0;

	// 둥팡밍주 구 색 = 구 행의 색 (분홍)
	FLinearColor Accent = Color;
	for (int32 i = 0; i < Data.RowIds.Num(); ++i)
	{
		if (MergedInto(Data.RowIds[i]) == CurrentRowId) { Accent = ParseColor(Data.Rows[i].Color, Color); break; }
	}
	AddLandmarkModel(Mesh, Color, Accent, FVector(P0, Base), Scale, 0.0);

	if (bObstacleCollision)
	{
		// 예전 기본 도형을 보이지 않는 충돌체로 (데이터가 정한 충돌 — 모델 모양으로 바꾸는 것은 플레이테스트 후 결정, D-26 미결정)
		TGuardValue<uint8> G(CurrentKind, ColliderKind);
		UStaticMesh* Prim = CubeMesh;
		if (Row.Shape == TEXT("Cylinder")) { Prim = CylinderMesh; }
		if (Row.Shape == TEXT("Cone"))     { Prim = ConeMesh; }
		if (Row.Shape == TEXT("Sphere"))   { Prim = SphereMesh; }
		const double Depth = (Row.Shape == TEXT("Box") && Row.Count > 0) ? Row.Count * M : W;
		AddShape(Prim, Color, P0, Base, FVector(W, Depth, H), 0.0);
		if (UInstancedStaticMeshComponent* C = GetBatch(Prim, Color, false)) { C->SetVisibility(false); C->SetCastShadow(false); }
	}
	const double TopCm = ModelTopCm(Mesh) * Scale;
	LandmarkSpots.Add({ FVector(P0, Base), TopCm });
	AddLabel(Row.Label, FVector(P0, Base + FMath::Max(H, TopCm) + 30.0 * M), FLinearColor::White);
	return true;
}

bool AFPGMapBlockout::BuildEscarpment(const FFPGMapLayoutRow& Row, const TArray<FVector2D>& Pts)
{
	UStaticMesh* Mesh = LoadLandmark(TEXT("KE_Escarpment"));
	if (!Mesh || Pts.Num() < 2) { return false; }

	// 짝 절벽(다른 Wall 행) 쪽으로 암벽 면을 돌립니다 — 대지구대 동·서 벽, 헬스게이트 협곡 양쪽.
	auto Centroid = [this](const TArray<FVector2D>& P)
	{
		FVector2D C = FVector2D::ZeroVector;
		for (const FVector2D& Q : P) { C += PxToWorld(Q); }
		return C / FMath::Max(1, P.Num());
	};
	const FVector2D Mine = Centroid(Pts);
	FVector2D Partner = Mine;
	double Best = TNumericLimits<double>::Max();
	for (int32 i = 0; i < Data.Rows.Num(); ++i)
	{
		const FFPGMapLayoutRow& Other = Data.Rows[i];
		if (Other.Kind != KindWall || (Data.RowIds.IsValidIndex(i) && Data.RowIds[i] == CurrentRowId)) { continue; }
		TArray<FVector2D> OP;
		if (!ParsePoints(Other.Points, OP)) { continue; }
		const FVector2D C = Centroid(OP);
		const double D = FVector2D::Distance(C, Mine);
		if (D < Best && D > 1.0) { Best = D; Partner = C; }
	}

	// 실제 사진(헬스게이트): 평평한 꼭대기 초원, 붉은 주상절리 암벽, 아래 초록 너덜 사면
	const FLinearColor Grass(0.24f, 0.25f, 0.11f), Rock(0.42f, 0.22f, 0.11f);
	const double S = FMath::Max(0.2, (double)Row.Height / 100.0);   // 모델 기준 높이 100 m
	const FBoxSphereBounds B = Mesh->GetBounds();
	const double UnitLen = B.BoxExtent.X * 2.0;                       // 100 m (cm)
	for (int32 i = 0; i + 1 < Pts.Num(); ++i)
	{
		const FVector2D A = PxToWorld(Pts[i]), Bw = PxToWorld(Pts[i + 1]);
		const double Len = FVector2D::Distance(A, Bw);
		const FVector2D Dir = Dir2D(A, Bw), Nrm(-Dir.Y, Dir.X);
		// 모델의 암벽 면은 언리얼 로컬 −Y — 돌린 뒤 월드 −Nrm. 짝 쪽을 보게 필요하면 180° 돌립니다.
		const bool bFlip = FVector2D::DotProduct(Partner - (A + Bw) * 0.5, -Nrm) < 0.0;
		const double Yaw = YawOf(Dir) + (bFlip ? 180.0 : 0.0);
		const int32 N = FMath::Max(1, FMath::CeilToInt(Len / (UnitLen * S)));
		const double Piece = Len / N;
		for (int32 p = 0; p < N; ++p)
		{
			const FVector2D C = A + Dir * (Piece * (p + 0.5));
			TGuardValue<uint8> G(CurrentKind, LandmarkKind);
			TGuardValue<FLinearColor> Ac(LandmarkAccent, Rock);
			GetBatch(Mesh, Grass, false)->AddInstance(
				FTransform(FRotator(0.0, Yaw, 0.0), FVector(C, -2.0 * M), FVector(Piece / UnitLen * 1.06, S, S)), false);
		}
	}
	return true;
}
