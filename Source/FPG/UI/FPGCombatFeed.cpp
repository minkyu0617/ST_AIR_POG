#include "UI/FPGCombatFeed.h"

#include "UI/FPGHudPaint.h"
#include "UI/FPGHudStyle.h"
#include "UI/FPGHudWidget.h"
#include "UI/FPGRoleMarks.h"
#include "UI/FPGUiKit.h"
#include "Core/Audio/FPGSounds.h"
#include "Core/Services/FPGDataRegistry.h"
#include "Core/Types/FPGDataRowTypes.h"
#include "Flight/FPGAircraftPawn.h"
#include "Flight/FPGInputHandler.h"
#include "Gameplay/FPGItemRules.h"
#include "Gameplay/FPGKillTally.h"
#include "Gameplay/FPGMatchDirector.h"
#include "Gameplay/FPGMatchFlow.h"
#include "Gameplay/FPGMatchStats.h"
#include "Gameplay/FPGTeamMatchDirector.h"
#include "Items/FPGItemVisuals.h"

#include "Blueprint/WidgetLayoutLibrary.h"
#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"

using namespace FPGHud;
using namespace FPGHudPaint;

namespace
{
	TAutoConsoleVariable<int32> CVarShowScoreboard(TEXT("FPG.ShowScoreboard"), 0,
		TEXT("1 = 스코어보드를 계속 펼쳐 둠 (자동 촬영·디버그, D-73). 0 = Tab 홀드일 때만."));

	// 표시 시간 (UX 상수 — 밸런스 수치 아님)
	constexpr float FeedLife = 8.f;          // 킬 피드 한 줄
	constexpr float FeedFade = 0.6f;
	constexpr int32 FeedMax = 5;
	constexpr float BannerLife = 2.4f;       // 내 격추·도움 한 줄
	constexpr int32 BannerMax = 3;
	constexpr float CalloutLife = 2.6f;      // 연속 격추 알림
	constexpr float NumberLife = 1.0f;       // 피해 숫자
	constexpr float NumberMerge = 0.4f;      // 이 안의 연타는 한 숫자로 합침
	constexpr float EdgeMargin = 48.f;
	constexpr float CalloutY = 290.f;        // 방위 숫자 칸 아래 (위젯 좌표, 1600×900 화면에선 ×0.83) — 판 윗변 245. D-79: 판 높이 112 → 90, 격추 띠를 붙여 조준점 둘레 겹침 줄임

	FLinearColor WithA(FLinearColor C, float A) { C.A *= A; return C; }
	/** 어두운 판 위에서 팀 색 글자가 잘 보이게 조금 밝힘 (BLUE 2F7BE0 이 어두움). */
	FLinearColor Bright(const FLinearColor& C) { return FMath::Lerp(C, FLinearColor::White, 0.32f).CopyWithNewOpacity(1.f); }

	void Shadowed(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo, const FString& Str,
		const FVector2f& Pos, const FSlateFontInfo& F, const FLinearColor& Color, float AlignX = 0.f, float AlignY = 0.f)
	{
		Text(Out, Layer, Geo, Str, Pos + FVector2f(0.f, 2.f), F, Hex(TEXT("000814"), 0.65f * Color.A), AlignX, AlignY);
		Text(Out, Layer + 1, Geo, Str, Pos, F, Color, AlignX, AlignY);
	}

	/** 여러 줄 글자 — 줄바꿈("\n")마다 한 줄씩. Pos 는 묶음 전체의 기준점(AlignX · AlignY). */
	void Lines(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo, const FString& Str,
		const FVector2f& Pos, const FSlateFontInfo& F, const FLinearColor& Color, float AlignX, float AlignY)
	{
		TArray<FString> Parts;
		Str.ParseIntoArrayLines(Parts, /*InCullEmpty=*/false);
		if (Parts.Num() == 0) { return; }
		const float LineH = MeasureText(TEXT("가0"), F).Y;
		const float Top = Pos.Y - LineH * Parts.Num() * AlignY;
		for (int32 i = 0; i < Parts.Num(); ++i) { Text(Out, Layer, Geo, Parts[i], FVector2f(Pos.X, Top + LineH * i), F, Color, AlignX, 0.f); }
	}

	FString WeaponLabel(const FFPGMatchEventRecord& E, bool bHasKiller)
	{
		if (!bHasKiller) { return TEXT("추락"); }
		FString W = E.ItemId.IsNone() ? FString(TEXT("충돌")) : FPGItemVisuals::GetDisplayName(E.ItemId).ToString();
		if (E.bTeamKill) { W += TEXT(" · 아군 피해"); }
		return W;
	}

	/** "3 / 1 / 4" 를 처치(흰) · 격추당함(빨강) · 도움(민트) 색으로, Center 를 가운데로. */
	void PaintKda(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo, const FVector2f& Center, int32 K, int32 D, int32 A, float Px, float Alpha)
	{
		const FSlateFontInfo F = Font(Px, "Bold");
		const FSlateFontInfo FS = Font(Px, "Regular");
		const FString Ks = FString::FromInt(K), Ds = FString::FromInt(D), As = FString::FromInt(A), Sl = TEXT(" / ");
		const float W = MeasureText(Ks, F).X + MeasureText(Ds, F).X + MeasureText(As, F).X + 2.f * MeasureText(Sl, FS).X;
		float X = Center.X - W * 0.5f;
		auto Seg = [&](const FString& S, const FSlateFontInfo& Fi, const FLinearColor& C)
		{
			Text(Out, Layer, Geo, S, FVector2f(X, Center.Y), Fi, WithA(C, Alpha), 0.f, 0.5f);
			X += MeasureText(S, Fi).X;
		};
		Seg(Ks, F, Ink());
		Seg(Sl, FS, InkSub());
		Seg(Ds, F, Hex(TEXT("FF6A5C")));
		Seg(Sl, FS, InkSub());
		Seg(As, F, HpHealthy());
	}
}

