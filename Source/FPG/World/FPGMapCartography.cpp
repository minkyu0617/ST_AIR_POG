#include "World/FPGMapCartography.h"

#include "Async/ParallelFor.h"
#include "World/FPGMapBlockout.h"
#include "World/FPGMapLayout.h"
#include "World/FPGWorldShapes.h"

namespace
{
	struct FRgb
	{
		float R = 0.f, G = 0.f, B = 0.f;
		constexpr FRgb() = default;
		constexpr FRgb(uint32 Hex) : R(float((Hex >> 16) & 255)), G(float((Hex >> 8) & 255)), B(float(Hex & 255)) {}
		void Mix(const FRgb& C, float A) { R += (C.R - R) * A; G += (C.G - G) * A; B += (C.B - B) * A; }
		void Mul(float K) { R *= K; G *= K; B *= K; }
	};

	// 지도 색 (sRGB) — 밝은 종이색 땅, 흰 골목, 노란 큰길, 주황 강변도로
	constexpr FRgb Land(0xEFECE5), LandOut(0xE3E0D8), City(0xEAE7DF), Apt(0xF4ECD8), Park(0xC3E3B0), Bank(0xC9E6B8);
	constexpr FRgb Water(0xA6D0EE), Shore(0x86B8DC);
	constexpr FRgb Lane(0xFFFFFF), LaneEdge(0xD3CFC5), Street(0xFFFFFF), StreetEdge(0xBDB8AC);
	constexpr FRgb Arterial(0xFFE48C), ArterialEdge(0xD9AE4B), Express(0xFFB85C), ExpressEdge(0xCC7D22);
	constexpr FRgb House(0xD8D3C8), HouseEdge(0xB3AC9E), Sight(0xE6D2B0), SightEdge(0xB39768);
	constexpr FRgb HillLow(0xC9E4B8), HillHigh(0x9DC58B);
	// 사바나 · 우주
	constexpr FRgb Savanna(0xEFE3C0), Rift(0xE3CD9C), RockLow(0xDCCB98), RockHigh(0xB89B6C), Snow(0xFFFFFF), Cliff(0xC49A63), CliffEdge(0x94693A);
	constexpr FRgb SpaceBg(0x141938), SpaceHaze(0x2B2560), BeltBg(0x3A3D63), Rock(0xA9A3B8), RockDark(0x6B6780), Star(0xDCE4FF);

	float Smooth(double A, double B, double X)
	{
		const float T = float(FMath::Clamp((X - A) / (B - A), 0.0, 1.0));
		return T * T * (3.f - 2.f * T);
	}
	/** 부호 거리(m, 안쪽 음수) → 픽셀 덮임 */
	float Cover(double Sd, double Mpp) { return float(FMath::Clamp(0.5 - Sd / Mpp, 0.0, 1.0)); }

	double SegDist(const FVector2D& P, const FVector2D& A, const FVector2D& B)
	{
		const FVector2D D = B - A;
		const double L2 = D.SizeSquared();
		const double T = L2 > 0.0 ? FMath::Clamp(FVector2D::DotProduct(P - A, D) / L2, 0.0, 1.0) : 0.0;
		return FVector2D::Distance(P, A + D * T);
	}

	double LineDist(const FVector2D& P, const TArray<FVector2D>& Pts)
	{
		double Best = TNumericLimits<double>::Max();
		for (int32 i = 0; i + 1 < Pts.Num(); ++i) { Best = FMath::Min(Best, SegDist(P, Pts[i], Pts[i + 1])); }
		return Best;
	}

