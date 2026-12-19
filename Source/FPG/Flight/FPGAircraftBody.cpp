#include "Flight/FPGAircraftBody.h"

#include "Core/Visual/FPGMeshBuilder.h"
#include "Core/Visual/FPGMaterials.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"

namespace FPGAircraftBody
{
	const FShape& ShapeFor(FName Id)
	{
		static const TMap<FName, FShape> Shapes = {
			{ TEXT("AIRCRAFT_FALCON"),  { 15, 0.75f, 1.6f, -3.4f, -2.2f, -3.9f, 5.0f, TailSingle, 1, false, true,  TEXT("E9EEF3"), TEXT("C9D3DC"), TEXT("2F96DA") } },
			{ TEXT("AIRCRAFT_DART"),    { 17, 0.62f, 0.2f, -4.6f, -3.6f, -4.9f, 3.6f, TailSingle, 1, true,  false, TEXT("F2F4F6"), TEXT("D9DEE3"), TEXT("E24A3B") } },
			{ TEXT("AIRCRAFT_BASTION"), { 16, 1.05f, 1.4f, -3.0f,  0.2f, -2.6f, 6.2f, TailTwin,   2, false, true,  TEXT("7C8A6E"), TEXT("6A775D"), TEXT("D9A441") } },
			{ TEXT("AIRCRAFT_WHISPER"), { 14, 0.70f,-0.6f, -3.6f,  1.0f, -1.6f, 5.2f, TailSingle, 1, true,  false, TEXT("3B2E5A"), TEXT("4A3A70"), TEXT("B57BFF") } },
			{ TEXT("AIRCRAFT_HAULER"),  { 16, 1.15f, 1.8f, -1.8f,  1.4f, -1.0f, 7.2f, TailSingle, 2, false, true,  TEXT("E8A33A"), TEXT("D18E2A"), TEXT("2B323A") } },
			{ TEXT("AIRCRAFT_COMET"),   { 14, 0.80f, 3.0f, -4.8f, -4.4f, -4.8f, 4.6f, TailSingle, 1, false, false, TEXT("E9F7FB"), TEXT("BFE8F2"), TEXT("2EC4D6") } },
			{ TEXT("AIRCRAFT_VEX"),     { 15, 0.80f, 1.2f, -3.8f, -3.0f, -4.4f, 5.0f, TailTwin,   2, false, true,  TEXT("2A2D33"), TEXT("353940"), TEXT("E5303D") } },
			{ TEXT("AIRCRAFT_ZENITH"),  { 16, 0.65f, 0.8f, -1.6f, -0.4f, -1.4f, 8.4f, TailVee,    1, false, false, TEXT("F7F8FA"), TEXT("E7EAEE"), TEXT("C99A3A") } },
			{ TEXT("AIRCRAFT_PHANTOM"), { 15, 0.70f, 4.5f, -4.8f, -3.8f, -5.2f, 6.4f, TailNone,   2, false, false, TEXT("22262C"), TEXT("2B3038"), TEXT("F2A93B") } },
			{ TEXT("AIRCRAFT_ARSENAL"), { 17, 1.00f, 1.6f, -3.6f, -1.8f, -3.8f, 6.0f, TailTwin,   2, false, true,  TEXT("4A535D"), TEXT("566069"), TEXT("F2A93B") } },
			{ TEXT("AIRCRAFT_RAPTOR"),  { 16, 0.82f, 2.2f, -3.8f, -2.4f, -3.6f, 5.6f, TailVee,    2, false, true,  TEXT("1F3A5F"), TEXT("27486F"), TEXT("F2A93B") } },
			// 드론 운용기 (D-76) — 굵은 동체 · 넓은 날개(드론 거치) · 쌍꼬리. Blender 모델 전까지 절차 메시.
			{ TEXT("AIRCRAFT_HIVE"),    { 17, 1.10f, 2.4f, -3.0f, -2.0f, -3.6f, 7.6f, TailTwin,   2, false, false, TEXT("5A6470"), TEXT("4E5864"), TEXT("36C9A6") } },
		};
		if (const FShape* S = Shapes.Find(Id)) { return *S; }
		return Shapes.FindChecked(TEXT("AIRCRAFT_FALCON"));
	}
}

