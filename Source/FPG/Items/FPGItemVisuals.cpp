#include "Items/FPGItemVisuals.h"

#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInstanceDynamic.h"

#define LOCTEXT_NAMESPACE "FPGItemVisuals"

namespace FPGItemVisuals
{
	const FName PickupCrateId(TEXT("PICKUP_CRATE"));
	const FName AircraftCrateId(TEXT("AIRCRAFT_CRATE"));

	FLinearColor Hex(const TCHAR* InHex)
	{
		return FLinearColor(FColor::FromHex(InHex));
	}

	namespace
	{
		// ── 팔레트 (시안 ItemRoster 의 재질색) ──
		const FLinearColor White()   { return Hex(TEXT("E9EEF3")); }
		const FLinearColor Metal()   { return Hex(TEXT("A7B2BD")); }
		const FLinearColor Gun()     { return Hex(TEXT("4A535D")); }
		const FLinearColor Dark()    { return Hex(TEXT("2B323A")); }
		const FLinearColor Black()   { return Hex(TEXT("0D1014")); }
		const FLinearColor Orange()  { return Hex(TEXT("EE7A2E")); }
		const FLinearColor Red()     { return Hex(TEXT("D8323F")); }
		const FLinearColor Gold()    { return Hex(TEXT("F2B545")); }
		const FLinearColor Copper()  { return Hex(TEXT("C9733A")); }
		const FLinearColor Blue()    { return Hex(TEXT("2F96DA")); }
		const FLinearColor Green()   { return Hex(TEXT("36B983")); }
		const FLinearColor Olive()   { return Hex(TEXT("727852")); }
		const FLinearColor Yellow()  { return Hex(TEXT("FFC23D")); }
		const FLinearColor Smoke()   { return Hex(TEXT("C3CCD5")); }
		// 발광색 — 선형값을 키워 블룸이 걸리게 합니다.
		const FLinearColor GlowCyan()   { return Hex(TEXT("5CE8FF")) * 6.f; }
		const FLinearColor GlowRed()    { return Hex(TEXT("FF4D5E")) * 8.f; }
		const FLinearColor GlowOrange() { return Hex(TEXT("FFB35C")) * 10.f; }
		const FLinearColor GlowPurple() { return Hex(TEXT("C9A2FF")) * 6.f; }
		FLinearColor GlassOf(const TCHAR* InHex, float Alpha) { FLinearColor C = Hex(InHex); C.A = Alpha; return C; }

		/** 레시피 작성용 도우미. 원통·원뿔은 엔진 메시의 Z 축이 길이 방향입니다. */
		struct FRecipe
		{
			TArray<FPart>& P;

			FPart& Add(EShape S, const FVector& C, const FVector& Size, const FRotator& R, const FLinearColor& Col, EMat M = EMat::Lit)
			{
				FPart& Part = P.AddDefaulted_GetRef();
				Part.Shape = S; Part.Center = C; Part.Size = Size; Part.Rotation = R; Part.Color = Col; Part.Mat = M;
				return Part;
			}
			FPart& Box(const FVector& C, const FVector& S, const FLinearColor& Col, const FRotator& R = FRotator::ZeroRotator, EMat M = EMat::Lit)
			{ return Add(EShape::Cube, C, S, R, Col, M); }
			FPart& Ball(const FVector& C, const FVector& S, const FLinearColor& Col, EMat M = EMat::Lit)
			{ return Add(EShape::Sphere, C, S, FRotator::ZeroRotator, Col, M); }
			// Pitch −90 → 메시 +Z 가 +X 를 향함
			FPart& CylX(const FVector& C, double Len, double D, const FLinearColor& Col, EMat M = EMat::Lit)
			{ return Add(EShape::Cylinder, C, FVector(D, D, Len), FRotator(-90, 0, 0), Col, M); }
			FPart& CylY(const FVector& C, double Len, double D, const FLinearColor& Col, EMat M = EMat::Lit)
			{ return Add(EShape::Cylinder, C, FVector(D, D, Len), FRotator(0, 0, 90), Col, M); }
			FPart& CylZ(const FVector& C, double Len, double D, const FLinearColor& Col, EMat M = EMat::Lit)
			{ return Add(EShape::Cylinder, C, FVector(D, D, Len), FRotator::ZeroRotator, Col, M); }
			/** 원뿔 꼭짓점이 Dir 방향. */
			FPart& ConeDir(const FVector& C, const FVector& Dir, double Len, double D, const FLinearColor& Col, EMat M = EMat::Lit)
			{ return Add(EShape::Cone, C, FVector(D, D, Len), FRotationMatrix::MakeFromZ(Dir.GetSafeNormal()).Rotator(), Col, M); }
			/** 두 점을 잇는 막대 (팔·다리·호). */
			FPart& Rod(const FVector& A, const FVector& B, double Thick, const FLinearColor& Col, EMat M = EMat::Lit)
			{
				const FVector D = B - A;
				return Add(EShape::Cube, (A + B) * 0.5, FVector(D.Size(), Thick, Thick), D.Rotation(), Col, M);
			}
		};

