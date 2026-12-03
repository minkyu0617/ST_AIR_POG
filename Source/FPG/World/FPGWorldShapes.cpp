#include "World/FPGWorldShapes.h"

#include "Core/Visual/FPGMeshBuilder.h"
#include "Engine/StaticMesh.h"

namespace FPGWorldShapes
{
	namespace
	{
		float Hash2(int32 X, int32 Y, uint32 Seed)
		{
			uint32 H = (uint32)X * 374761393u + (uint32)Y * 668265263u + Seed * 2246822519u;
			H = (H ^ (H >> 13)) * 1274126177u;
			H ^= H >> 16;
			return (H & 0xFFFFFF) / float(0xFFFFFF);
		}

		float ValueNoise(float X, float Y, uint32 Seed)
		{
			const int32 IX = FMath::FloorToInt(X), IY = FMath::FloorToInt(Y);
			float FX = X - IX, FY = Y - IY;
			FX = FX * FX * (3.f - 2.f * FX);
			FY = FY * FY * (3.f - 2.f * FY);
			const float A = Hash2(IX, IY, Seed), B = Hash2(IX + 1, IY, Seed);
			const float C = Hash2(IX, IY + 1, Seed), D = Hash2(IX + 1, IY + 1, Seed);
			return FMath::Lerp(FMath::Lerp(A, B, FX), FMath::Lerp(C, D, FX), FY);
		}

		/** 능선 잡음 — 골짜기는 넓고 능선은 날카롭게 (1 − |2n−1|)². */
		float Ridged(float X, float Y, uint32 Seed)
		{
			float Sum = 0.f, Amp = 0.55f, Freq = 1.f, Norm = 0.f;
			for (int32 o = 0; o < 4; ++o)
			{
				const float N = 1.f - FMath::Abs(ValueNoise(X * Freq, Y * Freq, Seed + o * 101u) * 2.f - 1.f);
				Sum += N * N * Amp;
				Norm += Amp;
				Amp *= 0.5f;
				Freq *= 2.1f;
			}
			return Sum / Norm;
		}

		/** 산 높이 (단위 반지름 기준, 0~약 1). 바깥 가장자리는 0 으로 떨어져 지면과 만납니다. */
		float MountainHeight(float X, float Y, uint32 Seed)
		{
			const float R = FMath::Sqrt(X * X + Y * Y);
			if (R >= 1.f) { return 0.f; }
			// 봉우리를 중심에서 살짝 비껴 비대칭으로
			const float OX = (Hash2(1, 2, Seed) - 0.5f) * 0.25f, OY = (Hash2(3, 4, Seed) - 0.5f) * 0.25f;
			const float RP = FMath::Sqrt(FMath::Square(X - OX) + FMath::Square(Y - OY));
			const float Profile = FMath::Pow(FMath::Clamp(1.f - RP, 0.f, 1.f), 2.1f);   // 오목한 산기슭 — 넓게 퍼진 밑동, 뾰족한 정상
			const float Ridge = Ridged(X * 2.f + 7.f, Y * 2.f + 3.f, Seed);
			const float Edge = 1.f - FMath::SmoothStep(0.82f, 1.f, R);   // 가장자리는 0 (FMath::SmoothStep 은 A<B 만 받습니다)
			return Profile * (0.7f + 0.5f * Ridge) * Edge;
		}
	}

