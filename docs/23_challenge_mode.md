# 23. 챌린지 모드 · 명예의 전당 · 리플레이

> 결정 기록: [14 D-74](14_open_questions.md) · 수치: `Config/DataTables/DT_CombatTuning.csv` `CHL_*` · 서버 주소: `Config/DefaultGame.ini [FPG.Challenge]`
> 작성 2026-12-18 · 작업 정리 [worklog/2026-12-18_challenge_mode.md](worklog/2026-12-18_challenge_mode.md)

## 23.1 요약

홈 화면의 **개인 모드**(옛 "시나리오" 메뉴) 안에 탭 두 개를 둡니다.

| 탭 | 내용 |
|---|---|
| 시나리오 | 기존 Season·Episode 캠페인 ([19](19_scenario_mode.md)) 그대로 |
| 챌린지 · 명예의 전당 | **목숨 1개**, 끝없이 나오는 적을 격추하거나 피하며 **가장 오래 살아남기**. 끝나면 주·월·년·전체 순위, Top 10 은 명예의 전당에 오르고 그 판의 리플레이를 누구나 볼 수 있음 |

## 23.2 규칙

| 항목 | 값 |
|---|---|
| 맵 | 고정 `MAP_SEOUL` (`[FPG.Challenge] Map`) — 모두 같은 조건이어야 순위가 공정 |
| 기체 | 프로필에서 고른 기체·도색 (성능 보정 없음, P8) |
| 목숨 | 1개. 격추되면 끝 (부활·이어하기 없음) |
| 시작 | 카운트다운 3초 (`CHL_COUNTDOWN_SEC`), 기본 아이템 2개 |
| 기록 | **생존 시간**(0.01초) — 같으면 격추 수 → 먼저 세운 기록 순 |
| 보급 | 격추 3기마다 아이템 1개 (`CHL_ITEM_EVERY_KILLS`, 팀전 선택 아이템 중 무작위) |
| 적 | 기체 목록 전체에서 무작위, 플레이어를 사냥(봇 조종사 목표 = 플레이어 주변 `CHL_HUNT_RADIUS_M`). 거리 `CHL_SPAWN_DIST_M` 원 위, 주로 앞쪽, `CHL_SPAWN_BEHIND_CHANCE` 확률로 뒤에서 |
| 에이스 | `CHL_ACE_EVERY_SEC`(90초)마다 한 기, 체력 ×`CHL_ACE_HP_MULT`, 검은 도색(`PAINT_NIGHT`) |
| 보상 | 판 완료 + 격추 + 개인 최고 갱신 보너스 (기존 `GrantMatchRewards`). **순위 보상 없음** — 서버 검증 전이라 기록 조작 동기를 만들지 않음 |

### 위협 곡선 (P5 — 전부 CSV)

`E` = 지난 시간(초). 단계 = `1 + floor(E / CHL_RAMP_SEC)`.

| 수치 | 식 | 기본 |
|---|---|---|
| 동시 적 수 | `START_ALIVE + floor(E / RAMP_SEC)`, 최대 `MAX_ALIVE` | 2 → 9 (40초마다 +1) |
| 적 체력 % | `START_HP_PCT + HP_PCT_PER_MIN × 분`, 최대 `MAX_HP_PCT` | 45% → 160% (분당 +12) |
| 등장 간격 | `START_GAP_SEC − GAP_CUT_PER_MIN × 분`, 최소 `MIN_GAP_SEC` | 6초 → 1.5초 |

첫 1분은 약한 적 2~3기라 누구나 익힐 수 있고, 5분이 넘으면 동시 9기·체력 100% 이상이라 피하기가 중요해집니다. 실제 체감은 플레이테스트로 조정합니다.

## 23.3 기간 · 명예의 전당

| 기간 | 키 | 화면 | 경계 |
|---|---|---|---|
| 주간 | `W2026-51` | 2026년 51주차 | ISO 주(월요일 시작) |
| 월간 | `M2026-12` | 2026년 12월 | 달력 월 |
| 연간 | `Y2026` | 2026년 | 달력 연 |
| 전체 | `ALL` | 전체 기간 | — |

