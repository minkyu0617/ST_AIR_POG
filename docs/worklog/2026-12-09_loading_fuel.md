# 2026-12-09 로딩 화면 그림 · 연료 게이지 로딩바 (D-58)

## 요청
대장 (부팅 화면 캡처 첨부): "로딩 화면에도 이미지가 나왔으면 좋겠어. 로딩화면을 3번 이미지 기준으로 구성해줘.
그리고 로딩바가 연료 충전처럼 하단에 표기되게 해줘."
3번 = 타이틀 시안 ③ 새벽 이착륙장 (D-56 의 DAWN 그림).

## 한 일
| 화면 | 언제 보이나 | 바뀐 점 |
|---|---|---|
| Windows 스플래시 `Content/Splash/Splash.bmp` | 실행 직후 창이 뜨기 전 | 새벽 그림 + 위 가운데 제목 (`py Tools/make_splash.py`) |
| 부팅 화면 `Source/FPGStartup` (MoviePlayer) | 엔진 초기화 중 (요청 캡처의 그 화면) | 새벽 그림 + 위 가운데 금속색 제목 + 아래 어둡게 + **연료 게이지** |
| 맵 로딩 화면 `UFPGLoadingWidget` | 맵 생성·셰이더 준비 중 | 벡터 하늘 대신 새벽 그림 + 위아래 어둡게, 진행 막대 → **연료 게이지** (맵 이름·팁·단계 문구 그대로) |

- 연료 게이지 그리기는 `Source/FPG/UI/FPGFuelGaugePaint.h` 하나 (SlateCore 만 사용 — 부팅 모듈이 상대 경로로 include).
  FUEL 라벨 · 단계 문구 · % / E [칸 40개] F / 1/4 눈금. 채운 칸 주황 → 금색 → 민트, 맨 앞 칸 숨쉬기, 흐르는 빛 띠.
- 부팅 화면 그림은 `.uasset` 을 못 읽는 시점이라 `Content/Splash/BootArt.png` 를 직접 읽음 (`make_title_art.py` 가 DAWN 과 같이 씀).
  패키징용 `DefaultGame.ini` `+DirectoriesToAlwaysStageAsUFS=(Path="Splash")`.
- 부팅 화면 촬영 `Tools/capture_boot.ps1` — `-FPGBootHold=<초>` 로 붙잡고 창 영역을 캡처 (`FPG_Boot_<n>.png`).
  맵 로딩은 기존 `Tools/capture_loading.ps1`.

## 확인
- 빌드 성공, 자동화 테스트 43개·데이터 검증 통과, 부팅 화면 2장·서울 맵 로딩 2장 촬영해 눈으로 확인.

## 남은 일
- 부팅 진행률은 **시간 추정**(엔진이 진행 정도를 안 알려 줌) — 95% 근처에서 넘어갈 수 있음.
- 모든 맵이 같은 새벽 그림 — 맵별 그림을 만들지 결정 필요.
- 그림은 D-56 과 같은 임시본(시안 확대).

## 추가 — 제목 배열 · 문양
대장 (시안 첨부): "타이틀 배열은 이런 식이었으면 좋겠고, 저 문양도 넣어줘."
- 부팅 화면: 위 가운데 **문양**(날개 달린 별) + 제목 두 줄 "LEGEND OF THE" / "AIR FORCE"(둘째 줄 더 크게). Windows 스플래시도 같은 배치.
- 문양 PNG `Content/Splash/Emblem.png` 는 `py Tools/make_emblem.py` 로 만듦 — 타이틀 화면(`FPGTitleWidget.cpp` "2) 엠블럼")과 같은 좌표·색. 도안을 바꾸면 둘 다 고치고 다시 돌릴 것.
- 맵 로딩 화면은 맵 이름이 제목 자리라 그대로 둠.

## 추가 — 시나리오 Season 2 → 3 로딩 화면 (D-59)
대장: "4번은 시나리오모드에서 2막에서 3막 넘어갈 때 로딩화면으로 사용하면 좋을 거 같아. 그것도 개발해줘."
- 2막 → 3막 = Season 3 첫 에피소드 「도약 회랑」(`SC_A3_M1`). 이 에피소드 로딩 화면이 4번 우주 이착륙장 그림으로 바뀜.
- 위 가운데 시즌 표지: 금색 "SEASON 3" + 줄 + 「그분이 오기 전에」. 아래 큰 제목 = 에피소드 이름, 부제 "Season 3, Episode 1 · 우주".
- 어떤 에피소드에 어떤 그림을 쓸지는 `Config/DataTables/DT_Scenario.csv` 의 새 열 `LoadingArt`(BATTLE·DAWN·SPACE). 데이터 검사 E10·자동 테스트가 값 확인.
- 촬영: `.\Tools\capture_loading.ps1 -Maps MAP_SPACE -Mission SC_A3_M1` (`-FPGLoadingMission=`).
- 확인: 빌드 성공 · 데이터 검사 통과 · 자동화 테스트 43개 통과 · 촬영 확인.
- 남은 일: Season 1 → 2 전환 그림은 없음(미결정).

## 수정 — 시즌 전환 로딩 화면 다듬기 (D-59)
대장 피드백: 시즌 제목을 아래로 · 왼쪽 아래 Season 3 중복과 "우주" 삭제 · 에피소드 제목 「도약 회랑」을 잘 보이게 · 폰트 변경 · 왼쪽 위 "새 시즌" 삭제.
- 시즌 표지("SEASON 3" + 「그분이 오기 전에」)를 화면 31% 높이로 내림, 시즌 제목 폰트 Noto Sans KR Bold.
- 왼쪽 아래: 금색 "EPISODE 1" + 큰 「도약 회랑」(Black Han Sans · 검은고딕), 부제 없음. 왼쪽 위 표지 없음.
- 폰트 파일 `Content/Fonts/` (SIL OFL 1.1) — 출시 전 OFL 전문·크레딧 고지 필요 (`Content/Fonts/README.md`).
- 확인: 빌드 · 데이터 검사 · 자동화 테스트 43개 통과 · 촬영 확인.
