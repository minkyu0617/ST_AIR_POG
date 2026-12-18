"""
조종사 8명을 메타휴먼(MetaHuman Creator in Unreal, UE 5.7+ 파이썬 API)으로 만듭니다 (2026-12-05, docs/14 D-32 2차).

실행 (에디터를 닫고):
  모양만:  UnrealEditor-Cmd.exe FPG.uproject -run=pythonscript -script=<이 파일> -unattended -stdout  (+ FPG_MH_SKIP_CLOUD=1)
  빌드까지: Tools/metahuman/make_pilots_mh.ps1  — 빌드(TextureGraph)는 GPU 가 필요해 커맨드렛에서 크래시 →
           실제 에디터를 띄워 -ExecCmds="py <이 파일>" 로 돌리고 FPG_MH_QUIT=1 로 끝나면 닫음
  환경변수  FPG_MH_ONLY=VEGA,ANVIL   일부만
            FPG_MH_SET=scenario      시나리오 인물 시안 (docs/14 D-45, 아래 SCENARIO) — 기본은 조종사 8명
            FPG_MH_SKIP_CLOUD=1      리깅·텍스처·빌드 생략 (모양만 빠르게 확인할 때)
            FPG_MH_ONLY_CLOUD=1      이미 만든 캐릭터에 리깅·텍스처·빌드만
            FPG_MH_QUIT=1            끝나면 에디터 종료 (에디터 안에서 돌릴 때)
  첫 클라우드 요청 때 Chrome 에 Epic 로그인 페이지가 뜸 (10분 안에 로그인, 이후엔 저장된 로그인 사용)
확인: Tools/metahuman/capture_pilots_mh.ps1 (얼굴·전신 스크린샷)

필요:
  - FPG.uproject 에 MetaHumanCharacter 플러그인 활성화
  - 리깅(request_auto_rigging)·텍스처(request_texture_sources)는 Epic 클라우드 서비스 → 에디터에 Epic 계정 로그인 필요
출력:
  /Game/FPG/Characters/Pilots/MHC_<콜사인>   메타휴먼 캐릭터 에셋 (편집 가능한 원본)
  /Game/FPG/Characters/Pilots/Built/<콜사인>  조립된 블루프린트·메시 (게임에서 사용)

얼굴: 무작위 계수로는 사람 얼굴이 안 나와(1차 시도 기각), 엔진에 들어 있는 메타휴먼 프리셋
(/MetaHumanCharacter/Optional/Presets, 29명)을 바탕으로 복제하고, 다른 프리셋 얼굴 계수를 조금 섞어
원본과 다른 사람이 되게 합니다. 머리·수염·의상·체형(키)은 조종사 설정에 맞게 바꿉니다.
값은 아트 값이라 코드에 둡니다 (P5 는 밸런스 수치 대상).
"""
import json
import os

import unreal

ROOT = "/Game/FPG/Characters/Pilots"
BUILD = f"{ROOT}/Built"
PRESETS = "/MetaHumanCharacter/Optional/Presets"
GROOM = "/MetaHumanCharacter/Optional/Grooms/Bindings"
OUTFIT = "/MetaHumanCharacter/Optional/Clothing/WI_DefaultGarment.WI_DefaultGarment"
GROOM_DIR = {"Hair": "Hair", "Eyebrows": "Eyebrows", "Beard": "Beards", "Mustache": "Mustaches"}

# base = 바탕 프리셋, mix = (섞을 프리셋, 비율 0~1) — 얼굴 계수만 섞음.
# grooms 값 None 이면 그 슬롯 비움, 키가 없으면 프리셋 것 유지.
# suit = 기본 의상(DefaultGarment) 주색 — 비행복 대용. 선형(linear) 값이라 sRGB 보다 훨씬 작게.
PILOTS = [
    dict(cs="VEGA", hair_color=(0.95, 0.15), base="Aera", mix=("Tuya", 0.3), height=166, feminine=True,
         grooms=dict(Hair="Hair_S_LowPonytail", Beard=None, Mustache=None), suit=(0.03, 0.05, 0.10)),
    dict(cs="ANVIL", hair_color=(0.75, 0.2), base="Bruce", mix=("Orlando", 0.4), height=188, muscular=True,
         grooms=dict(Hair="Hair_S_BuzzCut", Beard="Beard_M_Curly"), suit=(0.07, 0.08, 0.03)),
    dict(cs="KESTREL", hair_color=(1.0, 0.1), base="Zuri", mix=("Ada", 0.25), eyes_from="Asha", height=170, feminine=True,
         grooms=dict(Hair="Hair_M_TwistedBraids", Beard=None, Mustache=None), suit=(0.03, 0.03, 0.035)),
    dict(cs="MISTRAL", hair_color=(0.45, 0.25), base="Orlando", mix=("Lorenzo", 0.25), height=180,
         grooms=dict(Hair="Hair_S_SlickBack", Beard=None, Mustache="Mustache_S_PencilThin"), suit=(0.60, 0.62, 0.65)),
    dict(cs="CIRCUIT", hair_color=(1.0, 0.05), base="Etta", mix=("Aera", 0.25), height=163, feminine=True,
         grooms=dict(Hair="Hair_S_UpdoBuns", Beard=None, Mustache=None), suit=(0.01, 0.04, 0.035)),
    dict(cs="BLAZE", hair_color=(0.9, 0.2), base="Trey", mix=("Mateo", 0.3), height=176,
         grooms=dict(Hair="Hair_S_CurlyFade", Beard="Beard_S_Stubble"), suit=(0.012, 0.012, 0.015)),
    dict(cs="AURORA", hair_color=(0.4, 0.15), base="Vivian", mix=("Jelena", 0.3), height=175, feminine=True,
         grooms=dict(Hair="Hair_S_UpdoBraids", Beard=None, Mustache=None), suit=(0.55, 0.60, 0.62)),
    dict(cs="RAVEN", hair_color=(0.93, 0.1), base="Victor", mix=("Bruce", 0.35), height=182,
         grooms=dict(Hair="Hair_S_Clean", Beard="Beard_S_Stubble"), suit=(0.04, 0.045, 0.05)),
]