TSharedRef<SWidget> UFPGCombatFeedWidget::RebuildWidget()
{
	// 그리기만 하는 빈 화면 — 루트 캔버스 하나 (UFPGCockpitFrameWidget 과 같은 방식)
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		WidgetTree->RootWidget = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("CombatFeedRoot"));
	}
	return Super::RebuildWidget();
}

FLinearColor UFPGCombatFeedWidget::NameColor(const AActor* Actor, const AActor* Me) const
{
	if (Actor && Actor == Me) { return Select(); }
	const AFPGAircraftPawn* P = Cast<AFPGAircraftPawn>(Actor);
	if (P && P->GetTeam() >= 0)
	{
		if (const UFPGDataRegistry* Reg = FPGItems::Registry(this)) { return Bright(Reg->GetTeamColor(P->GetTeam())); }
	}
	return Ink();
}

void UFPGCombatFeedWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	Time += InDeltaTime;

	UWorld* World = GetWorld();
	APlayerController* PC = GetOwningPlayer();
	const UFPGHudWidget* Hud = HudWidget.Get();
	bShow = !Hud || Hud->IsVisible();

	// 진행자 찾기는 0.5초마다 (매 프레임 액터 순회 금지 — UFPGHudWidget::UpdateItemHud 와 같은 규칙)
	if (Time >= NextLookup)
	{
		NextLookup = Time + 0.5f;
		if (!TeamDirector.IsValid()) { TeamDirector = AFPGTeamMatchDirector::Get(World); }
		if (!FfaDirector.IsValid()) { FfaDirector = AFPGMatchDirector::Get(World); }
	}

	// "나" — 관전자(D-62)는 보고 있는 기체
	const AActor* Me = PC ? PC->GetPawn() : nullptr;
	if (const AFPGTeamMatchDirector* TD = TeamDirector.Get(); TD && TD->IsSpectator() && TD->GetSpectateTarget()) { Me = TD->GetSpectateTarget(); }

	ConsumeEvents(Me);

	Feed.RemoveAll([this](const FFeedLine& L) { return Time - L.At > FeedLife; });
	Banners.RemoveAll([this](const FBanner& B) { return Time - B.At > BannerLife; });
	Numbers.RemoveAll([this](const FDamageNumber& N) { return Time - N.At > NumberLife; });

	// 피해 숫자 — 맞은 기체를 따라다님 (격추돼 숨으면 마지막 자리)
	for (FDamageNumber& N : Numbers)
	{
		if (const AActor* T = N.Target.Get(); T && !T->IsHidden()) { N.World = T->GetActorLocation(); }
		FVector2D Pos;
		N.bOnScreen = PC && UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(PC, N.World, Pos, true);
		const FVector2f Size = FVector2f(MyGeometry.GetLocalSize());
		N.bOnScreen = N.bOnScreen && Pos.X > 0.0 && Pos.Y > 0.0 && Pos.X < Size.X && Pos.Y < Size.Y;
		N.Screen = FVector2f(Pos);
	}

	// 스코어보드 — Tab / 패드 B 홀드, 또는 FPG.ShowScoreboard 1
	const FFPGKeyBindings Keys;
	const bool bHeld = PC && (PC->IsInputKeyDown(Keys.Scoreboard) || PC->IsInputKeyDown(Keys.PadScoreboard));
	bBoard = bShow && (bHeld || CVarShowScoreboard.GetValueOnGameThread() != 0) && (TeamDirector.IsValid() || FfaDirector.IsValid());
	if (bBoard) { BuildBoard(Me); }
}

