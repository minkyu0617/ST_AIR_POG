#include "Gameplay/FPGMatchStats.h"

#include "Flight/FPGAircraftPawn.h"
#include "Gameplay/FPGItemRules.h"
#include "Gameplay/FPGLoadoutComponent.h"

#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

DEFINE_LOG_CATEGORY_STATIC(LogFPGMatch, Log, All);

UFPGMatchStats* UFPGMatchStats::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UFPGMatchStats>() : nullptr;
}

FString UFPGMatchStats::NameOf(const AActor* Actor)
{
	if (!Actor) { return TEXT("-"); }
	if (Actor->Tags.Num() > 0) { return Actor->Tags[0].ToString(); }
	return Actor->GetName();
}

void UFPGMatchStats::Record(EFPGMatchEvent Kind, AActor* Subject, AActor* Other, FName ItemId, float Amount, const FString& Text)
{
	FFPGMatchEventRecord& E = Events.AddDefaulted_GetRef();
	E.Time = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	E.Kind = Kind;
	E.Subject = Subject;
	E.Other = Other;
	E.ItemId = ItemId;
	E.Amount = Amount;
	E.Text = Text;

	// 피해는 너무 잦아 로그에서 뺍니다 (보고서 합계로 확인).
	if (Kind != EFPGMatchEvent::Damage && Kind != EFPGMatchEvent::Coin)
	{
		UE_LOG(LogFPGMatch, Display, TEXT("[%6.1f] %s"), E.Time, *Text);
	}

	// ── 전투 집계 (D-73) ──
	if (Kind == EFPGMatchEvent::Damage)
	{
		// 상대에게 준 피해만 — 자기 자신·아군(헤일스톰 광역 피해)은 빼고
		if (Subject && Other && Subject != Other && Amount > 0.f
			&& !UFPGLoadoutComponent::AreAllies(Cast<AFPGAircraftPawn>(Subject), Cast<AFPGAircraftPawn>(Other)))
		{
			Tallies.FindOrAdd(TWeakObjectPtr<AActor>(Subject)).Damage += Amount;
		}
	}
	else if (Kind == EFPGMatchEvent::Kill)
	{
		TallyKill(Events.Num() - 1);
	}
}

void UFPGMatchStats::TallyKill(int32 Index)
{
	if (!Events.IsValidIndex(Index)) { return; }
	AActor* Killer = Events[Index].Subject.Get();
	AActor* Victim = Events[Index].Other.Get();
	const double Now = Events[Index].Time;
	if (Killer == Victim) { Killer = nullptr; }

	auto Allies = [](const AActor* A, const AActor* B)
	{
		return UFPGLoadoutComponent::AreAllies(Cast<AFPGAircraftPawn>(A), Cast<AFPGAircraftPawn>(B));
	};

	if (Victim) { FPGKillTally::ApplyDeath(Tallies.FindOrAdd(TWeakObjectPtr<AActor>(Victim))); }

	const bool bTeamKill = Killer && Victim && Allies(Killer, Victim);
	int32 Multi = 0;
	int32 Tier = 0;
	if (Killer && !bTeamKill)
	{
		const float MultiWindow = FPGItems::Combat(this, TEXT("MULTIKILL_WINDOW_SEC"), 15.f);
		Multi = FPGKillTally::ApplyKill(Tallies.FindOrAdd(TWeakObjectPtr<AActor>(Killer)), Now, MultiWindow);
		++TotalKills;
		Tier = FPGKillTally::AnnounceTier(Multi, TotalKills == 1);
	}

	// 도움 — 이 격추 전 ASSIST_WINDOW_SEC 안의 피해 기록에서, 그 창 안 피해의 ASSIST_MIN_SHARE 이상을 준 상대 (최근 것부터 거꾸로 훑다가 창을 벗어나면 멈춤)
	TArray<AActor*> Assisters;
	if (Victim)
	{
		const float Window = FPGItems::Combat(this, TEXT("ASSIST_WINDOW_SEC"), 10.f);
		TArray<AActor*> Ids;   // 번호 ↔ 기체
		auto IdOf = [&Ids](AActor* A) { return Ids.AddUnique(A); };
		const int32 VictimId = IdOf(Victim);
		const int32 KillerId = Killer ? IdOf(Killer) : -1;
		TArray<FPGKillTally::FHit> Hits;
		for (int32 i = Index - 1; i >= 0; --i)
		{
			const FFPGMatchEventRecord& H = Events[i];
			if (Now - H.Time > double(Window)) { break; }
			if (H.Kind != EFPGMatchEvent::Damage || H.Other.Get() != Victim || !H.Subject.IsValid()) { continue; }
			FPGKillTally::FHit Hit;
			Hit.Attacker = IdOf(H.Subject.Get());
			Hit.Victim = VictimId;
			Hit.Time = H.Time;
			Hit.Amount = H.Amount;
			Hits.Add(Hit);
		}
		const float MinShare = FPGItems::Combat(this, TEXT("ASSIST_MIN_SHARE"), 0.25f);
		const TArray<int32> Picked = FPGKillTally::SelectAssisters(Hits, VictimId, KillerId, Now, Window,
			[&Ids, &Allies](int32 A, int32 V) { return Allies(Ids[A], Ids[V]); }, MinShare);
		for (const int32 A : Picked) { Assisters.Add(Ids[A]); }
	}

	{
		FFPGMatchEventRecord& E = Events[Index];
		E.Multi = Multi;
		E.Tier = Tier;
		E.bTeamKill = bTeamKill;
		for (AActor* A : Assisters) { E.Assisters.Add(A); }
	}
	if (Tier > 0)
	{
		UE_LOG(LogFPGMatch, Display, TEXT("[%6.1f] 알림 %s — %s"), Now, *FPGKillTally::AnnounceTitle(Tier).ToString(), *NameOf(Killer));
	}
	// 도움 사건 — Events 를 늘리므로 위의 참조(E)를 다 쓴 뒤에
	for (AActor* A : Assisters)
	{
		Tallies.FindOrAdd(TWeakObjectPtr<AActor>(A)).Assists++;
		Record(EFPGMatchEvent::Assist, A, Victim, NAME_None, 0.f, FString::Printf(TEXT("%s 도움 ▸ %s"), *NameOf(A), *NameOf(Victim)));
	}
}

