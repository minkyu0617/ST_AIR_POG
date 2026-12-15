# 2026-12-10 전투기 디자인 v4 — 11종 새 형상 (D-60 · D-61)

> **한 줄 요약**: 전투기 10종을 무광 건메탈 스타일로 전부 다시 만들고 정찰기 SENTINEL 을 새로 그렸습니다.
> 웹에서 돌려 볼 수 있습니다. **디자인 시안 단계이며 게임에는 아직 들어가지 않았습니다.**

## 요청 (대장, 2026-12-09 ~ 10)
1. "지금 있는 전투기 디자인들을 이런 식으로 세련되게 개선해줘." (시안 이미지 3장)
2. "전투기 디자인 3D렌더링해서 회전하며 볼 수 있게 해줘."
3. "정찰기 컨셉의 전투기가 필요해." → SENTINEL 신규, BULWARK 는 대형 폭격형으로
4. SENTINEL · HALCYON · BULWARK 는 보낸 이미지대로, STILETTO 와 나머지 일곱 기체도 같은 방향으로 개선
5. 능력치 현황은 항상 보이게

## 결과

| 기체 (ID) | 역할 | 새 형상의 특징 | 기준 |
|---|---|---|---|
| HALCYON (`AIRCRAFT_FALCON`) | 균형형 | 쌍발 · 기울어진 수직꼬리 2장 · 각진 흡입구 · 앞날개 · 미사일 4발 | 대장 이미지 |
| BULWARK (`AIRCRAFT_BASTION`) | 대형 폭격 | 날개와 이어지는 넓은 동체 · 등 위 대형 엔진 2기 · 꼬리 노즐 4개 · 대형 미사일 4발 | 대장 이미지 |
| SENTINEL (`AIRCRAFT_SENTINEL`) **신규** | 정찰 | 세운 나셀 + 위를 보는 로터 · 깊은 배와 얇은 꼬리 · 기수 아래 센서 | 대장 이미지 |
| STILETTO (`AIRCRAFT_DART`) | 고속 요격 | 바늘 같은 기수 · 꺾인 삼각 날개 · 붙어 있는 쌍발 | 새로 설계 |
| MANTIS (`AIRCRAFT_WHISPER`) | 선회 | 앞으로 뻗은 날개 · 큰 앞날개 | 새로 설계 |
| NOVA (`AIRCRAFT_COMET`) | 부스트 | 날개 가운데 대형 엔진 2기 + 꼬리 1기 | 새로 설계 |
| BRAVADO (`AIRCRAFT_VEX`) | 돌격 | 넓은 어깨 · 짧고 굵은 날개 · 기수 양옆 기관포 | 새로 설계 |
| SOLSTICE (`AIRCRAFT_ZENITH`) | 고고도 | 길고 가는 날개 + 꺾인 끝 · V자 꼬리 · 단발 | 새로 설계 |
| NOCTURNE (`AIRCRAFT_PHANTOM`) | 스텔스 | 꼬리 없는 박쥐 날개 · 등 위 흡입구 · 납작한 노즐 | 새로 설계 |
| WARDEN (`AIRCRAFT_ARSENAL`) | 미사일 캐리어 | 넓고 두꺼운 동체 · 미사일 10발 | 새로 설계 |
| SERAPH (`AIRCRAFT_RAPTOR`) | 제공 | 앞날개 · 낫 모양 주익 · 크게 벌린 꼬리(여섯 날개 인상) | 새로 설계 |

