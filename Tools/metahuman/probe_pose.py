import unreal, glob, os
EAS = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
fs = sorted([f for f in glob.glob("D:/FPG_wt_scnchars/Content/FPG/Characters/Scenario/Poses/A_FPG_Pose_LANCER_1*.uasset")], key=os.path.getmtime)
an = os.path.basename(fs[-1])[:-7]
seq = unreal.load_asset(f"/Game/FPG/Characters/Scenario/Poses/{an}")
def log(m): unreal.log(f"FPG PROBE: {m}")
log(f"seq {an} skel {seq.get_editor_property('skeleton').get_path_name()} len {seq.get_play_length()}")
for b in ("upperarm_r", "lowerarm_r", "hand_r"):
    try:
        t = unreal.AnimationLibrary.get_bone_pose_for_time(seq, b, 0.0, False)
        log(f"seq {b} {t.rotation} {t.translation}")
    except Exception as e:
        log(f"bonepose fail {e}")
cls = unreal.EditorAssetLibrary.load_blueprint_class("/Game/FPG/Characters/Scenario/Built/LANCER/MHC_LANCER/BP_MHC_LANCER")
a = EAS.spawn_actor_from_class(cls, unreal.Vector(0, 0, 0), unreal.Rotator(0, 0, 0))
body = [c for c in a.get_components_by_class(unreal.SkeletalMeshComponent) if c.get_name() == "Body"][0]
log(f"leader {body.get_editor_property('leader_pose_component')} mesh skel {body.get_skeletal_mesh_asset().get_editor_property('skeleton').get_path_name()}")
for b in ("upperarm_r", "lowerarm_r"):
    log(f"ref local {b} {body.get_skeletal_mesh_asset().get_editor_property('skeleton')} ")
state = {"n": 0}
def tick(dt):
    n = state["n"]; state["n"] += 1
    if n == 5:
        body.set_update_animation_in_editor(True)
        body.set_animation_mode(unreal.AnimationMode.ANIMATION_SINGLE_NODE)
        body.set_animation(seq); body.set_play_rate(0.0); body.play(False); body.set_position(0.0, False)
        log("A applied")
    if n == 40:
        log(f"A hand_r {body.get_socket_location('hand_r')}")
        body.play_animation(seq, True)
        log("B play_animation looping")
    if n == 80:
        log(f"B hand_r {body.get_socket_location('hand_r')}")
        body.override_animation_data(seq, True, True, 0.0, 1.0)
        log("C override_animation_data")
    if n == 120:
        log(f"C hand_r {body.get_socket_location('hand_r')}")
        unreal.unregister_slate_post_tick_callback(h)
        unreal.SystemLibrary.quit_editor()
h = unreal.register_slate_post_tick_callback(tick)
