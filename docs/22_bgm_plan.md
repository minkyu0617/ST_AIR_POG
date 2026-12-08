# 22. 배경음악(BGM) 계획 — 화면별 · 시나리오 Episode별

화면마다, 그리고 시나리오 13 Episodes의 이야기 장면·미션마다 어떤 음악을 깔지 정한 **제작 계획서**입니다.
오디오 방향(믹싱 우선순위)은 [11 §11.5](11_art_audio_direction.md)가 정본이고, 이 문서는 그 "음악" 칸을 곡 목록·프롬프트로 구체화합니다.

| 항목 | 내용 |
|---|---|
| 작성일 | 2026-12-08 (D-52) |
| 상태 | 🟡 **계획 단계 — 생성 전.** 곡 목록·분위기·프롬프트를 사용자 확인 후 생성 |
| 원본 위치 (예정) | `SourceArt/Audio/BGM/{Menu,Battle,Scenario,Stinger}/S_FPG_BGM_*.wav` (48kHz/16bit 스테레오, Git LFS) — 효과음([18](18_sfx_assets.md))과 같은 규칙 |
| Unreal 에셋 (예정) | `/Game/FPG/Audio/BGM/<같은 폴더>/S_FPG_BGM_*` |
| 생성 도구 | 후보 두 가지 — §22.6. 생성 스크립트는 별도 저장소 `BS_STUDIO/AI_BGM`, **음원과 문서는 이 저장소** |
| 라이선스 | ⚠️ **외부 확인 필요** — §22.6 |

게임 제목은 경로·파일명·데이터 ID에 넣지 않습니다 ([CLAUDE.md](../CLAUDE.md)).

---

## 22.1 원칙

1. **노래(가사) 없음, 연주곡만.** 미션 중엔 무전 자막·경보음이 계속 나옵니다. 사람 목소리는 무전과 겹칩니다. 합창 느낌이 필요하면 "가사 없는 신스 패드"로 대신합니다.
2. **음악은 6순위** ([11 §11.5](11_art_audio_direction.md)). 경보·엔진·무기보다 작게. 무전 대사가 뜨는 동안 음악을 −6 dB 낮춥니다(덕킹, 값은 CSV).
3. **루프 곡은 2~3분, 이음매 없이.** 생성 뒤 `AI_BGM` 의 `postprocess.make_loopable()`(머리·꼬리 크로스페이드)로 루프를 만듭니다. 스팅어(짧은 효과 음악)와 컷신 곡은 루프하지 않습니다.
4. **음악 정체성은 세 갈래로 묶습니다.** AI 생성기는 같은 멜로디를 곡마다 정확히 반복하지 못하므로, **악기 편성·조성·템포**로 소속을 들려줍니다.

   | 갈래 | 누구 | 소리 | 조성·템포 (힌트) |
   |---|---|---|---|
   | **영웅 (메인 테마)** | 잭·HAWKS/EAGLES·지구 연합 | 금관 + 현악 + 신스웨이브 베이스 + 큰 북 | D 단조 ↔ F 장조, 100~150 BPM |
   | **사람 (감정)** | 제인·IRONSIDE·배신·장례 | 피아노 · 첼로 · 느린 현악, 전자음 최소 | D 단조 / B♭ 장조, 60~80 BPM |
   | **세라크 (외계)** | 외계 함대·바르-카스·KEEPER | 낮은 드론 · 금속성 타격 · 불협 신스 · 역재생 | C# 프리지안(어두운 반음), 130~145 BPM |

5. **실존 작곡가·영화·게임 이름을 프롬프트에 쓰지 않습니다.** 특정 곡을 흉내 낸 결과물은 저작권 문제가 될 수 있고, Suno 는 아티스트 이름을 막습니다. 장르·악기·분위기 단어만 씁니다.
6. **어떤 화면에서 어떤 곡을 트는지는 CSV.** 코드에 곡 이름을 박지 않습니다 (P5). 연결 방법은 §22.7.

