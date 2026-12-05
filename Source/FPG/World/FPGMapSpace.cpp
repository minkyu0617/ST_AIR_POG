// 우주 맵 (MAP_SPACE, 2026-12-05, docs/14 D-36) — AFPGMapBlockout 의 일부.
//
// "우주에서 싸우는 것 같은 공간" — 외부 에셋 없이 엔진 기본 도형 + 절차 메시 + FPG 재질 라이브러리로 세웁니다.
//   하늘   : 대기·구름·안개를 끄고 검은 하늘에 별 수천 개(인스턴스) + 반투명 발광 성운 + 항성 원반
//   지형지물: 링 달린 거대 행성(+위성) · 비행 공역을 가로지르는 소행성대(충돌 있음) · 중립 난파 정거장
//   거점   : 양 끝의 대형 우주정거장 2기 (Landmark/Station) — 팀전 거점 링이 그 위에 섭니다
//   바닥   : 땅이 없으니 Z=0 에 보이지 않는 충돌 경계 + 흐린 홀로그램 격자 (다른 맵의 "지면"과 같은 규칙)
//
// 무엇을 어디에 놓을지는 전부 DT_MapLayout 행(MAP_SPACE)이 정합니다 — 이 파일은 "어떻게 그리는가"만.
// 크기·색·밝기 같은 아트 값은 코드에 둡니다 (P5 는 밸런스 수치 대상). 비행 물리는 건드리지 않습니다.

#include "World/FPGMapBlockout.h"

#include "Components/DirectionalLightComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/VolumetricCloudComponent.h"
#include "Core/Visual/FPGMaterials.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/UObjectIterator.h"
#include "World/FPGWorldShapes.h"

using namespace FPGMapLayout;

namespace FPGSpaceLocal
{
	constexpr double M = 100.0;   // 1 m = 100 cm
	using EKind = FPGMaterials::EKind;
	uint8 K(EKind Kind) { return static_cast<uint8>(Kind); }

	/** 장식용 배치 — 그림자·충돌 없음 (별·성운·표시등) */
	void Decor(UInstancedStaticMeshComponent* ISM)
	{
		if (!ISM) { return; }
		ISM->SetCastShadow(false);
		ISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}

	/** 선체 색 — 거점 팀 색을 아주 조금 섞은 금속 회색 */
	FLinearColor Hull(const FLinearColor& Team, float Mix = 0.12f)
	{
		return FMath::Lerp(FLinearColor(0.42f, 0.44f, 0.47f), Team, Mix);
	}
}
using namespace FPGSpaceLocal;

bool AFPGMapBlockout::DetectSpaceMap() const
{
	for (const FFPGMapLayoutRow& Row : Data.Rows)
	{
		if (Row.Kind == KindZone && Row.Shape == TEXT("Space")) { return true; }
	}
	return false;
}

UStaticMeshComponent* AFPGMapBlockout::AddSingleMesh(UStaticMesh* Mesh, const FTransform& Xf)
{
	UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this, NAME_None, RF_Transient);
	C->CreationMethod = EComponentCreationMethod::UserConstructionScript;
	C->SetupAttachment(SceneRoot);
	C->SetStaticMesh(Mesh);
	C->SetRelativeTransform(Xf);
	C->SetCastShadow(false);
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->RegisterComponent();
	AddInstanceComponent(C);
	Generated.Add(C);
	return C;
}

// ─────────────────────────────────────────────────────────────
// 환경 — 대기·구름·안개·보조광
// ─────────────────────────────────────────────────────────────

void AFPGMapBlockout::ApplySpaceEnvironment(bool bSpace)
{
	UWorld* World = GetWorld();
	if (!World) { return; }

	// 레벨(Template_Default)의 대기·체적 구름 — 우주에선 끄고, 다른 맵으로 바꾸면 다시 켭니다.
	for (TObjectIterator<USkyAtmosphereComponent> It; It; ++It)
	{
		if (It->GetWorld() == World) { It->SetVisibility(!bSpace); }
	}
	for (TObjectIterator<UVolumetricCloudComponent> It; It; ++It)
	{
		if (It->GetWorld() == World) { It->SetVisibility(!bSpace); }
	}

	// 레벨 방향광(항성)이 전방 셰이딩·반투명 조명의 주광이 되게 — 보조광과 경쟁 경고가 떴습니다 (첫 촬영)
	for (TObjectIterator<UDirectionalLightComponent> It; It; ++It)
	{
		if (It->GetWorld() == World && *It != SpaceFill) { It->SetForwardShadingPriority(bSpace ? 1 : 0); }
	}

	// 보조광 — 항성 반대편에서 아주 약한 푸른 빛. 그림자 쪽이 완전히 검으면 기체·정거장 윤곽이 사라집니다.
	if (bSpace && !SpaceFill)
	{
		SpaceFill = NewObject<UDirectionalLightComponent>(this, TEXT("SpaceFill"), RF_Transient);
		SpaceFill->SetupAttachment(SceneRoot);
		SpaceFill->SetMobility(EComponentMobility::Movable);
		SpaceFill->SetCastShadows(false);
		SpaceFill->SetAtmosphereSunLight(false);
		SpaceFill->RegisterComponent();
	}
	if (SpaceFill)
	{
		const FRotator Sun = GetSunRotation();
		SpaceFill->SetWorldRotation(FRotator(-38.f, Sun.Yaw + 180.f, 0.f));
		SpaceFill->SetLightColor(FLinearColor(0.45f, 0.55f, 1.f));
		SpaceFill->SetIntensity(bSpace ? 1.5f : 0.f);
		SpaceFill->SetForwardShadingPriority(0);
		SpaceFill->SetVisibility(bSpace);
	}
}

