"""조종사 헬멧·비행복 에셋 생성 (에디터 안에서 실행, D-34).

make_pilot_gear.ps1 이 에디터를 띄워 -ExecCmds 로 실행합니다. Blender 를 거치지 않고 언리얼 Geometry Script 로
메시를 만듭니다 — 메타휴먼 몸 스켈레톤·스킨 가중치를 그대로 물려받아야 옷이 몸을 정확히 따라가기 때문입니다.
(FBX 로 Blender 를 왕복하면 뼈 방향이 바뀌어 리더 포즈에서 옷이 틀어집니다.)

만드는 것
  1) 헬멧 3종 (스태틱 메시, 공용) — /Game/FPG/Characters/Pilots/Gear/Helmets/SM_FPG_Helmet_<STYLE>
       JET     : 셸 + 내린 바이저 + 산소마스크·호스
       OPEN    : 셸 + 올린 바이저 + 테두리
       CLASSIC : 가죽 비행모(귀덮개) + 이마 위 고글
     규약: 원점 = 머리 중심, +X 앞, +Z 위, 기준 머리(폭 15.5 cm · 길이 19.5 cm · 원점~정수리 11.5 cm)
     재질 슬롯 0 셸 · 1 바이저/렌즈 · 2 테두리/고무 · 3 강조색 (DT_PilotGear.Color1~3, 슬롯 3 = 조종사 개인 색)
  2) 비행복 2종 × 조종사 8명 (스켈레탈 메시) — /Game/FPG/Characters/Pilots/Gear/Suits/<CS>/SK_FPG_Suit_<CS>_<STYLE>
       COVERALL : 목 아래 전신 작업복 + 장갑 + 부츠
       TACTICAL : COVERALL + G-슈트(허리~무릎) + 가슴·어깨 하네스
     몸 메시(LOD0)를 복사해 부위별로 바깥쪽으로 부풀립니다. 재질 슬롯 0 원단 · 1 장갑/부츠 · 2 장구 · 3 패치
  3) 헬멧 맞춤값 — 조종사별 머리 형상을 재서 Config/DataTables/DT_Pilot.csv 의 HelmetFit 열을 채웁니다.

환경 변수: FPG_GEAR_ONLY (콜사인 쉼표 목록), FPG_GEAR_SKIP_HELMETS, FPG_GEAR_SKIP_SUITS, FPG_GEAR_QUIT

⚠️ Geometry Script 파이썬 이름은 엔진 버전마다 조금씩 다릅니다. 실패하면 로그의 "FPG GEAR" 줄과
   `dir(unreal.GeometryScript_...)` 로 실제 이름을 확인해 고치십시오 (UE 5.8 기준으로 작성).
"""
import csv
import io
import math
import os

import unreal

PILOTS = ["VEGA", "ANVIL", "KESTREL", "MISTRAL", "CIRCUIT", "BLAZE", "AURORA", "RAVEN"]
BUILT = "/Game/FPG/Characters/Pilots/Built"
GEAR = "/Game/FPG/Characters/Pilots/Gear"
REPO = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
PILOT_CSV = os.path.join(REPO, "Config", "DataTables", "DT_Pilot.csv")
BASE_MATERIAL = "/Game/FPG/Materials/M_FPG_Surface"

ONLY = [s for s in os.environ.get("FPG_GEAR_ONLY", "").split(",") if s]
EAL = unreal.EditorAssetLibrary
EAS = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)

GS = unreal  # Geometry Script 라이브러리는 unreal.GeometryScript_* 로 노출됩니다
Prim = unreal.GeometryScript_Primitives
Bool = unreal.GeometryScript_MeshBooleans
Edit = unreal.GeometryScript_MeshBasicEdits
Mat = unreal.GeometryScript_MeshMaterials
Norm = unreal.GeometryScript_Normals
UV = unreal.GeometryScript_UVs
Asset = unreal.GeometryScript_AssetUtils
NewAsset = unreal.GeometryScript_CreateNewAsset
Query = unreal.GeometryScript_MeshQueries

