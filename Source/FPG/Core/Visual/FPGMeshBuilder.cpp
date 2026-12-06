#include "Core/Visual/FPGMeshBuilder.h"

#include "Engine/StaticMesh.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"

namespace
{
	FVector3f Centroid(const TArray<FVector3f>& Ring)
	{
		FVector3f C = FVector3f::ZeroVector;
		for (const FVector3f& P : Ring) { C += P; }
		return Ring.Num() > 0 ? C / Ring.Num() : C;
	}

	/** 언리얼 메시의 앞면 = (B−A)×(C−A) 방향. */
	FVector3f FaceNormal(const FVector3f& A, const FVector3f& B, const FVector3f& C)
	{
		return FVector3f::CrossProduct(B - A, C - A);
	}
}

FFPGMeshBuilder::FFPGMeshBuilder(int32 NumSections)
{
	Sections.SetNum(FMath::Max(1, NumSections));
}

int32 FFPGMeshBuilder::AddVertex(int32 Section, const FVector3f& P, const FVector3f& N, const FVector2f& UV)
{
	FSection& S = Sections[Section];
	S.P.Add(P);
	S.N.Add(N.GetSafeNormal());
	S.UV.Add(UV);
	return S.P.Num() - 1;
}

int32 FFPGMeshBuilder::NumTriangles() const
{
	int32 T = 0;
	for (const FSection& S : Sections) { T += S.I.Num() / 3; }
	return T;
}

void FFPGMeshBuilder::AddLoft(int32 Section, const TArray<TArray<FVector3f>>& Rings, bool bCapFirst, bool bCapLast, int32 CapSection)
{
	if (!Sections.IsValidIndex(Section) || Rings.Num() < 2) { return; }
	const int32 K = Rings[0].Num();
	if (K < 3) { return; }
	for (const TArray<FVector3f>& R : Rings) { if (R.Num() != K) { return; } }
	const int32 Cap = Sections.IsValidIndex(CapSection) ? CapSection : Section;

	// 1) 링 중심에서 바깥쪽이 앞면이 되도록 감는 방향 결정
	TArray<FVector3f> Centers;
	for (const TArray<FVector3f>& R : Rings) { Centers.Add(Centroid(R)); }
	double Vote = 0.0;
	for (int32 r = 0; r + 1 < Rings.Num(); ++r)
	{
		for (int32 j = 0; j < K; ++j)
		{
			const FVector3f& A = Rings[r][j];
			const FVector3f& B = Rings[r + 1][j];
			const FVector3f& C = Rings[r + 1][(j + 1) % K];
			Vote += FVector3f::DotProduct(FaceNormal(A, B, C), A - Centers[r]);
		}
	}
	const bool bFlip = Vote < 0.0;

	// 2) 정점 공유 + 면 법선 누적 → 매끈한 음영
	TArray<FVector3f> Acc;
	Acc.Init(FVector3f::ZeroVector, Rings.Num() * K);
	auto Idx = [K](int32 r, int32 j) { return r * K + (j % K); };
	TArray<int32> Tris;
	for (int32 r = 0; r + 1 < Rings.Num(); ++r)
	{
		for (int32 j = 0; j < K; ++j)
		{
			int32 Q[2][3] = { { Idx(r, j), Idx(r + 1, j), Idx(r + 1, j + 1) }, { Idx(r, j), Idx(r + 1, j + 1), Idx(r, j + 1) } };
			for (auto& T : Q)
			{
				if (bFlip) { Swap(T[1], T[2]); }
				const FVector3f& A = Rings[T[0] / K][T[0] % K];
				const FVector3f& B = Rings[T[1] / K][T[1] % K];
				const FVector3f& C = Rings[T[2] / K][T[2] % K];
				const FVector3f Fn = FaceNormal(A, B, C);
				for (const int32 v : T) { Acc[v] += Fn; }
				Tris.Append(T, 3);
			}
		}
	}
	const int32 Base = Sections[Section].P.Num();
	for (int32 r = 0; r < Rings.Num(); ++r)
	{
		for (int32 j = 0; j < K; ++j)
		{
			AddVertex(Section, Rings[r][j], Acc[Idx(r, j)], FVector2f((float)j / K, (float)r / (Rings.Num() - 1)));
		}
	}
	for (const int32 t : Tris) { Sections[Section].I.Add(Base + t); }

	// 3) 뚜껑 — 로프트 축 바깥쪽
	if (bCapFirst) { AddCap(Cap, Rings[0], Centers[0] - Centers[1]); }
	if (bCapLast) { AddCap(Cap, Rings.Last(), Centers.Last() - Centers[Centers.Num() - 2]); }
}

