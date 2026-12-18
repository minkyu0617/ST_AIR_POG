# FPG — 프로젝트 인수인계 문서

> **이 문서 하나만 읽으면 프로젝트를 이어받을 수 있도록** 작성했습니다.
> 새 작업 세션(로컬 Claude Code 포함)을 시작할 때 이 파일을 먼저 여세요.
>
> 최종 갱신: **2026-12-08** · 저장소 `ST_AIR_POG` · 프로젝트 코드명 **`FPG`** · 엔진 **Unreal 5.8** · 게임 제목 **`Legend of the Air Force`** (잠정 — 상표 확인 전)

## 이름에 대해 — 먼저 읽으세요

| 구분 | 값 | 성격 |
|---|---|---|
| **프로젝트 코드명** | **`FPG`** = **F**inal **P**ilot **G**ame 🔒 | 코드 접두어·모듈명. **영구 고정, 절대 변경 없음** |
| **게임 제목** | **`Legend of the Air Force`** (2026-12-04 결정, 상표 확인 전) | 스토어·마케팅용. **`Content/Strings/FPGStrings.csv` 의 `GAME_TITLE` 한 줄**에만 있음 (D-07) |

**둘은 완전히 분리돼 있습니다.** 제목이 무엇으로 정해지든 코드는 손대지 않습니다.
제목을 코드·에셋 경로·데이터 ID에 넣지 마십시오. 제목은 **문자열 테이블과 스토어 자산에만** 존재합니다.

> 한때 제목 후보였던 `CLOUDLINE`은 **동명 국내 법인(클라우드라인㈜, 3D/VR 소프트웨어)** 발견으로 폐기됐습니다.
> 그때 접두어가 제목과 묶여 있었다면 전체 소스를 다시 손봐야 했습니다. 이 분리가 그 비용을 0으로 만듭니다.

---

## 🎯 지금 바로 할 일 (요약)

1. ~~D-01 ~ D-04 결정~~ → ✅ 2026-08-10 확정 (엔진 = **Unreal 5.8**, 아이템 키 = `Q`, 대칭 롤, 자동 스로틀)
2. ~~**M0**~~ → ✅ **2026-08-11 완료.** 엔진·VS 설치, `FPG` 프로젝트 생성·빌드·기동, Git LFS, CSV 12종, 데이터 검증 CI
3. 🔴 **M1 수직 슬라이스 착수** ← **지금 여기.** 만들 것 목록은 아래 §5

**M1이 이 프로젝트의 분기점입니다 (P1).** 손맛 검증에 실패하면 중단합니다.
**게임 제목은 기다리지 마세요.** 코드와 분리돼 있어 개발을 막지 않습니다.

---

## 1. 지금 어디까지 왔나

| 항목 | 상태 |
|---|---|
| 설계 문서 | ✅ **완료** (18종, `docs/`) |
| 프로젝트 코드명 | ✅ **`FPG` 확정** (영구 고정) |
| **M0 착수 전 결정 (D-01~D-04)** | ✅ **전부 확정** (2026-08-10) |
| **엔진** | ✅ **Unreal Engine 확정** (D-01) — 버전 **5.8** |
| **조작 스펙** | ✅ **확정** — 아이템 키 `Q` · 대칭 롤 · 자동 스로틀 (D-02~D-04) |
| 게임 제목 | 🟡 **`Legend of the Air Force`** (2026-12-04) — 상표 클리어런스 전. 바꾸려면 `GAME_TITLE` 한 줄 + `py Tools/make_splash.py` (D-07) |
| **밸런스 CSV** | ✅ **12종 배치 완료** (`Config/DataTables/`) — `DT_LevelCurve` 30행 포함 |
| **Git LFS** | ✅ **설정 완료** (`.gitattributes` + 저장소 로컬 활성화) |
| **데이터 검증 + CI** | ✅ **`Tools/validate_data.py` 13개 규칙 + GitHub Actions** |
| **개발 환경** | ✅ **VS 2022 Community + Epic Games Launcher 설치 완료** (2026-08-11) |
| **Unreal Engine 5.8** | ✅ **설치 완료** `D:\UE_5.8` |
| **`FPG` 프로젝트** | ✅ **생성·빌드·기동 확인 완료** (2026-08-11) — **M0 종료** |
| **M1 진행** | 🟡 비행 코어 · 아이템전(16종) · 봇 전투 · 코인/상점 · 기체 교체 · HUD · 실존 맵 5종 블록아웃 · **우주 맵(MAP_SPACE, D-36)** · 시작 로딩 화면 · 홈 화면(메인 메뉴) · **경기 흐름 전 단계** — 부팅 스플래시 · 타이틀 · 멀티 방 로비(오프라인) · 출발 카운트다운 · 일시정지 · 결과/다시 하기 · 보상/레벨 · 첫 출격 튜토리얼 (D-30, 2026-12-04 기준) |
| 코드 | 🟡 아이템전 한 판이 자동 테스트로 끝까지 돕니다 (`Tools/run_match.ps1`). **5:5 라운드제 팀전** (방 → 1분 출격 준비 → 7판 4선승 · 거점 골인 · 판 사이 아이템 변경 → 승리 연출 · 스탯보기, D-37) — **로컬 PC 빌드·테스트 29개·자동 경기(서울·우주) 확인 완료** (2026-12-06, `run_match.ps1 -Team`). **팀 역할 5종(센티널·레이스·헤일스톰·뱅가드·이지스: 탐지·스텔스·뱅가드만 골인·역할 무기) + MOBA 식 출격 준비 화면** (D-40, **로컬 PC 빌드·테스트 33개·출격 준비 화면 촬영·자동 경기(서울·우주) 확인 완료** 2026-12-07 — 골인 장면은 아직 미확인). **시나리오 모드 3막 12미션 뼈대** (D-42, 2026-12-07 — 라이벌 부대 HAWKS·EAGLES → 외계 세라크 침공·연합 → 세라크 본성 공격. 홈 "시나리오" 페이지 · 앞 미션 클리어로 해금 · 세이브 v5 · 브리핑/컷신 대사 · 결과 화면, 12미션 전부 자동 실행으로 끝까지 도는 것 확인 `Tools/run_scenario.ps1 -All`). **→ D-43 개편 (같은 날, 사용자 구상)**: 주인공 **잭**(2군 말단 → 1군 에이스 → 부대장 → 전사) · 교관 **제인** · HAWKS/EAGLES **1군·2군 각 5역할** · **Season 3 · 13 Episodes(5·4·4)** · 미션마다 **진급/훈장** 표시 · 대사 226줄 · 대본 [20](docs/20_scenario_screenplay.md). 새 인물 모델은 나중에. **→ D-44**: 시나리오 첫 화면에서 **지원 부대 선택** — HAWKS 를 고르면 적 EAGLES, EAGLES 를 고르면 적 HAWKS (세이브 v6, `DT_ScenarioFaction`, 문구 토큰). **→ D-45**: 새 인물 8명 **디자인 시안** (메타휴먼 프리셋 바탕, [21](docs/21_character_design.md)). **→ D-47**: 표기를 "막·미션" 대신 **Season 1, Episode 1** 로. **→ D-46**: **영화식 연출** — 컷신은 시네마 카메라·제목 카드·편대 비행, 끝나면 조종석 뒤 시점으로 부드럽게 넘어가 미션 (`run_scenario.ps1 -RealTime`). **→ D-48**: Season 1 **배신 서사** — 제인을 좋아한 작전 장교 다니엘(MIRAGE)이 질투로 경로를 넘겨 잭을 노린 매복, 제인이 대신 맞아 부상·포로, 다니엘·헬라(WREN) 망명 (대사 244줄). **→ D-49**: 침공 뒤 다니엘은 세라크와 손잡고 헬라는 그를 따름 (대사 253줄). **→ D-45 3차**: 잭 금발·제인 긴 생머리, 얼굴 기준점을 스크립트로 옮겨 윤곽 깎기, 마우스로 돌려 보는 3D 확인 페이지 (`make_cast_viewer.py`). **→ D-50 (2026-12-08)**: **`M` 전체 지도**(미니맵 레이더 표식·팀 레이더 범위·POI 고도·확대/이동) + **팀 신호**(지도 우클릭 핑 · `G` 홀드 LoL 식 휠: 공격·이동 중·지원 요청·위험 · 아군 봇 2명이 따름). **→ D-51 (2026-12-08)**: 인게임 HUD **계기형** — 속도(왼쪽)·고도(오른쪽)·방위(위) 테이프, 아래 가운데 HP 만, 무장 칸 오른쪽 아래, 고도 중복 제거, 키 안내 10초 뒤 옅게. **→ D-52 (2026-12-08)**: 조종사 **비행복·수여식 제복 3D 시안** — 메타휴먼 몸에 맞춰 블렌더로 만든 옷을 잭(LANCER)에 입혀 회전 촬영 (`Tools/metahuman/make_outfit.ps1`, 정지 메시·확인 대기). 레이스 모드·POI 는 아직 |
| 에셋 | 🟡 **프로그래머 아트** — 재질 8종(지형·기체 포함)은 `Tools/make_materials.ps1` 로 생성, **전투기 10종은 Blender 스크립트 모델 임포트 완료** (2026-12-05, D-33 — 모델이 없으면 코드 절차 메시로 대체) → **실사화 v3(세대별 형상 + 구운 텍스처)** (D-38 — 텍스처가 없으면 단색 재질로 대체) · **기체 도장 선택**(DT_Paint 6종, 모든 기체 공통, 기체 탭) · **엔진 화염·애프터버너**(출력·부스트 연동, D-39), **조종사 8명은 메타휴먼(사실적 얼굴·머리카락, 리깅·빌드 완료)** (2026-12-05, D-32 2차) · **홈 화면 조종사 탭에서 조종사 선택 + 헬멧 7·비행복 8 갈아입히기** (D-34 — Geometry Script 생성 헬멧·비행복), 코인·산·구름 위 플랫폼은 코드 절차 메시, 건물 8종·나무 4종은 Blender 스크립트 모델, 도로·공원·가로수·강변·다리·산림은 코드 배치, 실존 랜드마크 19종·도시별 건물 양식·도로 방향은 사진 참고 (D-21, D-23~D-26) |
| 효과음 | 🟡 **1차 세트 44종 원본 확보** (2026-12-04, D-31) → **Unreal 임포트·게임 연결** (2026-12-07, D-41): 엔진 3단·애프터버너·기관포 3단·미사일·플레어·록온·경보·실속·피격 4종·폭발·플라이바이·소닉붐·UI, 다른 기체는 3D(거리 감쇠·로우패스·근/원거리 섞기), 효과음 볼륨 설정 연결. 무전·고G 호흡·오류음 등 9종은 임포트만 → [18 §18.7](docs/18_sfx_assets.md) |
| 시나리오 3D 인물 | 🟡 **잭(LANCER)·제인(HALO) v2 시안 — 세이지 비행복·하네스·G-슈트·전투화, 헬멧 옆구리 자세·미소, 스튜디오·항모 갑판 촬영** (2026-12-11, D-66 — D-65 가죽 전술복 폐기). **3차: 대장 "너무 이상하게 생겼어" → 잭만 다시 만드는 중. v4(12-14): 시안 좌표로 얼굴 메시 직접 변형 + 머리카락 직접 심기, r16 아직 닮지 않음 (`SourceArt/Pilots/Scenario3D/v4_face/`)** — 대장 확인 대기. 결과 `SourceArt/Pilots/Scenario3D/v2/` · 다시 만들기 `Tools/metahuman/make_scenario_v66.ps1` · 브랜치 `claude/project-thread-4b05zf` · 기록 [`docs/worklog/2026-12-11_scenario_chars_metahuman.md`](docs/worklog/2026-12-11_scenario_chars_metahuman.md) §v2 |
| ⚠️ 레벨 | **저장된 레벨이 없습니다** — `Untitled` 상태로 작업 중. 테스트 재개 시 `Content/Maps/`에 저장할 것 |
| Steam 등록 | ❌ 안 함 |
| 상표 검색 | ❌ 미확인 — 제목 확정 시 필요 (M4 전) |