void UFPGCombatFeedWidget::ConsumeEvents(const AActor* Me)
{
	UFPGMatchStats* S = UFPGMatchStats::Get(this);
	if (!S) { return; }
	const TArray<FFPGMatchEventRecord>& Ev = S->GetEvents();
	if (SeenEvents > Ev.Num()) { SeenEvents = 0; }
	const double WorldNow = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	for (; SeenEvents < Ev.Num(); ++SeenEvents)
	{
		const FFPGMatchEventRecord& E = Ev[SeenEvents];
		if (WorldNow - E.Time > 3.0) { continue; }   // 화면이 늦게 생겼으면 지난 일은 건너뜀
		AActor* Subject = E.Subject.Get();
		AActor* Other = E.Other.Get();

		if (E.Kind == EFPGMatchEvent::Damage)
		{
			if (!Me || Subject != Me || !Other || Other == Me || E.Amount <= 0.f) { continue; }
			// 이미 "격추" 로 바뀐 숫자가 떠 있는 기체 — 추락 중 맞은 탄은 새 숫자를 겹쳐 띄우지 않음
			if (Numbers.ContainsByPredicate([Other](const FDamageNumber& X) { return X.Target.Get() == Other && X.bLethal; })) { continue; }
			FDamageNumber* N = Numbers.FindByPredicate([this, Other](const FDamageNumber& X) { return X.Target.Get() == Other && Time - X.LastAddAt < NumberMerge && !X.bLethal; });
			if (!N)
			{
				N = &Numbers.AddDefaulted_GetRef();
				N->Target = Other;
				N->World = Other->GetActorLocation();
				N->At = Time;
			}
			N->Amount += E.Amount;
			N->LastAddAt = Time;
			N->At = FMath::Max(N->At, Time - 0.25f);   // 연타 중에는 오래 떠 있게
			if (Time - LastHitSound > 0.06f)
			{
				LastHitSound = Time;
				FPGSounds::Play2D(this, EFPGSfx::UI_Slider_Tick_Digital, 0.35f, 1.25f);
			}
		}
		else if (E.Kind == EFPGMatchEvent::Kill)
		{
			const bool bHasKiller = Subject && Subject != Other;
			FFeedLine L;
			L.Killer = bHasKiller ? UFPGMatchStats::NameOf(Subject) : FString();
			L.Victim = UFPGMatchStats::NameOf(Other);
			L.Weapon = WeaponLabel(E, bHasKiller);
			L.KillerColor = NameColor(Subject, Me);
			L.VictimColor = NameColor(Other, Me);
			L.bNoKiller = !bHasKiller;
			L.bMeVictim = Me && Other == Me;
			L.bInvolved = Me && bHasKiller && Subject == Me;
			L.Badge = E.Multi >= 2 ? FPGKillTally::BadgeName(E.Multi).ToString() : FString();
			TArray<FString> Names;
			for (const TWeakObjectPtr<AActor>& A : E.Assisters)
			{
				if (!A.IsValid()) { continue; }
				Names.Add(UFPGMatchStats::NameOf(A.Get()));
				L.bInvolved |= (Me && A.Get() == Me);
			}
			L.Assists = FString::Join(Names, TEXT(" · "));
			L.At = Time;
			Feed.Add(MoveTemp(L));
			while (Feed.Num() > FeedMax) { Feed.RemoveAt(0); }

			// 내 격추 — 피해 숫자를 빨강 "격추" 로
			if (Me && bHasKiller && Subject == Me && !E.bTeamKill)
			{
				for (FDamageNumber& N : Numbers) { if (N.Target.Get() == Other) { N.bLethal = true; N.At = Time; } }
				Banners.Add({ FString::Printf(TEXT("격추   %s  ·  %s"), *UFPGMatchStats::NameOf(Other), *WeaponLabel(E, true)), Hex(TEXT("FF6A5C")), Time, true });
				while (Banners.Num() > BannerMax) { Banners.RemoveAt(0); }
				FPGSounds::Play2D(this, EFPGSfx::UI_Scan_Laser, 0.7f);
			}
			// 연속 격추 알림 — 누구 것이든 (내 것은 금색)
			if (E.Tier > 0 && bHasKiller)
			{
				Callout.Tier = E.Tier;
				Callout.bMine = Me && Subject == Me;
				Callout.Title = FPGKillTally::AnnounceTitle(E.Tier).ToString();
				Callout.Sub = FString::Printf(TEXT("%s  ·  %s"), *UFPGMatchStats::NameOf(Subject), *FPGKillTally::AnnounceSub(E.Tier).ToString());
				Callout.Color = Callout.bMine ? Select() : NameColor(Subject, Me);
				Callout.At = Time;
				FPGSounds::Play2D(this, EFPGSfx::Radio_Squelch, Callout.bMine ? 0.8f : 0.45f);
			}
		}
		else if (E.Kind == EFPGMatchEvent::Assist)
		{
			if (!Me || Subject != Me) { continue; }
			// 격추한 사람 — 바로 앞의 격추 사건 (TallyKill 이 격추 뒤에 붙임)
			FString KillerName;
			for (int32 i = SeenEvents - 1; i >= 0 && i >= SeenEvents - 8; --i)
			{
				if (Ev[i].Kind == EFPGMatchEvent::Kill && Ev[i].Other.Get() == Other)
				{
					KillerName = Ev[i].Subject.IsValid() ? UFPGMatchStats::NameOf(Ev[i].Subject.Get()) : FString();
					break;
				}
			}
			Banners.Add({ KillerName.IsEmpty()
				? FString::Printf(TEXT("도움   %s"), *UFPGMatchStats::NameOf(Other))
				: FString::Printf(TEXT("도움   %s   (격추 %s)"), *UFPGMatchStats::NameOf(Other), *KillerName), HpHealthy(), Time, false });
			while (Banners.Num() > BannerMax) { Banners.RemoveAt(0); }
			FPGSounds::Play2D(this, EFPGSfx::UI_Toggle, 0.55f);
		}
	}
}

