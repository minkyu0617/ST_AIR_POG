// FPG — 팀전 승리 연출 (D-37). AFPGTeamMatchDirector 의 일부입니다.
//
//   0 ~ 9 초  : 승리 팀 전투기가 V 편대로 하늘을 활공 — 팀 색 비행운, 뒤따르는 카메라.
//               2.5 초에 폭죽이 올라가 "VICTORY" 글자 모양으로 터집니다 (FPGTeamBattle::DotText).
//   9 ~ 20 초 : 하늘 위 시상대 — 승리 팀 조종사(메타휴먼)가 서고, 한 명씩 훈장을 받습니다.
//               가운데 가장 높은 자리 = MVP (마지막에 수여, 더 큰 훈장).
//   그다음    : 결과 화면 (종료하기 · 스탯보기).
//
// 연출 시간은 밸런스 수치가 아니라 화면 타이밍이라 여기 상수로 둡니다.

#include "Gameplay/FPGTeamMatchDirector.h"

#include "Core/Services/FPGDataRegistry.h"
#include "Core/Types/FPGDataRowTypes.h"
#include "Core/Visual/FPGMaterials.h"
#include "Flight/FPGAircraftPawn.h"
#include "Gameplay/FPGCombatActors.h"
#include "Gameplay/FPGItemRules.h"
#include "Items/FPGItemVisuals.h"
#include "Pilots/FPGPilotAppearance.h"

#include "Algo/Reverse.h"

#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"

DEFINE_LOG_CATEGORY_STATIC(LogFPGCeremony, Log, All);

namespace
{
	constexpr double M = 100.0;
	constexpr float FlySec = 9.f;
	constexpr float FireworkAt = 2.5f;
	constexpr float FlySpeedMps = 130.f;
	constexpr float MedalFirstAt = FlySec + 2.5f;
	constexpr float MedalGap = 1.4f;
	constexpr float AfterLastMedal = 3.5f;
	constexpr double DotSpacingM = 55.0;

	FLinearColor Gold() { return FPGItemVisuals::Hex(TEXT("FFC94A")); }
}

void AFPGTeamMatchDirector::BeginCeremony()
{
	UWorld* World = GetWorld();
	if (!World) { return; }
	Phase = EPhase::Ceremony;
	CeremonyStart = World->GetTimeSeconds();
	CeremonyStep = 0;
	MedalsGiven = 0;
	Sparks.Reset();
	FlyMembers.Reset();
	const int32 W = FMath::Max(0, Series.GetWinner());

	// 비행 경로 — 이긴 팀 거점 위에서 상대 거점 쪽으로
	FlyDir = (Bases[1 - W].Center - Bases[W].Center).GetSafeNormal2D();
	if (FlyDir.IsNearlyZero()) { FlyDir = FVector::ForwardVector; }
	FlyOrigin = Bases[W].Center + FVector(0, 0, 350.0 * M);

	for (int32 i = 0; i < Members.Num(); ++i)
	{
		FMember& Mb = Members[i];
		AFPGAircraftPawn* P = Mb.Pawn.Get();
		if (!P) { continue; }
		P->SetPreMatchHold(true);
		P->SetActorEnableCollision(false);
		P->SetNameTagVisible(true);
		const bool bShow = Mb.Team == W;
		P->SetActorHiddenInGame(!bShow);
		if (bShow) { FlyMembers.Add(i); }
	}
	UE_LOG(LogFPGCeremony, Display, TEXT("승리 연출 — %s 편대 %d기"), *GetTeamName(W).ToString(), FlyMembers.Num());
	LastTrail = CeremonyStart;
	TickCeremony(CeremonyStart, 0.f);
}