namespace FPGAircraftBody { namespace
{
	/**
	 * Blender 모델(SourceArt/Aircraft, Tools/blender/make_aircraft_real.py)의 노즐·날개 끝 — 디자인 m.
	 * 생성기 출력의 "FPG fit:" 줄과 같습니다 (v3 실사화, D-38).
	 * 모델을 쓰는 기체만 있습니다. make_aircraft.py 의 SPEC 을 바꾸면 여기도 갱신하십시오.
	 */
	struct FModelFit
	{
		float NozX, NozY, NozZ, NozR; int32 NozCount;   // 노즐 출구 x · 좌우 간격 y(1기면 0) · 높이 · 반지름 · 개수
		float TipX, TipY, TipZ;                          // 오른쪽 날개 끝
	};

	const FModelFit* FitFor(FName Id)
	{
		static const TMap<FName, FModelFit> Fits = {
			{ TEXT("AIRCRAFT_FALCON"),  { -7.64f, 0.00f, 0.00f, 0.52f, 1, -2.80f, 5.24f, -0.09f } },
			{ TEXT("AIRCRAFT_DART"),    { -8.65f, 0.00f, 0.00f, 0.60f, 1, -5.86f, 4.49f,  0.00f } },   // v3 델타익 (D-38)
			{ TEXT("AIRCRAFT_BASTION"), { -5.45f, 1.87f, 1.05f, 0.50f, 2,  0.09f, 7.88f, -0.50f } },
			{ TEXT("AIRCRAFT_WHISPER"), { -7.64f, 0.36f, 0.00f, 0.38f, 2, -0.71f, 6.25f, -0.04f } },
			{ TEXT("AIRCRAFT_COMET"),   { -7.53f, 3.56f, 0.00f, 0.50f, 2, -7.53f, 6.04f, -0.06f } },
			{ TEXT("AIRCRAFT_VEX"),     { -8.41f, 0.55f, 0.00f, 0.45f, 2, -3.45f, 6.18f,  0.08f } },
			{ TEXT("AIRCRAFT_ZENITH"),  { -7.65f, 0.00f, 0.00f, 0.42f, 1, -0.65f, 7.04f,  0.10f } },
			{ TEXT("AIRCRAFT_PHANTOM"), { -6.00f, 1.00f, 0.63f, 0.30f, 2, -5.02f, 9.65f,  0.00f } },
			{ TEXT("AIRCRAFT_ARSENAL"), { -8.92f, 1.07f, 0.00f, 0.52f, 2, -4.32f, 7.48f,  0.23f } },
			{ TEXT("AIRCRAFT_RAPTOR"),  { -8.41f, 0.56f, 0.00f, 0.42f, 2, -3.95f, 6.40f,  0.09f } },
		};
		return Fits.Find(Id);
	}

	/** /Game/FPG/Meshes/Aircraft/SM_FPG_AC_<ID> — 가져온 모델이 없으면 nullptr (절차적 메시로 대체). */
	UStaticMesh* LoadModel(FName Id)
	{
		if (!FitFor(Id)) { return nullptr; }
		const FString Name = FString::Printf(TEXT("SM_FPG_AC_%s"), *Id.ToString());
		const FString Path = FString::Printf(TEXT("/Game/FPG/Meshes/Aircraft/%s.%s"), *Name, *Name);
		return Cast<UStaticMesh>(StaticLoadObject(UStaticMesh::StaticClass(), nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet));
	}

	bool HasModel(FName Id) { return LoadModel(Id) != nullptr; }
} }

namespace FPGAircraftBody { namespace
{

	FVector3f V(float X, float Y, float Z) { return FVector3f(X, Y, Z) * Scale; }