void FFPGMeshBuilder::AddCap(int32 Section, const TArray<FVector3f>& Ring, const FVector3f& Outward)
{
	FVector3f N = Outward.GetSafeNormal();
	if (N.IsNearlyZero())
	{
		// 축 길이가 0 이면 고리 자체의 면 방향
		N = FaceNormal(Ring[0], Ring[1], Ring[2]).GetSafeNormal();
	}
	AddFlatPolygon(Section, Ring, N);
}

void FFPGMeshBuilder::AddFlatPolygon(int32 Section, const TArray<FVector3f>& Loop, const FVector3f& Normal)
{
	if (!Sections.IsValidIndex(Section) || Loop.Num() < 3) { return; }
	const FVector3f N = Normal.GetSafeNormal();
	const FVector3f C = Centroid(Loop);
	const int32 Center = AddVertex(Section, C, N, FVector2f(0.5f, 0.5f));
	TArray<int32> Rim;
	for (const FVector3f& P : Loop) { Rim.Add(AddVertex(Section, P, N, FVector2f(0.5f, 0.5f))); }
	for (int32 j = 0; j < Loop.Num(); ++j)
	{
		int32 A = Center, B = Rim[j], Cc = Rim[(j + 1) % Loop.Num()];
		if (FVector3f::DotProduct(FaceNormal(C, Loop[j], Loop[(j + 1) % Loop.Num()]), N) < 0.f) { Swap(B, Cc); }
		Sections[Section].I.Append({ A, B, Cc });
	}
}

void FFPGMeshBuilder::AddExtrudedPolygon(int32 Section, const TArray<FVector3f>& Loop, const FVector3f& Normal, float Depth)
{
	if (Loop.Num() < 3) { return; }
	const FVector3f N = Normal.GetSafeNormal();
	TArray<FVector3f> Top;
	for (const FVector3f& P : Loop) { Top.Add(P + N * Depth); }
	AddFlatPolygon(Section, Top, N);
	AddFlatPolygon(Section, Loop, -N);

	// 옆면 — 모서리마다 평평한 사각형 (각진 양각 느낌)
	const FVector3f C = Centroid(Loop);
	for (int32 j = 0; j < Loop.Num(); ++j)
	{
		const FVector3f& A = Loop[j];
		const FVector3f& B = Loop[(j + 1) % Loop.Num()];
		const FVector3f Mid = (A + B) * 0.5f;
		FVector3f Side = FVector3f::CrossProduct(B - A, N).GetSafeNormal();
		if (FVector3f::DotProduct(Side, Mid - C) < 0.f) { Side = -Side; }
		const int32 a = AddVertex(Section, A, Side, FVector2f(0, 0));
		const int32 b = AddVertex(Section, B, Side, FVector2f(1, 0));
		const int32 c = AddVertex(Section, B + N * Depth, Side, FVector2f(1, 1));
		const int32 d = AddVertex(Section, A + N * Depth, Side, FVector2f(0, 1));
		int32 T[2][3] = { { a, b, c }, { a, c, d } };
		if (FVector3f::DotProduct(FaceNormal(A, B, B + N * Depth), Side) < 0.f)
		{
			Swap(T[0][1], T[0][2]);
			Swap(T[1][1], T[1][2]);
		}
		Sections[Section].I.Append(T[0], 3);
		Sections[Section].I.Append(T[1], 3);
	}
}