// ─────────────────────────────────────────────────────────────
// 바닥 대신 — 보이지 않는 경계 + 흐린 격자
// ─────────────────────────────────────────────────────────────

void AFPGMapBlockout::BuildSpaceFloor()
{
	const FVector2D Center(MapCenter.X, MapCenter.Y);

	// 1) 충돌 경계 — 윗면 Z=0, 300 km. 다른 맵의 지면과 똑같이 닿으면 지형 충돌입니다 (봇은 BOT_MIN_ALTITUDE_M 위로 남).
	{
		TGuardValue<uint8> G(CurrentKind, ColliderKind);
		const FLinearColor Tag(0.f, 0.f, 0.001f);   // 다른 배치와 섞이지 않게 고유 색
		AddShape(CubeMesh, Tag, Center, -50.0 * M, FVector(300000.0 * M, 300000.0 * M, 50.0 * M), 0.0, /*bSolid=*/true);
		if (UInstancedStaticMeshComponent* C = GetBatch(CubeMesh, Tag, true)) { C->SetVisibility(false); C->SetCastShadow(false); }
	}

	// 2) 홀로그램 격자 — 공역 경계 원 안에만, 500 m 간격. "아래가 끝"이라는 것만 보이게 아주 흐리게.
	double R = FMath::Min(MapHalfExtent.X, MapHalfExtent.Y);
	FVector2D C2 = Center;
	for (const FFPGMapLayoutRow& Row : Data.Rows)
	{
		if (Row.Kind != KindZone || Row.Shape != TEXT("Boundary")) { continue; }
		TArray<FVector2D> Pts;
		if (ParsePoints(Row.Points, Pts)) { C2 = PxToWorld(Pts[0]); R = Row.Width * 0.5 * M; }
		break;
	}
	// 반투명(Glass) — 불투명 선이면 멀리 있는 행성 고리·성운을 검은 줄로 가렸습니다 (첫 촬영)
	TGuardValue<uint8> G(CurrentKind, K(EKind::Glass));
	const FLinearColor Line(0.12f, 0.32f, 0.8f, 0.22f);
	const double Step = 500.0 * M, Thick = 6.0 * M;
	for (double O = -R + Step * 0.5; O < R; O += Step)
	{
		const double Half = FMath::Sqrt(FMath::Max(0.0, R * R - O * O));
		if (Half < Step * 0.5) { continue; }
		AddShape(CubeMesh, Line, C2 + FVector2D(O, 0.0), 0.0, FVector(Thick, Half * 2.0, 1.0 * M));
		AddShape(CubeMesh, Line, C2 + FVector2D(0.0, O), 0.0, FVector(Half * 2.0, Thick, 1.0 * M));
	}
	Decor(GetBatch(CubeMesh, Line, false));
}

void AFPGMapBlockout::BuildSpaceBoundary(const FFPGMapLayoutRow& Row)
{
	TArray<FVector2D> Pts;
	if (!ParsePoints(Row.Points, Pts)) { return; }
	const FVector2D C = PxToWorld(Pts[0]);
	const double R = Row.Width * 0.5 * M;
	const FLinearColor Color = ParseColor(Row.Color, FLinearColor::White);

	// 공역 끝 — 땅에 박는 기둥 대신 세 고도에 떠 있는 표지등 (500 m 간격)
	TGuardValue<uint8> G(CurrentKind, K(EKind::Glow));
	const int32 N = FMath::Clamp(FMath::RoundToInt(2.0 * PI * R / (500.0 * M)), 12, 200);
	const double Top = (Row.Height > 0.f ? Row.Height : 3000.0) * M;
	for (const double Z : { Top * 0.15, Top * 0.5, Top * 0.85 })
	{
		for (int32 i = 0; i < N; ++i)
		{
			const double A = 2.0 * PI * (i + (Z > Top * 0.4 && Z < Top * 0.6 ? 0.5 : 0.0)) / N;
			AddShapeCentered(SphereMesh, Color * 6.f, FVector(C + FVector2D(FMath::Cos(A), FMath::Sin(A)) * R, Z), FVector(14.0 * M), FRotator::ZeroRotator);
		}
	}
	Decor(GetBatch(SphereMesh, Color * 6.f, false));
}

// ─────────────────────────────────────────────────────────────
// 하늘 — 별 · 항성 · 성운 · 행성
// ─────────────────────────────────────────────────────────────