	double SurfaceDist(const FPGMapCarto::FSurface& S, const FVector2D& P)
	{
		if (S.RiverHalf >= 0.0) { return LineDist(P, S.Pts) - S.RiverHalf; }
		if (S.EllipseR.X > 0.0)
		{
			const double K = FMath::Sqrt(FMath::Square((P.X - S.EllipseC.X) / S.EllipseR.X) + FMath::Square((P.Y - S.EllipseC.Y) / FMath::Max(S.EllipseR.Y, 1.0)));
			return (K - 1.0) * FMath::Min(S.EllipseR.X, S.EllipseR.Y);
		}
		double D = TNumericLimits<double>::Max();
		for (int32 i = 0; i < S.Pts.Num(); ++i) { D = FMath::Min(D, SegDist(P, S.Pts[i], S.Pts[(i + 1) % S.Pts.Num()])); }
		return FPGMapLayout::PointInPolygon(P, S.Pts) ? -D : D;
	}

	/** 한 픽셀 크기에서 한 번만 계산하면 되는 값 */
	struct FPen
	{
		double Mpp;
		double Sin, Cos;
		float LaneAlpha, HouseAlpha, AptAlpha, ParkAlpha;
		FPen(const FPGMapCarto::FMapScene& S, double InMpp) : Mpp(InMpp)
		{
			FMath::SinCos(&Sin, &Cos, FMath::DegreesToRadians(S.Grid.AngleDeg));
			LaneAlpha = Smooth(3.0, 15.0, FMath::Min(S.Grid.Pitch[0], S.Grid.Pitch[1]) / Mpp);
			HouseAlpha = 1.f - Smooth(7.0, 13.0, Mpp);
			AptAlpha = 0.9f * (1.f - Smooth(9.0, 20.0, Mpp));   // 멀리서는 얼룩으로 보여 흐리게
			ParkAlpha = 1.f - 0.45f * Smooth(8.0, 18.0, Mpp);
		}
	};

	FRgb ShadeCity(const FPGMapCarto::FMapScene& S, const FPen& Pen, const FVector2D& P)
	{
		using namespace FPGMapCarto;
		FRgb C = City;
		if (!S.bRoads) { return Land; }
		const double Mpp = Pen.Mpp;
		const FVector2D L(Pen.Cos * P.X + Pen.Sin * P.Y, -Pen.Sin * P.X + Pen.Cos * P.Y);

		// 축마다 가장 가까운 도로선 (FPGRoadGrid::Axis 와 같은 공식)
		double Dist[2], Half[2];
		int32 Class[2];   // 0 골목 · 1 대로 · 2 이름 있는 큰길
		for (int32 Ax = 0; Ax < 2; ++Ax)
		{
			const int64 K = FMath::FloorToInt64(L[Ax] / S.Grid.Pitch[Ax]);
			const int64 E = FMath::Max(1, S.Grid.Major[Ax]);
			const bool bMajor = ((K % E) + E) % E == 0;
			Dist[Ax] = FMath::Abs(L[Ax] - (K + 0.5) * S.Grid.Pitch[Ax]);
			Class[Ax] = bMajor ? (S.Arterials[Ax].Contains(K) ? 2 : 1) : 0;
			Half[Ax] = Class[Ax] == 0 ? FMath::Max(5.5, 0.5 * Mpp) : (Class[Ax] == 1 ? FMath::Max(14.0, 0.95 * Mpp) : FMath::Max(16.0, 1.6 * Mpp));
		}

		// 블록 바닥 — 공원 · 아파트 단지, 그 위 건물
		const FIntPoint B(int32(FMath::FloorToInt64(L.X / S.Grid.Pitch[0] - 0.5)) - S.BlockMin.X, int32(FMath::FloorToInt64(L.Y / S.Grid.Pitch[1] - 0.5)) - S.BlockMin.Y);
		if (B.X >= 0 && B.Y >= 0 && B.X < S.BlockDim.X && B.Y < S.BlockDim.Y)
		{
			const FBlockInfo& Info = S.Blocks[B.X * S.BlockDim.Y + B.Y];
			const float In = Cover(FMath::Max(Half[0] - Dist[0], Half[1] - Dist[1]), Mpp);
			if (Info.Kind == EBlock::Park) { C.Mix(Park, In * Pen.ParkAlpha); }
			else if (Info.Kind == EBlock::Apartment) { C.Mix(Apt, In * Pen.AptAlpha); }
			if (Pen.HouseAlpha > 0.f)
			{
				double Best = TNumericLimits<double>::Max();
				for (int32 i = Info.First; i < Info.First + Info.Num; ++i)
				{
					const FBox2f& Bx = S.Buildings[i];
					const double Dx = FMath::Max(double(Bx.Min.X) - L.X, L.X - double(Bx.Max.X));
					const double Dy = FMath::Max(double(Bx.Min.Y) - L.Y, L.Y - double(Bx.Max.Y));
					Best = FMath::Min(Best, FMath::Max(Dx, Dy));
				}
				if (Best < Mpp)
				{
					const float A = Cover(Best, Mpp) * Pen.HouseAlpha;
					C.Mix(HouseEdge, A);
					C.Mix(House, Cover(Best + FMath::Max(0.7 * Mpp, 0.6), Mpp) * Pen.HouseAlpha * 0.95f + (Mpp > 5.0 ? A * 0.4f : 0.f));
				}
			}
		}

		// 길 — 등급이 낮은 것부터. 같은 등급은 테두리를 먼저 그려 교차로가 트이게
		static const FRgb Fill[] = { Lane, Street, Arterial }, Edge[] = { LaneEdge, StreetEdge, ArterialEdge };
		for (int32 K = 0; K < 3; ++K)
		{
			const float A = K == 0 ? Pen.LaneAlpha : 1.f;
			if (A <= 0.f) { continue; }
			for (int32 Ax = 0; Ax < 2; ++Ax)
			{
				if (Class[Ax] != K) { continue; }
				const float EdgeA = K == 0 ? A * (1.f - Smooth(3.0, 6.0, Mpp)) : (K == 1 ? 0.75f : 0.95f);
				C.Mix(Edge[K], Cover(Dist[Ax] - Half[Ax] - FMath::Max(1.0, 0.6 * Mpp), Mpp) * EdgeA);
			}
			for (int32 Ax = 0; Ax < 2; ++Ax)
			{
				if (Class[Ax] == K) { C.Mix(Fill[K], Cover(Dist[Ax] - Half[Ax], Mpp) * A); }
			}
		}
		return C;
	}