# 시나리오 인물 시안 (2026-12-07, docs/14 D-45 · docs/21). 설정은 docs/19 · docs/21 의 인물표.
# 조종사(PILOTS)와 따로 /Game/FPG/Characters/Scenario 에 둠 — 시안이라 빌드(클라우드) 없이 모양만 만듦.
SCENARIO_ROOT = "/Game/FPG/Characters/Scenario"
SCENARIO = [
    # 2차 (2026-12-07 사용자 피드백 "체형이 이상해"): 배가 나와 보이던 체형을 둘레 값(body)으로 바로잡음.
    # 4차 (2026-12-08 "볼링핀 같아"): 어깨가 좁고 처지고 엉덩이·허벅지가 넓어 아래가 무거웠음 →
    #   어깨 폭(across_shoulder)을 넓히고 엉덩이(hip·high_hip)를 줄여 어깨 > 엉덩이로. 남자는 근육(muscularity)↑·지방(fat)↓.
    # 실존 배우를 닮게 만들지는 않음 (초상권·퍼블리시티권) — 사용자가 든 배우의 "인상"만 일반적인 특징으로 옮김 (D-45 2차).
    # 잭 (LANCER) — 미국인 25세. 체형은 사용자 참고 사진(4차): 지방이 적은 마른 근육형 — 발달한 가슴·어깨, 가는 허리. 각진 턱, 짧은 금발(사용자 요청 3차), 옅은 수염
    # D-66 (2026-12-11 v2 시안 — 세이지 그린 해군식 비행복): 짙은 갈색 짧은 머리 (0.78 중갈색 → 0.93), 밝은 미소는 촬영 표정 몫
    # D-66 3차 (2026-12-11 "너무 이상하게 생겼어"): 시안 얼굴은 길고 갸름 — 볼 꺼짐, 광대, 각진 턱이지만 넓지 않음.
    #   2차는 Mikel 섞기 + 넓은 턱(0.55)으로 얼굴이 넓고 둥글었음 → 마른 얼굴 Victor 를 섞고 턱 폭을 줄이고 턱끝을 길게.
    #   프리셋 비교: SourceArt/Pilots/Scenario3D/v3/compare/01_face_presets.png
    dict(cs="LANCER", hair_color=(0.98, 0.04),   # 3차: 흑갈색 (0.93·붉은기 0.22 는 밝고 붉었음)
         base="Orlando", mix=("Victor", 0.3), height=176,   # v4 r18: 185 는 8.4등신(시안 약 7.7, 정면 머리 140 px / 전신 980 px) → 머리가 작아 보였음
         # D-65 (2026-12-11 사용자 시안 — 사진풍 격납고 전신. 얼굴은 시안 속 배우를 닮게 하지 않고 일반 특징만):
         #   30대 중반, 넓은 어깨의 근육질, 짧은 중갈색 머리(앞머리 볼륨 있게 위·뒤로, 옆 짧게), 각진 턱, 옅은 수염 자국,
         #   굵은 눈썹, 청회색 눈, 약간 그을린 피부, 진지한 표정
         body=dict(across_shoulder=50, chest=114, waist=82, hip=95, bicep=38, neck=37, muscularity=1.0, fat=-1.2),
         face=dict(jaw_width=0.25, chin_width=0.15, chin_length=0.45, chin_fwd=0.15, jaw_angle=0.4, cheek_full=-0.7, cheekbone=0.35),
         landmark_moves="data/LANCER_face_v3.json", fit_vertices="data/LANCER_face_v4.bin",   # D-66 3차: 시안 비율 측정 → face_moves_v3.py
         skin=(0.42, 0.5), eyes_from="Walter",   # 3차: 시안처럼 살짝 그을린 톤 (0.33 은 분홍·밝음)   # 청회색 눈 (프리셋 홍채 값 비교: Walter·Orlando 가 푸른 쪽)
         grooms=dict(Hair="Hair_S_SlickBack", Eyebrows="Eyebrows_M_FlatThick", Beard="Beard_S_Stubble", Mustache="Mustache_S_Stubble"),   # 3차 r7: 내장 헤어 11종 썸네일 비교(compare/02_hair_presets.png) — 옆가르마·앞으로 쓸린 윗머리·짧은 옆머리
         suit=(0.02, 0.025, 0.03)),
    # 제인 (HALO) — 27세 교관 센티널. 날씬한 글래머 체형 (가슴·엉덩이 볼륨, 가는 허리), 단정하고 지적인 인상
    #   5차 (2026-12-08 사용자 참고 사진 — 머리·옷·분위기만 참고, 사진 속 사람을 닮게 하지 않음): 옆으로 넘긴 짧은 흑발 픽시컷,
    #   흰 피부(프리셋 가장 밝은 쪽 0.20 보다 더 밝게), 검정 크루넥 상의(기본 의상을 검정으로), 차분하고 진지한 인상
    #   5차-2 (사용자 "헤어·얼굴·체형 모두 이미지처럼"): 숱 많은 픽시컷, 갸름하고 홀쭉한 얼굴·조금 긴 턱끝, 가늘고 마른 체형.
    #   얼굴은 여전히 일반 특징만 (실존 인물을 닮게 하지 않음)
    #   D-65 (2026-12-11 사용자 시안, 5·6차 짧은 머리 대체): 30대 초반, 키 172 날씬하고 다리가 긺, 짙은 갈색 머리를 가운데 가르마로
    #   나눠 옆을 부풀려 귀 위로 넘기고 뒤통수 중간 높이에서 묶은 굵은 웨이브 포니테일(어깨뼈 사이까지) + 얼굴 옆 잔머리,
    #   큰 갈색 눈, 도톰한 입술, 또렷한 눈썹, 높은 광대. 머리카락은 블렌더로 직접 기름 (blender_hair_halo.py ponytail)
    #   D-66 (2026-12-11 v2 시안): 금발 어깨 높이 포니테일(꿀빛 — 촬영 머리색은 capture_pilots_mh.py CUSTOM_HAIR_COLOR), 푸른 눈
    dict(cs="HALO", hair_color=(0.38, 0.42), base="Vivian", mix=("Jelena", 0.3), height=172, feminine=True,
         body=dict(across_shoulder=37, chest=86, waist=63, hip=90, high_hip=81, thigh=51),
         face=dict(jaw_width=-0.3, chin_width=-0.2, chin_length=0.05, cheekbone=0.45, cheek_full=-0.25),
         skin=(0.17, 0.42), eyes_from="Walter",   # D-66 푸른 눈 (D-65 는 Asha 짙은 갈색)
         grooms=dict(Hair=None, Eyebrows="Eyebrows_M_Full", Beard=None, Mustache=None), suit=(0.02, 0.025, 0.03)),
    # IRONSIDE 존 메이슨 — 52세 부대장, 반백 짧은 머리·짧은 수염, 단단한 체격
    dict(cs="IRONSIDE", hair_color=(0.45, 0.05), base="Jorge", mix=("Bruce", 0.4), height=185,
         body=dict(across_shoulder=48, chest=112, underbust=102, waist=90, hip=99, high_hip=91, muscularity=0.6),
         grooms=dict(Hair="Hair_S_BuzzCut", Beard="Beard_S_Stubble", Mustache=None), suit=(0.03, 0.04, 0.05)),
    # DUKE 라이언 브룩스 — 29세 1군 뱅가드, 자신만만, 운동선수 체격
    dict(cs="DUKE", hair_color=(1.0, 0.1), base="Isaiah", mix=("Omari", 0.25), height=183,
         body=dict(across_shoulder=48, chest=108, underbust=96, waist=79, hip=94, high_hip=82, bicep=37, muscularity=0.9, fat=-0.8),
         grooms=dict(Hair="Hair_S_360Waves", Beard="Beard_S_Stubble", Mustache=None), suit=(0.07, 0.05, 0.01)),
    # BOULDER 박도윤 — 30세 한국인, 덩치 큰 헤일스톰 (배보다 어깨·가슴이 큼)
    #   5차 (2026-12-08 사용자 참고 사진 — 머리·체격·옷·분위기만, 사진 속 사람을 닮게 하지 않음): 짧고 약간 뜬 흑발,
    #   넓고 둥근 얼굴, 다부진 체격, 콧수염·턱 잔수염, 검정 크루넥. 기본 표정은 밝은 미소 (리깅 뒤 표정 단계에서)
    #   5차-2 (사용자 "윗머리를 좀 더 길게", "체형도 이미지대로"): 윗머리가 긴 Messy 로, 체형은 사진처럼 통이 큰 장사형 —
    #   넓은 어깨·두꺼운 목·굵은 팔, 허리선이 거의 없는 두툼한 몸통 (근육 위에 살이 조금)
    dict(cs="BOULDER", hair_color=(1.0, 0.05), base="Bo", mix=("Kelvin", 0.35), height=186,
         body=dict(across_shoulder=54, chest=126, underbust=118, waist=106, hip=106, high_hip=102, bicep=45, neck=46,
                   muscularity=0.8, fat=0.3),
         face=dict(jaw_width=0.5, cheek_full=0.5, cheekbone=0.3),
         grooms=dict(Hair="Hair_S_Messy", Beard="Beard_S_Stubble", Mustache="Mustache_S_Stubble"), suit=(0.008, 0.008, 0.009)),
    # PATCH 에밀리 로스 — 26세 정비 담당, 짧은 붉은 머리, 작고 다부짐
    dict(cs="PATCH", hair_color=(0.5, 1.0), base="Celeste", mix=("Vivian", 0.3), height=164, feminine=True,
         body=dict(across_shoulder=32, chest=86, waist=65, hip=90, high_hip=80),
         grooms=dict(Hair="Hair_S_Pixie", Beard=None, Mustache=None), suit=(0.03, 0.07, 0.035)),
    # GRIMM 빅토르 볼코프 — 55세 라이벌 부대장, 숱 적은 잿빛 머리·턱수염, 마르고 큼
    dict(cs="GRIMM", hair_color=(0.28, 0.0), base="Victor", mix=("Walter", 0.65), height=191,
         body=dict(across_shoulder=45, chest=102, waist=84, hip=94, high_hip=86),
         grooms=dict(Hair="Hair_S_RecedeMessy", Beard="Beard_S_Stubble", Mustache=None), suit=(0.02, 0.02, 0.02)),
    # BELL 아이작 벨 — 61세 중장. 짧은 흰머리·다듬은 흰 수염의 흑인 노신사, 차분하고 위엄 있는 인상
    dict(cs="BELL", hair_color=(0.12, 0.0), base="Dominic", mix=("Lani", 0.25), height=180,
         body=dict(across_shoulder=46, chest=108, underbust=100, waist=92, hip=98, high_hip=93),
         face=dict(jaw_width=0.5, cheekbone=0.4, cheek_full=0.3),
         grooms=dict(Hair="Hair_S_BuzzCut", Beard="Beard_S_Full", Mustache=None), suit=(0.09, 0.085, 0.07)),
    # 다니엘 하트 (MIRAGE) — 28세 1군 작전 계획 장교. 사용자 방향 "배우 로버트 패티슨 느낌" → 배우를 닮게 하지 않고 일반 특징만:
    #   마르고 큰 키, 각진 턱·광대, 흐트러진 짙은 갈색 머리, 옅은 수염, 어둡고 생각이 많은 인상 (D-48)
    dict(cs="MIRAGE", hair_color=(1.0, 0.12), base="Orlando", mix=("Victor", 0.4), height=185,
         body=dict(across_shoulder=46, chest=100, underbust=90, waist=76, hip=92, high_hip=82, bicep=32, fat=-0.8),
         face=dict(cheekbone=0.7, cheek_full=-0.6, jaw_width=0.5, jaw_angle=0.4, chin_width=0.25, chin_fwd=0.2),
         grooms=dict(Hair="Hair_S_Messy", Beard="Beard_S_Stubble", Mustache=None), suit=(0.035, 0.04, 0.08)),
    # 헬라 베르그 (WREN) — 26세 1군 관제 장교. 사용자 방향 "배우 스칼렛 요한슨 느낌" → 일반 특징만:
    #   어깨 길이의 웨이브진 금발, 부드럽고 둥근 얼굴선, 작은 키의 굴곡 있는 체형 (D-48)
    dict(cs="WREN", hair_color=(0.38, 0.4), base="Vivian", mix=("Celeste", 0.3), height=162, feminine=True,
         body=dict(across_shoulder=31, chest=90, underbust=70, waist=63, hip=94, high_hip=82, thigh=53),
         face=dict(cheek_full=0.6, jaw_width=-0.3, chin_width=-0.15, chin_length=-0.15),
         grooms=dict(Hair="Hair_M_BobMessy", Beard=None, Mustache=None), suit=(0.07, 0.04, 0.08)),
]
# D-72 v5 (2026-12-18 대장 "메타휴먼을 사용해서 내가 추구하는 캐릭터에 어울리게 디자인을 변경해서 다시 보여줘"):
# 시안 얼굴 복제(v4 좌표 맞추기·직접 심은 머리)를 그만두고, 메타휴먼 프리셋 섞기·윤곽 깎기·내장 헤어로 "캐릭터에 어울리는" 후보를 만듦.
# 잭 = 25세 미국인 주인공, 자신감 있고 따뜻한 미소, 짙은 갈색 짧은 머리(옆 짧고 위 볼륨), 옅은 수염, 마른 근육형.
# 제인 = 27세 교관, 차분하고 강한 인상, 금발 묶음 머리, 미소. 실존 인물을 닮게 하지 않음. 후보마다 얼굴형·머리 모양을 다르게.
_JACK_BODY = dict(across_shoulder=48, chest=104,   # 1차: 108 은 티셔츠 목 아래로 피부가 뚫고 나옴
                   waist=80, hip=94, bicep=36, neck=39, muscularity=0.9, fat=-1.0)
