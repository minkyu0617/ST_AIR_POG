#include "World/FPGMapCartography.h"

#include "Async/ParallelFor.h"
#include "World/FPGMapBlockout.h"
#include "World/FPGMapLayout.h"
#include "World/FPGWorldShapes.h"

DEFINE_LOG_CATEGORY_STATIC(LogFPGCarto, Log, All);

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

	// 지도 색 (sRGB) — 전시 작전지도 (D-71): 어두운 위성사진 바탕, 흰 길, 짙은 청록 물
	constexpr FRgb Moss(0x414A31), Soil(0x625A45), Woods(0x2B3823), Concrete(0x66635A), LandOut(0x171B17);
	constexpr FRgb Apt(0x716B5A), Park(0x35452A), Bank(0x4A5635);
	constexpr FRgb Water(0x123543), WaterDeep(0x0D2A37), Shore(0x37696C);
	constexpr FRgb Lane(0x9F9A8B), LaneEdge(0x34342C), Street(0xC9C3B2), StreetEdge(0x2E2E27);
	constexpr FRgb Arterial(0xEFE9D8), ArterialEdge(0x2A2820), Express(0xDDBF8E), ExpressEdge(0x2E281C);
	constexpr FRgb House(0xA8A294), HouseWarm(0x9C866C), HouseCool(0xA3AEB4), BankWall(0x2C3A30);
	constexpr FRgb HillLow(0x45532F), HillMid(0x55583A), HillHigh(0x8B7D65);
	// 사바나 · 우주
	constexpr FRgb Dust(0x80694A), Scrub(0x5A5433), RedSoil(0x6E4C36), Rift(0x5C4830), RockLow(0x715C40), RockHigh(0x927C60), Snow(0xE9EDEF), Cliff(0xA58459), CliffEdge(0x3B2B1B);
	constexpr FRgb SpaceBg(0x0A0E1C), SpaceHaze(0x191B36), BeltBg(0x24273F), Rock(0x9C97A8), RockDark(0x3F3D50), Star(0xB9C4E6);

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

	// ── 입체 (D-70) ──
	constexpr double Tilt = 0.8;        // 높이 1 m 가 화면 위로 올라가는 m
	constexpr double ShadowLen = 0.75;  // 높이 1 m 의 그림자 길이 m

	/** 땅 한 칸 — 색 · 높이(과장된 표시 m) · 옆벽이 있는 것인가 */
	struct FCell
	{
		FRgb C;
		float Z = 0.f;
		bool bSolid = false;
	};

	float Hash(int32 X, int32 Y, uint32 Salt);

	/** 한 픽셀 크기에서 한 번만 계산하면 되는 값 */
	struct FPen
	{
		double Mpp;
		double Sin, Cos;
		float LaneAlpha, StreetAlpha, AptAlpha, ParkAlpha;
		/** 건물을 하나씩 그릴 만큼 가까운가 — 아니면 블록째 덩어리로 */
		bool bHouses;
		/** 건물 높이 과장 — 멀리서 볼수록 크게 (전체 보기에서도 빌딩 숲이 보이게) */
		double BuildK, SightK;
		/** 강바닥 깊이 (표시 m) */
		double Depth;
		FPen(const FPGMapCarto::FMapScene& S, double InMpp) : Mpp(InMpp)
		{
			FMath::SinCos(&Sin, &Cos, FMath::DegreesToRadians(S.Grid.AngleDeg));
			LaneAlpha = 0.75f * Smooth(5.0, 22.0, FMath::Min(S.Grid.Pitch[0], S.Grid.Pitch[1]) / Mpp);
			StreetAlpha = FMath::Lerp(0.9f, 0.3f, Smooth(5.0, 30.0, Mpp));
			bHouses = Mpp < 18.0;
			BuildK = FMath::Lerp(1.2, 2.2, double(Smooth(3.0, 22.0, Mpp)));
			SightK = FMath::Lerp(1.2, 3.4, double(Smooth(3.0, 22.0, Mpp)));
			Depth = 6.0 + 1.6 * Mpp;
			AptAlpha = 0.9f * (1.f - Smooth(9.0, 20.0, Mpp));   // 멀리서는 얼룩으로 보여 흐리게
			ParkAlpha = 1.f - 0.45f * Smooth(8.0, 18.0, Mpp);
		}
	};

	/** 매끈한 얼룩 0~1. Size 부터 절반씩 — 픽셀보다 잘아지면 멈춰서 자글거리지 않게 */
	float Mottle(const FVector2D& P, double Size, uint32 Salt, double Mpp, int32 Octaves = 4)
	{
		float Sum = 0.f, Amp = 1.f, Total = 0.f;
		for (int32 O = 0; O < Octaves && (O == 0 || Size > 2.0 * Mpp); ++O, Size *= 0.5, Amp *= 0.55f)
		{
			const double X = P.X / Size, Y = P.Y / Size;
			const int32 Ix = FMath::FloorToInt32(X), Iy = FMath::FloorToInt32(Y);
			float Tx = float(X - Ix), Ty = float(Y - Iy);
			Tx = Tx * Tx * (3.f - 2.f * Tx);
			Ty = Ty * Ty * (3.f - 2.f * Ty);
			const uint32 Sl = Salt + uint32(O) * 17u;
			Sum += Amp * FMath::Lerp(FMath::Lerp(Hash(Ix, Iy, Sl), Hash(Ix, Iy + 1, Sl), Ty), FMath::Lerp(Hash(Ix + 1, Iy, Sl), Hash(Ix + 1, Iy + 1, Sl), Ty), Tx);
			Total += Amp;
		}
		return Sum / Total;
	}

	/** 위성사진 같은 맨땅 — 이끼·흙·숲이 얼룩진 색. 높낮이는 넣지 않습니다 (게임 속 평지는 지도에서도 평지) */
	FRgb Terrain(const FVector2D& P, double Mpp, bool bSavanna, float Wood = 0.f)
	{
		const float Big = Mottle(P, 5200.0, 101u, Mpp), Mid = Mottle(P, 1500.0, 211u, Mpp), Fine = Mottle(P, 260.0, 307u, Mpp, 5);
		FRgb C = bSavanna ? Dust : Soil;
		C.Mix(bSavanna ? Scrub : Moss, Smooth(0.36, 0.60, Big + Wood));
		if (bSavanna) { C.Mix(RedSoil, 0.6f * Smooth(0.45, 0.8, Mid)); }
		C.Mix(Woods, (bSavanna ? 0.55f : 0.8f) * Smooth(0.54, 0.68, 0.7f * Mid + 0.3f * Fine + Wood));
		C.Mul(0.72f + 0.56f * Fine);
		return C;
	}

	FRgb ShadeCity(const FPGMapCarto::FMapScene& S, const FPen& Pen, const FVector2D& P, FCell& Cell)
	{
		using namespace FPGMapCarto;
		const double Mpp = Pen.Mpp;
		FRgb C = Terrain(P, Mpp, false);
		if (!S.bRoads) { return C; }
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
			Half[Ax] = Class[Ax] == 0 ? FMath::Max(5.5, 0.5 * Mpp) : (Class[Ax] == 1 ? FMath::Max(12.0, 0.6 * Mpp) : FMath::Max(16.0, 1.0 * Mpp));
		}

		// 블록 바닥 — 공원 · 아파트 단지, 그 위 건물
		const FIntPoint B(int32(FMath::FloorToInt64(L.X / S.Grid.Pitch[0] - 0.5)) - S.BlockMin.X, int32(FMath::FloorToInt64(L.Y / S.Grid.Pitch[1] - 0.5)) - S.BlockMin.Y);
		if (B.X >= 0 && B.Y >= 0 && B.X < S.BlockDim.X && B.Y < S.BlockDim.Y)
		{
			const FBlockInfo& Info = S.Blocks[B.X * S.BlockDim.Y + B.Y];
			const float In = Cover(FMath::Max(Half[0] - Dist[0], Half[1] - Dist[1]), Mpp);
			// 건물이 많은 동네일수록 회색 시가지, 드문 변두리는 풀빛이 남게
			const float Urban = Smooth(4.0, 26.0, Info.MeanH);
			FRgb Paved = Concrete;
			Paved.Mul(0.8f + 0.4f * Mottle(P, 90.0, 401u, Mpp, 3));
			if (Info.Kind != EBlock::Park) { C.Mix(Paved, 0.25f + 0.5f * Urban); }
			if (Info.Kind == EBlock::Park)
			{
				FRgb Trees = Park;
				Trees.Mul(0.65f + 0.7f * Mottle(P, 45.0, 409u, Mpp, 3));
				C.Mix(Trees, In * Pen.ParkAlpha);
			}
			else if (Info.Kind == EBlock::Apartment) { C.Mix(Apt, In * Pen.AptAlpha); }
			if (Pen.bHouses)
			{
				double Best = TNumericLimits<double>::Max();
				int32 Hit = INDEX_NONE;
				for (int32 i = Info.First; i < Info.First + Info.Num; ++i)
				{
					const FBox2f& Bx = S.Buildings[i];
					const double D = FMath::Max(FMath::Max(double(Bx.Min.X) - L.X, L.X - double(Bx.Max.X)), FMath::Max(double(Bx.Min.Y) - L.Y, L.Y - double(Bx.Max.Y)));
					if (D < Best) { Best = D; Hit = i; }
				}
				if (Hit != INDEX_NONE && Best < 0.0)
				{
					// 지붕 — 건물마다 조금씩 다른 색, 높을수록 유리 빛
					const float H = S.BuildingH[Hit], Pick = Hash(Hit, 7, 3u);
					C = House;
					C.Mix(Pick < 0.5f ? HouseWarm : HouseCool, FMath::Abs(Pick - 0.5f) * 1.7f);
					C.Mix(HouseCool, 0.6f * Smooth(60.0, 180.0, H));
					C.Mul(0.78f + 0.42f * Hash(Hit, 11, 5u));
					if (Best > -FMath::Max(0.8 * Mpp, 0.8)) { C.Mul(0.82f); }   // 옥상 난간
					Cell.Z = float(H * Pen.BuildK);
					Cell.bSolid = true;
				}
			}
			else if (Info.MeanH > 0.f && Info.Kind != EBlock::Park && Half[0] - Dist[0] < 0.0 && Half[1] - Dist[1] < 0.0)
			{
				// 멀리서는 블록째 — 평균 높이의 덩어리
				FRgb R = Info.Kind == EBlock::Apartment ? Apt : House;
				R.Mix(HouseCool, 0.7f * Smooth(40.0, 120.0, Info.MeanH));
				R.Mul((0.82f + 0.22f * Hash(B.X, B.Y, 5u)) * (0.68f + 0.6f * Mottle(P, 900.0, 433u, Mpp, 5)));
				FRgb Yard = C;
				Yard.Mix(R, (0.15f + 0.6f * Urban) * (0.55f + 0.45f * Smooth(0.3, 0.55, Mottle(P, 2200.0, 439u, Mpp))));   // 사이사이 풀빛
				R = Yard;
				C = R;
				// 한 픽셀도 안 되게 낮은 동네는 평평하게 — 점처럼 지저분해지지 않게
				Cell.Z = Info.MeanH * Pen.BuildK * Tilt > 0.6 * Mpp ? float(Info.MeanH * Pen.BuildK) : 0.f;
				Cell.bSolid = true;
			}
		}

		if (Cell.bSolid) { return C; }   // 지붕 — 길은 그 아래에

		// 길 — 등급이 낮은 것부터. 같은 등급은 테두리를 먼저 그려 교차로가 트이게
		static const FRgb Fill[] = { Lane, Street, Arterial }, Edge[] = { LaneEdge, StreetEdge, ArterialEdge };
		for (int32 K = 0; K < 3; ++K)
		{
			const float A = K == 0 ? Pen.LaneAlpha : (K == 1 ? Pen.StreetAlpha : 0.92f);
			if (A <= 0.f) { continue; }
			for (int32 Ax = 0; Ax < 2; ++Ax)
			{
				if (Class[Ax] != K) { continue; }
				const float EdgeA = K == 0 ? A * (1.f - Smooth(3.0, 6.0, Mpp)) : (K == 1 ? 0.6f : 0.7f) * A;
				C.Mix(Edge[K], Cover(Dist[Ax] - Half[Ax] - FMath::Max(1.0, 0.6 * Mpp), Mpp) * EdgeA);
			}
			for (int32 Ax = 0; Ax < 2; ++Ax)
			{
				if (Class[Ax] == K) { C.Mix(Fill[K], Cover(Dist[Ax] - Half[Ax], Mpp) * A); }
			}
		}
		return C;
	}

	/** 칸 번호 → 0~1 */
	float Hash(int32 X, int32 Y, uint32 Salt)
	{
		uint32 H = uint32(X) * 374761393u + uint32(Y) * 668265263u + Salt * 2246822519u;
		H = (H ^ (H >> 13)) * 1274126177u;
		return float((H ^ (H >> 16)) & 0xFFFFFFu) / float(0xFFFFFF);
	}

	/** 칸마다 하나씩 흩어 놓은 원까지의 부호 거리 (이웃 칸 포함) */
	double Scatter(const FVector2D& P, double Cell, float Chance, double MinR, double MaxR, uint32 Salt, float* OutLight = nullptr)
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
				const double R = FMath::Lerp(MinR, MaxR, double(FMath::Square(Hash(X, Y, Salt + 3)))), D = FVector2D::Distance(P, C) - R;
				if (D >= Best) { continue; }
				Best = D;
				// 공처럼 — 북서쪽이 밝고 남동쪽이 어둡게 (D-70)
				if (OutLight) { const FVector2D N = (P - C) / FMath::Max(R, 1.0); *OutLight = float(0.5 * (N.X - N.Y) + 0.62 * FMath::Sqrt(FMath::Max(0.0, 1.0 - N.SizeSquared()))); }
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
			float Light = 0.f;
			const double R = Scatter(P, 420.0, 0.35f + 0.4f * In, FMath::Max(35.0, 0.5 * Mpp), FMath::Max(170.0, 1.5 * Mpp), 29u, &Light);
			FRgb Ball = Rock;
			Ball.Mul(FMath::Clamp(0.42f + 0.85f * Light, 0.3f, 1.3f));
			C.Mix(RockDark, Cover(R, Mpp) * In * 0.6f);
			C.Mix(Ball, Cover(R + 0.4 * Mpp, Mpp) * In);
		}
		return C;
	}

	/** 산 높이 0~1 (U = 중심 기준 -1~1) */
	float HillAt(const FPGMapCarto::FHill& H, double X, double Y)
	{
		using FPGMapCarto::FHill;
		const double Fx = FMath::Clamp((X * 0.5 + 0.5) * (FHill::N - 1), 0.0, FHill::N - 1.001), Fy = FMath::Clamp((Y * 0.5 + 0.5) * (FHill::N - 1), 0.0, FHill::N - 1.001);
		const int32 Ix = int32(Fx), Iy = int32(Fy);
		const float Tx = float(Fx - Ix), Ty = float(Fy - Iy);
		const float* G = H.Height.GetData() + Ix * FHill::N + Iy;
		return FMath::Lerp(FMath::Lerp(G[0], G[1], Ty), FMath::Lerp(G[FHill::N], G[FHill::N + 1], Ty), Tx);
	}

	FRgb Shade(const FPGMapCarto::FMapScene& S, const FPen& Pen, const FVector2D& P, FCell& Cell, const TArray<double, TInlineAllocator<32>>* Far = nullptr)
	{
		using namespace FPGMapCarto;
		const double Mpp = Pen.Mpp;
		if (S.Theme == ETheme::Space) { return ShadeSpace(S, Mpp, P); }
		const bool bSavanna = S.Theme == ETheme::Savanna;
		if (!S.Canvas.ExpandBy(Mpp).IsInside(P)) { return S.bSeaAround ? WaterDeep : LandOut; }

		FRgb CityC;
		bool bCity = false;
		FCell CityCell;
		auto Paint = [&](ELand T) -> FRgb
		{
			if (T == ELand::Water) { FRgb W = WaterDeep; W.Mix(Water, Smooth(0.3, 0.7, Mottle(P, 1800.0, 503u, Mpp, 3))); return W; }
			if (T == ELand::Natural)
			{
				if (!bSavanna) { return Terrain(P, Mpp, false, 0.1f); }
				FRgb N = Rift;
				N.Mul(0.6f + 0.8f * Mottle(P, 320.0, 521u, Mpp, 5));
				return N;
			}
			if (!bCity) { CityC = ShadeCity(S, Pen, P, CityCell); bCity = true; }
			return CityC;
		};

		FRgb C = bSavanna ? Terrain(P, Mpp, true) : Paint(S.Base);
		auto Ground = [&](ELand T)
		{
			Cell.Z = T == ELand::Water ? -float(Pen.Depth) : (T == ELand::Urban ? CityCell.Z : 0.f);
			Cell.bSolid = T == ELand::Urban && CityCell.bSolid;
		};
		Ground(bSavanna ? ELand::Natural : S.Base);
		for (const FSurface& Sf : S.Surfaces)
		{
			if (!Sf.Box.ExpandBy(120.0 + 4.0 * Mpp).IsInside(P)) { continue; }
			const int32 Si = int32(&Sf - S.Surfaces.GetData());
			const double D = Far && (*Far)[Si] != 0.0 ? (*Far)[Si] : SurfaceDist(Sf, P);
			if (Sf.bBanks && D < 120.0 + 4.0 * Mpp)
			{
				// 강가 단면은 AFPGMapBlockout::BuildRiverBanks 와 같은 치수 — 둔치 10~60 m, 강변도로 중심 71 m
				if (D < 85.0) { Cell.Z = 0.f; Cell.bSolid = false; }
				C.Mix(Bank, Cover(D - 60.0, Mpp));
				const double RoadD = FMath::Abs(D - 71.0), RoadH = FMath::Max(11.0, 0.9 * Mpp);
				C.Mix(ExpressEdge, Cover(RoadD - RoadH - FMath::Max(1.0, 0.6 * Mpp), Mpp));
				C.Mix(Express, Cover(RoadD - RoadH, Mpp));
			}
			const float A = Cover(D, Mpp);
			if (A <= 0.f) { continue; }
			FRgb In = Paint(Sf.Type);
			if (Sf.Type == ELand::Water) { In.Mix(Shore, 0.85f * (1.f - Smooth(0.0, 45.0 + 3.0 * Mpp, -D))); }
			float Solid = A;
			if (Sf.Type == ELand::Urban && S.Base == ELand::Natural)
			{
				// 시가지 가장자리 — 칼로 자른 듯하지 않게 들판으로 흩어지게
				Solid = A * Smooth(-0.12, 0.12, -D / 1100.0 + 0.9 * (Mottle(P, 700.0, 547u, Mpp, 5) - 0.5f) - 0.12);
				if (CityCell.bSolid && Solid < 0.35f) { CityCell = FCell(); }
			}
			C.Mix(In, FMath::Max(Solid, Sf.Type == ELand::Urban && CityCell.bSolid && Pen.bHouses ? A : 0.f));
			if (A > 0.5f) { Ground(Sf.Type); }
		}

		for (const FBridge& W : S.Cliffs)
		{
			const double D = SegDist(P, W.A, W.B), Hc = FMath::Max(W.Half, 1.3 * Mpp);
			if (D > Hc + 2.0 * Mpp) { continue; }
			C.Mix(CliffEdge, Cover(D - Hc - 0.6 * Mpp, Mpp));
			C.Mix(Cliff, Cover(D - Hc + 0.5 * Mpp, Mpp));
			if (D < Hc) { Cell.Z = float(W.Height * 1.3); Cell.bSolid = true; }
		}

		// 산 — 초록 + 북서쪽에서 비춘 음영 + 100 m 등고선
		for (const FHill& H : S.Hills)
		{
			const FVector2D U = (P - H.C) / H.R;
			if (U.SizeSquared() >= 1.0) { continue; }
			auto At = [&H](double X, double Y) { return HillAt(H, X, Y); };
			const float Z = At(U.X, U.Y);
			const float A = Smooth(0.012, 0.10, Z);   // 낮은 자락은 땅으로 스며들게 — 원판처럼 보이지 않게
			Cell.Z = Cell.Z * (1.f - A) + float(Z * H.H * S.HillK);
			if (A > 0.5f) { Cell.bSolid = false; }
			if (A <= 0.f) { continue; }
			const double Relief = FMath::Clamp(S.HillK, 1.2, 2.0);   // 음영도 솟은 만큼 과장
			const double E = 2.0 / (FHill::N - 1);
			const double K = H.H / (2.0 * E * H.R) * Relief;
			const FVector3f Nrm = FVector3f(float(-(At(U.X + E, U.Y) - At(U.X - E, U.Y)) * K), float(-(At(U.X, U.Y + E) - At(U.X, U.Y - E)) * K), 1.f).GetSafeNormal();
			static const FVector3f Sun = FVector3f(1.f, -1.f, 1.5f).GetSafeNormal();
			FRgb G = bSavanna ? RockLow : HillLow;
			if (bSavanna) { G.Mix(RockHigh, FMath::Clamp(Z * 1.3f, 0.f, 1.f)); }
			else { G.Mix(HillMid, Smooth(0.05, 0.45, Z)); G.Mix(HillHigh, 0.75f * Smooth(0.5, 0.92, Z)); }   // 자락 연두 → 숲 → 바위 봉우리
			if (bSavanna) { G.Mix(Snow, Smooth(4000.0, 4500.0, Z * H.H)); }   // 만년설 (SnowLineMeters)
			G.Mul(0.74f + 0.52f * Mottle(P, 240.0, 601u, Mpp, 5));   // 숲·바위 결
			G.Mul(FMath::Clamp(1.12f + (FVector3f::DotProduct(Nrm, Sun) - Sun.Z) * 1.25f, 0.3f, 1.75f));
			const double Level = Z * H.H / 100.0, Slope = FMath::Max(1e-6, double(FMath::Sqrt(1.f / FMath::Max(1e-4f, Nrm.Z * Nrm.Z) - 1.f)) / Relief / 100.0);
			const double ToLine = FMath::Abs(Level - FMath::RoundToDouble(Level)) / Slope;   // 등고선까지 m
			if (Level > 0.5) { G.Mix(FRgb(0xD9CFAE), Cover(ToLine - 0.4 * Mpp, Mpp) * 0.2f); }
			C.Mix(G, A);
		}

		for (const FFootprint& F : S.Landmarks)
		{
			const FVector2D Hf(FMath::Max(F.Half.X, 2.5 * Mpp), FMath::Max(F.Half.Y, 2.5 * Mpp));
			const FVector2D D = P - F.C;
			const double Sd = F.bRound ? D.Size() - Hf.X : FMath::Max(FMath::Abs(D.X) - Hf.X, FMath::Abs(D.Y) - Hf.Y);
			if (Sd > Mpp) { continue; }
			if (Sd > 0.0) { continue; }
			const double Q = FMath::Clamp(1.0 + Sd / FMath::Max(1.0, FMath::Min(Hf.X, Hf.Y)), 0.0, 1.0);   // 가운데 0 → 벽 1
			double Top = F.Height;
			if (F.Solid == ESolid::Cone) { Top *= 1.0 - 0.85 * Q; }
			else if (F.Solid == ESolid::Sphere) { Top *= 0.5 + 0.5 * FMath::Sqrt(1.0 - Q * Q); }
			const float Z = float((F.Base + Top) * Pen.SightK + GroundLiftM(S, F.C) / Tilt);
			if (Z < Cell.Z) { continue; }
			Cell.Z = Z;
			Cell.bSolid = true;
			// 게임 속 건물 색 그대로 — 멀리서도 주변 블록과 구별되게 조금 진하게
			C = FRgb((uint32(F.Color.R) << 16) | (uint32(F.Color.G) << 8) | F.Color.B);
			C.Mix(FRgb(0xD8D2C2), 0.3f);
			if (Sd > -FMath::Max(1.0, Mpp)) { C.Mul(0.82f); }
		}
		for (const FBridge& Br : S.Bridges)
		{
			const double D = SegDist(P, Br.A, Br.B), H = FMath::Max(Br.Half, 1.4 * Mpp);
			if (D > H + 2.0 * Mpp + 2.0) { continue; }
			C.Mix(ArterialEdge, Cover(D - H - FMath::Max(1.0, 0.6 * Mpp), Mpp));
			C.Mix(Arterial, Cover(D - H, Mpp));
			if (D < H) { Cell.Z = float(Br.Height * Pen.BuildK); Cell.bSolid = true; }
		}
		return C;
	}
}