	float Hash(int32 X, int32 Y, uint32 Salt)
	{
		uint32 H = uint32(X) * 374761393u + uint32(Y) * 668265263u + Salt * 2246822519u;
		H = (H ^ (H >> 13)) * 1274126177u;
		return float((H ^ (H >> 16)) & 0xFFFFFFu) / float(0xFFFFFF);
	}

	/** 칸마다 하나씩 흩어 놓은 원까지의 부호 거리 (이웃 칸 포함) */
	double Scatter(const FVector2D& P, double Cell, float Chance, double MinR, double MaxR, uint32 Salt)
	{
		const int32 Cx = FMath::FloorToInt32(P.X / Cell), Cy = FMath::FloorToInt32(P.Y / Cell);
		double Best = Cell;
		for (int32 Dx = -1; Dx <= 1; ++Dx)
		{
			for (int32 Dy = -1; Dy <= 1; ++Dy)
			{
				const int32 X = Cx + Dx, Y = Cy + Dy;
				if (Hash(X, Y, Salt) > Chance) { continue; }
				const FVector2D C((X + Hash(X, Y, Salt + 1)) * Cell, (Y + Hash(X, Y, Salt + 2)) * Cell);
				Best = FMath::Min(Best, FVector2D::Distance(P, C) - FMath::Lerp(MinR, MaxR, double(FMath::Square(Hash(X, Y, Salt + 3)))));
			}
		}
		return Best;
	}