_JANE_BODY = dict(across_shoulder=37, chest=88, waist=64, hip=92, high_hip=82, thigh=52)
_JACK = dict(hair_color=(0.95, 0.08), height=180, body=_JACK_BODY, suit=(0.045, 0.055, 0.03))   # 올리브 티셔츠
_JANE = dict(hair_color=(0.38, 0.42), height=170, feminine=True, body=_JANE_BODY, suit=(0.045, 0.055, 0.03))
V5 = [
    # A: 갸름하고 각진 턱 · 단정한 옆가르마 짧은 머리 (첫 촬영 SideSweptFringe 는 앞머리가 이마로 처졌음) · 청회색 눈
    dict(_JACK, cs="LANCER_A", base="Orlando", mix=("Victor", 0.3), eyes_from="Walter", skin=(0.38, 0.5),
         face=dict(jaw_width=0.3, jaw_angle=0.4, chin_length=0.3, cheekbone=0.4, cheek_full=-0.75),   # 첫 촬영: 볼이 둥글었음
         grooms=dict(Hair="Hair_S_Clean", Eyebrows="Eyebrows_M_FlatThick", Beard="Beard_S_Stubble", Mustache="Mustache_S_Stubble")),
    # B: 넓은 턱·강한 턱끝(전형적인 영웅형) · 숱 많은 짧은 머리 · 갈색 눈 (1차 SweptUp 은 이마가 넓어 보였음)
    dict(_JACK, cs="LANCER_B", base="Victor", mix=("Isaiah", 0.2), skin=(0.36, 0.5),
         face=dict(jaw_width=0.5, chin_width=0.25, chin_fwd=0.2, cheekbone=0.25, cheek_full=-0.3),
         grooms=dict(Hair="Hair_S_Messy", Eyebrows="Eyebrows_M_Thick", Beard="Beard_S_Stubble", Mustache="Mustache_S_Stubble")),
    # C: 다부진 얼굴·굵은 콧날 · 자연스럽게 흐트러진 짧은 머리 · 청회색 눈 (1차 Orlando 바탕은 A 와 너무 닮아 Bruce+Orlando 로)
    dict(_JACK, cs="LANCER_C", base="Bruce", mix=("Orlando", 0.55), eyes_from="Walter", skin=(0.4, 0.5),
         face=dict(jaw_width=0.3, cheekbone=0.35, cheek_full=-0.7, chin_length=0.15),
         grooms=dict(Hair="Hair_S_Casual", Eyebrows="Eyebrows_M_Natural", Beard="Beard_S_Stubble", Mustache=None)),
    # 제인 A: 갸름한 얼굴 · 낮은 포니테일 · 푸른 눈
    dict(_JANE, cs="HALO_A", base="Vivian", mix=("Jelena", 0.3), eyes_from="Walter", skin=(0.18, 0.42),
         face=dict(jaw_width=-0.3, chin_width=-0.2, cheekbone=0.45, cheek_full=-0.25),
         grooms=dict(Hair="Hair_S_LowPonytail", Eyebrows="Eyebrows_M_Full", Beard=None, Mustache=None)),
    # 제인 B: 또렷한 광대·강한 턱선 · 단정한 올림머리 · 회녹색 눈(바탕 그대로)
    dict(_JANE, cs="HALO_B", base="Jelena", mix=("Celeste", 0.3), skin=(0.2, 0.42),
         face=dict(jaw_width=-0.1, chin_length=0.1, cheekbone=0.6, cheek_full=-0.35),
         grooms=dict(Hair="Hair_S_Updo", Eyebrows="Eyebrows_M_SlightArch", Beard=None, Mustache=None)),
    # 제인 C: 부드럽고 둥근 얼굴선 · 뒤로 묶은 쪽머리 · 푸른 눈 (1차: 피부·눈썹이 하얗게 바래고 PulledBack 은 옆을 민 머리처럼 보였음)
    dict(_JANE, cs="HALO_C", base="Celeste", mix=("Vivian", 0.3), eyes_from="Walter", skin=(0.28, 0.42),
         hair_color=(0.5, 0.4), brow_color=(0.75, 0.3),
         face=dict(jaw_width=-0.2, chin_width=-0.1, cheekbone=0.35),
         grooms=dict(Hair="Hair_S_UpdoBuns", Eyebrows="Eyebrows_M_Natural", Beard=None, Mustache=None)),
]
SET = os.environ.get("FPG_MH_SET", "").strip().lower()
if SET == "scenario":
    ROOT, PILOTS = SCENARIO_ROOT, SCENARIO
    BUILD = f"{ROOT}/Built"