**현재 단계: 프리프로덕션 완료. M0(설계 확정) 착수 가능 — 막는 결정이 없습니다.**

브랜치: **`main`** (기본, 최신) · `claude/steam-airplane-game-design-vp7gu9` (작업 브랜치 — 내용 동일, 삭제해도 무방)

---

## 2. 게임 한 장 요약

> 활주로에서 이륙해 구름 위를 날며, **가장 멀리 가거나 · 가장 먼저 도착하거나 · 가장 오래 살아남는** 아케이드 비행 게임.

| 항목 | 내용 |
|---|---|
| 장르 | 3D 아케이드 비행 — 레이싱 + 라스트맨스탠딩 |
| 플랫폼 | Steam (Windows 우선, Steam Deck 검증 목표) |
| 인원 | 싱글 1인 / 멀티 2~10인 |
| 세션 길이 | 레이스 3.5~5분 · 배틀 5~7분 |
| 가격 | $12.99 / ₩16,500 (EA는 $9.99) |
| 엔진 | **Unreal Engine 5.8** ✅ 확정 (D-01, 2026-08-10 / 버전 2026-08-11) |
| 손익분기 | **12,000장** (1인 개발 원가 약 ₩9,800만 기준) |

### 모드 3종
| 모드 | 승리 조건 |
|---|---|
| 싱글 — 거리 도전 | 가장 멀리 (무한 스케일링, 리더보드) |
| 멀티 — 스피드 | 먼저 도착 (개인전 / 팀전) |
| 멀티 — 전투 | 최후 생존 (개인전 / 팀전) |
| 싱글 — 시나리오 (D-42 · D-43) | 주인공 잭의 Season 3 · 13 Episodes 스토리 — 미션마다 진급·훈장, 섬멸·생존·에이스·돌파·방어 ([19](docs/19_scenario_mode.md)) |

### 이 게임만의 것 (USP)
1. **구름 위 상점 POI** — 레이스 중에도 `비행기 스토어 / 무기점 / 정비소`에 들를지 말지 고민하게 만드는 것. **이게 코어 재미이자 전체 설계의 축**
2. **레이싱 조작 문법의 비행** — 피치/요를 노출하지 않고 3D 기동
3. **배틀그라운드식 지도 & 핑** — 고도가 표기된 3D 지도

---

## 3. 🔴 절대 잊지 말 것 (설계 원칙)

작업 중 판단이 흔들릴 때 여기로 돌아오세요. **이걸 어기면 프로젝트가 망가집니다.**

| # | 원칙 | 근거 |
|---|---|---|
| **P1** | **M1 수직 슬라이스에서 손맛 검증에 실패하면 중단한다** | 비행 게임은 손맛이 전부고, 콘텐츠를 더 넣어도 좋아지지 않음. 여기서 멈추면 손실 2.5개월, 무시하면 14개월 |
| **P2** | **싱글플레이를 단독으로 팔릴 완성도로 먼저 만든다** | 멀티 게임 최대 리스크는 동접 0. 싱글이 받쳐주지 않으면 EA에서 죽음 |
| **P3** | **자원(HP·탄약·크레딧·순위)은 예측하지 않는다. 감각(이동·이펙트)은 항상 예측한다** | 멀티 버그의 근원. → `docs/16 §16.6` |
| **P4** | **`SimulateMove()`는 M1부터 순수 함수로 분리한다** | 안 지키면 M3에서 이동 코드를 통째로 재작성 |
| **P5** | **밸런스 수치는 코드에 하드코딩하지 않는다** | 출시 후 수백 번 조정함. CSV로 → `docs/17` |
| **P6** | **화면 중앙 60%는 항상 비워 둔다** | HUD가 시야를 가리면 장애물 회피 불가 = "조작이 구리다" 리뷰 |
| **P7** | **스토어 페이지는 게임 완성 훨씬 전에 연다** | 위시리스트는 시간이 쌓여야 모임. 초보 개발자 실수 1위 |
| **P8** | **P2W 요소를 절대 넣지 않는다. 기체 스탯 총합은 100 고정** | 멀티 게임 리뷰를 파괴함 |