	FRgb ShadeSpace(const FPGMapCarto::FMapScene& S, double Mpp, const FVector2D& P)
	{
		FRgb C = SpaceBg;
		C.Mix(SpaceHaze, 0.5f + 0.5f * float(FMath::Sin(P.X / 5200.0 + 1.3 * FMath::Sin(P.Y / 7100.0)) * FMath::Cos(P.Y / 6300.0 + 0.7)));
		C.Mix(Star, Cover(Scatter(P, 900.0, 0.35f, 0.3 * Mpp, 0.9 * Mpp, 11u), Mpp) * 0.8f);
		for (const auto& Belt : S.Belts)
		{
			if (!Belt.Value.ExpandBy(600.0).IsInside(P)) { continue; }
			double D = TNumericLimits<double>::Max();
			for (int32 i = 0; i < Belt.Key.Num(); ++i) { D = FMath::Min(D, SegDist(P, Belt.Key[i], Belt.Key[(i + 1) % Belt.Key.Num()])); }
			if (FPGMapLayout::PointInPolygon(P, Belt.Key)) { D = -D; }
			const float In = 1.f - Smooth(-500.0, 350.0, D);
			if (In <= 0.f) { continue; }
			C.Mix(BeltBg, In * 0.75f);
			const double R = Scatter(P, 420.0, 0.35f + 0.4f * In, FMath::Max(35.0, 0.5 * Mpp), FMath::Max(170.0, 1.5 * Mpp), 29u);
			C.Mix(RockDark, Cover(R, Mpp) * In);
			C.Mix(Rock, Cover(R + FMath::Max(0.8 * Mpp, 14.0), Mpp) * In);
		}
		return C;
	}

