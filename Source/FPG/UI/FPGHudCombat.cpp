// FPG — 인게임 HUD 전투 표시 (D-54).
//
// 조준점 · 적기 표시 · 유도 무기 탐색 원 · 카트라이더 식 록온 단계(탐색 → 추적 → 록온 → 발사 후 → 놓침)
// · 내 미사일 · 나를 노리는 적/미사일 방향 · 피격 방향 · 조준경(우클릭) · 아이템 발현 띠 · 버프 테두리.
// · 긴급 경보 (D-75) — 가장자리 빨간 필터 + WARNING 문구, 경보 음성에 맞춰 천천히.
//
// 🔴 P3 — 여기서는 읽기만 합니다. 록온·피해·탄수는 UFPGLoadoutComponent 가 정합니다.
// 색은 D-51 계기 민트(FPGHud::Gauge) 하나를 바탕으로, 경고만 06 §6.8 의 W1 주황 · W2 빨강 · W3 보라.
// 크기는 1080p 기준 px (FPGHudStyle.h 규약).

#include "UI/FPGHudWidget.h"

#include "UI/FPGHudStyle.h"
#include "UI/FPGHudPaint.h"
#include "Core/Audio/FPGSounds.h"
#include "Core/FPGActorIterator.h"
#include "Core/Services/FPGDataRegistry.h"
#include "Combat/FPGHealthComponent.h"
#include "Flight/FPGAircraftAudio.h"
#include "Flight/FPGAircraftPawn.h"
#include "Flight/FlightMovementComponent.h"
#include "Gameplay/FPGCombatActors.h"
#include "Gameplay/FPGDroneCarrier.h"
#include "Gameplay/FPGItemRules.h"
#include "Gameplay/FPGLoadoutComponent.h"
#include "Gameplay/FPGTeamMatchDirector.h"
#include "Items/FPGItemVisuals.h"

#include "Blueprint/WidgetLayoutLibrary.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/SizeBox.h"
#include "Engine/Texture2D.h"
#include "GameFramework/PlayerController.h"
#include "UObject/StrongObjectPtr.h"

using namespace FPGHud;
using namespace FPGHudPaint;

namespace
{
	/** 적기 표시를 하는 최대 거리 (m) — 화면 표시 거리라 CSV 의 HUD_ENEMY_MARKER_RANGE_M 로 둡니다. */
	constexpr float EnemyMarkerFallbackM = 3000.f;

	FLinearColor WithA(FLinearColor C, float A) { C.A *= A; return C; }

	void Shadowed(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo, const FString& Str,
		const FVector2f& Pos, const FSlateFontInfo& FontInfo, const FLinearColor& Color, float AlignX = 0.f, float AlignY = 0.f)
	{
		Text(Out, Layer, Geo, Str, Pos + FVector2f(0.f, 1.5f), FontInfo, Hex(TEXT("000814"), 0.6f * Color.A), AlignX, AlignY);
		Text(Out, Layer + 1, Geo, Str, Pos, FontInfo, Color, AlignX, AlignY);
	}

	/** 네 모서리 꺾쇠 — Half = 중심에서 모서리까지, Arm = 꺾쇠 길이. */
	void Corners(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo, const FVector2f& C, float Half, float Arm, const FLinearColor& Color, float Thick)
	{
		for (int32 Sx = -1; Sx <= 1; Sx += 2)
		{
			for (int32 Sy = -1; Sy <= 1; Sy += 2)
			{
				const FVector2f K = C + FVector2f(Sx * Half, Sy * Half);
				Poly(Out, Layer, Geo, { K - FVector2f(0.f, Sy * Arm), K, K - FVector2f(Sx * Arm, 0.f) }, Color, Thick);
			}
		}
	}

	/** 점선 원. */
	void DashedCircle(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo, const FVector2f& C, float R, const FLinearColor& Color, float Thick, int32 Dashes, float Phase = 0.f)
	{
		for (int32 i = 0; i < Dashes; ++i)
		{
			const float A0 = (2.f * PI * i) / Dashes + Phase;
			const float A1 = A0 + (2.f * PI / Dashes) * 0.6f;
			TArray<FVector2f> Pts;
			for (int32 k = 0; k <= 4; ++k)
			{
				const float A = FMath::Lerp(A0, A1, k / 4.f);
				Pts.Add(C + FVector2f(FMath::Cos(A), FMath::Sin(A)) * R);
			}
			Poly(Out, Layer, Geo, MoveTemp(Pts), Color, Thick);
		}
	}

	/** 호 (위에서 시계 방향으로 Ratio 만큼). */
	void Arc(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo, const FVector2f& C, float R, float Ratio, const FLinearColor& Color, float Thick)
	{
		const int32 Seg = FMath::Max(2, FMath::RoundToInt(48 * Ratio));
		TArray<FVector2f> Pts;
		for (int32 i = 0; i <= Seg; ++i)
		{
			const float A = -PI * 0.5f + 2.f * PI * Ratio * i / Seg;
			Pts.Add(C + FVector2f(FMath::Cos(A), FMath::Sin(A)) * R);
		}
		Poly(Out, Layer, Geo, MoveTemp(Pts), Color, Thick);
	}

	/** 화면 가장자리 자리 — 가운데에서 Dir 쪽, 가장자리 Inset 안쪽. */
	FVector2f EdgePoint(const FVector2f& Size, const FVector2f& Dir, float Inset)
	{
		const FVector2f C = Size * 0.5f;
		const FVector2f Half = C - FVector2f(Inset, Inset);
		const FVector2f D = Dir.GetSafeNormal();
		return C + D * FMath::Min(Half.X / FMath::Max(FMath::Abs(D.X), 1e-3f), Half.Y / FMath::Max(FMath::Abs(D.Y), 1e-3f));
	}

	/** P 에 Dir 쪽을 가리키는 화살표. */
	void ArrowAt(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo, const FVector2f& P, const FVector2f& Dir, float Len, const FLinearColor& Color)
	{
		const FVector2f D = Dir.GetSafeNormal();
		const FVector2f Side(-D.Y, D.X);
		const FVector2f Tip = P + D * Len * 0.5f;
		const FVector2f Back = P - D * Len * 0.5f;
		// 속이 찬 삼각형 대신 굵은 테두리 세 겹 (Slate 선만으로)
		for (int32 k = 0; k < 3; ++k)
		{
			const float S = 1.f - 0.3f * k;
			Poly(Out, Layer, Geo, { Tip, Back + Side * Len * 0.45f * S, Back + D * (Len * 0.25f * (1.f - S)), Back - Side * Len * 0.45f * S, Tip }, Color, 3.f);
		}
	}

