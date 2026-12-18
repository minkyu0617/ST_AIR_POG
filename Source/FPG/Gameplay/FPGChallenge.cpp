#include "Gameplay/FPGChallenge.h"

#include "HAL/FileManager.h"
#include "Misc/Compression.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"

#define LOCTEXT_NAMESPACE "FPGChallenge"

namespace FPGChallenge
{
	namespace
	{
		/** 월요일 = 0 … 일요일 = 6. */
		int32 MondayIndex(const FDateTime& D) { return static_cast<int32>(D.GetDayOfWeek()); }

		FDateTime DateOnly(const FDateTime& D) { return FDateTime(D.GetYear(), D.GetMonth(), D.GetDay()); }

		/** ISO 연도 Y 의 W 주 월요일. */
		FDateTime IsoWeekMonday(int32 Year, int32 Week)
		{
			const FDateTime Jan4(Year, 1, 4);
			const FDateTime Week1Monday = Jan4 - FTimespan::FromDays(MondayIndex(Jan4));
			return Week1Monday + FTimespan::FromDays(7.0 * (Week - 1));
		}

		bool ParseInt(const FString& S, int32& Out)
		{
			if (S.IsEmpty() || !S.IsNumeric()) { return false; }
			Out = FCString::Atoi(*S);
			return true;
		}
	}

	int32 IsoWeek(const FDateTime& Date, int32& OutIsoYear)
	{
		// 그 주의 목요일이 속한 해가 ISO 연도, 목요일의 날짜 순번으로 주 번호
		const FDateTime D = DateOnly(Date);
		const FDateTime Thursday = D + FTimespan::FromDays(3 - MondayIndex(D));
		OutIsoYear = Thursday.GetYear();
		return (Thursday.GetDayOfYear() - 1) / 7 + 1;
	}

	FString PeriodKey(EPeriod Period, const FDateTime& Utc, int32 UtcOffsetHours)
	{
		const FDateTime Local = Utc + FTimespan::FromHours(UtcOffsetHours);
		switch (Period)
		{
		case EPeriod::Week:
		{
			int32 Y = 0;
			const int32 W = IsoWeek(Local, Y);
			return FString::Printf(TEXT("W%04d-%02d"), Y, W);
		}
		case EPeriod::Month: return FString::Printf(TEXT("M%04d-%02d"), Local.GetYear(), Local.GetMonth());
		case EPeriod::Year:  return FString::Printf(TEXT("Y%04d"), Local.GetYear());
		default:             return TEXT("ALL");
		}
	}

	FString ShiftPeriodKey(EPeriod Period, const FString& Key, int32 Delta)
	{
		if (Period == EPeriod::AllTime) { return TEXT("ALL"); }
		int32 Y = 0, N = 0;
		if (Period == EPeriod::Year)
		{
			if (!Key.StartsWith(TEXT("Y")) || !ParseInt(Key.Mid(1), Y)) { return FString(); }
			return FString::Printf(TEXT("Y%04d"), Y + Delta);
		}
		FString L, R;
		if (Key.Len() < 2 || !Key.Mid(1).Split(TEXT("-"), &L, &R) || !ParseInt(L, Y) || !ParseInt(R, N)) { return FString(); }
		if (Period == EPeriod::Month)
		{
			if (Key[0] != TEXT('M') || N < 1 || N > 12) { return FString(); }
			const int32 Idx = Y * 12 + (N - 1) + Delta;
			return FString::Printf(TEXT("M%04d-%02d"), Idx / 12, Idx % 12 + 1);
		}
		if (Key[0] != TEXT('W') || N < 1 || N > 53) { return FString(); }
		const FDateTime Monday = IsoWeekMonday(Y, N) + FTimespan::FromDays(7.0 * Delta);
		int32 NY = 0;
		const int32 NW = IsoWeek(Monday, NY);
		return FString::Printf(TEXT("W%04d-%02d"), NY, NW);
	}

	FText PeriodName(EPeriod Period)
	{
		switch (Period)
		{
		case EPeriod::Week:  return LOCTEXT("Weekly", "주간");
		case EPeriod::Month: return LOCTEXT("Monthly", "월간");
		case EPeriod::Year:  return LOCTEXT("Yearly", "연간");
		default:             return LOCTEXT("AllTime", "전체");
		}
	}