	/** 대칭 익형(NACA 00xx) 고리 — (앞전에서의 시위 비율, 두께 부호값). 뒷전 → 윗면 → 앞전 → 아랫면. */
	const TArray<FVector2f>& AirfoilLoop()
	{
		static TArray<FVector2f> Loop = []
		{
			auto Yt = [](float x) { return 5.f * (0.2969f * FMath::Sqrt(x) - 0.126f * x - 0.3516f * x * x + 0.2843f * x * x * x - 0.1036f * x * x * x * x); };
			constexpr int32 N = 9;
			TArray<FVector2f> L;
			for (int32 k = N; k >= 0; --k) { const float x = 0.5f * (1.f - FMath::Cos(PI * k / N)); L.Add({ x, Yt(x) }); }
			for (int32 k = 1; k < N; ++k) { const float x = 0.5f * (1.f - FMath::Cos(PI * k / N)); L.Add({ x, -Yt(x) }); }
			return L;
		}();
		return Loop;
	}

	/** 날개 한 장 단면 — 앞전 Le·뒷전 Te (x, 디자인 m), 폭 방향 S 위치. Origin + D*S + Nrm*두께. */
	TArray<FVector3f> WingRing(float Le, float Te, float S, float Thick, const FVector3f& Origin, const FVector3f& D, const FVector3f& Nrm)
	{
		const float Chord = Le - Te;
		TArray<FVector3f> R;
		for (const FVector2f& A : AirfoilLoop())
		{
			const float X = Le - A.X * Chord;
			const FVector3f P = Origin + FVector3f(X, 0, 0) + D * S + Nrm * (A.Y * Thick * FMath::Abs(Chord));
			R.Add(P * Scale);
		}
		return R;
	}

	/**
	 * 날개(주익·꼬리·카나드 공용). S0(뿌리, 동체에 묻힘) → S1(끝). AccentFrom < 1 이면 그 지점부터 끝까지 강조색.
	 */
	void AddWing(FFPGMeshBuilder& B, int32 Section, float RootLe, float RootTe, float TipLe, float TipTe, float S0, float S1,
		float Thick, const FVector3f& Origin, const FVector3f& D, const FVector3f& Nrm, float AccentFrom = 1.f)
	{
		auto At = [&](float t)
		{
			const float S = FMath::Lerp(S0, S1, t);
			// 반폭 기준 보간 — 뿌리가 동체 안(S0>0)에 있어도 평면형이 캔버스와 같게
			const float u = S1 > 0.f ? S / S1 : t;
			return WingRing(FMath::Lerp(RootLe, TipLe, u), FMath::Lerp(RootTe, TipTe, u), S, Thick, Origin, D, Nrm);
		};
		if (AccentFrom < 1.f)
		{
			B.AddLoft(Section, { At(0.f), At(AccentFrom) }, false, false);
			B.AddLoft(SecAccent, { At(AccentFrom), At(1.f) }, false, true);
		}
		else
		{
			B.AddLoft(Section, { At(0.f), At(1.f) }, false, true);
		}
	}

	/** 좌우 대칭 수평 날개 */
	void AddWingPair(FFPGMeshBuilder& B, int32 Section, float RootLe, float RootTe, float TipLe, float TipTe, float S0, float S1,
		float Thick, float Z, float AccentFrom = 1.f)
	{
		for (const float Side : { -1.f, 1.f })
		{
			AddWing(B, Section, RootLe, RootTe, TipLe, TipTe, S0, S1, Thick, FVector3f(0, 0, Z), FVector3f(0, Side, 0), FVector3f(0, 0, 1), AccentFrom);
		}
	}

	/** 동체 반지름 비율 — t: 기수 0 → 꼬리 1. 뾰족한 기수(오자이브) · 원통 · 노즐로 좁아짐. */
	float FuselageRadius(float t)
	{
		if (t < 0.3f) { const float u = 1.f - t / 0.3f; return FMath::Max(0.03f, FMath::Sqrt(1.f - u * u)); }
		if (t < 0.72f) { return 1.f; }
		return FMath::Lerp(1.f, 0.72f, (t - 0.72f) / 0.28f);
	}

