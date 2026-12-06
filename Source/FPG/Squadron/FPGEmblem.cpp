#include "Squadron/FPGEmblem.h"

#include "Core/Services/FPGDataRegistry.h"
#include "Core/Visual/FPGMeshBuilder.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "TextureResource.h"

DEFINE_LOG_CATEGORY_STATIC(LogFPGEmblem, Log, All);

// ─────────────────────────────────────────────────────────────
// 코드
// ─────────────────────────────────────────────────────────────

FString FFPGEmblem::ToCode() const
{
	if (!IsSet()) { return FString(); }
	return FString::Printf(TEXT("%s.%s.%s.%s.%s"), *Frame.ToString(), *Symbol.ToString(),
		*FieldColor.ToString(), *SymbolColor.ToString(), *RimColor.ToString());
}

bool FFPGEmblem::FromCode(const FString& Code, FFPGEmblem& Out)
{
	TArray<FString> Parts;
	Code.TrimStartAndEnd().ParseIntoArray(Parts, TEXT("."), /*CullEmpty=*/false);
	if (Parts.Num() != 5) { return false; }
	for (const FString& P : Parts)
	{
		// 데이터 ID 규칙 — 대문자 스네이크 (CLAUDE.md). URL 옵션에 실리므로 ? = & 공백을 막습니다.
		if (P.IsEmpty() || P.Len() > 32) { return false; }
		for (const TCHAR C : P)
		{
			if (!(FChar::IsUpper(C) || FChar::IsDigit(C) || C == TEXT('_'))) { return false; }
		}
	}
	Out.Frame = FName(*Parts[0]);
	Out.Symbol = FName(*Parts[1]);
	Out.FieldColor = FName(*Parts[2]);
	Out.SymbolColor = FName(*Parts[3]);
	Out.RimColor = FName(*Parts[4]);
	return true;
}

namespace FPGEmblem
{
	// ─────────────────────────────────────────────────────────
	// 도형
	// ─────────────────────────────────────────────────────────

	TArray<FPolygon> ParseShape(const FString& Shape)
	{
		TArray<FPolygon> Out;
		TArray<FString> Chunks;
		Shape.ParseIntoArray(Chunks, TEXT("/"), /*CullEmpty=*/true);
		for (FString Chunk : Chunks)
		{
			Chunk.TrimStartAndEndInline();
			FPolygon Poly;
			if (Chunk.StartsWith(TEXT("*"))) { Poly.bAccent = true; Chunk.RightChopInline(1); }
			TArray<FString> Nums;
			Chunk.ParseIntoArrayWS(Nums);
			for (int32 i = 0; i + 1 < Nums.Num(); i += 2)
			{
				Poly.Points.Add(FVector2f(FCString::Atof(*Nums[i]), FCString::Atof(*Nums[i + 1])));
			}
			if (Poly.Points.Num() >= 3) { Out.Add(MoveTemp(Poly)); }
		}
		return Out;
	}

	float SignedArea(const TArray<FVector2f>& P)
	{
		float A = 0.f;
		for (int32 i = 0, j = P.Num() - 1; i < P.Num(); j = i++) { A += P[j].X * P[i].Y - P[i].X * P[j].Y; }
		return A * 0.5f;
	}

	namespace
	{
		float Cross(const FVector2f& O, const FVector2f& A, const FVector2f& B)
		{
			return (A.X - O.X) * (B.Y - O.Y) - (A.Y - O.Y) * (B.X - O.X);
		}

		bool InTriangle(const FVector2f& P, const FVector2f& A, const FVector2f& B, const FVector2f& C)
		{
			const float D1 = Cross(A, B, P), D2 = Cross(B, C, P), D3 = Cross(C, A, P);
			return D1 >= 0.f && D2 >= 0.f && D3 >= 0.f;
		}