# ── 기준 머리 (헬멧 설계값, cm) ──
REF_HEAD_WIDTH = 15.5
REF_HEAD_LENGTH = 19.5
REF_ORIGIN_TO_TOP = 11.5

# ── 옷 부풀림 (cm) — 아트 값 ──
OFFSET = {"suit": 0.7, "glove": 0.3, "boot": 1.0, "gsuit": 1.5, "harness": 1.2}
MAT_ID = {"suit": 0, "glove": 1, "boot": 1, "gsuit": 2, "harness": 2, "patch": 3}


def log(msg):
    unreal.log("FPG GEAR: " + msg)


def xf(loc=(0, 0, 0), rot=(0, 0, 0), scale=(1, 1, 1)):
    return unreal.Transform(unreal.Vector(*loc), unreal.Rotator(*rot), unreal.Vector(*scale))


def new_mesh():
    return unreal.DynamicMesh()


def ellipsoid(mesh, center, radii, mat_id, steps=48):
    """반지름 1 구를 비등방 배율로 늘린 타원체 — 원점 기준 Transform 배율."""
    part = new_mesh()
    Prim.append_sphere_lat_long(part, unreal.GeometryScriptPrimitiveOptions(), xf(center, scale=radii), 1.0, steps, steps * 2)
    Mat.set_all_triangle_material_id(part, mat_id)
    return part


def box(center, size, rot=(0, 0, 0)):
    part = new_mesh()
    Prim.append_box(part, unreal.GeometryScriptPrimitiveOptions(), xf(center, rot), size[0], size[1], size[2], 0, 0, 0,
                    unreal.GeometryScriptPrimitiveOriginMode.CENTER)
    return part


def boolean(target, tool, op):
    Bool.apply_mesh_boolean(target, unreal.Transform(), tool, unreal.Transform(), op, unreal.GeometryScriptMeshBooleanOptions())


def subtract(target, tool):
    boolean(target, tool, unreal.GeometryScriptBooleanOperation.SUBTRACT)


def intersect(target, tool):
    boolean(target, tool, unreal.GeometryScriptBooleanOperation.INTERSECTION)


def append(target, part):
    Edit.append_mesh(target, part, unreal.Transform())


def shell(radii_out, radii_in, mat_id, center=(0, 0, 0)):
    """두께 있는 껍질 = 바깥 타원체 − 안쪽 타원체."""
    outer = ellipsoid(new_mesh(), center, radii_out, mat_id)
    inner = ellipsoid(new_mesh(), center, radii_in, mat_id)
    subtract(outer, inner)
    return outer


def finish_static(mesh, path):
    Norm.compute_split_normals(mesh, unreal.GeometryScriptSplitNormalsOptions(), unreal.GeometryScriptCalculateNormalsOptions())
    UV.set_mesh_uvs_from_box_projection(mesh, 0, unreal.Transform(), unreal.GeometryScriptMeshSelection(), 2)
    folder, name = path.rsplit("/", 1)
    if EAL.does_asset_exist(path):
        EAL.delete_asset(path)
    opts = unreal.GeometryScriptCreateNewStaticMeshAssetOptions()
    opts.set_editor_property("enable_recompute_normals", False)
    opts.set_editor_property("enable_recompute_tangents", True)
    sm, outcome = NewAsset.create_new_static_mesh_asset_from_mesh(mesh, path, opts)
    if sm:
        base = unreal.load_asset(BASE_MATERIAL)
        mats = [unreal.StaticMaterial(material_interface=base, material_slot_name=n) for n in ("Shell", "Visor", "Trim", "Accent")]
        sm.set_editor_property("static_materials", mats)
        EAL.save_loaded_asset(sm)
        log(f"헬멧 {name} 저장 ({Query.get_triangle_count(mesh)} tris)")
    else:
        log(f"헬멧 {name} 실패 {outcome}")
    return sm


