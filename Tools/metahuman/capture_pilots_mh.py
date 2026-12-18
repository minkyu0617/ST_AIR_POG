"""
메타휴먼 조종사 확인용 캡처 (2026-12-05, docs/14 D-32 2차).

에디터(실제 RHI)가 필요합니다 — 커맨드렛(-run=pythonscript)은 렌더링이 안 됩니다.
실행: Tools/metahuman/capture_pilots_mh.ps1  (에디터를 띄워 이 스크립트를 돌리고 끝나면 닫음)
  환경변수
    FPG_CAP_LIST   "이름=에셋경로;이름=에셋경로"  (없으면 /Game/FPG/Characters/Pilots/MHC_* 8명)
    FPG_CAP_WARMUP 첫 캐릭터 전 대기 초 (셰이더 컴파일, 기본 240)
    FPG_CAP_WAIT   캐릭터마다 대기 초 (기본 25)
    FPG_CAP_EV     노출 보정 (기본 0)
출력: Saved/Screenshots/FPG_Pilot_<이름>_face.png / _body.png (나란히 한 장은 ps1 -Lineup 이 붙임)
한 세션에서 여러 명을 찍으면 두 번째부터 머리카락이 안 찍힘 → ps1 이 조종사마다 에디터를 새로 띄움.

캐릭터는 MetaHumanCharacterEditorSubsystem.spawn_meta_human_actor 로 띄운 편집 미리보기 액터를 찍습니다
(빌드된 블루프린트가 아니라 캐릭터 에셋 그대로 — 리깅·텍스처 전후 모두 찍을 수 있음).
"""
import math
import os
import time

import unreal

PILOTS = ["VEGA", "ANVIL", "KESTREL", "MISTRAL", "CIRCUIT", "BLAZE", "AURORA", "RAVEN"]
ROOT = "/Game/FPG/Characters/Pilots"
OUT = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir()), "Screenshots")
SUB = unreal.get_editor_subsystem(unreal.MetaHumanCharacterEditorSubsystem)
EAS = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
LES = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
WARMUP = float(os.environ.get("FPG_CAP_WARMUP", "240"))
WAIT = float(os.environ.get("FPG_CAP_WAIT", "25"))
EV = float(os.environ.get("FPG_CAP_EV", "0"))
FACE_ONLY = os.environ.get("FPG_CAP_FACEONLY") == "1"
SHOOT = float(os.environ.get("FPG_CAP_SHOOT", "8"))   # 샷마다 캡처를 반복하는 초
TURN = int(os.environ.get("FPG_CAP_TURN", "0") or 0)   # >0 이면 한 바퀴 회전 사진 N장 (턴테이블, 2026-12-08 D-45 3차)
# 턴테이블을 몇 개의 높이(카메라 앙각, 도)에서 찍을지 — 위아래로도 돌려 보기 (2026-12-08 4차, 사용자 "전투기처럼 세로로도")
PITCHES = [float(x) for x in os.environ.get("FPG_CAP_PITCHES", "0").split(",") if x.strip()]


def log(m):
    unreal.log(f"FPG CAP: {m}")


# 블렌더로 직접 기른 머리카락 그룸 (2026-12-08 D-45 5차, 사용자 "이미지를 기준으로 직접 그려봐")
# 프리셋 머리를 뺀(Hair=None) 인물의 빈 Hair 그룸 컴포넌트에 넣음. 바인딩 없이 얼굴 메시 기준 정지 촬영용.
CUSTOM_GROOMS = {"HALO": "/Game/FPG/Characters/Scenario/Hair/HALO_hair",
                 "LANCER": "/Game/FPG/Characters/Scenario/Hair/LANCER_hair"}   # D-66 v4: 잭 머리 직접 심음 (에셋이 있을 때만)
CUSTOM_HAIR_COLOR = {"HALO": (0.78, 0.38)}   # (멜라닌, 붉은기) — make_pilots_mh.py 의 hair_color 와 같은 값
# D-66 v2 시안 (2026-12-11): 제인 금발(꿀빛, 뿌리 조금 짙게는 못 함), 잭 짙은 갈색. FPG_CAP_V2=1 일 때 촬영에서만 덮어씀
#   (캐릭터 에셋의 머리색은 그대로 — 확정되면 make_pilots_mh.py SCENARIO 값으로 옮김)
V2 = os.environ.get("FPG_CAP_V2") == "1"
if V2:
    CUSTOM_HAIR_COLOR["HALO"] = (0.38, 0.42)   # 0.2 는 백금발로 나옴 → 꿀빛
HAIR_OVERRIDE = {"LANCER": (0.98, 0.04)} if V2 else {}   # 프리셋 그룸(Hair·Eyebrows) 색만 덮어씀   # 3차 r8: 흑갈색 (make_pilots_mh hair_color 와 맞춤)
HAIR_MAT = "/MetaHumanCharacter/Materials/MI_Hair"
# FPG_CAP_GROOM="LANCER=/MetaHumanCharacter/Optional/Grooms/GroomAssets/Hair/Hair_S_PulledBack/Hair_S_PulledBack" — 머리 그룸 바꿔 보기 (D-66)
for _kv in filter(None, os.environ.get("FPG_CAP_GROOM", "").split(";")):
    _k, _v = _kv.split("=", 1)
    CUSTOM_GROOMS[_k] = _v
    if _k in HAIR_OVERRIDE:
        CUSTOM_HAIR_COLOR[_k] = HAIR_OVERRIDE[_k]


def recolor_hair(actor, name):
    if name not in HAIR_OVERRIDE:
        return
    mel, red = HAIR_OVERRIDE[name]
    for c in actor.get_components_by_class(unreal.GroomComponent):
        if c.get_name() not in ("Hair", "Eyebrows", "Beard", "Mustache"):
            continue
        for i in range(max(1, c.get_num_materials())):
            m = c.get_material(i)
            if m is None:
                continue
            mid = c.create_dynamic_material_instance(i, m)
            if c.get_name() in ("Hair", "Eyebrows"):
                mid.set_scalar_parameter_value("hairMelanin", mel)
                mid.set_scalar_parameter_value("hairRedness", red)
            else:
                mid.set_scalar_parameter_value("hairMelanin", min(1.0, mel + 0.03))
        log(f"{name}: {c.get_name()} 색 덮어씀 멜라닌 {mel}")


def apply_custom_groom(actor, name):
    path = CUSTOM_GROOMS.get(name)
    if not path or not unreal.EditorAssetLibrary.does_asset_exist(path):
        return False
    g = unreal.load_asset(path)
    comps = actor.get_components_by_class(unreal.GroomComponent)
    hair = next((c for c in comps if c.get_name() == "Hair"), None)
    if hair is None:
        log(f"{name}: Hair 그룸 컴포넌트 없음 {[c.get_name() for c in comps]}")
        return False
    try:
        hair.set_editor_property("binding_asset", None)
    except Exception as e:
        log(f"binding 해제 실패 {e}")
    try:
        hair.set_groom_asset(g)
    except Exception:
        hair.set_editor_property("groom_asset", g)
    hair.set_visibility(True)
    try:
        hair.set_enable_simulation(False)   # 긴 머리가 처지지 않게 (단발 첫 촬영)
    except Exception as e:
        log(f"simulation 끄기 실패 {e}")
    # 그룸 기본 재질은 금발로 나옴 → 메타휴먼 머리 재질에 흑발(멜라닌) 값 (5차 첫 촬영)
    base = unreal.load_asset(HAIR_MAT)
    if base:
        names = [str(n) for n in unreal.MaterialEditingLibrary.get_scalar_parameter_names(base)]
        log(f"hair mat params {names}")
        mid = hair.create_dynamic_material_instance(0, base)
        mel, red = CUSTOM_HAIR_COLOR.get(name, (1.0, 0.08))
        # 기본색만 — 옴브레·하이라이트·부분 염색은 끔 (켜 두면 정수리에 붉은 얼룩이 생겼음)
        vals = {"hairMelanin": mel, "hairRedness": red, "RedVariation": 0.0,
                "Ombre": 0.0, "Highlights": 0.0, "Region": 0.0, "WhiteAmount": 0.0,
                "TRTSaturation": 0.0, "HairRoughness": 0.42}   # 헬멧처럼 번들거려서 거칠기 올림   # 두 번째 반사광이 붉게 물들던 것 (5차 두 번째 촬영)
        for n, v in vals.items():
            if n in names:
                mid.set_scalar_parameter_value(n, v)
        for i in range(max(1, hair.get_num_materials())):
            hair.set_material(i, mid)
    par = hair.get_attach_parent()
    log(f"{name}: 직접 만든 머리 {path} → {par.get_name() if par else None}, rel {hair.get_relative_transform()}")
    return True