void AFPGMapBlockout::BuildStarfield(const FFPGMapLayoutRow& Row)
{
	// Width = 별 껍질 거리(m), Count = 별 수, Height = 항성 원반 지름(m), Color = 별빛 기본색
	TArray<FVector2D> Pts;
	if (!ParsePoints(Row.Points, Pts)) { return; }
	const FVector Center(PxToWorld(Pts[0]), Row.Altitude * M);
	const double Dist = FMath::Max(50000.0, (double)Row.Width) * M;
	const int32 Count = FMath::Clamp(Row.Count, 0, 20000);
	const FLinearColor Base = ParseColor(Row.Color, FLinearColor::White);

	// 별 색 5종 × 밝기 3단 = 배치 15개. 대부분 흐리고 소수만 밝게 (블룸으로 번짐).
	const FLinearColor Tints[] = { Base, FLinearColor(0.65f, 0.78f, 1.f), FLinearColor(1.f, 0.92f, 0.72f), FLinearColor(1.f, 0.7f, 0.45f), FLinearColor(0.8f, 0.9f, 1.f) };
	const float Levels[] = { 6.f, 18.f, 60.f };
	FRandomStream S(Data.Seed * 31 + 7);
	// 은하수 띠 — 별의 40 % 를 기울어진 대원 근처에 몰아 둡니다
	const FVector BandN = FRotator(62.f, 25.f, 0.f).Vector();
	const FVector BandU = FVector::CrossProduct(BandN, FVector::UpVector).GetSafeNormal();
	const FVector BandV = FVector::CrossProduct(BandN, BandU);

	// 반투명 발광(Glass, 알파 1)으로 — 불투명 발광(Glow)은 약 10 km 너머에서 검게 그려졌습니다
	// (2026-12-05 거리별 촬영: 9 km 는 빛나고 45 km 는 검은 점. 반투명인 성운·행성 고리는 200 km 에서도 정상).
	TGuardValue<uint8> G(CurrentKind, K(EKind::Glass));
	TSet<UInstancedStaticMeshComponent*> Used;
	for (int32 i = 0; i < Count; ++i)
	{
		FVector Dir;
		if (S.FRand() < 0.4f)
		{
			const double A = S.FRandRange(0.f, 2.f * PI);
			Dir = (BandU * FMath::Cos(A) + BandV * FMath::Sin(A) + BandN * S.FRandRange(-0.16f, 0.16f) * S.FRand()).GetSafeNormal();
		}
		else
		{
			Dir = S.GetUnitVector();
		}
		const float Roll = FMath::Pow(S.FRand(), 3.f);   // 0 근처가 대부분
		const int32 Level = Roll > 0.85f ? 2 : (Roll > 0.35f ? 1 : 0);
		const FLinearColor Tint = Tints[S.FRand() < 0.5f ? 0 : S.RandRange(1, UE_ARRAY_COUNT(Tints) - 1)];   // 절반은 기본(흰) 빛
		// 각지름 약 1.6~5 mrad (1280px·FOV 80 에서 1~4 px)
		const double Size = Dist * (0.0016 + 0.0034 * Roll);
		const FLinearColor C = Tint * Levels[Level];
		AddShapeCentered(CubeMesh, C, Center + Dir * Dist * S.FRandRange(0.94f, 1.f), FVector(Size), FRotator(S.FRandRange(0.f, 90.f), S.FRandRange(0.f, 90.f), 0.f));
		Used.Add(GetBatch(CubeMesh, C, false));
	}
	for (UInstancedStaticMeshComponent* ISM : Used) { Decor(ISM); }

	// 항성 — 방향광(GetSunRotation)이 오는 쪽에 밝은 원반. 광륜은 블룸이 만듭니다
	// (반투명 구 광륜은 원반을 어둡게 덮었습니다 — 두 번째 촬영)
	if (Row.Height > 0.f)
	{
		const FVector SunAt = Center - GetSunRotation().Vector() * Dist * 0.9;
		const FLinearColor SunColor = FLinearColor(1.f, 0.93f, 0.8f) * 80.f;
		AddShapeCentered(SphereMesh, SunColor, SunAt, FVector(Row.Height * M), FRotator::ZeroRotator);
		Decor(GetBatch(SphereMesh, SunColor, false));
	}
}

