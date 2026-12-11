# 2026-12-09 타이틀(초기) 화면 재구성 (D-56)

## 요청
대장: "초기화면 몇가지 시안 만들어봤어. 이런 구성으로 초기화면 다시 구성해줘." + 시안 4장
(원본 보관: `SourceArt/UI/TitleMockups/`)

| 시안 | 배경 | 로고 |
|---|---|---|
| ① `mockup1_battle_short.png` | 도심 상공 공중전 | L.A.F. + LEGEND OF THE AIR FORCE 띠 |
| ② `mockup2_battle_full.png` | 같은 배경 | LEGEND / OF THE / AIR FORCE + THE ULTIMATE COMBAT FLIGHT SIMULATOR 띠 |
| ③ `mockup3_dawn_deck.png` | 새벽 이착륙장 | 엠블럼 + 금속 글자 두 줄 + 부제 |
| ④ `mockup4_space_deck.png` | 우주 이착륙장 | ③과 같은 구성 |

공통: 큰 제목 · 부제 · 아래 가운데 깜빡이는 "PRESS START TO ENGAGE" · 맨 아래 저작권 줄.

## 한 일
1. **배경 그림** — `Tools/make_title_art.py` 가 시안에서 글자 자리(제목·엠블럼·안내·저작권·이미지 생성기 반짝이 표시)를 지우고
   주변 색으로 메워 1920×1080 PNG 4장을 만듦 → `SourceArt/UI/TitleArt/`. `Tools/import_title_art.ps1` 로
   `/Game/FPG/UI/Title/T_FPG_TitleArt_{BATTLE,BATTLE_SHORT,DAWN,SPACE}` 임포트 (UI 그룹·밉 없음).
   BATTLE_SHORT 는 시안 ①에서 만든 판 — 지운 흔적이 LAF 글자 자리와 겹쳐 덜 보임.
2. **타이틀 위젯 재작성** (`Source/FPG/UI/FPGTitleWidget.*`)
   - 배경: 키아트를 화면에 꽉 차게, 25 초에 4% 천천히 다가옴. 그림이 없으면 예전 새벽 하늘.
   - 로고: 전투 = 남색 글자 + 금색 테(Roboto Black) + 남색 부제 띠, 이착륙장 = 엠블럼 + 금속색 글자 두 줄(Roboto Medium, 넓은 자간).
     줄 나눔과 약칭은 `GAME_TITLE` 에서 계산(가운데 작은 단어 OF THE → 작은 줄, 큰 단어 머리글자 → LAF). 제목을 코드에 쓰지 않음.
   - 엠블럼(`UFPGTitleDecor`): 첨탑 + 별 + 양쪽 세 깃 날개, 코드로 그린 오리지널 도안. 우주는 푸른 빛무리.
   - PRESS START: 2 초 주기 숨쉬기. 전투는 위아래 반짝이 선, 이착륙장은 서리 유리 판.
   - 저작권 줄, 오른쪽 아래 개발 빌드 표시(작게).
   - 등장: 로고·안내가 0.8 초 동안 떠오름. 키·클릭 → 0.3 초 사라짐 → 홈 (기존과 같음).
3. **설정** `Config/DefaultGame.ini`
   ```ini
   [FPG.Title]
   Style=BATTLE   ; BATTLE | DAWN | SPACE
   Logo=FULL      ; FULL | SHORT
   ```
   실행 인자 `-FPGTitleStyle=` `-FPGTitleLogo=` 가 우선. 쿠킹 목록에 `/Game/FPG/UI/Title` 추가.
4. **문자열** `Content/Strings/FPGStrings.csv`: `TITLE_TAGLINE`, `TITLE_PRESS_START`, `COPYRIGHT_NOTICE` 추가.
   시안의 "AEROCOM STUDIOS"·"2024" 는 이미지 생성기의 임시 문구로 보고 "© 2026 BS STUDIO." 로 바꿈(확인 필요).
   "(with soft pulse)" 는 연출 지시로 보고 화면에 쓰지 않음.
5. **촬영** `Tools/capture_title.ps1` (`-FPGTitleShot`) — `Saved/Screenshots/WindowsEditor/FPG_Title_<STYLE>_<LOGO>.png`.

## 확인
- 빌드 성공, `Tools/run_tests.ps1 -SkipBuild` 자동화 테스트 42개 · 데이터 검증 통과.
- 1920×1080 촬영 4장(BATTLE FULL · BATTLE SHORT · DAWN FULL · SPACE FULL) 눈으로 확인.
- 키 입력으로 홈 넘어가기는 코드 변경 없음(직접 눌러 보지는 않음).

## 남은 일 · 대장 확인
1. **배경 방향 고르기**: 전투 / 새벽 이착륙장 / 우주 → `[FPG.Title] Style` 한 줄 바꾸면 됨.
2. **로고**: FULL(LEGEND OF THE AIR FORCE 세 줄) vs SHORT(LAF). 약칭은 2026-12-04 결정대로 점 없는 LAF (시안 ①은 L.A.F.).
3. **저작권 줄** 스튜디오 표기·연도 — "BS STUDIO" 는 저장소 폴더명에서 따온 추정.
4. **부제** "THE ULTIMATE COMBAT FLIGHT SIMULATOR" — 아케이드 게임에 "SIMULATOR" 가 맞는지.
5. **최종 키아트** — 지금 배경은 시안(1408×768)을 키운 임시본이라 1080p 에서 흐리고 제목 뒤가 뭉개져 있음.
   전투 시안 기체는 F-22·F-35 와 닮아 출시 전 라이선스 확인 필요. 고해상도·글자 없는 원본이 생기면
   `SourceArt/UI/TitleArt/` 의 PNG 만 바꾸고 `import_title_art.ps1` 실행.
6. 시안의 베벨·크롬 그라데이션 글자는 글꼴 머티리얼이 있어야 해서 아직 단색 + 테두리.
7. Windows 스플래시(`make_splash.py`)·부팅 화면은 아직 예전 모양.

## 바뀐 파일
- `Source/FPG/UI/FPGTitleWidget.h/.cpp` · `Source/FPG/Modes/FPGFrontEndGameMode.cpp`(-FPGTitleShot)
- `Content/Strings/FPGStrings.csv` · `Config/DefaultGame.ini`
- `Content/FPG/UI/Title/*.uasset` · `SourceArt/UI/TitleMockups/*.png` · `SourceArt/UI/TitleArt/*.png`
- `Tools/make_title_art.py` · `Tools/import_title_art.py/.ps1` · `Tools/capture_title.ps1`
- `docs/14_open_questions.md`(D-56) · `FPG.md`

## 추가 (2026-12-09 오후) — 대장 답
- 저작권 표기: "BS STUDIO 아니고 반석엔터테인먼트" → `COPYRIGHT_NOTICE` = "© 2026 반석엔터테인먼트. ALL RIGHTS RESERVED."
- 배경: **1번(BATTLE·FULL) 우선 선택** — 설정 기본값 그대로.
- 3·4번(DAWN·SPACE)으로 나중에 바꿀 수 있으니 그림은 버리지 말 것 → `SourceArt/UI/TitleMockups`·`TitleArt` PNG 와
  `/Game/FPG/UI/Title/T_FPG_TitleArt_{DAWN,SPACE,BATTLE_SHORT}` 에셋 모두 유지. 바꿀 때는 `Config/DefaultGame.ini [FPG.Title] Style=` 한 줄.
