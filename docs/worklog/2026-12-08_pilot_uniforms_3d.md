# 2026-12-08 조종사 비행복 · 수여식 제복 3D 시안 (D-52)

## 요청
- "이미지 참고해서 조종사비행복 디자인해줘. 2D로 먼저 디자인하고, 컨펌 후에 3D로 랜더링해." (참고 사진 4장: 세이지 비행복·성조기 패치·은백 고글 헬멧·산소마스크·갈색 장갑·서바이벌 조끼/하네스)
- "조종사 제복 참고해서 디자인해줘. 이것도 2D로 먼저 디자인 후 컨펌 이후에 3D로 랜더링할게." (사진 3장: 해군 더블 정복·공군 정복·육군 정복)
- 2D 를 보고 "2D로 보니 잘 모르겠네. 3D로 해줘." → 잭(LANCER) 한 명만 먼저 3D 로 보여 주고 확인 받기

## 결과
| 단계 | 산출물 |
|---|---|
| 2D 시안 | Claude Design 캔버스 https://claude.ai/artifact/AGfztgYRMJ1ruAb5i5KcDZ (비행복 `Main` · 제복 `Dress`) |
| 3D 회전 사진 | `SourceArt/Characters/Outfits/LANCER_HAWKS_turn_sheet.png` (언리얼, 메타휴먼 잭에 입혀 앞·옆·뒤·옆) |
| 블렌더 확인 렌더 | `SourceArt/Characters/Outfits/LANCER_flight_HAWKS_blender_q34.png` · `LANCER_dress_HAWKS_blender_q34.png` |
| 언리얼 에셋 | `/Game/FPG/Characters/Scenario/Outfits/SM_LANCER_flight_HAWKS` · `SM_LANCER_dress_HAWKS` + `Materials/MI_Outfit_<키>` 32개 (부모 `M_FPG_Surface`) |

### 비행 시 (flight)
세이지 비행복 · 올리브 서바이벌 조끼 · 하네스(어깨 띠·가슴 띠·버클·뒤 X 띠·다리 고리) · G-슈트(옆 지퍼·호스·무릎 주머니) · 갈색 장갑 · 검정 비행 부츠 · 부대 색 스카프 · 은백 고글 헬멧(부대 색 줄·귀 덮개·고글·한쪽에 늘어뜨린 산소마스크) · 왼팔 LAF 기 패치 · 오른팔 부대 패치 · 가죽 명찰 "LANCER"

### 수여식 제복 (dress)
감청 더블 재킷(금단추 6·견장·소매 금줄 2 = 대위) · 흰 셔츠·깃·넥타이 · 날개 휘장·약장·금 명찰 · 부대 색 옆줄 바지 · 검정 구두 · 정모(부대 색 띠·금 끈·휘장)

부대 색은 HAWKS 파랑 `#2F7BE0` / EAGLES 빨강 `#D9473B` (docs/21 §21.5). 이번 촬영은 HAWKS 만.

## 만드는 길 (`Tools/metahuman/make_outfit.ps1`)
```powershell
.\Tools\metahuman\make_outfit.ps1 -Name LANCER -Sets flight,dress -Step All
```
1. **Export** — `export_body_mesh.py`: 메타휴먼 편집 미리보기 액터를 원점에 세우고 Body·Face 스켈레탈 메시를 FBX 로, 소켓 위치를 `_body.json` 으로 (`Saved/OutfitWork/`)
2. **Blender** — `blender_outfit.py <body> <face> <출력> <세트> <부대> [렌더]`: 몸 메시에서 부위(뼈 그룹 이름 → 몸통·팔·다리·손·발)를 골라 피부 위로 띄운 껍질을 만들고 다듬음. 띠·패치·단추·헬멧 등은 표면을 따라 절차적으로 붙임. 조각별 FBX(디버그용) + 한 메시 `SM_…fbx` + 색 표 `_mats.json` + 확인 렌더 4장
3. **Import** — `import_outfit.py`: `SM_…fbx` → 스태틱 메시, 슬롯 `M_<키>` 마다 `MI_Outfit_<키>`(team 은 `MI_Outfit_team_<부대>`) 만들어 입힘
4. **Capture** — `capture_pilots_mh.py` 에 `FPG_CAP_OUTFIT=<메시 경로>`·`FPG_CAP_HIDEHAIR=1`: 미리보기 액터 원점에 의상 메시를 놓고 기본 옷(ChaosCloth)·머리카락을 숨긴 뒤 회전 촬영