- **공통 마감**: 무광 건메탈 + 촘촘한 패널 선 + 주황 정비 표식 + 꼬리 번호.
- **보는 곳**: 웹 [전투기 3D 격납고](https://claude.ai/artifact/6VNrYNc9rTe1sRszDU6qBi) (대장 계정만 열림, 11종 · 능력치 항상 표시).
  라인업 `SourceArt/Aircraft/Sheets/FPG_Lineup_v4.png`, 기체별 시트 `FPG_Sheet_v4_<이름>.png`.

## 이미지를 옮길 때 판단한 것
- **SENTINEL**: 이미지에서 정면만 로터가 앞을 보고 나머지는 위를 봄 → 대장 지시로 **위를 보는 쪽** 기준.
- **BULWARK**: 상면·하면에 SENTINEL 그림(프로펠러)이 섞여 있음 → 정면·측면·후면 기준, 프로펠러 없음.
- 바퀴 · 열린 무장창은 비행 자세라 뺌. 이미지 속 회사명 · 기체명 · 국적 표식은 쓰지 않음.

## 바뀐 파일
- `Tools/blender/make_aircraft_real.py` — 11종 형상 값(`A.SPEC`), 덧붙임(`EXTRA`: 엔진·흡입구·미사일·로터·기관포), 색(`V4`), 옵션 `--glb` `--sheet` `--shape`
- `Tools/blender/make_aircraft.py` — 측면 윗선·아랫선 분리(`ztop`·`zbot`), 어깨 단면(`zch`·`belly`·`keel`), 날개 하반각(`droop`)
- `Tools/blender/aircraft_sheet.py` (신규) — 설계도풍 시트 · 형상 미리보기
- `SourceArt/Aircraft/Sheets/` (신규) · `SourceArt/Aircraft/Viewer/index.html` (신규, 웹 뷰어 원본 — GLB 는 아티팩트 자산에만 있음)
- **게임 코드 · 데이터 · `Content/` 는 바꾸지 않음.** 게임은 지금도 v3 모델 10종을 씀.

다시 굽기 (`Tools/blender` 에서, 기체당 3~5분):

```powershell
& "C:\Program Files\Blender Foundation\Blender 5.3\blender.exe" -b --factory-startup -P make_aircraft_real.py -- <출력폴더> AIRCRAFT_DART --sheet --glb
```

`--shape` 만 주면 굽지 않고 몇 초 만에 형상만 확인. ID 를 빼면 전부 굽고, 출력 폴더를 빼면 `SourceArt/Aircraft` 의 v3 원본을 덮어씀.

## 확인한 것 · 안 한 것
- ✅ 11종 굽기 오류 없이 끝남, 시트를 하나씩 눈으로 확인 (HALCYON · BULWARK · SENTINEL 은 이미지와 나란히 대조)
- ✅ 뷰어의 능력치 표시는 넓은 화면(1280) · 휴대폰 폭(390)에서 확인
- ❌ 뷰어에 올린 **3D 모델이 실제로 뜨는지는 직접 열어 확인하지 못함** (올리기까지만 확인)
- ❌ Unreal 임포트 · 게임 화면 · 자동화 테스트 안 함 (게임 쪽 변경 없음)
- 알려진 흠: SENTINEL 꼬리 번호가 안 보임(생성기는 고쳤고 다시 구우면 나옴)

## 대장이 정할 것
1. **게임에 넣을지** — 넣는다면 11종 그대로인지, 고칠 기체가 있는지
2. **SENTINEL 자리** — 11번째 기체로 추가할지, 미결정인 HAULER 자리에 넣을지(D-33)
3. **SENTINEL 능력치** — 제안값 속도 22 · 가속 16 · 선회 26 · 내구 14 · 부스트 22 (합 100). 게임 데이터에는 없음

## ⚠️ 출시 전 권리 확인 (외부 확인 사항)
- **HALCYON** — 실존 F-22 와 많이 닮음 (대장 이미지대로 만든 결과)
- **NOVA** — 날개에 엔진을 끼운 배치가 SR-71 을 떠올리게 함
- 대장이 보낸 이미지 자체의 출처 · 사용권도 함께 확인 필요
- 안전하지 않다고 나오면 꼬리 · 흡입구 · 엔진 배치를 바꿔 거리를 벌릴 수 있음
- **2026-12-15 검토 결과**: 바꾸는 안을 BEFORE & AFTER 로 보여 드렸고, 대장이 **지금 모습 유지 · 출시 전 재검토**로 결정.
  안은 `make_aircraft_real.py` 의 `apply_alt()` (`--alt` 를 줄 때만 씀), 비교 이미지 `SourceArt/Aircraft/Sheets/FPG_BeforeAfter_HALCYON.png` · `FPG_BeforeAfter_NOVA.png`.
  다시 뽑기: `blender -b --factory-startup -P make_aircraft_real.py -- <출력폴더> AIRCRAFT_FALCON,AIRCRAFT_COMET --alt --sheet`

## 게임에 넣을 때 할 일
1. 11종을 다시 구워 `SourceArt/Aircraft` 의 FBX · 텍스처 교체 → `Tools/blender/make_aircraft.ps1` 로 임포트
2. `FPGAircraftBody.cpp` 의 `BakedColor` 를 생성기 `V4` 색으로 교체 (모델 교체와 **반드시 함께** — 따로 바꾸면 도장 밝기가 틀어짐)
3. `FModelFit` 을 아래 값으로 교체 (생성기가 출력한 값)

```cpp
{ TEXT("AIRCRAFT_FALCON"),   { -8.33f, 0.67f, -0.08f, 0.40f, 2, -4.06f, 5.42f, -0.22f } },
{ TEXT("AIRCRAFT_DART"),     { -9.36f, 0.51f,  0.00f, 0.44f, 2, -6.16f, 4.88f, -0.16f } },
{ TEXT("AIRCRAFT_BASTION"),  { -10.28f, 1.53f, -0.07f, 0.33f, 4, -5.62f, 8.07f, -0.63f } },
{ TEXT("AIRCRAFT_WHISPER"),  { -8.19f, 0.52f, -0.03f, 0.36f, 2,  0.00f, 5.97f,  0.41f } },
{ TEXT("AIRCRAFT_COMET"),    { -9.28f, 0.00f,  0.00f, 0.50f, 1, -5.93f, 5.51f, -0.19f } },
{ TEXT("AIRCRAFT_VEX"),      { -8.53f, 0.75f, -0.05f, 0.47f, 2, -3.91f, 5.31f, -0.18f } },
{ TEXT("AIRCRAFT_ZENITH"),   { -8.19f, 0.00f,  0.00f, 0.46f, 1, -2.27f, 7.76f,  0.58f } },
{ TEXT("AIRCRAFT_PHANTOM"),  { -5.37f, 0.64f,  0.11f, 0.30f, 2, -3.58f, 7.47f, -0.19f } },
{ TEXT("AIRCRAFT_ARSENAL"),  { -9.63f, 1.20f, -0.06f, 0.52f, 2, -4.01f, 7.27f, -0.22f } },
{ TEXT("AIRCRAFT_RAPTOR"),   { -8.93f, 0.65f, -0.04f, 0.40f, 2, -5.53f, 6.26f, -0.25f } },
{ TEXT("AIRCRAFT_SENTINEL"), { -9.74f, 0.58f,  0.40f, 0.45f, 2, -5.00f, 6.24f,  0.46f } },
```

4. 엔진 불꽃 — BULWARK(노즐 4 + 등 위 2) · NOVA(꼬리 1 + 날개 2)는 노즐 위치가 여러 줄이라 `FModelFit` 한 줄로 부족함. 코드 확장 필요
5. SENTINEL 을 넣기로 하면 `DT_Aircraft` · 문자열 · 해금 레벨 추가, 로터 회전 처리
6. `Tools/run_tests.ps1` + 자동 촬영으로 확인
