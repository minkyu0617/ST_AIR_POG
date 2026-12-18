# 18. 효과음(SFX) 에셋 목록

ElevenLabs 효과음 API로 생성·선별한 **효과음 1차 세트(44개)** 의 목록과 사용 규칙입니다.
오디오 방향(믹싱 우선순위·엔진 설계)은 [11 §11.5](11_art_audio_direction.md)가 정본이며, 이 문서는 그 방향을 실제 파일로 옮긴 결과를 기록합니다.

| 항목 | 내용 |
|---|---|
| 작성일 | 2026-12-04 |
| 원본 위치 | `SourceArt/Audio/SFX/` (WAV 48kHz/16bit, Git LFS) |
| Unreal 에셋 | `/Game/FPG/Audio/SFX/<같은 폴더>/S_FPG_*` — `Tools/import_sfx.ps1` 로 임포트 (2026-12-07, D-41). 게임 연결은 [18.7](#187-게임-연결-d-41) |
| 생성 도구 | ElevenLabs `eleven_text_to_sound_v2`. 생성 스크립트·스펙·시안은 별도 저장소 `BS_STUDIO/AI_BGM` 의 `tools/sfx_drafts.py`, `tools/sfx_specs/`, `sfx_drafts/` |
| 선별 방식 | 항목마다 시안 2~3개 → A/B/C 청취 선택 → 탈락 항목은 프롬프트 수정 후 재생성 (5회차) |
| 라이선스 | ⚠️ **외부 확인 필요** — ElevenLabs 안내상 무료 플랜은 출처 표기 필요, 유료 플랜은 표기 없이 상업 이용 가능. 약관은 수시로 바뀌므로 출시 전 생성 당시 플랜과 현행 약관을 직접 확인 → [FPG.md §9](../FPG.md) |

## 18.1 폴더와 이름 규칙

```
SourceArt/Audio/SFX/
├─ Cockpit/      # 자기 기체 기준 스테레오. 공간 처리 없이 2D 재생
├─ World/        # 모노. 위치·거리를 엔진이 계산하는 3D 재생
├─ UI/           # 메뉴·설정 화면 (스테레오)
├─ Voice/        # 조종석 경보 음성 "Warning"·"Missile incoming" … (스테레오 2D, D-75 — 지금은 임시 TTS)
└─ _Provisional/ # 임시 — 교체 예정
```

- 파일명은 [11 §11.6](11_art_audio_direction.md) 명명 규칙의 사운드 접두어 `S_` + `FPG` 를 따릅니다: `S_FPG_<이름>.wav`. 임포트한 Unreal 에셋도 같은 이름을 씁니다.
- 같은 소리를 자기 기체(Cockpit)와 적기(World)에서 모두 쓰는 경우, World 쪽에 `_World` 를 붙였습니다 (예: `S_FPG_Cannon_Burst` / `S_FPG_Cannon_Burst_World`). 내용은 같고 채널만 다릅니다(스테레오/모노).
- 게임 제목은 경로·파일명에 넣지 않았습니다 ([CLAUDE.md](../CLAUDE.md)).

## 18.2 에셋 목록

### Cockpit — 자기 기체

| 파일 | 용도 | 재생 시점 | 길이 | 출처 시안 |
|---|---|---|---|---|
| `S_FPG_Engine_Idle_Loop` | 엔진 아이들 (루프) | 스로틀 낮음 | 6.00초 | 1차 `engine_idle_loop` B |
| `S_FPG_Engine_Cruise_Loop` | 순항 (루프) | 스로틀 중간 | 6.00초 | 1차 `engine_cruise_loop` A |
| `S_FPG_Engine_Afterburner_Loop` | 애프터버너 최대추력 (루프) | 애프터버너 ON | 6.00초 | 1차 `engine_afterburner_loop` B |
| `S_FPG_Afterburner_Ignite` | 애프터버너 점화 | 애프터버너 ON 순간 1회 | 2.00초 | 2차 `afterburner_ignite` C |
| `S_FPG_Cannon_Burst` | 기관포 단발 버스트 | 짧게 탭 사격 | 1.48초 | 2차 `cannon_burst` B |
| `S_FPG_Cannon_Fire_Loop` | 기관포 연사 (루프) | 트리거 누르는 동안 | 2.25초 | 2차 `cannon_fire_loop` A |
| `S_FPG_Cannon_Spindown` | 기관포 발사 종료 | 트리거 뗄 때 | 1.00초 | 2차 `cannon_spindown` B |
| `S_FPG_Missile_Launch` | 미사일 발사 (자기 기체) | 미사일 발사 | 3.00초 | 2차 `missile_launch` C |
| `S_FPG_Flare_Dispense` | 플레어 사출 (자기 기체) | 플레어 사출 | 2.00초 | 1차 `flare_dispense` A |
| `S_FPG_Lockon_Tone_Loop` | 록온 톤 (루프) | 록온 유지 중 | 3.00초 | 1차 `lockon_tone_loop` A |
| `S_FPG_Missile_Warning_Loop` | 미사일 경보 (루프) | 적 미사일 접근 | 2.25초 | 2차 `missile_warning_loop` C |
| `S_FPG_Stall_Warning_Loop` | 실속 경고 (루프) | 실속 상태 | 2.25초 | 2차 `stall_warning_loop` B |
| `S_FPG_Radio_Squelch` | 무전 스퀠치 | 무전 시작/끝 | 1.00초 | 1차 `radio_squelch` B |
| `S_FPG_Hit_Bullet` | 피격: 총알·기관포 | 총알류에 맞음 | 2.00초 | 1차 `hit_fuselage` A |
| `S_FPG_Hit_Missile_Proximity` | 피격: 미사일 근접 폭발 | 미사일 근접신관 피해 | 3.00초 | 2차 `hit_missile_proximity` A |
| `S_FPG_Hit_Flak` | 피격: 대공포 파편 | 대공포 피해 | 2.00초 | 2차 `hit_flak` B |
| `S_FPG_Hit_Collision` | 피격: 충돌·파편 | 충돌, 잔해 피해 | 2.00초 | 2차 `hit_collision` A |

### World — 3D 공간 배치 (모노)

| 파일 | 용도 | 재생 시점 | 길이 | 출처 시안 |
|---|---|---|---|---|
| `S_FPG_Flyby_Jet` | 외부 플라이바이 | 적기·아군기 근접 통과 | 6.00초 | 1차 `flyby_external` C |
| `S_FPG_Cannon_Burst_World` | 기관포 (적기) | 근거리 적기 사격 | 1.48초 | 2차 `cannon_burst` B |
| `S_FPG_Cannon_Fire_Loop_World` | 기관포 연사 (적기) | 근거리 적기 연사 | 2.25초 | 2차 `cannon_fire_loop` A |
| `S_FPG_Missile_Launch_World` | 미사일 발사 (적기) | 적기 미사일 발사 | 3.00초 | 2차 `missile_launch` C |
| `S_FPG_Flare_Dispense_World` | 플레어 (적기) | 적기 플레어 | 2.00초 | 1차 `flare_dispense` A |
| `S_FPG_Explosion_Air_Near` | 공중 폭발 근거리 | 격추, 약 300m 이내 | 5.00초 | 1차 `explosion_midair` A |
| `S_FPG_Explosion_Air_Far` | 공중 폭발 원거리 | 격추, 약 2.5km 이상 | 4.00초 | 2차 `explosion_air_far` B |
| `S_FPG_Cannon_Far` | 원거리 기관포 | 먼 거리 교전음 | 2.00초 | 2차 `cannon_far` B |
| `S_FPG_Jet_Far_Loop` | 원거리 제트 (루프) | 먼 거리 비행 중인 기체 | 4.00초 | 2차 `jet_far_loop` A |
| `S_FPG_Sonic_Boom` | 소닉붐 | 초음속 통과 | 4.00초 | 1차 `sonic_boom` A |

### UI — 메뉴·설정 화면

| 파일 | 용도 | 재생 시점 | 길이 | 출처 시안 |
|---|---|---|---|---|
| `S_FPG_UI_Hover_MFD` | 마우스 오버 ① 계기판 버튼형 | 마우스 오버 | 0.15초 | 3차 `ui_hover_mfd` A |
| `S_FPG_UI_Hover_Low` | 마우스 오버 ② 낮고 묵직한 틱 | 마우스 오버 | 0.15초 | 3차 `ui_hover_low` A |
| `S_FPG_UI_Hover_Radar` | 마우스 오버 ③ 레이더 핑형 | 마우스 오버 | 0.15초 | 3차 `ui_hover_radar` A |
| `S_FPG_UI_Hover_Mech` | 마우스 오버 ④ 기계식 클릭형 | 마우스 오버 | 0.15초 | 3차 `ui_hover_mech` B |
| `S_FPG_UI_Click` | 클릭·확인 | 버튼 클릭 | 0.48초 | 2차 `ui_click` B |
| `S_FPG_UI_Toggle` | 설정 변경 (토글·선택) | 설정값 변경 | 0.48초 | 2차 `ui_toggle` A |
| `S_FPG_UI_Slider_Tick_Digital` | 슬라이더 눈금 ① 디지털 | 슬라이더 한 칸 이동 | 0.10초 | 3차 `ui_slider_tick_digital` B |
| `S_FPG_UI_Slider_Tick_Detent` | 슬라이더 눈금 ② 로터리 노브 | 슬라이더 한 칸 이동 | 0.10초 | 3차 `ui_slider_tick_detent` A |
| `S_FPG_UI_Save` | 저장 완료 | 설정 저장 | 1.00초 | 2차 `ui_save` A |
| `S_FPG_UI_Back` | 뒤로·취소 | 뒤로, 취소, 창 닫기 | 0.35초 | 3차 `ui_back` A |
| `S_FPG_UI_Error` | 오류·불가 | 불가능한 동작 | 0.48초 | 2차 `ui_error` A |
| `S_FPG_UI_Panel_Open_HUD` | 창 열기 HUD 슬라이드 | 창·패널 열기 | 0.48초 | 4차 `ui_panel_open_hud` C |
| `S_FPG_UI_Panel_Open_Canopy` | 창 열기 기계식 해치 | 창·패널 열기 | 0.55초 | 3차 `ui_panel_open_canopy` A |
| `S_FPG_UI_Scan_Laser` | 스캔 ① 레이저 빔 스윕 | 스캔 연출 | 1.20초 | 5차 `ui_scan_laser` A |
| `S_FPG_UI_Scan_Data` | 스캔 ② 데이터 분석 | 스캔 연출 | 1.20초 | 5차 `ui_scan_data` A |
| `S_FPG_UI_Scan_HUD` | 스캔 ③ 전투기 HUD 타깃 스캔 | 스캔 연출 | 1.20초 | 5차 `ui_scan_hud` B |

### _Provisional — 임시

| 파일 | 용도 | 재생 시점 | 길이 | 출처 시안 |
|---|---|---|---|---|
| `S_FPG_Pilot_G_Breath_Temp` | 고G 호흡 (임시) | 캐릭터 확정 후 교체 | 4.00초 | 1차 `pilot_g_breath` B |

## 18.3 사용 규칙

### 피격음은 맞은 원인으로 분기

| 맞은 원인 | 재생 파일 |
|---|---|
| 총알·기관포 | `S_FPG_Hit_Bullet` |
| 미사일 근접 폭발 | `S_FPG_Hit_Missile_Proximity` |
| 대공포 | `S_FPG_Hit_Flak` |
| 충돌·잔해 | `S_FPG_Hit_Collision` |

### 기관포는 3단 구성

짧게 쏠 때 `Cannon_Burst`, 누르는 동안 `Cannon_Fire_Loop` 반복, 뗄 때 `Cannon_Spindown`.
짧은 버스트를 반복 재생하면 끊겨 들리므로 연사는 루프로 처리합니다.

### 엔진 레이어

스로틀에 따라 `Engine_Idle_Loop` → `Engine_Cruise_Loop` → `Engine_Afterburner_Loop` 를 볼륨·피치로 섞고, 부스트 진입 순간 `Afterburner_Ignite` 를 한 번 재생합니다.
⚠️ [11 §11.5](11_art_audio_direction.md)는 **5단 레이어(idle/low/mid/high/boost)** 를 요구합니다. 현재는 3단이라 low·high 레이어가 비어 있습니다 → 18.6.

### 3D 공간감 — 엔진(MetaSounds·Attenuation)에서 구현

파일에는 거리감이 들어 있지 않습니다. `World/` 파일은 모노로 넣고 아래를 거리에 연결합니다.

1. **거리 감쇠**: 멀수록 음량 감소.
2. **고음 차단(로우패스)**: 공기가 고음을 먼저 흡수하므로 멀수록 고음을 깎습니다.
3. **근거리·원거리 레이어 크로스페이드**: `Explosion_Air_Near` ↔ `Explosion_Air_Far`, `Cannon_Burst_World` ↔ `Cannon_Far`, `Flyby_Jet` ↔ `Jet_Far_Loop`. 근거리 소리의 볼륨만 줄이면 먼 소리처럼 들리지 않습니다.
4. **음속 지연 (선택)**: 소리는 초속 약 343m라 1.7km 밖 폭발은 섬광보다 약 5초 늦게 들립니다. 아케이드 게임에서는 격추 손맛을 해칠 수 있어 끄거나 줄이는 쪽을 권장합니다.
5. **도플러**: 적기 근접 통과음은 [11 §11.5](11_art_audio_direction.md)가 장르 시그니처로 지정한 소리입니다. `Flyby_Jet` 자체에 도플러가 들어 있으므로, 엔진 도플러를 겹칠지는 청취 후 결정합니다.

> 🟡 **아래 구간 값은 브라우저 미리듣기에서 정한 출발점일 뿐, 게임 안에서 검증하지 않았습니다.** 실제 값은 맵 크기·속도에 맞춰 플레이테스트로 정하고, 정해지면 밸런스 수치처럼 데이터로 뺍니다 ([10 §10.5](10_tech_stack.md)).
>
> | 항목 | 출발점 |
> |---|---|
> | 근거리 → 원거리 크로스페이드 | 약 300 m ~ 2.5 km |
> | 로우패스 차단 주파수 | 근거리 약 18 kHz → 5 km 약 700 Hz |

### UI 사운드 원칙

- 확인음은 올라가고, 취소음은 내려가고, 오류음은 부드럽지만 구별되게 합니다.
- 마우스 오버·슬라이더는 반복이 잦아 0.1~0.15초로 자르고 다른 UI보다 약 6dB 작게 맞췄습니다.
- 마우스 오버 4종·슬라이더 2종을 모두 보관했습니다. **한 화면 안에서는 한 종류로 통일**합니다. 어느 화면에 무엇을 쓸지는 미결정입니다.
- 설정 화면의 효과음 OFF 옵션 요구사항은 [09](09_ui_ux_flow.md)를 따릅니다.

## 18.4 후처리 기준

| 구분 | 처리 |
|---|---|
| 공통 | mp3 → WAV 48kHz/16bit |
| Cockpit·World | 피크 약 -1 ~ -1.5 dBFS 정규화 |
| World | 모노 다운믹스 |
| UI 마우스 오버·슬라이더 | 앞쪽 무음 제거 → 0.15초/0.1초로 자르고 30ms 페이드아웃, 피크 -10 dBFS |
| UI 기타 | 앞쪽 무음 제거, 피크 -4 dBFS |

ElevenLabs는 최소 0.5초로 생성하므로 짧은 UI 소리는 잘라서 씁니다. 최종 음량 밸런스는 [11 §11.5](11_art_audio_direction.md) 우선순위(경고 > 자기 엔진 > 무기 > …)에 맞춰 엔진의 사운드 클래스·믹스에서 잡습니다.

## 18.5 생성 프롬프트 (확정본)

모든 프롬프트 끝에 `, sound effect only, no voices, no music` 이 자동으로 붙습니다. 다시 생성할 때는 `AI_BGM` 저장소에서 `.venv\Scripts\python tools\sfx_drafts.py tools\sfx_specs\<스펙>.json` 을 실행합니다.

| 출처 시안 | 사용 파일 | 프롬프트 |
|---|---|---|
| 1차 `engine_idle_loop` B | `S_FPG_Engine_Idle_Loop` | fighter jet turbofan idle hum heard from inside the cockpit, steady low whine |
| 1차 `engine_cruise_loop` A | `S_FPG_Engine_Cruise_Loop` | fighter jet cockpit interior at cruise speed, muffled engine roar and wind rush over canopy |
| 1차 `engine_afterburner_loop` B | `S_FPG_Engine_Afterburner_Loop` | fighter jet afterburner at full thrust from the cockpit, intense deep rumbling roar |
| 2차 `afterburner_ignite` C | `S_FPG_Afterburner_Ignite` | fighter jet afterburner light-off heard from the cockpit, sharp low-frequency thump followed by a rising deep rumble, punchy and tight, no long whoosh tail |
| 2차 `cannon_burst` B | `S_FPG_Cannon_Burst`, `S_FPG_Cannon_Burst_World` | 20mm rotary cannon firing from inside a fighter cockpit, extremely high rate of fire, continuous tearing buzz like ripping cloth, mechanical and violent, short burst |
| 2차 `cannon_fire_loop` A | `S_FPG_Cannon_Fire_Loop`, `S_FPG_Cannon_Fire_Loop_World` | 20mm rotary cannon sustained fire from inside a fighter cockpit, extremely high rate of fire, continuous tearing buzz, steady intensity |
| 2차 `cannon_spindown` B | `S_FPG_Cannon_Spindown` | rotary cannon barrels spinning down after firing stops, mechanical whir fading, short |
| 2차 `missile_launch` C | `S_FPG_Missile_Launch`, `S_FPG_Missile_Launch_World` | air-to-air missile release from a fighter jet heard from the cockpit, metallic clunk of the rail release then sharp rocket motor ignition roar quickly receding into the distance |
| 1차 `flare_dispense` A | `S_FPG_Flare_Dispense`, `S_FPG_Flare_Dispense_World` | countermeasure flares dispensing from a jet, rapid sequence of pops and sizzling burn |
| 1차 `lockon_tone_loop` A | `S_FPG_Lockon_Tone_Loop` | military fighter radar missile lock-on tone, steady continuous high-pitched electronic tone |
| 2차 `missile_warning_loop` C | `S_FPG_Missile_Warning_Loop` | fighter jet radar warning receiver missile launch alert, fast high-pitched two-tone electronic beeping, clean synthetic tones, no static |
| 2차 `stall_warning_loop` B | `S_FPG_Stall_Warning_Loop` | aircraft cockpit stall warning, clean electronic warbling alarm tone, repeating, synthetic |
| 1차 `radio_squelch` B | `S_FPG_Radio_Squelch` | military radio static burst and squelch click, short |
| 1차 `hit_fuselage` A | `S_FPG_Hit_Bullet` | bullets hitting a fighter jet fuselage, sharp metallic impacts, heard from inside the cockpit |
| 2차 `hit_missile_proximity` A | `S_FPG_Hit_Missile_Proximity` | missile proximity fuse explosion right next to a fighter jet heard from the cockpit, heavy concussive blast with shrapnel rattling against the metal fuselage and canopy |
| 2차 `hit_flak` B | `S_FPG_Hit_Flak` | anti-aircraft flak burst exploding near an aircraft, sharp crack followed by shrapnel peppering the metal fuselage, heard from the cockpit |
| 2차 `hit_collision` A | `S_FPG_Hit_Collision` | heavy debris colliding with a fighter jet, violent metal crunch and scraping, structural groan, heard from the cockpit |
| 1차 `flyby_external` C | `S_FPG_Flyby_Jet` | fighter jet high-speed low altitude flyby, strong doppler shift, ear-splitting roar fading away |
| 1차 `explosion_midair` A | `S_FPG_Explosion_Air_Near` | distant mid-air jet explosion, deep boom with falling debris, long reverberant tail |
| 2차 `explosion_air_far` B | `S_FPG_Explosion_Air_Far` | very distant mid-air explosion miles away, muffled low rumble, dull thud with no high frequencies, rolling thunder-like tail |
| 2차 `cannon_far` B | `S_FPG_Cannon_Far` | distant aircraft rotary cannon fire far away in the sky, muffled buzzing burst, thin and dull |
| 2차 `jet_far_loop` A | `S_FPG_Jet_Far_Loop` | distant jet aircraft engine far away in the sky, faint low rumble and soft roar, steady |
| 1차 `sonic_boom` A | `S_FPG_Sonic_Boom` | sonic boom double crack outdoors, rolling thunderous echo |
| 3차 `ui_hover_mfd` A | `S_FPG_UI_Hover_MFD` | single tiny soft digital blip like a fighter jet cockpit multifunction display button highlight, clean sine tone, very short, gentle attack, quiet, no reverb |
| 3차 `ui_hover_low` A | `S_FPG_UI_Hover_Low` | very short muted low-mid tick for a modern military shooter menu hover, dull soft thud with a faint metallic edge, tight, dry, quiet |
| 3차 `ui_hover_radar` A | `S_FPG_UI_Hover_Radar` | extremely short faint radar ping blip for a military HUD menu hover, soft high tone with a tiny tail, minimal, quiet |
| 3차 `ui_hover_mech` B | `S_FPG_UI_Hover_Mech` | tiny soft mechanical cockpit button detent tick, very short, dry, quiet, subtle |
| 2차 `ui_click` B | `S_FPG_UI_Click` | crisp short digital click for a military jet cockpit style menu button press, tactile, clean |
| 2차 `ui_toggle` A | `S_FPG_UI_Toggle` | short mechanical cockpit toggle switch flip combined with a soft electronic blip, crisp |
| 3차 `ui_slider_tick_digital` B | `S_FPG_UI_Slider_Tick_Digital` | extremely short soft digital tick for each step of a settings slider in a military game menu, tiny and dry, quiet |
| 3차 `ui_slider_tick_detent` A | `S_FPG_UI_Slider_Tick_Detent` | tiny mechanical rotary knob detent click from an aircraft cockpit panel, single click, very short and dry |
| 2차 `ui_save` A | `S_FPG_UI_Save` | satisfying confirmation chime for saving settings in a military jet game menu, two rising clean electronic tones, short |
| 3차 `ui_back` A | `S_FPG_UI_Back` | short soft two-step descending digital tone for going back or cancelling in a military jet game menu, falling pitch, clean, dry |
| 2차 `ui_error` A | `S_FPG_UI_Error` | short low digital deny buzz for an invalid action in a military game menu, two quick low tones |
| 4차 `ui_panel_open_hud` C | `S_FPG_UI_Panel_Open_HUD` | quick futuristic HUD display powering on as a menu panel opens, short rising digital chirp with a soft glassy shimmer, crisp start, clean, dry, no whoosh, no wind |
| 3차 `ui_panel_open_canopy` A | `S_FPG_UI_Panel_Open_Canopy` | short pneumatic hiss with a soft mechanical latch click, like a cockpit panel unlocking and sliding open, tight and quick |
| 5차 `ui_scan_laser` A | `S_FPG_UI_Scan_Laser` | sci-fi movie scanner sound, a thin laser beam sweeping across a target, smooth rising and falling electronic hum with a fine high-frequency shimmer, ends with a soft confirmation beep, cinematic and clean |
| 5차 `ui_scan_data` A | `S_FPG_UI_Scan_Data` | movie computer scanning and analyzing data, rapid soft digital chirps and blips cascading quickly over a gentle rising electronic tone, ending with a crisp lock-on chime, high-tech thriller interface |
| 5차 `ui_scan_hud` B | `S_FPG_UI_Scan_HUD` | fighter jet HUD target scan in an action movie, a warm electronic sweep moving across the display with subtle pulsing ticks, finishing in a short double beep, cinematic, clean, no wind noise |
| 1차 `pilot_g_breath` B | `S_FPG_Pilot_G_Breath_Temp` | pilot heavy strained breathing through an oxygen mask under high g-force, grunting |

## 18.6 빠진 것 / 남은 작업

| 항목 | 상태 | 근거 |
|---|---|---|
| Unreal 임포트 + 거리 감쇠·로우패스·근/원거리 크로스페이드 + 게임 연결 | ✅ 2026-12-07 (D-41) — MetaSounds 는 안 씀(코드 감쇠) | 18.7 |
| 무전 스퀠치 · 고G 호흡(임시) · 오류음 · 창 열기(해치) · 스캔 ①② · 마우스 오버 ②③④ · 슬라이더 ② | 🟡 임포트만, 연결 안 함 (무전·고G 판정·오류 상황이 아직 없음) | 18.7 |
| 음향 믹스 (사운드 클래스·덕킹·동시 재생 제한) | ❌ 없음 — 볼륨은 재생마다 효과음 설정을 곱함 | [11 §11.5](11_art_audio_direction.md) |
| 엔진 low·high 레이어 (5단 중 2단) | ❌ 없음 | [11 §11.5](11_art_audio_direction.md) |
| **풍절음** (속도 비례) | ❌ 없음 | [11 §11.5](11_art_audio_direction.md) 우선순위 5 |
| 기관포·미사일 외 **아이템 효과음** (아이템 16종) | ❌ 없음 | [06](06_combat_items.md) |
| 카운트다운 비프 | ❌ 없음 (현재 코드 생성음일 수 있음 — 확인 필요) | [02](02_core_gameplay.md) |
| 경보 음성 4개 (`Voice/S_FPG_VO_*`, D-75) | 🟡 **임시 TTS** — Piper LibriTTS(CC BY 4.0, 화자 372) + 무전 후처리. 최종 음성으로 같은 이름에 덮어쓰고 `Tools/import_sfx.ps1` | [14 D-75](14_open_questions.md) |
| 조종사 음성 (호흡·고G·피격 반응) | 🟡 캐릭터 결정 후 제작. 지금은 `_Provisional/S_FPG_Pilot_G_Breath_Temp` 임시 | — |
| UI 화면별 마우스 오버·슬라이더 배정 | 🟡 미결정 | 18.3 |
| ElevenLabs 상업 이용 조건 | ⚠️ 외부 확인 | [FPG.md §9](../FPG.md) |

## 18.7 게임 연결 (D-41)

코드 위치: 목록·재생 `Source/FPG/Core/Audio/FPGSounds.*` · 기체 소리 `Source/FPG/Flight/FPGAircraftAudio.*`(기체마다 붙는 컴포넌트) · UI 는 `UFPGMenuButton`.
효과음 볼륨 설정(`SfxVolume`)은 재생할 때마다 곱합니다. 소리만 냅니다 — 판정·자원과 무관 (P3).

| 사건 | 내 기체 (Cockpit 2D) | 다른 기체 (World 3D) | 호출 위치 |
|---|---|---|---|
| 엔진 | `Engine_Idle/Cruise/Afterburner_Loop` 를 스로틀·부스트로 섞음 (아이들↔순항 스로틀 0.2~0.7 등전력, 부스트 시 순항 ×0.25 + 애프터버너), 피치 0.92~1.12 | `Jet_Far_Loop` 를 몸에 붙임 (볼륨 0.6~1.0, 스로틀) | `FPGAircraftAudio` 틱 |
| 부스트 켬 | `Afterburner_Ignite` 1회 | — | 틱 (상승 에지) |
| 기총 | 첫 발 `Cannon_Burst` → 0.3초 넘게 누르면 버스트 페이드 + `Cannon_Fire_Loop` → 0.2초 발사 없으면 루프 끄고 `Cannon_Spindown` | 첫 발 `Cannon_Burst_World`/`Cannon_Far` 근/원거리 섞기 → 길면 `Cannon_Fire_Loop_World`(근거리 가중치) | `UFPGLoadoutComponent::FireGun` |
| 미사일·로켓·대형 탄두·근접 폭발탄 | `Missile_Launch` | `Missile_Launch_World` | `FireProjectile` · `FireBurstProjectile` |
| 플레어 | `Flare_Dispense` | `Flare_Dispense_World` | `UseFlare` |
| 록온 중 | `Lockon_Tone_Loop` (경보가 울리면 0.35 로 낮춤 — 경고 우선) | — | 틱 |
| 적이 나를 락온·조준 (`EFPGWarn::Lock·Aim`) | `Missile_Warning_Loop` | — | 틱 |
| 실속 | `Stall_Warning_Loop` | — | 틱 |
| 긴급 경보 음성 (D-75) | 위협(미사일 접근 > 록온·조준 당함 > 적기 접근)이 생기면 `VO_Warning` 3번(1초 간격) → `VO_Missile_Incoming` / `VO_Enemy_Lock` / `VO_Enemy_Approaching` 한 마디. 말하는 동안 `Missile_Warning_Loop` ×0.4. 순서 규칙·수치는 [14 D-75](14_open_questions.md) · `DT_CombatTuning THREAT_*` | — | 틱 (`TickThreatAlert`) |
| 피격 | 18.3 표대로 분기: 기총·레일건·레이저·드론 → `Hit_Bullet` / 미사일·로켓·대형 탄두·기뢰 → `Hit_Missile_Proximity` / 이지스 근접 폭발탄 → `Hit_Flak` / 공격자 없음(지형·잔해) → `Hit_Collision`. 같은 소리 0.15초 안 반복 생략 | — | Health `OnDamaged` |
| 근접 통과 | — | 250 m 안으로 다가오면 `Flyby_Jet` (기체별 4초 쿨다운), 그때 부스트 중이면 `Sonic_Boom` 도 (아케이드 해석 — 실제 음속 판정 없음) | 틱 |
| 격추 | `Explosion_Air_Near`/`Far` 근/원거리 섞기 | 같음 | Health `OnDeath` |
| 탄 폭발 | — | `Explosion_Air_Near`/`Far` — 명중 0.55 · 빗나감 0.3 · 광역 0.8~1.0 · 기뢰 0.7 | `AFPGProjectile::Explode` · `AFPGMine` |
| UI | 모든 버튼: 마우스 오버 `UI_Hover_MFD`(전 화면 통일, 화면별 배정은 미결정) · 클릭 `UI_Click` / 설정 화살표: 막대 있는 줄(볼륨) `UI_Slider_Tick_Digital`, 나머지 `UI_Toggle` / 뒤로·계속하기 `UI_Back` / 엠블럼 저장 `UI_Save` / 일시정지 열기 `UI_Panel_Open_HUD` / 출격 준비 화면 열기 `UI_Scan_HUD` | — | `UFPGMenuButton` · `UFPGPauseWidget` · `UFPGTeamSelectWidget` |

**World 감쇠** (`FPGSounds::WorldAttenuation`, 18.3 출발점 그대로): 300 m 안 감쇠 없음 → 5 km 에서 −50 dB(NaturalSound), 로우패스 18 kHz(300 m) → 700 Hz(5 km). 근/원거리 크로스페이드 300 m ~ 2.5 km 등전력(cos/sin). 음속 지연·엔진 도플러는 안 씀.

**자동 확인**: `FPG.Audio.SfxCatalog`(코드 목록 ↔ 원본 WAV 1:1) · `FPG.Audio.SfxAssets`(48개 임포트·루프·채널) · `FPG.Audio.SfxMix`(크로스페이드·엔진 믹스·피격 분기·감쇠 값). `run_match.ps1` 보고서 끝에 "효과음 (재생 요청 횟수)" — 엔진·기관포·다른 기체 제트·다른 기체 기관포·폭발이 한 번도 안 울리면 FAIL. 실전 첫 30초 마스터 출력 녹음 `Saved/Audio/FPGMatchAudio.wav`. 명령줄 `-FPGNoSfx` = 기체 효과음 끄기(문제 분리용).