색·거칠기는 `blender_outfit.py` 의 `PAL` 한 곳에서만 정함 → `_mats.json` → 재질 인스턴스.

## 해결한 문제 (다음에 같은 실수를 하지 않도록)
- **목 위치**: 메타휴먼 얼굴 메시는 어깨·윗가슴까지 덮는 흉상이라 "얼굴 메시 맨 아래 = 목"이 아님 → `neck_01` 소켓 높이(`_body.json`)를 씀. 이걸 틀려서 어깨 위가 계속 비었음
- **몸 메시의 목 구멍**: 몸 메시는 목·어깨 위가 비어 있고 얼굴 메시가 덮음 → 윗옷은 얼굴 메시의 목 둘레 바깥 자락(`neck_skirt`)을 붙여 어깨까지 덮고, 목둘레 선은 목 반지름 + 여유의 원으로 맞춤(`snap_neck`)
- **피부 위로 띄우기**: 옷 점의 법선으로 광선을 쏘면 목 둘레에서 뾰족해짐 → 가장 가까운 피부 점과 그 피부 법선을 찾고, 법선 바깥에서 되쏴 가장 바깥 면 위로 (`project_out`)
- **부츠·구두**: 피부를 그대로 감싸면 발가락 모양이 드러남 → 발(발목 아래)과 목(위)을 따로 볼록 껍질로 감싼 뒤 복셀로 합쳐 다듬음. 높이 단면마다 중심에서 바깥으로 띄움 (전체 중심을 쓰면 정강이 앞이 안으로 들어감)
- **정복 재킷 밑단**: 몸통 그룹에 사타구니가 들어 있어 레오타드처럼 잘렸음 → 다리 그룹 윗부분까지 넣고 사타구니 아래쪽만 빼고, 앞자락을 곧게 내려뜨림
- **언리얼 재질**: `static_materials` 원소를 고쳐 다시 넣으면 저장이 안 됨(첫 촬영이 회색 격자) → `StaticMesh.set_material(i, mi)`
- 몸 메시의 발목·목 이음매 점이 겹쳐 있어 다듬을 때 틈이 벌어짐 → `remove_doubles`

## 한계 · 남은 것
- ⚠️ **정지 자세 스태틱 메시** — 뼈대 연결(스키닝)이 없어 인물이 움직이면 몸을 뚫음. 게임(조종석·컷신 애니메이션)에 쓰려면 스켈레탈 메시로 웨이트 전송 또는 메타휴먼 의상 에셋화 필요
- 옷이 몸에 붙은 껍질이라 주름·천 두께 느낌이 없음 · 텍스처 없음(단색)
- G-슈트 무릎·사타구니가 울퉁불퉁 · 조끼 윗선이 고르지 않음 · 제복 깃(라펠)이 납작한 띠 · 바지가 아직 몸에 붙는 편
- 잭 한 명 · HAWKS 만 · 지상 대기복(ground, MA-1 재킷)은 스크립트만 있고 안 찍음
- 다음: 사용자 확인 → 수정 → 나머지 9명(인물마다 `-Step All`, 몸 뽑기부터)