# 블렌더에서 만든 비행복·제복 입혀 찍기 (2026-12-08 D-52) — FPG_CAP_OUTFIT=스태틱 메시 경로,
# FPG_CAP_HIDEHAIR=1 이면 머리카락을 숨김(헬멧·모자 속으로 뚫고 나오지 않게). 의상 메시는 인물과 같은 원점 좌표로 만들어져
# 액터 원점에 그대로 놓으면 맞음. 메타휴먼 기본 옷(ChaosCloth)은 숨김.
OUTFIT = os.environ.get("FPG_CAP_OUTFIT", "").strip()
HIDE_HAIR = os.environ.get("FPG_CAP_HIDEHAIR") == "1"
# FPG_CAP_OUTFIT_ONLY=1 — 사람은 숨기고 옷만 (사용자 "의상을 바로 입혀보지 말고 의상 따로 렌더링해서 확인", 2026-12-08)
OUTFIT_ONLY = os.environ.get("FPG_CAP_OUTFIT_ONLY") == "1"


OUTFIT_ACTORS = []


def apply_outfit(actor, name=""):
    if not OUTFIT:
        return
    OUTFIT_ = OUTFIT.replace("{name}", name)
    sm = unreal.load_asset(OUTFIT_)
    if sm is None:
        log(f"의상 없음 {OUTFIT_}")
        return
    a = EAS.spawn_actor_from_class(unreal.StaticMeshActor, actor.get_actor_location(), actor.get_actor_rotation())
    a.static_mesh_component.set_static_mesh(sm)
    a.static_mesh_component.set_mobility(unreal.ComponentMobility.MOVABLE)
    for c in actor.get_components_by_class(unreal.PrimitiveComponent):
        cn = c.get_class().get_name()
        if "Cloth" in cn or (isinstance(c, unreal.SkeletalMeshComponent) and c.get_name() not in ("Body", "Face")):
            c.set_visibility(False, True)
            log(f"숨김 {c.get_name()}:{cn}")
        if HIDE_HAIR and isinstance(c, unreal.GroomComponent) and c.get_name() in ("Hair", "Fuzz"):
            c.set_visibility(False, True)
            log(f"머리카락 숨김 {c.get_name()}")
    # 재질: 슬롯 M_<키> → MI_Outfit_<키> (import_outfit.py 가 만든 것). team 은 부대 이름이 붙음
    smc = a.static_mesh_component
    team = OUTFIT_.split(".")[0].rsplit("_", 1)[-1]
    mdir = OUTFIT_.rsplit("/", 1)[0] + "/Materials"
    for i, sn in enumerate(smc.get_material_slot_names()):
        key = str(sn)[2:] if str(sn).startswith("M_") else str(sn)
        mp = f"{mdir}/MI_Outfit_{key}_{team}" if key == "team" else f"{mdir}/MI_Outfit_{key}"
        cur = smc.get_material(i)
        if unreal.EditorAssetLibrary.does_asset_exist(mp):
            smc.set_material(i, unreal.load_asset(mp))
        log(f"slot {i} {sn}: {cur.get_name() if cur else None} → {mp}")
    if OUTFIT_ONLY:
        for c in actor.get_components_by_class(unreal.PrimitiveComponent):
            c.set_visibility(False, True)
        log("사람 숨김 — 옷만 촬영")
    log(f"의상 {OUTFIT_} 입힘")
    OUTFIT_ACTORS.append(a)
    return a


# 자세 (D-65 2차, 2026-12-11): FPG_CAP_POSE=애니메이션 시퀀스 경로, FPG_CAP_POSE_T=몇 초 프레임.
# 편집 미리보기 액터는 Manual 모드라 몸·얼굴에 시퀀스를 바로 걸 수 있음. 얼굴은 몸을 따라가게(leader pose),
# 블렌더로 기른 머리(바인딩 없음)는 head 뼈에 붙여 고개를 따라가게. 뼈 위치는 Saved/Screenshots/<이름>_pose_bones.txt
POSE = os.environ.get("FPG_CAP_POSE", "").strip()
POSE_T = float(os.environ.get("FPG_CAP_POSE_T", "0") or 0)
POSE_BONES = ["root", "pelvis", "spine_05", "neck_01", "head", "upperarm_l", "upperarm_r", "lowerarm_l", "lowerarm_r",
              "hand_l", "hand_r", "middle_metacarpal_l", "middle_metacarpal_r", "thigh_l", "thigh_r", "calf_l", "calf_r", "foot_l", "foot_r", "ball_l", "ball_r"]


POSE_JSON = os.environ.get("FPG_CAP_POSEJSON", "").strip()


def _qinv(q):
    for f in (lambda: q.inversed(), lambda: unreal.MathLibrary.quat_inversed(q), lambda: q.inverse()):
        try:
            return f()
        except AttributeError:
            pass
    return unreal.Quat(-q.x, -q.y, -q.z, q.w)


def _qmul(a, b):
    """a*b (b 다음 a)."""
    for f in (lambda: a * b, lambda: unreal.MathLibrary.multiply_quat_quat(a, b), lambda: a.multiply(b)):
        try:
            return f()
        except (AttributeError, TypeError):
            pass
    w = a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z
    x = a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y
    y = a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x
    z = a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w
    return unreal.Quat(x, y, z, w)


def _qrot(q, v):
    p = _qmul(_qmul(q, unreal.Quat(v.x, v.y, v.z, 0.0)), unreal.Quat(-q.x, -q.y, -q.z, q.w))
    return unreal.Vector(p.x, p.y, p.z)


# 밝은 미소 (D-66 v2 시안): FPG_CAP_SMILE=세기(0~1). 얼굴에 몸과 같은 자세 + 표정 커브(CTRL_expressions_*)를 담은 시퀀스를 따로 걸어
# 얼굴 후처리 애님(RigLogic)이 커브를 읽게 함 (leader pose 면 커브가 안 감)
SMILE = float(os.environ.get("FPG_CAP_SMILE", "0") or 0)
SMILE_CURVES = {"CTRL_expressions_mouthCornerPullL": 0.75, "CTRL_expressions_mouthCornerPullR": 0.75,
                "CTRL_expressions_mouthCornerWideL": 0.25, "CTRL_expressions_mouthCornerWideR": 0.25,
                "CTRL_expressions_eyeCheekRaiseL": 0.55, "CTRL_expressions_eyeCheekRaiseR": 0.55,
                "CTRL_expressions_eyeSquintInnerL": 0.2, "CTRL_expressions_eyeSquintInnerR": 0.2,
                "CTRL_expressions_mouthUpperLipRaiseL": 0.25, "CTRL_expressions_mouthUpperLipRaiseR": 0.25,
                "CTRL_expressions_mouthLowerLipDepressL": 0.2, "CTRL_expressions_mouthLowerLipDepressR": 0.2,
                "CTRL_expressions_mouthLipsPartL": 0.15, "CTRL_expressions_mouthLipsPartR": 0.15,
                "CTRL_expressions_jawOpen": 0.06, "CTRL_expressions_noseWrinkleL": 0.08, "CTRL_expressions_noseWrinkleR": 0.08}


