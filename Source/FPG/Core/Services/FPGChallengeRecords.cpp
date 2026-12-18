#include "Core/Services/FPGChallengeRecords.h"

#include "Core/Services/FPGDataRegistry.h"
#include "Core/Services/FPGChallengeHttpBackend.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Guid.h"

#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/Paths.h"

DEFINE_LOG_CATEGORY_STATIC(LogFPGChallengeDb, Log, All);

#define LOCTEXT_NAMESPACE "FPGChallengeRecords"

using namespace FPGChallenge;

namespace
{
	constexpr EPeriod HallPeriods[] = { EPeriod::Week, EPeriod::Month, EPeriod::Year };
	const TCHAR* const ReplayExt = TEXT(".fpgrep");
}

// ─────────────────────────────────────────────────────────────
// 로컬 백엔드 — 이 PC 기록끼리 순위를 매깁니다
// ─────────────────────────────────────────────────────────────

class FFPGLocalChallengeBackend final : public IFPGChallengeBackend
{
public:
	explicit FFPGLocalChallengeBackend(UFPGChallengeSubsystem* InOwner) : Owner(InOwner) {}

	virtual FText GetDisplayName() const override { return LOCTEXT("LocalName", "이 PC 기록"); }
	virtual bool IsOnline() const override { return false; }

	TArray<FFPGChallengeRun> RunsIn(EPeriod Period, const FString& Key) const
	{
		TArray<FFPGChallengeRun> Out;
		UFPGChallengeSubsystem* S = Owner.Get();
		if (!S || !S->Db) { return Out; }
		const int32 Offset = S->GetUtcOffsetHours();
		for (const FFPGChallengeRun& R : S->Db->Runs)
		{
			if (Period == EPeriod::AllTime || PeriodKey(Period, R.PlayedAtUtc, Offset) == Key) { Out.Add(R); }
		}
		return Out;
	}

	virtual void Submit(const FFPGChallengeRun& Run, const FString& ReplayPath, bool bCommit, TFunction<void(const FFPGChallengeSubmitResult&)> Done) override
	{
		(void)ReplayPath;   // 로컬은 파일을 그 자리에 둠 (서브시스템이 옮김)
		FFPGChallengeSubmitResult Res;
		UFPGChallengeSubsystem* S = Owner.Get();
		if (!S || !S->Db)
		{
			Res.Error = TEXT("기록 저장소 없음");
			if (Done) { Done(Res); }
			return;
		}
		Res.Source = GetDisplayName();
		Res.bOnline = false;
		const int32 Offset = S->GetUtcOffsetHours();
		if (const FFPGChallengeRun* Best = S->GetPersonalBest()) { Res.PrevBestSec = Best->SurviveSec; Res.bPersonalBest = IsBetter(Run, *Best); }
		else { Res.bPersonalBest = true; }
		for (int32 p = 0; p < NumPeriods; ++p)
		{
			const EPeriod Period = static_cast<EPeriod>(p);
			const FString Key = PeriodKey(Period, Run.PlayedAtUtc, Offset);
			const TArray<FFPGChallengeRun> Others = RunsIn(Period, Key);
			Res.PeriodKey[p] = Key;
			Res.Rank[p] = RankOf(Run, Others);
			Res.Total[p] = Others.Num() + 1;
			Res.bHall[p] = Period != EPeriod::AllTime && Res.Rank[p] <= HallSize;
		}
		if (bCommit)
		{
			S->Db->Runs.Add(Run);
			// 넘치면 명예의 전당 아닌 오래된 기록부터 (보관 규칙은 PruneReplays 가 파일까지 정리)
			if (S->Db->Runs.Num() > UFPGChallengeSubsystem::MaxRuns)
			{
				S->Db->Runs.Sort([](const FFPGChallengeRun& A, const FFPGChallengeRun& B) { return A.PlayedAtUtc < B.PlayedAtUtc; });
				for (int32 i = 0; i < S->Db->Runs.Num() && S->Db->Runs.Num() > UFPGChallengeSubsystem::MaxRuns; )
				{
					if (S->Db->Runs[i].ReplayFile.IsEmpty() && S->Db->Runs[i].RunId != Run.RunId) { S->Db->Runs.RemoveAt(i); }
					else { ++i; }
				}
			}
			S->SaveDb();
		}
		Res.bOk = true;
		if (Done) { Done(Res); }
	}

	virtual void QueryTop(EPeriod Period, const FString& Key, int32 Count, TFunction<void(const TArray<FFPGChallengeRun>&)> Done) override
	{
		TArray<FFPGChallengeRun> Runs = RunsIn(Period, Key);
		SortRuns(Runs);
		if (Runs.Num() > Count) { Runs.SetNum(Count); }
		if (Done) { Done(Runs); }
	}

	virtual void FetchReplay(const FFPGChallengeRun& Run, TFunction<void(const FString& LocalPath)> Done) override
	{
		const FString Path = Run.ReplayFile.IsEmpty() ? FString() : UFPGChallengeSubsystem::ReplayPath(Run.ReplayFile);
		if (Done) { Done(!Path.IsEmpty() && IFileManager::Get().FileExists(*Path) ? Path : FString()); }
	}

private:
	TWeakObjectPtr<UFPGChallengeSubsystem> Owner;
};