# ─────────────────────────────────────────────────────────────
# 1) 헬멧
# ─────────────────────────────────────────────────────────────

def helmet_core(mesh):
    """셸(ID 0) — 정수리 위 1.5 cm, 옆 2.2 cm 여유. 아래·얼굴 쪽을 잘라 냄."""
    hw, hl = REF_HEAD_WIDTH / 2, REF_HEAD_LENGTH / 2
    s = shell((hl + 3.0, hw + 3.0, REF_ORIGIN_TO_TOP + 3.0), (hl + 1.6, hw + 1.6, REF_ORIGIN_TO_TOP + 1.6), 0)
    subtract(s, box((0, 0, -20), (60, 60, 26)))                 # 목 아래 (원점 −7 cm 아래 제거)
    subtract(s, box((14, 0, -5.5), (16, 15.5, 15)))             # 얼굴 창 (눈썹~턱)
    append(mesh, s)
    # 강조 줄무늬(ID 3) — 정수리 앞뒤로 지나는 띠
    stripe = shell((hl + 3.25, 2.2, REF_ORIGIN_TO_TOP + 3.25), (hl + 2.9, 1.9, REF_ORIGIN_TO_TOP + 2.9), 3)
    subtract(stripe, box((0, 0, -6), (60, 60, 26)))
    append(mesh, stripe)
    # 목 테두리(ID 2)
    rim = new_mesh()
    Prim.append_torus(rim, unreal.GeometryScriptPrimitiveOptions(), xf((0, 0, -6.6), scale=(1.0, (hw + 2.3) / (hl + 2.3), 1.0)),
                      unreal.GeometryScriptRevolveOptions(), hl + 2.3, 0.9, 48, 12)
    Mat.set_all_triangle_material_id(rim, 2)
    subtract(rim, box((15, 0, -6.6), (14, 16, 4)))
    append(mesh, rim)


def make_helmets():
    hw, hl = REF_HEAD_WIDTH / 2, REF_HEAD_LENGTH / 2
    # JET — 내린 바이저 + 산소마스크
    m = new_mesh()
    helmet_core(m)
    visor = shell((hl + 4.4, hw + 4.0, REF_ORIGIN_TO_TOP + 4.0), (hl + 3.9, hw + 3.5, REF_ORIGIN_TO_TOP + 3.5), 1)
    intersect(visor, box((14, 0, -1.5), (14, 17, 11)))
    append(m, visor)
    mask = ellipsoid(new_mesh(), (hl + 2.8, 0, -8.5), (4.2, 4.6, 5.2), 2)
    subtract(mask, ellipsoid(new_mesh(), (hl + 1.4, 0, -8.5), (3.6, 4.0, 4.6), 2))
    append(m, mask)
    hose = new_mesh()
    Prim.append_cylinder(hose, unreal.GeometryScriptPrimitiveOptions(), xf((hl + 4.5, 0, -12.5), rot=(0, -20, 0)), 1.1, 11, 12, 4, True,
                         unreal.GeometryScriptPrimitiveOriginMode.BASE)
    Mat.set_all_triangle_material_id(hose, 2)
    append(m, hose)
    finish_static(m, f"{GEAR}/Helmets/SM_FPG_Helmet_JET")

    # OPEN — 바이저 올림(정수리 앞), 마스크 없음
    m = new_mesh()
    helmet_core(m)
    visor = shell((hl + 4.4, hw + 4.0, REF_ORIGIN_TO_TOP + 4.0), (hl + 3.9, hw + 3.5, REF_ORIGIN_TO_TOP + 3.5), 1)
    intersect(visor, box((9, 0, 10.5), (16, 17, 7)))
    append(m, visor)
    finish_static(m, f"{GEAR}/Helmets/SM_FPG_Helmet_OPEN")

    # CLASSIC — 가죽 비행모(머리에 붙음) + 귀덮개 + 이마 고글
    m = new_mesh()
    cap = shell((hl + 1.2, hw + 1.2, REF_ORIGIN_TO_TOP + 1.0), (hl + 0.6, hw + 0.6, REF_ORIGIN_TO_TOP + 0.4), 0)
    subtract(cap, box((0, 0, -21), (60, 60, 26)))
    subtract(cap, box((13.5, 0, -4), (14, 13, 13)))
    append(m, cap)
    for side in (-1, 1):
        flap = ellipsoid(new_mesh(), (0.5, side * (hw + 1.1), -6.5), (3.6, 1.0, 5.0), 0)
        append(m, flap)
        lens = new_mesh()
        Prim.append_cylinder(lens, unreal.GeometryScriptPrimitiveOptions(), xf((hl - 1.0, side * 3.4, 6.0), rot=(0, -70, 0)), 2.3, 1.6, 20, 1, True,
                             unreal.GeometryScriptPrimitiveOriginMode.CENTER)
        Mat.set_all_triangle_material_id(lens, 1)
        append(m, lens)
    strap = shell((hl + 1.6, hw + 1.6, REF_ORIGIN_TO_TOP + 1.4), (hl + 1.15, hw + 1.15, REF_ORIGIN_TO_TOP + 0.95), 2)
    intersect(strap, box((0, 0, 6.0), (40, 40, 1.8), rot=(0, 18, 0)))
    append(m, strap)
    finish_static(m, f"{GEAR}/Helmets/SM_FPG_Helmet_CLASSIC")


