#include "Core/Services/FPGChallengeHttpBackend.h"
#include "Core/Services/FPGChallengeRecords.h"

#include "Dom/JsonObject.h"
#include "GenericPlatform/GenericPlatformHttp.h"
#include "HAL/FileManager.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

DEFINE_LOG_CATEGORY_STATIC(LogFPGChallengeHttp, Log, All);

#define LOCTEXT_NAMESPACE "FPGChallengeHttp"

using FPGChallenge::EPeriod;

namespace FPGChallengeApi
{
	const TCHAR* PeriodParam(uint8 Period)
	{
		switch (static_cast<EPeriod>(Period))
		{
		case EPeriod::Week:  return TEXT("week");
		case EPeriod::Month: return TEXT("month");
		case EPeriod::Year:  return TEXT("year");
		default:             return TEXT("all");
		}
	}
}

namespace
{
	constexpr float TimeoutSec = 10.f;

	TSharedPtr<FJsonObject> ParseJson(const FHttpResponsePtr& Resp)
	{
		TSharedPtr<FJsonObject> Obj;
		if (!Resp.IsValid()) { return Obj; }
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Resp->GetContentAsString());
		FJsonSerializer::Deserialize(Reader, Obj);
		return Obj;
	}

	bool IsOk(bool bConnected, const FHttpResponsePtr& Resp)
	{
		return bConnected && Resp.IsValid() && Resp->GetResponseCode() >= 200 && Resp->GetResponseCode() < 300;
	}

	FString ErrorOf(bool bConnected, const FHttpResponsePtr& Resp)
	{
		if (!bConnected || !Resp.IsValid()) { return TEXT("서버에 연결하지 못했습니다"); }
		return FString::Printf(TEXT("서버 오류 %d"), Resp->GetResponseCode());
	}

	FFPGChallengeRun RunFromJson(const TSharedPtr<FJsonObject>& O)
	{
		FFPGChallengeRun R;
		if (!O.IsValid()) { return R; }
		R.RunId = O->GetStringField(TEXT("runId"));
		R.PlayerName = O->GetStringField(TEXT("playerName"));
		R.PlayerId = O->GetStringField(TEXT("playerId"));
		R.AircraftId = FName(*O->GetStringField(TEXT("aircraftId")));
		R.MapId = FName(*O->GetStringField(TEXT("mapId")));
		R.SurviveSec = static_cast<float>(O->GetNumberField(TEXT("surviveSec")));
		R.Kills = static_cast<int32>(O->GetNumberField(TEXT("kills")));
		R.MaxThreat = static_cast<int32>(O->GetNumberField(TEXT("maxThreat")));
		FDateTime::ParseIso8601(*O->GetStringField(TEXT("playedAt")), R.PlayedAtUtc);
		bool bReplay = false;
		if (O->TryGetBoolField(TEXT("hasReplay"), bReplay) && bReplay) { R.ReplayFile = FString::Printf(TEXT("Remote/%s.fpgrep"), *R.RunId); }
		return R;
	}

	FString RunToJson(const FFPGChallengeRun& R)
	{
		const TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
		O->SetStringField(TEXT("runId"), R.RunId);
		O->SetStringField(TEXT("playerName"), R.PlayerName);
		O->SetStringField(TEXT("aircraftId"), R.AircraftId.ToString());
		O->SetStringField(TEXT("mapId"), R.MapId.ToString());
		O->SetNumberField(TEXT("surviveSec"), R.SurviveSec);
		O->SetNumberField(TEXT("kills"), R.Kills);
		O->SetNumberField(TEXT("maxThreat"), R.MaxThreat);
		O->SetStringField(TEXT("playedAt"), R.PlayedAtUtc.ToIso8601());
		O->SetNumberField(TEXT("replayVersion"), FFPGReplay::CurrentVersion);
		FString Out;
		const TSharedRef<TJsonWriter<>> W = TJsonWriterFactory<>::Create(&Out);
		FJsonSerializer::Serialize(O, W);
		return Out;
	}
}