### 스코프 크립 방지 — v1.0에 안 하는 것
~~스토리 캠페인~~ (2026-12-07 사용자 요청으로 시나리오 모드 착수 — D-42, 출시 범위는 미결정) / 지상 타격 / 도색 에디터 / 랭크 시즌 / 콘솔·모바일 / VR / 보이스 채팅

### 일정 지연 시 자를 순서
콕핏 뷰 → 맵 8→6개 → 기체 8→6종 → 아이템 15→10종 → 부품 시스템 → 리플레이 → 언어 4→2개
**절대 안 자르는 것**: 싱글 거리도전, 전투 모드, 방 시스템, POI 3종, 지도/핑, 튜토리얼, 접근성 옵션

---

## 4. 확정된 것 / 아직 안 정한 것

### ✅ 확정
| 항목 | 결정 |
|---|---|
| **프로젝트 코드명** | **`FPG`** = Final Pilot Game 🔒 영구 고정 (2026-08-02) |
| 클래스 접두어 | `FPG` — `AFPGAircraftPawn`, `UFPGDataRegistry`, `FFPGMove` |
| 모듈·소스 폴더 | `FPG` (`Source/FPG/`) — 모듈명에 `Game`을 덧붙이지 않음(중복) |
| 저장소 이름 | `ST_AIR_POG` 유지 (이력 보존) |
| **엔진** | **Unreal Engine** (D-01, 2026-08-10) — 근거 [docs/10 §10.1](docs/10_tech_stack.md) |
| **엔진 버전** | **5.8** (2026-08-11) — 원칙: **착수 시점의 최신 5.x를 따른다.** 아래 참조 |
| **아이템 변경 키** | **`Q`** (D-02) — `Alt`는 대안 바인딩으로만. 휠 순환 + `1``2``3` 직접 선택 병행 |
| **`A`/`D`** | **좌우 대칭 롤**, 선회는 뱅크턴으로 자연 발생 (D-03) |
| **`Space` 홀드 중 스로틀** | **자동 유지** (D-04) |
| 게임 제목 | ⚠️ **미정** — 코드와 분리되어 있어 개발을 막지 않음 |

> **D-01 비용 요약**: Unreal 로열티는 **제품 누적 총매출 $100만(≈₩14억) 초과분 5%**. 기본 시나리오 실부담 **₩0**.
> Unity는 매출 $200K 초과 시 Pro 구독(≈₩380~510만)이 발생해 **기본 시나리오에서 오히려 더 비쌈**.
> ⚠️ 라이선스 요금제는 수시 변경 — 계약 시점에 Epic 공식 약관 직접 확인 (§9).

### 🟡 M1 전 결정
| ID | 항목 | 권장안 |
|---|---|---|
| D-05 | 콕핏 뷰 범위 | v1.1로 이연 (기체 8종 내부 모델링 비용) |
| D-06 | 레이스 격추 시 처리 | 5초 후 체크포인트 부활 |
| D-08 | 국내 등급 분류 의무 | **법률 자문 필요** (M4 이전) |

### ⛔ 이미 끝난 논의 — 다시 하지 마십시오

새 세션에서 같은 작업을 반복하지 않도록 남깁니다. 결론과 근거는 전부 `docs/14`에 있습니다.

| 논의 | 결론 |
|---|---|
| **게임 제목 후보 탐색** | **20종 이상 검증 완료.** 대부분 충돌로 탈락. 살아남은 3종은 `ZEROLIFT` / `CHANDELLE` / `BANKTURN`. **후보를 처음부터 다시 뽑지 마세요** — 탈락 목록이 `docs/14 D-07`에 있습니다 |
| **상표 DB 자동 조회** | **불가능.** KIPRIS·마크인포·Justia·TrademarkElite 전부 403 차단. 사람이 직접 검색해야 합니다 |
| **코드 접두어** | `FPG` 확정. `FP`는 게임 개발에서 First Person으로 읽혀 탈락. 모듈명에 `Game` 미부착(중복) |
| **엔진 비교** | **Unreal로 확정(D-01, 2026-08-10).** 비교표·비용 근거는 `docs/10 §10.1`. **다시 비교하지 마세요** |
| **엔진 버전 선택** | **5.8로 확정(2026-08-11).** 설계가 5.6에 의존하는 부분은 없었고, 코드 0줄인 시점이 버전을 올리는 비용이 0인 유일한 때였음. 근거는 `docs/14 D-01` |
| **조작 입력 충돌** | `docs/03` C-1~C-6 **6건 전부 확정.** 아이템 키 `Q`, 대칭 롤, 자동 스로틀 등 |
| **서버 방식** | 리슨 서버 + Steam 릴레이로 확정 (고정비 ₩0). 전용 서버는 동접 300 지속 시 재검토 |
| **수익 모델** | 유료 패키지 + 코스메틱 DLC 확정. F2P·게임 내 재화 판매는 검토 후 기각 |

---

## 5. 다음에 할 일 (우선순위 순)

### 진행 중 (2026-12-11)
- [ ] **잭 v4 r22 판단 → 계속/방향 전환** (D-66 v4, 2026-12-18, r20~r22 다듬기 3회) — 비교 `SourceArt/Pilots/Scenario3D/v4_face/08~10`, 앞머리 방향은 나아졌으나 아직 시안과 닮지 않음(머리선 빗살, 측면 머리 반점·목 짧음, 얼굴 인상). 제인은 잭 확정 뒤
- [ ] **잭·제인 v2 시나리오 3D 인물 확인** (D-66) — 브랜치 `claude/project-thread-4b05zf` (jrf3fj 위, 워크트리 `D:\FPG_wt_scnchars`), 시트 `SourceArt/Pilots/Scenario3D/v2/`. 확인되면: 비행복을 스켈레탈 의상으로(지금은 자세를 굳힌 스태틱 메시), 나머지 인물에 같은 비행복 적용, docs/21 외형 갱신

### 진행 중 (2026-12-08)
- [ ] 제인(HALO) 머리카락을 사진 기준으로 블렌더에서 직접 만들기, 도윤(BOULDER) 시안 확인 대기 — 중단 상태. 인수인계: [`docs/worklog/2026-12-08_jane_doyun_handoff.md`](docs/worklog/2026-12-08_jane_doyun_handoff.md) (브랜치 `claude/project-thread-383y8w`, main 미병합)