# ─────────────────────────────────────────────────────────────
# 2) 조종사 몸 측정 · 비행복
# ─────────────────────────────────────────────────────────────

def find_asset(folder, cls, contains):
    reg = unreal.AssetRegistryHelpers.get_asset_registry()
    for a in reg.get_assets_by_path(folder, recursive=True):
        if str(a.asset_class_path.asset_name) == cls and contains in str(a.asset_name):
            return a.get_asset()
    return None


def spawn_pilot(cs):
    bp = unreal.load_asset(f"{BUILT}/{cs}/MHC_{cs}/BP_MHC_{cs}")
    if not bp:
        return None
    return EAS.spawn_actor_from_object(bp, unreal.Vector(0, 0, 0), unreal.Rotator(0, 0, 0))


def comp(actor, name):
    for c in actor.get_components_by_class(unreal.SkeletalMeshComponent):
        if c.get_name() == name:
            return c
    for c in actor.get_components_by_class(unreal.SkeletalMeshComponent):
        m = c.get_editor_property("skeletal_mesh_asset") if hasattr(c, "skeletal_mesh_asset") else c.skeletal_mesh
        if m and (name + "Mesh") in m.get_name():
            return c
    return None


def bone_cs(component, bone):
    """기준 자세에서 뼈의 컴포넌트 공간 위치 (에디터 액터는 애니메이션이 없으므로 소켓 위치 = 기준 자세)."""
    w = component.get_socket_location(bone)
    return component.get_world_transform().inverse_transform_location(w)


def vertex_positions(mesh):
    lst = Query.get_all_vertex_positions(mesh, False, False)
    return list(lst[0].list if isinstance(lst, tuple) else lst.list)