	UStaticMesh* BuildMesh(FName Id)
	{
		const FShape& Sh = ShapeFor(Id);
		const float L = Sh.L, R = Sh.R;
		FFPGMeshBuilder B(SecCount);

		// ── 동체: 단면은 아래가 약간 납작한 타원 ──
		{
			constexpr int32 Seg = 20;
			const float Ts[] = { 0.f, 0.015f, 0.04f, 0.08f, 0.13f, 0.19f, 0.25f, 0.3f, 0.4f, 0.5f, 0.6f, 0.72f, 0.8f, 0.9f, 1.f };
			TArray<TArray<FVector3f>> Rings;
			for (const float t : Ts)
			{
				const float X = L * 0.5f - t * L;
				const float r = R * FuselageRadius(t);
				TArray<FVector3f> Ring;
				for (int32 j = 0; j < Seg; ++j)
				{
					const float A = 2.f * PI * j / Seg;
					const float S = FMath::Sin(A);
					Ring.Add(V(X, r * FMath::Cos(A), r * S * (S < 0.f ? 0.82f : 1.f)));
				}
				Rings.Add(Ring);
			}
			B.AddLoft(SecBody, Rings, true, false);
			// 꼬리 끝은 어두운 노즐 금속
			B.AddLoft(SecMetal, { Rings.Last(), [&] { TArray<FVector3f> In; for (const FVector3f& P : Rings.Last()) { const FVector3f C(P.X, P.Y * 0.8f, P.Z * 0.8f); In.Add(C - FVector3f(0.25f * Scale, 0, 0)); } return In; }() }, false, true);
		}

		// ── 캐노피: 기수 뒤쪽 위에 얹힌 물방울형 ──
		{
			constexpr int32 Seg = 16, St = 10;
			const float X0 = L * 0.36f, X1 = L * 0.06f;
			TArray<TArray<FVector3f>> Rings;
			for (int32 i = 0; i <= St; ++i)
			{
				const float u = (float)i / St;
				// 앞은 짧고 뾰족하게, 뒤는 길게 흘러내리게
				const float s = FMath::Max(0.03f, FMath::Pow(FMath::Sin(PI * FMath::Pow(u, 0.75f)), 0.8f));
				const float X = FMath::Lerp(X0, X1, u);
				TArray<FVector3f> Ring;
				for (int32 j = 0; j < Seg; ++j)
				{
					const float A = 2.f * PI * j / Seg;
					Ring.Add(V(X, R * 0.52f * s * FMath::Cos(A), R * 0.5f + R * 0.62f * s * FMath::Sin(A)));
				}
				Rings.Add(Ring);
			}
			B.AddLoft(SecCanopy, Rings, false, false);
		}

		// ── 주익 (끝 14% 강조색) · 수평 안정판 · 카나드 ──
		AddWingPair(B, SecWing, Sh.Rle, Sh.Rte, Sh.Tle, Sh.Tte, R * 0.4f, Sh.Span, 0.07f, -R * 0.05f, 0.86f);
		if (Sh.bStab)
		{
			AddWingPair(B, SecWing, -L / 2 + 2.6f, -L / 2 + 0.6f, -L / 2 + 1.0f, -L / 2 + 0.2f, R * 0.35f, 2.6f, 0.08f, 0.15f);
		}
		if (Sh.bCanard)
		{
			AddWingPair(B, SecWing, L * 0.28f, L * 0.21f, L * 0.2f, L * 0.17f, R * 0.5f, 1.7f, 0.08f, 0.3f);
		}

		// ── 수직 꼬리 ──
		auto Fin = [&](float Y0, float TiltDeg)
		{
			const float T = FMath::DegreesToRadians(TiltDeg);
			const FVector3f D(0, FMath::Sin(T), FMath::Cos(T)), N(0, FMath::Cos(T), -FMath::Sin(T));
			AddWing(B, SecAccent, -L / 2 + 3.4f, -L / 2 + 0.5f, -L / 2 + 1.7f, -L / 2 + 0.35f, 0.f, 2.6f, 0.09f,
				FVector3f(0, Y0, R * 0.35f), D, N);
		};
		switch (Sh.Tails)
		{
		case TailSingle: Fin(0.f, 0.f); break;
		case TailTwin:   Fin(-0.7f, -14.f); Fin(0.7f, 14.f); break;
		case TailVee:    Fin(-0.4f, -38.f); Fin(0.4f, 38.f); break;
		default: break;   // 무미익 (스텔스)
		}

		return B.Build(FString::Printf(TEXT("FPGBody_%s"), *Id.ToString()));
	}
} }