### 즉시 (2026-12-02 갱신)
- [ ] **조종사 비행복·수여식 제복 3D 시안 확인** (D-52, 2026-12-08) — 잭(LANCER)만 촬영. 확인되면 나머지 9명 → `Tools/metahuman/make_outfit.ps1 -Name <이름> -Sets flight,dress -Step All` (인물마다 몸 뽑기부터). 게임에 쓰려면 스키닝(스켈레탈 의상) 필요 → [작업 정리](docs/worklog/2026-12-08_pilot_uniforms_3d.md)
- [x] ~~**인게임 HUD 계기형 정리**~~ → 2026-12-08 (D-51). 시나리오·팀전·아이템전 자동 촬영 확인 — **직접 비행하며** 테이프 눈금·민트 색·키 안내 옅어지는 시간 조정, 21:9·Steam Deck 해상도 확인 → [작업 정리](docs/worklog/2026-12-08_hud_gauges.md)
- [x] ~~**전체 지도(M) · 팀 신호(핑 + 신호 휠)**~~ → 2026-12-08 (D-50). 빌드 · 자동 시험 3종 통과(`-MapShot`) — **직접 해 보고** 지도 크기·휠 감도·봇 반응(2명·15초) 조정. 남은 것: Auto-level 보조, 게임패드 지도 커서, 지도 배경 그림, 개인전 레이더 표식, 키 리바인딩 UI (M2) → [작업 정리](docs/worklog/2026-12-08_fullmap_signals.md)
- [x] ~~전투기 10종 디자인 · 3D 모델~~ → 2026-12-05 (D-33). 모델을 바꾸려면 `Tools/blender/make_aircraft.py` 수정 후 `Tools/blender/make_aircraft.ps1` (`-Render` 로 미리보기). 노즐·날개 끝을 옮기면 `FPGAircraftBody.cpp` 의 `FModelFit` 도 갱신
- [ ] 전투기 표시 이름(HALCYON 등) 문자열 반영 · HAULER 처리 (D-33 미결정)
- [x] ~~**엔진 화염·애프터버너 (D-39)**~~ ✅ 2026-12-06 — 노즐마다 불꽃·심·충격파 마디, 출력·부스트 연동. 재질 `Tools/make_materials.ps1 -Only flame`, 확인 촬영 `-FPGExhaustShot` → `SourceArt/Aircraft/Shots/08~11`. 남은 것: 밝은 하늘에서 부스트 불꽃이 하얗게 날아감 · 열 아지랑이·엔진 소리 연동 없음
- [x] ~~**실사화 전투기 v3 에셋 (D-38)**~~ ✅ 2026-12-05 로컬 PC 적용·테스트 30개 통과·스크린샷 `SourceArt/Aircraft/Shots/` (남은 것: 왼쪽 꼬리 번호 반전, 엠블럼·꼬리 번호 겹침 — docs/14 D-38) — PC 에서 `Tools/blender/make_aircraft.ps1`(FBX + 텍스처 굽기 + 임포트) → 출력의 "FPG fit:" 줄로 `FPGAircraftBody.cpp` `FModelFit` 갱신 → `Tools/make_materials.ps1`(M_FPG_AircraftTex) → 빌드·`run_tests.ps1`·`-FPGMenuShot` 기체 탭 → SourceArt·Content LFS 커밋. 3D 뷰어 시안: https://claude.ai/artifact/4paAk1DgmtsmveLwCG3VeV
- [ ] 기체 도장 남은 것 (D-37 미결정) — 기체별 도장 · 해금 · 팀전 도장 채도 제한/팀 띠 굵기(플레이테스트)
- [x] ~~코인·전투기·맵 그래픽, HUD 다듬기~~ → 2026-12-02 (D-21). 재질을 고치면 `.Toolsmake_materials.ps1` 다시 실행
- [ ] **D-19 ①~④ · D-20 ④ 결정** — 특히 코인 수입 대비 기체 가격 (한 판에 상위 기체를 거의 못 삼)
- [ ] **레벨 저장** — 아직 `Template_Default` 로 기동. `Content/Maps/` 에 저장된 레벨 필요
- [ ] **M1 본래 목표(레이스 한 판 손맛 검증)로 복귀** — 아이템전이 앞서 나감
- [ ] 폰트 (Noto Sans KR · Barlow Condensed) — HUD 는 아직 엔진 기본 폰트 (M2 TODO)
- [x] ~~건물 모델 (Blender)~~ → 2026-12-03 (D-24). 건물을 바꾸려면 `Tools/blender/make_buildings.py` 수정 후 `Tools/blender/make_buildings.ps1` (Blender 5.3 필요: `C:\Program Files\Blender Foundation\Blender 5.3`)
- [x] ~~랜드마크 모델 · 맵별 건물 양식 · 도로 방향~~ → 2026-12-03 (D-26). 랜드마크는 `Tools/blender/make_landmarks.py` (`make_buildings.ps1` 가 같이 실행). 촬영은 맵당 최대 10장(`7_landmark1~4` 추가). 뉴욕 맵 ID 는 `MAP_NEW_YORK`
- [ ] ⚠️ **실존 건물 외관 사용 — 출시 전 법률 확인** (D-26 외부 확인)
- [ ] 랜드마크 충돌을 모델 모양으로 할지 — 플레이테스트 후 (D-26 미결정)
- [x] ~~랜드마크 원본 재현 2차 · 블록 안쪽 채우기 · 케냐 밀도~~ → 2026-12-04 (D-26 2차). 모델 하나씩 보기: `blender -b --factory-startup -P Tools/blender/preview_landmarks.py -- <폴더> [ID,...]`
- [x] ~~게임 시작 로딩 화면~~ → 2026-12-04 (D-27). 맵 생성·셰이더 컴파일 동안 화면을 덮고 일시정지. 끄기 `-FPGNoLoadingScreen`, 촬영 `Tools/capture_loading.ps1`
- [ ] 로딩 화면 — 제목 자리(제목 확정 후) · 문구를 문자열 테이블로 · 엔진 기동 직후 검은 창은 MoviePlayer 필요 (D-27 미결정)
- [x] ~~홈 화면(메인 메뉴) — 출격(모드·맵·봇) · 개인 설정(콜사인·기체·로드아웃) · 환경 설정(그래픽·사운드·조작)~~ → 2026-12-04 (D-28). 맵 없이 실행하면 홈이 뜸(`LocalMapOptions`), 경기 중 콘솔 `FPGHome` 으로 복귀. 촬영: 명령줄 `-FPGMenuShot` → `Saved/Screenshots/WindowsEditor/FPG_Home_*.png` 7장
- [ ] 홈 화면 남은 것 — 레이스 모드·팀전(M3) 시작, 부품 효과 비행 반영·해금(M2 진행도), 음악/효과음 볼륨 분리(사운드 클래스), 키 리바인딩, 문구 문자열 테이블화 (D-28 미결정)
- [ ] **서울 채움 건물 13 만 — 저사양 프레임 측정** (D-26 2차). 느리면 `FillBlockInterior` 의 Step 을 키움
- [ ] 건물 사진 텍스처 (CC0)
- [x] ~~지형 개선 (도로망·공원·가로수·강변·다리·산림·사바나)~~ → 2026-12-03 (D-25). 도로 공식은 `FPGRoadGrid.h` 와 `Tools/make_materials.py` ROAD_HLSL 두 곳 — 같이 고칠 것. 촬영은 맵당 6장(6_street 추가)
- [ ] **서울 인스턴스 16.6만 개 — 저사양 프레임 측정** (D-25). 느리면 나무·상가 밀도부터 줄임
- [x] ~~오브젝트 단위 아트 (건물·산·바다·구름 위 플랫폼)~~ → 2026-12-03 (D-23). 촬영은 `Tools/capture_maps.ps1` (맵당 6장: 조종석·사선·위·플랫폼·도시·거리)
- [ ] 케냐 산 비율 — 데이터 폭 3,230 m 라 뾰족함. `DT_MapLayout` 폭 조정 검토 (D-23 한계)
- [ ] 액터 순회 크래시 — `TFPGActorIterator` 로 대응(D-23). 재발하면 콜스택 보존해서 다시 볼 것
- [x] ~~영화 같은 화면 톤~~ → 2026-12-03 (D-22). 모션블러·색수차·그레인 끄기 옵션은 M2 설정 화면에서
- [ ] 비행운·날개끝 와류 (파티클 에셋 필요) — 영화 느낌의 다음 단계
- [ ] 고고도 사선 시점의 하늘/안개 경계선 — D-22 로 완화, 완전히는 못 지움
- [x] ~~경기 흐름 빠진 단계 전부 (부팅 스플래시·타이틀·로비·카운트다운·일시정지·결과/다시 하기·보상/레벨·튜토리얼)~~ → 2026-12-04 (D-30). 촬영: `-FPGMenuShot`(홈 11장: 타이틀·로비·연습 선택 포함) · 경기 URL + `-FPGFlowShot`(카운트다운·튜토리얼·일시정지 3장·결과 = `FPG_Flow_*.png` 6장). 부팅 화면은 MoviePlayer 라 `-game` 실행·패키징에서만 보임(에디터 PIE 없음)
- [ ] **게임 제목 상표 확인** — `Legend of the Air Force` 는 사용자 결정(2026-12-04)이지만 상표·동명 게임 확인 전 (D-07, 외부 확인)
- [ ] 경기 흐름 남은 것 (D-30 미결정) — 거리 도전 결과 규칙(목표·기록) · 결과 화면 "리플레이 저장" · Sky Coin 사용처(로비 상점) · 튜토리얼 문구 다듬기 · 로비 온라인(M3: Steam 로비·방 목록·코드 입장·호스트 위임) · 로비→경기→로비 왕복 자동 테스트
- [ ] ⚠️ `Config/DefaultGame.ini` 의 `DirectoriesToAlwaysStageAsUFS` 경로 확인 — 엔진 규칙상 Content 기준 경로라 `Config/DataTables` 가 실제로 패키징되는지 첫 패키징 때 확인. `Content/Strings` 도 같은 방식으로 추가함
- ⚠️ 헤더(.h)를 바꾼 뒤 빌드했는데 게임이 FPG 모듈 안에서 이상하게 죽으면 `Intermediate/Build/Win64/x64/UnrealEditor/Development/FPG` 를 지우고 다시 빌드 (2026-12-03 실제 발생)

