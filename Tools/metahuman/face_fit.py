"""D-66 3차 — 얼굴을 시안 사진에 맞추기 위한 측정 (2026-12-11).
엔진 내장 얼굴 윤곽 추적기(track_face_landmarks_from_image)로 ① 시안 얼굴 사진 ② 인물 정면 직교 렌더의 윤곽 곡선을 뽑아
Saved/FPG_FaceFit.json 에 저장. FPG_FIT_APPLY=<json> 이면 그 파일의 기준점 이동(idx, dx, dz cm)을 먼저 적용하고 저장한 뒤 측정.
시안 사진은 실존 인물이 아님(사용자 2026-12-11). 입 주변은 시안이 웃는 얼굴이라 비교에서 뺌(분석 쪽).
사용: 에디터 -ExecCmds="py Tools/metahuman/face_fit.py"  환경 FPG_FIT_CH=/Game/.../MHC_LANCER, FPG_FIT_REF=Saved/ref_face.bgra (384²)"""
import json
import os
import time
import unreal

SUB = unreal.get_editor_subsystem(unreal.MetaHumanCharacterEditorSubsystem)
EAS = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
SAVED = unreal.Paths.project_saved_dir()
CH = os.environ.get("FPG_FIT_CH", "/Game/FPG/Characters/Scenario/MHC_LANCER.MHC_LANCER")
REF = os.environ.get("FPG_FIT_REF", os.path.join(SAVED, "ref_face.bgra"))
APPLY = os.environ.get("FPG_FIT_APPLY", "")
N = 384
ORTHO = float(os.environ.get("FPG_FIT_ORTHO", "34"))   # 직교 화면 폭(cm) — 머리 전체
CZ = float(os.environ.get("FPG_FIT_CZ", "170"))


def log(m):
    unreal.log(f"FPG FIT: {m}")


def world():
    return unreal.EditorLevelLibrary.get_editor_world()


def curves_to_json(res):
    out = {}
    if not res:
        return out
    for k, tp in res.items():
        try:
            pts = tp.get_editor_property("points")
        except Exception:
            pts = getattr(tp, "points", [])
        out[str(k)] = [[float(p.x), float(p.y)] for p in pts]
    return out


def track(colors):
    res = SUB.track_face_landmarks_from_image(colors, N, N)
    return curves_to_json(res)


class Runner:
    def __init__(self):
        self.state = "init"
        self.t = time.time()
        self.out = {"ortho": ORTHO, "cz": CZ, "n": N}
        self.h = unreal.register_slate_post_tick_callback(self.tick)

    def tick(self, dt):
        if getattr(self, "busy", False):   # 추적기 모델을 읽는 동안 슬레이트가 다시 틱을 부름 — 다시 들어가지 않게
            return
        self.busy = True
        try:
            self.step()
        except Exception as e:
            log(f"Error {e}")
            self.done()
        finally:
            self.busy = False

    def done(self):
        with open(os.path.join(SAVED, "FPG_FaceFit.json"), "w") as f:
            json.dump(self.out, f)
        log("wrote FPG_FaceFit.json")
        unreal.unregister_slate_post_tick_callback(self.h)
        unreal.SystemLibrary.quit_editor()

    def step(self):
        now = time.time()
        if self.state == "init":
            if now - self.t < 15:
                return
            raw = open(REF, "rb").read()
            cols = [unreal.Color(b=raw[i], g=raw[i + 1], r=raw[i + 2], a=255) for i in range(0, len(raw), 4)]
            self.out["ref"] = track(cols)
            log(f"ref curves {list(self.out['ref'].keys())}")
            self.ch = unreal.load_asset(CH)
            if not SUB.try_add_object_to_edit(self.ch):
                raise RuntimeError("edit open fail")
            if APPLY:
                mv = json.load(open(APPLY))
                idx = [int(m[0]) for m in mv]
                d = [unreal.Vector(float(m[1]), float(m[2]) if len(m) > 3 else 0.0, float(m[-1])) for m in mv]
                SUB.translate_face_landmarks(self.ch, idx, d)
                SUB.commit_face_state(self.ch)
                unreal.EditorAssetLibrary.save_loaded_asset(self.ch)
                log(f"applied {len(idx)} moves")
            self.out["landmarks"] = [[p.x, p.y, p.z] for p in SUB.get_face_landmarks(self.ch)]
            self.actor = SUB.spawn_meta_human_actor(self.ch, True)
            SUB.assemble_for_preview(character=self.ch)
            self.actor.set_actor_location(unreal.Vector(0, 0, 0), False, False)
            for comp in self.actor.get_components_by_class(unreal.SkinnedMeshComponent):
                try:
                    comp.set_forced_lod(1)
                except Exception:
                    pass
            # 머리카락 숨김(이마·관자놀이 윤곽을 가리지 않게)
            for c in self.actor.get_components_by_class(unreal.GroomComponent):
                if c.get_name() in ("Hair", "Fuzz"):
                    c.set_visibility(False, True)
            for loc, rot, inten in ((unreal.Vector(0, 300, 200), unreal.Rotator(0, -10, -90), 14.0),
                                    (unreal.Vector(150, 250, 170), unreal.Rotator(0, 0, -120), 5.0),
                                    (unreal.Vector(-150, 250, 170), unreal.Rotator(0, 0, -60), 5.0)):
                l = EAS.spawn_actor_from_class(unreal.RectLight, loc, rot)
                lc = l.get_component_by_class(unreal.RectLightComponent)
                lc.set_editor_property("intensity", inten)
                lc.set_editor_property("source_width", 150.0)
                lc.set_editor_property("source_height", 150.0)
            sky = EAS.spawn_actor_from_class(unreal.SkyLight, unreal.Vector(0, 0, 400))
            sky.get_component_by_class(unreal.SkyLightComponent).set_editor_property("intensity", 0.4)
            self.cap = EAS.spawn_actor_from_class(unreal.SceneCapture2D, unreal.Vector(0, 300, CZ), unreal.Rotator(0, 0, -90))
            cc = self.cap.capture_component2d
            cc.set_editor_property("projection_type", unreal.CameraProjectionMode.ORTHOGRAPHIC)
            cc.set_editor_property("ortho_width", ORTHO)
            cc.set_editor_property("capture_source", unreal.SceneCaptureSource.SCS_FINAL_COLOR_LDR)
            self.rt = unreal.RenderingLibrary.create_render_target2d(world(), N, N, unreal.TextureRenderTargetFormat.RTF_RGBA8_SRGB)
            cc.set_editor_property("texture_target", self.rt)
            self.state = "wait"
            self.t = now
            self.frames = 0
            return
        if self.state == "wait":
            self.cap.capture_component2d.capture_scene()
            self.frames += 1
            if now - self.t < 25 or self.frames < 60:
                return
            unreal.RenderingLibrary.export_render_target(world(), self.rt, SAVED, "FPG_FaceFit_render.png")
            cols = unreal.RenderingLibrary.read_render_target(world(), self.rt, False)
            log(f"read {len(cols)} px")
            cols = [unreal.Color(b=c.b, g=c.g, r=c.r, a=255) for c in cols]   # 캡처 알파가 0 이라 추적기가 얼굴을 못 찾았음
            self.out["render"] = track(cols)
            log(f"render curves {list(self.out['render'].keys())}")
            SUB.remove_object_to_edit(self.ch)
            self.done()


R = Runner()