def build_pose_anim(body, name, curves=None, tag=""):
    """블렌더 자세(blender_pose.py JSON)를 한 프레임 애니메이션 시퀀스로 만듦.
    JSON 의 뼈마다 '휴식 대비 월드 회전 차이'와 '자세 뒤 위치' → 휴식 자세의 컴포넌트 공간 변환에 곱해 자세의 컴포넌트 변환 →
    부모 기준 지역 변환으로 바꿔 트랙에 넣음. 몸 컴포넌트가 아직 휴식 자세일 때 불러야 함."""
    import json
    with open(POSE_JSON.replace("{name}", name), encoding="utf-8") as f:
        js = json.load(f)
    mesh = body.get_skeletal_mesh_asset()
    skel = mesh.get_editor_property("skeleton")
    log(f"뼈대 {skel.get_path_name() if skel else None} 메시 {mesh.get_path_name()}")
    pkg = "/Game/FPG/Characters/Scenario/Poses"
    # 실행마다 새 이름 (D-66): 있던 시퀀스를 지우고 같은 이름으로 다시 만들면 미리보기 몸에 자세가 안 걸렸음
    an = f"A_FPG_Pose_{name}{tag}_{int(time.time())}"
    fac = unreal.AnimSequenceFactory()
    fac.set_editor_property("target_skeleton", skel)
    seq = unreal.AssetToolsHelpers.get_asset_tools().create_asset(an, pkg, unreal.AnimSequence, fac)
    # 메타휴먼 공용 뼈대의 기준 메시는 이 인물 몸과 키가 달라, 시퀀스의 위치가 'AnimationScaled' 로 늘어남(D-66 첫 촬영: 몸이 14% 커짐)
    # → 이 인물 몸 메시를 리타깃 기준으로
    for prop in ("retarget_source_asset", "retarget_source"):
        try:
            seq.set_editor_property(prop, mesh if prop == "retarget_source_asset" else unreal.Name(mesh.get_name()))
            log(f"retarget {prop} = {mesh.get_name()}")
            break
        except Exception as e:
            log(f"retarget {prop} 실패 {e}")
    ctrl = seq.get_editor_property("controller")
    ctrl.open_bracket(unreal.Text("FPG pose"), False)
    if hasattr(ctrl, "initialize_model"):
        ctrl.initialize_model()
    ctrl.set_frame_rate(unreal.FrameRate(30, 1), False)
    ctrl.set_number_of_frames(unreal.FrameNumber(1), False)
    # 회전만 옮김 (2026-12-11 D-66): 위치까지 넣으면 뼈 길이가 어긋나 몸이 늘어났음 →
    # 뼈마다 '휴식 대비 월드 회전 차이' d 로 자세의 컴포넌트 회전 = d * 휴식 회전, 지역 회전 = 부모 자세 회전⁻¹ * 그것.
    # 지역 위치는 휴식 자세 그대로, 골반만 블렌더에서 옮긴 만큼(ue - ue_rest) 더함.
    CS = unreal.RelativeTransformSpace.RTS_COMPONENT
    PS = unreal.RelativeTransformSpace.RTS_PARENT_BONE_SPACE
    posed = {}
    rest_cs = {}
    n = 0
    for b in js["order"]:
        if not body.does_socket_exist(b):
            continue
        ref = body.get_socket_transform(b, CS)
        refl = body.get_socket_transform(b, PS)
        qx, qy, qz, qw, x, y, z = js["ue"][b]
        d = unreal.Quat(qx, qy, qz, qw)
        rot = _qmul(d, ref.rotation)
        posed[b] = rot
        rest_cs[b] = ref
        par = js["parent"][b]
        prot = posed.get(par)
        if prot is None:
            prot = body.get_socket_transform(par, CS).rotation if body.does_socket_exist(par) else unreal.Quat()
        lrot = _qmul(_qinv(prot), rot)
        lt = refl.translation
        if b == "pelvis" and "ue_rest" in js:
            rx, ry, rz = js["ue_rest"][b]
            dv = unreal.Vector(x - rx, y - ry, z - rz)
            pref = body.get_socket_transform(par, CS).rotation if body.does_socket_exist(par) else unreal.Quat()
            lt = lt + _qrot(_qinv(pref), dv)
        ok1 = ctrl.add_bone_curve(b, False)
        ok2 = ctrl.set_bone_track_keys(b, [lt, lt], [lrot, lrot], [refl.scale3d, refl.scale3d], False)
        if n < 2 or b in ("hand_r", "upperarm_r", "pelvis"):
            log(f"track {b} add={ok1} keys={ok2} local={lt} {lrot}")
        n += 1
    ctrl.close_bracket(False)
    for cn, cv in (curves or {}).items():
        try:
            unreal.AnimationLibrary.add_curve(seq, cn, unreal.RawCurveTrackTypes.RCT_FLOAT, False)
            unreal.AnimationLibrary.add_float_curve_keys(seq, cn, [0.0, 1.0 / 30.0], [cv, cv])
        except Exception as e:
            log(f"curve {cn} 실패 {e}")
    if curves:
        log(f"표정 커브 {len(curves)}개")
    try:
        log(f"seq len {seq.get_play_length()} frames {seq.get_editor_property('number_of_sampled_frames') if hasattr(seq, 'number_of_sampled_frames') else '?'}")
        tr = unreal.AnimationLibrary.get_bone_pose_for_frame(seq, "hand_r", 0, False)
        log(f"seq hand_r local f0 {tr}")
    except Exception as e:
        log(f"seq check {e}")
    unreal.EditorAssetLibrary.save_loaded_asset(seq)
    log(f"자세 시퀀스 {pkg}/{an} 뼈 {n}")
    return seq


POSE_SEQS = {}
POSE_ACTORS = []   # (액터, 이름) — 샷마다 자세 다시 걺


def _quiet_retarget(comp):
    """3차 r8: 다시 만든 편집 미리보기 액터에 RetargetComponent 가 붙어 단일 노드 애니메이션을 덮어씀(맨몸이 A 자세로 겹쳐 찍힘)
    → 그 액터의 리타깃 컴포넌트를 끄고 후처리 애니 블루프린트도 끔."""
    try:
        owner = comp.get_owner()
        for c in owner.get_components_by_class(unreal.ActorComponent):
            if "Retarget" in c.get_class().get_name():
                c.set_component_tick_enabled(False)
                c.deactivate()
                c.destroy_component(owner)
                log(f"리타깃 컴포넌트 제거 {c.get_name()}")
    except Exception as e:
        log(f"리타깃 끄기 실패 {e}")


def _play_still(comp, seq, t=0.0):
    _quiet_retarget(comp)
    comp.set_update_animation_in_editor(True)
    comp.set_animation_mode(unreal.AnimationMode.ANIMATION_SINGLE_NODE)
    comp.set_animation(seq)
    comp.set_play_rate(0.0)
    comp.play(False)
    comp.set_position(t, False)
    # 3차 r8: 위 방식만으로는 뼈가 휴식 자세 그대로였음(편집 미리보기·빌드 블루프린트 둘 다) —
    # probe_pose 시험에서 override_animation_data 만 손이 JSON 자리(-36.4, 15.5, 110.7)로 감
    comp.override_animation_data(seq, True, True, t, 0.0)