		void Vulcan(FRecipe& R)
		{
			R.CylX(FVector(-55, 0, 0), 70, 54, Dark());
			R.Ball(FVector(-90, 0, 0), FVector(30, 54, 54), Gun());
			R.Box(FVector(-55, 0, -34), FVector(34, 22, 18), Gun());
			for (int32 k = 0; k < 6; ++k)
			{
				const double A = FMath::DegreesToRadians(60.0 * k + 30.0);
				R.CylX(FVector(42, 15 * FMath::Cos(A), 15 * FMath::Sin(A)), 130, 10, Metal());
			}
			R.CylX(FVector(-12, 0, 0), 10, 46, Gun());
			R.CylX(FVector(40, 0, 0), 8, 44, Gun());
			R.CylX(FVector(100, 0, 0), 8, 44, Dark());
		}

		void Missile(FRecipe& R)
		{
			R.CylX(FVector(0, 0, 0), 160, 24, White());
			R.ConeDir(FVector(95, 0, 0), FVector::ForwardVector, 30, 24, White());
			R.Ball(FVector(109, 0, 0), FVector(8), Hex(TEXT("9FE3FF")), EMat::Glass);
			R.CylX(FVector(52, 0, 0), 6, 25, Red());
			R.CylX(FVector(-40, 0, 0), 5, 25, Orange());
			R.CylX(FVector(-84, 0, 0), 10, 18, Gun());
			for (int32 k = 0; k < 4; ++k)
			{
				const FRotator Roll(0, 0, 90.0 * k + 45.0);
				R.Box(Roll.RotateVector(FVector(-68, 0, 20)), FVector(30, 2, 18), Dark(), Roll);
				R.Box(Roll.RotateVector(FVector(42, 0, 16)), FVector(14, 2, 10), Dark(), Roll);
			}
		}

		void RocketPod(FRecipe& R)
		{
			R.CylX(FVector(0, 0, 0), 140, 72, White());
			R.ConeDir(FVector(-85, 0, 0), -FVector::ForwardVector, 30, 72, White());
			R.CylX(FVector(71, 0, 0), 3, 66, Dark());
			R.CylX(FVector(-30, 0, 0), 6, 74, Gun());
			R.CylX(FVector(40, 0, 0), 6, 74, Gun());
			R.Box(FVector(-15, 0, 38), FVector(10, 8, 8), Gun());
			R.Box(FVector(25, 0, 38), FVector(10, 8, 8), Gun());
			const FVector2D Holes[] = { {0, 0}, {20, 0}, {-20, 0}, {10, 17}, {-10, 17}, {10, -17}, {-10, -17} };
			for (const FVector2D& H : Holes)
			{
				R.CylX(FVector(73, H.X, H.Y), 2, 15, Black());
				R.ConeDir(FVector(76, H.X, H.Y), FVector::ForwardVector, 8, 10, Orange());
			}
		}

		void LaserLance(FRecipe& R)
		{
			R.Box(FVector(-62, 0, 0), FVector(74, 42, 42), Dark());
			R.Box(FVector(-62, 0, 22), FVector(52, 26, 2), GlowCyan(), FRotator::ZeroRotator, EMat::Glow);
			R.CylX(FVector(30, 0, 0), 110, 22, Metal());
			for (const double X : { -5.0, 15.0, 35.0, 55.0 }) { R.CylX(FVector(X, 0, 0), 7, 34, Copper()); }
			R.CylX(FVector(92, 0, 0), 18, 36, Gun());
			R.Ball(FVector(102, 0, 0), FVector(8, 26, 26), GlowRed(), EMat::Glow).bLight = true;
		}

