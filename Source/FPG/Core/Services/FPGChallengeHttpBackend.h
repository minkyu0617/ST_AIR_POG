// FPG — 챌린지 자체 서버 연동 (D-74, docs/23 §4 API 규격).
//
// DefaultGame.ini [FPG.Challenge] ServerUrl=https://… 가 있으면 UFPGChallengeSubsystem 이 이 백엔드를 씁니다.
// 비어 있으면 이 PC 기록끼리 순위를 매기는 로컬 백엔드 그대로입니다.
//
//   POST {ServerUrl}/v1/runs                     기록 제출 → 기간별 순위·명예의 전당 · replayWanted
//   PUT  {ServerUrl}/v1/runs/{runId}/replay      리플레이 파일 올리기 (replayWanted 일 때만)
//   GET  {ServerUrl}/v1/leaderboard?period=week&key=W2026-51&limit=10
//   GET  {ServerUrl}/v1/runs/{runId}/replay      리플레이 받기 → Saved/Challenge/Replays/Remote/{runId}.fpgrep
//
// 모든 요청에 X-FPG-Player: <이 PC 익명 ID> 를 붙입니다 (로그인 연동 전 임시 — 서버는 이 값으로 기록 주인을 구분).
// 🔴 P3 — 순위는 서버가 정합니다. 서버는 리플레이로 기록이 그럴듯한지 검증할 수 있습니다 (docs/23 §4.3).

#pragma once

#include "CoreMinimal.h"

class IFPGChallengeBackend;

/** HTTP 백엔드를 만듭니다. BaseUrl 끝의 '/' 는 떼고 씁니다. */
FPG_API TSharedPtr<IFPGChallengeBackend> MakeFPGHttpChallengeBackend(const FString& BaseUrl, const FString& PlayerUid);

namespace FPGChallengeApi
{
	/** API 의 기간 이름 — week · month · year · all. */
	FPG_API const TCHAR* PeriodParam(uint8 Period);
}
