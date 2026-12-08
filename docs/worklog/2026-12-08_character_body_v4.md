# 2026-12-08 인물 시안 4차 — 볼링핀 체형 · 잭·제인 얼굴 (D-45 4차)

## 요청
- "캐릭터들이 몸이 왤케 이상해? 볼링핀 같아."
- "잭과 제인은 왤케 안예뻐? 주인공인데 잘생겨야지."
- 에디터 경고 "프로젝트 세팅이 없습니다" (메타휴먼 SKM_Face 필수 설정 3개)

## 한 일
| 항목 | 내용 |
|---|---|
| 체형 | 10명 `body=` 둘레 수정 — 어깨 폭(`across_shoulder`)↑, 엉덩이(`hip`·`high_hip`)↓, 남자는 `muscularity`↑·`fat`↓. 잭·제인은 제약 수를 줄여 큰 값만 남김 |
| 잭 얼굴 | 바탕 Orlando 단독 (Bruce 0.3 섞기 제거 — 나이 들어 보였음), 턱 깎기 절반 (`jaw_width` 0.9 → 0.4 등) |
| 제인 얼굴 | 바탕 Jelena+Celeste → **Vivian+Jelena 0.25**, 턱 깎기 줄임 |
| 프리셋 비교 | 기본 프리셋 18개 얼굴을 한 번에 찍어 비교 (`capture_pilots_mh.ps1 -List … -FaceOnly`) |
| 렌더러 설정 | `Config/DefaultEngine.ini` `[/Script/Engine.RendererSettings]` 에 `r.GPUSkin.Support16BitBoneIndex=True` · `r.GPUSkin.UnlimitedBoneInfluences=True` · `r.SkinCache.CompileShaders=True` |
| 결과물 | `SourceArt/Characters/Scenario/` 카드·얼굴·전신 갱신, 3D 회전 페이지(아티팩트 "시나리오 인물 3D 시안") 갱신 |

## 알게 된 것 (한계)
- 메타휴먼 체형 **둘레 제약은 화면상 아주 조금만 움직임**. 잭 어깨를 46 → 54cm 로 지정해도 전신 사진에서 어깨 폭 차이가 2~3px. 엉덩이 줄이기는 여자 인물에서 눈에 띄게 먹힘.
- 볼링핀처럼 보이는 데에는 **기본 티셔츠·반바지(통짜로 떨어짐)와 A포즈(팔이 처져 어깨가 처져 보임)** 몫이 큼. 의상은 `WI_DefaultGarment` 하나뿐.
- 근본 해결은 비행복(D-34 파츠)을 입히고 자연스러운 포즈로 찍는 것 — 외형 확정 뒤 단계.

## 남은 일
- 사용자 확인 (체형·잭·제인 얼굴)
- 다니엘·헬라의 마지막 결말 (미결정)
