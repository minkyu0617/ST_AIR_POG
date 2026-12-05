"""
조종사 8명을 메타휴먼(MetaHuman Creator in Unreal, UE 5.7+ 파이썬 API)으로 만듭니다 (2026-12-05, docs/14 D-32 2차).

실행 (에디터를 닫고):
  UnrealEditor-Cmd.exe FPG.uproject -run=pythonscript -script=<이 파일> -unattended -stdout
  또는 에디터 안에서: Tools > Execute Python Script
  인자(환경변수 FPG_MH_ONLY=VEGA,ANVIL 로 일부만, FPG_MH_SKIP_CLOUD=1 로 리깅·텍스처 요청 생략)

필요:
  - FPG.uproject 에 MetaHumanCharacter 플러그인 활성화
  - 리깅(request_auto_rigging)·텍스처(request_texture_sources)는 Epic 클라우드 서비스 → 에디터에 Epic 계정 로그인 필요
출력:
  /Game/FPG/Characters/Pilots/MHC_<콜사인>   메타휴먼 캐릭터 에셋 (편집 가능한 원본)
  /Game/FPG/Characters/Pilots/Built/<콜사인>  조립된 블루프린트·메시 (게임에서 사용)

참고: 엔진 예제 D:/UE_5.8/Engine/Plugins/MetaHuman/MetaHumanCharacter/Content/Python/examples/
얼굴은 프리셋 없이 얼굴 모델 계수(face model coefficients)를 콜사인별 시드로 조금씩 흔들어 만듭니다.
값은 아트 값이라 코드에 둡니다 (P5 는 밸런스 수치 대상).
"""
import os
import random

import unreal

ROOT = "/Game/FPG/Characters/Pilots"
BUILD = f"{ROOT}/Built"
GROOM = "/MetaHumanCharacter/Optional/Grooms/Bindings"
OUTFIT = "/MetaHumanCharacter/Optional/Clothing/WI_DefaultGarment.WI_DefaultGarment"

# 시안(조종사 8인)과 같은 사람들. skin_uv = 메타휴먼 피부 톤 팔레트 좌표(u, v) — 실제 화면 보고 조정.
# 키(cm)는 국적 평균 근처에서 개성을 조금 줌. 색은 비행복(기본 의상) 주색.
PILOTS = [
    dict(cs="VEGA", female=True, height=166, skin_uv=(0.28, 0.30), hair="Hair_S_LowPonytail", brows="Eyebrows_M_Natural",
         melanin=0.92, redness=0.15, suit=(0.29, 0.35, 0.43), seed=11, lips=(0.55, 0.22, 0.24)),
    dict(cs="ANVIL", female=False, height=188, skin_uv=(0.45, 0.42), hair="Hair_S_BuzzCut", brows="Eyebrows_M_Thick",
         beard="Beard_M_Curly", melanin=0.75, redness=0.35, suit=(0.36, 0.39, 0.25), seed=23, muscular=True),
    dict(cs="KESTREL", female=True, height=170, skin_uv=(0.70, 0.78), hair="Hair_M_TwistedBraids", brows="Eyebrows_M_Fine",
         melanin=1.0, redness=0.1, suit=(0.18, 0.19, 0.22), seed=37, lips=(0.35, 0.12, 0.12)),
    dict(cs="MISTRAL", female=False, height=180, skin_uv=(0.18, 0.18), hair="Hair_S_SideSweptFringe", brows="Eyebrows_M_Natural",
         mustache="Mustache_S_PencilThin", melanin=0.35, redness=0.45, suit=(0.88, 0.90, 0.92), seed=41),
    dict(cs="CIRCUIT", female=True, height=163, skin_uv=(0.30, 0.26), hair="Hair_S_UpdoBuns", brows="Eyebrows_S_FlatThin",
         melanin=0.95, redness=0.1, suit=(0.11, 0.17, 0.16), seed=53, lips=(0.6, 0.25, 0.28)),
    dict(cs="BLAZE", female=False, height=176, skin_uv=(0.55, 0.55), hair="Hair_S_CurlyFade", brows="Eyebrows_M_Dense",
         beard="Beard_S_Stubble", melanin=0.95, redness=0.2, suit=(0.10, 0.10, 0.12), seed=67),
    dict(cs="AURORA", female=True, height=175, skin_uv=(0.10, 0.12), hair="Hair_S_UpdoBraids", brows="Eyebrows_M_Fine",
         melanin=0.18, redness=0.25, suit=(0.86, 0.90, 0.92), seed=71, lips=(0.65, 0.35, 0.36)),
    dict(cs="RAVEN", female=False, height=182, skin_uv=(0.22, 0.24), hair="Hair_S_Clean", brows="Eyebrows_M_Slit",
         beard="Beard_S_Stubble", melanin=0.6, redness=0.4, suit=(0.22, 0.23, 0.26), seed=83),
]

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