---

## 22.2 홈 · 메뉴 화면

화면 이름과 흐름은 [09 §9.1](09_ui_ux_flow.md) 기준입니다.

| ID | 쓰는 화면 | 분위기 | 템포 | 길이 | 우선 |
|---|---|---|---|---|---|
| `BGM_TITLE` | 부팅 스플래시 → 타이틀 | 웅장한 메인 테마. 조용히 시작해 로고가 뜰 때 금관이 터짐 | 100 | 1:30 루프 | **1차** |
| `BGM_HOME` | 홈(메인 메뉴) · 격납고 · 조종사 · 설정 · 리더보드 | 미드템포 신스웨이브. 밤하늘 활주로, 출격 전 설렘. 오래 들어도 피곤하지 않게 | 105 | 2:30 루프 | **1차** |
| `BGM_LOBBY` | 방 목록 · 방 로비 · 로딩 | 저자극 루프. 낮은 전자 비트와 패드, 멜로디 거의 없음 (채팅·준비 토스트를 방해하지 않게) | 90 | 2:30 루프 | **1차** |
| `BGM_TEAM_DRAFT` | 팀전 출격 준비 (MOBA 식, 1분) | 점점 고조. 1분 동안 층이 쌓여 마지막 10초에 최고조 — 카운트다운으로 바로 이어짐 | 120 | **정확히 1:00**, 루프 안 함 | **1차** |

- 격납고를 따로 둘지는 미결정 — 지금은 홈 곡을 계속 틉니다 (화면 이동마다 곡이 바뀌면 산만).

## 22.3 멀티 · 팀전 맵

맵마다 같은 "전투곡 뼈대"(인더스트리얼 록 + 전자 드럼, 135~140 BPM)에 **도시 색을 입힙니다.** 색 스크립트는 [05 §5.6](05_map_poi_minimap.md).
아이템전·팀전·개인전 모두 **맵 곡**을 씁니다 (모드별 곡을 따로 만들면 곡 수가 맵 × 모드로 늘어남).

| ID | 맵 | 도시 색 (악기·분위기) | 템포 | 우선 |
|---|---|---|---|---|
| `BGM_MAP_SEOUL` | 서울 — 한강 다리 | 청록·단풍. 신스 리드 + 장구 리듬을 닮은 전자 타악, 밝고 빠른 질주 | 140 | **1차** |
| `BGM_MAP_LONDON` | 런던 — 템스 굽이 | 안개·벽돌. 어두운 브릿 록 기타 + 스타카토 현악, 빗속 긴장 | 135 | 2차 |
| `BGM_MAP_NEWYORK` | 뉴욕 — 맨해튼 회랑 | 강철·석양. 펑크 록 기타 리프 + 금관 히트, 도시의 에너지 | 138 | 2차 |
| `BGM_MAP_SHANGHAI` | 상하이 — 푸둥 | 네온 마젠타. 사이버펑크 신스 + 이호(二胡) 같은 활 소리 신스, 밤의 수직 교전 | 140 | 2차 |
| `BGM_MAP_KENYA` | 케냐 — 대지구대 | 황금 사바나. 큰 손북·셰이커 폴리리듬 + 낮은 현악, 먼지 구름 | 132 | 2차 |
| `BGM_MAP_SPACE` | 우주 | 무중력. 넓은 신스 패드 + 펄스 베이스, 금속성 타격. 세라크 갈래와 같은 계열 | 130 | **1차** |
| `BGM_MATCH_POINT` | 팀전 매치 포인트(3:3 이후 마지막 판) · 서든데스 | 모든 맵 공통. 현악 오스티나토 + 큰 북이 더해진 최고 긴장 | 145 | **1차** |

- **적응형 음악은 매치 포인트·서든데스 한 곳만** ([11 §11.5](11_art_audio_direction.md) "서든데스에만 적용"을 그대로). 맵 곡에서 `BGM_MATCH_POINT` 로 2초 크로스페이드.
- 레이스 모드 곡(드럼앤베이스 150~174 BPM)은 레이스 모드 구현 때 추가 — 지금은 목록에 없음.

