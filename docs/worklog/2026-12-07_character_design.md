# 작업 정리 — 시나리오 인물 디자인 시안 (D-45)

> 2026-12-07 · 사용자 요청 → D-45 ([14](../14_open_questions.md)) · 시안 문서 [21](../21_character_design.md) · 이야기 [19](../19_scenario_mode.md)
> 앞 작업: [지원 부대 선택 (D-44)](2026-12-07_scenario_faction.md)

## 요청

> 각 캐릭터의 디자인 시안을 뽑아줘.

## 무엇을 했나

| 무엇 | 내용 |
|---|---|
| 방식 | 기존 조종사 8명(D-32 2차)과 같은 메타휴먼 프리셋 방식 — 바탕 프리셋 복제 + 다른 프리셋 얼굴 섞기, 머리·수염·키·옷 색 지정 |
| 바탕 고르기 | 조종사가 안 쓴 프리셋 15명 얼굴을 먼저 찍어 보고 나이·인상에 맞춰 고름 |
| 새 인물 8명 | 잭(LANCER) · 제인(HALO) · IRONSIDE · DUKE · BOULDER · PATCH · GRIMM · BELL |
| 한 번 고침 | 1차 결과에서 잭이 너무 늙어 보여 바탕을 Orlando 로, 가슴만 키우면 배가 나와 허리를 같이 조임, 제인 머리를 더 어둡게·올림머리로, IRONSIDE·GRIMM 머리를 백발→반백 쪽으로 |
| 외계 인물 | 바르-카스 · KEEPER 는 글 시안 (메타휴먼은 사람만) |
| 부대 복장 | 인물 색 + 고른 부대 패치(D-44) + 미션별 계급장으로 나누는 안 |
| 스크립트 | `make_pilots_mh.py` 에 `SCENARIO` 목록 (`-Scenario`), 가슴·허리 제약 · `capture_pilots_mh.ps1 -Root` · 새 `make_cast_sheets.py` (인물 카드·모음) |
| 결과물 | `SourceArt/Characters/Scenario/` — `FPG_Scenario_Cast.png`(전신 모음) · `FPG_Scenario_Faces.png`(얼굴 모음) · `FPG_Scenario_Sheet_<콜사인>.png`(인물 카드 8장) · 얼굴/전신 원본 |
| 에셋 | `/Game/FPG/Characters/Scenario/MHC_<콜사인>` 8개 (편집 원본만, 리깅·빌드 없음) |

## 다시 만드는 법

```powershell
.\Tools\metahuman\make_pilots_mh.ps1 -Scenario -SkipCloud [-Only LANCER,HALO]
.\Tools\metahuman\capture_pilots_mh.ps1 -Root /Game/FPG/Characters/Scenario -Pilots LANCER,HALO,IRONSIDE,DUKE,BOULDER,PATCH,GRIMM,BELL -Wait 100
py Tools/metahuman/make_cast_sheets.py
```

## 확인

로컬 PC, 2026-12-07. 8명 생성 로그에 오류 없음, 캡처 16장(얼굴·전신) 저장, 모음·카드 그림을 눈으로 확인. 코드(C++)는 안 바꿔서 빌드·테스트는 다시 돌리지 않았습니다.

## 남은 것

- 사용자 시안 확인 — 얼굴·나이·국적. 고칠 인물은 `SCENARIO` 의 `base`·`mix`·`hair_color` 만 바꿔 다시 생성.
- GRIMM 이 55세보다 늙어 보임, 반백 머리가 밝게 나옴, 캡처에 세로 줄 잡티.
- 확정 뒤 리깅·텍스처·빌드 → `DT_ScenarioCast.PilotId` 연결 → 비행복·헬멧.