elif SET == "v5":
    ROOT, PILOTS = f"{SCENARIO_ROOT}/V5", V5
    BUILD = f"{ROOT}/Built"

SUB = unreal.get_editor_subsystem(unreal.MetaHumanCharacterEditorSubsystem)
EAL = unreal.EditorAssetLibrary


def log(msg):
    unreal.log(f"FPG MH: {msg}")


class Edit:
    def __init__(self, ch):
        self.ch = ch

    def __enter__(self):
        if not SUB.try_add_object_to_edit(self.ch):
            raise RuntimeError("편집 열기 실패 (에디터에서 이미 열려 있나?)")
        return self.ch

    def __exit__(self, *a):
        if SUB.is_object_added_for_editing(self.ch):
            SUB.remove_object_to_edit(self.ch)


def preset(name):
    return unreal.load_asset(f"{PRESETS}/{name}.{name}")


def coefficients_of(name):
    ch = preset(name)
    with Edit(ch):
        return list(SUB.get_face_model_coefficients(ch))


def create_from_preset(p):
    path = f"{ROOT}/MHC_{p['cs']}"
    if EAL.does_asset_exist(path):
        EAL.delete_asset(path)   # 매번 처음부터 — 스크립트가 원본
    src = f"{PRESETS}/{p['base']}"
    # 커맨드렛에선 에셋 레지스트리가 플러그인 콘텐츠를 다 안 읽어 EAL.duplicate_asset 이 실패 → 로드한 객체로 복제
    ch = unreal.AssetToolsHelpers.get_asset_tools().duplicate_asset(
        f"MHC_{p['cs']}", ROOT, preset(p["base"]))
    if ch is None:
        raise RuntimeError(f"프리셋 복제 실패 {src}")
    return ch