const FFPGCombatTally* UFPGMatchStats::FindTally(const AActor* Actor) const
{
	return Actor ? Tallies.Find(TWeakObjectPtr<AActor>(const_cast<AActor*>(Actor))) : nullptr;
}

FFPGCombatTally UFPGMatchStats::GetTally(const AActor* Actor) const
{
	const FFPGCombatTally* T = FindTally(Actor);
	return T ? *T : FFPGCombatTally();
}

TArray<FString> UFPGMatchStats::RecentFor(const AActor* Pawn, double Seconds, int32 Max) const
{
	TArray<FString> Out;
	const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	for (int32 i = Events.Num() - 1; i >= 0 && Out.Num() < Max; --i)
	{
		const FFPGMatchEventRecord& E = Events[i];
		if (Now - E.Time > Seconds) { break; }
		if (E.Kind == EFPGMatchEvent::Damage || E.Text.IsEmpty()) { continue; }
		// 격추·도움은 화면 위 가운데 알림과 킬 피드가 따로 보여 줍니다 (D-73)
		if (E.Kind == EFPGMatchEvent::Kill || E.Kind == EFPGMatchEvent::Assist) { continue; }
		if (E.Subject.Get() == Pawn || (E.Other.Get() == Pawn && E.Kind != EFPGMatchEvent::Kill))
		{
			Out.Insert(E.Text, 0);
		}
	}
	return Out;
}

TArray<FString> UFPGMatchStats::RecentKills(double Seconds, int32 Max) const
{
	TArray<FString> Out;
	const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	for (int32 i = Events.Num() - 1; i >= 0 && Out.Num() < Max; --i)
	{
		const FFPGMatchEventRecord& E = Events[i];
		if (Now - E.Time > Seconds) { break; }
		if (E.Kind == EFPGMatchEvent::Kill) { Out.Insert(E.Text, 0); }
	}
	return Out;
}

int32 UFPGMatchStats::Count(EFPGMatchEvent Kind) const
{
	int32 N = 0;
	for (const FFPGMatchEventRecord& E : Events) { N += (E.Kind == Kind) ? 1 : 0; }
	return N;
}

TMap<FName, int32> UFPGMatchStats::ItemUseCounts() const
{
	TMap<FName, int32> Out;
	for (const FFPGMatchEventRecord& E : Events)
	{
		if (E.Kind == EFPGMatchEvent::ItemUse) { Out.FindOrAdd(E.ItemId)++; }
	}
	return Out;
}

