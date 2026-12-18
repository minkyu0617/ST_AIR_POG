# 2026-12-18 긴급 위협 경보 — "Warning" × 3 → 위협 종류 음성 + 가장자리 빨간 필터 (D-75)

## 요청

> 적 전투기 혹은 미사일이 다가오고 있으면 경고 알림이 뜨면서 목소리로 "Warning" 3회 후 어떤 경고인지 말하도록 해줘.
> 영화에서 우주영화나 전쟁영화에서처럼 긴급한 상황에 대해 경고 하는듯한 느낌을 넣고 싶은거야.

> 화면도 빨간 필터감으로 경고 알림에 맞춰 깜빡이게 해줘. 빠르지 않고 천천히 목소리에 맞춰 연출하되 화면을 가리는 것이 아닌
> 중앙화면은 잘 보이게 유지하고 가장자리일수록 빨간필터감이 잘보이게 투명도를 그라데이션으로 조정해줘.

## 한 것

### 1. 위협 판정 — 가장 급한 한 가지 (`FPGThreat::Sense`)

| 순위 | 위협 | 조건 | 음성 |
|---|---|---|---|
| 1 | 미사일 접근 | 표적이 나이고 표적을 놓치지 않은 유도탄 (`AFPGProjectile::GetTarget`) | "Missile incoming!" |
| 2 | 록온·조준 당함 | 서버가 건 W1(록온)·W2(조준) 경고 (`UFPGLoadoutComponent::GetWarnings`) | "Enemy lock detected!" |
| 3 | 적기 접근 | 1.5 km 안 · 25 m/s 넘게 거리가 줄어듦 · 적 기수가 나를 60° 안으로 향함 · **우리 팀 레이더에 잡힌 적만**(D-40 스텔스를 소리로 들키지 않게) | "Enemy aircraft approaching!" |

대장이 말한 "적 전투기 / 미사일" 두 가지 사이에 **록온**을 넣었습니다 — 미사일이 날아오기 직전 단계라 영화식 긴장에 맞고,
이미 게임에 록온 경고(W1)가 있어서 판정이 확실합니다.

### 2. 음성 순서 (`FFPGThreatAlert` — 순수 상태 기계, 자동 테스트 5개)

```
0초 "Warning!"   0.8초 "Warning!"   1.6초 "Warning!"   2.3초 "Missile incoming!"
```

처음엔 1초 간격(종류는 3초)으로 했는데, 로컬 자동 경기에서 유도탄(초속 450 m, 보통 1~2초 비행)이 종류를 말하기 전에 맞거나 빗나가
"Missile incoming" 이 한 번도 안 나와서 0.8초·0.7초로 줄였습니다(대장 결정 카드: 0.8초 / 1초 그대로 / 미사일만 Warning 1번).

- 경고 중 더 급한 위협이 생기면 **마지막 한 마디만** 바뀜 (예: 접근 경고 중 미사일 → 3초에 "Missile incoming"). 처음부터 다시 세지 않습니다.
- 위협이 **0.6초 넘게 사라지면 남은 말 취소** — 피한 미사일을 2초 뒤에 외치지 않게.
- 같은 위협은 **3초 동안 사라졌다 돌아와야** 다시 외침 + 종류별 최소 간격(미사일 4초 · 록온 8초 · 접근 15초) — 교전 중 계속 떠들지 않게.
- 미사일을 외쳤으면 이어지는 록온은 따로 외치지 않음(이미 더 급한 걸 말함).
- 말하는 동안 기존 미사일 경보음 루프를 ×0.4 로 낮춰 목소리가 묻히지 않게.
- 격추·관전·기체 교체 때 바로 조용.

### 3. 화면