		/** 짝수-홀수 규칙 점 포함 판정. */
		bool Contains(const TArray<FVector2f>& Poly, float X, float Y)
		{
			bool bIn = false;
			for (int32 i = 0, j = Poly.Num() - 1; i < Poly.Num(); j = i++)
			{
				const FVector2f& A = Poly[i];
				const FVector2f& B = Poly[j];
				if ((A.Y > Y) != (B.Y > Y) && X < (B.X - A.X) * (Y - A.Y) / (B.Y - A.Y) + A.X) { bIn = !bIn; }
			}
			return bIn;
		}

		TArray<FVector2f> Inset(const TArray<FVector2f>& Poly, float Scale)
		{
			TArray<FVector2f> Out;
			Out.Reserve(Poly.Num());
			const FVector2f C(50.f, 50.f);
			for (const FVector2f& P : Poly) { Out.Add(C + (P - C) * Scale); }
			return Out;
		}

		/** 층별 다각형 (ELayer). 틀·문양 조각이 없으면 false. */
		bool BuildLayers(const FFPGEmblem& E, const UFPGDataRegistry* Reg, TArray<FPolygon> (&Out)[LayerCount])
		{
			const FFPGEmblemPartRow* Frame = Reg ? Reg->FindEmblemPart(E.Frame) : nullptr;
			const FFPGEmblemPartRow* Symbol = Reg ? Reg->FindEmblemPart(E.Symbol) : nullptr;
			if (!Frame || !Symbol) { return false; }
			for (const FPolygon& P : ParseShape(Frame->Shape))
			{
				Out[LayerRim].Add(P);
				FPolygon F;
				F.Points = Inset(P.Points, FieldInset);
				Out[LayerField].Add(MoveTemp(F));
			}
			const float SymbolScale = FMath::Clamp(Frame->SymbolScale, 0.3f, 1.f);
			for (const FPolygon& P : ParseShape(Symbol->Shape))
			{
				FPolygon S = P;
				S.Points = Inset(P.Points, SymbolScale);
				Out[P.bAccent ? LayerAccent : LayerSymbol].Add(MoveTemp(S));
			}
			return Out[LayerRim].Num() > 0;
		}
	}

	TArray<int32> Triangulate(const TArray<FVector2f>& InPoints)
	{
		TArray<int32> Tris;
		const int32 N = InPoints.Num();
		if (N < 3) { return Tris; }

		// 화면 좌표(y 아래)에서 반시계 = 수학 좌표 시계. Cross>0 를 볼록으로 쓰도록 방향을 맞춥니다.
		TArray<int32> V;
		V.Reserve(N);
		const bool bFlip = SignedArea(InPoints) < 0.f;
		for (int32 i = 0; i < N; ++i) { V.Add(bFlip ? N - 1 - i : i); }

		int32 Guard = 0;
		while (V.Num() > 3 && Guard++ < N * N)
		{
			bool bCut = false;
			for (int32 i = 0; i < V.Num(); ++i)
			{
				const int32 Ip = V[(i + V.Num() - 1) % V.Num()], Ic = V[i], In = V[(i + 1) % V.Num()];
				const FVector2f& A = InPoints[Ip];
				const FVector2f& B = InPoints[Ic];
				const FVector2f& C = InPoints[In];
				if (Cross(A, B, C) <= 1e-6f) { continue; }   // 오목하거나 일직선
				bool bEar = true;
				for (const int32 k : V)
				{
					if (k == Ip || k == Ic || k == In) { continue; }
					if (InTriangle(InPoints[k], A, B, C)) { bEar = false; break; }
				}
				if (!bEar) { continue; }
				Tris.Append({ Ip, Ic, In });
				V.RemoveAt(i);
				bCut = true;
				break;
			}
			if (!bCut) { break; }   // 퇴화 — 남은 점은 버립니다
		}
		if (V.Num() == 3) { Tris.Append({ V[0], V[1], V[2] }); }
		return Tris;
	}

	// ─────────────────────────────────────────────────────────
	// 검증 · 색
	// ─────────────────────────────────────────────────────────