	FRgb Shade(const FPGMapCarto::FMapScene& S, const FPen& Pen, const FVector2D& P)
	{
		using namespace FPGMapCarto;
		const double Mpp = Pen.Mpp;
		if (S.Theme == ETheme::Space) { return ShadeSpace(S, Mpp, P); }
		const bool bSavanna = S.Theme == ETheme::Savanna;
		if (!S.Canvas.ExpandBy(Mpp).IsInside(P)) { return S.bSeaAround ? Water : LandOut; }

		FRgb CityC;
		bool bCity = false;
		auto Paint = [&](ELand T) -> FRgb
		{
			if (T == ELand::Water) { return Water; }
			if (T == ELand::Natural) { return bSavanna ? Rift : Park; }
			if (!bCity) { CityC = ShadeCity(S, Pen, P); bCity = true; }
			return CityC;
		};

		FRgb C = bSavanna ? Savanna : Paint(S.Base);
		for (const FSurface& Sf : S.Surfaces)
		{
			if (!Sf.Box.ExpandBy(120.0 + 4.0 * Mpp).IsInside(P)) { continue; }
			const double D = SurfaceDist(Sf, P);
			if (Sf.bBanks && D < 120.0 + 4.0 * Mpp)
			{
				// 강가 단면은 AFPGMapBlockout::BuildRiverBanks 와 같은 치수 — 둔치 10~60 m, 강변도로 중심 71 m
				C.Mix(Bank, Cover(D - 60.0, Mpp));
				const double RoadD = FMath::Abs(D - 71.0), RoadH = FMath::Max(11.0, 1.5 * Mpp);
				C.Mix(ExpressEdge, Cover(RoadD - RoadH - FMath::Max(1.0, 0.6 * Mpp), Mpp));
				C.Mix(Express, Cover(RoadD - RoadH, Mpp));
			}
			const float A = Cover(D, Mpp);
			if (A <= 0.f) { continue; }
			FRgb In = Paint(Sf.Type);
			if (Sf.Type == ELand::Water) { In.Mix(Shore, 0.8f * (1.f - Smooth(0.0, FMath::Max(14.0, 2.2 * Mpp), -D))); }
			C.Mix(In, A);
		}

		for (const FBridge& W : S.Cliffs)
		{
			const double D = SegDist(P, W.A, W.B), Hc = FMath::Max(W.Half, 1.3 * Mpp);
			if (D > Hc + 2.0 * Mpp) { continue; }
			C.Mix(CliffEdge, Cover(D - Hc - 0.6 * Mpp, Mpp));
			C.Mix(Cliff, Cover(D - Hc + 0.5 * Mpp, Mpp));
		}

		// 산 — 초록 + 북서쪽에서 비춘 음영 + 100 m 등고선
		for (const FHill& H : S.Hills)
		{
			const FVector2D U = (P - H.C) / H.R;
			if (U.SizeSquared() >= 1.0) { continue; }
			auto At = [&H](double X, double Y)
			{
				const double Fx = FMath::Clamp((X * 0.5 + 0.5) * (FHill::N - 1), 0.0, FHill::N - 1.001), Fy = FMath::Clamp((Y * 0.5 + 0.5) * (FHill::N - 1), 0.0, FHill::N - 1.001);
				const int32 Ix = int32(Fx), Iy = int32(Fy);
				const float Tx = float(Fx - Ix), Ty = float(Fy - Iy);
				const float* G = H.Height.GetData() + Ix * FHill::N + Iy;
				return FMath::Lerp(FMath::Lerp(G[0], G[1], Ty), FMath::Lerp(G[FHill::N], G[FHill::N + 1], Ty), Tx);
			};
			const float Z = At(U.X, U.Y);
			const float A = Smooth(0.012, 0.10, Z);   // 낮은 자락은 땅으로 스며들게 — 원판처럼 보이지 않게
			if (A <= 0.f) { continue; }
			const double E = 2.0 / (FHill::N - 1);
			const double K = H.H / (2.0 * E * H.R) * 1.7;   // 음영은 실제 경사의 1.7배로 과장
			const FVector3f Nrm = FVector3f(float(-(At(U.X + E, U.Y) - At(U.X - E, U.Y)) * K), float(-(At(U.X, U.Y + E) - At(U.X, U.Y - E)) * K), 1.f).GetSafeNormal();
			static const FVector3f Sun = FVector3f(1.f, -1.f, 1.5f).GetSafeNormal();
			FRgb G = bSavanna ? RockLow : HillLow;
			G.Mix(bSavanna ? RockHigh : HillHigh, FMath::Clamp(Z * 1.3f, 0.f, 1.f));
			if (bSavanna) { G.Mix(Snow, Smooth(4000.0, 4500.0, Z * H.H)); }   // 만년설 (SnowLineMeters)
			G.Mul(FMath::Clamp(1.f + (FVector3f::DotProduct(Nrm, Sun) - Sun.Z) * 0.55f, 0.66f, 1.12f));
			const double Level = Z * H.H / 100.0, Slope = FMath::Max(1e-6, double(FMath::Sqrt(1.f / FMath::Max(1e-4f, Nrm.Z * Nrm.Z) - 1.f)) / 1.7 / 100.0);
			const double ToLine = FMath::Abs(Level - FMath::RoundToDouble(Level)) / Slope;   // 등고선까지 m
			if (Level > 0.5) { G.Mix(bSavanna ? CliffEdge : FRgb(0x6F9A5E), Cover(ToLine - 0.5 * Mpp, Mpp) * 0.35f); }
			C.Mix(G, A);
		}

		for (const FFootprint& F : S.Landmarks)
		{
			const FVector2D Hf(FMath::Max(F.Half.X, 2.5 * Mpp), FMath::Max(F.Half.Y, 2.5 * Mpp));
			const FVector2D D = P - F.C;
			const double Sd = F.bRound ? D.Size() - Hf.X : FMath::Max(FMath::Abs(D.X) - Hf.X, FMath::Abs(D.Y) - Hf.Y);
			if (Sd > Mpp) { continue; }
			C.Mix(SightEdge, Cover(Sd, Mpp));
			C.Mix(Sight, Cover(Sd + FMath::Max(1.0, Mpp), Mpp));
		}
		for (const FBridge& Br : S.Bridges)
		{
			const double D = SegDist(P, Br.A, Br.B), H = FMath::Max(Br.Half, 1.4 * Mpp);
			if (D > H + 2.0 * Mpp + 2.0) { continue; }
			C.Mix(ArterialEdge, Cover(D - H - FMath::Max(1.0, 0.6 * Mpp), Mpp));
			C.Mix(Arterial, Cover(D - H, Mpp));
		}
		return C;
	}
}