def mix_face(ch, p):
    other, w = p.get("mix", (None, 0.0))
    if not other or w <= 0.0:
        return
    mine = list(SUB.get_face_model_coefficients(ch))
    theirs = coefficients_of(other)
    if len(mine) != len(theirs):
        log(f"  얼굴 계수 길이 다름 {len(mine)} vs {len(theirs)} — 섞기 생략")
        return
    # 앞 헤더(정수 메타데이터)는 그대로 두고, 값이 같은 자리는 건드리지 않음
    mixed = [a if a == b else a + (b - a) * w for a, b in zip(mine, theirs)]
    SUB.set_face_model_coefficients(ch, mixed)
    SUB.commit_face_state(ch)
    log(f"  얼굴 {p['base']} + {other} {w:.2f}")


# 얼굴 윤곽 깎기 (2026-12-08, D-45 3차) — 메타휴먼 얼굴 기준점(landmark)을 cm 단위로 옮김.
# 기준점 번호는 probe_face_landmarks.py 로 뽑은 위치(X 좌우·Y 앞·Z 위)를 보고 정함. 왼쪽/오른쪽 짝은 X 부호를 뒤집어 대칭으로 옮김.
FACE_REGIONS = {
    # 이름: ([(왼쪽, 오른쪽) 짝 …], [가운데 …])
    "jaw_width":   ([(66, 44), (104, 103), (98, 99), (83, 82)], []),   # 턱 모서리·턱선 — +면 넓고 각짐
    "jaw_angle":   ([(66, 44), (100, 101)], []),                        # 턱 모서리 높이 — +면 위로(각이 또렷)
    "chin_width":  ([(61, 41)], []),                                    # 턱끝 양옆 — +면 넓은 턱끝
    "chin_length": ([], [7, 102, 60, 11]),                              # 턱끝 — +면 아래로 길게
    "chin_fwd":    ([], [7, 102, 60]),                                  # 턱끝 — +면 앞으로
    "cheekbone":   ([(105, 106), (67, 71), (53, 20)], []),              # 광대 — +면 옆으로 도드라짐
    "cheek_full":  ([(91, 90), (1, 27), (2, 28)], []),                  # 볼살 — +면 둥글고 통통, -면 홀쭉
}