// ─────────────────────────────────────────────────────────────

UFPGChallengeSubsystem* UFPGChallengeSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	const UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
	return GI ? GI->GetSubsystem<UFPGChallengeSubsystem>() : nullptr;
}

void UFPGChallengeSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	LoadDb();
	LocalBackend = MakeShared<FFPGLocalChallengeBackend>(this);
	ActiveBackend = LocalBackend;
	// 자체 서버 (D-74) — DefaultGame.ini [FPG.Challenge] ServerUrl 이 있으면 HTTP 백엔드로 순위를 받습니다.
	FString Url;
	if (GConfig && GConfig->GetString(TEXT("FPG.Challenge"), TEXT("ServerUrl"), Url, GGameIni))
	{
		Url.TrimStartAndEndInline();
		if (!Url.IsEmpty()) { ActiveBackend = MakeFPGHttpChallengeBackend(Url, GetPlayerUid()); }
	}
	UE_LOG(LogFPGChallengeDb, Log, TEXT("챌린지 순위 백엔드: %s"), *ActiveBackend->GetDisplayName().ToString());
}

void UFPGChallengeSubsystem::LoadDb()
{
	if (UGameplayStatics::DoesSaveGameExist(SlotName, 0))
	{
		Db = Cast<UFPGChallengeDb>(UGameplayStatics::LoadGameFromSlot(SlotName, 0));
		if (!Db) { UE_LOG(LogFPGChallengeDb, Warning, TEXT("챌린지 기록(%s)을 읽지 못했습니다 — 빈 기록으로 시작합니다."), SlotName); }
	}
	if (!Db) { Db = NewObject<UFPGChallengeDb>(this); }
	Db->SaveVersion = UFPGChallengeDb::CurrentVersion;
	// 이 PC 의 익명 플레이어 ID — 자체 서버가 기록 주인을 구분 (로그인 연동 전 임시, docs/23 §4)
	if (Db->PlayerUid.IsEmpty())
	{
		Db->PlayerUid = FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphensLower);
		SaveDb();
	}
}

bool UFPGChallengeSubsystem::SaveDb()
{
	if (!Db) { return false; }
	const bool bOk = UGameplayStatics::SaveGameToSlot(Db, SlotName, 0);
	if (!bOk) { UE_LOG(LogFPGChallengeDb, Warning, TEXT("챌린지 기록 저장 실패 (%s)"), SlotName); }
	return bOk;
}

int32 UFPGChallengeSubsystem::GetUtcOffsetHours() const
{
	const UGameInstance* GI = GetGameInstance();
	const UFPGDataRegistry* Reg = GI ? GI->GetSubsystem<UFPGDataRegistry>() : nullptr;
	return FMath::RoundToInt(Reg ? Reg->GetCombatValue(TEXT("CHL_PERIOD_UTC_OFFSET_H"), 9.f) : 9.f);
}

FString UFPGChallengeSubsystem::CurrentPeriodKey(EPeriod Period) const
{
	return PeriodKey(Period, FDateTime::UtcNow(), GetUtcOffsetHours());
}

void UFPGChallengeSubsystem::SetBackend(TSharedPtr<IFPGChallengeBackend> InBackend)
{
	ActiveBackend = InBackend.IsValid() ? InBackend : LocalBackend;
}

FName UFPGChallengeSubsystem::ChallengeMapId()
{
	FString V;
	if (GConfig && GConfig->GetString(TEXT("FPG.Challenge"), TEXT("Map"), V, GGameIni) && !V.IsEmpty()) { return FName(*V); }
	return TEXT("MAP_SEOUL");
}

const FString& UFPGChallengeSubsystem::GetPlayerUid() const
{
	static const FString None;
	return Db ? Db->PlayerUid : None;
}

bool UFPGChallengeSubsystem::IsMine(const FFPGChallengeRun& Run) const
{
	return Run.PlayerId == TEXT("LOCAL") || (!GetPlayerUid().IsEmpty() && Run.PlayerId == GetPlayerUid());
}

FString UFPGChallengeSubsystem::ReplayDir()
{
	return FPaths::ProjectSavedDir() / TEXT("Challenge") / TEXT("Replays");
}

FString UFPGChallengeSubsystem::ReplayPath(const FString& FileName)
{
	return ReplayDir() / FileName;
}

FString UFPGChallengeSubsystem::TempReplayPath(const FString& RunId)
{
	return FPaths::ProjectSavedDir() / TEXT("Challenge") / TEXT("Temp") / (RunId + ReplayExt);
}

const TArray<FFPGChallengeRun>& UFPGChallengeSubsystem::GetLocalRuns() const
{
	static const TArray<FFPGChallengeRun> Empty;
	return Db ? Db->Runs : Empty;
}