FString UFPGMatchStats::WriteReport(const FString& MapId, const FString& Extra) const
{
	FString R;
	R += FString::Printf(TEXT("FPG 경기 보고서 — %s\n\n"), *MapId);
	R += FString::Printf(TEXT("코인 획득 %d · 랜덤박스 %d (가득 차 크레딧 전환 %d) · 구매 %d · 정비 %d\n"),
		Count(EFPGMatchEvent::Coin), Count(EFPGMatchEvent::Box), Count(EFPGMatchEvent::BoxFullCredit),
		Count(EFPGMatchEvent::Purchase), Count(EFPGMatchEvent::Repair));
	R += FString::Printf(TEXT("기체 교체 %d · 기체 랜덤박스 제안 %d\n"), Count(EFPGMatchEvent::AircraftSwap), Count(EFPGMatchEvent::AircraftOffer));
	R += FString::Printf(TEXT("아이템 사용 %d · 격추 %d · 도움 %d · 부활 %d · 탈락 %d\n\n"),
		Count(EFPGMatchEvent::ItemUse), Count(EFPGMatchEvent::Kill), Count(EFPGMatchEvent::Assist), Count(EFPGMatchEvent::Respawn), Count(EFPGMatchEvent::Eliminated));

	R += TEXT("아이템별 사용 횟수\n");
	TMap<FName, int32> Uses = ItemUseCounts();
	Uses.KeySort([](const FName& A, const FName& B) { return A.LexicalLess(B); });
	for (const TPair<FName, int32>& P : Uses) { R += FString::Printf(TEXT("  %-22s %d\n"), *P.Key.ToString(), P.Value); }

	// 피해 합계 (가해자별)
	TMap<FString, float> DamageBy;
	for (const FFPGMatchEventRecord& E : Events)
	{
		if (E.Kind == EFPGMatchEvent::Damage) { DamageBy.FindOrAdd(NameOf(E.Subject.Get())) += E.Amount; }
	}
	R += TEXT("\n가한 피해 합계\n");
	for (const TPair<FString, float>& P : DamageBy) { R += FString::Printf(TEXT("  %-10s %.0f\n"), *P.Key, P.Value); }

	// 전투 집계 (D-73) — 처치 / 격추당함 / 도움 · 피해 · 최고 연승 · 최고 연속 격추
	R += TEXT("\n전투 집계 (처치/격추당함/도움 · 피해 · 최고 연승 · 최고 연속 격추)\n");
	for (const TPair<TWeakObjectPtr<AActor>, FFPGCombatTally>& P : Tallies)
	{
		const FFPGCombatTally& T = P.Value;
		R += FString::Printf(TEXT("  %-10s %2d/%2d/%2d  피해 %5.0f  연승 %d  연속 %d %s\n"), *NameOf(P.Key.Get()), T.Kills, T.Deaths, T.Assists,
			T.Damage, T.BestStreak, T.BestMulti, *FPGKillTally::BadgeName(T.BestMulti).ToString());
	}
	R += TEXT("\n연속 격추 알림\n");
	for (const FFPGMatchEventRecord& E : Events)
	{
		if (E.Kind == EFPGMatchEvent::Kill && E.Tier > 0)
		{
			R += FString::Printf(TEXT("  [%6.1f] %s — %s\n"), E.Time, *FPGKillTally::AnnounceTitle(E.Tier).ToString(), *NameOf(E.Subject.Get()));
		}
	}

	R += TEXT("\n");
	R += Extra;

	R += TEXT("\n\n전체 사건 (피해·코인 제외)\n");
	for (const FFPGMatchEventRecord& E : Events)
	{
		if (E.Kind == EFPGMatchEvent::Damage || E.Kind == EFPGMatchEvent::Coin) { continue; }
		R += FString::Printf(TEXT("  [%6.1f] %s\n"), E.Time, *E.Text);
	}

	const FString Path = FPaths::Combine(FPaths::ProjectLogDir(), FString::Printf(TEXT("FPGMatchReport_%s.txt"), *MapId));
	FFileHelper::SaveStringToFile(R, *Path, FFileHelper::EEncodingOptions::ForceUTF8);
	UE_LOG(LogFPGMatch, Display, TEXT("보고서: %s"), *Path);
	return Path;
}