void UFPGCombatFeedWidget::BuildBoard(const AActor* Me)
{
	Board.Reset();
	BoardMaxDamage = 1.f;
	const UFPGDataRegistry* Reg = FPGItems::Registry(this);
	const UFPGMatchStats* Stats = UFPGMatchStats::Get(this);

	if (const AFPGTeamMatchDirector* D = TeamDirector.Get())
	{
		bBoardTeams = true;
		const bool bSpec = D->IsSpectator();
		BoardMyTeam = bSpec ? 0 : D->GetPlayerTeam();
		const TArray<AFPGTeamMatchDirector::FMember>& Ms = D->GetMembers();
		BoardTeamKills[0] = BoardTeamKills[1] = 0;
		for (int32 t = 0; t < 2; ++t)
		{
			BoardTeamName[t] = D->GetTeamName(t).ToString();
			BoardTeamColor[t] = Bright(D->GetTeamColor(t));
			BoardTeamWins[t] = D->GetSeries().Wins[t];
		}
		for (int32 i = 0; i < Ms.Num(); ++i)
		{
			const AFPGTeamMatchDirector::FMember& M = Ms[i];
			FBoardRow R;
			R.Name = M.Name;
			const FFPGPilotRow* Pilot = Reg && !M.PilotId.IsNone() ? Reg->FindPilot(M.PilotId) : nullptr;
			const FString Callsign = Pilot ? Pilot->Callsign : M.PilotId.ToString().Replace(TEXT("PILOT_"), TEXT(""));
			const FString Air = FPGUi::AircraftName(M.AircraftId).ToString();
			R.Sub = M.PilotId.IsNone() ? Air : FString::Printf(TEXT("%s · %s"), *Callsign, *Air);
			R.RoleId = M.RoleId;
			R.bRoleKnown = bSpec || M.Team == BoardMyTeam || D->IsMemberIdentifiedBy(BoardMyTeam, i);
			R.Team = M.Team;
			R.Kills = M.Stats.Kills;
			R.Deaths = M.Stats.Deaths;
			R.Assists = M.Stats.Assists;
			R.Captures = M.Stats.Captures;
			R.Damage = M.Stats.Damage;
			R.bMe = M.bPlayer && !bSpec;
			R.bAlive = M.bAlive;
			if (Stats) { R.Badge = FPGKillTally::BadgeName(Stats->GetTally(M.Pawn.Get()).BestMulti).ToString(); }
			// 아이템 — 우리 편만 (상대 무장은 모름). 관전자는 전원
			if (bSpec || M.Team == BoardMyTeam)
			{
				TArray<FString> Names;
				for (const FName& Id : M.Items) { Names.Add(FPGItemVisuals::GetDisplayName(Id).ToString()); }
				R.Items = FString::Join(Names, TEXT("\n"));
			}
			if (M.Team >= 0 && M.Team < 2) { BoardTeamKills[M.Team] += M.Stats.Kills; }
			BoardMaxDamage = FMath::Max(BoardMaxDamage, R.Damage);
			Board.Add(MoveTemp(R));
		}
		BoardCenter = FString::Printf(TEXT("%d판 · %d선승\n%s"), D->GetRoundNumber(), D->GetSeries().RoundsToWin, *FPGUi::Clock(D->GetPhaseRemaining()).ToString());
		return;
	}

	if (const AFPGMatchDirector* D = FfaDirector.Get())
	{
		bBoardTeams = false;
		for (const FFPGResultRow& Row : D->BuildScoreRows())
		{
			FBoardRow R;
			R.Name = Row.Name;
			R.Sub = FPGUi::AircraftName(Row.AircraftId).ToString();
			R.Kills = Row.Kills;
			R.Deaths = Row.Deaths;
			R.Assists = Row.Assists;
			R.Damage = Row.Damage;
			R.Lives = Row.LivesLeft;
			R.Badge = FPGKillTally::BadgeName(Row.BestMulti).ToString();
			R.bMe = Row.bIsPlayer;
			R.bAlive = !Row.bEliminated;
			BoardMaxDamage = FMath::Max(BoardMaxDamage, R.Damage);
			Board.Add(MoveTemp(R));
		}
		const int32 T = FMath::CeilToInt(D->GetTimeLeft());
		BoardCenter = FString::Printf(TEXT("아이템전 · 남은 시간 %d:%02d"), T / 60, T % 60);
	}
}

// ─────────────────────────────────────────────────────────────
// 그리기
// ─────────────────────────────────────────────────────────────

int32 UFPGCombatFeedWidget::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry,
	const FSlateRect& MyCullingRect, FSlateWindowElementList& Out,
	int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	int32 Layer = Super::NativePaint(Args, AllottedGeometry, MyCullingRect, Out, LayerId, InWidgetStyle, bParentEnabled);
	if (!bShow) { return Layer; }
	PaintDamageNumbers(AllottedGeometry, Out, ++Layer);
	Layer += 3;
	PaintKillFeed(AllottedGeometry, Out, ++Layer);
	Layer += 4;
	PaintCallout(AllottedGeometry, Out, ++Layer);
	Layer += 4;
	if (bBoard)
	{
		PaintBoard(AllottedGeometry, Out, ++Layer);
		Layer += 12;
	}
	return Layer;
}