	FText PeriodLabel(EPeriod Period, const FString& Key)
	{
		int32 Y = 0, N = 0;
		FString L, R;
		switch (Period)
		{
		case EPeriod::Week:
			if (Key.Len() > 1 && Key.Mid(1).Split(TEXT("-"), &L, &R) && ParseInt(L, Y) && ParseInt(R, N))
			{
				return FText::Format(LOCTEXT("WeekLabel", "{0}년 {1}주차"), FText::AsNumber(Y, &FNumberFormattingOptions::DefaultNoGrouping()), FText::AsNumber(N));
			}
			break;
		case EPeriod::Month:
			if (Key.Len() > 1 && Key.Mid(1).Split(TEXT("-"), &L, &R) && ParseInt(L, Y) && ParseInt(R, N))
			{
				return FText::Format(LOCTEXT("MonthLabel", "{0}년 {1}월"), FText::AsNumber(Y, &FNumberFormattingOptions::DefaultNoGrouping()), FText::AsNumber(N));
			}
			break;
		case EPeriod::Year:
			if (Key.Len() > 1 && ParseInt(Key.Mid(1), Y))
			{
				return FText::Format(LOCTEXT("YearLabel", "{0}년"), FText::AsNumber(Y, &FNumberFormattingOptions::DefaultNoGrouping()));
			}
			break;
		default:
			return LOCTEXT("AllLabel", "전체 기간");
		}
		return FText::FromString(Key);
	}

	bool IsBetter(const FFPGChallengeRun& A, const FFPGChallengeRun& B)
	{
		// 생존 시간은 0.01초 단위로 비교 (부동소수 오차로 순위가 뒤집히지 않게)
		const int64 SA = FMath::RoundToInt64(A.SurviveSec * 100.0);
		const int64 SB = FMath::RoundToInt64(B.SurviveSec * 100.0);
		if (SA != SB) { return SA > SB; }
		if (A.Kills != B.Kills) { return A.Kills > B.Kills; }
		if (A.PlayedAtUtc != B.PlayedAtUtc) { return A.PlayedAtUtc < B.PlayedAtUtc; }
		return A.RunId < B.RunId;
	}

	int32 RankOf(const FFPGChallengeRun& Run, const TArray<FFPGChallengeRun>& Runs)
	{
		int32 Rank = 1;
		for (const FFPGChallengeRun& R : Runs)
		{
			if (R.RunId != Run.RunId && IsBetter(R, Run)) { ++Rank; }
		}
		return Rank;
	}

	void SortRuns(TArray<FFPGChallengeRun>& Runs)
	{
		Runs.Sort([](const FFPGChallengeRun& A, const FFPGChallengeRun& B) { return IsBetter(A, B); });
	}

	FThreat ThreatAt(float ElapsedSec, const FTuning& T)
	{
		const float E = FMath::Max(0.f, ElapsedSec);
		FThreat Out;
		const int32 Steps = T.RampSec > 0.f ? FMath::FloorToInt(E / T.RampSec) : 0;
		Out.Level = 1 + Steps;
		Out.MaxAlive = FMath::Clamp(T.StartAlive + Steps, 1, FMath::Max(1, T.MaxAlive));
		Out.HpPct = FMath::Min(T.MaxHpPct, T.StartHpPct + T.HpPctPerMin * E / 60.f);
		Out.GapSec = FMath::Max(T.MinGapSec, T.StartGapSec - T.GapCutPerMin * E / 60.f);
		return Out;
	}
}

// ─────────────────────────────────────────────────────────────
// 리플레이 직렬화
// ─────────────────────────────────────────────────────────────

// ADL 이 찾을 수 있도록 전역 이름공간의 static 함수로 둡니다 (익명 이름공간은 ADL 대상이 아님).
static FArchive& operator<<(FArchive& Ar, FFPGReplayActor& A)
{
	Ar << A.Name << A.AircraftId << A.Paint << A.Team << A.Emblem << A.Tag << A.bPlayer << A.bAce << A.SpawnT << A.DeathT;
	return Ar;
}

static FArchive& operator<<(FArchive& Ar, FFPGReplaySample& S)
{
	Ar << S.Id << S.Loc << S.Rot << S.Flags;
	return Ar;
}