void AFPGTeamMatchDirector::LaunchVictoryFireworks()
{
	const float Now = GetWorld()->GetTimeSeconds();
	const int32 W = FMath::Max(0, Series.GetWinner());
	const FLinearColor TeamC = GetTeamColor(W);
	const FVector Right = FVector::CrossProduct(FVector::UpVector, FlyDir).GetSafeNormal();

	// 글자판 — 편대 앞 하늘, 카메라(편대 뒤)를 마주 보는 면
	const FVector Center = FlyOrigin + FlyDir * (FlySpeedMps * FlySec * M + 1600.0 * M) + FVector(0, 0, 420.0 * M);
	int32 Width = 0;
	const TArray<FIntPoint> Dots = FPGTeamBattle::DotText(TEXT("VICTORY"), Width);
	const double S = DotSpacingM * M;

	// 쏘아 올리는 불줄기 다섯 개 → 0.9 초 뒤 글자가 왼쪽부터 번져 터짐
	for (int32 k = 0; k < 5; ++k)
	{
		const FVector Top = Center + Right * ((k - 2) * Width * 0.22 * S);
		const FVector Bottom = Top - FVector(0, 0, 900.0 * M) - FlyDir * (200.0 * M);
		AFPGFx::Beam(GetWorld(), Bottom, Top, Gold() * 6.f, 900.f, 0.9f);
	}
	for (const FIntPoint& D : Dots)
	{
		const double X = (D.X - Width * 0.5) * S;
		const double Y = (3.0 - D.Y) * S;   // 위가 0 행
		FSpark Sp;
		Sp.At = Now + 0.9f + 0.6f * float(D.X) / FMath::Max(1, Width) + FMath::FRand() * 0.08f;
		Sp.Loc = Center + Right * X + FVector(0, 0, Y);
		Sp.Color = ((D.X + D.Y) % 3 == 0 ? TeamC : Gold()) * 18.f;
		Sp.Size = 4200.f;
		Sp.Life = 3.2f;
		Sparks.Add(Sp);
	}
	// 글자 둘레 장식 불꽃
	for (int32 k = 0; k < 14; ++k)
	{
		FSpark Sp;
		Sp.At = Now + 1.6f + k * 0.18f;
		const double A = 2.0 * PI * k / 14.0;
		Sp.Loc = Center + Right * (FMath::Cos(A) * Width * 0.75 * S) + FVector(0, 0, FMath::Sin(A) * 7.0 * S);
		Sp.Color = (k % 2 ? TeamC : FLinearColor(1.f, 1.f, 1.f)) * 12.f;
		Sp.Size = 16000.f;
		Sp.Life = 1.4f;
		Sparks.Add(Sp);
	}
}

