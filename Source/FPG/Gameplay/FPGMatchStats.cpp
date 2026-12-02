#include "Gameplay/FPGMatchStats.h"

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
	R += FString::Printf(TEXT("아이템 사용 %d · 격추 %d · 부활 %d · 탈락 %d\n\n"),
		Count(EFPGMatchEvent::ItemUse), Count(EFPGMatchEvent::Kill), Count(EFPGMatchEvent::Respawn), Count(EFPGMatchEvent::Eliminated));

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