	EFPGEmblemProblem Validate(const FFPGEmblem& E, const UFPGDataRegistry* Reg)
	{
		if (!E.IsSet() || E.FieldColor.IsNone() || E.SymbolColor.IsNone() || E.RimColor.IsNone()) { return EFPGEmblemProblem::Empty; }
		if (!Reg) { return EFPGEmblemProblem::UnknownPart; }
		const TPair<FName, const TCHAR*> Need[] = {
			{ E.Frame, TEXT("Frame") }, { E.Symbol, TEXT("Symbol") },
			{ E.FieldColor, TEXT("Color") }, { E.SymbolColor, TEXT("Color") }, { E.RimColor, TEXT("Color") } };
		for (const TPair<FName, const TCHAR*>& P : Need)
		{
			const FFPGEmblemPartRow* Row = Reg->FindEmblemPart(P.Key);
			if (!Row) { return EFPGEmblemProblem::UnknownPart; }
			if (Row->Kind != FName(P.Value)) { return EFPGEmblemProblem::WrongKind; }
		}
		// 바탕과 문양이 같은 색이면 문양이 사라집니다 — 멀리서 읽히는 것이 엠블럼의 목적.
		if (E.FieldColor == E.SymbolColor) { return EFPGEmblemProblem::SameColor; }
		return EFPGEmblemProblem::None;
	}

	FLinearColor PartColor(FName ColorId, const UFPGDataRegistry* Reg)
	{
		const FFPGEmblemPartRow* Row = Reg ? Reg->FindEmblemPart(ColorId) : nullptr;
		return (Row && Row->Color.Len() == 6) ? FLinearColor(FColor::FromHex(Row->Color)) : FLinearColor::White;
	}

	void LayerColors(const FFPGEmblem& E, const UFPGDataRegistry* Reg, FLinearColor (&Out)[LayerCount])
	{
		Out[LayerRim] = PartColor(E.RimColor, Reg);
		Out[LayerField] = PartColor(E.FieldColor, Reg);
		Out[LayerSymbol] = PartColor(E.SymbolColor, Reg);
		Out[LayerAccent] = PartColor(E.RimColor, Reg);
	}

	FFPGEmblem FromPreset(FName PresetId, const UFPGDataRegistry* Reg)
	{
		FFPGEmblem E;
		if (const FFPGSquadronPresetRow* Row = Reg ? Reg->FindSquadronPreset(PresetId) : nullptr)
		{
			E.Frame = Row->Frame;
			E.Symbol = Row->Symbol;
			E.FieldColor = Row->FieldColor;
			E.SymbolColor = Row->SymbolColor;
			E.RimColor = Row->RimColor;
		}
		return E;
	}

	// ─────────────────────────────────────────────────────────
	// 메시 · 그림
	// ─────────────────────────────────────────────────────────

	UStaticMesh* GetMesh(const FFPGEmblem& E, const UFPGDataRegistry* Reg)
	{
		// 모양만 메시에 굽습니다 (색은 재질). 그래서 키는 틀·문양.
		const FString Key = E.Frame.ToString() + TEXT("+") + E.Symbol.ToString();
		static TMap<FString, UStaticMesh*> Cache;
		if (UStaticMesh** Hit = Cache.Find(Key)) { return *Hit; }

		TArray<FPolygon> Layers[LayerCount];
		if (!BuildLayers(E, Reg, Layers)) { return nullptr; }

		// 층 간격 (cm, 100 cm 판 기준) — 기체 표면 위 첫 층도 조금 띄웁니다.
		const float Lift[LayerCount] = { 0.6f, 1.2f, 1.8f, 2.4f };
		FFPGMeshBuilder B(LayerCount);
		for (int32 L = 0; L < LayerCount; ++L)
		{
			for (const FPolygon& Poly : Layers[L])
			{
				const TArray<int32> Tris = Triangulate(Poly.Points);
				TArray<FVector3f> P, Nrm;
				TArray<FVector2f> UV;
				for (const FVector2f& Q : Poly.Points)
				{
					// 100×100 칸 (y 아래) → 앞면 +X, 오른쪽 +Y, 위 +Z, 가운데 원점
					P.Add(FVector3f(Lift[L], Q.X - 50.f, 50.f - Q.Y));
					Nrm.Add(FVector3f(1.f, 0.f, 0.f));
					UV.Add(Q / 100.f);
				}
				// 법선 쪽 감기로 만들면 언리얼에서 +X 쪽이 뒷면이 되어 엠블럼이 바깥에서 안 보였습니다 (2026-12-06 로컬 확인) — 감는 방향만 반대로.
				B.AddMesh(L, P, Nrm, UV, Tris, /*bReverseWinding=*/true);
			}
		}
		UStaticMesh* Mesh = B.Build(FString::Printf(TEXT("SM_FPG_Emblem_%s"), *Key.Replace(TEXT("+"), TEXT("_"))));
		Cache.Add(Key, Mesh);
		return Mesh;
	}