static FArchive& operator<<(FArchive& Ar, FFPGReplayFrame& F)
{
	Ar << F.T << F.Samples;
	return Ar;
}

static FArchive& operator<<(FArchive& Ar, FFPGReplayEvent& E)
{
	uint8 K = static_cast<uint8>(E.Kind);
	Ar << E.T << K << E.Killer << E.Victim;
	E.Kind = static_cast<FFPGReplayEvent::EKind>(K);
	return Ar;
}

static void SerializeRun(FArchive& Ar, FFPGChallengeRun& R)
{
	int64 Ticks = R.PlayedAtUtc.GetTicks();
	Ar << R.RunId << R.PlayerName << R.PlayerId << R.AircraftId << R.MapId << R.SurviveSec << R.Kills << R.MaxThreat << Ticks;
	R.PlayedAtUtc = FDateTime(Ticks);
}

void FFPGReplay::Serialize(FArchive& Ar)
{
	Ar << Version;
	SerializeRun(Ar, Run);
	Ar << SampleHz << Actors << Frames << Events;
}

bool FFPGReplay::SaveToFile(const FString& Path) const
{
	TArray<uint8> Raw;
	{
		FMemoryWriter W(Raw, /*bIsPersistent=*/true);
		const_cast<FFPGReplay*>(this)->Serialize(W);
	}
	int32 CompressedSize = static_cast<int32>(FCompression::CompressMemoryBound(NAME_Zlib, Raw.Num()));
	TArray<uint8> Packed;
	Packed.SetNumUninitialized(CompressedSize);
	if (!FCompression::CompressMemory(NAME_Zlib, Packed.GetData(), CompressedSize, Raw.GetData(), Raw.Num()))
	{
		return false;
	}
	Packed.SetNum(CompressedSize);

	TArray<uint8> File;
	FMemoryWriter W(File, true);
	uint32 M = Magic;
	int32 V = Version;
	int32 RawSize = Raw.Num();
	W << M << V << RawSize;
	W.Serialize(Packed.GetData(), Packed.Num());
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), /*Tree=*/true);
	return FFileHelper::SaveArrayToFile(File, *Path);
}

bool FFPGReplay::LoadFromFile(const FString& Path)
{
	TArray<uint8> File;
	if (!FFileHelper::LoadFileToArray(File, *Path) || File.Num() < 12) { return false; }
	FMemoryReader R(File, true);
	uint32 M = 0;
	int32 V = 0, RawSize = 0;
	R << M << V << RawSize;
	if (M != Magic || V < 1 || V > CurrentVersion || RawSize <= 0 || RawSize > 256 * 1024 * 1024) { return false; }
	const int32 HeaderSize = static_cast<int32>(R.Tell());
	TArray<uint8> Raw;
	Raw.SetNumUninitialized(RawSize);
	if (!FCompression::UncompressMemory(NAME_Zlib, Raw.GetData(), RawSize, File.GetData() + HeaderSize, File.Num() - HeaderSize))
	{
		return false;
	}
	FMemoryReader Body(Raw, true);
	Serialize(Body);
	return !Body.IsError();
}

bool FFPGReplay::Locate(float T, int32& OutA, int32& OutB, float& OutAlpha) const
{
	if (Frames.Num() == 0) { return false; }
	if (T <= Frames[0].T) { OutA = OutB = 0; OutAlpha = 0.f; return true; }
	if (T >= Frames.Last().T) { OutA = OutB = Frames.Num() - 1; OutAlpha = 0.f; return true; }
	// 이진 탐색 — Frames[Lo].T ≤ T < Frames[Hi].T
	int32 Lo = 0, Hi = Frames.Num() - 1;
	while (Hi - Lo > 1)
	{
		const int32 Mid = (Lo + Hi) / 2;
		if (Frames[Mid].T <= T) { Lo = Mid; } else { Hi = Mid; }
	}
	OutA = Lo;
	OutB = Hi;
	const float Span = Frames[Hi].T - Frames[Lo].T;
	OutAlpha = Span > KINDA_SMALL_NUMBER ? FMath::Clamp((T - Frames[Lo].T) / Span, 0.f, 1.f) : 0.f;
	return true;
}

#undef LOCTEXT_NAMESPACE