def reapply_pose(actor, name):
    """자세·표정 시퀀스를 다시 검 — 편집 미리보기 액터가 가끔 애니메이션을 풀어 A 자세로 돌아감(D-66 3차 촬영)
    → 샷마다 찍기 전에 다시 걸고, 손 뼈가 JSON 자리에 있는지 기록."""
    if name not in POSE_SEQS:
        return
    seq, fseq = POSE_SEQS[name]
    comps = {c.get_name(): c for c in actor.get_components_by_class(unreal.SkeletalMeshComponent)}
    body, face = comps.get("Body"), comps.get("Face")
    _play_still(body, seq, POSE_T)
    if face is not None:
        if fseq is not None:
            _play_still(face, fseq, 0.0)
        else:
            face.set_update_animation_in_editor(True)
            face.set_leader_pose_component(body, True)
    try:
        h = body.get_socket_location("hand_r")
        log(f"{name} 자세 다시 걺 hand_r {h.x:.1f} {h.y:.1f} {h.z:.1f}")
    except Exception:
        pass


def apply_pose(actor, name):
    if not POSE and not POSE_JSON:
        return
    if POSE_JSON:
        body0 = next(c for c in actor.get_components_by_class(unreal.SkeletalMeshComponent) if c.get_name() == "Body")
        seq = build_pose_anim(body0, name)
    else:
        seq = unreal.load_asset(POSE)
    if seq is None:
        log(f"자세 없음 {POSE}")
        return
    comps = {c.get_name(): c for c in actor.get_components_by_class(unreal.SkeletalMeshComponent)}
    body, face = comps.get("Body"), comps.get("Face")
    for g in actor.get_components_by_class(unreal.GroomComponent):
        if g.get_name() == "Hair" and name in CUSTOM_GROOMS and face is not None:
            g.attach_to_component(face, "head", unreal.AttachmentRule.KEEP_WORLD, unreal.AttachmentRule.KEEP_WORLD,
                                  unreal.AttachmentRule.KEEP_WORLD, False)
            log("직접 만든 머리 → head 뼈")
    fseq = None
    if face is not None and SMILE > 0 and POSE_JSON:
        curves = SMILE_CURVES
        if os.environ.get("FPG_CAP_CLOSED") == "1":   # D-66 3차: 시안은 입 다문 미소 — 입술 벌림·턱 벌림 뺌
            # r8: 윗입술 올림·아랫입술 내림도 빼고(이가 보였음), 입꼬리 옆으로 벌림은 줄임(입이 너무 넓었음) — 입꼬리만 살짝 올림
            curves = {k: (v * 0.4 if "CornerWide" in k else v) for k, v in SMILE_CURVES.items()
                      if not any(t in k for t in ("LipsPart", "jawOpen", "UpperLipRaise", "LowerLipDepress"))}
            # r10: 시안 눈은 웃어서 가늘고 깊어 보임 — 볼 올림·눈 찡그림 더, 눈썹 살짝 내림
            curves.update({"CTRL_expressions_eyeCheekRaiseL": 0.8, "CTRL_expressions_eyeCheekRaiseR": 0.8,
                           "CTRL_expressions_eyeSquintInnerL": 0.45, "CTRL_expressions_eyeSquintInnerR": 0.45,
                           "CTRL_expressions_browDownL": 0.2, "CTRL_expressions_browDownR": 0.2})
        fseq = build_pose_anim(face, name, {k: v * SMILE for k, v in curves.items()}, "_face")
        log(f"얼굴 미소 {SMILE}")
    POSE_SEQS[name] = (seq, fseq)
    reapply_pose(actor, name)
    POSE_ACTORS.append((actor, name))
    log(f"자세 {POSE} t={POSE_T}")


def dump_bones(actor, name):
    if not POSE and not POSE_JSON:
        return
    body = next((c for c in actor.get_components_by_class(unreal.SkeletalMeshComponent) if c.get_name() == "Body"), None)
    lines = []
    for b in POSE_BONES:
        if body.does_socket_exist(b):
            v = body.get_socket_location(b)
            lines.append(f"{b} {v.x:.2f} {v.y:.2f} {v.z:.2f}")
    with open(os.path.join(OUT, f"{name}_pose_bones.txt"), "w", encoding="utf-8") as f:
        f.write("\n".join(lines))
    log("bones " + "; ".join(lines))
    try:
        ai = body.get_anim_instance()
        log(f"애니 모드 {body.get_editor_property('animation_mode')} 인스턴스 {ai.get_class().get_name() if ai else None} "
            f"뼈대 {body.get_skeletal_mesh_asset().get_editor_property('skeleton').get_path_name()}")
    except Exception as e:
        log(f"애니 상태 확인 실패 {e}")


def targets():
    env = os.environ.get("FPG_CAP_LIST", "").strip()
    if env:
        out = []
        for part in env.split(";"):
            if "=" in part:
                n, p = part.split("=", 1)
                out.append((n.strip(), p.strip()))
        return out
    return [(cs, f"{ROOT}/MHC_{cs}.MHC_{cs}") for cs in PILOTS]


def world():
    return unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()


STAGE = []   # 조명·배경판 (액터, 처음 위치, 처음 회전) — 턴테이블 때 인물 대신 무대를 돌림


def spawn(cls, loc, rot=unreal.Rotator(0, 0, 0)):
    a = EAS.spawn_actor_from_class(cls, loc, rot)
    STAGE.append((a, loc, rot))
    return a


def turn_vec(v, yaw):
    """v 를 원점 둘레로 Z 축 yaw 도만큼 돌림."""
    r = math.radians(yaw)
    return unreal.Vector(v.x * math.cos(r) - v.y * math.sin(r), v.x * math.sin(r) + v.y * math.cos(r), v.z)


def turn_stage(yaw):
    """인물을 +yaw 돌린 것과 같게 보이도록 조명·배경판을 -yaw 돌림.
    인물 액터를 돌리면 잭(LANCER) 등 일부 인물의 뒷머리가 회전 도중 안 그려지는 일이 있어(2026-12-08 4차) 인물은 그대로 둠."""
    for a, loc, rot in STAGE:
        if a is None:
            continue
        a.set_actor_location_and_rotation(turn_vec(loc, -yaw), unreal.MathLibrary.compose_rotators(rot, unreal.Rotator(0, 0, -yaw)), False, False)


# FPG_CAP_PAIR=1 (D-66): 목록의 인물을 모두 한 무대에 세워 함께 찍음 — 자리·방향은 FPG_CAP_PAIR_POS "x,y,yaw;x,y,yaw"
PAIR = os.environ.get("FPG_CAP_PAIR") == "1"
PAIR_POS = [tuple(float(t) for t in part.split(",")) for part in os.environ.get("FPG_CAP_PAIR_POS", "-36,0,6;36,0,-6").split(";") if part.strip()]
STAGE_KIND = os.environ.get("FPG_CAP_STAGE", "").strip().lower()   # hangar = 어두운 격납고 시안 무대 (D-65)
SHOTS_KIND = os.environ.get("FPG_CAP_SHOTS", "").strip().lower()   # hangar = 얼굴·정면·3/4·측면·후면 (1080p 이상)


def dark_mesh(mesh_path, loc, rot, scale, color, rough):
    a = spawn(unreal.StaticMeshActor, loc, rot)
    smc = a.static_mesh_component
    smc.set_static_mesh(unreal.load_asset(mesh_path))
    a.set_actor_scale3d(scale)
    base = unreal.load_asset("/Game/FPG/Materials/M_FPG_Surface")
    if base:
        mid = smc.create_dynamic_material_instance(0, base)
        mid.set_vector_parameter_value("Color", unreal.LinearColor(*color, 1.0))
        mid.set_scalar_parameter_value("Roughness", rough)
        mid.set_scalar_parameter_value("Specular", 0.35)
    return a