- 경계 시각은 **한국 시간(UTC+9)** 0시 (`CHL_PERIOD_UTC_OFFSET_H`). 서버도 같은 기준이어야 합니다.
- 한 판의 기록은 네 기간 모두에 들어갑니다. **주간·월간·연간 Top 10 = 명예의 전당** (요청대로 주/월/년 기준). 전체 기간은 순위만 보여 주고 배지는 없음.
- 순위표는 ‹ › 로 지난 주·달·해를 볼 수 있음(미래는 막힘). 기록이 사라지지 않으므로 "지난주 명예의 전당"도 그대로 남습니다.
- 결과 화면: 네 기간 순위 "N위 / 전체 M" + 명예의 전당 배지, 개인 최고 갱신 표시.

## 23.4 서버 API (자체 서버 · 웹 커뮤니티)

게임은 `IFPGChallengeBackend` 하나만 봅니다. `[FPG.Challenge] ServerUrl` 이 비어 있으면 **이 PC 기록끼리** 순위를 매기는 로컬 백엔드, 채우면 HTTP 백엔드를 씁니다. 서버가 실패하면 그 판은 이 PC 기록 순위로 보여 주고 "(서버 연결 실패)"를 붙입니다. 로컬 DB(`SaveGame FPGChallenge`)에는 서버와 상관없이 늘 남깁니다.

공통: JSON(UTF-8), 헤더 `X-FPG-Player: <플레이어 UID>` (첫 실행 때 만든 GUID — Steam 연동(M3) 때 Steam ID 로 바뀜). 시간 제한 10초, 리플레이 전송 60초.

### 4.1 기록 올리기 — `POST /v1/runs`

```json
{ "runId": "8F0C…", "playerName": "MAVERICK", "aircraftId": "AC_FALCON", "mapId": "MAP_SEOUL",
  "surviveSec": 312.45, "kills": 27, "maxThreat": 8, "playedAt": "2026-12-18T09:12:44.120Z", "replayVersion": 1 }
```

응답 `200`:

```json
{ "ranks": {
    "week":  { "key": "W2026-51", "rank": 3,  "total": 812,   "hall": true },
    "month": { "key": "M2026-12", "rank": 11, "total": 2950,  "hall": false },
    "year":  { "key": "Y2026",    "rank": 40, "total": 9100,  "hall": false },
    "all":   { "key": "ALL",      "rank": 40, "total": 9100,  "hall": false } },
  "replayWanted": true }
```

- `rank` 는 1부터. 같은 플레이어의 여러 판은 **모두 따로** 순위에 듭니다(게임 로컬 백엔드와 같음). 플레이어당 최고 1판만 보이게 할지는 서버 정책으로 바꿀 수 있음(미결정).
- `replayWanted` = 이 판이 주·월·년 중 하나라도 Top 10 이면 `true` → 게임이 4.2 로 리플레이를 올림.

### 4.2 리플레이 올리기 — `PUT /v1/runs/{runId}/replay`

본문 `application/octet-stream` = §23.5 파일 그대로. 응답 `2xx`.

### 4.3 순위표 — `GET /v1/leaderboard?period=week|month|year|all&key=W2026-51&limit=10`

```json
{ "entries": [ { "runId": "…", "playerName": "…", "playerId": "…", "aircraftId": "AC_FALCON", "mapId": "MAP_SEOUL",
                 "surviveSec": 312.45, "kills": 27, "maxThreat": 8, "playedAt": "2026-12-18T09:12:44Z", "hasReplay": true } ] }
```

`playerId` 가 내 UID 와 같으면 화면에서 내 줄로 강조합니다. (공개 ID 를 따로 둘 경우 서버가 내 요청에 한해 `"mine": true` 를 주는 방식으로 바꿀 것 — 미결정)

### 4.4 리플레이 받기 — `GET /v1/runs/{runId}/replay`