## 22.4 결과 · 스팅어 (짧은 효과 음악)

| ID | 언제 | 분위기 | 길이 | 우선 |
|---|---|---|---|---|
| `STG_ROUND_START` | 팀전 판 시작 / 카운트다운 끝 "GO" | 북 한 번 + 금관 짧게 | 3초 | **1차** |
| `STG_ROUND_WIN` | 판 승리 | 밝은 금관 상승 | 4초 | **1차** |
| `STG_ROUND_LOSE` | 판 패배 | 낮은 현악 하강 | 4초 | **1차** |
| `STG_VICTORY` | 경기 승리 · 시나리오 미션 성공 | 메인 테마 끝 소절, 승리감 | 10초 | **1차** |
| `STG_DEFEAT` | 경기 패배 · 시나리오 미션 실패 | 무거운 피아노 + 패드, 씁쓸하지만 다시 하고 싶게 | 8초 | **1차** |
| `BGM_RESULTS` | 결과 화면 (스팅어 다음 이어짐) | 차분한 신스 + 가벼운 비트. 점수·보상 표를 읽는 시간 | 2:00 루프 | **1차** |

- 스팅어는 생성 후 앞뒤를 잘라 씁니다. AI 생성기는 10초 미만을 잘 못 만들어서, **20~30초로 뽑고 가장 좋은 구간을 잘라냅니다.**

## 22.5 시나리오 모드 — Season 3 · 13 Episodes

이야기 흐름은 [19 §19.3](19_scenario_mode.md), 연출 단계는 [19 §19.4](19_scenario_mode.md) 기준입니다.
**이야기 장면(브리핑·도입 컷신·성공 컷신)은 영화 음악**, **미션은 게임 음악**입니다. 컷신 → 미션으로 넘어갈 때 카메라가 이어지는 1.6초(`SCN_CINE_BLEND_SEC`)와 같은 길이로 크로스페이드합니다.

### 공통 화면

| ID | 쓰는 곳 | 분위기 | 템포 | 우선 |
|---|---|---|---|---|
| `BGM_SCN_SELECT` | 지원 부대 선택 · Season/Episode 선택 | 군악 행진 느낌의 작은 북 + 낮은 금관, 메인 테마 조각. 결의 | 90 | **1차** |
| `BGM_SCN_BRIEFING` | 브리핑 (대사 + 목표·아군·맵) | 작전실. 째깍이는 신스 펄스 + 낮은 패드, 무전 대사 밑에 깔리게 아주 조용히 | 80 | **1차** |

### 미션 곡 (루프)