def sculpt_face(ch, p):
    face = p.get("face")
    if not face:
        return
    idx, deltas = [], []
    for name, amount in face.items():
        pairs, centre = FACE_REGIONS[name]
        a = float(amount)
        for l, r in pairs:
            if name in ("jaw_width", "chin_width", "cheekbone", "cheek_full"):
                dl, dr = unreal.Vector(-a, 0, 0), unreal.Vector(a, 0, 0)
                if name == "cheek_full":   # 볼살은 앞으로도 조금
                    dl.y = dr.y = a * 0.5
                if name == "cheekbone":
                    dl.y = dr.y = a * 0.3
            else:   # jaw_angle — 위아래
                dl = dr = unreal.Vector(0, 0, a)
            idx += [l, r]
            deltas += [dl, dr]
        for c in centre:
            idx.append(c)
            deltas.append(unreal.Vector(0, 0, -a) if name == "chin_length" else unreal.Vector(0, a, 0))
    SUB.translate_face_landmarks(ch, idx, deltas)
    SUB.commit_face_state(ch)
    log(f"  얼굴 윤곽 {face}")


def landmark_moves(ch, p):
    """D-66 3차: 시안 사진 비율을 재서 만든 기준점 이동표(face_moves_v3.py) — [[idx, dx, dy, dz], …] cm."""
    f = p.get("landmark_moves")
    if not f:
        return
    path = os.path.join(os.path.dirname(os.path.abspath(__file__)), f)
    data = json.load(open(path, encoding="utf-8"))
    rounds = data["rounds"] if isinstance(data, dict) else [data]
    for mv in rounds:   # 회차마다 재고 고친 것이라 순서대로 적용
        SUB.translate_face_landmarks(ch, [int(m[0]) for m in mv], [unreal.Vector(m[1], m[2], m[3]) for m in mv])
        SUB.commit_face_state(ch)
    log(f"  기준점 이동표 {f} ({[len(m) for m in rounds]})")


def fit_vertices(ch, p):
    """D-66 v4 (2026-12-14): 시안 정면·측면 좌표에 맞춰 변형한 얼굴 꼭짓점(face_v4_fit.py)으로 얼굴 상태를 맞춤.
    파일 = float32 xyz: 머리 24049 + 치아 4246 + 왼눈 770 + 오른눈 770. 앞 단계(프리셋·기준점 이동) 결과를 바탕으로 만든 것이라
    같은 앞 단계를 거친 뒤에 적용해야 함. 환경 FPG_FIT_NOAPPLY=1 이면 건너뜀(원본 꼭짓점 다시 꺼낼 때)."""
    f = p.get("fit_vertices")
    if not f or os.environ.get("FPG_FIT_NOAPPLY") == "1":
        return
    import array
    path = os.path.join(os.path.dirname(os.path.abspath(__file__)), f)
    a = array.array("f"); a.frombytes(open(path, "rb").read())
    pts = [unreal.Vector(a[i], a[i + 1], a[i + 2]) for i in range(0, len(a), 3)]
    n = [24049, 4246, 770, 770]
    o = [0, n[0], n[0] + n[1], n[0] + n[1] + n[2]]
    prm = unreal.MetaHumanCharacterFitToVerticesParams()
    prm.set_editor_property("head_vertices", pts[o[0]:o[0] + n[0]])
    prm.set_editor_property("teeth_vertices", pts[o[1]:o[1] + n[1]])
    prm.set_editor_property("left_eye_vertices", pts[o[2]:o[2] + n[2]])
    prm.set_editor_property("right_eye_vertices", pts[o[3]:o[3] + n[3]])
    opt = unreal.FitToTargetOptions()
    opt.set_editor_property("alignment_options", unreal.MetaHumanAlignmentOptions.NONE)
    opt.set_editor_property("disable_high_frequency_delta", False)   # 세부 변형까지 그대로
    prm.set_editor_property("options", opt)
    ok = SUB.fit_state_to_target_vertices(ch, prm)
    SUB.commit_face_state(ch)
    log(f"  꼭짓점 맞추기 {f} ok={ok}")