**가장자리 빨간 필터** (`PaintThreatEdge`)
- 흰색+알파 그라데이션 텍스처(256², 런타임 생성)를 화면 전체에 늘려 빨갛게 칠함 → 화면 비율대로 **타원형**.
- 가운데(가로·세로 반지름의 **42% 안**)는 **완전히 투명**, 바깥으로 갈수록 진해지고 **모서리가 가장 진함**. 최대 불투명도 0.55.
- **음성과 같이 천천히**: 말 한 마디마다 0.18초에 차오르고 다음 말 직전까지 코사인으로 천천히 빠짐(약 0.6초) — 0.8초에 한 번 "쿵… 쿵… 쿵…".
  종류 한 마디는 1.8초 동안 빠짐. 말 사이에도 아주 옅게(12%) 남겨 긴장 유지.
- 경보가 끝나도 위협이 남아 있으면 **2초 주기 느린 숨쉬기**(22%~45%), 위협이 사라지면 0.8초에 꺼짐.
- 미사일은 진한 빨강, 록온·접근은 살짝 주황 기운(그래도 빨간 필터로 읽히게).

**WARNING 판** (`PaintThreatBanner`) — 아래 가운데(HP 바 위), 가운데 투명 타원 밖. 처음엔 위쪽에 뒀으나 로컬 촬영에서 방위 테이프·롤 아크와 겹쳐 옮김
- 큰 **WARNING** + 양옆 경고 빗금, 글자 색도 음성에 맞춰 밝아졌다 어두워짐
- "Warning" **칸 3개** — 말할 때마다 하나씩 켜짐
- 영어 종류(MISSILE INCOMING …) + 한국어 부제(미사일 접근 — 플레어로 회피 …)

경보 판이 떠 있는 동안 기존 아래 경고 문구(록온·조준)와 미사일 접근 막대는 이 판이 대신합니다(미사일이면 부제에 남은 거리 + 판 아래 접근 막대). 방향 화살표·경보음은 그대로.

### 4. 음성 파일 — 🟡 임시

| 파일 | 내용 | 길이 |
|---|---|---|
| `SourceArt/Audio/SFX/Voice/S_FPG_VO_Warning.wav` | "Warning!" | 0.65초 |
| `S_FPG_VO_Missile_Incoming.wav` | "Missile incoming!" | 1.1초 |
| `S_FPG_VO_Enemy_Lock.wav` | "Enemy lock detected!" | 1.5초 |
| `S_FPG_VO_Enemy_Approaching.wav` | "Enemy aircraft approaching!" | 2.0초 |

- 만든 방법: 오픈소스 TTS **Piper** + **LibriTTS 음성(CC BY 4.0)** 의 여성 화자 372(음높이가 일정하고 잡음이 적은 화자를 자동으로 골랐음) →
  조종석 무전 느낌 후처리(ffmpeg: 220 Hz~7 kHz 대역, 2.5 kHz +4 dB, 압축 4:1, 28 ms 짧은 반향, 리미터 −1 dB) → 44.1 kHz 스테레오.
- **최종 음성이 아닙니다.** 성우 녹음이나 상업 이용이 되는 생성 음성(ElevenLabs 등, 약관 확인)으로 **같은 파일 이름에 덮어쓰고** `Tools/import_sfx.ps1` 만 다시 돌리면 됩니다.
  CC BY 4.0 이라 그대로 출시하려면 크레딧 표기가 필요합니다.

### 5. 수치 (`DT_CombatTuning.csv`, 재컴파일 없이 조정)

`THREAT_WARNING_COUNT 3` · `THREAT_WARNING_GAP_SEC 0.8` · `THREAT_CALLOUT_GAP_SEC 0.7` · `THREAT_CALLOUT_HOLD_SEC 1.8` · `THREAT_ABORT_GRACE_SEC 0.6`
· `THREAT_REARM_SEC 3` · `THREAT_COOLDOWN_{MISSILE 4, LOCK 8, APPROACH 15}_SEC` · `THREAT_EDGE_MAX_ALPHA 0.55`
· `THREAT_APPROACH_RANGE_M 1500` · `THREAT_APPROACH_CLOSING_MPS 25` · `THREAT_APPROACH_CONE_DEG 60`

## 코드