def rect(loc, rot, intensity, color, w=100.0, h=100.0, barn=0.0):
    a = spawn(unreal.RectLight, loc, rot)
    c = a.get_component_by_class(unreal.RectLightComponent)
    c.set_editor_property("intensity", intensity)
    c.set_editor_property("light_color", unreal.Color(r=color[0], g=color[1], b=color[2], a=255))
    c.set_editor_property("source_width", w)
    c.set_editor_property("source_height", h)
    c.set_editor_property("attenuation_radius", 3000.0)
    if barn:
        c.set_editor_property("barn_door_angle", barn)
        c.set_editor_property("barn_door_length", 40.0)
    return a


def look_rot(frm, to):
    return unreal.MathLibrary.find_look_at_rotation(frm, to)


def setup_hangar():
    """어두운 격납고 (사용자 시안 D-65): 차가운 청회색 분위기, 옆 키라이트, 뒤 양쪽 차가운 림라이트, 어두운 바닥·뒷벽, 옅은 안개.
    인물 정면 = 카메라 쪽(+Y). 턴테이블처럼 무대를 돌려 찍으므로 조명은 늘 카메라 기준으로 같음."""
    tgt = unreal.Vector(0, 0, 120)
    # 키: 인물 오른쪽 앞 옆 (카메라에서 보면 왼쪽), 약간 차가운 흰색
    kp = unreal.Vector(-230, 170, 210)
    rect(kp, look_rot(kp, unreal.Vector(0, 0, 135)), 60.0, (235, 238, 245), 90, 160, 70)
    # 림: 뒤 양쪽 높게, 차가운 청색
    for x in (-190, 190):
        rp = unreal.Vector(x, -230, 230)
        rect(rp, look_rot(rp, unreal.Vector(0, 0, 130)), 90.0, (175, 198, 240), 40, 200, 35)
    # 아주 약한 채움 (카메라 반대쪽 옆)
    fp = unreal.Vector(260, 220, 140)
    rect(fp, look_rot(fp, tgt), 6.0, (200, 205, 215), 200, 200)
    # 뒷벽을 위에서 쓸어내리는 차가운 빛 (배경 그라데이션)
    wp = unreal.Vector(0, -520, 520)
    rect(wp, look_rot(wp, unreal.Vector(0, -900, 120)), 14.0, (150, 170, 200), 600, 80)
    sky = spawn(unreal.SkyLight, unreal.Vector(0, 0, 400))
    sc = sky.get_component_by_class(unreal.SkyLightComponent)
    sc.set_editor_property("source_type", unreal.SkyLightSourceType.SLS_SPECIFIED_CUBEMAP)
    cube = unreal.load_asset("/Engine/MapTemplates/Sky/SunsetAmbientCubemap.SunsetAmbientCubemap")
    if cube:
        sc.set_editor_property("cubemap", cube)
    sc.set_editor_property("intensity", 0.08)
    sc.set_editor_property("light_color", unreal.Color(r=170, g=190, b=230, a=255))
    sc.recapture_sky()
    cube_m = "/Engine/BasicShapes/Cube.Cube"
    dark_mesh("/Engine/BasicShapes/Plane.Plane", unreal.Vector(0, 0, 0), unreal.Rotator(0, 0, 0), unreal.Vector(60, 60, 1), (0.012, 0.0125, 0.014), 0.8)
    dark_mesh(cube_m, unreal.Vector(0, -900, 400), unreal.Rotator(0, 0, 0), unreal.Vector(30, 0.2, 8), (0.03, 0.035, 0.045), 0.7)
    # 뒷벽 세로 기둥 (격납고 구조 느낌)
    for x in (-420, -140, 140, 420):
        dark_mesh(cube_m, unreal.Vector(x, -860, 400), unreal.Rotator(0, 0, 0), unreal.Vector(0.4, 0.4, 8), (0.012, 0.013, 0.016), 0.5)
    fog = spawn(unreal.ExponentialHeightFog, unreal.Vector(0, 0, 0))
    fc = fog.get_component_by_class(unreal.ExponentialHeightFogComponent)
    fc.set_editor_property("fog_density", 0.006)
    fc.set_editor_property("fog_inscattering_luminance", unreal.LinearColor(0.02, 0.03, 0.05, 1.0)) if hasattr(fc, "fog_inscattering_luminance") else None
    try:
        fc.set_editor_property("fog_inscattering_color", unreal.LinearColor(0.02, 0.03, 0.05, 1.0))
    except Exception as e:
        log(f"fog color {e}")


def setup_studio():
    """콘크리트 패널 벽 스튜디오 (D-66 v2 시안 turnaround): 회색 거푸집 콘크리트 판(이음 홈·폼타이 구멍), 짙은 회색 바닥,
    정면 위 큰 소프트 키, 양옆 약한 채움, 뒤 양쪽 차가운 림. 무대를 돌려 찍으므로 벽은 늘 인물 뒤."""
    import random
    rnd = random.Random(66)
    kp = unreal.Vector(-160, 260, 260)
    rect(kp, look_rot(kp, unreal.Vector(0, 0, 130)), 48.0, (246, 244, 240), 180, 180, 0)
    fp = unreal.Vector(220, 240, 150)
    rect(fp, look_rot(fp, unreal.Vector(0, 0, 110)), 20.0, (228, 232, 238), 200, 200)
    for x in (-170, 170):
        rp = unreal.Vector(x, -200, 230)
        rect(rp, look_rot(rp, unreal.Vector(0, 0, 135)), 40.0, (215, 225, 240), 40, 180, 40)
    wp = unreal.Vector(0, 250, 480)
    rect(wp, look_rot(wp, unreal.Vector(0, -420, 170)), 26.0, (240, 240, 238), 500, 200)   # 벽 위쪽 밝게, 아래로 어둡게 (3차: 시안 밝기로 30→55)
    sky = spawn(unreal.SkyLight, unreal.Vector(0, 0, 400))
    sc = sky.get_component_by_class(unreal.SkyLightComponent)
    sc.set_editor_property("source_type", unreal.SkyLightSourceType.SLS_SPECIFIED_CUBEMAP)
    cube = unreal.load_asset("/Engine/MapTemplates/Sky/SunsetAmbientCubemap.SunsetAmbientCubemap")
    if cube:
        sc.set_editor_property("cubemap", cube)
    sc.set_editor_property("intensity", 0.25)
    sc.set_editor_property("light_color", unreal.Color(r=205, g=210, b=220, a=255))
    sc.recapture_sky()
    cube_m = "/Engine/BasicShapes/Cube.Cube"
    dark_mesh("/Engine/BasicShapes/Plane.Plane", unreal.Vector(0, 0, 0), unreal.Rotator(0, 0, 0), unreal.Vector(40, 40, 1), (0.045, 0.046, 0.048), 0.6)
    # 벽: 150 x 120 cm 판, 판 사이 1.2 cm 홈(뒤 어두운 판이 비침), 판마다 밝기 조금씩 다르게, 판마다 폼타이 구멍 6개
    wy = -430.0
    dark_mesh(cube_m, unreal.Vector(0, wy - 8, 300), unreal.Rotator(0, 0, 0), unreal.Vector(16, 0.1, 7), (0.02, 0.02, 0.021), 0.9)
    PW, PH, G = 150.0, 120.0, 1.2
    for ix in range(-5, 5):
        for iz in range(0, 5):
            cx, cz = (ix + 0.5) * PW, iz * PH + PH / 2 - 10
            v = 0.2 + rnd.uniform(-0.02, 0.02)   # 3차: 시안의 밝은 회색 콘크리트 (0.16 은 거의 검정으로 찍힘)
            dark_mesh(cube_m, unreal.Vector(cx, wy, cz), unreal.Rotator(0, 0, 0),
                      unreal.Vector((PW - G) / 100, 0.06, (PH - G) / 100), (v, v * 1.005, v * 1.02), 0.85)
            for hx in (-0.36, 0.0, 0.36):
                for hz in (-0.3, 0.3):
                    dark_mesh("/Engine/BasicShapes/Cylinder.Cylinder", unreal.Vector(cx + hx * PW, wy + 3.2, cz + hz * PH),
                              unreal.Rotator(90, 0, 0), unreal.Vector(0.03, 0.03, 0.005), (v * 0.55, v * 0.56, v * 0.58), 0.9)
    # 바닥 걸레받이 (벽 아래 어두운 띠)
    dark_mesh(cube_m, unreal.Vector(0, wy + 4, 5), unreal.Rotator(0, 0, 0), unreal.Vector(16, 0.04, 0.1), (0.04, 0.04, 0.042), 0.7)