def eyes(ch, p):
    """눈 색은 다른 프리셋에서 통째로 가져옴 (예: 케냐 출신인데 바탕 프리셋 눈이 초록일 때)."""
    if p.get("eyes_from"):
        SUB.commit_eyes_settings(ch, preset(p["eyes_from"]).get_editor_property("eyes_settings"))


def skin(ch, p):
    """피부 톤 (2026-12-08, D-45 5차) — skin=(U, V): 메타휴먼 피부 톤 좌표 0~1. 얼굴 모양·눈·머리는 그대로.
    프리셋 값으로 본 U 는 밝기 쪽 (낮을수록 밝음): Aera 0.20 · Vivian 0.21 · Jelena 0.21 · Orlando 0.39 · Zuri 0.95.
    V 는 프리셋마다 0~1 로 흩어져 있어 색감(붉은기·노란기) 축으로 보임 — Vivian 0.42."""
    if not p.get("skin"):
        return
    u, v = p["skin"]
    ss = ch.get_editor_property("skin_settings")
    sk = ss.get_editor_property("skin")
    sk.set_editor_property("u", u)
    sk.set_editor_property("v", v)
    ss.set_editor_property("skin", sk)
    SUB.commit_skin_settings(ch, ss)
    log(f"  피부 톤 U={u:.3f} V={v:.3f}")


def sculpt_body(ch, p):
    cons = {str(c.name).lower().replace(" ", "_"): c for c in SUB.get_body_constraints(ch)}

    def setc(name, value):
        c = cons.get(name)
        if c is None:
            log(f"  (없는 제약 {name})")
            return
        c.is_active = True
        c.target_measurement = value
    setc("height", float(p["height"]))
    if p.get("muscular"):
        setc("chest", 112.0)
        setc("muscularity", 0.7) if "muscularity" in cons else None
    # 시안용: 가슴·허리 따로 (가슴만 키우면 배가 나와 보여 허리를 같이 조임)
    if p.get("chest"):
        setc("chest", float(p["chest"]))
    if p.get("waist"):
        setc("waist", float(p["waist"]))
    # 체형 둘레 (cm) — body=dict(chest=, underbust=, waist=, hip=, high_hip=, across_shoulder=, bicep=, thigh=, neck=)
    # 프리셋 값 예(2026-12-07 확인): 여 Jelena 가슴 81·허리 67·엉덩이 96 / 남 Jorge 가슴 132·허리 128(배가 나옴)
    for name, value in p.get("body", {}).items():
        setc(name, float(value))
    SUB.set_body_constraints(ch, list(cons.values()))
    SUB.commit_body_state(ch)


def wardrobe(ch, p):
    """머리·수염·의상 교체 후 의상 색 지정. 편집 중 미리보기 컬렉션에 해야 파라미터가 잡힘."""
    col = SUB.get_preview_collection(ch)
    inst = col.default_instance
    keys = {}
    for slot, name in p["grooms"].items():
        if name is None:
            inst.set_single_slot_selection(slot_name=slot, item_key=unreal.MetaHumanPaletteItemKey())
            continue
        path = f"{GROOM}/{GROOM_DIR[slot]}/WI_{name}.WI_{name}"
        wi = unreal.load_asset(path)
        if wi is None:
            log(f"  wardrobe 없음: {path}")
            continue
        key = col.try_add_item_from_wardrobe_item(slot, wi)
        inst.set_single_slot_selection(slot_name=slot, item_key=key)
        keys[slot] = key
    wi = unreal.load_asset(OUTFIT)
    key = col.try_add_item_from_wardrobe_item("Outfits", wi)
    inst.set_single_slot_selection(slot_name="Outfits", item_key=key)
    keys["Outfits"] = key
    SUB.on_edit_preview_collection(ch)
    SUB.assemble_for_preview(character=ch)
    params = inst.get_instance_parameters(item_path=unreal.MetaHumanPaletteItemPath(item_key=keys["Outfits"]))
    log(f"  outfit params: {[str(x.name) for x in params]}")
    for prm in params:
        if str(prm.name).startswith("PrimaryColor"):
            prm.set_color(value=unreal.LinearColor(*p["suit"], 1.0))
    set_hair_color(ch, p)
    sel = [f"{s.selection.slot_name}" for s in inst.get_slot_selection_data()]
    log(f"  slots: {sel}")


def set_hair_color(ch, p):
    """머리·수염·콧수염 색 (Melanin 0~1: 높을수록 어두움, 0.3 아래는 거의 흰색 / Redness: 붉은기).
    리깅 뒤에도 바꿀 수 있음 — FPG_MH_ONLY_CLOUD=1 FPG_MH_RECOLOR=1 이면 색만 바꾸고 다시 빌드."""
    mel, red = p.get("hair_color", (None, None))
    if mel is None:
        return
    inst = SUB.get_preview_collection(ch).default_instance
    SUB.assemble_for_preview(character=ch)
    for s in inst.get_slot_selection_data():
        sel = s.selection
        if str(sel.slot_name) == "Eyebrows" and p.get("brow_color"):   # D-72 v5: 금발 인물 눈썹이 하얗게 바래 보여 따로 짙게
            for prm in inst.get_instance_parameters(item_path=unreal.MetaHumanPaletteItemPath(item_key=sel.selected_item)):
                if str(prm.name) == "Melanin":
                    prm.set_float(value=p["brow_color"][0])
                elif str(prm.name) == "Redness":
                    prm.set_float(value=p["brow_color"][1])
            continue
        if str(sel.slot_name) not in ("Hair", "Beard", "Mustache"):
            continue
        for prm in inst.get_instance_parameters(item_path=unreal.MetaHumanPaletteItemPath(item_key=sel.selected_item)):
            if str(prm.name) == "Melanin":
                prm.set_float(value=mel)
            elif str(prm.name) == "Redness":
                prm.set_float(value=red)
    SUB.on_edit_preview_collection(ch)


