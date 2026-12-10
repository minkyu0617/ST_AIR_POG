# 작업 정리 — 효과음 1차 세트 게임 연결 (D-41)

| 항목 | 내용 |
|---|---|
| 날짜 | 2026-12-07 |
| 요청 | "효과음을 게임에 반영했는지 확인해줘." → "진행하고 테스트도 의도한대로 되는지 진행해줘." |
| 결정 기록 | [14 D-41](../14_open_questions.md) |
| 연결 표 | [18 §18.7](../18_sfx_assets.md) |
| 커밋 | `adf67dc` (브랜치 `claude/project-thread-23815y` → main 병합) |

## 1. 확인 결과 (작업 전)

D-31 의 효과음 44종은 `SourceArt/Audio/SFX/` 원본 WAV 만 있었고, Unreal 임포트·코드 연결은 하나도 없었습니다.
게임에서 나던 소리는 코드로 합성한 코인 차임(`FPGCoinFeedback`)뿐이었습니다.

## 2. 한 일

| 구분 | 내용 | 파일 |
|---|---|---|
| 임포트 | 44개 → `/Game/FPG/Audio/SFX/<Cockpit·World·UI·_Provisional>/`. 이름에 `_Loop` 가 있으면 반복(9종) | `Tools/import_sfx.ps1`, `Tools/import_sfx.py`, `Content/FPG/Audio/SFX/` |
| 효과음 라이브러리 | 목록(`FPG_SFX_LIST`) · 2D/3D 재생 · World 감쇠(300 m~5 km, 로우패스 18 kHz→700 Hz) · 근/원거리 크로스페이드(300 m~2.5 km 등전력) · 엔진 믹스 · 피격 원인 분기 · 효과음 볼륨(`SfxVolume`) 곱하기 · 재생 횟수 집계 | `Source/FPG/Core/Audio/FPGSounds.*` |
| 기체 소리 | 기체마다 붙는 컴포넌트. 내 기체 = 조종석 2D(엔진 3단·애프터버너 점화·기관포 3단·미사일·플레어·록온·경보·실속·피격 4종), 다른 기체 = 3D(원거리 제트·기관포 근/원거리·미사일·플레어·플라이바이·소닉붐), 격추 폭발 | `Source/FPG/Flight/FPGAircraftAudio.*`, 생성은 `FPGAircraftPawn.cpp` BeginPlay |
| 무기·폭발 호출 | 기총·미사일·로켓·대형 탄두·근접 폭발탄·플레어 발사 직후, 탄·기뢰 폭발 | `FPGLoadoutComponent.cpp`, `FPGCombatActors.cpp` |
| UI | 모든 버튼 마우스 오버(`UI_Hover_MFD`)·클릭, 설정 화살표(볼륨=슬라이더 눈금, 나머지=토글), 뒤로·계속하기, 엠블럼 저장, 일시정지 열기, 출격 준비 화면 열기(스캔) | `FPGMenuWidget.*`, `FPGMatchScreens.*`, `FPGTeamSelectWidget.cpp` |
| 설정 | 홈 화면 사운드 탭 효과음 볼륨이 실제로 적용됨 (음악은 여전히 M2) | `FPGMenuWidget.cpp`, `FPGProfileSave.h` |
| 테스트 | `FPG.Audio.SfxCatalog`(코드 목록 ↔ 원본 WAV 1:1) · `SfxAssets`(44개 임포트·루프·채널) · `SfxMix`(크로스페이드·엔진 믹스·피격 분기·감쇠 값) | `Source/FPG/Core/Audio/Tests/FPGSoundsTest.cpp` |
| 자동 경기 보고서 | 끝에 "효과음 (재생 요청 횟수)" — 엔진·조종석 기관포·다른 기체 제트·다른 기체 기관포·폭발 중 0회가 있으면 FAIL | `FPGMatchDirector.cpp` |
| 문제 분리 스위치 | 명령줄 `-FPGNoSfx` = 기체 효과음 끄기 | `FPGAircraftPawn.cpp` |

## 3. 확인 결과 (로컬 PC)

| 확인 | 결과 |
|---|---|
| 임포트 | ✅ 44/44 |
| 빌드 | ✅ FPGEditor Win64 Development |
| 테스트 `run_tests.ps1` | ✅ 데이터 검사 통과 · 자동화 36개 전부 통과 (기존 33 + 새 3) |
| 자동 경기 `run_match.ps1` (상하이, 봇 3) | ✅ 실험실 24/24 · 효과음 5항목 PASS — 엔진 3 · 조종석 기관포 4 · 다른 기체 제트 6 · 다른 기체 기관포 24 · 폭발 56 (그 밖에 플라이바이 8 · 경보 6 · 록온 3 · 미사일 4 · 플레어 5 · 피격 2 · 애프터버너 점화 1) |
| 녹음 `Saved/Audio/FPGMatchAudio.wav` | ✅ 30초 내내 소리 있음 (초당 RMS 약 −17 dB, 교전 구간 최대 0 dBFS) |
| 자동 경기 `run_match.ps1 -Team` (서울) | ✅ RED 2:0 완주 |

## 4. 남은 과제

- [ ] **직접 들어 보기** — 귀로는 확인하지 않았습니다. 엔진 섞임, 기관포 버스트→연사 전환, 경보 우선순위, 3D 거리감, UI 음량을 게임에서 듣고 값 조정.
- [ ] **음량 정리** — 교전 때 마스터 출력이 0 dBFS 까지 올라감(클리핑 직전). 사운드 클래스·믹스(덕킹·동시 재생 제한·리미터)는 M2.
- [ ] **140초 멈춤 조사** — 첫 자동 경기(개인전)가 실전 140초쯤 멈춰 시간 초과(로그·스크린샷이 12:01:03 이후 끊김, 크래시 기록 없음). 같은 설정으로 다시 돌리니 끝까지 돌았고 팀전도 완주 — 원인 불명. 다시 나오면 `-FPGNoSfx` 로 돌려 효과음 탓인지 가르기.
- [ ] 연결 안 한 9종 — `Radio_Squelch`(무전 없음) · `Pilot_G_Breath_Temp`(고G 판정 없음) · `UI_Error` · `UI_Panel_Open_Canopy` · `UI_Scan_Laser/Data` · 마우스 오버 ②③④ · `UI_Slider_Tick_Detent`. 화면별 마우스 오버 배정도 미결정.
- [ ] 엔진 5단 중 low·high 레이어, 풍절음, 아이템 고유음(레이저·레일건·EMP·드론 등) — [18 §18.6](../18_sfx_assets.md)
- [ ] ⚠️ ElevenLabs 상업 이용 조건 — 외부 확인 ([FPG.md §9](../../FPG.md))