	UTexture2D* GetTexture(const FFPGEmblem& E, const UFPGDataRegistry* Reg, int32 Size)
	{
		Size = FMath::Clamp(Size, 16, 512);
		const FString Key = FString::Printf(TEXT("%s@%d"), *E.ToCode(), Size);
		static TMap<FString, UTexture2D*> Cache;
		if (UTexture2D** Hit = Cache.Find(Key)) { return *Hit; }

		TArray<FPolygon> Layers[LayerCount];
		if (!BuildLayers(E, Reg, Layers)) { return nullptr; }
		FLinearColor Colors[LayerCount];
		LayerColors(E, Reg, Colors);
		FColor Srgb[LayerCount];
		for (int32 L = 0; L < LayerCount; ++L) { Srgb[L] = Colors[L].ToFColor(true); }

		// 2×2 표본 — 가장자리 부드럽게. 위 층이 아래 층을 덮습니다.
		TArray<FColor> Pixels;
		Pixels.SetNumZeroed(Size * Size);
		const float Cell = 100.f / Size;
		for (int32 y = 0; y < Size; ++y)
		{
			for (int32 x = 0; x < Size; ++x)
			{
				float R = 0, G = 0, Bl = 0, A = 0;
				for (int32 s = 0; s < 4; ++s)
				{
					const float Px = (x + 0.25f + 0.5f * (s & 1)) * Cell;
					const float Py = (y + 0.25f + 0.5f * (s >> 1)) * Cell;
					int32 Top = -1;
					for (int32 L = LayerCount - 1; L >= 0 && Top < 0; --L)
					{
						for (const FPolygon& Poly : Layers[L]) { if (Contains(Poly.Points, Px, Py)) { Top = L; break; } }
					}
					if (Top >= 0) { R += Srgb[Top].R; G += Srgb[Top].G; Bl += Srgb[Top].B; A += 1.f; }
				}
				if (A > 0.f)
				{
					// 덮인 표본 평균 색 + 덮인 비율 알파 (곱해지지 않은 알파)
					Pixels[y * Size + x] = FColor(uint8(R / A), uint8(G / A), uint8(Bl / A), uint8(255.f * A / 4.f));
				}
			}
		}

		UTexture2D* Tex = UTexture2D::CreateTransient(Size, Size, PF_B8G8R8A8, FName(*FString::Printf(TEXT("T_FPG_Emblem_%d"), Cache.Num())));
		if (!Tex) { return nullptr; }
		Tex->SRGB = true;
		Tex->Filter = TF_Bilinear;
		Tex->LODGroup = TEXTUREGROUP_UI;
		if (FTexturePlatformData* PD = Tex->GetPlatformData())
		{
			FTexture2DMipMap& Mip = PD->Mips[0];
			void* Data = Mip.BulkData.Lock(LOCK_READ_WRITE);
			FMemory::Memcpy(Data, Pixels.GetData(), Pixels.Num() * sizeof(FColor));
			Mip.BulkData.Unlock();
		}
		Tex->UpdateResource();
		Tex->AddToRoot();
		Cache.Add(Key, Tex);
		return Tex;
	}
}