void AFPGTeamMatchDirector::BuildPodium()
{
	UWorld* World = GetWorld();
	const int32 W = FMath::Max(0, Series.GetWinner());
	const FLinearColor TeamC = GetTeamColor(W);
	StageOrigin = Bases[W].Center + FVector(0, 0, 600.0 * M);

	// 자리: 가운데(가장 높음) = MVP, 그다음 왼쪽·오른쪽 번갈아
	TArray<int32> ByScore = FlyMembers;
	ByScore.Sort([this](int32 A, int32 B) { return Members[A].Stats.MvpScore() > Members[B].Stats.MvpScore(); });
	const int32 N = ByScore.Num();
	TArray<int32> SlotOfRank;
	for (int32 r = 0; r < N; ++r) { SlotOfRank.Add(r == 0 ? 0 : ((r + 1) / 2) * (r % 2 ? -1 : 1)); }

	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	UStaticMesh* Cyl = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	auto Part = [this](UStaticMesh* Mesh, const FVector& Loc, const FVector& Scale, UMaterialInterface* Mat)
	{
		if (!Mesh) { return; }
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
		C->SetStaticMesh(Mesh);
		C->SetMobility(EComponentMobility::Movable);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetupAttachment(GetRootComponent());
		C->RegisterComponent();
		C->SetWorldLocation(Loc);
		C->SetWorldScale3D(Scale);
		if (Mat) { C->SetMaterial(0, Mat); }
		StageParts.Add(C);
	};
	const FVector Right = FVector::CrossProduct(FVector::UpVector, FlyDir).GetSafeNormal();
	UMaterialInstanceDynamic* Floor = FPGMaterials::Make(this, FPGMaterials::EKind::Glass, FLinearColor(0.08f, 0.1f, 0.14f, 0.85f));
	UMaterialInstanceDynamic* Edge = FPGMaterials::Make(this, FPGMaterials::EKind::Glow, TeamC * 4.f);
	UMaterialInstanceDynamic* Block = FPGMaterials::Make(this, FPGMaterials::EKind::Glass, FLinearColor(0.85f, 0.87f, 0.9f, 1.f));
	UMaterialInstanceDynamic* BlockTop = FPGMaterials::Make(this, FPGMaterials::EKind::Glow, Gold() * 2.f);
	// 떠 있는 원판 + 팀 색 테두리
	Part(Cyl, StageOrigin - FVector(0, 0, 10.0), FVector(9.0, 9.0, 0.2), Floor);
	Part(Cyl, StageOrigin - FVector(0, 0, 22.0), FVector(9.3, 9.3, 0.06), Edge);

	// 카메라는 +FlyDir 쪽에 있습니다. 메타휴먼은 액터 +Y 를 보고 서 있으므로(FPGPilotStudio 와 같음) 요 −90°.
	const FRotator Face(0.0, FlyDir.Rotation().Yaw - 90.0, 0.0);
	// 무대 조명 — 우주 맵처럼 해가 뒤에 있으면 조종사가 실루엣만 남습니다. 앞쪽 위 주광 + 반대편 보조광.
	auto AddLight = [this](const FVector& At, const FLinearColor& Color, float Candela)
	{
		UPointLightComponent* L = NewObject<UPointLightComponent>(this);
		L->SetupAttachment(GetRootComponent());
		L->RegisterComponent();
		L->SetWorldLocation(At);
		L->SetLightColor(Color);
		L->SetIntensityUnits(ELightUnits::Candelas);
		L->SetIntensity(Candela);
		L->SetAttenuationRadius(3000.f);
		L->SetSourceRadius(60.f);
		L->SetCastShadows(false);
		StageParts.Add(L);
	};
	AddLight(StageOrigin + FlyDir * 700.0 + Right * 350.0 + FVector(0, 0, 450.0), FPGItemVisuals::Hex(TEXT("FFF1E2")), 1800.f);
	AddLight(StageOrigin + FlyDir * 600.0 - Right * 450.0 + FVector(0, 0, 200.0), FPGItemVisuals::Hex(TEXT("BFD4FF")), 900.f);
	const UFPGDataRegistry* Reg = FPGItems::Registry(this);
	for (int32 r = 0; r < N; ++r)
	{
		const int32 Slot = SlotOfRank[r];
		const double H = (r == 0 ? 3 : (r <= 2 ? 2 : 1)) * 35.0;   // cm
		const FVector Foot = StageOrigin + Right * (Slot * 120.0) + FVector(0, 0, H);
		Part(Cube, StageOrigin + Right * (Slot * 120.0) + FVector(0, 0, H * 0.5), FVector(1.0, 1.0, H / 100.0), Block);
		Part(Cube, Foot - FVector(0, 0, 2.0), FVector(1.02, 1.02, 0.04), BlockTop);

		const FMember& Mb = Members[ByScore[r]];
		const FFPGPilotRow* Row = Reg ? Reg->FindPilot(Mb.PilotId) : nullptr;
		AActor* Pilot = Row ? FPGPilotAppearance::SpawnPilot(World, *Row, FTransform(Face, Foot)) : nullptr;
		if (Pilot)
		{
			// 봇·빈 장비는 DT_Pilot 기본 헬멧·비행복 (빈 값이면 메타휴먼 속옷 차림이 됩니다)
			FFPGPilotOutfit Outfit = Mb.bPlayer ? Mb.Outfit : FFPGPilotOutfit();
			if (Outfit.HelmetId.IsNone()) { Outfit.HelmetId = Row->DefaultHelmet; }
			if (Outfit.SuitId.IsNone())   { Outfit.SuitId = Row->DefaultSuit; }
			FPGPilotAppearance::ApplyOutfit(Pilot, Mb.PilotId, Outfit, Reg);
		}
		else
		{
			// 메타휴먼 에셋이 없는 환경(테스트) — 자리 표시 기둥
			Part(Cyl, Foot + FVector(0, 0, 90.0), FVector(0.45, 0.45, 1.8), Edge);
		}
		PodiumPilots.Add(Pilot);
	}
	// PodiumOrder = 수여 순서 (낮은 순위부터, MVP 마지막) — 값은 참가자 인덱스
	PodiumOrder = ByScore;
	Algo::Reverse(PodiumOrder);
}