const FFPGChallengeRun* UFPGChallengeSubsystem::GetPersonalBest() const
{
	const FFPGChallengeRun* Best = nullptr;
	for (const FFPGChallengeRun& R : GetLocalRuns())
	{
		if (!Best || IsBetter(R, *Best)) { Best = &R; }
	}
	return Best;
}

const FFPGChallengeRun* UFPGChallengeSubsystem::FindLocalRun(const FString& RunId) const
{
	return GetLocalRuns().FindByPredicate([&RunId](const FFPGChallengeRun& R) { return R.RunId == RunId; });
}

void UFPGChallengeSubsystem::Submit(const FFPGChallengeRun& InRun, const FString& ReplayTempPath, bool bCommit, TFunction<void(const FFPGChallengeSubmitResult&)> Done)
{
	FFPGChallengeRun Run = InRun;
	FString Final;
	IFileManager& FM = IFileManager::Get();
	if (!ReplayTempPath.IsEmpty() && FM.FileExists(*ReplayTempPath))
	{
		if (bCommit)
		{
			const FString FileName = Run.RunId + ReplayExt;
			Final = ReplayPath(FileName);
			FM.MakeDirectory(*ReplayDir(), true);
			if (FM.Move(*Final, *ReplayTempPath, /*bReplace=*/true)) { Run.ReplayFile = FileName; }
			else { Final.Reset(); UE_LOG(LogFPGChallengeDb, Warning, TEXT("리플레이를 옮기지 못했습니다: %s"), *ReplayTempPath); }
		}
		else
		{
			Final = ReplayTempPath;   // 자동 테스트 — 임시 파일 그대로 (기록 DB 에 넣지 않음)
		}
	}

	TWeakObjectPtr<UFPGChallengeSubsystem> WeakThis(this);
	const FString RunId = Run.RunId;
	auto Finish = [WeakThis, RunId, bCommit, Done](const FFPGChallengeSubmitResult& Res)
	{
		if (WeakThis.IsValid() && bCommit) { WeakThis->PruneReplays(RunId); }
		if (Done) { Done(Res); }
	};
	// 로컬 DB 에는 늘 남깁니다 (개인 최고 · 최근 기록 · 오프라인 재생). 서버가 있으면 순위는 서버 값으로.
	LocalBackend->Submit(Run, Final, bCommit, [WeakThis, Run, Final, bCommit, Finish](const FFPGChallengeSubmitResult& LocalRes)
	{
		UFPGChallengeSubsystem* S = WeakThis.Get();
		if (!S || S->ActiveBackend == S->LocalBackend) { Finish(LocalRes); return; }
		S->ActiveBackend->Submit(Run, Final, bCommit, [LocalRes, Finish](const FFPGChallengeSubmitResult& RemoteRes)
		{
			if (!RemoteRes.bOk)
			{
				// 서버 실패 — 이 PC 기록 순위를 보여 주고 사유를 남김 (다음에 다시 올리기는 docs/23 §4 할 일)
				FFPGChallengeSubmitResult Fallback = LocalRes;
				Fallback.Error = RemoteRes.Error;
				Fallback.Source = FText::Format(NSLOCTEXT("FPGChallengeRecords", "Fallback", "{0} (서버 연결 실패)"), LocalRes.Source);
				Finish(Fallback);
				return;
			}
			FFPGChallengeSubmitResult Merged = RemoteRes;
			Merged.bPersonalBest = LocalRes.bPersonalBest;
			Merged.PrevBestSec = LocalRes.PrevBestSec;
			Finish(Merged);
		});
	});
}

void UFPGChallengeSubsystem::PruneReplays(const FString& KeepRunId)
{
	if (!Db) { return; }
	const int32 Offset = GetUtcOffsetHours();
	TSet<FString> Keep;
	Keep.Add(KeepRunId);
	if (const FFPGChallengeRun* Best = GetPersonalBest()) { Keep.Add(Best->RunId); }

	// 기간마다 Top 10 (명예의 전당)
	for (const EPeriod Period : HallPeriods)
	{
		TMap<FString, TArray<FFPGChallengeRun>> ByKey;
		for (const FFPGChallengeRun& R : Db->Runs) { ByKey.FindOrAdd(PeriodKey(Period, R.PlayedAtUtc, Offset)).Add(R); }
		for (TPair<FString, TArray<FFPGChallengeRun>>& Pair : ByKey)
		{
			SortRuns(Pair.Value);
			for (int32 i = 0; i < Pair.Value.Num() && i < HallSize; ++i) { Keep.Add(Pair.Value[i].RunId); }
		}
	}

	bool bChanged = false;
	for (FFPGChallengeRun& R : Db->Runs)
	{
		if (R.ReplayFile.IsEmpty() || Keep.Contains(R.RunId)) { continue; }
		IFileManager::Get().Delete(*ReplayPath(R.ReplayFile), /*RequireExists=*/false, /*EvenReadOnly=*/true, /*Quiet=*/true);
		R.ReplayFile.Reset();
		bChanged = true;
	}
	if (bChanged) { SaveDb(); }
}

#undef LOCTEXT_NAMESPACE