	/**
	 * 긴급 경보 가장자리 필터 (D-75) — 흰색 + 알파 그라데이션 텍스처 하나를 화면 전체에 늘려 빨갛게 칠합니다.
	 * 가운데(가로·세로 반지름의 42% 안)는 완전히 투명, 가장자리로 갈수록 진해지고 모서리가 가장 진함.
	 * 화면 비율대로 늘어나므로 타원형이 됩니다. 런타임에 한 번 만들어 둡니다 (에셋 없음).
	 */
	const FSlateBrush* ThreatEdgeBrush()
	{
		static TStrongObjectPtr<UTexture2D> Tex;
		static FSlateBrush Brush;
		if (!Tex.IsValid())
		{
			constexpr int32 N = 256;
			constexpr float Inner = 0.42f;   // 이 안은 투명
			constexpr float Outer = 1.30f;   // 모서리(√2≈1.41) 가까이에서 최대
			TArray<FColor> Px;
			Px.SetNumUninitialized(N * N);
			for (int32 y = 0; y < N; ++y)
			{
				for (int32 x = 0; x < N; ++x)
				{
					const float Nx = (x + 0.5f) / N * 2.f - 1.f;
					const float Ny = (y + 0.5f) / N * 2.f - 1.f;
					const float T = FMath::Clamp((FMath::Sqrt(Nx * Nx + Ny * Ny) - Inner) / (Outer - Inner), 0.f, 1.f);
					const float A = FMath::Pow(T * T * (3.f - 2.f * T), 1.3f);
					Px[y * N + x] = FColor(255, 255, 255, uint8(FMath::RoundToInt(255.f * A)));
				}
			}
			UTexture2D* T2 = UTexture2D::CreateTransient(N, N, PF_B8G8R8A8, TEXT("T_FPG_ThreatEdge"));
			if (!T2) { return nullptr; }
			T2->SRGB = false;
			T2->Filter = TF_Bilinear;
			T2->LODGroup = TEXTUREGROUP_UI;
			if (FTexturePlatformData* PD = T2->GetPlatformData())
			{
				FTexture2DMipMap& Mip = PD->Mips[0];
				void* Data = Mip.BulkData.Lock(LOCK_READ_WRITE);
				FMemory::Memcpy(Data, Px.GetData(), Px.Num() * sizeof(FColor));
				Mip.BulkData.Unlock();
			}
			T2->UpdateResource();
			Tex.Reset(T2);
			Brush = FSlateBrush();
			Brush.DrawAs = ESlateBrushDrawType::Image;
			Brush.ImageSize = FVector2D(N, N);
			Brush.SetResourceObject(T2);
		}
		return &Brush;
	}

	FString DistText(float M)
	{
		return M >= 1000.f ? FString::Printf(TEXT("%.1f km"), M / 1000.f) : FString::Printf(TEXT("%d m"), FMath::RoundToInt(M));
	}
}

// ─────────────────────────────────────────────────────────────
// 틱 — 월드를 읽어 화면 좌표로
// ─────────────────────────────────────────────────────────────