void FFPGMeshBuilder::AddMesh(int32 Section, const TArray<FVector3f>& P, const TArray<FVector3f>& N, const TArray<FVector2f>& UV, const TArray<int32>& Tris, bool bReverseWinding)
{
	if (!Sections.IsValidIndex(Section) || P.Num() != N.Num() || P.Num() != UV.Num()) { return; }
	const int32 Base = Sections[Section].P.Num();
	for (int32 v = 0; v < P.Num(); ++v) { AddVertex(Section, P[v], N[v], UV[v]); }
	for (int32 t = 0; t + 2 < Tris.Num(); t += 3)
	{
		int32 A = Tris[t], B = Tris[t + 1], C = Tris[t + 2];
		const FVector3f Avg = N[A] + N[B] + N[C];
		if (FVector3f::DotProduct(FaceNormal(P[A], P[B], P[C]), Avg) < 0.f) { Swap(B, C); }
		if (bReverseWinding) { Swap(B, C); }
		Sections[Section].I.Append({ Base + A, Base + B, Base + C });
	}
}

UStaticMesh* FFPGMeshBuilder::Build(const FString& Name) const
{
	FMeshDescription Desc;
	FStaticMeshAttributes Attr(Desc);
	Attr.Register();

	TVertexAttributesRef<FVector3f> Pos = Attr.GetVertexPositions();
	TVertexInstanceAttributesRef<FVector3f> Nrm = Attr.GetVertexInstanceNormals();
	TVertexInstanceAttributesRef<FVector3f> Tan = Attr.GetVertexInstanceTangents();
	TVertexInstanceAttributesRef<float> Sign = Attr.GetVertexInstanceBinormalSigns();
	TVertexInstanceAttributesRef<FVector2f> UVs = Attr.GetVertexInstanceUVs();
	TPolygonGroupAttributesRef<FName> Slots = Attr.GetPolygonGroupMaterialSlotNames();

	UStaticMesh* Mesh = NewObject<UStaticMesh>(GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UStaticMesh::StaticClass(), FName(*Name)), RF_Transient);

	for (int32 s = 0; s < Sections.Num(); ++s)
	{
		const FSection& S = Sections[s];
		const FName Slot(*FString::Printf(TEXT("S%d"), s));
		const FPolygonGroupID Group = Desc.CreatePolygonGroup();
		Slots[Group] = Slot;
		Mesh->GetStaticMaterials().Add(FStaticMaterial(nullptr, Slot, Slot));

		TArray<FVertexInstanceID> Inst;
		Inst.Reserve(S.P.Num());
		for (int32 v = 0; v < S.P.Num(); ++v)
		{
			const FVertexID V = Desc.CreateVertex();
			Pos[V] = S.P[v];
			const FVertexInstanceID I = Desc.CreateVertexInstance(V);
			const FVector3f N = S.N[v];
			const FVector3f Ref = FMath::Abs(N.Z) < 0.9f ? FVector3f::UpVector : FVector3f::ForwardVector;
			Nrm[I] = N;
			Tan[I] = FVector3f::CrossProduct(Ref, N).GetSafeNormal();
			Sign[I] = 1.f;
			UVs.Set(I, 0, S.UV[v]);
			Inst.Add(I);
		}
		for (int32 t = 0; t + 2 < S.I.Num(); t += 3)
		{
			Desc.CreateTriangle(Group, { Inst[S.I[t]], Inst[S.I[t + 1]], Inst[S.I[t + 2]] });
		}
	}

	UStaticMesh::FBuildMeshDescriptionsParams Params;
	Params.bBuildSimpleCollision = false;
	Params.bFastBuild = true;
	Params.bAllowCpuAccess = false;
	Mesh->BuildFromMeshDescriptions({ &Desc }, Params);
	Mesh->AddToRoot();
	return Mesh;
}
