"""
메타휴먼 인물의 몸·얼굴 메시를 FBX 로 뽑기 — 블렌더에서 비행복·제복을 몸에 맞춰 만드는 바탕 (2026-12-08, D-52).
사용: Tools/metahuman/make_outfit.ps1 -Step Export  (또는 에디터에서 py Tools/metahuman/export_body_mesh.py)
  환경 변수 FPG_MH_BODY=/Game/FPG/Characters/Scenario/MHC_LANCER (기본), FPG_MH_QUIT=1 이면 끝나고 닫음
출력: Saved/OutfitWork/<이름>_body.fbx, <이름>_face.fbx, <이름>_body.json (소켓 위치, 컴포넌트 목록)
편집 미리보기 액터를 원점에 세워 두고(촬영과 같은 자세) 뽑으므로 좌표는 그 액터 기준(cm, Z 위, 정면 +Y).
export_head_mesh.py 와 같은 방식 — 몸 메시까지 뽑는 것만 다름.
"""
import json
import os
import unreal

SUB = unreal.get_editor_subsystem(unreal.MetaHumanCharacterEditorSubsystem)
path = os.environ.get("FPG_MH_BODY", "/Game/FPG/Characters/Scenario/MHC_LANCER")
name = path.rsplit("_", 1)[-1]
out_dir = os.path.join(unreal.Paths.project_saved_dir(), "OutfitWork")
os.makedirs(out_dir, exist_ok=True)
info = {"asset": path, "meshes": [], "sockets": {}}
SOCKETS = ["head", "neck_01", "spine_05", "spine_03", "pelvis", "clavicle_l", "clavicle_r",
           "upperarm_l", "upperarm_r", "lowerarm_l", "lowerarm_r", "hand_l", "hand_r",
           "thigh_l", "thigh_r", "calf_l", "calf_r", "foot_l", "foot_r", "ball_l", "ball_r"]


def log(m):
    unreal.log(f"FPG BODY: {m}")


def export(mesh, fn):
    task = unreal.AssetExportTask()
    task.object = mesh
    task.filename = fn
    task.automated = True
    task.replace_identical = True
    task.prompt = False
    task.exporter = unreal.SkeletalMeshExporterFBX()
    ok = unreal.Exporter.run_asset_export_task(task)
    return fn if ok else f"export failed {[str(e) for e in task.errors]}"


# 리깅(클라우드)을 마친 캐릭터는 편집을 열 때 DNA 를 Interchange 로 가져오는데, 슬레이트 틱 콜백 안에서 열면
# "Null assigned to TNotNull" 로 에디터가 죽었음 (2026-12-11 D-65) → 스크립트 시작(-ExecCmds) 때 바로 엶
PRE_CH = unreal.load_asset(path)
PRE_OK = PRE_CH is not None and (SUB.is_object_added_for_editing(PRE_CH) or SUB.try_add_object_to_edit(PRE_CH))
log(f"pre-open edit {PRE_OK}")


class Runner:
    def __init__(self):
        self.t = 0.0
        self.state = "wait0"
        self.h = unreal.register_slate_post_tick_callback(self.tick)

    def tick(self, dt):
        # 메타휴먼 조립(assemble_for_preview)이 안에서 슬레이트를 돌려 이 콜백이 다시 불림 → 재진입 막기
        # (막지 않으면 조립이 수백 번 겹쳐 불려 메모리가 바닥났음, 2026-12-11 D-65)
        if getattr(self, "busy", False):
            return
        self.busy = True
        try:
            self._tick(dt)
        except Exception as e:
            unreal.log_error(f"FPG BODY: {e}")
            self.state = "end"
            self.finish()
        finally:
            self.busy = False

    def finish(self):
        unreal.unregister_slate_post_tick_callback(self.h)
        with open(os.path.join(out_dir, f"{name}_body.json"), "w", encoding="utf-8") as f:
            json.dump(info, f, indent=1)
        log("done")
        if os.environ.get("FPG_MH_QUIT") == "1":
            unreal.SystemLibrary.quit_editor()

    def _tick(self, dt):
        self.t += dt
        if self.state == "wait0":
            if self.t < 30:
                return
            self.ch = unreal.load_asset(path)
            if not SUB.is_object_added_for_editing(self.ch) and not SUB.try_add_object_to_edit(self.ch):
                raise RuntimeError("편집 열기 실패")
            self.actor = SUB.spawn_meta_human_actor(self.ch, True)
            SUB.assemble_for_preview(character=self.ch)
            self.actor.set_actor_location(unreal.Vector(0, 0, 0), False, False)
            self.state = "wait1"
            self.t = 0.0
            return
        if self.state == "wait1":
            if self.t < 60:
                return
            info["all_comps"] = [f"{c.get_name()}:{c.get_class().get_name()}"
                                 for c in self.actor.get_components_by_class(unreal.ActorComponent)]
            for comp in self.actor.get_components_by_class(unreal.SkinnedMeshComponent):
                if not isinstance(comp, unreal.SkeletalMeshComponent):
                    continue
                mesh = comp.get_skeletal_mesh_asset()
                cname = comp.get_name()
                rec = {"comp": cname, "mesh": mesh.get_name() if mesh else None}
                if cname == "Body":
                    for s in SOCKETS:
                        if comp.does_socket_exist(s):
                            tr = comp.get_socket_transform(s)
                            info["sockets"][s] = [tr.translation.x, tr.translation.y, tr.translation.z]
                if mesh and cname in ("Body", "Face"):
                    rec["fbx"] = export(mesh, os.path.join(out_dir, f"{name}_{cname.lower()}.fbx"))
                info["meshes"].append(rec)
                log(str(rec))
            self.state = "end"
            self.finish()


RUNNER = Runner()