		void SkyMine(FRecipe& R)
		{
			R.Ball(FVector::ZeroVector, FVector(72), Gun());
			R.CylZ(FVector::ZeroVector, 8, 74, Yellow());
			const FVector Dirs[] = {
				{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, -1},
				{1, 1, 1}, {1, -1, 1}, {-1, 1, 1}, {-1, -1, 1}, {1, 1, -1}, {1, -1, -1}, {-1, 1, -1}, {-1, -1, -1} };
			for (const FVector& D : Dirs)
			{
				const FVector N = D.GetSafeNormal();
				R.ConeDir(N * 44.0, N, 26, 12, Metal());
			}
			R.Ball(FVector(0, 0, 38), FVector(14), GlowRed(), EMat::Glow).bLight = true;
		}

		void Emp(FRecipe& R)
		{
			R.CylZ(FVector(0, 0, -34), 10, 84, Gun());
			R.CylZ(FVector(0, 0, 0), 60, 72, Dark());
			for (const double Z : { -16.0, 0.0, 16.0 }) { R.CylZ(FVector(0, 0, Z), 7, 76, Copper()); }
			R.CylZ(FVector(0, 0, 32), 4, 76, Metal());
			R.Ball(FVector(0, 0, 36), FVector(58, 58, 52), GlassOf(TEXT("5CC8FF"), 0.35f), EMat::Glass);
			R.Ball(FVector(0, 0, 44), FVector(20), GlowCyan(), EMat::Glow).bLight = true;
			// 방전 호
			R.Rod(FVector(0, 0, 60), FVector(-14, 8, 78), 2.5, GlowCyan(), EMat::Glow);
			R.Rod(FVector(-14, 8, 78), FVector(-6, 4, 90), 2.5, GlowCyan(), EMat::Glow);
			R.Rod(FVector(8, 0, 58), FVector(26, 6, 70), 2.5, GlowCyan(), EMat::Glow);
			R.Rod(FVector(26, 6, 70), FVector(22, 4, 86), 2.5, GlowCyan(), EMat::Glow);
		}

		void DroneUnit(FRecipe& R, const FVector& O, double S)
		{
			R.Ball(O + FVector(0, 0, 0) * S, FVector(50, 36, 16) * S, White());
			R.Ball(O + FVector(6, 0, 7) * S, FVector(24, 18, 10) * S, Dark());
			R.Ball(O + FVector(24, 0, -3) * S, FVector(7) * S, GlowRed(), EMat::Glow);
			for (const FVector2D M : { FVector2D(1, 1), FVector2D(1, -1), FVector2D(-1, 1), FVector2D(-1, -1) })
			{
				const FVector Motor = O + FVector(M.X * 34, M.Y * 34, 2) * S;
				R.Rod(O, Motor, 5 * S, Gun());
				R.CylZ(Motor, 10 * S, 10 * S, Dark());
				R.CylZ(Motor + FVector(0, 0, 6) * S, 1 * S, 40 * S, GlassOf(TEXT("D8E8F2"), 0.35f), EMat::Glass);
			}
		}

		/** 드론 운용기(AIRCRAFT_HIVE, D-76)의 날개형 무인기 한 기 — 길이 약 1.2 m (게임에서는 ×3.5). */
		void WingDrone(FRecipe& R)
		{
			R.Ball(FVector(0, 0, 0), FVector(110, 30, 18), Gun());              // 몸통
			R.Ball(FVector(20, 0, 7), FVector(40, 18, 11), Dark());             // 센서 돔
			R.Ball(FVector(52, 0, -2), FVector(9), GlowRed(), EMat::Glow);      // 앞 센서 (붉은 눈)
			for (const double Side : { 1.0, -1.0 })
			{
				R.Box(FVector(-16, Side * 32, 0), FVector(46, 60, 4), Metal(), FRotator(0, Side * -28, 0));   // 후퇴 날개
				R.Box(FVector(-36, Side * 60, 5), FVector(16, 4, 14), Dark());                              // 날개 끝 핀
				R.Ball(FVector(-30, Side * 62, 0), FVector(5), GlowCyan(), EMat::Glow);                     // 항법등
			}
			R.CylX(FVector(-54, 0, 0), 14, 16, Dark());                         // 노즐
			R.Ball(FVector(-62, 0, 0), FVector(11), GlowOrange(), EMat::Glow);  // 엔진 불빛
		}

		void DroneSwarm(FRecipe& R)
		{
			DroneUnit(R, FVector(10, 0, 0), 1.35);
			DroneUnit(R, FVector(-70, -60, 45), 0.75);
			DroneUnit(R, FVector(-40, 80, 70), 0.6);
		}