def measure_head(face_comp, body_comp):
    """얼굴 메시에서 정수리 쪽 점만 모아 머리 상자를 잽니다 → HelmetFit."""
    mesh = new_mesh()
    face_mesh = face_comp.get_editor_property("skeletal_mesh_asset")
    Asset.copy_mesh_from_skeletal_mesh(face_mesh, mesh, unreal.GeometryScriptCopyMeshFromAssetOptions(),
                                       unreal.GeometryScriptMeshReadLOD())
    head = bone_cs(body_comp, "head")
    pts = [p for p in vertex_positions(mesh) if p.z > head.z + 6.0]     # 눈썹 위 = 두개골
    if len(pts) < 50:
        return None
    xs, ys, zs = [p.x for p in pts], [p.y for p in pts], [p.z for p in pts]
    # 메타휴먼 메시 공간: +Y 앞, +X 옆 (캐릭터 왼쪽/오른쪽), +Z 위
    width = max(xs) - min(xs)
    length = max(ys) - min(ys)
    top = max(zs)
    scale = max(width / REF_HEAD_WIDTH, length / REF_HEAD_LENGTH)
    cx, cy = (max(xs) + min(xs)) / 2, (max(ys) + min(ys)) / 2
    oz = top - REF_ORIGIN_TO_TOP * scale
    return f"{cx:.1f};{cy:.1f};{oz:.1f};{scale:.3f};90"


def classify(p, b):
    """정점 하나를 부위로. b = 뼈 위치 사전 (컴포넌트 공간). None = 지움(목 위)."""
    if p.z > b["neck_01"].z + 3.0:
        return None
    for s in ("l", "r"):
        hand, fore = b[f"hand_{s}"], b[f"lowerarm_{s}"]
        d = (hand - fore)
        d = d / max(d.length(), 1e-3)
        if (p - hand).dot(d) > -2.5:
            return "glove"
        if p.z < b[f"calf_{s}"].z - 0.55 * (b[f"calf_{s}"].z - b[f"foot_{s}"].z) and abs(p.x - b[f"foot_{s}"].x) < 14:
            return "boot"
    return "suit"


def tactical_extra(p, b, part):
    if part != "suit":
        return part
    pelvis, knee_z = b["pelvis"], (b["calf_l"].z + b["calf_r"].z) / 2
    if knee_z + 4 < p.z < pelvis.z + 4:
        return "gsuit"
    chest = b["spine_04"]
    if abs(p.z - (chest.z - 4)) < 2.2:                         # 가슴 띠
        return "harness"
    for s, sign in (("l", 1), ("r", -1)):
        cl = b[f"clavicle_{s}"]
        if abs(p.x - (cl.x * 0.55)) < 2.0 and p.z > pelvis.z + 15:   # 어깨끈 (몸 앞뒤로 내려옴)
            return "harness"
    return part