void UFPGCombatFeedWidget::PaintDamageNumbers(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const
{
	for (const FDamageNumber& N : Numbers)
	{
		if (!N.bOnScreen) { continue; }
		const float Age = Time - N.At;
		const float A = Age < NumberLife - 0.35f ? 1.f : FMath::Clamp((NumberLife - Age) / 0.35f, 0.f, 1.f);
		const float Rise = 46.f * FMath::Clamp(Age / NumberLife, 0.f, 1.f);
		const float Pop = 1.f + 0.35f * FMath::Clamp(1.f - (Time - N.LastAddAt) / 0.12f, 0.f, 1.f);
		const FVector2f At = N.Screen + FVector2f(0.f, -48.f - Rise);
		if (N.bLethal)
		{
			Shadowed(Out, Layer, Geo, FString::Printf(TEXT("-%d"), FMath::RoundToInt(N.Amount)), At, Numeric(34.f * Pop), WithA(HpCritical(), A), 0.5f, 1.f);
			Shadowed(Out, Layer, Geo, TEXT("격추"), At + FVector2f(0.f, 4.f), Font(22.f, "Bold"), WithA(HpCritical(), A), 0.5f, 0.f);
		}
		else
		{
			const FLinearColor C = N.Amount >= 40.f ? Select() : Ink();
			Shadowed(Out, Layer, Geo, FString::Printf(TEXT("-%d"), FMath::RoundToInt(N.Amount)), At, Numeric(30.f * Pop), WithA(C, A), 0.5f, 1.f);
		}
	}
}

void UFPGCombatFeedWidget::PaintCallout(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const
{
	const FVector2f Size = FVector2f(Geo.GetLocalSize());
	const float Cx = Size.X * 0.5f;

	// ④ 연속 격추 알림
	const float Age = Time - Callout.At;
	float BandBottom = CalloutY - 20.f;
	if (Callout.Tier > 0 && Age >= 0.f && Age < CalloutLife)
	{
		const float A = Age < 0.12f ? Age / 0.12f : (Age > CalloutLife - 0.5f ? (CalloutLife - Age) / 0.5f : 1.f);
		const float Pop = 1.f + 0.35f * FMath::Clamp(1.f - Age / 0.18f, 0.f, 1.f);
		const float TitlePx = (Callout.Tier >= 5 ? 52.f : 44.f) * Pop;
		const FSlateFontInfo TF = Numeric(TitlePx);
		const FSlateFontInfo SF = Font(19.f, "Medium");
		const FVector2f Ts = MeasureText(Callout.Title, TF);
		const FVector2f Ss = MeasureText(Callout.Sub, SF);
		const float W = FMath::Max(Ts.X, Ss.X) + 140.f;
		const float H = 90.f;
		const FVector2f Pos(Cx - W * 0.5f, CalloutY - H * 0.5f);
		RoundBox(Out, Layer, Geo, Pos, FVector2f(W, H), RoundedBrush(Hex(TEXT("061222"), 0.62f * A), 10.f));
		Box(Out, Layer + 1, Geo, Pos, FVector2f(W, 3.f), WithA(Callout.Color, A));
		Box(Out, Layer + 1, Geo, Pos + FVector2f(0.f, H - 3.f), FVector2f(W, 3.f), WithA(Callout.Color, A));
		// 양옆 날개 — 공군 휘장 느낌의 사선 세 줄
		for (int32 s = -1; s <= 1; s += 2)
		{
			const float Ex = Cx + s * (W * 0.5f + 14.f);
			for (int32 k = 0; k < 3; ++k)
			{
				const float Off = s * k * 16.f;
				Line(Out, Layer + 1, Geo, FVector2f(Ex + Off, CalloutY - 20.f), FVector2f(Ex + Off + s * 18.f, CalloutY + 20.f), WithA(Callout.Color, A * (1.f - k * 0.28f)), 4.f);
			}
		}
		Shadowed(Out, Layer + 2, Geo, Callout.Title, FVector2f(Cx, CalloutY - 11.f), TF, WithA(Callout.Color, A), 0.5f, 0.5f);
		Shadowed(Out, Layer + 2, Geo, Callout.Sub, FVector2f(Cx, CalloutY + 27.f), SF, WithA(Ink(), A), 0.5f, 0.5f);
		BandBottom = Pos.Y + H;
	}

	// ② 내 격추·도움
	float Y = FMath::Max(BandBottom, CalloutY - 20.f) + 12.f;   // D-79: 30 → 12, 격추 띠를 알림 판에 붙임
	for (int32 i = Banners.Num() - 1; i >= 0; --i)
	{
		const FBanner& B = Banners[i];
		const float BA = Time - B.At;
		const float A = BA < 0.1f ? BA / 0.1f : (BA > BannerLife - 0.45f ? (BannerLife - BA) / 0.45f : 1.f);
		const float Slide = 18.f * FMath::Clamp(1.f - BA / 0.15f, 0.f, 1.f);
		const FSlateFontInfo F = Font(B.bKill ? 26.f : 22.f, "Bold");
		const FVector2f Ts = MeasureText(B.Text, F);
		const FVector2f Pos(Cx - Ts.X * 0.5f - 22.f, Y - Slide);
		const FVector2f Bs(Ts.X + 44.f, Ts.Y + 14.f);
		RoundBox(Out, Layer, Geo, Pos, Bs, RoundedBrush(Hex(TEXT("061222"), 0.70f * A), Bs.Y * 0.5f, WithA(B.Color, 0.9f * A), 2.f));
		Text(Out, Layer + 1, Geo, B.Text, FVector2f(Cx, Pos.Y + Bs.Y * 0.5f - 1.f), F, WithA(B.Color, A), 0.5f, 0.5f);
		Y += Bs.Y + 8.f;
	}
}

void UFPGCombatFeedWidget::PaintKillFeed(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const
{
	const FVector2f Size = FVector2f(Geo.GetLocalSize());
	const float Right = Size.X - EdgeMargin;
	float Y = 96.f;   // 일시정지 키 안내 아래
	const FSlateFontInfo NameF = Font(20.f, "Bold");
	const FSlateFontInfo SubF = Font(20.f, "Medium");
	const float RowH = 38.f;
	for (const FFeedLine& L : Feed)
	{
		const float Age = Time - L.At;
		const float A = Age > FeedLife - FeedFade ? FMath::Clamp((FeedLife - Age) / FeedFade, 0.f, 1.f) : FMath::Clamp(Age / 0.12f, 0.f, 1.f);
		const float Slide = 70.f * FMath::Clamp(1.f - Age / 0.18f, 0.f, 1.f);

		// 조각: [배지] 격추자 [+ 도움] [무기] 격추된 사람
		const FString AssistStr = L.Assists.IsEmpty() ? FString() : FString::Printf(TEXT("+ %s"), *L.Assists);
		const float Gap = 12.f;
		const float BadgeW = L.Badge.IsEmpty() ? 0.f : MeasureText(L.Badge, NameF).X + 18.f;
		const float KillerW = L.bNoKiller ? 0.f : MeasureText(L.Killer, NameF).X;
		const float AssistW = AssistStr.IsEmpty() ? 0.f : MeasureText(AssistStr, SubF).X;
		const float WeaponW = MeasureText(L.Weapon, SubF).X + 22.f;
		const float VictimW = MeasureText(L.Victim, NameF).X;
		float W = 28.f + VictimW + WeaponW + Gap;   // 좌우 여백 14 + 무기 칩 뒤 간격
		if (BadgeW > 0.f) { W += BadgeW + Gap; }
		if (KillerW > 0.f) { W += KillerW + Gap; }
		if (AssistW > 0.f) { W += AssistW + Gap; }

		const FVector2f Pos(Right - W + Slide, Y);
		const FLinearColor Edge = L.bMeVictim ? HpCritical() : (L.bInvolved ? Select() : Hex(TEXT("FFFFFF"), 0.12f));
		RoundBox(Out, Layer, Geo, Pos, FVector2f(W, RowH), RoundedBrush(Hex(TEXT("061222"), (L.bInvolved ? 0.80f : 0.66f) * A), 8.f, WithA(Edge, A), L.bInvolved || L.bMeVictim ? 2.f : 1.f));
		const float Cy = Y + RowH * 0.5f - 1.f;
		float X = Pos.X + 14.f;
		if (BadgeW > 0.f)
		{
			RoundBox(Out, Layer + 1, Geo, FVector2f(X, Y + 6.f), FVector2f(BadgeW, RowH - 12.f), RoundedBrush(WithA(Select(), 0.9f * A), 5.f));
			Text(Out, Layer + 2, Geo, L.Badge, FVector2f(X + BadgeW * 0.5f, Cy), NameF, WithA(Hex(TEXT("061222")), A), 0.5f, 0.5f);
			X += BadgeW + Gap;
		}
		if (KillerW > 0.f)
		{
			Text(Out, Layer + 1, Geo, L.Killer, FVector2f(X, Cy), NameF, WithA(L.KillerColor, A), 0.f, 0.5f);
			X += KillerW + Gap;
		}
		if (AssistW > 0.f)
		{
			Text(Out, Layer + 1, Geo, AssistStr, FVector2f(X, Cy), SubF, WithA(HpHealthy(), A), 0.f, 0.5f);
			X += AssistW + Gap;
		}
		// 무기 칩 — 앞뒤 화살표 대신 어두운 칸 (격추 방향은 왼쪽 → 오른쪽)
		RoundBox(Out, Layer + 1, Geo, FVector2f(X, Y + 6.f), FVector2f(WeaponW, RowH - 12.f), RoundedBrush(Hex(TEXT("FFFFFF"), 0.10f * A), 5.f));
		Text(Out, Layer + 2, Geo, L.Weapon, FVector2f(X + WeaponW * 0.5f, Cy), SubF, WithA(InkSub(), A), 0.5f, 0.5f);
		Poly(Out, Layer + 2, Geo, { FVector2f(X + WeaponW + 1.f, Cy - 5.f), FVector2f(X + WeaponW + 7.f, Cy), FVector2f(X + WeaponW + 1.f, Cy + 5.f) }, WithA(InkSub(), A), 2.f);
		X += WeaponW + Gap;
		Text(Out, Layer + 1, Geo, L.Victim, FVector2f(X, Cy), NameF, WithA(L.VictimColor, A), 0.f, 0.5f);
		Y += RowH + 6.f;
	}
}

void UFPGCombatFeedWidget::PaintBoard(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer) const
{
	const FVector2f Size = FVector2f(Geo.GetLocalSize());
	// 화면 전체를 살짝 어둡게
	Box(Out, Layer, Geo, FVector2f::ZeroVector, Size, Hex(TEXT("020812"), 0.45f));

	const FSlateFontInfo NameF = Font(22.f, "Bold");
	const FSlateFontInfo SubF = Font(20.f, "Regular");
	const FSlateFontInfo HeadF = Font(20.f, "Medium");
	const float RowH = 60.f;
	const float Pad = 20.f;

	auto PaintRole = [&](const FBoardRow& R, const FVector2f& C, const FLinearColor& TeamCol)
	{
		const FLinearColor Col = R.bAlive ? TeamCol : FPGRoleMarks::DeadColor();
		const EFPGMarkRole Role = FPGRoleMarks::FromId(R.RoleId);
		if (Role != EFPGMarkRole::None) { FPGRoleMarks::Icon(Out, Layer + 3, Geo, C, 1.3f, R.bRoleKnown ? Role : EFPGMarkRole::Unknown, Col); }   // 모르는 적 역할 = "?" 마크 (D-70)
		else { Circle(Out, Layer + 3, Geo, C, 9.f, Col, 3.f, 24); }   // 역할 없는 판
		if (!R.bAlive)
		{
			Line(Out, Layer + 5, Geo, C + FVector2f(-14.f, -14.f), C + FVector2f(14.f, 14.f), HpCritical(), 3.f);
			Line(Out, Layer + 5, Geo, C + FVector2f(-14.f, 14.f), C + FVector2f(14.f, -14.f), HpCritical(), 3.f);
		}
	};

	auto PaintDamage = [&](float Dmg, float X, float W, float Cy)
	{
		Text(Out, Layer + 3, Geo, FString::Printf(TEXT("%s"), *FText::AsNumber(FMath::RoundToInt(Dmg)).ToString()), FVector2f(X + W, Cy - 6.f), Font(20.f, "Bold"), Ink(), 1.f, 0.5f);
		const float Frac = FMath::Clamp(Dmg / FMath::Max(BoardMaxDamage, 1.f), 0.f, 1.f);
		Box(Out, Layer + 3, Geo, FVector2f(X, Cy + 12.f), FVector2f(W, 4.f), Hex(TEXT("FFFFFF"), 0.12f));
		Box(Out, Layer + 4, Geo, FVector2f(X + W * (1.f - Frac), Cy + 12.f), FVector2f(W * Frac, 4.f), Hex(TEXT("FF8A1F")));
	};

	if (bBoardTeams)
	{
		const float W = 1560.f;
		const float BW = (W - Pad * 2.f - 20.f) * 0.5f;    // 팀 칸 750
		int32 PerTeam[2] = { 0, 0 };
		for (const FBoardRow& R : Board) { if (R.Team >= 0 && R.Team < 2) { PerTeam[R.Team]++; } }
		const int32 Rows = FMath::Max3(PerTeam[0], PerTeam[1], 1);
		const float HeadH = 90.f, ColH = 30.f, FootH = 40.f;
		const float H = Pad + HeadH + ColH + Rows * (RowH + 4.f) + FootH + Pad;
		const FVector2f P0((Size.X - W) * 0.5f, FMath::Max(24.f, (Size.Y - H) * 0.5f));
		RoundBox(Out, Layer + 1, Geo, P0, FVector2f(W, H), RoundedBrush(Hex(TEXT("061222"), 0.90f), 16.f, Hex(TEXT("FFFFFF"), 0.14f), 1.f));

		// 왼쪽 = 우리 편 (관전자는 RED), 오른쪽 = 상대
		const int32 Sides[2] = { BoardMyTeam, 1 - BoardMyTeam };
		for (int32 s = 0; s < 2; ++s)
		{
			const int32 Team = Sides[s];
			const FLinearColor TC = BoardTeamColor[Team];
			const float BX = P0.X + Pad + s * (BW + 20.f);
			float Y = P0.Y + Pad;
			// 머리: 팀 이름 · 판 승수 · 처치 합
			Box(Out, Layer + 2, Geo, FVector2f(BX, Y), FVector2f(BW, 4.f), TC);
			Text(Out, Layer + 3, Geo, BoardTeamName[Team], FVector2f(s == 0 ? BX : BX + BW, Y + 14.f), Font(28.f, "Bold"), TC, s == 0 ? 0.f : 1.f, 0.f);
			Text(Out, Layer + 3, Geo, FString::Printf(TEXT("%s  ·  %d승"), s == 0 ? TEXT("우리 편") : TEXT("상대 편"), BoardTeamWins[Team]),
				FVector2f(s == 0 ? BX : BX + BW, Y + 54.f), HeadF, InkSub(), s == 0 ? 0.f : 1.f, 0.f);
			// 팀 처치 합 — 가운데 판·시계 글자(폭 약 110)와 겹치지 않게 안쪽 끝에서 90 띄우고, "처치" 는 숫자 위에
			const float KX = s == 0 ? BX + BW - 90.f : BX + 90.f;
			Text(Out, Layer + 3, Geo, TEXT("팀 처치"), FVector2f(KX, Y + 12.f), Font(18.f, "Medium"), InkSub(), s == 0 ? 1.f : 0.f, 0.f);
			Text(Out, Layer + 3, Geo, FString::FromInt(BoardTeamKills[Team]), FVector2f(KX, Y + 58.f), Numeric(48.f), Ink(), s == 0 ? 1.f : 0.f, 0.5f);
			Y += HeadH;
			// 열 이름
			const float XName = BX + 52.f, XKda = BX + 330.f, XDmg = BX + 400.f, DmgW = 110.f, XCap = BX + 560.f, XItem = BX + 606.f;
			Text(Out, Layer + 3, Geo, TEXT("조종사 · 기체"), FVector2f(XName, Y + ColH * 0.5f), HeadF, InkSub(), 0.f, 0.5f);
			Text(Out, Layer + 3, Geo, TEXT("K / D / A"), FVector2f(XKda, Y + ColH * 0.5f), HeadF, InkSub(), 0.5f, 0.5f);
			Text(Out, Layer + 3, Geo, TEXT("피해"), FVector2f(XDmg + DmgW, Y + ColH * 0.5f), HeadF, InkSub(), 1.f, 0.5f);
			Text(Out, Layer + 3, Geo, TEXT("골인"), FVector2f(XCap, Y + ColH * 0.5f), HeadF, InkSub(), 0.5f, 0.5f);
			Text(Out, Layer + 3, Geo, TEXT("아이템"), FVector2f(XItem, Y + ColH * 0.5f), HeadF, InkSub(), 0.f, 0.5f);
			Y += ColH;
			for (const FBoardRow& R : Board)
			{
				if (R.Team != Team) { continue; }
				const float RowA = R.bAlive ? 1.f : 0.55f;
				const FLinearColor Fill = R.bMe ? Hex(TEXT("FFC23D"), 0.16f) : FLinearColor(TC.R, TC.G, TC.B, 0.10f);
				RoundBox(Out, Layer + 2, Geo, FVector2f(BX, Y), FVector2f(BW, RowH), RoundedBrush(Fill, 8.f, R.bMe ? Select() : Hex(TEXT("FFFFFF"), 0.06f), R.bMe ? 1.5f : 1.f));
				const float Cy = Y + RowH * 0.5f;
				PaintRole(R, FVector2f(BX + 24.f, Cy), TC);
				FString NameLine = R.Name;
				Text(Out, Layer + 3, Geo, NameLine, FVector2f(XName, Y + 6.f), NameF, WithA(R.bMe ? Select() : Ink(), RowA), 0.f, 0.f);
				if (!R.Badge.IsEmpty())
				{
					const float Nx = XName + MeasureText(NameLine, NameF).X + 10.f;
					const FSlateFontInfo BF = Font(20.f, "Bold");
					const float Bw = MeasureText(R.Badge, BF).X + 14.f;
					RoundBox(Out, Layer + 3, Geo, FVector2f(Nx, Y + 8.f), FVector2f(Bw, 24.f), RoundedBrush(Select(), 4.f));
					Text(Out, Layer + 4, Geo, R.Badge, FVector2f(Nx + Bw * 0.5f, Y + 20.f), BF, Hex(TEXT("061222")), 0.5f, 0.5f);
				}
				Text(Out, Layer + 3, Geo, R.Sub, FVector2f(XName, Y + 33.f), SubF, WithA(InkSub(), RowA), 0.f, 0.f);
				PaintKda(Out, Layer + 3, Geo, FVector2f(XKda, Cy), R.Kills, R.Deaths, R.Assists, 22.f, RowA);
				PaintDamage(R.Damage, XDmg, DmgW, Cy);
				Text(Out, Layer + 3, Geo, FString::FromInt(R.Captures), FVector2f(XCap, Cy), Font(20.f, "Bold"), WithA(R.Captures > 0 ? Select() : Ink(), RowA), 0.5f, 0.5f);
				Lines(Out, Layer + 3, Geo, R.Items.IsEmpty() ? FString(TEXT("—")) : R.Items, FVector2f(XItem, Cy), Font(20.f, "Regular"), WithA(InkSub(), RowA), 0.f, 0.5f);
				Y += RowH + 4.f;
			}
		}
		// 가운데: 판 · 시계
		const float Cx = P0.X + W * 0.5f;
		Lines(Out, Layer + 3, Geo, BoardCenter, FVector2f(Cx, P0.Y + Pad + 44.f), Font(22.f, "Bold"), Ink(), 0.5f, 0.5f);
		Text(Out, Layer + 3, Geo, TEXT("Tab 을 떼면 닫힙니다   ·   K 처치  ·  D 격추당함  ·  A 도움   ·   피해 = 상대에게 준 피해   ·   상대 역할은 2 km 안에서 확인하면 보입니다"),
			FVector2f(Cx, P0.Y + H - Pad - FootH * 0.5f), HeadF, InkSub(), 0.5f, 0.5f);
		return;
	}

	// 아이템전 — 순위표
	const float W = 1160.f;
	const int32 Rows = FMath::Max(Board.Num(), 1);
	const float HeadH = 64.f, ColH = 30.f, FootH = 40.f;
	const float H = Pad + HeadH + ColH + Rows * (RowH + 4.f) + FootH + Pad;
	const FVector2f P0((Size.X - W) * 0.5f, FMath::Max(24.f, (Size.Y - H) * 0.5f));
	RoundBox(Out, Layer + 1, Geo, P0, FVector2f(W, H), RoundedBrush(Hex(TEXT("061222"), 0.90f), 16.f, Hex(TEXT("FFFFFF"), 0.14f), 1.f));
	const float X0 = P0.X + Pad;
	float Y = P0.Y + Pad;
	Text(Out, Layer + 3, Geo, TEXT("순위표"), FVector2f(X0, Y + HeadH * 0.5f), Font(30.f, "Bold"), Ink(), 0.f, 0.5f);
	Text(Out, Layer + 3, Geo, BoardCenter, FVector2f(P0.X + W - Pad, Y + HeadH * 0.5f), Font(22.f, "Medium"), InkSub(), 1.f, 0.5f);
	Y += HeadH;
	const float XRank = X0 + 30.f, XName = X0 + 72.f, XKda = X0 + 560.f, XDmg = X0 + 680.f, DmgW = 140.f, XLives = X0 + 920.f, XBadge = X0 + 1040.f;
	Text(Out, Layer + 3, Geo, TEXT("순위"), FVector2f(XRank, Y + ColH * 0.5f), HeadF, InkSub(), 0.5f, 0.5f);
	Text(Out, Layer + 3, Geo, TEXT("조종사 · 기체"), FVector2f(XName, Y + ColH * 0.5f), HeadF, InkSub(), 0.f, 0.5f);
	Text(Out, Layer + 3, Geo, TEXT("K / D / A"), FVector2f(XKda, Y + ColH * 0.5f), HeadF, InkSub(), 0.5f, 0.5f);
	Text(Out, Layer + 3, Geo, TEXT("피해"), FVector2f(XDmg + DmgW, Y + ColH * 0.5f), HeadF, InkSub(), 1.f, 0.5f);
	Text(Out, Layer + 3, Geo, TEXT("남은 목숨"), FVector2f(XLives, Y + ColH * 0.5f), HeadF, InkSub(), 0.5f, 0.5f);
	Text(Out, Layer + 3, Geo, TEXT("최고 연속"), FVector2f(XBadge, Y + ColH * 0.5f), HeadF, InkSub(), 0.5f, 0.5f);
	Y += ColH;
	for (int32 i = 0; i < Board.Num(); ++i)
	{
		const FBoardRow& R = Board[i];
		const float RowA = R.bAlive ? 1.f : 0.55f;
		RoundBox(Out, Layer + 2, Geo, FVector2f(X0, Y), FVector2f(W - Pad * 2.f, RowH), RoundedBrush(R.bMe ? Hex(TEXT("FFC23D"), 0.16f) : Hex(TEXT("0A1A2E"), 0.55f), 8.f,
			R.bMe ? Select() : Hex(TEXT("FFFFFF"), 0.06f), R.bMe ? 1.5f : 1.f));
		const float Cy = Y + RowH * 0.5f;
		Text(Out, Layer + 3, Geo, FString::FromInt(i + 1), FVector2f(XRank, Cy), Numeric(28.f), WithA(i == 0 ? Select() : Ink(), RowA), 0.5f, 0.5f);
		Text(Out, Layer + 3, Geo, R.bAlive ? R.Name : FString::Printf(TEXT("%s  (탈락)"), *R.Name), FVector2f(XName, Y + 6.f), NameF, WithA(R.bMe ? Select() : Ink(), RowA), 0.f, 0.f);
		Text(Out, Layer + 3, Geo, R.Sub, FVector2f(XName, Y + 33.f), SubF, WithA(InkSub(), RowA), 0.f, 0.f);
		PaintKda(Out, Layer + 3, Geo, FVector2f(XKda, Cy), R.Kills, R.Deaths, R.Assists, 22.f, RowA);
		PaintDamage(R.Damage, XDmg, DmgW, Cy);
		Text(Out, Layer + 3, Geo, R.Lives >= 0 ? FString::FromInt(R.Lives) : FString(TEXT("—")), FVector2f(XLives, Cy), Font(22.f, "Bold"), WithA(Ink(), RowA), 0.5f, 0.5f);
		Text(Out, Layer + 3, Geo, R.Badge.IsEmpty() ? FString(TEXT("—")) : R.Badge, FVector2f(XBadge, Cy), Font(20.f, "Bold"), WithA(R.Badge.IsEmpty() ? InkSub() : Select(), RowA), 0.5f, 0.5f);
		Y += RowH + 4.f;
	}
	Text(Out, Layer + 3, Geo, TEXT("Tab 을 떼면 닫힙니다   ·   K 처치  ·  D 격추당함  ·  A 도움   ·   피해 = 상대에게 준 피해"),
		FVector2f(P0.X + W * 0.5f, P0.Y + H - Pad - FootH * 0.5f), HeadF, InkSub(), 0.5f, 0.5f);
}