- [x] ~~효과음 1차 세트 (엔진·무기·경보·피격 4종·원거리 레이어·UI)~~ → 2026-12-04 (D-31). 원본 `SourceArt/Audio/SFX/`, 목록·규칙 [18](docs/18_sfx_assets.md). 다시 생성은 `BS_STUDIO/AI_BGM` 의 `tools/sfx_drafts.py`
- [x] ~~**효과음 Unreal 임포트·게임 연결**~~ → 2026-12-07 (D-41). `Tools/import_sfx.ps1` → `/Game/FPG/Audio/SFX/`, 연결 표 [18 §18.7](docs/18_sfx_assets.md)
- [ ] **효과음 귀로 듣고 다듬기 · 140초 멈춤 조사** (D-41, 정리 [worklog](docs/worklog/2026-12-07_sfx_integration.md)) — 교전 때 마스터 출력이 0 dBFS 까지 올라감(녹음 확인) → 음량 정리 필요. 게임을 직접 띄워 엔진 섞임·기관포 버스트→루프 전환·경보 우선순위·3D 거리감·UI 음량을 듣고 값 조정. 사운드 클래스·믹스(덕킹·동시 재생 제한)는 M2
- [ ] 효과음 빠진 것 — 엔진 low·high 레이어(11 §11.5 는 5단), 풍절음, 아이템 16종 효과음, 조종사 음성(캐릭터 결정 후) (D-31 미결정)
- [ ] ⚠️ ElevenLabs 상업 이용 조건 확인 — 생성 당시 플랜·현행 약관 (D-31 외부 확인)

- [x] ~~조종사 캐릭터 8명 (여 4·남 4) 시안 · 3D 모델 1차~~ → 2026-12-05 (D-32). 모델을 바꾸려면 `Tools/blender/make_pilots.py` 수정 후 `Tools/blender/make_pilots.ps1` (FBX·미리보기 렌더 + 언리얼 가져오기). 미리보기 `SourceArt/Pilots/_preview*.png`
- [x] ~~조종사 8명 메타휴먼으로 다시 만들기~~ → 2026-12-05 (D-32 2차). 1차 Blender 모델은 기각. 다시 만들려면 `.\Tools\metahuman\make_pilots_mh.ps1` (에디터를 띄워 프리셋 복제·얼굴 섞기·머리·의상 → Epic 클라우드 리깅·텍스처 → 빌드·저장, 처음엔 Chrome 에 Epic 로그인 페이지가 뜸), 확인은 `.\Tools\metahuman\capture_pilots_mh.ps1 -Lineup`. 게임용 블루프린트 `/Game/FPG/Characters/Pilots/Built/<콜사인>/MHC_<콜사인>/BP_MHC_<콜사인>`, 스크린샷 `SourceArt/Pilots/MetaHuman/`
- [x] ~~조종사 웹 3D 뷰어용 GLB~~ → 2026-12-05. `.\Tools\metahuman\export_pilots_glb.ps1` → `Saved/PilotViewer/<CS>.glb` (git 에 넣지 않음, D-32 2차 한계 ⑧)
- [x] ~~조종사 선택 화면 · 헬멧/비행복 갈아입히기~~ → 2026-12-05 (D-34). 개인 설정 → 조종사 탭. 데이터 `DT_Pilot.csv`·`DT_PilotGear.csv`, 에셋 다시 만들기 `.\Tools\metahuman\make_pilot_gear.ps1` (헬멧 3모양 + 조종사별 비행복 2모양 + `HelmetFit` 채움). 촬영 `-FPGMenuShot` 의 `FPG_Home_11_pilot_select.png`, 장비 조합 촬영 `-FPGPilotShot` (19장, `SourceArt/Pilots/Gear/`) · 재시작 저장 유지 확인 `-FPGPilotShotCommit` → `-FPGMenuShot`. **2026-12-05 로컬 PC 에서 생성·게임 화면 확인 완료** (docs/14 D-34 적용 확인 행)
- [ ] 조종사 남은 것 (D-32·D-34 미결정) — 이름·콜사인 확인, 조종사·장비 해금 규칙, 경기 안 반영(조종석 탑승·이젝션·결과 화면), 대기 애니메이션, 최종 아트 톤(비행복 주름·지퍼·패치, 셔츠 밑단 자리 단차), 웹 뷰어용 장비 착용 GLB, 1차 Blender 조종사 모델(`/Game/FPG/Meshes/Pilots`) 정리

- [x] ~~부대(클랜) · 엠블럼 · 팀 색~~ → 2026-12-05 (D-35). 개인 설정 → 부대 탭. 엠블럼 조각 `DT_Emblem.csv` · 팀 색 `DT_Team.csv` · 시안 부대 `DT_Squadron.csv`(매·독수리·번개·별). 경기 콘솔 `FPGSetEmblem SQ_HAWK` · `FPGSetTeam 1`
- [ ] **D-35 로컬 확인** — 빌드·테스트(FPG.Squadron.*) · 부대 탭 촬영 · 꼬리날개 엠블럼 위치(특히 BASTION·PHANTOM)
- [x] ~~5:5 팀전 (출격 준비 화면 · 7판 4선승 · 거점 골인 · 판 사이 아이템 · 미니맵 아군 · VICTORY 폭죽 · 시상대 · 스탯보기)~~ → 2026-12-05 (D-37). 자동 경기 `-FPGTeamTest -FPGRoundTime=40 -FPGRoundsToWin=2` → `FPG_TEAM_*.png`
- [x] ~~**D-37 로컬 확인** — 빌드·테스트(FPG.Gameplay.TeamBattle.* · FPG.Net.Room.TeamSelect) · 팀전 자동 경기 촬영~~ → 2026-12-06. 29개 통과, 서울 0:2 · 우주 2:1(무승부 1) 끝까지 진행, 촬영 `SourceArt/TeamBattle/` (D-37 적용 확인 행)
- [ ] 팀전 남은 것 (D-37 미결정) — 이탈자 처리 · 팀 보상 차등 · 거점 위치 플레이테스트 · 시상대 훈장 애니메이션
- [x] ~~팀 역할 5종 · MOBA 식 출격 준비 화면~~ → 2026-12-06 (D-40). 역할 표 `DT_TeamRole.csv`, 역할 무기 `DT_Item` 분류 `Role`(슬롯 3). 촬영 `-FPGMenuShot` 13·14번
- [x] ~~D-40 로컬 확인~~ → 2026-12-07. 빌드 오류 1건 수정 · 33개 통과 · 출격 준비 화면 전체 화면 배치로 교체 · 서울 2:0 · 우주 2:1. 스크린샷 `SourceArt/TeamBattle/Roles/`
- [ ] 뱅가드 골인 장면 확인 — 판 40초 자동 경기에선 골인 0. 판 시간을 늘린 자동 경기(`-RoundTime 90`)나 직접 플레이로 (D-40)
- [ ] ⚠️ **탐지 반경 결정** — 사용자 수치 정찰 50 km · 일반 10 km 가 맵(약 10 km)보다 큼 → 지금은 사실상 스텔스만 차이. 줄일지 사용자 확인 (D-40)
- [ ] 부대 남은 것 (D-35 미결정) — 온라인 부대 백엔드(M3) · 초대·가입 신청 · 금칙어 · 엠블럼 조각 해금