def make_suits_for(cs, actor):
    body = comp(actor, "Body")
    body_mesh = body.get_editor_property("skeletal_mesh_asset")
    bones = {n: bone_cs(body, n) for n in ("pelvis", "spine_04", "neck_01", "head", "clavicle_l", "clavicle_r",
                                           "lowerarm_l", "lowerarm_r", "hand_l", "hand_r", "calf_l", "calf_r", "foot_l", "foot_r")}
    for style in ("COVERALL", "TACTICAL"):
        mesh = new_mesh()
        Asset.copy_mesh_from_skeletal_mesh(body_mesh, mesh, unreal.GeometryScriptCopyMeshFromAssetOptions(),
                                           unreal.GeometryScriptMeshReadLOD())
        Norm.recompute_normals(mesh, unreal.GeometryScriptCalculateNormalsOptions())
        pos = vertex_positions(mesh)
        normals = Norm.get_mesh_per_vertex_normals(mesh)  # 이름이 다르면 확인 (VectorList)
        nrm = list(normals[0].list if isinstance(normals, tuple) else normals.list)
        parts = []
        for p in pos:
            part = classify(p, bones)
            if style == "TACTICAL" and part:
                part = tactical_extra(p, bones, part)
            parts.append(part)
        moved = [p + n * OFFSET[part] if part else p for p, n, part in zip(pos, nrm, parts)]
        Query.set_all_vertex_positions(mesh, unreal.GeometryScriptVectorList(list=moved))  # 이름이 다르면 MeshBasicEdits 쪽 확인

        # 삼각형별 재질·삭제 — 세 정점 중 다수결
        delete, by_mat = [], {0: [], 1: [], 2: [], 3: []}
        for tid in range(Query.get_num_triangle_ids(mesh)):
            if not Query.is_valid_triangle_id(mesh, tid):
                continue
            tri = Query.get_triangle_indices(mesh, tid)
            tri = tri[0] if isinstance(tri, tuple) else tri
            a, b2, c = tri.x, tri.y, tri.z
            ps = [parts[a], parts[b2], parts[c]]
            if ps.count(None) >= 2:
                delete.append(tid)
                continue
            top = max(set(x for x in ps if x), key=ps.count)
            by_mat[MAT_ID[top]].append(tid)
        for mid, tids in by_mat.items():
            if tids:
                Mat.set_material_id_for_triangles(mesh, unreal.GeometryScriptIndexList(index_type=unreal.GeometryScriptIndexType.TRIANGLE, list=tids), mid)
        if delete:
            Edit.delete_triangles_from_mesh(mesh, unreal.GeometryScriptIndexList(index_type=unreal.GeometryScriptIndexType.TRIANGLE, list=delete))
        Norm.recompute_normals(mesh, unreal.GeometryScriptCalculateNormalsOptions())

        path = f"{GEAR}/Suits/{cs}/SK_FPG_Suit_{cs}_{style}"
        if EAL.does_asset_exist(path):
            EAL.delete_asset(path)
        opts = unreal.GeometryScriptCreateNewSkeletalMeshAssetOptions()
        sk, outcome = NewAsset.create_new_skeletal_mesh_asset_from_mesh(mesh, body_mesh.skeleton, path, opts)
        if not sk:
            log(f"옷 {cs} {style} 실패 {outcome}")
            continue
        base = unreal.load_asset(BASE_MATERIAL)
        sk.set_editor_property("materials", [unreal.SkeletalMaterial(material_interface=base, material_slot_name=n)
                                             for n in ("Fabric", "GlovesBoots", "Gear", "Patch")])
        EAL.save_loaded_asset(sk)
        log(f"옷 {cs} {style} 저장 — 정점 {len(pos)}, 지운 삼각형 {len(delete)}")


def write_fits(fits):
    if not fits:
        return
    with open(PILOT_CSV, encoding="utf-8") as f:
        rows = list(csv.DictReader(f))
        fields = list(rows[0].keys())
    for r in rows:
        if r["Callsign"] in fits:
            r["HelmetFit"] = fits[r["Callsign"]]
    buf = io.StringIO()
    w = csv.DictWriter(buf, fieldnames=fields, lineterminator="\n")
    w.writeheader()
    w.writerows(rows)
    with open(PILOT_CSV, "w", encoding="utf-8", newline="") as f:
        f.write(buf.getvalue())
    log(f"DT_Pilot.csv HelmetFit 갱신 {fits}")


def main():
    if not os.environ.get("FPG_GEAR_SKIP_HELMETS"):
        make_helmets()
    fits = {}
    for cs in PILOTS:
        if ONLY and cs not in ONLY:
            continue
        actor = spawn_pilot(cs)
        if not actor:
            log(f"{cs} 블루프린트 없음 — 건너뜀")
            continue
        try:
            face, body = comp(actor, "Face"), comp(actor, "Body")
            fit = measure_head(face, body) if face and body else None
            if fit:
                fits[cs] = fit
            if not os.environ.get("FPG_GEAR_SKIP_SUITS"):
                make_suits_for(cs, actor)
        finally:
            EAS.destroy_actor(actor)
    write_fits(fits)
    log("완료")


try:
    main()
except Exception as e:  # noqa: BLE001 — 로그로 남기고 에디터는 닫음
    import traceback
    log("오류 " + traceback.format_exc())
finally:
    if os.environ.get("FPG_GEAR_QUIT"):
        unreal.SystemLibrary.quit_editor()