def cloud(ch, p):
    if ch.get_editor_property("has_face_dna_blendshapes") and ch.get_editor_property("has_high_resolution_textures"):
        log("  리깅·텍스처 이미 있음 — 건너뜀")
        return
    rig = unreal.MetaHumanCharacterAutoRiggingRequestParams()
    rig.blocking = True
    rig.report_progress = False
    rig.rig_type = unreal.MetaHumanRigType.JOINTS_AND_BLEND_SHAPES
    SUB.request_auto_rigging(ch, rig)
    # 실패해도 예외 없이 돌아옴 (로그에 "Login Failed") → 결과로 확인
    if not ch.get_editor_property("has_face_dna_blendshapes"):
        raise RuntimeError("오토리깅 실패 — 에디터에서 Epic 계정 로그인이 필요 (로그의 LogMetaHumanAuth 확인)")
    log("  리깅 완료")
    tex = unreal.MetaHumanCharacterTextureRequestParams()
    tex.blocking = True
    tex.report_progress = False
    SUB.request_texture_sources(ch, tex)
    if not ch.get_editor_property("has_high_resolution_textures"):
        raise RuntimeError("텍스처 요청 실패 — Epic 로그인 확인")
    log("  텍스처 완료")


def build(ch, p):
    bp = unreal.MetaHumanCharacterEditorBuildParameters()
    bp.pipeline_type = unreal.MetaHumanDefaultPipelineType.OPTIMIZED
    bp.pipeline_quality = unreal.MetaHumanQualityLevel.MEDIUM
    bp.absolute_build_path = f"{BUILD}/{p['cs']}"
    bp.common_folder_path = f"{BUILD}/Common"
    bp.enable_wardrobe_item_validation = False
    if not SUB.can_build_meta_human(ch):
        raise RuntimeError("can_build_meta_human = False (리깅 안 됨?)")
    SUB.build_meta_human(character=ch, params=bp)
    # 빌드 결과(블루프린트·메시·텍스처)는 메모리에만 생김 → 저장하지 않으면 에디터 종료 때 사라짐
    unreal.EditorLoadingAndSavingUtils.save_dirty_packages(save_map_packages=False, save_content_packages=True)
    log(f"  빌드·저장 → {bp.absolute_build_path}")


def main():
    only = [s.strip().upper() for s in os.environ.get("FPG_MH_ONLY", "").split(",") if s.strip()]
    skip_cloud = bool(os.environ.get("FPG_MH_SKIP_CLOUD"))
    only_cloud = bool(os.environ.get("FPG_MH_ONLY_CLOUD"))
    todo = [p for p in PILOTS if not only or p["cs"] in only]
    # 한 세션에서 여러 명을 만들면 첫 사람만 머리 뒤쪽이 안 그려지는 일이 있었음 (회전해 보면 뒷머리가 잘림,
    # 2026-12-08 D-45 4차 — LANCER·IRONSIDE 가 각자 첫 순서일 때만 재현, 혼자 만들면 정상) → 첫 사람을 끝에 한 번 더 만듦
    if len(todo) > 1 and not only_cloud:
        todo.append(todo[0])
    for p in todo:
        log(f"=== {p['cs']} (프리셋 {p['base']})")
        if only_cloud:
            ch = unreal.load_asset(f"{ROOT}/MHC_{p['cs']}")
        else:
            ch = create_from_preset(p)
        with Edit(ch):
            if only_cloud and os.environ.get("FPG_MH_RECOLOR") == "1":
                set_hair_color(ch, p)
                try:   # D-66: 눈 색도 함께 (리깅된 뒤에도 바꿀 수 있음)
                    eyes(ch, p)
                except Exception as e:
                    unreal.log_error(f"FPG MH: {p['cs']} eyes 실패: {e}")
            if not only_cloud:
                for step in (mix_face, sculpt_face, landmark_moves, fit_vertices, eyes, skin, sculpt_body, wardrobe):
                    try:
                        step(ch, p)
                    except Exception as e:
                        unreal.log_error(f"FPG MH: {p['cs']} {step.__name__} 실패: {e}")
            if not skip_cloud:
                try:
                    cloud(ch, p)
                    if os.environ.get("FPG_MH_NO_BUILD") != "1":   # v5 후보: 촬영은 편집 미리보기 액터로 하므로 빌드 생략
                        build(ch, p)
                except Exception as e:
                    unreal.log_error(f"FPG MH: {p['cs']} 리깅/텍스처/빌드 실패 (Epic 로그인?): {e}")
        EAL.save_asset(f"{ROOT}/MHC_{p['cs']}", only_if_is_dirty=False)
        log(f"{p['cs']} 저장")
    log("all done")
    if os.environ.get("FPG_MH_QUIT") == "1":
        unreal.SystemLibrary.quit_editor()


main()
