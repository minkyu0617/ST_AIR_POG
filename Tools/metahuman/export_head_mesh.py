"""
메타휴먼 인물의 머리(얼굴) 메시를 FBX 로 뽑기 — 블렌더에서 머리카락을 직접 기르는 데 쓸 두피 (2026-12-08, D-45 4차).
사용: 에디터에서 py Tools/metahuman/export_head_mesh.py
  환경 변수 FPG_MH_HEAD=/Game/FPG/Characters/Scenario/MHC_LANCER (기본), FPG_MH_QUIT=1 이면 끝나고 닫음
출력: Saved/HairWork/<이름>_head.fbx, <이름>_head.json (머리 소켓 위치·회전, 각 메시 이름)
편집 미리보기 액터를 원점에 세워 두고(촬영과 같은 자세) 뽑으므로 좌표는 그 액터 기준(cm, Z 위, 정면 +Y).
"""
import json
import os
import unreal

SUB = unreal.get_editor_subsystem(unreal.MetaHumanCharacterEditorSubsystem)
path = os.environ.get("FPG_MH_HEAD", "/Game/FPG/Characters/Scenario/MHC_LANCER")
name = path.rsplit("_", 1)[-1]
out_dir = os.path.join(unreal.Paths.project_saved_dir(), "HairWork")
os.makedirs(out_dir, exist_ok=True)
info = {"asset": path, "meshes": []}


def log(m):
    unreal.log(f"FPG HEAD: {m}")


class Runner:
    def __init__(self):
        self.t = 0.0
        self.state = "wait0"
        self.h = unreal.register_slate_post_tick_callback(self.tick)

    def tick(self, dt):
        try:
            self._tick(dt)
        except Exception as e:
            unreal.log_error(f"FPG HEAD: {e}")
            self.state = "end"
            self.finish()

    def finish(self):
        unreal.unregister_slate_post_tick_callback(self.h)
        with open(os.path.join(out_dir, f"{name}_head.json"), "w", encoding="utf-8") as f:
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
            # 에디터가 지난번에 열려 있던 에셋을 다시 열어 두었으면 이미 편집 중 — 그대로 씀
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
            # 처음 시도(LANCER)에서 스켈레탈 메시 컴포넌트가 하나도 안 잡혔음 — 무엇이 붙었는지 모두 남김
            info["all_comps"] = [f"{c.get_name()}:{c.get_class().get_name()}"
                                 for c in self.actor.get_components_by_class(unreal.ActorComponent)]
            log(f"comps {info['all_comps']}")
            for comp in self.actor.get_components_by_class(unreal.SkinnedMeshComponent):
                if not isinstance(comp, unreal.SkeletalMeshComponent):
                    continue
                mesh = comp.get_skeletal_mesh_asset()
                rec = {"comp": comp.get_name(), "mesh": mesh.get_name() if mesh else None,
                       "has_head": comp.does_socket_exist("head")}
                if comp.does_socket_exist("head"):
                    tr = comp.get_socket_transform("head")
                    rec["head_loc"] = [tr.translation.x, tr.translation.y, tr.translation.z]
                    r = tr.rotation.rotator()
                    rec["head_rot"] = [r.roll, r.pitch, r.yaw]
                ctr = comp.get_world_transform()
                rec["comp_loc"] = [ctr.translation.x, ctr.translation.y, ctr.translation.z]
                r = ctr.rotation.rotator()
                rec["comp_rot"] = [r.roll, r.pitch, r.yaw]
                if mesh and ("face" in comp.get_name().lower() or "face" in mesh.get_name().lower()):
                    fn = os.path.join(out_dir, f"{name}_head.fbx")
                    task = unreal.AssetExportTask()
                    task.object = mesh
                    task.filename = fn
                    task.automated = True
                    task.replace_identical = True
                    task.prompt = False
                    task.exporter = unreal.SkeletalMeshExporterFBX()
                    ok = unreal.Exporter.run_asset_export_task(task)
                    rec["fbx"] = fn if ok else f"export failed {[str(e) for e in task.errors]}"
                info["meshes"].append(rec)
                log(str(rec))
            self.state = "end"
            self.finish()


RUNNER = Runner()