class FFPGHttpChallengeBackend final : public IFPGChallengeBackend, public TSharedFromThis<FFPGHttpChallengeBackend>
{
public:
	FFPGHttpChallengeBackend(const FString& InBase, const FString& InUid) : Base(InBase), Uid(InUid)
	{
		Base.RemoveFromEnd(TEXT("/"));
	}

	virtual FText GetDisplayName() const override { return LOCTEXT("Name", "게임 서버"); }
	virtual bool IsOnline() const override { return true; }

	TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request(const FString& Verb, const FString& Path) const
	{
		TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Req = FHttpModule::Get().CreateRequest();
		Req->SetURL(Base + Path);
		Req->SetVerb(Verb);
		Req->SetHeader(TEXT("X-FPG-Player"), Uid);
		Req->SetHeader(TEXT("Accept"), TEXT("application/json"));
		Req->SetTimeout(TimeoutSec);
		return Req;
	}

	virtual void Submit(const FFPGChallengeRun& Run, const FString& ReplayPath, bool bCommit, TFunction<void(const FFPGChallengeSubmitResult&)> Done) override
	{
		if (!bCommit)
		{
			// 자동 테스트는 서버에 올리지 않습니다
			FFPGChallengeSubmitResult Res;
			Res.Error = TEXT("자동 테스트 — 서버 제출 안 함");
			if (Done) { Done(Res); }
			return;
		}
		TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Req = Request(TEXT("POST"), TEXT("/v1/runs"));
		Req->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
		Req->SetContentAsString(RunToJson(Run));
		TWeakPtr<FFPGHttpChallengeBackend> WeakThis = AsShared();
		const FString RunId = Run.RunId;
		Req->OnProcessRequestComplete().BindLambda([WeakThis, RunId, ReplayPath, Done](FHttpRequestPtr, FHttpResponsePtr Resp, bool bConnected)
		{
			FFPGChallengeSubmitResult Res;
			Res.Source = LOCTEXT("Name2", "게임 서버");
			Res.bOnline = true;
			if (!IsOk(bConnected, Resp))
			{
				Res.Error = ErrorOf(bConnected, Resp);
				UE_LOG(LogFPGChallengeHttp, Warning, TEXT("기록 제출 실패: %s"), *Res.Error);
				if (Done) { Done(Res); }
				return;
			}
			const TSharedPtr<FJsonObject> O = ParseJson(Resp);
			const TSharedPtr<FJsonObject>* Ranks = nullptr;
			if (!O.IsValid() || !O->TryGetObjectField(TEXT("ranks"), Ranks))
			{
				Res.Error = TEXT("서버 응답 형식이 맞지 않습니다");
				if (Done) { Done(Res); }
				return;
			}
			for (int32 p = 0; p < FPGChallenge::NumPeriods; ++p)
			{
				const TSharedPtr<FJsonObject>* P = nullptr;
				if (!(*Ranks)->TryGetObjectField(FPGChallengeApi::PeriodParam(static_cast<uint8>(p)), P)) { continue; }
				Res.PeriodKey[p] = (*P)->GetStringField(TEXT("key"));
				Res.Rank[p] = static_cast<int32>((*P)->GetNumberField(TEXT("rank")));
				Res.Total[p] = static_cast<int32>((*P)->GetNumberField(TEXT("total")));
				bool bHall = false;
				(*P)->TryGetBoolField(TEXT("hall"), bHall);
				Res.bHall[p] = bHall;
			}
			Res.bOk = true;
			bool bWanted = false;
			O->TryGetBoolField(TEXT("replayWanted"), bWanted);
			if (bWanted && !ReplayPath.IsEmpty())
			{
				if (const TSharedPtr<FFPGHttpChallengeBackend> Self = WeakThis.Pin()) { Self->UploadReplay(RunId, ReplayPath); }
			}
			if (Done) { Done(Res); }
		});
		Req->ProcessRequest();
	}