def setup_carrier():
    """항모 갑판 노을 (D-66 v2 carrier 시안): 낮은 해(뒤 오른쪽), 하늘 대기 + 구름, 짙은 갑판·흰/노란 선, 뒤에 게임 전투기 한 대, 바다."""
    sun = spawn(unreal.DirectionalLight, unreal.Vector(0, 0, 500), unreal.Rotator(0, -4, -60))
    dc = sun.get_component_by_class(unreal.DirectionalLightComponent)
    dc.set_editor_property("intensity", 6.0)
    dc.set_editor_property("light_color", unreal.Color(r=255, g=196, b=150, a=255))
    try:
        dc.set_editor_property("atmosphere_sun_light", True)
    except Exception as e:
        log(f"sun atm {e}")
    spawn(unreal.SkyAtmosphere, unreal.Vector(0, 0, 0))
    try:
        cl = spawn(unreal.VolumetricCloud, unreal.Vector(0, 0, 0))
        cm = unreal.load_asset("/Engine/EngineSky/VolumetricClouds/m_SimpleVolumetricCloud_Inst.m_SimpleVolumetricCloud_Inst")
        if cm:
            cl.get_component_by_class(unreal.VolumetricCloudComponent).set_editor_property("material", cm)
    except Exception as e:
        log(f"cloud {e}")
    sky = spawn(unreal.SkyLight, unreal.Vector(0, 0, 400))
    sc = sky.get_component_by_class(unreal.SkyLightComponent)
    sc.set_editor_property("real_time_capture", True)
    sc.set_editor_property("intensity", 1.6)
    fog = spawn(unreal.ExponentialHeightFog, unreal.Vector(0, 0, -200))
    fc = fog.get_component_by_class(unreal.ExponentialHeightFogComponent)
    fc.set_editor_property("fog_density", 0.012)
    # 얼굴 채움 (카메라 쪽 차가운 빛 — 노을 하늘 반사), 뒤 림은 해가 맡음
    fp = unreal.Vector(-120, 320, 190)
    rect(fp, look_rot(fp, unreal.Vector(0, 0, 150)), 18.0, (190, 205, 235), 220, 220)
    fp2 = unreal.Vector(200, 260, 170)
    rect(fp2, look_rot(fp2, unreal.Vector(0, 0, 140)), 8.0, (255, 215, 185), 200, 200)
    cube_m = "/Engine/BasicShapes/Cube.Cube"
    plane = "/Engine/BasicShapes/Plane.Plane"
    dark_mesh(plane, unreal.Vector(0, -3000, -1), unreal.Rotator(0, 0, 0), unreal.Vector(70, 80, 1), (0.03, 0.032, 0.035), 0.75)   # 갑판
    dark_mesh(plane, unreal.Vector(0, 0, -1800), unreal.Rotator(0, 0, 0), unreal.Vector(4000, 4000, 1), (0.01, 0.018, 0.03), 0.08)   # 바다
    for x, w, col in ((-180, 12, (0.6, 0.6, 0.58)), (430, 10, (0.6, 0.6, 0.58)), (900, 14, (0.55, 0.45, 0.12))):
        dark_mesh(plane, unreal.Vector(x, -3000, 0.3), unreal.Rotator(0, -12, 0), unreal.Vector(w / 100, 70, 1), col, 0.6)
    # 갑판 가장자리 (오른쪽 멀리)
    dark_mesh(cube_m, unreal.Vector(3500, -3000, -60), unreal.Rotator(0, 0, 0), unreal.Vector(0.5, 80, 1.2), (0.02, 0.02, 0.022), 0.6)
    ac = unreal.load_asset("/Game/FPG/Meshes/Aircraft/SM_FPG_AC_AIRCRAFT_FALCON.SM_FPG_AC_AIRCRAFT_FALCON")
    if ac:
        a = spawn(unreal.StaticMeshActor, unreal.Vector(780, -1500, 0), unreal.Rotator(0, 0, 200))
        a.static_mesh_component.set_static_mesh(ac)
        o, e = a.get_actor_bounds(False)
        a.set_actor_location(unreal.Vector(780, -1500, -(o.z - e.z) + 8.0), False, False)
        STAGE[-1] = (a, a.get_actor_location(), a.get_actor_rotation())
        log(f"aircraft bounds {o} {e}")


def setup_stage():
    # 빈 맵은 명령줄로 엽니다 (/Engine/Maps/Entry). 파이썬 new_level 은 이 흐름에서 에디터를 크래시시켰음
    if STAGE_KIND in ("hangar", "studio", "carrier"):
        {"hangar": setup_hangar, "studio": setup_studio, "carrier": setup_carrier}[STAGE_KIND]()
        return capture_actor()
    # 3점 조명 + 약한 하늘광, 어두운 회색 배경판
    key = spawn(unreal.RectLight, unreal.Vector(220, 160, 230), unreal.Rotator(0, -20, -145))
    kc = key.get_component_by_class(unreal.RectLightComponent)
    kc.set_editor_property("intensity", 60.0)
    kc.set_editor_property("source_width", 120.0)
    kc.set_editor_property("source_height", 120.0)
    kc.set_editor_property("attenuation_radius", 2000.0)
    fill = spawn(unreal.RectLight, unreal.Vector(-200, 220, 170), unreal.Rotator(0, -5, -55))
    fc = fill.get_component_by_class(unreal.RectLightComponent)
    fc.set_editor_property("intensity", 18.0)
    fc.set_editor_property("source_width", 150.0)
    fc.set_editor_property("source_height", 150.0)
    fc.set_editor_property("attenuation_radius", 2000.0)
    rim = spawn(unreal.RectLight, unreal.Vector(-60, -220, 240), unreal.Rotator(0, -25, 70))
    rc = rim.get_component_by_class(unreal.RectLightComponent)
    rc.set_editor_property("intensity", 35.0)
    rc.set_editor_property("attenuation_radius", 2000.0)
    sky = spawn(unreal.SkyLight, unreal.Vector(0, 0, 400))
    sc = sky.get_component_by_class(unreal.SkyLightComponent)
    sc.set_editor_property("source_type", unreal.SkyLightSourceType.SLS_SPECIFIED_CUBEMAP)
    cube = unreal.load_asset("/Engine/MapTemplates/Sky/SunsetAmbientCubemap.SunsetAmbientCubemap")
    if cube:
        sc.set_editor_property("cubemap", cube)
    sc.set_editor_property("intensity", 0.6)
    sc.recapture_sky()
    plane = unreal.load_asset("/Engine/BasicShapes/Plane.Plane")
    # 뒤 배경판은 뺌 — 옆으로 서 있어 인물 뒤에 세로 줄로 찍혔음 (2026-12-08 4차)
    floor = spawn(unreal.StaticMeshActor, unreal.Vector(0, 0, 0))
    floor.static_mesh_component.set_static_mesh(plane)
    floor.set_actor_scale3d(unreal.Vector(30, 30, 1))
    mat = unreal.load_asset("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")
    if mat:
        floor.static_mesh_component.set_material(0, mat)
    return capture_actor()