namespace FPGAircraftBody
{
	UStaticMesh* GetMesh(FName AircraftId)
	{
		static TMap<FName, UStaticMesh*> Cache;   // 메시는 Build 에서 루트에 묶입니다
		if (UStaticMesh** Found = Cache.Find(AircraftId)) { return *Found; }
		// Blender 모델이 있으면 그것을, 없으면 절차적 곡면 기체를 씁니다
		UStaticMesh* Mesh = LoadModel(AircraftId);
		// 캐시가 원시 포인터를 들고 있으므로 불러온 Blender 모델도 루트에 묶습니다 — 기체 교체로 마지막 컴포넌트가
		// 사라지면 GC 가 메시를 거둬 다음 교체 때 해제된 메모리를 읽었습니다 (아이템전 기체 랜덤박스 수락 중 충돌, 12-18)
		if (Mesh) { Mesh->AddToRoot(); }
		if (!Mesh) { Mesh = BuildMesh(AircraftId); }
		Cache.Add(AircraftId, Mesh);
		return Mesh;
	}

	void GetNozzles(FName AircraftId, TArray<FVector>& Out, float& OutRadiusCm)
	{
		Out.Reset();
		if (HasModel(AircraftId))
		{
			const FModelFit& F = *FitFor(AircraftId);
			const float X = (F.NozX - 0.3f) * Scale;
			if (F.NozCount <= 1) { Out.Add(FVector(X, 0, F.NozZ * Scale)); }
			else { Out.Add(FVector(X, -F.NozY * Scale, F.NozZ * Scale)); Out.Add(FVector(X, F.NozY * Scale, F.NozZ * Scale)); }
			OutRadiusCm = F.NozR * Scale;
			return;
		}
		const FShape& Sh = ShapeFor(AircraftId);
		const float X = (-Sh.L * 0.5f - 0.3f) * Scale;
		const float Rn = Sh.R * 0.72f * 0.8f;
		if (Sh.Eng <= 1) { Out.Add(FVector(X, 0, 0)); OutRadiusCm = Rn * Scale; }
		else
		{
			Out.Add(FVector(X, -Rn * 0.5f * Scale, 0));
			Out.Add(FVector(X, Rn * 0.5f * Scale, 0));
			OutRadiusCm = Rn * 0.5f * Scale;
		}
	}

	void GetEmblemSpot(FName AircraftId, FVector& OutCenter, float& OutSizeCm, bool& bOutOnWing)
	{
		// 디자인 m — x 기수 방향 · h 높이 · size 엠블럼 한 변 (wing 이면 h 자리에 반폭 위치).
		// 3D 뷰어 시안 emblem_meta2.py 값 — 꼬리날개 스팬 10~64% 안 (72% 위 팀 색 띠와 겹치지 않게).
		struct FSpot { float X, H, Size; bool bWing; };
		static const TMap<FName, FSpot> Spots = {
			{ TEXT("AIRCRAFT_FALCON"),  { -5.753f, 1.475f, 1.458f, false } },
			{ TEXT("AIRCRAFT_DART"),    { -6.182f, 1.781f, 1.728f, false } },
			{ TEXT("AIRCRAFT_BASTION"), { -7.517f, 0.039f, 1.026f, false } },
			{ TEXT("AIRCRAFT_WHISPER"), { -5.818f, 1.247f, 1.184f, false } },
			{ TEXT("AIRCRAFT_COMET"),   { -6.105f, 1.330f, 1.121f, false } },
			{ TEXT("AIRCRAFT_VEX"),     { -6.081f, 1.748f, 1.404f, false } },
			{ TEXT("AIRCRAFT_ZENITH"),  { -6.912f, 0.942f, 0.993f, false } },
			{ TEXT("AIRCRAFT_PHANTOM"), { -2.800f, 5.200f, 1.600f, true  } },
			{ TEXT("AIRCRAFT_ARSENAL"), { -6.337f, 2.002f, 1.404f, false } },
			{ TEXT("AIRCRAFT_RAPTOR"),  { -5.517f, 1.602f, 1.192f, false } },
		};
		if (HasModel(AircraftId))
		{
			if (const FSpot* S = Spots.Find(AircraftId))
			{
				bOutOnWing = S->bWing;
				OutCenter = S->bWing ? FVector(S->X * Scale, S->H * Scale, 0.f) : FVector(S->X * Scale, 0.f, S->H * Scale);
				OutSizeCm = S->Size * Scale;
				return;
			}
		}
		// 절차적 기체 — 꼬리 위쪽 (꼬리가 없으면 날개 윗면)
		const FShape& Sh = ShapeFor(AircraftId);
		bOutOnWing = Sh.Tails == TailNone;
		OutCenter = bOutOnWing ? FVector((Sh.Rte + Sh.Tte) * 0.5f * Scale, Sh.Span * 0.5f * Scale, 0.f)
		                       : FVector(-Sh.L * 0.42f * Scale, 0.f, Sh.R * 1.6f * Scale);
		OutSizeCm = Sh.R * 1.2f * Scale;
	}