void AFPGMapBlockout::BuildNebula(const FFPGMapLayoutRow& Row)
{
	// Width = 성운 크기(m), Altitude = 중심 고도(m), Count = 덩어리 수, Color = 주 색
	TArray<FVector2D> Pts;
	if (!ParsePoints(Row.Points, Pts)) { return; }
	const FVector Center(PxToWorld(Pts[0]), Row.Altitude * M);
	const double Size = FMath::Max(1000.0, (double)Row.Width) * M;
	const FLinearColor Base = ParseColor(Row.Color, FLinearColor(0.5f, 0.2f, 0.7f));
	// 보조 색 — 같은 성운 안에서 색이 조금씩 번지게 (주 색 ↔ 옅은 청록/분홍)
	const FLinearColor Alt = FLinearColor(Base.B * 0.8f + 0.1f, Base.R * 0.5f + 0.15f, Base.G * 0.6f + 0.3f);
	FRandomStream S(GetTypeHash(Row.Points) ^ 0x51u);

	TGuardValue<uint8> G(CurrentKind, K(EKind::Glass));
	const FVector Flat = FRotator(S.FRandRange(-30.f, 30.f), S.FRandRange(0.f, 180.f), 0.f).Vector();   // 길게 늘어진 축
	TSet<UInstancedStaticMeshComponent*> Used;
	const int32 N = FMath::Clamp(Row.Count, 1, 60);
	for (int32 i = 0; i < N; ++i)
	{
		// 축을 따라 길게, 옆으로는 좁게 — 구름 띠처럼
		const FVector Off = Flat * S.FRandRange(-0.5f, 0.5f) * Size + S.GetUnitVector() * S.FRandRange(0.f, 0.22f) * Size;
		const float T = S.FRand();
		const int32 Bucket = S.RandRange(0, 3);   // 색 4단계 (배치 수 제한)
		FLinearColor C = FMath::Lerp(Base, Alt, Bucket / 3.f * 0.7f) * (0.9f + 0.35f * Bucket);
		C.A = 0.035f + 0.012f * Bucket;
		const double D = Size * (0.18 + 0.32 * T);
		AddShapeCentered(SphereMesh, C, Center + Off, FVector(D, D * S.FRandRange(0.6f, 1.f), D * S.FRandRange(0.5f, 0.9f)),
			FRotator(S.FRandRange(0.f, 360.f), S.FRandRange(0.f, 360.f), 0.f));
		Used.Add(GetBatch(SphereMesh, C, false));
	}
	// 밝은 심 몇 개
	FLinearColor Glow = (Base + FLinearColor(0.35f, 0.3f, 0.35f)) * 2.f;
	Glow.A = 0.18f;
	for (int32 i = 0; i < 3; ++i)
	{
		AddShapeCentered(SphereMesh, Glow, Center + Flat * S.FRandRange(-0.2f, 0.2f) * Size, FVector(Size * S.FRandRange(0.08f, 0.14f)), FRotator::ZeroRotator);
	}
	Used.Add(GetBatch(SphereMesh, Glow, false));
	for (UInstancedStaticMeshComponent* ISM : Used) { Decor(ISM); }
}

void AFPGMapBlockout::BuildPlanet(const FFPGMapLayoutRow& Row)
{
	// Width = 지름(m), Altitude = 중심 고도(m), Height = 고리 바깥 지름(m, 0 = 고리 없음), Count = 고리 기울기(°)
	TArray<FVector2D> Pts;
	if (!ParsePoints(Row.Points, Pts)) { return; }
	const FVector Center(PxToWorld(Pts[0]), Row.Altitude * M);
	const double D = FMath::Max(100.0, (double)Row.Width) * M;
	const FLinearColor Color = ParseColor(Row.Color, FLinearColor(0.6f, 0.5f, 0.4f));

	// 행성 본체 — 항성광을 받는 무광 표면 + 대기 테두리 빛 (밤 쪽 가장자리가 푸르게)
	const double Unit = SphereMesh->GetBounds().BoxExtent.X * 2.0;
	if (UStaticMeshComponent* Body = AddSingleMesh(SphereMesh, FTransform(FRotator(0.f, 30.f, 12.f), Center, FVector(D / Unit))))
	{
		FPGMaterials::FPaint P = FPGMaterials::FPaint::Matte();
		P.Roughness = 0.85f;
		P.Specular = 0.2f;
		P.Rim = FLinearColor(0.35f, 0.55f, 1.f) * 0.5f;
		P.RimPower = 3.5f;
		Body->SetMaterial(0, FPGMaterials::MakeSurface(this, Color, P));
	}
	// 줄무늬 구름띠 (가스 행성 느낌) — 살짝 큰 반투명 구 두 겹
	if (Row.Height > 0.f)
	{
		TGuardValue<uint8> G(CurrentKind, K(EKind::Glass));
		const FLinearColor BandA(Color.R * 1.3f, Color.G * 1.15f, Color.B * 0.9f, 0.08f);
		AddShapeCentered(SphereMesh, BandA * 0.35f, Center, FVector(D * 1.006, D * 1.006, D * 0.96), FRotator(0.f, 0.f, 12.f));
		Decor(GetBatch(SphereMesh, BandA * 0.35f, false));
	}

	// 고리 — 3 띠 (안쪽 밝게 · 가운데 진하게 · 바깥 옅게), 기울기 Count°
	if (Row.Height > Row.Width)
	{
		const double Outer = Row.Height * 0.5 * M;
		const float Inner = float(FMath::Clamp(D * 0.62 / Outer, 0.3, 0.9));
		if (UStaticMeshComponent* Ring = AddSingleMesh(FPGWorldShapes::GetAnnulus(Inner),
			FTransform(FRotator(0.f, 30.f, (float)Row.Count), Center, FVector(Outer, Outer, 1.0))))
		{
			const FLinearColor RingBase = FMath::Lerp(Color, FLinearColor(0.85f, 0.8f, 0.7f), 0.5f);
			const float Alpha[3] = { 0.35f, 0.6f, 0.25f };
			const float Bright[3] = { 0.55f, 0.75f, 0.45f };
			for (int32 s = 0; s < 3; ++s)
			{
				FLinearColor C = RingBase * Bright[s];
				C.A = Alpha[s];
				Ring->SetMaterial(s, FPGMaterials::Make(this, EKind::Glass, C));
			}
		}
	}
	AddLabel(Row.Label, Center + FVector(0, 0, D * 0.6), FLinearColor::White);
}

