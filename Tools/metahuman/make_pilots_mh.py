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
         grooms=dict(Hair="Hair_S_SideSweptFringe", Beard=None, Mustache="Mustache_S_PencilThin"), suit=(0.60, 0.62, 0.65)),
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
    # 잭 (LANCER) — 미국인 25세, 캡틴 아메리카 체격: 큰 키·넓은 가슴, 짧은 금발, 수염 없음
    # (1차 Lorenzo 바탕은 너무 늙어 보여 Orlando 로 바꿈)
    dict(cs="LANCER", hair_color=(0.58, 0.3), base="Orlando", mix=("Bruce", 0.3), height=188, chest=114, waist=80,
         grooms=dict(Hair="Hair_S_BrushCut", Beard=None, Mustache=None), suit=(0.025, 0.035, 0.07)),
    # 제인 (HALO) — 27세 교관 센티널, 짙은 밤색 머리를 뒤로 묶음
    dict(cs="HALO", hair_color=(0.92, 0.35), base="Jelena", mix=("Celeste", 0.3), height=171, feminine=True,
         grooms=dict(Hair="Hair_S_Updo", Beard=None, Mustache=None), suit=(0.06, 0.02, 0.035)),
    # IRONSIDE 존 메이슨 — 52세 부대장, 반백 짧은 머리·짧은 수염
    dict(cs="IRONSIDE", hair_color=(0.4, 0.05), base="Dominic", mix=("Walter", 0.2), height=185, waist=88,
         grooms=dict(Hair="Hair_S_BuzzCut", Beard="Beard_S_Stubble", Mustache=None), suit=(0.03, 0.04, 0.05)),
    # DUKE 라이언 브룩스 — 29세 1군 뱅가드, 자신만만
    dict(cs="DUKE", hair_color=(1.0, 0.1), base="Isaiah", mix=("Omari", 0.25), height=183,
         grooms=dict(Hair="Hair_S_360Waves", Beard="Beard_S_Stubble", Mustache=None), suit=(0.07, 0.05, 0.01)),
    # BOULDER 박도윤 — 30세 한국인, 덩치 큰 헤일스톰
    dict(cs="BOULDER", hair_color=(1.0, 0.05), base="Bo", mix=("Kelvin", 0.35), height=186, chest=118,
         grooms=dict(Hair="Hair_S_BuzzCut", Beard=None, Mustache=None), suit=(0.06, 0.045, 0.025)),
    # PATCH 에밀리 로스 — 26세 정비 담당, 짧은 붉은 머리
    dict(cs="PATCH", hair_color=(0.5, 1.0), base="Celeste", mix=("Vivian", 0.3), height=164, feminine=True,
         grooms=dict(Hair="Hair_S_Pixie", Beard=None, Mustache=None), suit=(0.03, 0.07, 0.035)),
    # GRIMM 빅토르 볼코프 — 55세 라이벌 부대장, 숱 적은 잿빛 머리·턱수염, 차가운 인상
    dict(cs="GRIMM", hair_color=(0.38, 0.0), base="Walter", mix=("Victor", 0.55), height=191, waist=82,
         grooms=dict(Hair="Hair_S_RecedeMessy", Beard="Beard_M_Stubble", Mustache=None), suit=(0.02, 0.02, 0.02)),
    # BELL 아이작 벨 — 61세 중장, 넘긴 백발·콧수염
    dict(cs="BELL", hair_color=(0.12, 0.0), base="Jorge", mix=("Walter", 0.4), height=178,
         grooms=dict(Hair="Hair_S_SlickBack", Beard=None, Mustache="Mustache_S_Full"), suit=(0.09, 0.085, 0.07)),
]
SET = os.environ.get("FPG_MH_SET", "").strip().lower()
if SET == "scenario":
    ROOT, PILOTS = SCENARIO_ROOT, SCENARIO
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


def eyes(ch, p):
    """눈 색은 다른 프리셋에서 통째로 가져옴 (예: 케냐 출신인데 바탕 프리셋 눈이 초록일 때)."""
    if p.get("eyes_from"):
        SUB.commit_eyes_settings(ch, preset(p["eyes_from"]).get_editor_property("eyes_settings"))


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
    if p.get("chest") or p.get("waist"):
        log(f"  제약 목록: {sorted(cons)}")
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
    for p in PILOTS:
        if only and p["cs"] not in only:
            continue
        log(f"=== {p['cs']} (프리셋 {p['base']})")
        if only_cloud:
            ch = unreal.load_asset(f"{ROOT}/MHC_{p['cs']}")
        else:
            ch = create_from_preset(p)
        with Edit(ch):
            if only_cloud and os.environ.get("FPG_MH_RECOLOR") == "1":
                set_hair_color(ch, p)
            if not only_cloud:
                for step in (mix_face, eyes, sculpt_body, wardrobe):
                    try:
                        step(ch, p)
                    except Exception as e:
                        unreal.log_error(f"FPG MH: {p['cs']} {step.__name__} 실패: {e}")
            if not skip_cloud:
                try:
                    cloud(ch, p)
                    build(ch, p)
                except Exception as e:
                    unreal.log_error(f"FPG MH: {p['cs']} 리깅/텍스처/빌드 실패 (Epic 로그인?): {e}")
        EAL.save_asset(f"{ROOT}/MHC_{p['cs']}", only_if_is_dirty=False)
        log(f"{p['cs']} 저장")
    log("all done")
    if os.environ.get("FPG_MH_QUIT") == "1":
        unreal.SystemLibrary.quit_editor()


main()