		void Railgun(FRecipe& R)
		{
			R.Box(FVector(-72, 0, 0), FVector(72, 48, 48), Dark());
			R.Box(FVector(-90, 0, 0), FVector(5, 49, 49), Gold());
			R.Box(FVector(-80, 0, 0), FVector(5, 49, 49), Gold());
			R.Box(FVector(-60, 25, 8), FVector(26, 2, 10), GlowCyan(), FRotator::ZeroRotator, EMat::Glow);
			R.Box(FVector(32, 0, 17), FVector(140, 12, 9), Metal());
			R.Box(FVector(32, 0, -17), FVector(140, 12, 9), Metal());
			R.Box(FVector(32, 0, 0), FVector(136, 4, 20), GlowCyan(), FRotator::ZeroRotator, EMat::Glow).bLight = true;
			for (const double X : { -10.0, 30.0, 70.0 }) { R.Box(FVector(X, 0, 0), FVector(8, 18, 48), Gun()); }
			R.Box(FVector(104, 0, 0), FVector(8, 22, 52), Gold());
		}

		void Flare(FRecipe& R)
		{
			R.Box(FVector(-45, 0, -12), FVector(64, 52, 40), Gun());
			for (int32 i = 0; i < 3; ++i)
			{
				const FVector C(-62 + i * 17, 0, 18);
				R.CylZ(C, 22, 13, Metal());
				R.Ball(C + FVector(0, 0, 11), FVector(13, 13, 5), i == 1 ? Dark() : Orange());
			}
			const FVector Smoke1[] = { {-20, 0, 28}, {-2, 2, 40}, {16, 4, 52}, {34, 6, 62} };
			double Sz = 18;
			for (const FVector& P : Smoke1) { R.Ball(P, FVector(Sz), Smoke()); Sz += 5; }
			R.Ball(FVector(58, 8, 70), FVector(26), GlowOrange(), EMat::Glow).bLight = true;
			R.Ball(FVector(-4, -2, 20), FVector(16), Smoke());
			R.Ball(FVector(18, -6, 14), FVector(20), Smoke());
			R.Ball(FVector(44, -10, 12), FVector(18), GlowOrange(), EMat::Glow);
		}

		void RepairPack(FRecipe& R)
		{
			R.Box(FVector(0, 0, 0), FVector(110, 70, 62), White());
			R.Box(FVector(0, 0, -26), FVector(112, 72, 6), Green());
			R.Box(FVector(0, 36, 4), FVector(14, 2, 40), Green());
			R.Box(FVector(0, 36, 4), FVector(40, 2, 14), Green());
			R.Box(FVector(56, 0, 10), FVector(2, 30, 10), Dark());
			R.Box(FVector(-20, 0, 40), FVector(6, 8, 14), Dark());
			R.Box(FVector(20, 0, 40), FVector(6, 8, 14), Dark());
			R.Box(FVector(0, 0, 48), FVector(46, 8, 6), Dark());
		}

		void ShieldField(FRecipe& R)
		{
			R.CylZ(FVector(0, 0, -30), 16, 112, Dark());
			R.CylZ(FVector(0, 0, -21), 2, 64, GlowCyan(), EMat::Glow).bLight = true;
			R.Ball(FVector(0, 0, -22), FVector(160, 160, 150), GlassOf(TEXT("7FD8FF"), 0.28f), EMat::Glass);
		}

		void Nitro(FRecipe& R)
		{
			for (const double Y : { -22.0, 22.0 })
			{
				R.CylZ(FVector(0, Y, 0), 90, 36, Blue());
				R.Ball(FVector(0, Y, 45), FVector(36, 36, 24), Blue());
				R.CylZ(FVector(0, Y, 4), 18, 37, White());
				R.CylZ(FVector(0, Y, 62), 12, 12, Metal());
				R.Box(FVector(0, Y, 70), FVector(20, 8, 6), Gun());
			}
			R.CylY(FVector(0, 0, 76), 44, 5, Dark());
			R.CylY(FVector(0, 46, 20), 4, 30, White());
			R.Box(FVector(3, 48.5, 23), FVector(10, 1, 2), Red(), FRotator(0, 0, 0));
		}

		void SmokeTrail(FRecipe& R)
		{
			const FRotator Tilt(0, 0, -20);
			R.Add(EShape::Cylinder, FVector(-40, 0, -10), FVector(38, 38, 72), Tilt, Olive());
			R.Add(EShape::Cylinder, FVector(-40, 3, -2), FVector(39, 39, 8), Tilt, Yellow());
			R.Add(EShape::Cylinder, FVector(-40, -12, 28), FVector(14, 14, 12), Tilt, Metal());
			const FVector Puffs[] = { {-10, -10, 48}, {20, -14, 62}, {52, -16, 72}, {84, -16, 74}, {36, -4, 34}, {70, -6, 42} };
			const double Sizes[] = { 40, 50, 56, 50, 36, 42 };
			for (int32 i = 0; i < 6; ++i) { R.Ball(Puffs[i], FVector(Sizes[i]), Smoke()); }
		}