| ID | 쓰는 Episode | 분위기 | 템포 | 우선 |
|---|---|---|---|---|
| `BGM_SCN_TRAINING` | S1 E1 비행 훈련 | 맑은 하늘, 첫 비행의 설렘. 가벼운 신스 아르페지오 + 어쿠스틱 기타, 위협 없음 | 110 | **1차** |
| `BGM_SCN_RIVALS` | S1 E2 첫 출격 · E3 런던 침투 | 라이벌 부대전. 군대식 록 드럼 + 금관, 젊은 패기 | 135 | **1차** |
| `BGM_SCN_RESCUE` | S1 E4 제인 구출 | 시간에 쫓김 + 배신의 아픔. 사바나 타악 위에 슬픈 현악 멜로디 | 140 | 2차 |
| `BGM_SCN_DUEL` | S1 E5 상하이 결투 (RAVEN 1대1) | 1대1 결투. 일렉 기타 대 오케스트라가 주고받는 형식 | 145 | 2차 |
| `BGM_SCN_INVASION` | S2 E6 첫 접촉 (생존) · E7 합동 편대 | 압도적 침공. 세라크 드론 + 지구 금관이 맞서는 하이브리드 | 138 | 2차 |
| `BGM_SCN_DEFENSE` | S2 E8 방어선 | 버티기. 반복 오스티나토, 점점 쌓이는 북 — 잭이 처음 지휘하는 무게 | 132 | 2차 |
| `BGM_SCN_BOSS_VARKAS` | S2 E9 궤도 결전 (총사령관) | 대형 보스. 가사 없는 합창 같은 패드 + 세라크 금속 타격 + 메인 테마 금관 | 145 | 2차 |
| `BGM_SCN_DEEPSPACE` | S3 E10 도약 회랑 · E11 궤도 방공망 | 적의 영토 깊숙이. 차가운 우주 앰비언트 + 빠른 펄스, 외로움과 결의 | 130 | 3차 |
| `BGM_SCN_BOSS_KEEPER` | S3 E12 제인의 선택 (KEEPER) | 비극적 보스. 전투 리듬 위에 제인 테마 피아노가 겹침 | 140 | 3차 |
| `BGM_SCN_FINAL_FLIGHT` | S3 E13 마지막 비행 | 모든 갈래가 합쳐지는 최종곡. 메인 테마 최대 편성, 마지막에 피아노만 남음 | 150 | 3차 |

### 컷신 곡 (영화식, 루프 안 함 · 60~120초)

컷신마다 곡을 따로 만들면 26곡이 넘습니다. **감정 전환점 8곳**만 전용 곡을 두고, 나머지 도입·성공 컷신은 그 Season의 미션 곡을 조용한 버전(같은 곡 −10 dB, 고음 깎기)으로 씁니다.

| ID | 장면 | 분위기 | 우선 |
|---|---|---|---|
| `BGM_CUT_DAWN` | S1 E1 도입 — 교관 제인과 첫 비행 | 희망. 피아노 + 따뜻한 현악, 새벽 활주로 | **1차** |
| `BGM_CUT_AMBUSH` | S1 E3 성공 컷신 — 매복, 제인이 대신 맞고 포로 | 충격. 갑자기 끊기는 음, 낮은 현악 트레몰로 | 2차 |
| `BGM_CUT_BETRAYAL` | S1 E4 브리핑 — 다니엘·헬라 망명이 드러남 | 배신. 불안한 첼로, 어긋난 화음 | 2차 |
| `BGM_CUT_SKY_SPLITS` | S1 E5 끝 — 하늘이 갈라지고 외계 함선 | 경외와 공포. 세라크 드론이 처음 등장, 점점 커지는 굉음 | 2차 |
| `BGM_CUT_CONFESSION` | S2 E7 귀환길 — 제인의 고백 | 사랑. 피아노 독주 + 첼로, 조용한 밤하늘 | 2차 |
| `BGM_CUT_IRONSIDE` | S2 E9 끝 — IRONSIDE 전사, 잭에게 부대장을 맡김 | 애도와 계승. 군악 트럼펫 독주(진혼곡) + 현악 | 2차 |
| `BGM_CUT_FAREWELL` | S3 E12 — "사랑해. 무전 끊을게." | 비극. 제인 테마 피아노, 마지막 음을 길게 | 3차 |
| `BGM_CUT_REQUIEM` | S3 E13 도입(우주 장례) · 엔딩 · 크레디트 | 장례 → 엔딩. 진혼 현악에서 메인 테마로 상승, "그분은 아직 오는 중"에서 세라크 드론 한 번 | 3차 |

---

## 22.6 생성 도구와 비용 · 라이선스