- [x] ~~우주 맵~~ → 2026-12-05 (D-36). `MAP_SPACE` — 별·성운·링 행성·소행성대(충돌)·난파 중계소, 팀전 거점 `SPC_BASE_RED`(Y −4.6 km)·`SPC_BASE_BLUE`(Y +4.6 km). 코드 `Source/FPG/World/FPGMapSpace.cpp`, 촬영 `.\Tools\capture_maps.ps1 -Maps MAP_SPACE` (10장: 8_nebula·9_star 추가), 콘솔 `FPGLoadMap MAP_SPACE`
- [ ] 우주 맵 남은 것 (D-36 미결정·한계) — 정거장 충돌 · 성운 비눗방울 느낌(볼류메트릭/파티클) · 불투명 발광이 10 km 너머에서 검게 그려지는 원인 · 출시 모드 · 우주 BGM

- [x] ~~시나리오 모드 기획 · 뼈대 (3막 12미션, 해금·진행 저장·브리핑/컷신·결과)~~ → 2026-12-07 (D-42). 기획 [19](docs/19_scenario_mode.md), 표 `DT_Scenario`·`DT_ScenarioCast`·`DT_ScenarioLine`, 자동 실행 `.\Tools\run_scenario.ps1`, 정리 [worklog](docs/worklog/2026-12-07_scenario_mode.md)
- [x] ~~시나리오 미션 수 확인~~ → 2026-12-07 D-43 사용자 구상으로 **Season 3 · 13 Episodes(5·4·4)**. 주인공 잭·제인·1군/2군·진급/훈장, 정리 [worklog](docs/worklog/2026-12-07_scenario_jack.md)
- [x] ~~시나리오 지원 부대 선택 (HAWKS ↔ EAGLES)~~ → 2026-12-07 (D-44). 정리 [worklog](docs/worklog/2026-12-07_scenario_faction.md)
- [x] ~~시나리오 새 인물 디자인 시안~~ → 2026-12-07 (D-45). 8명 얼굴·전신·인물 카드 `SourceArt/Characters/Scenario/`, 문서 [21](docs/21_character_design.md), 정리 [worklog](docs/worklog/2026-12-07_character_design.md)
- [ ] **시나리오 새 인물 외형 확정** — D-45 시안 사용자 확인 → 리깅·텍스처·빌드(`make_pilots_mh.ps1 -Scenario -OnlyCloud`) · 비행복·헬멧 · `PilotId` 연결 · 전용 기체. 주인공 사망·포로·장례 장면 등급 영향은 외부 확인 (D-43 미결정 ②)
- [ ] 시나리오 직접 플레이 · 난이도 조정 — D-43 13미션 자동 실행 결과는 [14 D-43](docs/14_open_questions.md)·worklog 참고. 적 수·체력·시간은 `DT_Scenario` 에서 조정 (`.\Tools\run_scenario.ps1 -All [-God]`)
- [x] ~~시나리오 영화식 연출 (컷신 ↔ 게임 화면)~~ → 2026-12-07 (D-46). 정리 [worklog](docs/worklog/2026-12-07_scenario_cinema.md). **직접 플레이로 느낌 확인 필요** · D-46 미결정(실패 컷신·핵심 장면 시퀀서·편대 기동)
- [x] ~~시나리오 표기 Season · Episode~~ → 2026-12-07 (D-47). 정리 [worklog](docs/worklog/2026-12-07_scenario_season.md)
- [x] ~~Season 1 배신 서사 (다니엘·헬라)~~ → 2026-12-07 (D-48). 정리 [worklog](docs/worklog/2026-12-07_scenario_betrayal.md)
- [x] ~~다니엘·헬라의 이후~~ → 2026-12-08 (D-49, 세라크 편). 남은 것: 두 사람의 최후 (D-49 미결정)
- [x] ~~인물 시안 3차 (머리·얼굴 윤곽·3D 확인)~~ → 2026-12-08 (D-45 3차). 정리 [worklog](docs/worklog/2026-12-08_character_face_3d.md)
- [x] ~~인물 시안 4차 (볼링핀 체형·잭·제인 얼굴·메타휴먼 렌더러 설정)~~ → 2026-12-08 (D-45 4차). 정리 [worklog](docs/worklog/2026-12-08_character_body_v4.md) — 체형 둘레 제약은 효과가 작음, 비행복 입힐 때 다시 볼 것
- [ ] 시나리오 남은 것 (D-42 미결정) — 세라크 기체 모델 · 외계 행성 본진 맵 · 컷신 음성 · 미션별 장비 선택 · 윙맨 편대 기동 · 출시 범위

### 게임 제목 (M4 전까지, 개발과 병행)
- [x] ~~후보 3종 검토~~ → 2026-12-04 사용자가 **`Legend of the Air Force`** 로 결정 (D-07). 아래 검증은 이 제목으로 진행
- [ ] **5중 검증**: ① Steam ② 타 플랫폼 게임 ③ 회사·법인명 ④ 도메인 ⑤ 상표 DB
- [ ] **변리사 상표 클리어런스** (제9류·제41류) — 자체 검색으로 "깨끗하다" 결론 금지
- [ ] 도메인 + SNS 핸들 확보

> ⚠️ 상표 DB(KIPRIS·마크인포 등)는 자동 조회가 차단돼 있어 **사람이 직접** 검색해야 합니다.
> ⚠️ 제목 미확정이 개발을 막지 않습니다. **M1을 먼저 시작하세요.**

### M0 — 설계 확정 ✅ **완료 (2026-08-11)**
- [x] ~~Git LFS 설정~~ → ✅ [`.gitattributes`](.gitattributes) 작성 + `git lfs install --local` (2026-08-10)
- [x] ~~`docs/17`의 CSV를 `Config/DataTables/`에 배치~~ → ✅ **12종 배치 완료** (2026-08-10)
- [x] ~~**`DT_LevelCurve.csv` 30행 채우기**~~ → ✅ **완료** (2026-08-11, D-14). 총 88,340 XP ≈ 40~44시간.
      초반/중반/후반 평균 941 / 2,775 / 5,212 XP. **V8 검증 통과**
- [x] ~~**Visual Studio 2022 설치**~~ → ✅ Community 17.14.37516 · MSVC 14.44.35207 · Win SDK 22621/26100 · .NET 9.0.316
      워크로드: `NativeGame` `NativeDesktop` `ManagedDesktop`. UE IDE 지원(UnrealEngineTools·CodeLens·Blueprint 디버깅)은 `NativeGame`에 포함됨