void UFPGHudWidget::TickCombat(float DeltaTime)
{
	FCombatView& V = Combat;
	V.Enemies.Reset();
	V.OffEnemies.Reset();
	V.Missiles.Reset();
	V.Threats.Reset();
	V.bActive = false;

	APlayerController* PC = GetOwningPlayer();
	AFPGAircraftPawn* Me = Cast<AFPGAircraftPawn>(GetOwningPlayerPawn());
	UFPGLoadoutComponent* L = Me ? Me->GetLoadout() : nullptr;
	UWorld* World = GetWorld();
	if (!PC || !Me || !L || !World || (Me->GetHealth() && Me->GetHealth()->IsDead())) { return; }
	V.bActive = true;
	const float Now = World->GetTimeSeconds();

	const FVector2f Size = FVector2f(GetCachedGeometry().GetLocalSize());
	const FVector2f Center = Size * 0.5f;
	FVector CamLoc; FRotator CamRot;
	PC->GetPlayerViewPoint(CamLoc, CamRot);
	const float Fov = PC->PlayerCameraManager ? PC->PlayerCameraManager->GetFOVAngle() : 95.f;

	auto Project = [&](const FVector& WorldPos, FCombatPoint& Pt)
	{
		Pt.DistM = FVector::Dist(WorldPos, Me->GetActorLocation()) / 100.f;
		const FVector Local = CamRot.UnrotateVector(WorldPos - CamLoc);   // X 앞 · Y 오른쪽 · Z 위
		FVector2D Pos;
		Pt.bOnScreen = false;
		if (Local.X > 0.0 && UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(PC, WorldPos, Pos, false))
		{
			Pt.Screen = FVector2f(Pos);
			Pt.bOnScreen = Pt.Screen.X >= 0.f && Pt.Screen.Y >= 0.f && Pt.Screen.X <= Size.X && Pt.Screen.Y <= Size.Y;
		}
		FVector2f Dir(float(Local.Y), float(-Local.Z));
		if (Local.X < 0.0 && Dir.Size() < 1.f) { Dir = FVector2f(0.f, 1.f); }
		Pt.Dir = Dir.GetSafeNormal();
		if (Pt.Dir.IsNearlyZero()) { Pt.Dir = FVector2f(0.f, 1.f); }
		return Pt.bOnScreen;
	};
	auto ClockOf = [&](const FVector& WorldPos)
	{
		const FVector Local = Me->GetActorRotation().UnrotateVector(WorldPos - Me->GetActorLocation());
		const float Deg = FMath::RadiansToDegrees(FMath::Atan2(float(Local.Y), float(Local.X)));   // 0 = 앞, 90 = 오른쪽
		int32 Clock = FMath::RoundToInt(FMath::Fmod(Deg + 360.f, 360.f) / 30.f) % 12;
		return Clock == 0 ? 12 : Clock;
	};

	// ── 조준점 = 기수 방향 900 m 앞 (추적 카메라라 화면 가운데와 조금 다릅니다) ──
	const FFPGItemRow* GunRow = FPGItems::Registry(this) ? FPGItems::Registry(this)->FindItem(TEXT("ITEM_VULCAN")) : nullptr;
	const float GunRangeCm = GunRow ? GunRow->Range : 90000.f;
	{
		FCombatPoint B;
		V.Boresight = Project(Me->GetActorLocation() + Me->GetActorForwardVector() * GunRangeCm, B) ? B.Screen : Center;
	}

	const int32 Sel = L->GetSelected();
	V.bGun = (Sel == UFPGLoadoutComponent::GunSlot);
	V.bLockWeapon = L->IsLockWeaponSelected();
	// 탐색 원 반지름 — 록온 원뿔 반각을 지금 시야각으로 화면 px 로
	{
		const float HalfCone = FMath::DegreesToRadians(L->GetLockConeDeg() * 0.5f);
		const float HalfFov = FMath::DegreesToRadians(FMath::Clamp(Fov, 10.f, 170.f) * 0.5f);
		V.SeekerRadius = FMath::Tan(HalfCone) / FMath::Tan(HalfFov) * Size.X * 0.5f;
	}
	V.MissilesLeft = (L->GetSlots().IsValidIndex(Sel) && !L->GetSlots()[Sel].IsEmpty()) ? L->GetSlots()[Sel].Ammo : -1;

	// ── 적기 표시 (팀 레이더에 잡힌 적만, D-40) ──
	const float MarkerRangeCm = FPGItems::Combat(this, TEXT("HUD_ENEMY_MARKER_RANGE_M"), EnemyMarkerFallbackM) * 100.f;
	const float HitRadiusCm = FPGItems::Combat(this, TEXT("GUN_HIT_RADIUS_M"), 7.f) * 100.f;
	AActor* Candidate = L->GetLockCandidate();
	// 화면 밖 적 화살표 (D-79) — 미니맵을 보지 않아도 적이 어느 쪽인지. 팀 레이더에 잡힌 적만, 가까운 순 몇 기.
	const float ArrowRangeCm = FPGItems::Combat(this, TEXT("HUD_ENEMY_ARROW_RANGE_M"), 6000.f) * 100.f;
	const int32 ArrowCount = FMath::RoundToInt(FPGItems::Combat(this, TEXT("HUD_ENEMY_ARROW_COUNT"), 3.f));
	TArray<TPair<float, FCombatPoint>> Off;
	for (AFPGAircraftPawn* E : L->GetEnemies())
	{
		if (!AFPGTeamMatchDirector::IsVisibleToTeam(this, Me->GetTeam(), E)) { continue; }
		const FVector To = E->GetActorLocation() - Me->GetActorLocation();
		// 드론 정찰 (D-76) — 우리 편 드론이 보고 있는 적은 표지 거리 밖이어도 표시
		const bool bSpotted = UFPGDroneCarrierComponent::IsSpottedForViewer(Me, E);
		FCombatPoint P;
		Project(E->GetActorLocation(), P);
		if (!P.bOnScreen)
		{
			if (E != Candidate && (To.SizeSquared() <= FMath::Square(ArrowRangeCm) || bSpotted)) { Off.Add({ float(To.SizeSquared()), P }); }
			continue;
		}
		if (To.SizeSquared() > FMath::Square(MarkerRangeCm) && !bSpotted) { continue; }
		FCombatEnemy& M = V.Enemies.AddDefaulted_GetRef();
		M.P = P;
		M.bTracked = (E == Candidate);
		// 지금 쏘면 맞는가 — 기수 방향 직선이 명중 반경(여유 ×1.5) 안을 지나고 기총 사거리 안
		const float Along = To | Me->GetActorForwardVector();
		M.bInSolution = V.bGun && Along > 0.f && Along < GunRangeCm && (To - Me->GetActorForwardVector() * Along).Size() < HitRadiusCm * 1.5f;
	}
	Off.Sort([](const TPair<float, FCombatPoint>& A, const TPair<float, FCombatPoint>& B) { return A.Key < B.Key; });
	for (int32 i = 0; i < FMath::Min(Off.Num(), ArrowCount); ++i) { V.OffEnemies.Add(Off[i].Value); }

	// ── 록온 단계 ──
	V.bHasCandidate = Candidate != nullptr;
	V.LockProgress = L->GetLockProgress();
	V.bLocked = L->GetLockTarget() != nullptr;
	if (Candidate) { Project(Candidate->GetActorLocation(), V.Lock); }
	if (V.bLocked && !bWasLocked)
	{
		LockedSince = Now;
		FPGSounds::Play2D(this, EFPGSfx::UI_Scan_HUD, 0.7f, 1.f, true);
	}
	bWasLocked = V.bLocked;
	V.LockedAge = V.bLocked ? Now - LockedSince : 99.f;
	// 추적 중 삐 소리 — 조여들수록 빨라짐 (완료되면 조종석 록온 연속음이 이어받음)
	if (Candidate && !V.bLocked && Now >= NextLockBeep)
	{
		FPGSounds::Play2D(this, EFPGSfx::UI_Slider_Tick_Digital, 0.65f, 1.f + 0.5f * V.LockProgress, true);
		NextLockBeep = Now + FMath::Lerp(0.24f, 0.07f, V.LockProgress);
	}
	const UFPGLoadoutComponent::FLockLoss& Loss = L->GetLockLoss();
	V.LossAge = Now - Loss.At;
	if (V.LossAge < 0.8f) { Project(Loss.Where, V.Loss); V.LossReason = Loss.Reason; }

	// ── 내 미사일 · 나를 쫓는 미사일 ──
	V.TimeToHit = -1.f;
	V.MissileApproach = -1.f;
	float NearestIncoming = TNumericLimits<float>::Max();
	TSet<const AActor*> FiredAtMe;
	for (TFPGActorIterator<AFPGProjectile> It(World); It; ++It)
	{
		AFPGProjectile* Pj = *It;
		if (Pj->GetShooter() == Me && (Pj->WasGuided() || Pj->GetTarget()))
		{
			FCombatMissile& M = V.Missiles.AddDefaulted_GetRef();
			Project(Pj->GetActorLocation(), M.P);
			M.bLost = Pj->HasLostTarget() || !Pj->GetTarget();
			if (AActor* T = Pj->GetTarget())
			{
				M.TimeToHit = FVector::Dist(T->GetActorLocation(), Pj->GetActorLocation()) / FMath::Max(Pj->GetSpeed(), 1.f);
				if (V.TimeToHit < 0.f || M.TimeToHit < V.TimeToHit) { V.TimeToHit = M.TimeToHit; }
			}
		}
		else if (Pj->GetTarget() == Me)
		{
			FiredAtMe.Add(Pj->GetShooter());
			FCombatThreat& Th = V.Threats.AddDefaulted_GetRef();
			Project(Pj->GetActorLocation(), Th.P);
			Th.bMissile = true;
			Th.Clock = ClockOf(Pj->GetActorLocation());
			NearestIncoming = FMath::Min(NearestIncoming, Th.P.DistM);
		}
	}
	if (NearestIncoming < TNumericLimits<float>::Max())
	{
		V.NearestMissileM = NearestIncoming;
		V.MissileApproach = 1.f - FMath::Clamp(NearestIncoming / 2000.f, 0.f, 1.f);   // 2 km 에서 차기 시작
	}
	// 나를 추적·록온 중인 적 (W1) — 어느 쪽인지
	for (TFPGActorIterator<AFPGAircraftPawn> It(World); It; ++It)
	{
		if (*It == Me) { continue; }
		const UFPGLoadoutComponent* EL = It->GetLoadout();
		if (!EL || EL->GetLockCandidate() != Me || FiredAtMe.Contains(*It)) { continue; }   // 이미 쏜 적은 미사일 경고 하나로
		FCombatThreat& Th = V.Threats.AddDefaulted_GetRef();
		Project(It->GetActorLocation(), Th.P);
		Th.bMissile = false;
		Th.Clock = ClockOf(It->GetActorLocation());
	}

	// ── 피격 방향 (FPS 식) ──
	if (L->LastHitAt > LastSeenHitAt)
	{
		LastSeenHitAt = L->LastHitAt;
		if (AActor* By = L->LastHitBy.Get())
		{
			FCombatPoint P;
			Project(By->GetActorLocation(), P);
			V.DamageDir = P.bOnScreen ? (P.Screen - Center).GetSafeNormal() : P.Dir;
			if (V.DamageDir.IsNearlyZero()) { V.DamageDir = FVector2f(0.f, -1.f); }
			V.DamageAge = 0.f;
		}
	}
	else
	{
		V.DamageAge += DeltaTime;
	}

	// ── 명중 · 격추 ──
	V.HitAge = Now - L->GetLastHitDealtAt();
	V.KillAge = Now - L->GetLastKillAt();

	// ── 조준경 ──
	V.bAiming = L->IsAiming();
	V.bZoomDesignated = L->IsZoomDesignated();
	V.LockRangeM = L->GetLockRangeM();
	{
		const float DefFov = 95.f;
		V.Zoom = FMath::Tan(FMath::DegreesToRadians(DefFov * 0.5f)) / FMath::Max(FMath::Tan(FMath::DegreesToRadians(FMath::Clamp(Fov, 10.f, 170.f) * 0.5f)), 0.01f);
		V.ScopeRangeM = -1.f;
		float Best = 15.f;   // 기수에서 15° 안의 가장 가까운 적
		for (AFPGAircraftPawn* E : L->GetEnemies())
		{
			const FVector To = E->GetActorLocation() - Me->GetActorLocation();
			const float D = To.Size();
			const float Ang = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp((To / FMath::Max(D, 1.f)) | Me->GetActorForwardVector(), -1.f, 1.f)));
			if (Ang < Best) { Best = Ang; V.ScopeRangeM = D / 100.f; }
		}
	}

	// ── 아이템 발현 띠 · 슬롯 번쩍 ──
	V.ActivationAge = Now - L->GetLastActivatedAt();
	if (V.ActivationAge < 1.f && !L->GetLastActivatedItem().IsNone())
	{
		const FName Id = L->GetLastActivatedItem();
		const FFPGItemRow* Row = FPGItems::Registry(this) ? FPGItems::Registry(this)->FindItem(Id) : nullptr;
		const bool bAttack = Row && FPGItems::IsOffensive(FPGItems::EffectOf(*Row));
		const TCHAR* Mark = !Row ? TEXT("") : Row->Grade == EItemGrade::Legendary ? TEXT("★ ") : Row->Grade == EItemGrade::Epic ? TEXT("●●● ") : Row->Grade == EItemGrade::Rare ? TEXT("●● ") : TEXT("● ");
		V.ActivationText = FString::Printf(TEXT("%s%s %s"), Mark, *FPGItemVisuals::GetDisplayName(Id).ToString(), bAttack ? TEXT("발사") : TEXT("사용"));
		V.ActivationColor = Row ? FPGItemVisuals::GradeColor(Row->Grade) : Ink();
	}
	SlotPopUntil.SetNum(SlotBoxes.Num());
	const int32 PopSlot = L->GetLastActivatedSlot();
	for (int32 i = 0; i < SlotBoxes.Num(); ++i)
	{
		if (!SlotBoxes[i]) { continue; }
		// 다 쓴 칸(비어 있음)은 튀지 않음 — 1차 촬영에서 "비어 있음" 글자가 커지며 두 줄로 깨짐
		const bool bStillHeld = L->GetSlots().IsValidIndex(i) && !L->GetSlots()[i].ItemId.IsNone();
		const float Since = (i == PopSlot && bStillHeld) ? V.ActivationAge : 99.f;
		const float Pop = Since < 0.25f ? 1.f + 0.15f * (1.f - Since / 0.25f) : 1.f;
		SlotBoxes[i]->SetRenderScale(FVector2D(Pop));
	}

	// ── 긴급 경보 (D-75) — 판정·음성은 기체 소리 컴포넌트가, 여기선 읽어서 그리기만 ──
	V.ThreatKind = EFPGThreatKind::None;
	V.ThreatPulse = 0.f;
	V.ThreatBannerAlpha = 0.f;
	if (const UFPGAircraftAudioComponent* Au = UFPGAircraftAudioComponent::Of(Me))
	{
		const FFPGThreatAlert& TA = Au->GetThreatAlert();
		V.ThreatKind = TA.GetShownKind(Now);
		V.ThreatPulse = TA.GetPulse(Now);
		V.ThreatBannerAlpha = TA.GetBannerAlpha(Now);
		V.ThreatEdgeMaxAlpha = TA.GetTuning().EdgeMaxAlpha;
		V.ThreatWarnings = TA.GetWarningsSpoken();
		V.ThreatWarningCount = TA.GetTuning().WarningCount;
		V.bThreatSpeaking = TA.IsSpeaking(Now);
		// 격추 직후 (D-79) — 가운데에 격추 알림이 뜨는 동안 가장 낮은 단계 "적기 접근" 판은 접어 둡니다.
		// 음성·가장자리 필터는 그대로, 록온 당함·미사일 접근 판은 언제나 보임.
		if (V.ThreatKind == EFPGThreatKind::EnemyApproach && Now - L->GetLastKillAt() < 2.6f) { V.ThreatBannerAlpha = 0.f; }
	}

	// ── 버프 테두리 ──
	const FFPGFlightModifiers Buff = L->GetBuffModifiers();
	V.bNitro = L->GetBuffRemaining() > 0.f && (Buff.MaxSpeedMult > 1.01f || Buff.AccelMult > 1.01f);
	V.bShield = Me->GetHealth() && Me->GetHealth()->IsShielded();
	V.bHealing = L->IsHealing();
}