		void WindDraft(FRecipe& R)
		{
			R.CylX(FVector(-52, 0, 0), 44, 84, Dark());
			R.CylX(FVector(0, 0, 0), 70, 124, Metal());
			R.CylX(FVector(36, 0, 0), 2, 108, Black());
			R.Ball(FVector(40, 0, 0), FVector(22), Gun());
			for (int32 k = 0; k < 7; ++k)
			{
				const FRotator Roll(20, 0, 360.0 / 7 * k);
				R.Box(FRotator(0, 0, 360.0 / 7 * k).RotateVector(FVector(39, 0, 28)), FVector(3, 16, 40), White(), Roll);
			}
			const FLinearColor Streak = Hex(TEXT("BDEFFF")) * 2.f;
			for (const FVector& P : { FVector(130, 0, 46), FVector(140, 0, 0), FVector(130, 0, -46), FVector(-140, 0, 40), FVector(-150, 0, -36) })
			{
				R.Box(P, FVector(90, 2, 2), Streak, FRotator::ZeroRotator, EMat::Glow);
			}
		}

		void TeleportMark(FRecipe& R)
		{
			for (int32 k = 0; k < 3; ++k)
			{
				const double A = FMath::DegreesToRadians(120.0 * k + 30.0);
				R.Rod(FVector(0, 0, 0), FVector(40 * FMath::Cos(A), 40 * FMath::Sin(A), -50), 5, Gun());
			}
			R.CylZ(FVector(0, 0, 20), 44, 24, Dark());
			R.Ball(FVector(0, 0, 46), FVector(16), GlowPurple(), EMat::Glow).bLight = true;
			const double Rings[][2] = { { 64, 120 }, { 84, 86 }, { 100, 52 } };
			for (const auto& Ring : Rings)
			{
				R.CylZ(FVector(0, 0, Ring[0]), 1.5, Ring[1], GlassOf(TEXT("C9A2FF"), 0.45f), EMat::Glass);
			}
		}

		void Jet(FRecipe& R, const FVector& O, double Yaw)
		{
			const FRotator Y(0, Yaw, 0);
			auto At = [&](const FVector& L) { return O + Y.RotateVector(L); };
			R.Add(EShape::Cylinder, At(FVector(0, 0, 0)), FVector(16, 16, 90), Y + FRotator(-90, 0, 0), White());
			R.ConeDir(At(FVector(55, 0, 0)), Y.RotateVector(FVector::ForwardVector), 22, 16, White());
			R.Box(At(FVector(-6, 0, 0)), FVector(32, 86, 3), White(), Y);
			R.Box(At(FVector(-40, 0, 12)), FVector(16, 2, 20), Metal(), Y);
			R.Box(At(FVector(-40, 0, 2)), FVector(14, 34, 2), Metal(), Y);
			R.Ball(At(FVector(20, 0, 8)), FVector(22, 10, 8), Hex(TEXT("9FE3FF")), EMat::Glass);
		}

		void RankSteal(FRecipe& R)
		{
			Jet(R, FVector(-20, -30, 40), 0);
			Jet(R, FVector(20, 30, -20), 180);
			const FLinearColor Arrow = GlowPurple() * 0.5f;
			auto Arc = [&](double From, double To, double Zc)
			{
				FVector Prev;
				for (int32 i = 0; i <= 8; ++i)
				{
					const double A = FMath::DegreesToRadians(FMath::Lerp(From, To, i / 8.0));
					const FVector P(80 * FMath::Cos(A), 80 * FMath::Sin(A), Zc);
					if (i > 0) { R.Rod(Prev, P, 5, Arrow, EMat::Glow); }
					Prev = P;
				}
				const double A = FMath::DegreesToRadians(To);
				const FVector Tangent(-FMath::Sin(A) * FMath::Sign(To - From), FMath::Cos(A) * FMath::Sign(To - From), 0);
				R.ConeDir(Prev + Tangent * 6, Tangent, 18, 16, Arrow, EMat::Glow);
			};
			Arc(200, 320, 10);
			Arc(20, 140, 10);
		}