응답 본문 = 리플레이 파일. 게임은 `Saved/Challenge/Replays/Remote/<runId>.fpgrep` 에 저장 후 재생.

### 4.5 서버가 해야 할 검증 (게임은 믿을 수 없는 클라이언트)

- `surviveSec` ≤ 리플레이 길이 + 0.5초, `kills` = 리플레이 Kill 사건 수, `mapId` = 챌린지 맵, `replayVersion` 지원 여부
- 리플레이 없는 Top 10 기록은 일정 시간 뒤 제외 · 리플레이 궤적 속도 검사(기체 최고 속도 초과 = 거부)
- 같은 UID 초당 요청 제한, `playerName` 금칙어
- 커뮤니티 영상: 서버(또는 운영 도구)가 리플레이 파일을 게임 리플레이 모드로 렌더해 mp4 로 만든 뒤 웹 커뮤니티에 올리는 흐름을 권장 — 원본 파일이 작아(분당 약 0.2~0.5 MB 예상) 저장 비용이 낮음

## 23.5 리플레이 파일 (`.fpgrep`)

| 항목 | 내용 |
|---|---|
| 방식 | 영상이 아니라 **기체 궤적 기록** — 10 Hz(`CHL_REPLAY_HZ`)로 모든 기체의 위치·자세·사격 여부. 재생 때 보간 |
| 구조 | 머리 `FPGR` + 버전(1) + 압축 해제 크기, 본문 zlib: 판 정보(`FFPGChallengeRun`) · 기체 목록(이름·기체·도색·팀·등장/격추 시각) · 프레임(시각 + 표본들) · 사건(격추) |
| 위치 | 내 기록 `Saved/Challenge/Replays/<runId>.fpgrep`, 받은 것 `…/Remote/`, 진행 중 `Saved/Challenge/Temp/` |
| 보관 | 주·월·년 Top 10 · 개인 최고 · 방금 판만 남기고 나머지 파일은 지움 (기록 숫자는 남음) |
| 재생 | `?FPGPlayMode=ChallengeReplay?FPGReplay=<파일>` — 추적 카메라, Space 일시정지 · ←/→ 10초 이동 · ↑/↓ 배속(0.25~4배) · R 처음부터 · Esc 일시정지 메뉴(홈으로). 사격은 예광선, 격추는 폭발 |
| 한계 | 미사일·아이템 연출·피해 숫자는 재생되지 않음(궤적·예광선·폭발만). 기체·맵이 바뀌면 옛 리플레이 모양이 달라질 수 있음 → 파일 버전으로 구분 |

## 23.6 코드 지도

| 무엇 | 어디 |
|---|---|
| 기록 구조·기간·순위 비교·위협 곡선·리플레이 파일 | `Gameplay/FPGChallenge.*` |
| 판 진행(적 생성·위협·보급·리플레이 기록·제출) | `Gameplay/FPGChallengeDirector.*` |
| 리플레이 재생 | `Gameplay/FPGReplayDirector.*` |
| 기록 DB·백엔드 선택·제출 흐름 | `Core/Services/FPGChallengeRecords.*` |
| HTTP 백엔드 | `Core/Services/FPGChallengeHttpBackend.*` |
| 화면(메뉴 탭·HUD·결과·리플레이 HUD) | `UI/FPGChallengeScreens.*`, 탭 `UI/FPGMenuWidget.*` |
| 테스트 | `Gameplay/Tests/FPGChallengeTest.cpp` (`FPG.Gameplay.Challenge.*`), `Tools/run_challenge.ps1` |

## 23.7 미결정

- 서버 구현·호스팅(언어·DB·도메인), 웹 커뮤니티 페이지, 리플레이 → mp4 렌더 위치
- 플레이어당 최고 1판만 순위에 둘지, 시즌 초기화 여부
- 순위 보상(칭호·엠블럼 등 표시용, P8) — 서버 검증이 생긴 뒤
- 맵 순환(주마다 다른 맵) 여부