def capture_actor():
    cap = spawn(unreal.SceneCapture2D, unreal.Vector(0, 300, 160), unreal.Rotator(0, 0, -90))
    cc = cap.capture_component2d
    cc.set_editor_property("capture_every_frame", False)
    cc.set_editor_property("capture_on_movement", False)
    cc.set_editor_property("capture_source", unreal.SceneCaptureSource.SCS_FINAL_COLOR_LDR)
    pp = cc.get_editor_property("post_process_settings")
    pp.set_editor_property("override_auto_exposure_method", True)
    pp.set_editor_property("auto_exposure_method", unreal.AutoExposureMethod.AEM_MANUAL)
    pp.set_editor_property("override_auto_exposure_apply_physical_camera_exposure", True)
    pp.set_editor_property("auto_exposure_apply_physical_camera_exposure", False)
    pp.set_editor_property("override_auto_exposure_bias", True)
    pp.set_editor_property("auto_exposure_bias", EV)
    cc.set_editor_property("post_process_settings", pp)
    cc.set_editor_property("post_process_blend_weight", 1.0)
    unreal.SystemLibrary.execute_console_command(None, "r.Streaming.PoolSize 6000")
    unreal.SystemLibrary.execute_console_command(None, "r.Streaming.FullyLoadUsedTextures 1")
    return cap


def head_location(actor):
    for comp in actor.get_components_by_class(unreal.SkeletalMeshComponent):
        if comp.does_socket_exist("head"):
            return comp.get_socket_location("head")
    o, e = actor.get_actor_bounds(False)
    return unreal.Vector(o.x, o.y, o.z + e.z - 12)


def aim(cap, look_at, dist, fov, w, h, pitch=0.0, yaw=0.0):
    """카메라를 겨누고 매 프레임 캡처를 켬. 머리카락(헤어 스트랜드)은 캡처를 몇 프레임 돌려야
    리소스가 올라와 찍힘 — capture_scene() 한 번으로는 수염·머리가 빠짐 (Runner 의 shoot 상태에서 여러 번 호출)."""
    cc = cap.capture_component2d
    rt = unreal.RenderingLibrary.create_render_target2d(world(), w, h, unreal.TextureRenderTargetFormat.RTF_RGBA8_SRGB)
    cc.set_editor_property("texture_target", rt)
    cc.set_editor_property("fov_angle", fov)
    # pitch: 카메라를 대상 둘레로 위(+)·아래(-)로 옮겨 내려다보거나 올려다봄
    r = math.radians(pitch)
    off = turn_vec(unreal.Vector(0, dist * math.cos(r), dist * math.sin(r)), -yaw)
    loc = unreal.Vector(look_at.x + off.x, look_at.y + off.y, look_at.z + off.z)
    cap.set_actor_location_and_rotation(loc, unreal.Rotator(0, -pitch, -90 - yaw), False, False)
    return rt


def save(cap, rt, name, kind):
    cap.capture_component2d.capture_scene()
    fn = f"FPG_Pilot_{name}_{kind}{os.environ.get('FPG_CAP_TAG', '')}.png"
    unreal.RenderingLibrary.export_render_target(world(), rt, OUT, fn)
    log(f"saved {os.path.join(OUT, fn)}")


def kind_done(runner):
    """이 인물에서 이미 찍은 샷이 있나 — 회전 사진은 첫 장만 오래 기다리고 나머지는 짧게."""
    return getattr(runner, "done_shots", 0) > 0