// ─────────────────────────────────────────────────────────────
// 소행성대 · 난파선
// ─────────────────────────────────────────────────────────────

void AFPGMapBlockout::BuildAsteroids(const FFPGMapLayoutRow& Row, FRandomStream& Stream)
{
	// Points = 띠 다각형(px), Width = 최대 지름(m), Altitude~Height = 고도 범위(m), Count = 개수, Color = 암석 색
	TArray<FVector2D> Pts;
	if (!ParsePoints(Row.Points, Pts) || Pts.Num() < 3 || Row.Count <= 0) { return; }
	const FLinearColor Color = ParseColor(Row.Color, FLinearColor(0.3f, 0.28f, 0.26f));
	const double MaxD = FMath::Max(10.0, (double)Row.Width);
	const double Z0 = Row.Altitude, Z1 = FMath::Max((double)Row.Height, Z0 + 1.0);
	FBox2D Box(ForceInit);
	for (const FVector2D& P : Pts) { Box += P; }

	constexpr int32 Variants = 8;
	const FLinearColor Tag(Color.R, Color.G, Color.B + 0.0005f);   // 충돌체 배치 키 (보이는 배치와 분리)
	int32 Placed = 0;
	for (int32 Attempt = 0; Attempt < Row.Count * 8 && Placed < Row.Count; ++Attempt)
	{
		const FVector2D Px(Stream.FRandRange(Box.Min.X, Box.Max.X), Stream.FRandRange(Box.Min.Y, Box.Max.Y));
		if (!PointInPolygon(Px, Pts)) { continue; }
		// 큰 것은 드물게 — 지름 분포가 작은 쪽으로 치우침
		const double Dm = FMath::Max(6.0, MaxD * FMath::Pow(Stream.FRand(), 2.4));
		if (IsBlockedForScatter(Px, MetersToPx(Dm * 0.5))) { continue; }   // 정거장·출발 게이트 근처는 비움
		// 띠 가운데 고도에 더 많이
		const double Zm = FMath::Lerp(Z0, Z1, 0.5 + 0.5 * (Stream.FRand() - Stream.FRand()));
		const FVector Pos(PxToWorld(Px), Zm * M);
		const FRotator Rot(Stream.FRandRange(-90.f, 90.f), Stream.FRandRange(0.f, 360.f), Stream.FRandRange(0.f, 360.f));
		// 밝기 차이 — 바위마다 톤이 다르게 (4단계)
		const float Tone = 0.75f + 0.15f * Stream.RandRange(0, 3);
		const FLinearColor C(Color.R * Tone, Color.G * Tone, Color.B * Tone, 1.f);
		{
			TGuardValue<uint8> G(CurrentKind, K(EKind::Terrain));
			UStaticMesh* Rock = FPGWorldShapes::GetAsteroid(1000u + uint32(Stream.RandRange(0, Variants - 1)));
			UInstancedStaticMeshComponent* ISM = GetBatch(Rock, C, false);
			ISM->AddInstance(FTransform(Rot, Pos, FVector(Dm * 0.5 * M)), /*bWorldSpace=*/false);
			ISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);   // 절차 메시는 충돌 모양이 없습니다 — 아래 구가 맡음
		}
		{
			// 충돌 — 바위 안쪽에 들어가는 보이지 않는 구 (닿으면 지형 충돌, docs/02 §2.4)
			TGuardValue<uint8> G(CurrentKind, ColliderKind);
			AddShapeCentered(SphereMesh, Tag, Pos, FVector(Dm * 0.78 * M), FRotator::ZeroRotator, /*bSolid=*/true);
		}
		++Placed;
	}
	{
		TGuardValue<uint8> G(CurrentKind, ColliderKind);
		if (UInstancedStaticMeshComponent* Col = GetBatch(SphereMesh, Tag, true)) { Col->SetVisibility(false); Col->SetCastShadow(false); }
	}
	UE_LOG(LogTemp, Log, TEXT("FPG: 소행성 %d개 (%s)"), Placed, *CurrentRowId.ToString());
}