- [x] ~~**Epic Games Launcher 설치**~~ → ✅ `C:\Program Files\Epic Games\` (v1.3.193.0)
- [x] ~~**Unreal Engine 5.8 설치**~~ → ✅ `D:\UE_5.8` · `++UE5+Release-5.8-CL-56057345` · 42.6GB
      ⚠️ Android 타깃이 딸려 들어옴 — 런처 옵션에서 제거하면 몇 GB 회수됨
- [x] ~~**C++ 프로젝트 생성**~~ → ✅ **모듈명 `FPG`, 저장소 루트에 직접 생성** (docs/10 §10.4 구조 그대로)
- [x] ~~**툴체인 확인**~~ → ✅ 빌드 성공 57초 (MSVC 14.44 + Win SDK 22621) · 에디터 기동 25.5초
- [x] ~~Lumen **비활성**~~ → ✅ `Config/DefaultEngine.ini`에 반영 (아래 표)
- [ ] 플러그인 활성화 — **M1 착수 시점에** 필요한 것만.
      지금은 템플릿 기본값(`ModelingToolsEditorMode`)만. 켜는 방법은 `Source/FPG/FPG.Build.cs` 주석 참조
      · UI 작업 시작 시: `Slate` `SlateCore` `UMG` `CommonUI`
      · 멀티(M3) 시작 시: `OnlineSubsystem` `OnlineSubsystemUtils` + `.uproject`에 `OnlineSubsystemSteam`

#### `Config/DefaultEngine.ini`에 넣은 설정 (템플릿과 다른 것)
| 설정 | 값 | 근거 |
|---|---|---|
| `r.AllowStaticLighting` | `True` | 템플릿은 `False`. 라이트맵을 쓰려면 필수 (docs/10 §10.2) |
| `r.DynamicGlobalIlluminationMethod` | `0` | Lumen 비활성 |
| `r.ReflectionMethod` | `2` | 스크린 스페이스 반사 |
| `r.Shadow.Virtual.Enable` | `0` | ⚠️ **문서에 명시 없는 판단.** VSM은 Lumen·Nanite와 짝인 기능이라 정적 라이팅 + 최소사양 60fps와 안 맞음. 되돌리려면 `1` |
| `NetServerMaxTickRate` | `30` | docs/17 §17.10 서버 틱 30Hz. M1은 싱글이지만 P3·P4 때문에 미리 맞춤 |

#### 엔진 설치 옵션 (런처에서 선택)
| 항목 | 설정 | 이유 |
|---|---|---|
| **설치 경로** | **`D:\UE_5.8`** | **나중에 바꾸기 어려운 유일한 항목.** C: 여유 132GB, D: 356GB.<br>한글이 든 경로는 툴체인이 깨지므로 금지 |
| Core Components | ✅ (해제 불가) | 엔진 본체 (~35~50GB) |
| Starter Content | ✅ | M1 프로그래머 아트에 그대로 사용 |
| Templates and Feature Packs | ✅ | 없으면 프로젝트 생성 시 템플릿 선택지가 사라짐 |
| **Engine Source** | ✅ | 엔진 코드를 못 읽으면 리플리케이션 디버깅 불가 (P3·P4). ~5~10GB |
| **Editor symbols for debugging** | ❌ **해제** | 단독 **40~60GB**. 크래시 콜스택이 필요해지면 그때 추가 |
| Android / iOS / tvOS / Linux | ❌ 해제 | v1.0은 Windows 전용 (docs/01). 콘솔·모바일은 D-12에서 출시 6개월 후로 이연 |

→ 이 구성이면 **45~65GB** 선에서 끝납니다.

> **`Engine Source`와 `Editor symbols`는 다릅니다.** Source는 코드 탐색용(작음, 켤 것),
> symbols는 크래시 덤프 해석용(거대함, 끌 것). 이름이 비슷해 헷갈리기 쉽습니다.
>
> **Steam Deck 때문에 Linux를 켤 필요는 없습니다.** Deck은 Proton으로 Windows 빌드를 그대로 돌립니다.
>
> 설치 경로를 뺀 **모든 옵션은 나중에 추가/제거 가능**합니다 (런처 → 버전 드롭다운 → 옵션).
> 그러니 지금은 최소로 깔고 필요할 때 추가하는 편이 낫습니다.
- [x] ~~`ValidateAll()` 데이터 검증 골격 + CI 연결~~ → ✅ **완료** (2026-08-11)
      [`Tools/validate_data.py`](Tools/validate_data.py) — 14개 규칙, GitHub Actions 연동
- [x] ~~C++ `UFPGDataRegistry::ValidateAll()`~~ → ✅ **완료** (2026-08-12). 로드 결과에 대한 2차 방어선
- [ ] V3·V4·V7은 에셋·문자열 테이블이 생기는 M2에 추가
      결정할 것: **CSV `#` 주석을 지원하는 커스텀 로더를 만들 것인가, 규약을 폐기할 것인가**

---

## 🔧 개발 중 반드시 알아야 할 것

### 커밋 전에 이걸 돌리십시오
```powershell
.\Tools\run_tests.ps1
```
데이터 검증 + 빌드 + 자동화 테스트를 한 번에 돌립니다. **에디터를 먼저 닫아야 합니다** (Live Coding이 빌드를 막습니다).

> 🔴 **GitHub Actions는 C++ 테스트를 돌리지 못합니다.** 호스티드 러너에 언리얼 엔진이 없어서입니다(약 43GB + 라이선스).
> CI가 초록불이어도 **`SimulateMove()` 결정론은 검증되지 않은 상태**입니다. 로컬 실행이 유일한 방어선입니다.
> 해소하려면 엔진이 설치된 자체 호스팅 러너가 필요합니다 (M2 이후 검토).

### 게임을 `-game`으로 직접 띄울 때는 `-LiveCoding=false`
자동 촬영·테스트용으로 `UnrealEditor.exe FPG.uproject ... -game`을 직접 실행할 때는 **반드시 `-LiveCoding=false`를 붙이십시오** (`Tools/*.ps1`에는 이미 들어 있음).
붙이지 않으면 시작 직후 맵을 세우는 도중(`AddShapeCentered` ← `AddTree` ← `DressMountain`) 가끔 `EXCEPTION_ACCESS_VIOLATION`으로 죽습니다. 덤프상 정상 코드(`__security_check_cookie`·`__GSHandlerCheck_EH4`)를 **실행하다 실행 권한 위반**이 난 것이라 게임 코드 버그가 아니라, 시작 시 백그라운드에서 모듈을 붙이는 Live Coding과의 충돌로 판단했습니다 (D-29, 근거는 그쪽에).

### 에디터 Python 자동 작업은 `Tools/editor/editor_rpc.ps1` 로
에디터를 한 번 띄워 두고 작업(.py)을 차례로 보낼 때 씁니다: `-Start` → `-Script job.py`(여러 번) → `-Quit`.
**작업 안에서 `quit_editor()` 를 부르지 마십시오** — 2026-12-05 임시 러너가 그렇게 닫다가 종료 중 python311 크래시가 나서 사용자 화면에 Crash Reporter 창이 떴습니다 (docs/14 D-39 아래 참고). `-Quit` 은 콜백을 풀고 정리한 뒤 닫고, 새 크래시 폴더가 생기면 알립니다.

### 밸런스 튜닝 방법 (재컴파일 불필요)
`Config/DataTables/*.csv`를 고치고 게임을 다시 실행하면 됩니다. `UFPGDataRegistry`가 시작 시 읽습니다.
- 비행 손맛 → `DT_Flight.csv` (기체 공통) · `DT_Aircraft.csv` (기체별)
- 키를 추가·변경하면 `Tools/validate_data.py`의 `REQUIRED_FLIGHT_KEYS`와 `FFPGFlightParams`도 함께 고쳐야 합니다 (규칙 E4가 강제)

---

### M1 — 수직 슬라이스 (1.5개월) 🔴 **최중요**
> 활주로 이륙 → 협곡 비행 → 정비소 1곳 → 결승선. **싱글 전용, 프로그래머 아트 허용.**

만들 것 (`docs/16 §16.17`):
```
FPGGameInstance          FPGAircraftPawn
FPGDataRegistry          FlightMovementComponent  ← SimulateMove() 순수 함수
FPGEventBus              HealthComponent
FPGGameModeBase          WeaponSlotComponent (기총 + 아이템 2종)
+ SingleEndurance        FPGPoiStation (정비소 1종)
HUD + 미니맵
```
미룰 것: 예측/화해, RoomSubsystem, SteamService, 팀 로직, 서든데스, 봇 AI

**통과 기준 (외부인 8명 이상 플레이테스트)**
- [ ] 설명 없이 90초 안에 이륙하고 첫 커브 통과?
- [ ] "한 판 더" 비율 60% 이상?
- [ ] 평균 플레이 8분 이상?
- [ ] **"POI 들를지 말지 고민됐다"는 반응이 나오는가?** ← 핵심 가설 검증

> ⚠️ **통과 못 하면 재설계하거나 중단합니다.** (P1)

---

## 6. 문서 지도