void AFPGTeamMatchDirector::AwardMedal(int32 Step)
{
	// Step 0 = 가장 낮은 순위, 마지막 = MVP
	const int32 N = PodiumOrder.Num();
	if (Step < 0 || Step >= N) { return; }
	const int32 Rank = N - 1 - Step;
	const bool bMvp = Rank == 0;
	const FVector Right = FVector::CrossProduct(FVector::UpVector, FlyDir).GetSafeNormal();
	const int32 Slot = Rank == 0 ? 0 : ((Rank + 1) / 2) * (Rank % 2 ? -1 : 1);
	const double H = (Rank == 0 ? 3 : (Rank <= 2 ? 2 : 1)) * 35.0;
	const FVector Chest = StageOrigin + Right * (Slot * 120.0) + FVector(0, 0, H + 132.0) - FlyDir * 16.0;

	UStaticMesh* Cyl = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	if (Cyl)
	{
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
		C->SetStaticMesh(Cyl);
		C->SetMobility(EComponentMobility::Movable);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetupAttachment(GetRootComponent());
		C->RegisterComponent();
		C->SetWorldLocation(Chest);
		// 원기둥을 눕혀 카메라 쪽으로 원판이 보이게
		C->SetWorldRotation(FRotationMatrix::MakeFromZ(-FlyDir).Rotator());
		const double D = bMvp ? 0.16 : 0.11;
		C->SetWorldScale3D(FVector(D, D, 0.02));
		C->SetMaterial(0, FPGMaterials::Make(this, FPGMaterials::EKind::Glow, (bMvp ? Gold() : FPGItemVisuals::Hex(TEXT("D8DDE6"))) * 5.f));
		StageParts.Add(C);
		// 리본 — 팀 색 띠
		UStaticMeshComponent* Rib = NewObject<UStaticMeshComponent>(this);
		Rib->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
		Rib->SetMobility(EComponentMobility::Movable);
		Rib->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Rib->SetupAttachment(GetRootComponent());
		Rib->RegisterComponent();
		Rib->SetWorldLocation(Chest + FVector(0, 0, 12.0));
		Rib->SetWorldRotation(FlyDir.Rotation());
		Rib->SetWorldScale3D(FVector(0.01, 0.05, 0.16));
		Rib->SetMaterial(0, FPGMaterials::Make(this, FPGMaterials::EKind::Glow, GetTeamColor(FMath::Max(0, Series.GetWinner())) * 3.f));
		StageParts.Add(Rib);
	}
	// 카메라가 8~11 m 앞이라 크게 터뜨리면 조종사를 통째로 가립니다 — 가슴 높이 작은 반짝임만
	AFPGFx::Flash(GetWorld(), Chest - FlyDir * 6.0, bMvp ? 38.f : 26.f, Gold() * 12.f, 0.45f);
	// 무대 뒤 축하 불꽃
	const float Now = GetWorld()->GetTimeSeconds();
	for (int32 k = 0; k < (bMvp ? 10 : 3); ++k)
	{
		FSpark Sp;
		Sp.At = Now + k * 0.15f;
		Sp.Loc = StageOrigin + FlyDir * (-4000.0) + Right * FMath::FRandRange(-2600.0, 2600.0) + FVector(0, 0, FMath::FRandRange(900.0, 1800.0));
		Sp.Color = (k % 2 ? Gold() : GetTeamColor(FMath::Max(0, Series.GetWinner()))) * 14.f;
		Sp.Size = bMvp ? 260.f : 180.f;
		Sp.Life = 1.2f;
		Sparks.Add(Sp);
	}
	++MedalsGiven;
	const FMember& Mb = Members[PodiumOrder[Step]];
	UE_LOG(LogFPGCeremony, Display, TEXT("훈장 수여 — %s%s"), *Mb.Name, bMvp ? TEXT(" (MVP)") : TEXT(""));
}