	UTexture2D* GetTexture(FName AircraftId, const TCHAR* Kind)
	{
		if (!FitFor(AircraftId)) { return nullptr; }
		const FString Name = FString::Printf(TEXT("T_FPG_AC_%s_%s"), *AircraftId.ToString(), Kind);
		const FString Path = FString::Printf(TEXT("/Game/FPG/Textures/Aircraft/%s.%s"), *Name, *Name);
		return Cast<UTexture2D>(StaticLoadObject(UTexture2D::StaticClass(), nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet));
	}

	bool HasTextures(FName AircraftId)
	{
		return HasModel(AircraftId) && GetTexture(AircraftId, TEXT("BaseColor")) && GetTexture(AircraftId, TEXT("Roughness")) && GetTexture(AircraftId, TEXT("Normal"));
	}

	FLinearColor BakedColor(FName AircraftId, int32 Sec)
	{
		// Tools/blender/make_aircraft_real.py STYLE_COLORS (sRGB) — 텍스처를 다시 구우면 같이 맞추십시오.
		struct FBaked { const TCHAR* Body; const TCHAR* Wing; const TCHAR* Acc; };
		static const TMap<FName, FBaked> Baked = {
			{ TEXT("AIRCRAFT_FALCON"),  { TEXT("9AA3AB"), TEXT("8D969E"), TEXT("2F96DA") } },
			{ TEXT("AIRCRAFT_DART"),    { TEXT("A7ADB3"), TEXT("989FA6"), TEXT("E24A3B") } },
			{ TEXT("AIRCRAFT_BASTION"), { TEXT("6E7563"), TEXT("646B59"), TEXT("D9A441") } },
			{ TEXT("AIRCRAFT_WHISPER"), { TEXT("5D5F70"), TEXT("545667"), TEXT("B57BFF") } },
			{ TEXT("AIRCRAFT_COMET"),   { TEXT("B4BCC2"), TEXT("A5AEB5"), TEXT("2EC4D6") } },
			{ TEXT("AIRCRAFT_VEX"),     { TEXT("4A4E55"), TEXT("41454C"), TEXT("E5303D") } },
			{ TEXT("AIRCRAFT_ZENITH"),  { TEXT("C3C7CC"), TEXT("B5BABF"), TEXT("C99A3A") } },
			{ TEXT("AIRCRAFT_PHANTOM"), { TEXT("2E3238"), TEXT("33373D"), TEXT("F2A93B") } },
			{ TEXT("AIRCRAFT_ARSENAL"), { TEXT("6B737B"), TEXT("616970"), TEXT("F2A93B") } },
			{ TEXT("AIRCRAFT_RAPTOR"),  { TEXT("4F5A66"), TEXT("48525D"), TEXT("F2A93B") } },
		};
		const FBaked* B = Baked.Find(AircraftId);
		if (!B) { const FShape& Sh = ShapeFor(AircraftId); return FLinearColor(FColor::FromHex(Sec == SecWing ? Sh.Wing : Sec == SecAccent ? Sh.Acc : Sh.Base)); }
		return FLinearColor(FColor::FromHex(Sec == SecWing ? B->Wing : Sec == SecAccent ? B->Acc : B->Body));
	}