| | **Suno** (원래 계획) | **ElevenLabs Music** (`AI_BGM` 에 연결됨) |
|---|---|---|
| 자동화 | ❌ 공식 API 없음 — **사용자가 suno.com 에서 직접 생성·다운로드**. 비공식 래퍼는 약관 위반 | ✅ `AI_BGM` 의 `src/audio/generator.py` (`music.compose`) + `.env` 키가 이미 있음 → **Claude 가 직접 생성 가능** |
| 품질 | 장르곡·멜로디 강함 | 시네마틱·연주곡에 무난 (직접 비교 필요) |
| 게임 상업 이용 | 유료(Pro/Premier) 구독 중 만든 곡은 상업 이용 가능(비디오 게임 포함)으로 안내됨. 무료 플랜 곡은 불가 | 약관상 "Studio Games" 는 Enterprise 전용이지만, **인디 게임**(게임 매출 50만 달러 미만 · 개발사 게임 매출 연 100만 달러 미만)은 Studio Games 에서 제외됨. 기준을 넘으면 60일 안에 상위 플랜 필요 |
| 주의 | 2026-09 약관 개정 뒤 **공식 다운로드 곡만 상업 이용, 월 다운로드 한도(Pro 20 · Premier 60)** 라는 2차 보도가 있음 — 미확인. 이 계획의 1차 곡만 18곡 | 분당 과금. 시안을 여러 번 버리면 비용이 쌓임 → **30초 시안으로 방향을 먼저 정함** |

⚠️ 위 약관 내용은 **2026-12-08 웹 검색 결과**이며 단정할 수 없습니다 (CLAUDE.md 규칙 4). 출시 전 생성 당시의 플랜·약관을 직접 확인하고, 플랜 증빙(영수증·생성 기록)을 남겨 두십시오. AI 생성 음악은 저작권 보호를 받지 못할 수 있습니다(남이 같은 곡을 써도 막기 어려움).