void FPGMapCarto::Render(const FMapScene& Scene, const FBox2D& WorldM, int32 W, int32 H, TArray<FColor>& Out)
{
	Out.SetNumUninitialized(W * H);
	const double Mpp = WorldM.GetSize().Y / FMath::Max(1, W);
	const double MppX = WorldM.GetSize().X / FMath::Max(1, H);
	const FPen Pen(Scene, Mpp);
	ParallelFor(H, [&](int32 Row)
	{
		const double X = WorldM.Max.X - (Row + 0.5) * MppX;
		FColor* Dst = Out.GetData() + Row * W;
		for (int32 Col = 0; Col < W; ++Col)
		{
			const FRgb C = Shade(Scene, Pen, FVector2D(X, WorldM.Min.Y + (Col + 0.5) * Mpp));
			Dst[Col] = FColor(uint8(FMath::Clamp(C.R + 0.5f, 0.f, 255.f)), uint8(FMath::Clamp(C.G + 0.5f, 0.f, 255.f)), uint8(FMath::Clamp(C.B + 0.5f, 0.f, 255.f)), 255);
		}
	});
}

// ─────────────────────────────────────────────────────────────
// 맵 블록아웃 → 지도 장면
// ─────────────────────────────────────────────────────────────

void AFPGMapBlockout::GetMapLabels(TArray<FMapLabel>& Out) const
{
	using namespace FPGMapLayout;
	Out.Reset();
	const FVector Origin = GetActorLocation();
	for (const FFPGMapLayoutRow& Row : Data.Rows)
	{
		TArray<FVector2D> Pts;
		if (Row.Kind != KindLabel || !ParsePoints(Row.Points, Pts) || Pts.Num() == 0) { continue; }
		FMapLabel& L = Out.AddDefaulted_GetRef();
		L.Type = Row.Shape;
		L.Text = Row.Label;
		L.Rank = Row.Count;
		FVector2D A = PxToWorld(Pts[0]), B = Pts.Num() >= 2 ? PxToWorld(Pts[1]) : A;
		int32 Ax; int64 Line;
		if (SnapRoadLabel(Row, A, B, Ax, Line)) { L.bRoad = true; }
		L.World = Origin + FVector(A, 0.0);
		// 화면 각도 (동 = 0°, 시계 방향 +) — 글자가 거꾸로 서지 않게 ±90° 안으로
		if (Pts.Num() >= 2 && !A.Equals(B))
		{
			double Deg = FMath::RadiansToDegrees(FMath::Atan2(-(B.X - A.X), B.Y - A.Y));
			if (Deg > 90.0) { Deg -= 180.0; } else if (Deg <= -90.0) { Deg += 180.0; }
			L.AngleDeg = float(Deg);
		}
	}
}

bool AFPGMapBlockout::SnapRoadLabel(const FFPGMapLayoutRow& Row, FVector2D& InOutA, FVector2D& InOutB, int32& OutAxis, int64& OutLine) const
{
	// Road 이름은 가장 가까운 대로 선 위로 붙입니다 — 이름과 길이 어긋나지 않게
	if (Row.Shape != TEXT("Road") || !bUrbanMap || InOutA.Equals(InOutB)) { return false; }
	constexpr double M = 100.0;
	const FPGRoadGrid::FConfig Grid = GridConfig();
	double S, C; FMath::SinCos(&S, &C, FMath::DegreesToRadians(Grid.AngleDeg));
	auto ToL = [&](const FVector2D& W) { return FVector2D(C * W.X + S * W.Y, -S * W.X + C * W.Y) / M; };
	auto ToW = [&](const FVector2D& L) { return FVector2D(C * L.X - S * L.Y, S * L.X + C * L.Y) * M; };
	FVector2D La = ToL(InOutA), Lb = ToL(InOutB);
	const FVector2D D = Lb - La;
	OutAxis = FMath::Abs(D.X) > FMath::Abs(D.Y) ? 1 : 0;   // 길이 X 를 따라가면 Y 가 고정
	const int64 E = FMath::Max(1, Grid.Major[OutAxis]);
	const double Mid = (La[OutAxis] + Lb[OutAxis]) * 0.5;
	OutLine = FMath::RoundToInt64((Mid / Grid.Pitch[OutAxis] - 0.5) / E) * E;
	La[OutAxis] = Lb[OutAxis] = (OutLine + 0.5) * Grid.Pitch[OutAxis];
	InOutA = ToW(La);
	InOutB = ToW(Lb);
	return true;
}