		void Crate(FRecipe& R)
		{
			R.Box(FVector(0, 0, 0), FVector(80, 80, 70), Yellow());
			R.Box(FVector(0, 0, 0), FVector(82, 12, 72), Hex(TEXT("3A2A10")));
			R.Box(FVector(0, 0, 0), FVector(12, 82, 72), Hex(TEXT("3A2A10")));
			R.Ball(FVector(0, 0, 40), FVector(12), GlowCyan(), EMat::Glow).bLight = true;
			R.Ball(FVector(0, 0, 175), FVector(230, 230, 80), Orange());
			R.Ball(FVector(0, 0, 178), FVector(120, 120, 82), White());
			for (const FVector2D C : { FVector2D(1, 1), FVector2D(1, -1), FVector2D(-1, 1), FVector2D(-1, -1) })
			{
				R.Rod(FVector(C.X * 38, C.Y * 38, 34), FVector(C.X * 82, C.Y * 82, 160), 1.5, Hex(TEXT("E6EBF0")));
			}
		}

		void AircraftCrate(FRecipe& R)
		{
			R.Box(FVector(0, 0, 0), FVector(150, 70, 60), Hex(TEXT("E6EBF0")));
			R.Box(FVector(0, 0, -10), FVector(152, 72, 10), Blue());
			R.Box(FVector(0, 36, 10), FVector(60, 2, 8), Hex(TEXT("1F3A5F")));
			R.Box(FVector(0, 36, 10), FVector(14, 2, 34), Hex(TEXT("1F3A5F")));
			R.Ball(FVector(0, 0, 34), FVector(12), GlowCyan(), EMat::Glow).bLight = true;
			for (const float X : { -45.f, 45.f })
			{
				R.Ball(FVector(X, 0, 170), FVector(150, 150, 55), Blue());
				R.Ball(FVector(X, 0, 173), FVector(70, 70, 57), White());
				for (const FVector2D C : { FVector2D(1, 1), FVector2D(1, -1), FVector2D(-1, 1), FVector2D(-1, -1) })
				{
					R.Rod(FVector(X + C.X * 28, C.Y * 28, 28), FVector(X + C.X * 60, C.Y * 60, 152), 1.5, Hex(TEXT("E6EBF0")));
				}
			}
		}

		using FBuilder = void (*)(FRecipe&);

		const TMap<FName, FBuilder>& Builders()
		{
			static const TMap<FName, FBuilder> Map = {
				{ TEXT("ITEM_VULCAN"), &Vulcan },
				{ TEXT("ITEM_GUIDED_MISSILE"), &Missile },
				{ TEXT("ITEM_ROCKET_POD"), &RocketPod },
				{ TEXT("ITEM_LASER_LANCE"), &LaserLance },
				{ TEXT("ITEM_SKY_MINE"), &SkyMine },
				{ TEXT("ITEM_EMP_BURST"), &Emp },
				{ TEXT("ITEM_DRONE_SWARM"), &DroneSwarm },
				{ TEXT("WING_DRONE"), &WingDrone },   // 드론 운용기 (D-76) — 진열 목록에는 없음
				{ TEXT("ITEM_RAILGUN"), &Railgun },
				{ TEXT("ITEM_FLARE"), &Flare },
				{ TEXT("ITEM_REPAIR_PACK"), &RepairPack },
				{ TEXT("ITEM_SHIELD_FIELD"), &ShieldField },
				{ TEXT("ITEM_NITRO"), &Nitro },
				{ TEXT("ITEM_SMOKE_TRAIL"), &SmokeTrail },
				{ TEXT("ITEM_WIND_DRAFT"), &WindDraft },
				{ TEXT("ITEM_TELEPORT_MARK"), &TeleportMark },
				{ TEXT("ITEM_RANK_STEAL"), &RankSteal },
				// 팀전 역할 무기 (D-40) — 프로그래머 아트 단계라 기존 모형을 함께 씁니다
				{ TEXT("ITEM_SENTINEL_MISSILE"), &Missile },
				{ TEXT("ITEM_WRAITH_MISSILE"), &Missile },
				{ TEXT("ITEM_HAILSTORM_WARHEAD"), &Railgun },
				{ TEXT("ITEM_AEGIS_FLAK"), &RocketPod },
				{ PickupCrateId, &Crate },
				{ AircraftCrateId, &AircraftCrate },
			};
			return Map;
		}
	}