	static float Lum(const FLinearColor& C) { return 0.2126f * C.R + 0.7152f * C.G + 0.0722f * C.B; }

	FLinearColor PaintTarget(const FLinearColor& C, float Cap)
	{
		const float L = Lum(C);
		const float K = L > 0.f ? FMath::Min(1.f, Cap / L) : 1.f;
		const float G = L * K * 0.15f;
		return FLinearColor(C.R * K * 0.85f + G, C.G * K * 0.85f + G, C.B * K * 0.85f + G, 1.f);
	}

	float RefLum(const FLinearColor& C)
	{
		return FMath::Max(0.02f, FMath::Min(0.30f, Lum(C)));
	}

	void GetWingTips(FName AircraftId, FVector& OutLeft, FVector& OutRight)
	{
		if (HasModel(AircraftId))
		{
			const FModelFit& F = *FitFor(AircraftId);
			OutLeft = FVector(F.TipX * Scale, -F.TipY * Scale, F.TipZ * Scale);
			OutRight = FVector(F.TipX * Scale, F.TipY * Scale, F.TipZ * Scale);
			return;
		}
		const FShape& Sh = ShapeFor(AircraftId);
		const float X = (Sh.Tle + Sh.Tte) * 0.5f * Scale;
		OutLeft = FVector(X, -(Sh.Span + 0.05f) * Scale, -Sh.R * 0.05f * Scale);
		OutRight = FVector(X, (Sh.Span + 0.05f) * Scale, -Sh.R * 0.05f * Scale);
	}
}

namespace FPGAircraftBody
{
	UStaticMesh* GetFlameMesh(bool bSpindle)
	{
		// 단위 화염 — 노즐(원점)에서 -X 로 길이 1, 뿌리 반지름 1. UV.x = 0(노즐) → 1(꼬리), UV.y = 둘레 0~1.
		// 화염: 뿌리에서 살짝 부풀었다가 끝으로 가늘어짐. 방추: 양 끝이 뾰족한 충격파 마디(마하 다이아몬드).
		static UStaticMesh* Cache[2] = { nullptr, nullptr };
		UStaticMesh*& Slot = Cache[bSpindle ? 1 : 0];
		if (Slot) { return Slot; }
		constexpr int32 Rings = 22, Seg = 16;
		TArray<FVector3f> P, N; TArray<FVector2f> UV; TArray<int32> Tris;
		auto Radius = [bSpindle](float T)
		{
			if (bSpindle) { return FMath::Sin(T * PI); }
			return FMath::Pow(FMath::Max(1.f - T, 0.f), 0.65f) * (1.f + 0.18f * FMath::Sin(FMath::Min(T * 3.f, 1.f) * PI));
		};
		for (int32 r = 0; r <= Rings; ++r)
		{
			const float T = static_cast<float>(r) / Rings;
			const float Rad = FMath::Max(Radius(T), 0.002f);
			// 옆면 기울기로 법선 (반지름 변화량)
			const float Dt = 0.01f;
			const float Slope = (Radius(FMath::Min(T + Dt, 1.f)) - Radius(FMath::Max(T - Dt, 0.f))) / (2.f * Dt);
			for (int32 s = 0; s <= Seg; ++s)
			{
				const float A = 2.f * PI * s / Seg;
				const float C = FMath::Cos(A), S = FMath::Sin(A);
				P.Add(FVector3f(-T, C * Rad, S * Rad));
				N.Add(FVector3f(Slope, C, S).GetSafeNormal());   // -X 로 진행하므로 기울기 부호가 반대 → +Slope
				UV.Add(FVector2f(T, static_cast<float>(s) / Seg));
			}
		}
		for (int32 r = 0; r < Rings; ++r)
		{
			for (int32 s = 0; s < Seg; ++s)
			{
				const int32 A = r * (Seg + 1) + s, B = A + 1, C = A + Seg + 1, D = C + 1;
				Tris.Append({ A, C, B, B, C, D });
			}
		}
		FFPGMeshBuilder Bld(1);
		Bld.AddMesh(0, P, N, UV, Tris);
		Slot = Bld.Build(bSpindle ? TEXT("FPGFlameSpindle") : TEXT("FPGFlame"));
		return Slot;
	}