## 바뀐 파일
- 새로: `Tools/metahuman/export_body_mesh.py` · `blender_outfit.py` · `import_outfit.py` · `make_outfit.ps1`
- 고침: `Tools/metahuman/capture_pilots_mh.py` (`FPG_CAP_OUTFIT`·`FPG_CAP_HIDEHAIR`, `apply_outfit`)
- 에셋: `Content/FPG/Characters/Scenario/Outfits/` · `SourceArt/Characters/Outfits/`
- 문서: `docs/14_open_questions.md` D-52 · `FPG.md` §1·§5

## 2차 — 어두운 디지털 위장 · 옷만 촬영 (같은 날)
- 요청: "너무 촌스러워보여. 비행복을 좀 더 어두운 색감으로 해줘. 디지털복으로 해도 괜찮아." · "의상을 바로 입혀보지 말고 의상 따로 렌더링해서 확인할 수 있게 해줘."
- 새 재질 `M_FPG_Camo` (`Tools/make_materials.py` `build_camo`, `-Only camo`): 메시 로컬 좌표(cm)를 `CellSize`(1.1) 칸으로 잘라 칸 중심에서 큰 얼룩(`BlobSize` 7)+잔 얼룩 값 잡음 → 4색. UV·텍스처 없이 픽셀 위장
- 색: 비행복 `#2C302A/#3C4136/#191B18/#4A4F42`, G-슈트 한 단계 더 어둡게, 조끼 `#1F2220`, 띠 `#141615`, 장갑 `#2B2622`, 헬멧 `#3A3E40`(건메탈)
- `import_outfit.py`: mats.json 에 `camo` 가 있으면 부모를 `M_FPG_Camo` 로
- `capture_pilots_mh.py` `FPG_CAP_OUTFIT_ONLY=1` → 사람(몸·얼굴·머리) 숨기고 옷만. `make_outfit.ps1 -Step Capture -OutfitOnly`
- 결과 `SourceArt/Characters/Outfits/LANCER_HAWKS_outfit_only_v2.png`

## 3차 — 스스로 찾은 어색한 곳 고치기 (12-09)
- 요청: "스스로 이상하다고 생각한 부분들 먼저 고쳐봐."
- 부대 색이 언리얼 조명에서 형광처럼 튐 → 어둡게 누른 `teamdk`(HAWKS `#1A3558` / EAGLES `#5E2320`)를 스카프·헬멧 줄·바지 옆줄·모자 띠에. 패치는 그대로 `team`
- 스카프: 둥근 관 고리 → 목에 세운 납작한 천 띠 + 앞에서 V 로 여민 끝자락
- 산소마스크: 반구 덩어리 → 코 쪽이 좁은 물방울 단면 컵 + 앞 밸브
- 조끼: 등판 가로 웨빙 4줄, 생존 키트 주머니, 가슴 무전기 주머니, 앞 주머니 덮개
- 부츠: 띄움 0.03 → 0.026, 발끝 앞뒤 늘림 0.6 → 0.45 (더 줄이면 발가락이 뚫림)
- 제복: 라펠을 띠로 얹던 것 → 재킷 면 자체를 깃 재질(공단 광택)로, V 가장자리 점을 곧은 선에 맞춰 톱니 제거 · 재킷 뒷깃(`collar(back_only=)`)으로 흰 셔츠 깃 고리 가림, 셔츠 깃 낮춤 · 넥타이를 곧게 늘어진 한 장(끝 뾰족)으로 · 재킷 뒷자락을 엉덩이에서 수직으로 떨어지게, 사타구니 제외 범위가 뒤 엉덩이까지 뚫던 것 고침 · 바지 허벅지까지 여유
- `import_outfit.py`: `team*` 키 모두 부대 이름을 붙인 인스턴스
- 결과 `SourceArt/Characters/Outfits/LANCER_HAWKS_outfit_only_v3.png`
- 남은 것: 제복 소매 점박이(피부 밖 맞춤 잔여물), 무릎 울퉁불퉁, 부츠가 여전히 앞으로 긴 편, 스키닝 없음