// ─────────────────────────────────────────────────────────────
// 그리기
// ─────────────────────────────────────────────────────────────

void UFPGHudWidget::PaintCombat(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const
{
	const FCombatView& V = Combat;
	const FVector2f Size = FVector2f(Geo.GetLocalSize());
	const FVector2f Center = Size * 0.5f;
	if (!V.bActive)
	{
		return;
	}
	const FVector2f B = V.Boresight;
	const FLinearColor G = Gauge();

	// ── 긴급 경보 가장자리 필터 (D-75) — 가장 아래 층, 가운데는 투명 ──
	PaintThreatEdge(Geo, Out, Layer);

	// ── 버프 테두리 (가장 아래 층) — 니트로 바람선 · 차폐 청색 · 수리 초록 ──
	auto EdgeTint = [&](const FLinearColor& C, float A)
	{
		for (int32 k = 0; k < 6; ++k)
		{
			const float In = 6.f + k * 10.f;
			Poly(Out, Layer, Geo, { FVector2f(In, In), FVector2f(Size.X - In, In), FVector2f(Size.X - In, Size.Y - In), FVector2f(In, Size.Y - In), FVector2f(In, In) },
				WithA(C, A * (1.f - k / 6.f)), 10.f);
		}
	};
	if (V.bShield) { EdgeTint(Boost(), 0.18f); }
	if (V.bHealing) { EdgeTint(HpHealthy(), 0.10f + 0.06f * FMath::Sin(PaintTime * 6.f)); }
	if (V.bNitro)
	{
		// 가장자리에서 가운데 쪽으로 흐르는 바람선
		for (int32 i = 0; i < 18; ++i)
		{
			const float Ang = (2.f * PI * i) / 18.f + 0.13f * i;
			const FVector2f D(FMath::Cos(Ang), FMath::Sin(Ang));
			const float Ph = FMath::Fmod(PaintTime * 2.2f + i * 0.37f, 1.f);
			const float R0 = FMath::Lerp(Size.Y * 0.62f, Size.Y * 0.44f, Ph);
			Line(Out, Layer, Geo, Center + D * R0 * FVector2f(Size.X / Size.Y, 1.f), Center + D * (R0 + 120.f) * FVector2f(Size.X / Size.Y, 1.f), WithA(Boost(), 0.35f * (1.f - Ph)), 2.f);
		}
	}

	// ── 피격 방향 — 맞은 쪽 화면 끝이 0.5 초 붉게 ──
	if (V.DamageAge < 0.5f)
	{
		const float A = 1.f - V.DamageAge / 0.5f;
		const FVector2f D = V.DamageDir;
		const FVector2f Side(-D.Y, D.X);
		const FVector2f P = Center + D * FVector2f(Size.X * 0.5f - 40.f, Size.Y * 0.5f - 40.f);
		for (int32 k = 0; k < 4; ++k)
		{
			const FVector2f Q = P - D * (k * 14.f);
			Line(Out, Layer + 1, Geo, Q - Side * 220.f, Q + Side * 220.f, WithA(HpCritical(), 0.55f * A * (1.f - k / 4.f)), 12.f);
		}
	}

	// ── 조준경 (우클릭) ──
	if (V.bAiming)
	{
		const float R = FMath::Min(Size.Y * 0.36f, 380.f);
		// 바깥 어둡게 — 굵은 원 여러 겹
		const float MaxR = Center.Size();
		for (float Rr = R + 26.f; Rr < MaxR + 30.f; Rr += 26.f)
		{
			const float T = FMath::Clamp((Rr - R) / (MaxR - R), 0.f, 1.f);
			Circle(Out, Layer + 1, Geo, B, Rr, FLinearColor(0.f, 0.02f, 0.05f, 0.12f + 0.28f * T), 28.f, 72);
		}
		Circle(Out, Layer + 2, Geo, B, R, G, 3.f, 96);
		Circle(Out, Layer + 2, Geo, B, R + 12.f, WithA(G, 0.25f), 8.f, 96);
		// 십자 · 눈금
		Line(Out, Layer + 2, Geo, B - FVector2f(R, 0.f), B - FVector2f(60.f, 0.f), G, 2.f);
		Line(Out, Layer + 2, Geo, B + FVector2f(60.f, 0.f), B + FVector2f(R, 0.f), G, 2.f);
		Line(Out, Layer + 2, Geo, B - FVector2f(0.f, R), B - FVector2f(0.f, 60.f), G, 2.f);
		Line(Out, Layer + 2, Geo, B + FVector2f(0.f, 60.f), B + FVector2f(0.f, R), G, 2.f);
		for (int32 i = 1; i <= 4; ++i)
		{
			const float O = 60.f + (R - 60.f) * i / 5.f;
			const float H = (i % 2 == 0) ? 10.f : 6.f;
			Line(Out, Layer + 2, Geo, B + FVector2f(-O, -H), B + FVector2f(-O, H), G, 2.f);
			Line(Out, Layer + 2, Geo, B + FVector2f(O, -H), B + FVector2f(O, H), G, 2.f);
			Line(Out, Layer + 2, Geo, B + FVector2f(-H, O), B + FVector2f(H, O), G, 2.f);
		}
		// 오른쪽 거리 눈금 0~900 m + 앞쪽 적까지 거리 꺾쇠
		const float LadderX = B.X + R + 36.f;
		const float Top = B.Y - R * 0.1f, Bot = B.Y + R * 0.7f;
		Line(Out, Layer + 2, Geo, FVector2f(LadderX, Top), FVector2f(LadderX, Bot), G, 2.f);
		const int32 Marks[] = { 0, 200, 400, 600, 900 };
		for (int32 Mk : Marks)
		{
			const float Y = FMath::Lerp(Top, Bot, Mk / 900.f);
			Line(Out, Layer + 2, Geo, FVector2f(LadderX, Y), FVector2f(LadderX + 12.f, Y), G, 2.f);
			Shadowed(Out, Layer + 2, Geo, Mk == 900 ? FString(TEXT("900 m")) : FString::FromInt(Mk), FVector2f(LadderX + 18.f, Y), Numeric(18.f), G, 0.f, 0.5f);
		}
		if (V.ScopeRangeM > 0.f)
		{
			const bool bIn = V.ScopeRangeM <= 900.f;
			const float Y = FMath::Lerp(Top, Bot, FMath::Min(V.ScopeRangeM, 900.f) / 900.f);
			const FLinearColor Cc = bIn ? Select() : InkSub();
			Poly(Out, Layer + 3, Geo, { FVector2f(LadderX - 4.f, Y), FVector2f(LadderX - 18.f, Y - 10.f), FVector2f(LadderX - 18.f, Y + 10.f), FVector2f(LadderX - 4.f, Y) }, Cc, 3.f);
			if (!bIn) { Shadowed(Out, Layer + 3, Geo, DistText(V.ScopeRangeM), FVector2f(LadderX - 24.f, Bot + 16.f), Numeric(18.f), Cc, 1.f, 0.f); }
		}
		const int32 SpreadCut = FMath::RoundToInt(100.f * (1.f - FPGItems::Combat(this, TEXT("GUN_AIM_SPREAD_MULT"), 0.6f)));
		// 유도 무기면 줌 록온 안내 (D-78) — 조준경 안에서 더 멀리·더 빨리 잡고, 잡은 대상은 줌을 풀어도 지정 유지
		const FString ScopeLine = V.bLockWeapon
			? FString::Printf(TEXT("조준 ×%.1f · 줌 록온 %s까지"), V.Zoom, *DistText(V.LockRangeM))
			: FString::Printf(TEXT("조준 ×%.1f · 탄퍼짐 −%d%%"), V.Zoom, SpreadCut);
		Shadowed(Out, Layer + 3, Geo, ScopeLine, FVector2f(B.X, B.Y + R + 22.f), Font(22.f, "Bold"), Ink(), 0.5f, 0.5f);
		if (V.bLockWeapon)
		{
			const TCHAR* Hint = V.bLocked ? TEXT("지정 완료 · 좌클릭 발사 (줌을 풀어도 유지)") : (V.bHasCandidate ? TEXT("조준점에 붙잡고 있기…") : TEXT("조준점에 적기를 겹치면 지정"));
			// 조준경 안쪽 아래 — 바깥 아래는 HP 줄과 겹침 (1600×900 촬영)
			// 사막·노을 하늘에서 주황 글자가 묻힘 — 어두운 판을 깝니다
			RoundBox(Out, Layer + 3, Geo, FVector2f(B.X - 210.f, B.Y + R * 0.8f - 18.f), FVector2f(420.f, 36.f), RoundedBrush(Hex(TEXT("061222"), 0.7f), 6.f));
			Shadowed(Out, Layer + 4, Geo, Hint, FVector2f(B.X, B.Y + R * 0.8f), Font(20.f, "Bold"), V.bLocked ? Lock() : Ink(), 0.5f, 0.5f);
		}
	}

	// ── 적기 표시 — 빨간 모서리 + 거리. 지금 쏘면 맞으면 금색 ──
	for (const FCombatEnemy& E : V.Enemies)
	{
		if (E.bTracked && V.bLockWeapon) { continue; }   // 록온 표시가 대신 그림
		// 먼 적 (D-79) — 2~3 km 적이 18 px 꺾쇠로 사막·노을에 묻힘 → 최소 26 px, 어두운 테두리, 가운데 빨간 점
		const float Half = FMath::Clamp(1800.f / FMath::Max(E.P.DistM, 1.f) * 10.f, 26.f, 40.f);
		const FLinearColor Cc = E.bInSolution ? Select() : HpCritical();
		const float Thick = E.bInSolution ? 3.f : 2.5f;
		Corners(Out, Layer + 3, Geo, E.P.Screen, Half, Half * 0.45f, Hex(TEXT("061222"), 0.6f), Thick + 3.f);
		Corners(Out, Layer + 3, Geo, E.P.Screen, Half, Half * 0.45f, Cc, Thick);
		if (E.P.DistM > 1200.f)
		{
			TArray<FVector2f> Dot;
			for (int32 i = 0; i <= 4; ++i) { Dot.Add(E.P.Screen + Rotate(FVector2f(5.f, 0.f), 90.f * i)); }
			Poly(Out, Layer + 3, Geo, MoveTemp(Dot), Cc, 4.f);
		}
		const FVector2f Lbl = E.P.Screen + FVector2f(0.f, Half + 6.f);
		RoundBox(Out, Layer + 3, Geo, Lbl - FVector2f(30.f, 1.f), FVector2f(60.f, 22.f), RoundedBrush(Hex(TEXT("061222"), 0.55f), 4.f));
		Shadowed(Out, Layer + 3, Geo, DistText(E.P.DistM), Lbl, Numeric(18.f), WithA(Ink(), 0.95f), 0.5f, 0.f);
	}

	// ── 화면 밖 적 — 가장자리 빨간 화살표 + 거리 (D-79). 록온 화살표(110)·위협 화살표(70)보다 안쪽 ──
	//    왼쪽 아군 칸·미니맵·먼저 그린 화살표와 겹치면 화면 가운데 쪽으로 조금씩 당깁니다 (방향은 그대로).
	TArray<FBox2f> LeftPanels;
	GetLeftPanelBoxes(Size, LeftPanels);
	TArray<FBox2f> Taken = LeftPanels;
	for (const FCombatPoint& P : V.OffEnemies)
	{
		const FLinearColor Cc = WithA(HpCritical(), 0.9f);
		FBox2f Bounds;
		const FVector2f At = PullClear(Taken, EdgePoint(Size, P.Dir, 160.f), P.Dir, 20.f, 38.f, FVector2f(32.f, 13.f), &Bounds);
		Taken.Add(Bounds);
		ArrowAt(Out, Layer + 3, Geo, At, P.Dir, 28.f, Cc);
		const FVector2f Lbl = At - P.Dir * 38.f;
		RoundBox(Out, Layer + 3, Geo, Lbl - FVector2f(30.f, 11.f), FVector2f(60.f, 22.f), RoundedBrush(Hex(TEXT("061222"), 0.55f), 4.f));
		Shadowed(Out, Layer + 3, Geo, DistText(P.DistM), Lbl, Numeric(16.f), Ink(), 0.5f, 0.5f);
	}

	// ── 조준점 — 계기 민트. 기총이면 사거리 원, 유도 무기면 탐색 점선 원 ──
	{
		const FLinearColor Rc = V.bAiming ? WithA(G, 0.9f) : G;
		Line(Out, Layer + 4, Geo, B + FVector2f(0.f, -34.f), B + FVector2f(0.f, -16.f), Rc, 2.5f);
		Line(Out, Layer + 4, Geo, B + FVector2f(0.f, 16.f), B + FVector2f(0.f, 34.f), Rc, 2.5f);
		Line(Out, Layer + 4, Geo, B + FVector2f(-34.f, 0.f), B + FVector2f(-16.f, 0.f), Rc, 2.5f);
		Line(Out, Layer + 4, Geo, B + FVector2f(16.f, 0.f), B + FVector2f(34.f, 0.f), Rc, 2.5f);
		Box(Out, Layer + 4, Geo, B - FVector2f(2.5f, 2.5f), FVector2f(5.f, 5.f), Rc);
		if (V.bGun && !V.bAiming)
		{
			DashedCircle(Out, Layer + 4, Geo, B, 56.f, WithA(G, 0.55f), 1.5f, 12);
		}
		if (V.bLockWeapon)
		{
			const float SR = FMath::Clamp(V.SeekerRadius, 80.f, Size.Y * 0.45f);
			DashedCircle(Out, Layer + 4, Geo, B, SR, WithA(G, V.bHasCandidate ? 0.45f : 0.85f), 2.5f, 24, PaintTime * 0.15f);
			// 긴급 경보 판(D-75)이 떠 있으면 탐색 글자가 판 밑에 겹쳐 보임 (D-78 5:5 시험 촬영) — 그동안은 숨김
			if (!V.bHasCandidate && V.ThreatBannerAlpha < 0.05f)
			{
				const FString Label = V.MissilesLeft >= 0 ? FString::Printf(TEXT("탐색 · 남은 탄 %d"), V.MissilesLeft) : FString(TEXT("탐색"));
				Shadowed(Out, Layer + 4, Geo, Label, B + FVector2f(0.f, SR + 22.f), Font(20.f, "Bold"), G, 0.5f, 0.f);
			}
		}
	}

	// ── 록온 단계 (D-54, 카트라이더 식) ──
	if (V.bHasCandidate)
	{
		if (V.Lock.bOnScreen)
		{
			const FVector2f P = V.Lock.Screen;
			if (!V.bLocked)
			{
				// ② 추적 — 큰 마름모가 돌면서 조여듦 + 진행 호
				const float K = V.LockProgress;
				const float Half = FMath::Lerp(150.f, 48.f, K * (2.f - K));   // 처음엔 빨리, 끝에선 천천히
				const float Rot = 45.f * (1.f - K) + PaintTime * 90.f * (1.f - K);
				TArray<FVector2f> Sq;
				for (int32 i = 0; i <= 4; ++i) { Sq.Add(P + Rotate(FVector2f(Half, 0.f), Rot + 90.f * i)); }
				Poly(Out, Layer + 5, Geo, MoveTemp(Sq), WithA(Select(), 0.9f), 3.f);
				Arc(Out, Layer + 5, Geo, P, 62.f, FMath::Max(K, 0.02f), Lock(), 5.f);
				Circle(Out, Layer + 5, Geo, P, 62.f, WithA(Lock(), 0.25f), 2.f, 48);
				// 글자 뒤 어두운 판 — 계기 수평선(D-51)과 겹쳐도 읽히게
				RoundBox(Out, Layer + 4, Geo, P + FVector2f(70.f, -54.f), FVector2f(122.f, 64.f), RoundedBrush(Hex(TEXT("061222"), 0.62f), 6.f));
				Shadowed(Out, Layer + 5, Geo, FString::Printf(TEXT("추적 %d%%"), FMath::RoundToInt(K * 100.f)), P + FVector2f(78.f, -34.f), Font(22.f, "Bold"), Select(), 0.f, 0.5f);
				Shadowed(Out, Layer + 5, Geo, DistText(V.Lock.DistM), P + FVector2f(78.f, -6.f), Numeric(20.f), Ink(), 0.f, 0.5f);
			}
			else
			{
				// ③ 록온 — 딱 붙는 꺾쇠, 처음 0.15 초 크게 번쩍
				const float Snap = V.LockedAge < 0.15f ? 1.f + 0.6f * (1.f - V.LockedAge / 0.15f) : 1.f;
				Corners(Out, Layer + 5, Geo, P, 40.f * Snap, 18.f, Lock(), 4.f);
				TArray<FVector2f> Dia;
				for (int32 i = 0; i <= 4; ++i) { Dia.Add(P + Rotate(FVector2f(12.f, 0.f), 90.f * i)); }
				Poly(Out, Layer + 5, Geo, MoveTemp(Dia), Lock(), 4.f);
				Line(Out, Layer + 5, Geo, B, P, WithA(Lock(), 0.35f), 1.5f);
				const FVector2f Tag = P + FVector2f(56.f, -48.f);
				RoundBox(Out, Layer + 5, Geo, Tag, FVector2f(86.f, 32.f), RoundedBrush(Lock(), 5.f));
				Text(Out, Layer + 6, Geo, TEXT("LOCK"), Tag + FVector2f(43.f, 16.f), Numeric(22.f), Hex(TEXT("0B1420")), 0.5f, 0.5f);
				// 줌으로 지정한 대상 (D-78) — 바깥 원 하나 더 + "지정" 꼬리표
				if (V.bZoomDesignated)
				{
					Circle(Out, Layer + 5, Geo, P, 54.f * Snap, WithA(Lock(), 0.8f), 2.5f, 48);
					RoundBox(Out, Layer + 5, Geo, Tag + FVector2f(92.f, 0.f), FVector2f(58.f, 32.f), RoundedBrush(Hex(TEXT("061222"), 0.75f), 5.f));
					Text(Out, Layer + 6, Geo, TEXT("지정"), Tag + FVector2f(121.f, 16.f), Font(18.f, "Bold"), Lock(), 0.5f, 0.5f);
				}
				RoundBox(Out, Layer + 4, Geo, Tag + FVector2f(-6.f, 34.f), FVector2f(V.TimeToHit >= 0.f ? 148.f : 98.f, V.TimeToHit >= 0.f ? 60.f : 34.f), RoundedBrush(Hex(TEXT("061222"), 0.62f), 6.f));
				Shadowed(Out, Layer + 5, Geo, DistText(V.Lock.DistM), Tag + FVector2f(0.f, 40.f), Numeric(20.f), Ink(), 0.f, 0.f);
				// ④ 발사 후 — 명중까지 남은 시간
				if (V.TimeToHit >= 0.f)
				{
					Shadowed(Out, Layer + 5, Geo, FString::Printf(TEXT("명중까지 %.1f초"), V.TimeToHit), Tag + FVector2f(0.f, 66.f), Font(20.f, "Bold"), Ink(), 0.f, 0.f);
				}
			}
		}
		else
		{
			// 화면 밖 대상 — 가장자리 주황/금색 화살표
			const FLinearColor Cc = V.bLocked ? Lock() : Select();
			const FVector2f At = PullClear(LeftPanels, EdgePoint(Size, V.Lock.Dir, 110.f), V.Lock.Dir, 24.f, 44.f, FVector2f(40.f, 12.f));
			ArrowAt(Out, Layer + 5, Geo, At, V.Lock.Dir, 36.f, Cc);
			Shadowed(Out, Layer + 5, Geo, V.bLocked ? FString(TEXT("LOCK")) : FString::Printf(TEXT("추적 %d%%"), FMath::RoundToInt(V.LockProgress * 100.f)),
				At - V.Lock.Dir * 44.f, Font(18.f, "Bold"), Cc, 0.5f, 0.5f);
		}
	}
	// ⑤ 놓침 — 회색 꺾쇠가 벌어지며 사라짐
	if (V.LossAge < 0.8f && V.Loss.bOnScreen && !V.bLocked)
	{
		const float T = V.LossAge / 0.8f;
		Corners(Out, Layer + 5, Geo, V.Loss.Screen, 40.f + 50.f * T, 18.f, WithA(InkSub(), 0.9f * (1.f - T)), 3.f);
		Shadowed(Out, Layer + 5, Geo, FString::Printf(TEXT("놓침 — %s"), *V.LossReason), V.Loss.Screen + FVector2f(70.f, -40.f), Font(22.f, "Bold"), WithA(Select(), 1.f - T), 0.f, 0.5f);
	}

	// ── 내 미사일 — 흰 화살 (놓치면 회색) ──
	for (const FCombatMissile& M : V.Missiles)
	{
		if (!M.P.bOnScreen) { continue; }
		const FLinearColor Cc = M.bLost ? WithA(InkSub(), 0.7f) : Ink();
		Poly(Out, Layer + 6, Geo, { M.P.Screen + FVector2f(0.f, -11.f), M.P.Screen + FVector2f(9.f, 7.f), M.P.Screen + FVector2f(-9.f, 7.f), M.P.Screen + FVector2f(0.f, -11.f) }, Cc, 3.f);
	}

	// ── 명중 X (흰) · 격추 X (빨강) ──
	if (V.KillAge < 0.6f)
	{
		const float A = 1.f - V.KillAge / 0.6f;
		for (int32 Sx = -1; Sx <= 1; Sx += 2)
		{
			for (int32 Sy = -1; Sy <= 1; Sy += 2)
			{
				Line(Out, Layer + 7, Geo, B + FVector2f(Sx * 16.f, Sy * 16.f), B + FVector2f(Sx * 40.f, Sy * 40.f), WithA(HpCritical(), A), 5.f);
			}
		}
		Shadowed(Out, Layer + 7, Geo, TEXT("격추"), B + FVector2f(0.f, 58.f), Font(26.f, "Bold"), WithA(HpCritical(), A), 0.5f, 0.f);
	}
	else if (V.HitAge < 0.15f)
	{
		for (int32 Sx = -1; Sx <= 1; Sx += 2)
		{
			for (int32 Sy = -1; Sy <= 1; Sy += 2)
			{
				Line(Out, Layer + 7, Geo, B + FVector2f(Sx * 12.f, Sy * 12.f), B + FVector2f(Sx * 26.f, Sy * 26.f), Ink(), 3.5f);
			}
		}
	}

	// ── 나를 노림 — 추적·록온한 적(주황) · 날아오는 미사일(빨강) ──
	for (const FCombatThreat& Th : V.Threats)
	{
		const FLinearColor Cc = Th.bMissile ? HpCritical() : Lock();
		const float Blink = Th.bMissile ? (0.6f + 0.4f * FMath::Abs(FMath::Sin(PaintTime * (6.f + 10.f * FMath::Max(V.MissileApproach, 0.f))))) : 1.f;
		const FString Label = Th.bMissile ? FString::Printf(TEXT("미사일 · %d시 · %s"), Th.Clock, *DistText(Th.P.DistM)) : FString::Printf(TEXT("록온 당함 · %d시"), Th.Clock);
		if (Th.P.bOnScreen && !Th.bMissile)
		{
			Circle(Out, Layer + 6, Geo, Th.P.Screen, 46.f, Cc, 3.f, 40);
			Shadowed(Out, Layer + 6, Geo, Label, Th.P.Screen + FVector2f(0.f, 54.f), Font(20.f, "Bold"), Cc, 0.5f, 0.f);
			continue;
		}
		FVector2f Dir = Th.P.bOnScreen ? (Th.P.Screen - Center).GetSafeNormal() : Th.P.Dir;
		if (Dir.IsNearlyZero()) { Dir = FVector2f(0.f, 1.f); }
		const FSlateFontInfo LF = Font(20.f, "Bold");
		const float HalfW = MeasureText(Label, LF).X * 0.5f;
		const float LabelBack = 52.f + HalfW * FMath::Abs(Dir.X);
		const FVector2f At = PullClear(LeftPanels, EdgePoint(Size, Dir, 70.f), Dir, 26.f, LabelBack, FVector2f(HalfW, 14.f));
		ArrowAt(Out, Layer + 6, Geo, At, Dir, Th.bMissile ? 46.f : 38.f, WithA(Cc, Blink));
		FVector2f LabelAt = At - Dir * LabelBack;
		LabelAt.X = FMath::Clamp(LabelAt.X, HalfW + 16.f, Size.X - HalfW - 16.f);
		LabelAt.Y = FMath::Clamp(LabelAt.Y, 24.f, Size.Y - 24.f);
		Shadowed(Out, Layer + 6, Geo, Label, LabelAt, LF, WithA(Cc, Blink), 0.5f, 0.5f);
	}
	// 미사일 접근 막대 — 경고 판(아래 가운데 HP 위) 바로 위. 가까울수록 차고 깜빡임이 빨라짐
	if (V.MissileApproach >= 0.f && (V.ThreatKind == EFPGThreatKind::None || V.ThreatBannerAlpha <= 0.01f))   // 경보 판(D-75)이 떠 있으면 그 안에 그림
	{
		const float W = 440.f, H = 12.f;
		const FVector2f Pos(Center.X - W * 0.5f, Size.Y - 214.f);
		RoundBox(Out, Layer + 6, Geo, Pos - FVector2f(14.f, 36.f), FVector2f(W + 28.f, H + 48.f), RoundedBrush(Hex(TEXT("061222"), 0.72f), 8.f, HpCritical(), 2.f));
		Shadowed(Out, Layer + 7, Geo, FString::Printf(TEXT("미사일 접근 %s — 플레어로 회피"), *DistText(V.NearestMissileM)), FVector2f(Center.X, Pos.Y - 18.f), Font(20.f, "Bold"), HpCritical(), 0.5f, 0.5f);
		Box(Out, Layer + 7, Geo, Pos, FVector2f(W, H), Hex(TEXT("FFFFFF"), 0.2f));
		Box(Out, Layer + 8, Geo, Pos, FVector2f(W * FMath::Max(V.MissileApproach, 0.03f), H), HpCritical());
	}

	// ── 긴급 경보 문구 (D-75) — 아래 가운데, 조준점·가운데 화면은 가리지 않음 ──
	PaintThreatBanner(Geo, Out, Layer + 7);

	// ── 아이템 발현 띠 — 조준점 아래 0.9 초 (등급 색 밑줄) ──
	if (V.ActivationAge < 0.9f && !V.ActivationText.IsEmpty())
	{
		const float A = V.ActivationAge < 0.6f ? 1.f : 1.f - (V.ActivationAge - 0.6f) / 0.3f;
		const float Rise = 10.f * FMath::Clamp(V.ActivationAge / 0.2f, 0.f, 1.f);
		const FSlateFontInfo F = Font(26.f, "Bold");
		const FVector2f Ts = MeasureText(V.ActivationText, F);
		const FVector2f Pos(Center.X - Ts.X * 0.5f - 24.f, Center.Y + 150.f - Rise);
		const FVector2f Bs(Ts.X + 48.f, Ts.Y + 18.f);
		RoundBox(Out, Layer + 6, Geo, Pos, Bs, RoundedBrush(Hex(TEXT("061222"), 0.72f * A), 6.f));
		Box(Out, Layer + 7, Geo, Pos + FVector2f(0.f, Bs.Y - 5.f), FVector2f(Bs.X, 5.f), WithA(V.ActivationColor, A));
		Text(Out, Layer + 7, Geo, V.ActivationText, FVector2f(Center.X, Pos.Y + Bs.Y * 0.5f - 2.f), F, WithA(Ink(), A), 0.5f, 0.5f);
	}
}

// ─────────────────────────────────────────────────────────────
// 긴급 경보 (D-75)
// ─────────────────────────────────────────────────────────────

void UFPGHudWidget::PaintThreatEdge(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const
{
	const FCombatView& V = Combat;
	const float A = V.ThreatEdgeMaxAlpha * FMath::Clamp(V.ThreatPulse, 0.f, 1.f);
	if (V.ThreatKind == EFPGThreatKind::None || A <= 0.003f) { return; }
	const FSlateBrush* Brush = ThreatEdgeBrush();
	if (!Brush) { return; }
	// 미사일은 진한 빨강, 록온·접근은 살짝 주황 기운 — 그래도 모두 "빨간 필터"로 읽히게
	const FLinearColor C = V.ThreatKind == EFPGThreatKind::MissileIncoming ? Hex(TEXT("FF1428"), A)
		: (V.ThreatKind == EFPGThreatKind::EnemyLock ? Hex(TEXT("FF2A1E"), A * 0.9f) : Hex(TEXT("FF3A22"), A * 0.8f));
	FSlateDrawElement::MakeBox(Out, Layer, Geo.ToPaintGeometry(), Brush, ESlateDrawEffect::None, C);
}

void UFPGHudWidget::PaintThreatBanner(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const
{
	const FCombatView& V = Combat;
	const float A = FMath::Clamp(V.ThreatBannerAlpha, 0.f, 1.f);
	if (V.ThreatKind == EFPGThreatKind::None || A <= 0.01f) { return; }

	// 자리: 아래 가운데 — 위쪽은 비행 거리 판·방위 테이프·롤 아크로 꽉 차 있고(로컬 촬영 2026-12-18 겹침),
	// 가운데 타원(가장자리 필터가 투명한 곳)은 비워야 하므로. 경보 중엔 아래 경고 판(WarnPlate)·미사일 접근 막대를 이 판이 대신합니다.
	const FVector2f Size = FVector2f(Geo.GetLocalSize());
	const float Cx = Size.X * 0.5f;
	const bool bMissileBar = V.ThreatKind == EFPGThreatKind::MissileIncoming && V.MissileApproach >= 0.f;
	const float PlateH = bMissileBar ? 164.f : 142.f;
	const float Top = Size.Y - 140.f - PlateH;
	const float Pulse = FMath::Clamp(V.ThreatPulse, 0.f, 1.f);
	const FLinearColor Red = HpCritical();
	const FLinearColor Hot = FMath::Lerp(Hex(TEXT("B3202E")), Hex(TEXT("FF4A5A")), Pulse);

	const FSlateFontInfo BigF = Font(48.f, "Bold");
	const FSlateFontInfo MidF = Font(24.f, "Bold");
	const FSlateFontInfo SubF = Font(18.f, "Regular");
	const FString Big = TEXT("WARNING");
	const FString Mid = FFPGThreatAlert::CalloutText(V.ThreatKind);
	const FString Sub = bMissileBar ? FString::Printf(TEXT("미사일 접근 %s — 플레어로 회피"), *DistText(V.NearestMissileM)) : FString(FFPGThreatAlert::CalloutSubtext(V.ThreatKind));
	const FVector2f BigS = MeasureText(Big, BigF);
	const float PlateW = FMath::Max3(BigS.X + 240.f, MeasureText(Mid, MidF).X + 100.f, 480.f);
	const FVector2f PlatePos(Cx - PlateW * 0.5f, Top);
	RoundBox(Out, Layer, Geo, PlatePos, FVector2f(PlateW, PlateH),
		RoundedBrush(Hex(TEXT("1A0408"), 0.62f * A), 6.f, WithA(Red, (0.45f + 0.55f * Pulse) * A), 2.f));

	// WARNING — 양옆 경고 빗금, 글자 밝기도 음성에 맞춰
	const float BigY = Top + 38.f;
	Shadowed(Out, Layer + 1, Geo, Big, FVector2f(Cx, BigY), BigF, WithA(Hot, A), 0.5f, 0.5f);
	for (int32 Side = -1; Side <= 1; Side += 2)
	{
		const float X0 = Cx + Side * (BigS.X * 0.5f + 22.f);
		for (int32 k = 0; k < 4; ++k)
		{
			const float X = X0 + Side * (k * 20.f);
			Line(Out, Layer + 1, Geo, FVector2f(X, BigY + 14.f), FVector2f(X + Side * 13.f, BigY - 14.f), WithA(Hot, A * (1.f - k * 0.18f)), 5.f);
		}
	}

	// "Warning" 몇 번 말했는지 — 작은 칸 (음성과 같이 하나씩 켜짐)
	const int32 Count = FMath::Max(V.ThreatWarningCount, 0);
	if (Count > 0)
	{
		const float Cell = 26.f, Gap = 10.f;
		const float X0 = Cx - (Count * Cell + (Count - 1) * Gap) * 0.5f;
		for (int32 i = 0; i < Count; ++i)
		{
			const bool bOn = i < V.ThreatWarnings;
			Box(Out, Layer + 1, Geo, FVector2f(X0 + i * (Cell + Gap), Top + 68.f), FVector2f(Cell, 5.f), WithA(bOn ? Hot : Hex(TEXT("FFFFFF"), 0.25f), A));
		}
	}

	// 위협 종류 (영어) + 한국어 부제
	Shadowed(Out, Layer + 1, Geo, Mid, FVector2f(Cx, Top + 94.f), MidF, WithA(Ink(), A), 0.5f, 0.5f);
	Shadowed(Out, Layer + 1, Geo, Sub, FVector2f(Cx, Top + 120.f), SubF, WithA(FMath::Lerp(InkSub(), Hot, 0.35f), A), 0.5f, 0.5f);

	// 미사일 접근 막대 — 가까울수록 참 (원래 아래 따로 있던 막대를 판 안으로)
	if (bMissileBar)
	{
		const float W = PlateW - 80.f, H = 10.f;
		const FVector2f Pos(Cx - W * 0.5f, Top + PlateH - 22.f);
		Box(Out, Layer + 1, Geo, Pos, FVector2f(W, H), Hex(TEXT("FFFFFF"), 0.2f * A));
		Box(Out, Layer + 2, Geo, Pos, FVector2f(W * FMath::Max(V.MissileApproach, 0.03f), H), WithA(Red, A));
	}
}