	void PaintBody(UStaticMeshComponent* Body, FName Id, UObject* Outer,
		const FLinearColor* PaintLin, const FLinearColor& Accent, bool bAccentPaint)
	{
		if (!Body) { return; }
		using namespace FPGMaterials;
		const FShape& Sh = ShapeFor(Id);
		const FLinearColor Base(FColor::FromHex(Sh.Base)), WingC(FColor::FromHex(Sh.Wing));
		// 가져온 Blender 모델은 슬롯 이름으로, 절차적 메시는 순서로 찾습니다
		auto Paint = [&](int32 Sec, UMaterialInterface* M)
		{
			const int32 ByName = Body->GetMaterialIndex(FName(SlotName(Sec)));
			Body->SetMaterial(ByName != INDEX_NONE ? ByName : Sec, M);
		};
		const bool bPaint = PaintLin != nullptr;
		const FLinearColor PaintC = bPaint ? *PaintLin : FLinearColor::Black;
		UMaterialInterface* TexBase = HasTextures(Id) ? Get(EKind::AircraftTex) : nullptr;
		if (TexBase)
		{
			// 실사화 모델 — 구운 텍스처 하나를 모든 슬롯이 나눠 씁니다. 3D 뷰어 시안과 같은 식으로 색만 바꿈.
			UTexture2D* TexC = GetTexture(Id, TEXT("BaseColor"));
			UTexture2D* TexR = GetTexture(Id, TEXT("Roughness"));
			UTexture2D* TexN = GetTexture(Id, TEXT("Normal"));
			auto Tex = [&](int32 Sec, float Metallic, bool bOn, const FLinearColor& Target)
			{
				UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(TexBase, Outer);
				M->SetTextureParameterValue(TEXT("BaseColorTex"), TexC);
				M->SetTextureParameterValue(TEXT("RoughnessTex"), TexR);
				M->SetTextureParameterValue(TEXT("NormalTex"), TexN);
				M->SetScalarParameterValue(TEXT("Metallic"), Metallic);
				M->SetScalarParameterValue(TEXT("PaintOn"), bOn ? 1.f : 0.f);
				M->SetScalarParameterValue(TEXT("RefLum"), RefLum(BakedColor(Id, Sec)));
				M->SetVectorParameterValue(TEXT("PaintColor"), Target);
				M->SetVectorParameterValue(TEXT("RimColor"), FPaint::Jet().Rim);
				return M;
			};
			const FLinearColor PaintT = PaintTarget(PaintC, 0.40f);
			Paint(SecBody, Tex(SecBody, 0.05f, bPaint, PaintT));
			Paint(SecWing, Tex(SecWing, 0.05f, bPaint, PaintT * 0.9f));
			Paint(SecAccent, Tex(SecAccent, 0.05f, bAccentPaint, PaintTarget(Accent, 0.30f)));
			Paint(SecMetal, Tex(SecMetal, 0.9f, false, FLinearColor::Black));
		}
		else
		{
			Paint(SecBody, MakeSurface(Outer, bPaint ? PaintC : Base, FPaint::Jet(), EKind::Aircraft));
			Paint(SecWing, MakeSurface(Outer, bPaint ? PaintC * 0.9f : WingC, FPaint::Jet(), EKind::Aircraft));
			Paint(SecAccent, MakeSurface(Outer, Accent, FPaint::Jet(), EKind::Aircraft));
			Paint(SecMetal, MakeSurface(Outer, FLinearColor(0.06f, 0.06f, 0.065f), FPaint::Metal()));
		}
		Paint(SecCanopy, MakeSurface(Outer, FLinearColor(0.02f, 0.05f, 0.09f), FPaint::Canopy()));
	}
}