class Runner:
    def __init__(self):
        self.items = targets()
        # 리깅한 캐릭터는 틱 콜백 안에서 편집을 열면 에디터가 죽음 (D-65, export_body_mesh.py 참고) → 첫 인물은 지금 엶
        for it in (self.items if PAIR else self.items[:1]):
            ch0 = unreal.load_asset(it[1])
            if ch0 is not None and not SUB.is_object_added_for_editing(ch0):
                log(f"pre-open edit {it[0]} {SUB.try_add_object_to_edit(ch0)}")
        self.kept = []
        self.i = 0
        self.state = "warmup"
        self.t = time.time()
        self.cap = None
        self.actor = None
        self.ch = None
        self.busy = False
        self.handle = unreal.register_slate_post_tick_callback(self.tick)

    def finish(self):
        unreal.unregister_slate_post_tick_callback(self.handle)
        log("all done")
        if os.environ.get("FPG_CAP_NOQUIT") != "1":
            unreal.SystemLibrary.quit_editor()

    def release(self):
        POSE_ACTORS.clear()
        for a in OUTFIT_ACTORS:
            EAS.destroy_actor(a)
        OUTFIT_ACTORS.clear()
        for a, ch in getattr(self, "kept", []):
            EAS.destroy_actor(a)
            if ch and SUB.is_object_added_for_editing(ch):
                SUB.remove_object_to_edit(ch)
        self.kept = []
        if self.actor:
            EAS.destroy_actor(self.actor)
        if self.ch and SUB.is_object_added_for_editing(self.ch):
            SUB.remove_object_to_edit(self.ch)
        self.actor = None
        self.ch = None

    def tick(self, dt):
        # 메타휴먼 편집 열기·스폰은 내부에서 슬레이트를 돌려 이 콜백이 다시 불림 → 재진입 막기
        if self.busy or self.state == "end":
            return
        self.busy = True
        try:
            self._tick()
        except Exception as e:
            import traceback
            unreal.log_error(f"FPG CAP: {e}\n{traceback.format_exc()}")
            self.release()
            self.i += 1
            self.state = "spawn"
        finally:
            self.busy = False

    def _tick(self):
        now = time.time()
        if self.state == "warmup":
            if self.cap is None:
                self.cap = setup_stage()
                log(f"stage ready, {len(self.items)} targets, warmup {WARMUP}s")
                self.t = now
            elif now - self.t > 20:   # 에디터 시작 직후 바로 편집을 열면 불안정 — 잠깐 쉼
                self.state = "spawn"
            return
        if self.state == "spawn":
            if self.i >= len(self.items):
                self.finish()
                self.state = "end"
                return
            name, path = self.items[self.i]
            self.ch = unreal.load_asset(path)
            if self.ch is None:
                raise RuntimeError(f"{name}: 에셋 없음 {path}")
            bp_path = f"{path.rsplit('/', 1)[0]}/Built/{name}/MHC_{name}/BP_MHC_{name}"
            if os.environ.get("FPG_CAP_USE_BP") == "1" and unreal.EditorAssetLibrary.does_asset_exist(bp_path):
                # 3차 r8: 다시 만든 뒤 편집 미리보기 액터가 단일 노드 자세·표정을 무시함(뼈가 휴식 자세 그대로)
                # → 빌드된 블루프린트(보통 액터)를 띄워 찍음
                cls = unreal.EditorAssetLibrary.load_blueprint_class(bp_path)
                self.actor = EAS.spawn_actor_from_class(cls, unreal.Vector(0, 0, 0), unreal.Rotator(0, 0, 0))
                log(f"빌드 블루프린트로 촬영 {bp_path}")
            else:
                if not SUB.is_object_added_for_editing(self.ch) and not SUB.try_add_object_to_edit(self.ch):
                    raise RuntimeError(f"{name}: 편집 열기 실패")
                self.actor = SUB.spawn_meta_human_actor(self.ch, True)
                # 머리카락·눈썹·의상은 미리보기 조립을 돌려야 액터에 붙음
                SUB.assemble_for_preview(character=self.ch)
            self.actor.set_actor_location(unreal.Vector(0, 0, 0), False, False)
            if PAIR and self.i < len(PAIR_POS):
                px, py, pyaw = PAIR_POS[self.i]
                self.actor.set_actor_location_and_rotation(unreal.Vector(px, py, 0), unreal.Rotator(0, 0, pyaw), False, False)
            # 전신을 멀리서 찍으면 얼굴 메시가 낮은 LOD 로 바뀌며 뒷머리가 안 그려지는 일이 있었음 (2026-12-08 4차) → LOD0 고정
            for comp in self.actor.get_components_by_class(unreal.SkinnedMeshComponent):
                try:
                    comp.set_forced_lod(1)   # 1 = LOD0
                except Exception as e:
                    log(f"forced lod 실패 {comp.get_name()}: {e}")
            log(f"spawned {name} ({self.actor.get_class().get_name()})")
            self.t = now
            self.state = "wait"
            return
        if self.state == "wait":
            need = WAIT + (WARMUP if self.i == 0 else 0)
            name, _ = self.items[self.i]
            if not getattr(self, "groomed", None) == name and now - self.t > min(20.0, need / 2):
                self.groomed = name   # 조립이 끝난 뒤 한 번만
                apply_custom_groom(self.actor, name)
                recolor_hair(self.actor, name)
            if now - self.t < need:
                return
            if (POSE or POSE_JSON) and getattr(self, "posed", None) != name:
                self.posed = name   # 조립이 끝난 뒤에 걸어야 안 풀림 — 걸고 뼈가 움직일 때까지 잠깐 더 기다림
                apply_pose(self.actor, name)
                self.t = now - need + 12.0
                return
            apply_outfit(self.actor, name)
            dump_bones(self.actor, name)
            if PAIR and self.i < len(self.items) - 1:   # 다음 인물도 세움 — 이 인물은 남겨 둠
                self.kept.append((self.actor, self.ch))
                self.actor, self.ch = None, None
                self.i += 1
                self.state = "spawn"
                return
            head = head_location(self.actor)
            log(f"{name} head at {head}")
            comps = self.actor.get_components_by_class(unreal.ActorComponent)
            log(f"{name} components: " + ", ".join(
                f"{c.get_name()}:{c.get_class().get_name()}"
                + (f"[{c.get_editor_property('groom_asset').get_name() if c.get_editor_property('groom_asset') else None}"
                   f" vis={c.is_visible()}]" if isinstance(c, unreal.GroomComponent) else "")
                for c in comps))
            self.shots = [(name, "face", unreal.Vector(head.x, head.y, head.z - 2), 95, 30, 1024, 1024)]
            if SHOTS_KIND == "studio":
                mid = unreal.Vector(head.x, head.y, (head.z + 8) / 2.0)
                fc = unreal.Vector(head.x, head.y, head.z - 2)
                self.shots = [(name, "studio_face", fc, 100, 22, 1600, 1600, 0.0, 2.0),
                              (name, "studio_face_q34", fc, 100, 22, 1600, 1600, 28.0, 2.0),
                              (name, "studio_front", mid, 345, 22, 1200, 2000, 0.0, 3.0),
                              (name, "studio_q34", mid, 345, 22, 1200, 2000, 30.0, 3.0),
                              (name, "studio_side_r", mid, 345, 22, 1200, 2000, -90.0, 3.0),
                              (name, "studio_side_l", mid, 345, 22, 1200, 2000, 90.0, 3.0),
                              (name, "studio_back", mid, 345, 22, 1200, 2000, 180.0, 3.0)]
            elif SHOTS_KIND == "portrait":   # D-72 v5 후보 비교: 가슴 위 상반신 정면·3/4 + 얼굴
                pc = unreal.Vector(head.x, head.y, head.z - 13)   # 1차: 머리가 위로 몰리고 셔츠가 많았음
                fc = unreal.Vector(head.x, head.y, head.z - 2)
                self.shots = [(name, "v5_front", pc, 150, 22, 1200, 1500, 0.0, 2.0),
                              (name, "v5_q34", pc, 150, 22, 1200, 1500, 30.0, 2.0),
                              (name, "v5_face", fc, 100, 22, 1200, 1200, 0.0, 2.0)]
            elif SHOTS_KIND == "heads":   # 머리 모양 비교용
                fc = unreal.Vector(head.x, head.y, head.z + 2)
                self.shots = [(name, "head_front", fc, 110, 22, 900, 900, 0.0, 2.0),
                              (name, "head_q34", fc, 110, 22, 900, 900, 40.0, 2.0),
                              (name, "head_side", fc, 110, 22, 900, 900, -90.0 if name == "LANCER" else 90.0, 2.0),
                              (name, "head_back", fc, 110, 22, 900, 900, 180.0, 2.0)]
            elif SHOTS_KIND == "pair":
                tag = "_".join(n for n, _ in self.items) if PAIR else name
                self.shots = [(tag, "carrier_wide", unreal.Vector(0, 0, 128), 470, 34, 2560, 1440, 0.0, -2.0),
                              (tag, "carrier_mid", unreal.Vector(0, 0, 140), 330, 34, 2560, 1440, 0.0, -4.0)]
            elif SHOTS_KIND == "hangar":
                # 1080p 이상: 전신 1200x2000 (가로 FOV 22도 → 세로 약 36도, 거리 330cm 면 2.1m 높이가 들어감)
                mid = unreal.Vector(head.x, head.y, (head.z + 8) / 2.0)
                self.shots = [(name, "hangar_face", unreal.Vector(head.x, head.y, head.z - 3), 105, 22, 1600, 1600, 0.0, 2.0),
                              (name, "hangar_face_q34", unreal.Vector(head.x, head.y, head.z - 3), 105, 22, 1600, 1600, 30.0, 2.0),
                              (name, "hangar_front", mid, 345, 22, 1200, 2000, 0.0, 3.0),
                              (name, "hangar_q34", mid, 345, 22, 1200, 2000, 35.0, 3.0),
                              (name, "hangar_side", mid, 345, 22, 1200, 2000, 90.0, 3.0),
                              (name, "hangar_back", mid, 345, 22, 1200, 2000, 180.0, 3.0)]
            elif TURN > 0:   # 전신을 돌려 가며 — 액터를 돌리고 카메라는 그대로 (2026-12-08 4차: 상반신 → 전신, 체형 확인용)
                mid = unreal.Vector(head.x, head.y, (head.z + 10) / 2.0)
                self.shots = [(name, f"turn_p{pi}_{k:02d}", mid, 290, 35, 960, 1200, 360.0 * k / TURN, pt)
                              for pi, pt in enumerate(PITCHES) for k in range(TURN)]
            elif not FACE_ONLY:
                self.shots.append((name, "body", unreal.Vector(head.x, head.y, (head.z + 10) / 2.0), 330, 35, 768, 1152))
            self.state = "shoot"
            self.rt = None
            return
        if self.state == "shoot":
            if self.rt is None:
                n, kind, at, dist, fov, w, h = self.shots[0][:7]
                pitch = yaw = 0.0
                if len(self.shots[0]) > 7:
                    yaw, pitch = self.shots[0][7], self.shots[0][8]
                turn_stage(yaw)
                for pa, pn in POSE_ACTORS:
                    reapply_pose(pa, pn)
                self.rt = aim(self.cap, at, dist, fov, w, h, pitch, yaw)
                self.t = now
                self.frames = 0
                return
            self.cap.capture_component2d.capture_scene()   # 몇 번 돌려 머리카락 리소스를 올림
            self.frames += 1
            first = not kind_done(self)
            if now - self.t < (SHOOT if first else min(SHOOT, 2.0)) or self.frames < (60 if first else 20):
                return
            n, kind = self.shots[0][:2]
            save(self.cap, self.rt, n, kind)
            self.done_shots = getattr(self, "done_shots", 0) + 1
            self.shots.pop(0)
            self.rt = None
            if self.shots:
                return
            self.release()
            self.done_shots = 0
            self.i += 1
            self.state = "spawn"


RUNNER = Runner()