	void UploadReplay(const FString& RunId, const FString& Path) const
	{
		TArray<uint8> Bytes;
		if (!FFileHelper::LoadFileToArray(Bytes, *Path)) { return; }
		TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Req = Request(TEXT("PUT"), FString::Printf(TEXT("/v1/runs/%s/replay"), *RunId));
		Req->SetHeader(TEXT("Content-Type"), TEXT("application/octet-stream"));
		Req->SetContent(MoveTemp(Bytes));
		Req->SetTimeout(60.f);
		Req->OnProcessRequestComplete().BindLambda([RunId](FHttpRequestPtr, FHttpResponsePtr Resp, bool bConnected)
		{
			if (IsOk(bConnected, Resp)) { UE_LOG(LogFPGChallengeHttp, Log, TEXT("리플레이 업로드 완료 %s"), *RunId); }
			else { UE_LOG(LogFPGChallengeHttp, Warning, TEXT("리플레이 업로드 실패 %s: %s"), *RunId, *ErrorOf(bConnected, Resp)); }
		});
		Req->ProcessRequest();
	}

	virtual void QueryTop(EPeriod Period, const FString& Key, int32 Count, TFunction<void(const TArray<FFPGChallengeRun>&)> Done) override
	{
		TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Req = Request(TEXT("GET"), FString::Printf(TEXT("/v1/leaderboard?period=%s&key=%s&limit=%d"),
			FPGChallengeApi::PeriodParam(static_cast<uint8>(Period)), *FGenericPlatformHttp::UrlEncode(Key), Count));
		Req->OnProcessRequestComplete().BindLambda([Done](FHttpRequestPtr, FHttpResponsePtr Resp, bool bConnected)
		{
			TArray<FFPGChallengeRun> Out;
			if (IsOk(bConnected, Resp))
			{
				const TSharedPtr<FJsonObject> O = ParseJson(Resp);
				const TArray<TSharedPtr<FJsonValue>>* Entries = nullptr;
				if (O.IsValid() && O->TryGetArrayField(TEXT("entries"), Entries))
				{
					for (const TSharedPtr<FJsonValue>& V : *Entries) { Out.Add(RunFromJson(V->AsObject())); }
				}
			}
			else
			{
				UE_LOG(LogFPGChallengeHttp, Warning, TEXT("순위표 받기 실패: %s"), *ErrorOf(bConnected, Resp));
			}
			if (Done) { Done(Out); }
		});
		Req->ProcessRequest();
	}

	virtual void FetchReplay(const FFPGChallengeRun& Run, TFunction<void(const FString& LocalPath)> Done) override
	{
		// 내 PC 에 이미 있으면 (내 기록 · 받아 둔 것) 그대로
		if (!Run.ReplayFile.IsEmpty())
		{
			const FString Local = UFPGChallengeSubsystem::ReplayPath(Run.ReplayFile);
			if (IFileManager::Get().FileExists(*Local)) { if (Done) { Done(Local); } return; }
		}
		const FString Dest = UFPGChallengeSubsystem::ReplayPath(FString::Printf(TEXT("Remote/%s.fpgrep"), *Run.RunId));
		TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Req = Request(TEXT("GET"), FString::Printf(TEXT("/v1/runs/%s/replay"), *Run.RunId));
		Req->SetHeader(TEXT("Accept"), TEXT("application/octet-stream"));
		Req->SetTimeout(60.f);
		Req->OnProcessRequestComplete().BindLambda([Dest, Done](FHttpRequestPtr, FHttpResponsePtr Resp, bool bConnected)
		{
			if (IsOk(bConnected, Resp))
			{
				IFileManager::Get().MakeDirectory(*FPaths::GetPath(Dest), true);
				if (FFileHelper::SaveArrayToFile(Resp->GetContent(), *Dest)) { if (Done) { Done(Dest); } return; }
			}
			UE_LOG(LogFPGChallengeHttp, Warning, TEXT("리플레이 받기 실패: %s"), *ErrorOf(bConnected, Resp));
			if (Done) { Done(FString()); }
		});
		Req->ProcessRequest();
	}

private:
	FString Base;
	FString Uid;
};

TSharedPtr<IFPGChallengeBackend> MakeFPGHttpChallengeBackend(const FString& BaseUrl, const FString& PlayerUid)
{
	return MakeShared<FFPGHttpChallengeBackend>(BaseUrl, PlayerUid);
}

#undef LOCTEXT_NAMESPACE