출처: [Suno — What is commercial use?](https://help.suno.com/en/articles/9601985) · [ElevenLabs — Eleven Music 약관](https://elevenlabs.io/eleven-music-model-specific-terms) · [ElevenLabs Music API](https://elevenlabs.io/music-api)

### 분량

| 단계 | 곡 수 | 최종 분량 (대략) |
|---|---|---|
| 1차 (지금 화면이 있는 것) | 루프 11 · 스팅어 5 · 정해진 길이 1 · 컷신 1 = **18곡** | 약 28분 |
| 2차 | 맵 4 · 미션 5 · 컷신 5 = **14곡** | 약 30분 |
| 3차 | 미션 3 · 컷신 2 = **5곡** | 약 11분 |
| **합계** | **37곡** | **약 69분** (시안 2~3개씩이면 생성량은 그 2~3배) |

## 22.7 게임 연결 (설계만 — 생성 후 구현)

- **곡 목록 CSV `DT_Music`** — `MusicId, Asset, Loop, VolumeDb, FadeInSec, FadeOutSec`. 화면 → 곡 매핑도 CSV (`DT_Map.MusicId`, `DT_Scenario` 에 `MusicMission`·`MusicIntro`·`MusicOutro` 열). 코드는 ID만 읽습니다 (P5).
- **재생기 하나** (`UFPGMusicSubsystem`, 게임 인스턴스 하위) — 화면이 바뀌어도 끊기지 않게 레벨 밖에서 재생. 같은 곡이면 이어서, 다른 곡이면 크로스페이드.
- **덕킹** — 무전 자막이 뜨는 동안 −6 dB (`MUSIC_DUCK_DB`, `DT_CombatTuning`).
- **음악 볼륨 설정** — 지금 "M2 에 연결"로 남아 있는 홈 화면 사운드 탭의 음악 볼륨을 이 재생기에 연결 (D-28 미결정 ③, D-41).

## 22.8 프롬프트 (영문 — 생성기에 그대로 넣는 문장)

모든 프롬프트 끝에 공통 꼬리말을 붙입니다:
`, instrumental only, no vocals, no lyrics, video game soundtrack, clean mix, high quality`
루프 곡에는 추가로: `, steady energy throughout, seamless loop, no fade out, no big ending`

Suno 에서는 아래 문장을 **Style** 칸에, 제목은 ID 를 넣고 **Instrumental** 을 켭니다.

### 메뉴

| ID | 프롬프트 |
|---|---|
| `BGM_TITLE` | epic cinematic main theme for an aerial combat game, starts with soft synth pads and distant timpani, builds into a heroic brass melody over driving strings and a pulsing synthwave bassline, D minor, 100 BPM, sense of sky, speed and destiny |
| `BGM_HOME` | mid-tempo synthwave, warm analog synth pads, punchy retro drums, gentle arpeggiated lead, nighttime airfield before takeoff, hopeful and cool, 105 BPM, unobtrusive enough to loop for minutes |
| `BGM_LOBBY` | minimal ambient electronic loop, soft sidechained pads, light downtempo beat, very sparse melody, calm waiting-room focus, 90 BPM, low energy, background music |
| `BGM_TEAM_DRAFT` | tension-building pre-match countdown music, exactly one minute, starts with a ticking synth pulse and low drone, layers of drums and rising strings are added every fifteen seconds, peaks with full percussion in the final ten seconds, ends on a sharp hit, 120 BPM |

### 맵

| ID | 프롬프트 |
|---|---|
| `BGM_MAP_SEOUL` | high-energy aerial battle track, industrial rock guitars and electronic drums, bright synth lead, Korean traditional janggu-style percussion patterns blended into the groove, fast chase over river bridges, autumn colors, 140 BPM |
| `BGM_MAP_LONDON` | dark aerial battle track, gritty British rock guitar riffs, staccato string ostinato, heavy electronic drums, foggy rainy city atmosphere, tense and moody, 135 BPM |
| `BGM_MAP_NEWYORK` | aggressive aerial battle track, funk rock guitar riffs, punchy brass stabs, big breakbeat drums, sunset over steel skyscrapers, confident urban energy, 138 BPM |
| `BGM_MAP_SHANGHAI` | cyberpunk aerial battle track, neon synth leads, a bowed two-string fiddle melody played on synth, pounding electronic drums, vertical dogfight between glowing night towers, 140 BPM |
| `BGM_MAP_KENYA` | aerial battle track with large hand drums and shaker polyrhythms, low driving strings, warm golden savanna and dust clouds, rhythmic and earthy, 132 BPM |
| `BGM_MAP_SPACE` | space combat track, vast synth pads, pulsing sequenced bass, metallic percussion hits, zero-gravity atmosphere, cold and dangerous, 130 BPM |
| `BGM_MATCH_POINT` | final-round climax music, relentless string ostinato, huge taiko-style drums, distorted bass, rising tension that never resolves, everything on the line, 145 BPM |

### 결과 · 스팅어 (20~30초로 뽑아 잘라 씀)

| ID | 프롬프트 |
|---|---|
| `STG_ROUND_START` | short game start stinger, one big drum hit followed by a bold brass blast, energetic, 3 seconds |
| `STG_ROUND_WIN` | short round victory stinger, bright rising brass fanfare with cymbal swell, triumphant, 4 seconds |
| `STG_ROUND_LOSE` | short round loss stinger, low descending strings and a soft drum hit, disappointed but not tragic, 4 seconds |
| `STG_VICTORY` | match victory fanfare, heroic brass and strings resolve to a major chord, timpani roll, proud and triumphant, 10 seconds |
| `STG_DEFEAT` | match defeat stinger, slow heavy piano chords over a dark pad, bittersweet, motivating to try again, 8 seconds |
| `BGM_RESULTS` | calm results screen music, soft synth chords, light electronic beat, relaxed and reflective after a battle, 95 BPM |

### 시나리오

| ID | 프롬프트 |
|---|---|
| `BGM_SCN_SELECT` | military march, snare drum rolls, low noble brass carrying a heroic theme fragment, resolve before a long campaign, D minor, 90 BPM |
| `BGM_SCN_BRIEFING` | quiet military briefing room underscore, ticking synth pulse, low sustained pads, subtle tension, very sparse so dialogue sits on top, 80 BPM |
| `BGM_SCN_TRAINING` | light adventurous flight training music, clear sky, sparkling synth arpeggios and acoustic guitar, gentle drums, first flight excitement, no danger, 110 BPM |
| `BGM_SCN_RIVALS` | military rock battle music, marching rock drums, electric guitars and heroic brass, youthful bravado, rival squadron dogfight, 135 BPM |
| `BGM_SCN_RESCUE` | urgent rescue mission music, driving hand drums over a sorrowful string melody, racing against time, betrayal and resolve, 140 BPM |
| `BGM_SCN_DUEL` | one-on-one aerial duel music, call and response between a screaming electric guitar and a full orchestra, intense rivalry, 145 BPM |
| `BGM_SCN_INVASION` | alien invasion battle music, deep dissonant alien drones and metallic hits clash against heroic human brass and strings, overwhelming odds, 138 BPM |
| `BGM_SCN_DEFENSE` | holding-the-line defense music, repeating string ostinato, drums that keep building layer by layer, the weight of first command, 132 BPM |
| `BGM_SCN_BOSS_VARKAS` | epic boss battle music, wordless choir-like synth pads, alien metallic percussion, massive heroic brass theme fighting back, 145 BPM |
| `BGM_SCN_DEEPSPACE` | deep space infiltration music, cold ambient synth textures over a fast pulsing bass, lonely and determined, far from home, 130 BPM |
| `BGM_SCN_BOSS_KEEPER` | tragic boss battle music, driving battle rhythm with a sad solo piano melody layered on top, love and sacrifice, 140 BPM |
| `BGM_SCN_FINAL_FLIGHT` | final mission climax, the full heroic main theme with brass, strings, choir-like pads and huge drums, alien drones underneath, everything at stake, ends with a lone piano, D minor, 150 BPM |
| `BGM_CUT_DAWN` | hopeful cinematic underscore, warm piano and soft strings, sunrise over a military runway, a young pilot's first flight with his instructor, 70 BPM |
| `BGM_CUT_AMBUSH` | shocking cinematic moment, music cuts off abruptly, then low string tremolo and a heartbeat-like drum, loss and disbelief |
| `BGM_CUT_BETRAYAL` | cinematic betrayal underscore, uneasy solo cello, slightly detuned dissonant harmonies, trust broken, 65 BPM |
| `BGM_CUT_SKY_SPLITS` | cinematic awe and terror, the sky tears open, deep alien drones slowly swell into a massive roaring crescendo, otherworldly and unstoppable |
| `BGM_CUT_CONFESSION` | intimate romantic underscore, solo piano with a gentle cello, quiet night sky after battle, a confession of love, 62 BPM |
| `BGM_CUT_IRONSIDE` | military funeral elegy, solo trumpet lament over slow strings, a commander's last words, honor and passing of duty, 60 BPM |
| `BGM_CUT_FAREWELL` | heartbreaking farewell, fragile solo piano, a final goodbye over the radio, the last note held and fading into silence, 58 BPM |
| `BGM_CUT_REQUIEM` | space funeral requiem that rises into the heroic main theme for the ending credits, slow strings building to full orchestra, a brief ominous alien drone at the very end, D minor to F major |

---

## 22.9 아직 안 정한 것

1. **생성 도구** — Suno(사용자가 직접) / ElevenLabs(Claude 가 `AI_BGM` 으로 직접) / 둘 다(시안은 ElevenLabs, 최종은 Suno)
2. 격납고·설정 화면 전용 곡을 둘지 (지금은 홈 곡 공유)
3. 맵 곡을 모드별로 다르게 할지 (지금은 맵당 1곡)
4. 컷신 곡 8곳 외의 도입·성공 컷신을 미션 곡 조용한 버전으로 둘지, 전용 곡을 늘릴지
5. 레이스 모드 곡 (모드 구현 때)
6. 메인 테마 멜로디를 사람(외주)에게 받아 AI 곡의 기준으로 쓸지