| 무엇이 궁금할 때 | 문서 |
|---|---|
| 용어를 모르겠다 | [`docs/00_glossary.md`](docs/00_glossary.md) |
| 왜 이 게임을 만드나, 얼마나 팔릴까 | [`01_product_overview.md`](docs/01_product_overview.md) |
| 비행 물리 수치, 코어 루프 | [`02_core_gameplay.md`](docs/02_core_gameplay.md) |
| 키 매핑, 입력 충돌 | [`03_controls_input_spec.md`](docs/03_controls_input_spec.md) |
| 모드 규칙, **방 시스템(레디/잠금/토스트)** | [`04_game_modes.md`](docs/04_game_modes.md) |
| 맵 구조, POI, 미니맵, 핑 | [`05_map_poi_minimap.md`](docs/05_map_poi_minimap.md) |
| 무기·아이템 수치, 격추 처리 | [`06_combat_items.md`](docs/06_combat_items.md) |
| 기체 8종, 경제, 도전과제 | [`07_progression_economy.md`](docs/07_progression_economy.md) |
| 네트워크 구조, 서버 비용 | [`08_multiplayer_architecture.md`](docs/08_multiplayer_architecture.md) |
| 화면 흐름, HUD, 토스트 규격 | [`09_ui_ux_flow.md`](docs/09_ui_ux_flow.md) |
| 엔진 선정 근거, 성능 목표 | [`10_tech_stack.md`](docs/10_tech_stack.md) |
| 비주얼 톤, 에셋 물량, 사운드 | [`11_art_audio_direction.md`](docs/11_art_audio_direction.md) |
| 가격, 위시리스트 전략, 매출 | [`12_steam_release_monetization.md`](docs/12_steam_release_monetization.md) |
| 일정, 마일스톤, 리스크 | [`13_roadmap_milestones.md`](docs/13_roadmap_milestones.md) |
| **미결정 사항, 결정 기록** | [`14_open_questions.md`](docs/14_open_questions.md) |
| Steam 등록·출시·운영 실무 | [`15_steam_release_ops.md`](docs/15_steam_release_ops.md) |
| **코드 구조, 클래스 설계** | [`16_architecture.md`](docs/16_architecture.md) |
| **CSV 스키마, 세이브, RPC** | [`17_data_schema.md`](docs/17_data_schema.md) |
| 효과음 목록·연결 표 | [`18_sfx_assets.md`](docs/18_sfx_assets.md) |
| **시나리오 모드 (주인공 잭 · Season 3 · 13 Episodes, 미션 표·진급/훈장)** | [`19_scenario_mode.md`](docs/19_scenario_mode.md) |
| **시나리오 대본 (영화 시나리오 형식, 씬·지문·대사)** | [`20_scenario_screenplay.md`](docs/20_scenario_screenplay.md) |
| **시나리오 인물 디자인 시안 (메타휴먼)** | [`21_character_design.md`](docs/21_character_design.md) |

---

## 7. 핵심 수치 빠른 참조

### 비행 (기본기 Falcon)
| 항목 | 값 |
|---|---|
| 순항 / 최대 / 부스트 | 180 / 260 / 380 u/s |
| 스톨 임계 | 70 u/s (1.5초 지속 시 진입, 조작 감도 40%) |
| 부스트 | 3초 지속 / 8초 쿨다운 |
| 고도 상한 | 12,000 m (초과 시 출력 −40%) |

### 조작 (확정안)
```
W 가속 · S 감속 · A/D 롤(기울기)
Space + WASD = 벡터 기동 (상승/하강/좌우)
Ctrl 부스트 · Q 아이템 변경 · Tab 지도(홀드)
휠 / 1 2 3 = 아이템 슬롯 (보조)
LMB 무기/아이템 · RMB 락온 / (지도에서) 핑
```

### 고도 레이어
| 층 | 고도 | 역할 |
|---|---|---|
| 협곡 | 0~1,500m | 최단 경로, 고위험 |
| 운해 | 1,500~5,000m | 표준 경로 |
| **정거장** | **5,000~9,000m** | **POI 전용층 (구름 위)** |
| 성층권 | 9,000~12,000m | 우회로, 출력 감소 |

### 밸런싱 기준선
- **POI 1회 방문 = 약 8초 시간 손실**과 등가여야 함
- **TTK 목표 4~7초**
- 레이스 1판 획득 크레딧 ≈ 350~500 (POI 2회 알차게 쓸 양)

### 네트워크
- 서버 틱 30Hz / 입력 전송 60Hz
- 예측 오차 임계값: 위치 50cm · 회전 2°
- 랙 보상 상한 200ms
- **v1.0 서버 고정비 ₩0** (Steam 릴레이 리슨 서버)

---

## 8. 로컬 세션에서 이어가기

### 저장소 받기

Windows (PowerShell):
```powershell
git clone https://github.com/minkyu0617/ST_AIR_POG.git C:\Users\82109\git\BS_STUDIO
cd C:\Users\82109\git\BS_STUDIO
```

macOS / Linux:
```bash
git clone https://github.com/minkyu0617/ST_AIR_POG.git FPG && cd FPG
```

기본 브랜치가 `main`이라 브랜치 지정이 필요 없습니다. 받은 뒤 확인:
```
git log --oneline -1     # 최신 커밋 확인
ls docs                  # 문서 18종
```

### 세션 시작 체크리스트

1. 위 폴더에서 Claude Code 실행 → **`CLAUDE.md`가 자동으로 읽힙니다** (이 파일로 안내됨)
2. 첫 프롬프트로 맥락 복원:
   ```
   FPG.md 읽고 현재 상황 정리해줘.
   ```
3. 작업 시작 전 **§4의 "이미 끝난 논의"를 확인**해 중복 작업을 피할 것

### 새 작업 세션 시작 프롬프트 예시

**설계 이어가기**
```
FPG.md 와 docs/14_open_questions.md 를 읽고,
D-01(엔진 선택)을 결정할 수 있게 Unreal과 Unity의
장단점을 이 프로젝트 기준으로 비교해줘.
```

**개발 착수**
```
FPG.md 와 docs/16_architecture.md 를 읽고,
M1 수직 슬라이스에 필요한 Unreal 프로젝트 골격을 만들어줘.
FlightMovementComponent 의 SimulateMove() 는
반드시 순수 함수로 분리해야 해.
```

**문서 수정**
```
FPG.md 를 읽고, D-02를 "Q로 변경"으로 확정해서
docs/14 와 docs/03 에 반영해줘.
```

### 세션 종료 체크리스트

세션이 끝나기 전에 **반드시** 아래를 수행하십시오. 이걸 빠뜨리면 다음 세션이 같은 논의를 반복합니다.

- [ ] 내린 결정을 `docs/14_open_questions.md`에 기록 (근거 1~3줄 포함)
- [ ] **이 파일(`FPG.md`) 갱신** — §1 현재 상태 · §4 확정 사항 · §5 다음 할 일 · 상단 최종 갱신일
- [ ] 되돌린 결정이 있으면 **§4 "이미 끝난 논의"에 추가** (같은 실수 방지)
- [ ] 커밋 & 푸시
  ```
  git add -A && git commit -m "docs: ..." && git push
  ```

> 📌 **이 문서를 최신으로 유지하는 것이 가장 중요합니다.**
> 세션이 바뀌면 이전 대화 맥락은 사라지지만, 이 파일은 남습니다.
> 실제로 이 프로젝트에서 제목을 두 번 정했다가 한 번 되돌렸는데, 그 이력이 `docs/14`에 남아 있어 세 번째 반복을 막고 있습니다.

---

## 9. 외부 확인이 필요한 것 (내부에서 판단 금지)

| 항목 | 확인처 |
|---|---|
| 게임 제목 후보의 상표권 | 키프리스 (제9류·제41류) + **변리사** |
| 한-미 조세조약 원천징수율 | **세무사** |
| 국내 게임물 등급 분류 의무 | **게임물관리위원회 / 게임 전문 법률 자문** |
| Steam 수수료·대기기간·이미지 규격·할인 규칙 | Steamworks 문서 (**수시 변경됨**) |

> 설계 문서의 관련 서술은 **일정 수립용 기준값**입니다. 법적·세무적 판단의 근거로 쓰지 마십시오.