def get_or_create(cs):
    path = f"{ROOT}/MHC_{cs}"
    if EAL.does_asset_exist(path):
        EAL.delete_asset(path)   # 매번 처음부터 — 스크립트가 원본
    return unreal.AssetToolsHelpers.get_asset_tools().create_asset(
        asset_name=f"MHC_{cs}", package_path=ROOT, asset_class=unreal.MetaHumanCharacter,
        factory=unreal.new_object(type=unreal.MetaHumanCharacterFactoryNew))


def sculpt_body(ch, p):
    cons = {str(c.name).lower().replace(" ", "_"): c for c in SUB.get_body_constraints(ch)}
    log(f"{p['cs']} body constraints: {sorted(cons)}")

    def setc(name, value):
        c = cons.get(name)
        if c is None:
            log(f"  (없는 제약 {name})")
            return
        c.is_active = True
        c.target_measurement = value
    setc("height", float(p["height"]))
    if p["female"]:
        # 여성 체형: 좁은 어깨·허리, 가슴·엉덩이 — 값은 cm, 화면 보고 조정
        setc("bust", 90.0)
        setc("waist", 68.0)
        setc("hips", 96.0)
    else:
        setc("chest", 104.0 if p.get("muscular") else 98.0)
        setc("waist", 84.0)
    if "muscularity" in cons:
        setc("muscularity", 0.65 if p.get("muscular") else 0.45)
    SUB.set_body_constraints(ch, list(cons.values()))
    SUB.commit_body_state(ch)


def sculpt_face(ch, p):
    """얼굴 모델 계수를 패치별로 시드 기반 소폭 변형. 계수 배열 구조는 엔진 테스트(test_sculpt_character.py) 참고:
    앞부분 헤더 뒤에 [패치 계수 개수 n, 계수 n개] 가 반복된다고 가정하고, 실패하면 랜드마크 방식으로 대체."""
    rnd = random.Random(p["seed"])
    co = list(SUB.get_face_model_coefficients(ch))
    log(f"{p['cs']} face coefficients: {len(co)}")
    if len(co) > 12:
        i = 9
        patches = 0
        while i < len(co):
            n = int(co[i])
            if n <= 0 or i + 1 + n > len(co):
                break
            for k in range(i + 1, i + 1 + n):
                co[k] += rnd.gauss(0.0, 0.9)    # 표준편차 — 클수록 개성 강함 (너무 크면 일그러짐)
            i += 1 + n
            patches += 1
        log(f"  {patches} patches perturbed")
        SUB.set_face_model_coefficients(ch, co)
    SUB.commit_face_state(ch)


def skin(ch, p):
    sp = unreal.MetaHumanCharacterSkinProperties()
    sp.u, sp.v = p["skin_uv"]
    sp.roughness = 0.9
    sp.face_texture_index = p["seed"] % 8
    sp.body_texture_index = p["seed"] % 4
    ss = unreal.MetaHumanCharacterSkinSettings()
    ss.skin = sp
    ss.enable_texture_overrides = False
    ch.preview_material_type = unreal.MetaHumanCharacterSkinPreviewMaterial.EDITABLE
    SUB.commit_skin_settings(ch, ss)
    if p["female"]:
        mk = unreal.MetaHumanCharacterMakeupSettings()
        lips = unreal.MetaHumanCharacterLipsMakeupProperties()
        lips.color = unreal.LinearColor(*p["lips"], 1.0)
        lips.opacity = 0.35
        lips.roughness = 0.4
        lips.type = unreal.MetaHumanCharacterLipsMakeupType.NATURAL if hasattr(
            unreal.MetaHumanCharacterLipsMakeupType, "NATURAL") else lips.type
        mk.lips = lips
        SUB.commit_makeup_settings(ch, mk)