void AFPGTeamMatchDirector::TickCeremony(float Now, float DeltaSeconds)
{
	const float T = Now - CeremonyStart;
	UWorld* World = GetWorld();

	// 예약 불꽃
	for (int32 i = Sparks.Num() - 1; i >= 0; --i)
	{
		if (Sparks[i].At <= Now)
		{
			AFPGFx::Flash(World, Sparks[i].Loc, Sparks[i].Size, Sparks[i].Color, Sparks[i].Life);
			Sparks.RemoveAtSwap(i);
		}
	}

	if (T < FlySec)
	{
		// 편대 활공 — V 자, 살짝 오르내리는 물결
		const FVector Right = FVector::CrossProduct(FVector::UpVector, FlyDir).GetSafeNormal();
		const FVector Lead = FlyOrigin + FlyDir * (FlySpeedMps * T * M) + FVector(0, 0, FMath::Sin(T * 0.7f) * 1500.0);
		const bool bTrail = Now - LastTrail >= 0.08f;
		for (int32 k = 0; k < FlyMembers.Num(); ++k)
		{
			AFPGAircraftPawn* P = Members[FlyMembers[k]].Pawn.Get();
			if (!P) { continue; }
			const int32 Side = k == 0 ? 0 : ((k + 1) / 2) * (k % 2 ? -1 : 1);
			const FVector Loc = Lead + Right * (Side * 45.0 * M) - FlyDir * (FMath::Abs(Side) * 40.0 * M) + FVector(0, 0, FMath::Abs(Side) * -6.0 * M);
			const FVector Prev = P->GetActorLocation();
			const FRotator Rot(FMath::Cos(T * 0.7f) * 4.f, FlyDir.Rotation().Yaw, FMath::Sin(T * 1.1f + k) * 6.f);
			P->SetActorLocationAndRotation(Loc, Rot);
			if (bTrail && T > 0.1f) { AFPGFx::Beam(World, Prev, Loc, GetTeamColor(Members[FlyMembers[k]].Team) * 3.f, 160.f, 1.6f); }
		}
		if (bTrail) { LastTrail = Now; }
		if (CeremonyStep == 0 && T >= FireworkAt) { LaunchVictoryFireworks(); CeremonyStep = 1; }
		// 카메라 — 편대 뒤 오른쪽 위에서 앞 하늘(글자)을 같이 담기
		const FVector Cam = Lead - FlyDir * (260.0 * M) + Right * (90.0 * M) + FVector(0, 0, 55.0 * M);
		const FVector Look = Lead + FlyDir * (900.0 * M) + FVector(0, 0, 160.0 * M);
		ViewFrom(Cam, Look, 75.f);
		return;
	}

	if (CeremonyStep <= 1)
	{
		for (int32 Idx : FlyMembers) { if (AFPGAircraftPawn* P = Members[Idx].Pawn.Get()) { P->SetActorHiddenInGame(true); } }
		BuildPodium();
		CeremonyStep = 2;
	}
	// 시상대 — 정면에서 천천히 다가가기
	const float S = FMath::Clamp((T - FlySec) / 8.f, 0.f, 1.f);
	const FVector Right = FVector::CrossProduct(FVector::UpVector, FlyDir).GetSafeNormal();
	const FVector Cam = StageOrigin + FlyDir * FMath::Lerp(1150.0, 820.0, double(S)) + Right * FMath::Lerp(160.0, 0.0, double(S)) + FVector(0, 0, 175.0);
	ViewFrom(Cam, StageOrigin + FVector(0, 0, 150.0), 55.f);

	const float MedalT = T - MedalFirstAt;
	while (MedalT >= MedalsGiven * MedalGap && MedalsGiven < PodiumOrder.Num()) { AwardMedal(MedalsGiven); }
	const float End = MedalFirstAt + FMath::Max(0, PodiumOrder.Num() - 1) * MedalGap + AfterLastMedal;
	if (T >= End && CeremonyStep == 2) { FinishCeremony(); }
}

void AFPGTeamMatchDirector::FinishCeremony()
{
	CeremonyStep = 3;
	Phase = EPhase::Finished;
	PublishResult();
}