void AFPGMapBlockout::BuildWreck(const FFPGMapLayoutRow& Row)
{
	// 중립 난파 정거장 — 부서진 세로 고리 + 떠도는 선체 조각 + 깜박이는 듯한 붉은 비상등. 충돌 없음 (거점 아님).
	TArray<FVector2D> Pts;
	if (!ParsePoints(Row.Points, Pts)) { return; }
	const FVector C(PxToWorld(Pts[0]), Row.Altitude * M);
	const double D = FMath::Max(50.0, (double)Row.Width) * M;
	const FLinearColor Color = ParseColor(Row.Color, FLinearColor(0.9f, 0.3f, 0.2f));
	FRandomStream S(GetTypeHash(Row.Points));
	const FLinearColor HullC(0.24f, 0.25f, 0.27f);
	{
		TGuardValue<uint8> G(CurrentKind, K(EKind::Aircraft));
		constexpr int32 Segs = 30;
		const double R = D * 0.5, SegLen = 2.0 * PI * R / Segs * 1.06;
		const double Yaw = S.FRandRange(0.f, 180.f), Tilt = 25.0;
		const FVector Side = FRotator(0.0, Yaw + 90.0, 0.0).Vector();
		const FVector Up = FRotator(Tilt, Yaw, 0.0).RotateVector(FVector::UpVector);
		for (int32 i = 0; i < Segs; ++i)
		{
			if (i % 9 == 4 || i % 11 == 7) { continue; }   // 끊긴 자리
			const double A = 2.0 * PI * i / Segs;
			const FVector Off = Side * (FMath::Cos(A) * R) + Up * (FMath::Sin(A) * R);
			const FVector Tan = (Side * -FMath::Sin(A) + Up * FMath::Cos(A)).GetSafeNormal();
			const FRotator Rot = FRotationMatrix::MakeFromXZ(Tan, FVector::CrossProduct(Side, Up)).Rotator();
			AddShapeCentered(CubeMesh, HullC, C + Off, FVector(SegLen, D * 0.06, D * 0.05), Rot + FRotator(S.FRandRange(-4.f, 4.f), 0.f, 0.f));
		}
		// 중앙 허브 잔해 + 떠도는 조각
		AddShapeCentered(CylinderMesh, HullC * 1.2f, C, FVector(D * 0.16, D * 0.16, D * 0.3), FRotator(70.0, Yaw, 10.0));
		for (int32 i = 0; i < 14; ++i)
		{
			const FVector P = C + S.GetUnitVector() * D * S.FRandRange(0.2f, 0.9f);
			AddShapeCentered(CubeMesh, HullC, P, FVector(D * S.FRandRange(0.02f, 0.07f), D * S.FRandRange(0.02f, 0.05f), D * S.FRandRange(0.01f, 0.03f)),
				FRotator(S.FRandRange(0.f, 360.f), S.FRandRange(0.f, 360.f), S.FRandRange(0.f, 360.f)));
		}
	}
	{
		TGuardValue<uint8> G(CurrentKind, K(EKind::Glow));
		for (int32 i = 0; i < 6; ++i)
		{
			AddShapeCentered(SphereMesh, Color * 12.f, C + S.GetUnitVector() * D * 0.5, FVector(D * 0.012), FRotator::ZeroRotator);
		}
		Decor(GetBatch(SphereMesh, Color * 12.f, false));
	}
	AddLabel(Row.Label, C + FVector(0, 0, D * 0.65), FLinearColor(0.85f, 0.85f, 0.9f));
}

// ─────────────────────────────────────────────────────────────
// 우주정거장 — 팀전 거점 랜드마크
// ─────────────────────────────────────────────────────────────

void AFPGMapBlockout::AddFlatRing(const FLinearColor& Color, const FVector& Center, double Diameter, double Thickness, double Height, int32 Segments)
{
	const double R = Diameter * 0.5;
	const double SegLen = 2.0 * PI * R / Segments * 1.04;
	for (int32 i = 0; i < Segments; ++i)
	{
		const double A = 2.0 * PI * i / Segments;
		AddShapeCentered(CubeMesh, Color, Center + FVector(FMath::Cos(A) * R, FMath::Sin(A) * R, 0.0),
			FVector(SegLen, Thickness, Height), FRotator(0.0, FMath::RadiansToDegrees(A) + 90.0, 0.0));
	}
}