	const TArray<FName>& AllVisualIds()
	{
		static const TArray<FName> Ids = {
			TEXT("ITEM_VULCAN"), TEXT("ITEM_GUIDED_MISSILE"), TEXT("ITEM_ROCKET_POD"), TEXT("ITEM_LASER_LANCE"),
			TEXT("ITEM_SKY_MINE"), TEXT("ITEM_EMP_BURST"), TEXT("ITEM_DRONE_SWARM"), TEXT("ITEM_RAILGUN"),
			TEXT("ITEM_FLARE"), TEXT("ITEM_REPAIR_PACK"), TEXT("ITEM_SHIELD_FIELD"), TEXT("ITEM_NITRO"),
			TEXT("ITEM_SMOKE_TRAIL"), TEXT("ITEM_WIND_DRAFT"), TEXT("ITEM_TELEPORT_MARK"), TEXT("ITEM_RANK_STEAL"),
			TEXT("ITEM_SENTINEL_MISSILE"), TEXT("ITEM_WRAITH_MISSILE"), TEXT("ITEM_HAILSTORM_WARHEAD"), TEXT("ITEM_AEGIS_FLAK"),
			PickupCrateId };
		return Ids;
	}

	bool GetRecipe(FName ItemId, TArray<FPart>& OutParts)
	{
		OutParts.Reset();
		FRecipe R{ OutParts };
		if (const FBuilder* B = Builders().Find(ItemId))
		{
			(*B)(R);
			return true;
		}
		// 레시피 없음 — 눈에 띄는 대체 상자 (자홍).
		R.Box(FVector::ZeroVector, FVector(60), Hex(TEXT("FF3FA4")));
		return false;
	}

	FText GetDisplayName(FName ItemId)
	{
		static const TMap<FName, FText> Names = {
			{ TEXT("ITEM_VULCAN"), LOCTEXT("Vulcan", "기총") },
			{ TEXT("ITEM_GUIDED_MISSILE"), LOCTEXT("Missile", "유도 미사일") },
			{ TEXT("ITEM_ROCKET_POD"), LOCTEXT("Rocket", "로켓 포드") },
			{ TEXT("ITEM_LASER_LANCE"), LOCTEXT("Laser", "레이저 랜스") },
			{ TEXT("ITEM_SKY_MINE"), LOCTEXT("Mine", "기뢰") },
			{ TEXT("ITEM_EMP_BURST"), LOCTEXT("Emp", "EMP 버스트") },
			{ TEXT("ITEM_DRONE_SWARM"), LOCTEXT("Drone", "군집 드론") },
			{ TEXT("ITEM_RAILGUN"), LOCTEXT("Rail", "레일건") },
			{ TEXT("ITEM_FLARE"), LOCTEXT("Flare", "플레어") },
			{ TEXT("ITEM_REPAIR_PACK"), LOCTEXT("Repair", "긴급 수리 팩") },
			{ TEXT("ITEM_SHIELD_FIELD"), LOCTEXT("Shield", "차폐 필드") },
			{ TEXT("ITEM_NITRO"), LOCTEXT("Nitro", "니트로") },
			{ TEXT("ITEM_SMOKE_TRAIL"), LOCTEXT("Smoke", "연막 항적") },
			{ TEXT("ITEM_WIND_DRAFT"), LOCTEXT("Wind", "윈드 드래프트") },
			{ TEXT("ITEM_TELEPORT_MARK"), LOCTEXT("Teleport", "텔레포트 마커") },
			{ TEXT("ITEM_RANK_STEAL"), LOCTEXT("Steal", "순위 도둑") },
			{ TEXT("ITEM_SENTINEL_MISSILE"), LOCTEXT("SentinelMissile", "정찰 미사일") },
			{ TEXT("ITEM_WRAITH_MISSILE"), LOCTEXT("WraithMissile", "암살 유도탄") },
			{ TEXT("ITEM_HAILSTORM_WARHEAD"), LOCTEXT("Warhead", "대형 탄두") },
			{ TEXT("ITEM_AEGIS_FLAK"), LOCTEXT("Flak", "근접 폭발탄") },
			{ TEXT("PICKUP_CRATE"), LOCTEXT("Crate", "보급 상자") },
			{ TEXT("AIRCRAFT_CRATE"), LOCTEXT("AircraftCrate", "기체 랜덤박스") },
			// 드론 운용기 (D-76) — 킬 피드·전적표에 나오는 무기 이름
			{ TEXT("DRONE_GUN"), LOCTEXT("DroneGun", "드론 기총") },
			{ TEXT("DRONE_STRIKE"), LOCTEXT("DroneStrike", "드론 자폭") },
		};
		const FText* Found = Names.Find(ItemId);
		return Found ? *Found : FText::FromName(ItemId);
	}