	UStaticMesh* GetMountain(uint32 Seed)
	{
		static TMap<uint32, UStaticMesh*> Cache;
		if (UStaticMesh** Found = Cache.Find(Seed)) { return *Found; }

		constexpr int32 Rings = 44, Segs = 112;
		constexpr float Radius = 50.f, Height = 100.f;
		auto Pos = [Seed](float X, float Y) { return FVector3f(X * Radius, Y * Radius, MountainHeight(X, Y, Seed) * Height); };

		TArray<FVector3f> P, N;
		TArray<FVector2f> UV;
		TArray<int32> Tris;
		auto Emit = [&](float X, float Y)
		{
			const float E = 0.004f;
			const FVector3f C = Pos(X, Y);
			const FVector3f DX = Pos(X + E, Y) - Pos(X - E, Y);
			const FVector3f DY = Pos(X, Y + E) - Pos(X, Y - E);
			FVector3f Nrm = FVector3f::CrossProduct(DX, DY).GetSafeNormal();
			if (Nrm.Z < 0.f) { Nrm = -Nrm; }
			P.Add(C); N.Add(Nrm); UV.Add(FVector2f(X * 0.5f + 0.5f, Y * 0.5f + 0.5f));
		};

		Emit(0.f, 0.f);   // 중심
		for (int32 r = 1; r <= Rings; ++r)
		{
			// 가장자리 쪽 링을 조금 더 촘촘히 — 산기슭 윤곽이 매끈하게
			const float T = FMath::Pow(r / float(Rings), 0.85f);
			for (int32 s = 0; s < Segs; ++s)
			{
				const float A = 2.f * PI * s / Segs;
				Emit(FMath::Cos(A) * T, FMath::Sin(A) * T);
			}
		}
		auto Idx = [](int32 r, int32 s) { return r == 0 ? 0 : 1 + (r - 1) * Segs + (s % Segs); };
		for (int32 s = 0; s < Segs; ++s) { Tris.Append({ 0, Idx(1, s), Idx(1, s + 1) }); }
		for (int32 r = 1; r < Rings; ++r)
		{
			for (int32 s = 0; s < Segs; ++s)
			{
				Tris.Append({ Idx(r, s), Idx(r + 1, s), Idx(r + 1, s + 1) });
				Tris.Append({ Idx(r, s), Idx(r + 1, s + 1), Idx(r, s + 1) });
			}
		}

		FFPGMeshBuilder B(1);
		B.AddMesh(0, P, N, UV, Tris);
		UStaticMesh* Mesh = B.Build(FString::Printf(TEXT("FPG_Mountain_%u"), Seed));
		Cache.Add(Seed, Mesh);
		return Mesh;
	}

	float SampleMountain(uint32 Seed, float X, float Y)
	{
		static TMap<uint32, float> Peak;
		float* Max = Peak.Find(Seed);
		if (!Max)
		{
			// 메시 바운드와 같은 최고점 — 촘촘히 훑어 찾습니다 (산마다 한 번)
			float Best = 0.01f;
			for (int32 i = -60; i <= 60; ++i)
			{
				for (int32 j = -60; j <= 60; ++j) { Best = FMath::Max(Best, MountainHeight(i / 60.f, j / 60.f, Seed)); }
			}
			Max = &Peak.Add(Seed, Best);
		}
		return MountainHeight(X, Y, Seed) / *Max;
	}

	UStaticMesh* GetPlatform()
	{
		static UStaticMesh* Cached = nullptr;
		if (Cached) { return Cached; }

		constexpr int32 K = 64;
		auto Ring = [](float R, float Z)
		{
			TArray<FVector3f> Out;
			for (int32 i = 0; i < K; ++i)
			{
				const float A = 2.f * PI * i / K;
				Out.Add(FVector3f(FMath::Cos(A) * R, FMath::Sin(A) * R, Z));
			}
			return Out;
		};

		FFPGMeshBuilder B(PlatCount);
		// 갑판 테두리 (윗면은 첫 링의 뚜껑 = 갑판)
		B.AddLoft(PlatHull, { Ring(1.f, 0.f), Ring(1.f, -0.012f) }, /*bCapFirst=*/true, false, PlatDeck);
		// 발광띠
		B.AddLoft(PlatTrim, { Ring(1.f, -0.012f), Ring(1.f, -0.032f) }, false, false);
		// 선체 — 아래로 좁아지는 역원뿔 (부유 섬 실루엣), 마지막은 엔진 블록
		B.AddLoft(PlatHull, {
			Ring(1.f, -0.032f), Ring(0.97f, -0.06f), Ring(0.86f, -0.1f), Ring(0.66f, -0.17f),
			Ring(0.46f, -0.26f), Ring(0.3f, -0.36f), Ring(0.18f, -0.45f), Ring(0.12f, -0.5f) },
			false, /*bCapLast=*/true);

		Cached = B.Build(TEXT("FPG_SkyPlatform"));
		return Cached;
	}
}