double FPGMapCarto::GroundLiftM(const FMapScene& Scene, const FVector2D& P)
{
	double Z = 0.0;
	for (const FHill& H : Scene.Hills)
	{
		const FVector2D U = (P - H.C) / H.R;
		if (U.SizeSquared() < 1.0) { Z += HillAt(H, U.X, U.Y) * H.H * Scene.HillK; }
	}
	return Z * Tilt;
}

void FPGMapCarto::Render(const FMapScene& Scene, const FBox2D& WorldM, int32 W, int32 H, TArray<FColor>& Out)
{
	const double T0 = FPlatformTime::Seconds();
	Out.SetNumUninitialized(W * H);
	const double Mpp = WorldM.GetSize().Y / FMath::Max(1, W);
	const double MppX = WorldM.GetSize().X / FMath::Max(1, H);
	const FPen Pen(Scene, Mpp);
	const bool bFlat = Scene.Theme == ETheme::Space;

	// 남쪽 아래에서 화면 안으로 솟아 들어오는 것까지 — 보이는 범위 근처의 가장 높은 것만큼 여유를 둡니다
	double MaxZ = bFlat ? 0.0 : 120.0 * Pen.BuildK;
	if (!bFlat)
	{
		auto Near = [&](const FVector2D& C, double R, double Z) { if (WorldM.ExpandBy(R + Z * Tilt).IsInside(C)) { MaxZ = FMath::Max(MaxZ, Z); } };
		for (const FHill& Hi : Scene.Hills) { Near(Hi.C, Hi.R, Hi.H * Scene.HillK); }
		for (const FFootprint& F : Scene.Landmarks) { Near(F.C, F.Half.GetMax(), (F.Base + F.Height) * Pen.SightK + GroundLiftM(Scene, F.C) / Tilt); }
		for (const FBridge& B : Scene.Cliffs) { MaxZ = FMath::Max(MaxZ, B.Height * 1.3); }
		if (Pen.bHouses) { for (const float Bh : Scene.BuildingH) { MaxZ = FMath::Max(MaxZ, Bh * Pen.BuildK); } }
	}

	// 계단 현상을 줄이려 가로·세로 두 배로 뽑습니다 (4K 처럼 큰 그림은 한 배)
	const int32 Ss = !bFlat && int64(W) * H <= 2600000 ? 2 : 1;
	const double StepY = Mpp / Ss, StepX = MppX / Ss;
	const int32 South = FMath::CeilToInt32(MaxZ * Tilt / StepX) + 2, North = bFlat ? 0 : FMath::CeilToInt32(Pen.Depth * Tilt / StepX) + 1;
	const int32 Cw = W * Ss, Ch = H * Ss + South + North;
	const double X0 = WorldM.Min.X - South * StepX;   // 0번 줄의 남쪽 끝
	TArray<FCell> Cells;
	Cells.SetNum(int64(Cw) * Ch);
	// 32×32 칸 타일 — 강·도시 경계에서 충분히 먼 타일은 거리를 한 번만 재서 씁니다 (점이 많은 다각형이 가장 느림)
	constexpr int32 Tile = 32;
	const int32 Tw = FMath::DivideAndRoundUp(Cw, Tile), Th = FMath::DivideAndRoundUp(Ch, Tile);
	ParallelFor(Tw * Th, [&](int32 T)
	{
		const int32 C0 = (T % Tw) * Tile, R0 = (T / Tw) * Tile;
		const int32 C1 = FMath::Min(C0 + Tile, Cw), R1 = FMath::Min(R0 + Tile, Ch);
		const FVector2D Mid(X0 + (R0 + R1) * 0.5 * StepX, WorldM.Min.Y + (C0 + C1) * 0.5 * StepY);
		const double Margin = 0.5 * Tile * FMath::Sqrt(StepX * StepX + StepY * StepY) + 130.0 + 4.0 * Mpp;
		TArray<double, TInlineAllocator<32>> Far;
		for (const FSurface& Sf : Scene.Surfaces)
		{
			const double D = Sf.EllipseR.X > 0.0 ? 0.0 : SurfaceDist(Sf, Mid);   // 타원 거리는 근사라 건너뜀
			Far.Add(FMath::Abs(D) > Margin + (Sf.Type == ELand::Urban ? 800.0 : 0.0) ? D : 0.0);
		}
		for (int32 R = R0; R < R1; ++R)
		{
			FCell* Row = Cells.GetData() + int64(R) * Cw;
			for (int32 C = C0; C < C1; ++C)
			{
				Row[C].C = Shade(Scene, Pen, FVector2D(X0 + (R + 0.5) * StepX, WorldM.Min.Y + (C + 0.5) * StepY), Row[C], &Far);
			}
		}
	});

	// 그림자 — 북서쪽 이웃에서 내려오는 그늘 높이를 한 번 훑어 내립니다
	if (!bFlat)
	{
		const float Drop = float(FMath::Sqrt(StepX * StepX + StepY * StepY) / ShadowLen);
		const float Soft = float(FMath::Max(2.0 * Mpp, 6.0));
		TArray<float> Prev, Cur;
		Prev.Init(-1.0e6f, Cw + 1);
		Cur.Init(-1.0e6f, Cw + 1);
		for (int32 R = Ch - 1; R >= 0; --R)
		{
			FCell* Row = Cells.GetData() + int64(R) * Cw;
			for (int32 C = 0; C < Cw; ++C)
			{
				const float Shadow = Prev[C] - Drop;   // Prev[C] = 윗줄(북) C-1 칸
				const float Z = Row[C].Z;
				const float Dark = FMath::Clamp((Shadow - Z) / Soft, 0.f, 1.f);
				if (Dark > 0.f) { Row[C].C.R *= 1.f - 0.36f * Dark; Row[C].C.G *= 1.f - 0.33f * Dark; Row[C].C.B *= 1.f - 0.24f * Dark; }
				Cur[C + 1] = FMath::Max(Z, Shadow);
			}
			Swap(Prev, Cur);
		}
	}

	// 빗각 투영 — 세로줄마다 남쪽에서 북쪽으로 걸으며, 앞의 것에 가리지 않은 만큼만 칠합니다
	ParallelFor(W, [&](int32 Col)
	{
		TArray<FVector3f> Sum;
		Sum.SetNumZeroed(H);
		for (int32 Sub = 0; Sub < Ss; ++Sub)
		{
			const FCell* P = Cells.GetData() + Col * Ss + Sub;
			double Top = -1.0e9;       // 지금까지 칠한 화면 높이 (아래 = 0, 픽셀)
			float PrevZ = P->Z;
			for (int32 R = 0; R < Ch; ++R, P += Cw)
			{
				const double Ground = (R + 1 - South) / double(Ss);
				const double Sy = Ground + P->Z * Tilt / MppX;
				const float Rise = P->Z - PrevZ;
				const bool bFromWater = PrevZ < 0.f;
				PrevZ = P->Z;
				if (Sy <= Top) { continue; }
				double Lo = FMath::Max(Top, 0.0);
				const double Hi = FMath::Min(Sy, double(H));
				Top = Sy;
				const bool bWall = Rise > 2.5f * float(StepX) && (P->bSolid || bFromWater);
				const double WallTop = bWall ? Sy - 1.0 / Ss : -1.0e9;   // 맨 위 한 칸은 지붕
				while (Lo < Hi)
				{
					const int32 Px = FMath::Min(int32(Lo), H - 1);
					const double End = FMath::Min(Hi, double(Px + 1));
					FRgb C = P->C;
					if (Lo < WallTop)
					{
						if (P->bSolid)
						{
							// 남쪽 벽 — 지붕보다 어둡고, 아래로 갈수록 더. 가까이서는 층 띠
							const double Up = (Lo - Ground) * MppX / Tilt;
							C.Mul(0.66f + 0.12f * float(FMath::Clamp(Up / FMath::Max(1.0f, P->Z), 0.0, 1.0)));
							const double Floor = 12.0;
							if (Floor * Tilt / MppX > 3.0 && FMath::Frac(Up / Floor) < 0.4) { C.Mix(FRgb(0x20262B), 0.35f); }
						}
						else { C = BankWall; }
					}
					const float A = float(End - Lo) / Ss;
					Sum[Px] += FVector3f(C.R, C.G, C.B) * A;
					Lo = End;
				}
				if (Top >= H) { break; }
			}
		}
		for (int32 Px = 0; Px < H; ++Px)
		{
			const FVector3f& C = Sum[Px];
			Out[(H - 1 - Px) * W + Col] = FColor(uint8(FMath::Clamp(C.X + 0.5f, 0.f, 255.f)), uint8(FMath::Clamp(C.Y + 0.5f, 0.f, 255.f)), uint8(FMath::Clamp(C.Z + 0.5f, 0.f, 255.f)), 255);
		}
	});
	UE_LOG(LogFPGCarto, Log, TEXT("지도 그림 %d×%d (%.1f m/px, 칸 %d×%d) %.0f ms"), W, H, Mpp, Cw, Ch, (FPlatformTime::Seconds() - T0) * 1000.0);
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

	TArray<TPair<FVector2D, double>> Peaks;
	for (const FFPGMapLayoutRow& Row : Data.Rows)
	{
		TArray<FVector2D> Pts;
		if (Row.Kind == KindMountain && ParsePoints(Row.Points, Pts) && Pts.Num() > 0) { Peaks.Emplace(PxToM(Pts[0]), Row.Width * 0.5); }
	}
	auto OnHill = [&Peaks](const FVector2D& P) { for (const auto& K : Peaks) { if (FVector2D::Distance(P, K.Key) < K.Value * 0.5) { return true; } } return false; };
	for (const FFPGMapLayoutRow& Row : Data.Rows)
	{
		TArray<FVector2D> Pts;
		if (!ParsePoints(Row.Points, Pts) || Pts.Num() == 0) { continue; }
		if (Row.Kind == KindWall)
		{
			for (int32 i = 0; i + 1 < Pts.Num(); ++i) { S->Cliffs.Add({ PxToM(Pts[i]), PxToM(Pts[i + 1]), Row.Width * 0.5, Row.Height }); }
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
			S->Bridges.Add({ PxToM(Pts[0]), PxToM(Pts[1]), Row.Width * 0.5, FMath::Max(15.0, double(Row.Altitude)) });
		}
		else if (Row.Kind == KindLandmark && Row.Altitude < 1000.f)   // 산 위 눈 덮개(케냐)는 건물이 아닙니다
		{
			const double D = (Row.Shape == TEXT("Box") && Row.Count > 0) ? Row.Count : Row.Width;
			S->Landmarks.Add({ PxToM(Pts[0]), FVector2D(Row.Width, D) * 0.5, Row.Shape != TEXT("Box"),
				Row.Shape == TEXT("Box") ? ESolid::Box : (Row.Shape == TEXT("Cone") ? ESolid::Cone : (Row.Shape == TEXT("Sphere") ? ESolid::Sphere : ESolid::Cylinder)),
				// 산 위에 선 탑(남산타워)의 고도는 산 높이 — 산은 따로 솟으니 뺍니다
				OnHill(PxToM(Pts[0])) ? 0.0 : double(Row.Altitude), FMath::Max(20.0, double(Row.Height)), FColor::FromHex(Row.Color) });
		}
		else if (Row.Kind == KindLabel && Pts.Num() >= 2)
		{
			FVector2D A = PxToWorld(Pts[0]), B = PxToWorld(Pts[1]);
			int32 Ax; int64 Line;
			if (SnapRoadLabel(Row, A, B, Ax, Line)) { S->Arterials[Ax].Add(Line); }
		}
	}

	double Steep = 0.0;
	for (const FHill& H : S->Hills) { Steep = FMath::Max(Steep, H.H / H.R); }
	S->HillK = Steep > 0.0 ? FMath::Clamp(0.95 / Steep, 0.45, 3.4) : 1.0;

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
				const TArray<float>* Hs = OccupiedHeights.Find(Pair.Key);
				double Area = 0.0, Volume = 0.0;
				for (int32 Bi = 0; Bi < Pair.Value.Num(); ++Bi)
				{
					const FBox2D& B = Pair.Value[Bi];
					// 자리만 잡고 강·경로 때문에 서지 않은 건물은 뺍니다 (AddBuildingModel 은 자리를 먼저 적습니다)
					const FVector2D L = B.GetCenter(), Half = B.GetExtent() - FVector2D(2.0, 2.0);
					const FVector2D Wm(Cs * L.X - Sn * L.Y, Sn * L.X + Cs * L.Y);
					if (Half.X < 2.0 || Half.Y < 2.0 || IsBlockedForScatter(Data.Frame.ToPx(Wm * M), MetersToPx(Half.GetMax()))) { continue; }
					S->Buildings.Add(FBox2f(FVector2f(L - Half), FVector2f(L + Half)));
					const float Bh = Hs && Hs->IsValidIndex(Bi) ? (*Hs)[Bi] : 12.f;
					S->BuildingH.Add(Bh);
					Area += Half.X * Half.Y;
					Volume += Half.X * Half.Y * Bh;
				}
				Info.MeanH = Area > 0.0 ? float(Volume / Area) : 0.f;
				Info.Num = S->Buildings.Num() - Info.First;
				// FillBlock 의 서울 아파트 단지와 같은 조건
				if (MapId == TEXT("MAP_SEOUL") && Info.Num > 0 && FPGRoadGrid::BlockHash(Pair.Key, 23u) < 0.22f) { Info.Kind = EBlock::Apartment; }
			}
			// 멀리서 보는 블록 높이 — 이웃 5×5 평균을 섞어 도심은 높고 변두리는 낮은 완만한 빌딩 숲으로.
			// (성능 때문에 건물을 듬성듬성 세운 먼 동네가 점박이로 보이지 않게)
			TArray<float> Own;
			for (const FBlockInfo& Bi : S->Blocks) { Own.Add(Bi.MeanH); }
			const FIntPoint Dim = S->BlockDim;
			for (int32 x = 0; x < Dim.X; ++x)
			{
				for (int32 y = 0; y < Dim.Y; ++y)
				{
					float Sum = 0.f; int32 N = 0;
					for (int32 dx = -2; dx <= 2; ++dx)
					{
						for (int32 dy = -2; dy <= 2; ++dy)
						{
							if (x + dx < 0 || y + dy < 0 || x + dx >= Dim.X || y + dy >= Dim.Y) { continue; }
							const float H = Own[(x + dx) * Dim.Y + y + dy];
							if (H > 0.f) { Sum += H; ++N; }
						}
					}
					const float Mine = Own[x * Dim.Y + y], Avg = N > 0 ? Sum / N : 0.f;
					const float Dense = FMath::Clamp(N / 10.f, 0.25f, 1.f);   // 외딴 건물은 낮게 — 먼지처럼 보이지 않게
					S->Blocks[x * Dim.Y + y].MeanH = (Mine > 0.f ? 0.35f * Mine + 0.65f * Avg : 0.85f * Avg) * Dense;
				}
			}
			for (const FIntPoint& B : ParkBlocks) { S->Blocks[(B.X - Lo.X) * S->BlockDim.Y + B.Y - Lo.Y].Kind = EBlock::Park; }
		}
	}
	return S;
}