def add_item(ch, slot, path):
    wi = unreal.load_asset(path)
    if wi is None:
        log(f"  wardrobe 없음: {path}")
        return None
    key = ch.internal_collection.try_add_item_from_wardrobe_item(slot, wi)
    ch.internal_collection.default_instance.try_add_slot_selection(
        unreal.MetaHumanPipelineSlotSelection(slot_name=slot, selected_item=key))
    return key


def wardrobe(ch, p):
    keys = {}
    keys["Hair"] = add_item(ch, "Hair", f"{GROOM}/Hair/WI_{p['hair']}.WI_{p['hair']}")
    keys["Eyebrows"] = add_item(ch, "Eyebrows", f"{GROOM}/Eyebrows/WI_{p['brows']}.WI_{p['brows']}")
    if p.get("beard"):
        keys["Beard"] = add_item(ch, "Beard", f"{GROOM}/Beards/WI_{p['beard']}.WI_{p['beard']}")
    if p.get("mustache"):
        keys["Mustache"] = add_item(ch, "Mustache", f"{GROOM}/Mustaches/WI_{p['mustache']}.WI_{p['mustache']}")
    keys["Outfits"] = add_item(ch, "Outfits", OUTFIT)
    return keys


def wardrobe_params(ch, p, keys):
    SUB.assemble_for_preview(character=ch)
    inst = ch.internal_collection.default_instance
    for slot, key in keys.items():
        if key is None:
            continue
        params = inst.get_instance_parameters(item_path=unreal.MetaHumanPaletteItemPath(item_key=key))
        names = [str(x.name) for x in params]
        if slot == "Outfits":
            log(f"  outfit params: {names}")
            for prm in params:
                if str(prm.name).startswith("PrimaryColor"):
                    prm.set_color(value=unreal.LinearColor(*p["suit"], 1.0))
        else:
            for prm in params:
                if str(prm.name) == "Melanin":
                    prm.set_float(value=p["melanin"])
                elif str(prm.name) == "Redness":
                    prm.set_float(value=p["redness"])


def cloud(ch, p):
    if os.environ.get("FPG_MH_SKIP_CLOUD"):
        log(f"{p['cs']} 클라우드 단계 생략")
        return False
    rig = unreal.MetaHumanCharacterAutoRiggingRequestParams()
    rig.blocking = True
    rig.report_progress = False
    rig.rig_type = unreal.MetaHumanRigType.JOINTS_AND_BLENDSHAPES
    SUB.request_auto_rigging(ch, rig)
    tex = unreal.MetaHumanCharacterTextureRequestParams()
    tex.blocking = True
    tex.report_progress = False
    SUB.request_texture_sources(ch, tex)
    return True


def build(ch, p):
    bp = unreal.MetaHumanCharacterEditorBuildParameters()
    bp.pipeline_type = unreal.MetaHumanDefaultPipelineType.OPTIMIZED
    bp.pipeline_quality = unreal.MetaHumanQualityLevel.MEDIUM
    bp.absolute_build_path = f"{BUILD}/{p['cs']}"
    bp.common_folder_path = f"{BUILD}/Common"
    bp.enable_wardrobe_item_validation = False
    SUB.build_meta_human(character=ch, params=bp)


def main():
    only = [s.strip().upper() for s in os.environ.get("FPG_MH_ONLY", "").split(",") if s.strip()]
    for p in PILOTS:
        if only and p["cs"] not in only:
            continue
        log(f"=== {p['cs']}")
        ch = get_or_create(p["cs"])
        with Edit(ch):
            for step in (sculpt_body, sculpt_face, skin):
                try:
                    step(ch, p)
                except Exception as e:
                    unreal.log_error(f"FPG MH: {p['cs']} {step.__name__} 실패: {e}")
        keys = wardrobe(ch, p)
        with Edit(ch):
            try:
                wardrobe_params(ch, p, keys)
            except Exception as e:
                unreal.log_error(f"FPG MH: {p['cs']} wardrobe_params 실패: {e}")
            rigged = False
            try:
                rigged = cloud(ch, p)
            except Exception as e:
                unreal.log_error(f"FPG MH: {p['cs']} 리깅/텍스처 실패 (Epic 로그인?): {e}")
            if rigged:
                try:
                    build(ch, p)
                except Exception as e:
                    unreal.log_error(f"FPG MH: {p['cs']} 빌드 실패: {e}")
        EAL.save_asset(f"{ROOT}/MHC_{p['cs']}", only_if_is_dirty=False)
        log(f"{p['cs']} 저장")
    log("all done")


main()