| 파일 | 내용 |
|---|---|
| `Source/FPG/Gameplay/FPGThreatAlert.{h,cpp}` | 위협 종류 · 연출값(CSV) · 경보 순서 상태 기계 · 판정 |
| `Source/FPG/Gameplay/Tests/FPGThreatAlertTest.cpp` | `FPG.Gameplay.ThreatAlert.Sequence/Escalate/Abort/Rearm/Approach` |
| `Source/FPG/Flight/FPGAircraftAudio.*` | `TickThreatAlert` — 조종석일 때 판정 → 음성 재생, 경보음 낮추기 |
| `Source/FPG/UI/FPGHudCombat.cpp` · `FPGHudWidget.h` | 경보 상태 읽기 · `PaintThreatEdge` · `PaintThreatBanner` · 그라데이션 텍스처 |
| `Source/FPG/Core/Audio/FPGSounds.h` | `Voice` 폴더 4개 (효과음 목록 44 → 48) |
| `Source/FPG/Gameplay/FPGMatchDirector.cpp` | `-FPGHudShot` 에 `HUD_08B_THREAT_WARNING` 촬영 추가 |
| `Tools/import_sfx.py` | `Voice` 폴더 안내 |

## 확인

- 클라우드: 데이터 검사(`Tools/validate_data.py`) 전 규칙 통과. 상태 기계는 테스트 시나리오를 손으로 따라가 확인(UE 없음).
- 로컬 PC (1차, 원격 세션): 빌드 통과(컴파일 오류 없음) · `import_sfx.ps1` 48/48(기존 44개 uasset 도 다시 저장돼 되돌림 — 이번 일과 무관) · **자동화 테스트 56개 전부 통과** · `-HudShot` 3장 → `SourceArt/ThreatAlert/`
  (록온 당함 WARNING/ENEMY LOCK DETECTED · 미사일 MISSILE INCOMING · 세 번째 Warning 직후) — 가장자리만 빨갛고 가운데 조준선·피치 사다리는 맑음.
  자동 경기(서울) 효과음 집계: `VO_Warning 12 · VO_Enemy_Lock 1 · VO_Enemy_Approaching 1 · VO_Missile_Incoming 0`.
- 1차에서 본 문제 → 고침: ① 판이 위쪽 방위 테이프에 겹치고 한글 줄이 롤 아크에 닿음 → 아래 가운데로 ② 미사일 종류 음성 0번 → 간격 0.8/0.7초.
- 로컬 PC (2차): 빌드·**테스트 56개 전부 통과**(컴파일 오류 없음) · `-HudShot` 3장 덮어씀 — 판이 1600×900 기준 가로 600~1000 · 세로 648~782,
  HP 바(약 50 px 아래)·무장 칸(150 px 오른쪽)·피치 사다리(120 px 위)·방위 테이프와 안 겹침. 미사일이면 판 안에 "미사일 접근 200 m — 플레어로 회피" + 접근 막대, 아래 따로 뜨던 경고 문구는 경보 중 사라짐.
  자동 경기(서울) `VO_Warning 20 · VO_Enemy_Lock 1 · VO_Enemy_Approaching 3 · VO_Missile_Incoming 0` — 봇이 이 판에서 유도 미사일을 쓰지 않음(격추 전부 기총, 나에게 쏜 건 실험실 플레어 항목 한 발뿐). `Missile_Warning_Loop` 은 이름과 달리 록온·조준 경고 때 울리는 소리.
  남은 것: 판이 3인칭 시점 내 기체 뒷부분을 조금 가림(반투명이라 비침) · 아군 현황 카드와 겹침은 혼자 비행 촬영이라 미확인 · 자동 경기에서 미사일 음성을 세려면 실험실에 "봇이 나에게 유도 미사일, 플레어 없이 2.3초 이상" 항목 추가 필요(안 넣음).

## 남은 것

- 최종 음성 · 음성 언어(영어/한국어) 설정 · "Pull up"(지면 충돌)·"Fuel low" 같은 다른 경보
- 관전·아군 시점 화면에는 경보 없음(내 기체만)
- 직접 해 보고: 접근 경고가 너무 잦은지(1.5 km·15초), 빨간 필터 세기(0.55)·속도(1초)