void AFPGMapBlockout::BuildStation(const FFPGMapLayoutRow& Row)
{
	// Width = 지름(m), Height = 전체 높이(m), Altitude = 바닥 고도(m), Count = 양식 (0 고리형 전진 기지 · 1 요새형), Color = 팀 색
	TArray<FVector2D> Pts;
	if (!ParsePoints(Row.Points, Pts)) { return; }
	const FVector2D P0 = PxToWorld(Pts[0]);
	const double Base = Row.Altitude * M;
	const double D = FMath::Max(50.0, (double)Row.Width) * M;
	const double H = FMath::Max(50.0, (double)Row.Height) * M;
	const FLinearColor Team = ParseColor(Row.Color, FLinearColor::White);
	const FLinearColor HullC = Hull(Team);
	const FLinearColor DarkC(0.16f, 0.17f, 0.19f);
	const FLinearColor Panel(0.04f, 0.08f, 0.2f);
	const FLinearColor Warm = FLinearColor(1.f, 0.82f, 0.55f) * 4.f;
	const double MidZ = Base + H * 0.5;
	FRandomStream S(GetTypeHash(CurrentRowId));

	if (Row.Count == 0)
	{
		// ── 고리형 전진 기지 ── 세로 척추 · 중앙 허브 · 거주 고리(바퀴살 4) · 태양전지판 날개 · 도킹 모듈 · 안테나
		{
			TGuardValue<uint8> G(CurrentKind, K(EKind::Aircraft));
			AddShape(CylinderMesh, HullC, P0, Base, FVector(D * 0.1, D * 0.1, H));                                   // 척추
			AddShapeCentered(SphereMesh, HullC, FVector(P0, MidZ), FVector(D * 0.26), FRotator::ZeroRotator);        // 허브
			AddFlatRing(HullC, FVector(P0, MidZ), D * 0.92, D * 0.08, D * 0.1, 40);                                  // 거주 고리
			for (int32 k = 0; k < 4; ++k)                                                                          // 바퀴살
			{
				const double Yaw = 45.0 + 90.0 * k;
				const FVector Dir = FRotator(0.0, Yaw, 0.0).Vector();
				AddShapeCentered(CubeMesh, DarkC, FVector(P0, MidZ) + Dir * D * 0.24, FVector(D * 0.36, D * 0.035, D * 0.035), FRotator(0.0, Yaw, 0.0));
			}
			// 위아래 보조 고리 (작게) — 실루엣에 층을 줍니다
			AddFlatRing(DarkC, FVector(P0, Base + H * 0.82), D * 0.4, D * 0.04, D * 0.05, 24);
			AddFlatRing(DarkC, FVector(P0, Base + H * 0.18), D * 0.3, D * 0.04, D * 0.05, 24);
			// 도킹 모듈 (아래) · 지휘 모듈 (위)
			AddShape(CylinderMesh, HullC * 0.9f, P0, Base, FVector(D * 0.22, D * 0.22, H * 0.12));
			AddShape(CylinderMesh, HullC, P0, Base + H * 0.86, FVector(D * 0.18, D * 0.18, H * 0.08));
			// 태양전지판 팔 — 위쪽 척추에서 양옆으로
			const double ArmZ = Base + H * 0.72;
			AddShapeCentered(CubeMesh, DarkC, FVector(P0, ArmZ), FVector(D * 1.9, D * 0.03, D * 0.03), FRotator::ZeroRotator);
		}
		{
			FPGMaterials::FPaint SolarPaint = FPGMaterials::FPaint::Metal();
			SolarPaint.Roughness = 0.2f;
			TGuardValue<uint8> G(CurrentKind, K(EKind::Surface));
			const double ArmZ = Base + H * 0.72;
			for (const double Sgn : { -1.0, 1.0 })
			{
				for (int32 p = 0; p < 4; ++p)
				{
					const double X = Sgn * D * (0.38 + p * 0.17);
					AddShapeCentered(CubeMesh, Panel, FVector(P0 + FVector2D(X, 0.0), ArmZ), FVector(D * 0.15, D * 0.34, D * 0.006), FRotator(0.0, 0.0, 0.0));
				}
			}
		}
		{
			TGuardValue<uint8> G(CurrentKind, K(EKind::Glow));
			// 팀 색 발광띠 — 거주 고리 바깥 테두리, 허브 적도, 도킹 고리
			AddFlatRing(Team * 6.f, FVector(P0, MidZ), D * 1.015, D * 0.014, D * 0.03, 48);
			AddFlatRing(Team * 5.f, FVector(P0, MidZ), D * 0.27, D * 0.01, D * 0.02, 24);
			AddFlatRing(Team * 5.f, FVector(P0, Base + H * 0.06), D * 0.24, D * 0.01, D * 0.02, 24);
			// 창문 불빛 — 고리를 따라 따뜻한 점
			for (int32 i = 0; i < 60; ++i)
			{
				const double A = 2.0 * PI * (i + 0.5) / 60;
				AddShapeCentered(CubeMesh, Warm, FVector(P0 + FVector2D(FMath::Cos(A), FMath::Sin(A)) * D * 0.505, MidZ + D * 0.02), FVector(D * 0.012, D * 0.012, D * 0.012), FRotator(0.0, FMath::RadiansToDegrees(A), 0.0));
			}
			// 안테나 끝 비컨 · 태양전지판 끝 표시등
			AddShape(CylinderMesh, Team * 2.f, P0, Base + H * 0.94, FVector(D * 0.012, D * 0.012, H * 0.2));
			AddShapeCentered(SphereMesh, Team * 25.f, FVector(P0, Base + H * 1.15), FVector(D * 0.04), FRotator::ZeroRotator);
			for (const double Sgn : { -1.0, 1.0 })
			{
				AddShapeCentered(SphereMesh, Team * 25.f, FVector(P0 + FVector2D(Sgn * D * 0.97, 0.0), Base + H * 0.72), FVector(D * 0.025), FRotator::ZeroRotator);
			}
		}
	}
	else
	{
		// ── 요새형 ── 넓은 원반 갑판 + 아래 역원뿔 선체 + 중앙 탑 + 위 원반 + 첨탑 + 포탑 8기 + 방어 고리
		const double DeckZ = Base + H * 0.34;
		{
			TGuardValue<uint8> G(CurrentKind, K(EKind::Aircraft));
			AddShape(CylinderMesh, HullC, P0, DeckZ, FVector(D, D, H * 0.09));                                       // 주 갑판
			AddShapeCentered(ConeMesh, DarkC, FVector(P0, DeckZ - H * 0.17), FVector(D * 0.8, D * 0.8, H * 0.34), FRotator(180.0, 0.0, 0.0));   // 아래 선체
			AddShape(CylinderMesh, HullC * 0.92f, P0, DeckZ, FVector(D * 0.3, D * 0.3, H * 0.56));                    // 중앙 탑
			AddShape(CylinderMesh, HullC, P0, Base + H * 0.66, FVector(D * 0.62, D * 0.62, H * 0.07));               // 위 원반
			AddShape(ConeMesh, DarkC, P0, Base + H * 0.9, FVector(D * 0.14, D * 0.14, H * 0.1));                      // 첨탑
			// 포탑 — 갑판 가장자리 8기 (상자 몸체 + 포신 2)
			for (int32 k = 0; k < 8; ++k)
			{
				const double Yaw = 22.5 + 45.0 * k;
				const FVector Dir = FRotator(0.0, Yaw, 0.0).Vector();
				const FVector At = FVector(P0, DeckZ + H * 0.09) + Dir * D * 0.42;
				AddShape(CubeMesh, DarkC, FVector2D(At), At.Z, FVector(D * 0.06, D * 0.06, D * 0.035), Yaw);
				for (const double Sgn : { -1.0, 1.0 })
				{
					const FVector Side = FRotator(0.0, Yaw + 90.0, 0.0).Vector();
					AddShapeCentered(CylinderMesh, DarkC, At + Dir * D * 0.06 + Side * Sgn * D * 0.012 + FVector(0, 0, D * 0.02), FVector(D * 0.008, D * 0.008, D * 0.09), FRotator(-90.0 + 10.0, Yaw, 0.0));
				}
			}
			// 방어 고리 받침대 4
			for (int32 k = 0; k < 4; ++k)
			{
				const double Yaw = 90.0 * k;
				const FVector Dir = FRotator(0.0, Yaw, 0.0).Vector();
				AddShapeCentered(CubeMesh, DarkC, FVector(P0, DeckZ + H * 0.04) + Dir * D * 0.6, FVector(D * 0.24, D * 0.025, D * 0.025), FRotator(0.0, Yaw, 0.0));
			}
		}
		{
			TGuardValue<uint8> G(CurrentKind, K(EKind::Glow));
			AddFlatRing(Team * 5.f, FVector(P0, DeckZ + H * 0.045), D * 1.01, D * 0.012, H * 0.03, 56);           // 갑판 테두리
			AddFlatRing(Team * 3.f, FVector(P0, DeckZ + H * 0.04), D * 1.42, D * 0.014, D * 0.014, 64);           // 방어 고리
			AddFlatRing(Team * 5.f, FVector(P0, Base + H * 0.7), D * 0.63, D * 0.01, H * 0.02, 40);               // 위 원반 테두리
			// 탑 창문 띠 — 층마다 따뜻한 점
			for (int32 f = 0; f < 6; ++f)
			{
				const double Z = DeckZ + H * (0.12 + f * 0.07);
				for (int32 i = 0; i < 16; ++i)
				{
					if (S.FRand() < 0.25f) { continue; }
					const double A = 2.0 * PI * (i + 0.5 * (f % 2)) / 16;
					AddShapeCentered(CubeMesh, Warm, FVector(P0 + FVector2D(FMath::Cos(A), FMath::Sin(A)) * D * 0.152, Z), FVector(D * 0.014, D * 0.02, H * 0.012), FRotator(0.0, FMath::RadiansToDegrees(A), 0.0));
				}
			}
			AddShapeCentered(SphereMesh, Team * 25.f, FVector(P0, Base + H * 1.02), FVector(D * 0.035), FRotator::ZeroRotator);   // 첨탑 비컨
			// 선체 아래 추진기
			for (int32 k = 0; k < 4; ++k)
			{
				const FVector Dir = FRotator(0.0, 45.0 + 90.0 * k, 0.0).Vector();
				AddShape(CylinderMesh, FLinearColor(0.55f, 0.8f, 1.f) * 8.f, P0 + FVector2D(Dir) * D * 0.18, Base + H * 0.02, FVector(D * 0.07, D * 0.07, H * 0.02));
			}
		}
	}
	// 랜드마크 근접 촬영(-FPGAutoShot)·팀전 거점 배치가 쓰는 자리 — 바닥 중심과 높이 (다른 맵 랜드마크와 같은 규약)
	LandmarkSpots.Add({ FVector(P0, Base), H });
	AddLabel(Row.Label, FVector(P0, Base + H * 1.25), Team);
}
