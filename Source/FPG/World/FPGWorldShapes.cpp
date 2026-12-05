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

	UStaticMesh* GetAsteroid(uint32 Seed)
	{
		static TMap<uint32, UStaticMesh*> Cache;
		if (UStaticMesh** Found = Cache.Find(Seed)) { return *Found; }

		// 위경도 구를 3D 값 잡음으로 밀고 당깁니다 — 큰 덩어리 굴곡 + 잔 울퉁불퉁 + 몇 개의 움푹한 분화구.
		constexpr int32 Lat = 18, Lon = 28;
		auto Noise3 = [Seed](const FVector3f& D, float Freq, uint32 Salt)
		{
			// 세 평면 잡음의 평균 — 3D 잡음 대용 (메시 생성은 한 번뿐이라 품질보다 단순함)
			return (ValueNoise(D.X * Freq + 11.f, D.Y * Freq, Seed + Salt) + ValueNoise(D.Y * Freq, D.Z * Freq + 5.f, Seed + Salt + 7u)
				+ ValueNoise(D.Z * Freq + 3.f, D.X * Freq, Seed + Salt + 13u)) / 3.f;
		};
		// 분화구 3개 — 방향과 크기는 시드로
		TArray<TPair<FVector3f, float>> Craters;
		for (int32 c = 0; c < 3; ++c)
		{
			const float Th = Hash2(c, 1, Seed) * 2.f * PI, Ph = FMath::Acos(Hash2(c, 2, Seed) * 2.f - 1.f);
			Craters.Add({ FVector3f(FMath::Sin(Ph) * FMath::Cos(Th), FMath::Sin(Ph) * FMath::Sin(Th), FMath::Cos(Ph)), 0.25f + 0.25f * Hash2(c, 3, Seed) });
		}
		// 길쭉한 정도 — 감자 모양
		const FVector3f Stretch(1.f + 0.45f * Hash2(9, 1, Seed), 0.8f + 0.25f * Hash2(9, 2, Seed), 0.7f + 0.2f * Hash2(9, 3, Seed));
		auto Radius = [&](const FVector3f& D)
		{
			float R = 0.7f + 0.55f * Noise3(D, 1.6f, 0u) + 0.16f * Noise3(D, 4.5f, 31u) + 0.05f * Noise3(D, 11.f, 57u);
			for (const TPair<FVector3f, float>& C : Craters)
			{
				const float Dist = FMath::Acos(FMath::Clamp(FVector3f::DotProduct(D, C.Key), -1.f, 1.f));
				if (Dist < C.Value) { const float T = Dist / C.Value; R -= 0.12f * (1.f - T * T); }
			}
			return R;
		};
		auto Pos = [&](int32 i, int32 j)
		{
			const float Ph = PI * i / Lat, Th = 2.f * PI * j / Lon;
			const FVector3f D(FMath::Sin(Ph) * FMath::Cos(Th), FMath::Sin(Ph) * FMath::Sin(Th), FMath::Cos(Ph));
			return D * Radius(D) * Stretch;
		};

		TArray<FVector3f> P, N;
		TArray<FVector2f> UV;
		TArray<int32> Tris;
		for (int32 i = 0; i <= Lat; ++i)
		{
			for (int32 j = 0; j < Lon; ++j)
			{
				P.Add(Pos(i, j));
				UV.Add(FVector2f(j / float(Lon), i / float(Lat)));
			}
		}
		auto Idx = [](int32 i, int32 j) { return i * Lon + ((j + Lon) % Lon); };
		// 법선 — 이웃 점으로 (극점은 바깥 방향)
		for (int32 i = 0; i <= Lat; ++i)
		{
			for (int32 j = 0; j < Lon; ++j)
			{
				const FVector3f C = P[Idx(i, j)];
				FVector3f Nrm = C.GetSafeNormal();
				if (i > 0 && i < Lat)
				{
					const FVector3f T1 = P[Idx(i, j + 1)] - P[Idx(i, j - 1)];
					const FVector3f T2 = P[Idx(i + 1, j)] - P[Idx(i - 1, j)];
					FVector3f X = FVector3f::CrossProduct(T2, T1).GetSafeNormal();
					if (FVector3f::DotProduct(X, C) < 0.f) { X = -X; }
					if (!X.IsNearlyZero()) { Nrm = X; }
				}
				N.Add(Nrm);
			}
		}
		for (int32 i = 0; i < Lat; ++i)
		{
			for (int32 j = 0; j < Lon; ++j)
			{
				Tris.Append({ Idx(i, j), Idx(i + 1, j), Idx(i + 1, j + 1) });
				Tris.Append({ Idx(i, j), Idx(i + 1, j + 1), Idx(i, j + 1) });
			}
		}

		FFPGMeshBuilder B(1);
		B.AddMesh(0, P, N, UV, Tris);
		UStaticMesh* Mesh = B.Build(FString::Printf(TEXT("FPG_Asteroid_%u"), Seed));
		Cache.Add(Seed, Mesh);
		return Mesh;
	}

	UStaticMesh* GetAnnulus(float InnerRatio)
	{
		static TMap<int32, UStaticMesh*> Cache;
		const int32 Key = FMath::RoundToInt(InnerRatio * 1000.f);
		if (UStaticMesh** Found = Cache.Find(Key)) { return *Found; }

		constexpr int32 Segs = 128;
		FFPGMeshBuilder B(3);
		// 띠 경계 — 안쪽 · 가운데 두 줄 · 바깥 (띠 사이에 좁은 틈: 카시니 간극 비슷하게)
		const float R0 = InnerRatio, R3 = 1.f;
		const float Bands[3][2] = { { R0, R0 + (R3 - R0) * 0.42f }, { R0 + (R3 - R0) * 0.46f, R0 + (R3 - R0) * 0.78f }, { R0 + (R3 - R0) * 0.8f, R3 } };
		for (int32 s = 0; s < 3; ++s)
		{
			for (const float Up : { 1.f, -1.f })
			{
				TArray<FVector3f> P, N;
				TArray<FVector2f> UV;
				TArray<int32> Tris;
				for (int32 k = 0; k <= Segs; ++k)
				{
					const float A = 2.f * PI * k / Segs;
					const FVector3f D(FMath::Cos(A), FMath::Sin(A), 0.f);
					P.Add(D * Bands[s][0]); N.Add(FVector3f(0.f, 0.f, Up)); UV.Add(FVector2f(k / float(Segs), 0.f));
					P.Add(D * Bands[s][1]); N.Add(FVector3f(0.f, 0.f, Up)); UV.Add(FVector2f(k / float(Segs), 1.f));
				}
				for (int32 k = 0; k < Segs; ++k)
				{
					const int32 a = k * 2, b = a + 1, c = a + 2, d = a + 3;
					Tris.Append({ a, b, d });
					Tris.Append({ a, d, c });
				}
				B.AddMesh(s, P, N, UV, Tris);   // 감는 방향은 법선(Up) 쪽으로 자동
			}
		}
		UStaticMesh* Mesh = B.Build(FString::Printf(TEXT("FPG_Annulus_%d"), Key));
		Cache.Add(Key, Mesh);
		return Mesh;
	}
}