	FLinearColor GradeColor(EItemGrade Grade)
	{
		switch (Grade)
		{
		case EItemGrade::Rare:      return Hex(TEXT("4D8DFF"));
		case EItemGrade::Epic:      return Hex(TEXT("B57BFF"));
		case EItemGrade::Legendary: return Hex(TEXT("F2A93B"));
		default:                    return Hex(TEXT("AEBBC8"));
		}
	}

	namespace
	{
		UStaticMesh* MeshFor(EShape S)
		{
			static const TCHAR* Paths[] = {
				TEXT("/Engine/BasicShapes/Cube.Cube"), TEXT("/Engine/BasicShapes/Cylinder.Cylinder"),
				TEXT("/Engine/BasicShapes/Sphere.Sphere"), TEXT("/Engine/BasicShapes/Cone.Cone") };
			return LoadObject<UStaticMesh>(nullptr, Paths[static_cast<int32>(S)]);
		}

		UMaterialInterface* MaterialFor(EMat M)
		{
			static const TCHAR* Paths[] = {
				TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"),
				TEXT("/Engine/EngineMaterials/EmissiveMeshMaterial.EmissiveMeshMaterial"),
				TEXT("/Engine/EngineDebugMaterials/M_SimpleTranslucent.M_SimpleTranslucent") };
			return LoadObject<UMaterialInterface>(nullptr, Paths[static_cast<int32>(M)]);
		}
	}

	void BuildInto(AActor* Owner, USceneComponent* Parent, FName ItemId, float Scale, bool bLights,
		TArray<TObjectPtr<UPrimitiveComponent>>& OutComponents, TArray<TObjectPtr<USceneComponent>>* OutAll)
	{
		if (!Owner || !Parent) { return; }

		TArray<FPart> Parts;
		GetRecipe(ItemId, Parts);

		for (const FPart& Part : Parts)
		{
			UStaticMesh* Mesh = MeshFor(Part.Shape);
			UMaterialInterface* Base = MaterialFor(Part.Mat);
			if (!Mesh || !Base) { continue; }

			// 엔진 기본 도형의 크기·피벗을 가정하지 않고 바운드에서 읽습니다 (FPGMapBlockout 과 같은 방식).
			const FBoxSphereBounds Bounds = Mesh->GetBounds();
			const FVector Unit = Bounds.BoxExtent * 2.0;
			const FVector MeshScale = Part.Size / Unit;
			const FVector Pivot = Part.Rotation.RotateVector(Bounds.Origin * MeshScale);

			UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(Owner, NAME_None, RF_Transient);
			C->CreationMethod = EComponentCreationMethod::UserConstructionScript;
			C->SetupAttachment(Parent);
			C->SetStaticMesh(Mesh);
			C->SetRelativeTransform(FTransform(Part.Rotation, (Part.Center - Pivot) * Scale, MeshScale * Scale));
			C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			C->SetCastShadow(Part.Mat == EMat::Lit);

			UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Base, Owner);
			MID->SetVectorParameterValue(TEXT("Color"), Part.Color);
			if (Part.Mat == EMat::Lit)
			{
				// 금속 느낌을 위해 거칠기를 낮춥니다 (BasicShapeMaterial 에 파라미터가 없으면 무시됨).
				MID->SetScalarParameterValue(TEXT("Roughness"), 0.35f);
			}
			C->SetMaterial(0, MID);
			C->RegisterComponent();
			Owner->AddInstanceComponent(C);
			OutComponents.Add(C);
			if (OutAll) { OutAll->Add(C); }

			if (bLights && Part.bLight)
			{
				UPointLightComponent* L = NewObject<UPointLightComponent>(Owner, NAME_None, RF_Transient);
				L->CreationMethod = EComponentCreationMethod::UserConstructionScript;
				L->SetupAttachment(Parent);
				L->SetRelativeLocation(Part.Center * Scale);
				FLinearColor LightColor = Part.Color;
				const float Peak = FMath::Max3(LightColor.R, LightColor.G, LightColor.B);
				if (Peak > 0.f) { LightColor /= Peak; }
				L->SetLightColor(LightColor);
				L->SetIntensity(2000.f * Scale);
				L->SetAttenuationRadius(250.f * Scale);
				L->SetCastShadows(false);
				L->RegisterComponent();
				Owner->AddInstanceComponent(L);
				if (OutAll) { OutAll->Add(L); }
			}
		}
	}
}

#undef LOCTEXT_NAMESPACE