TSharedPtr<const FPGMapCarto::FMapScene> AFPGMapBlockout::BuildCartoScene() const
{
	using namespace FPGMapLayout;
	using namespace FPGMapCarto;
	constexpr double M = 100.0;
	TSharedPtr<FMapScene> S = MakeShared<FMapScene>();
	auto LandOf = [](ESurface T) { return T == ESurface::Water ? ELand::Water : (T == ESurface::Natural ? ELand::Natural : ELand::Urban); };
	auto PxToM = [this](const FVector2D& Px) { return PxToWorld(Px) / M; };

	S->Canvas += PxToM(FVector2D::ZeroVector);
	S->Canvas += PxToM(Data.CanvasPx);
	S->Base = LandOf(BaseSurface);
	S->bSeaAround = BaseSurface == ESurface::Water;
	S->bRoads = bUrbanMap;
	S->Theme = bSpaceMap ? ETheme::Space : (bUrbanMap ? ETheme::City : ETheme::Savanna);
	S->Grid = GridConfig();

	for (const FAreaSurface& A : AreaSurfaces)
	{
		FSurface F;
		F.Type = LandOf(A.Type);
		for (const FVector2D& P : A.Poly) { F.Pts.Add(PxToM(P)); F.Box += F.Pts.Last(); }
		if (A.RiverHalfPx >= 0.0)
		{
			F.RiverHalf = A.RiverHalfPx * Data.Frame.MetersPerPx;
			F.Box = F.Box.ExpandBy(F.RiverHalf);
			F.bBanks = bUrbanMap;
		}
		else if (A.EllipseR.X > 0.0)
		{
			// 디자인 px 의 가로(X) = 월드 동(Y)
			F.EllipseC = PxToM(A.EllipseC);
			F.EllipseR = FVector2D(A.EllipseR.Y, A.EllipseR.X) * Data.Frame.MetersPerPx;
			F.Box = FBox2D(F.EllipseC - F.EllipseR, F.EllipseC + F.EllipseR);
		}
		if (F.Box.bIsValid) { S->Surfaces.Add(MoveTemp(F)); }
	}

	for (const FFPGMapLayoutRow& Row : Data.Rows)
	{
		TArray<FVector2D> Pts;
		if (!ParsePoints(Row.Points, Pts) || Pts.Num() == 0) { continue; }
		if (Row.Kind == KindWall)
		{
			for (int32 i = 0; i + 1 < Pts.Num(); ++i) { S->Cliffs.Add({ PxToM(Pts[i]), PxToM(Pts[i + 1]), Row.Width * 0.5 }); }
		}
		else if (Row.Kind == KindCluster && Row.Shape == TEXT("Asteroid") && Row.Label.Len() > 0)
		{
			auto& B = S->Belts.AddDefaulted_GetRef();
			B.Value = FBox2D(ForceInit);
			for (const FVector2D& P : Pts) { B.Key.Add(PxToM(P)); B.Value += B.Key.Last(); }
		}
		else if (Row.Kind == KindMountain)
		{
			FHill& H = S->Hills.AddDefaulted_GetRef();
			H.C = PxToM(Pts[0]);
			H.R = FMath::Max(1.0, Row.Width * 0.5);
			H.H = Row.Height;
			H.Height.SetNumUninitialized(FHill::N * FHill::N);
			const uint32 Seed = GetTypeHash(Row.Label);   // BuildLandmark 의 산과 같은 씨앗
			for (int32 i = 0; i < FHill::N; ++i)
			{
				for (int32 j = 0; j < FHill::N; ++j)
				{
					H.Height[i * FHill::N + j] = FPGWorldShapes::SampleMountain(Seed, 2.f * i / (FHill::N - 1) - 1.f, 2.f * j / (FHill::N - 1) - 1.f);
				}
			}
		}
		else if (Row.Kind == KindLandmark && Row.Shape == TEXT("Bridge") && Pts.Num() >= 2)
		{
			S->Bridges.Add({ PxToM(Pts[0]), PxToM(Pts[1]), Row.Width * 0.5 });
		}
		else if (Row.Kind == KindLandmark && Row.Altitude < 1000.f)   // 산 위 눈 덮개(케냐)는 건물이 아닙니다
		{
			const double D = (Row.Shape == TEXT("Box") && Row.Count > 0) ? Row.Count : Row.Width;
			S->Landmarks.Add({ PxToM(Pts[0]), FVector2D(Row.Width, D) * 0.5, Row.Shape != TEXT("Box") });
		}
		else if (Row.Kind == KindLabel && Pts.Num() >= 2)
		{
			FVector2D A = PxToWorld(Pts[0]), B = PxToWorld(Pts[1]);
			int32 Ax; int64 Line;
			if (SnapRoadLabel(Row, A, B, Ax, Line)) { S->Arterials[Ax].Add(Line); }
		}
	}

	// 블록 — 실제로 선 건물 자리 · 공원 · 아파트 단지
	if (bUrbanMap)
	{
		FIntPoint Lo(MAX_int32, MAX_int32), Hi(MIN_int32, MIN_int32);
		auto Grow = [&](const FIntPoint& B) { Lo = Lo.ComponentMin(B); Hi = Hi.ComponentMax(B); };
		for (const auto& Pair : Occupied) { Grow(Pair.Key); }
		for (const FIntPoint& B : ParkBlocks) { Grow(B); }
		if (Lo.X <= Hi.X)
		{
			S->BlockMin = Lo;
			S->BlockDim = Hi - Lo + FIntPoint(1, 1);
			S->Blocks.SetNum(S->BlockDim.X * S->BlockDim.Y);
			double Sn, Cs; FMath::SinCos(&Sn, &Cs, FMath::DegreesToRadians(S->Grid.AngleDeg));
			for (const auto& Pair : Occupied)
			{
				FBlockInfo& Info = S->Blocks[(Pair.Key.X - Lo.X) * S->BlockDim.Y + Pair.Key.Y - Lo.Y];
				Info.First = S->Buildings.Num();
				for (const FBox2D& B : Pair.Value)
				{
					// 자리만 잡고 강·경로 때문에 서지 않은 건물은 뺍니다 (AddBuildingModel 은 자리를 먼저 적습니다)
					const FVector2D L = B.GetCenter(), Half = B.GetExtent() - FVector2D(2.0, 2.0);
					const FVector2D Wm(Cs * L.X - Sn * L.Y, Sn * L.X + Cs * L.Y);
					if (Half.X < 2.0 || Half.Y < 2.0 || IsBlockedForScatter(Data.Frame.ToPx(Wm * M), MetersToPx(Half.GetMax()))) { continue; }
					S->Buildings.Add(FBox2f(FVector2f(L - Half), FVector2f(L + Half)));
				}
				Info.Num = S->Buildings.Num() - Info.First;
				// FillBlock 의 서울 아파트 단지와 같은 조건
				if (MapId == TEXT("MAP_SEOUL") && Info.Num > 0 && FPGRoadGrid::BlockHash(Pair.Key, 23u) < 0.22f) { Info.Kind = EBlock::Apartment; }
			}
			for (const FIntPoint& B : ParkBlocks) { S->Blocks[(B.X - Lo.X) * S->BlockDim.Y + B.Y - Lo.Y].Kind = EBlock::Park; }
		}
	}
	return S;
}
