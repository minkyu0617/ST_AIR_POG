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
CUSTOM_GROOMS = {"HALO": "/Game/FPG/Characters/Scenario/Hair/HALO_hair"}
CUSTOM_HAIR_COLOR = {"HALO": (0.78, 0.38)}   # (멜라닌, 붉은기) — make_pilots_mh.py 의 hair_color 와 같은 값
HAIR_MAT = "/MetaHumanCharacter/Materials/MI_Hair"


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


def apply_outfit(actor):
    if not OUTFIT:
        return
    sm = unreal.load_asset(OUTFIT)
    if sm is None:
        log(f"의상 없음 {OUTFIT}")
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
    team = OUTFIT.split(".")[0].rsplit("_", 1)[-1]
    mdir = OUTFIT.rsplit("/", 1)[0] + "/Materials"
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
    log(f"의상 {OUTFIT} 입힘")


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


def setup_stage():
    # 빈 맵은 명령줄로 엽니다 (/Engine/Maps/Entry). 파이썬 new_level 은 이 흐름에서 에디터를 크래시시켰음
    if STAGE_KIND == "hangar":
        setup_hangar()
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
    fn = f"FPG_Pilot_{name}_{kind}.png"
    unreal.RenderingLibrary.export_render_target(world(), rt, OUT, fn)
    log(f"saved {os.path.join(OUT, fn)}")


def kind_done(runner):
    """이 인물에서 이미 찍은 샷이 있나 — 회전 사진은 첫 장만 오래 기다리고 나머지는 짧게."""
    return getattr(runner, "done_shots", 0) > 0


class Runner:
    def __init__(self):
        self.items = targets()
        # 리깅한 캐릭터는 틱 콜백 안에서 편집을 열면 에디터가 죽음 (D-65, export_body_mesh.py 참고) → 첫 인물은 지금 엶
        if self.items:
            ch0 = unreal.load_asset(self.items[0][1])
            if ch0 is not None and not SUB.is_object_added_for_editing(ch0):
                log(f"pre-open edit {SUB.try_add_object_to_edit(ch0)}")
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
            if not SUB.is_object_added_for_editing(self.ch) and not SUB.try_add_object_to_edit(self.ch):
                raise RuntimeError(f"{name}: 편집 열기 실패")
            self.actor = SUB.spawn_meta_human_actor(self.ch, True)
            # 머리카락·눈썹·의상은 미리보기 조립을 돌려야 액터에 붙음
            SUB.assemble_for_preview(character=self.ch)
            self.actor.set_actor_location(unreal.Vector(0, 0, 0), False, False)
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
            if now - self.t < need:
                return
            apply_outfit(self.actor)
            head = head_location(self.actor)
            log(f"{name} head at {head}")
            comps = self.actor.get_components_by_class(unreal.ActorComponent)
            log(f"{name} components: " + ", ".join(
                f"{c.get_name()}:{c.get_class().get_name()}"
                + (f"[{c.get_editor_property('groom_asset').get_name() if c.get_editor_property('groom_asset') else None}"
                   f" vis={c.is_visible()}]" if isinstance(c, unreal.GroomComponent) else "")
                for c in comps))
            self.shots = [(name, "face", unreal.Vector(head.x, head.y, head.z - 2), 95, 30, 1024, 1024)]
            if SHOTS_KIND == "hangar":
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
