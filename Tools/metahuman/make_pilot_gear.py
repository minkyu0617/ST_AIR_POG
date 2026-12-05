"""조종사 헬멧·비행복 에셋 생성 (에디터 안에서 실행, D-34).

make_pilot_gear.ps1 이 에디터를 띄워 -ExecCmds 로 실행합니다. Blender 를 거치지 않고 언리얼 Geometry Script 로
메시를 만듭니다 — 메타휴먼 스켈레톤·스킨 가중치를 그대로 써야 옷이 몸을 정확히 따라가기 때문입니다.
(FBX 로 Blender 를 왕복하면 뼈 방향이 바뀌어 리더 포즈에서 옷이 틀어집니다.)

만드는 것
  1) 헬멧 3종 (스태틱 메시, 공용) — /Game/FPG/Characters/Pilots/Gear/Helmets/SM_FPG_Helmet_<STYLE>
       JET     : 셸 + 내린 바이저 + 산소마스크·호스
       OPEN    : 셸 + 올린 바이저
       CLASSIC : 가죽 비행모(귀덮개) + 이마 위 고글
     규약: 원점 = 머리 중심, +X 앞, +Z 위, 기준 머리(REF_HEAD_*)
     재질 슬롯 0 셸 · 1 바이저/렌즈 · 2 테두리/고무 · 3 강조색 (DT_PilotGear.Color1~3, 슬롯 3 = 조종사 개인 색)
  2) 비행복 2종 × 조종사 8명 (스켈레탈 메시) — /Game/FPG/Characters/Pilots/Gear/Suits/<CS>/SK_FPG_Suit_<CS>_<STYLE>
       COVERALL : 목 아래 전신 작업복 + 장갑 + 부츠
       TACTICAL : COVERALL + G-슈트(허리~무릎) + 가슴·어깨 하네스
     재질 슬롯 0 원단 · 1 장갑/부츠 · 2 장구 · 3 패치
  3) 헬멧 맞춤값 — 조종사별 머리 형상을 재서 Config/DataTables/DT_Pilot.csv 의 HelmetFit 열을 채웁니다.

비행복 만드는 법 (2026-12-05 실측 후 바꿈)
  빌드된 메타휴먼 몸 메시(MEDIUM 품질)는 기본 옷에 가려지는 몸통·위팔·허벅지 삼각형이 **지워져 있습니다**.
  그래서 몸 메시를 부풀리는 대신
    ① 플러그인의 전신 템플릿 몸(/MetaHumanCharacter/Body/IdentityTemplate/SKM_Body, 같은 뼈 342개)을
    ② 템플릿 기준 자세 → 조종사 기준 자세로 선형 블렌드 스키닝해 키·팔다리 길이를 맞추고
    ③ 조종사의 실제 겉면(드러난 피부 + 기본 옷 + 목)에 오프셋을 두고 감싸(shrink-wrap) 체형을 맞춘 뒤
    ④ 조종사 몸의 뼈(기준 자세)를 붙여 몸 스켈레톤을 공유하는 스켈레탈 메시로 저장합니다.
  스킨 가중치는 템플릿 것을 그대로 씁니다 (뼈 순서가 같음을 확인하고 씀).

환경 변수: FPG_GEAR_ONLY (콜사인 쉼표 목록), FPG_GEAR_SKIP_HELMETS, FPG_GEAR_SKIP_SUITS, FPG_GEAR_QUIT
"""
import csv
import io
import math
import os

import unreal

PILOTS = ["VEGA", "ANVIL", "KESTREL", "MISTRAL", "CIRCUIT", "BLAZE", "AURORA", "RAVEN"]
BUILT = "/Game/FPG/Characters/Pilots/Built"
GEAR = "/Game/FPG/Characters/Pilots/Gear"
TEMPLATE_BODY = "/MetaHumanCharacter/Body/IdentityTemplate/SKM_Body"
REPO = os.environ.get("FPG_REPO") or os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
PILOT_CSV = os.path.join(REPO, "Config", "DataTables", "DT_Pilot.csv")
BASE_MATERIAL = "/Game/FPG/Materials/M_FPG_Surface"

ONLY = [s for s in os.environ.get("FPG_GEAR_ONLY", "").split(",") if s]
EAL = unreal.EditorAssetLibrary
EAS = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)

Prim = unreal.GeometryScript_Primitives
Bool = unreal.GeometryScript_MeshBooleans
Edit = unreal.GeometryScript_MeshEdits
Mat = unreal.GeometryScript_Materials
Norm = unreal.GeometryScript_Normals
UV = unreal.GeometryScript_UVs
Asset = unreal.GeometryScript_AssetUtils
NewAsset = unreal.GeometryScript_NewAssetUtils
Query = unreal.GeometryScript_MeshQueries
Lst = unreal.GeometryScript_List
BW = unreal.GeometryScript_BoneWeights
Spatial = unreal.GeometryScript_MeshSpatial
Deform = unreal.GeometryScript_MeshDeformers
Sel = unreal.GeometryScript_MeshSelection
Xform = unreal.GeometryScript_MeshTransforms

# ── 기준 머리 (헬멧 설계값, cm) ── 머리 중심 원점 기준. 실측(VEGA 등)으로 맞춤.
REF_HEAD_WIDTH = 18.0      # 좌우 (귀 위 두개골 폭) — 조종사 8명 실측 17.5~21.4
REF_HEAD_LENGTH = 20.5     # 앞뒤 (이마~뒤통수) — 실측 17.6~24.2
REF_ORIGIN_TO_TOP = 11.5   # 원점 ~ 정수리
REF_ORIGIN_TO_BROW = 3.0   # 원점 ~ 눈썹 (얼굴 창 윗선 기준)

# ── 옷 겉면 오프셋 (조종사 겉면에서 cm) — 아트 값 ──
OFFSET = {"suit": 0.9, "glove": 0.25, "boot": 1.2, "gsuit": 1.8, "harness": 1.6}
MAT_ID = {"suit": 0, "glove": 1, "boot": 1, "gsuit": 2, "harness": 2, "patch": 3}


def log(msg):
    unreal.log("FPG GEAR: " + msg)


def V(x, y, z):
    return unreal.Vector(x, y, z)


def xf(loc=(0, 0, 0), rot=(0, 0, 0), scale=(1, 1, 1)):
    # unreal.Rotator(roll, pitch, yaw)
    return unreal.Transform(V(*loc), unreal.Rotator(rot[0], rot[1], rot[2]), V(*scale))


def new_mesh():
    return unreal.DynamicMesh()


def set_all_mat(mesh, mat_id):
    Mat.remap_material_i_ds(mesh, 0, mat_id) if mat_id else None
    return mesh


def vec_list(mesh):
    r = Query.get_all_vertex_positions(mesh, False)
    return list(Lst.convert_vector_list_to_array(r[1]))


def _index_list(ids, kind):
    out = Lst.convert_array_to_index_list(ids)
    out = out[1] if isinstance(out, tuple) else out
    out.set_editor_property("index_type", kind)
    return out


# ─────────────────────────────────────────────────────────────
# 1) 헬멧
# ─────────────────────────────────────────────────────────────

def ellipsoid(center, radii, mat_id, steps=40):
    part = new_mesh()
    Prim.append_sphere_lat_long(part, unreal.GeometryScriptPrimitiveOptions(), xf(center, scale=radii), 1.0, steps, steps * 2)
    return set_all_mat(part, mat_id)


def box(center, size, rot=(0, 0, 0), mat_id=0):
    part = new_mesh()
    Prim.append_box(part, unreal.GeometryScriptPrimitiveOptions(), xf(center, rot), size[0], size[1], size[2], 0, 0, 0,
                    unreal.GeometryScriptPrimitiveOriginMode.CENTER)
    return set_all_mat(part, mat_id)


def boolean(target, tool, op):
    opts = unreal.GeometryScriptMeshBooleanOptions()
    Bool.apply_mesh_boolean(target, unreal.Transform(), tool, unreal.Transform(), op, opts)


def subtract(target, tool):
    boolean(target, tool, unreal.GeometryScriptBooleanOperation.SUBTRACT)


def intersect(target, tool):
    boolean(target, tool, unreal.GeometryScriptBooleanOperation.INTERSECTION)


def append(target, part):
    Edit.append_mesh(target, part, unreal.Transform())


def shell(radii_out, radii_in, mat_id, center=(0, 0, 0), steps=48):
    """두께 있는 껍질 = 바깥 타원체 − 안쪽 타원체."""
    outer = ellipsoid(center, radii_out, mat_id, steps)
    inner = ellipsoid(center, radii_in, mat_id, steps)
    subtract(outer, inner)
    return outer


def finish_static(mesh, path):
    Norm.compute_split_normals(mesh, unreal.GeometryScriptSplitNormalsOptions(), unreal.GeometryScriptCalculateNormalsOptions())
    UV.set_mesh_u_vs_from_box_projection(mesh, 0, xf(scale=(30, 30, 30)), unreal.GeometryScriptMeshSelection(), 2)
    name = path.rsplit("/", 1)[1]
    if EAL.does_asset_exist(path):
        EAL.delete_asset(path)
    opts = unreal.GeometryScriptCreateNewStaticMeshAssetOptions()
    opts.set_editor_property("enable_recompute_normals", False)
    opts.set_editor_property("enable_recompute_tangents", True)
    opts.set_editor_property("enable_collision", False)
    sm, outcome = NewAsset.create_new_static_mesh_asset_from_mesh(mesh, path, opts)
    if sm:
        base = unreal.load_asset(BASE_MATERIAL)
        mats = [unreal.StaticMaterial(material_interface=base, material_slot_name=n) for n in ("Shell", "Visor", "Trim", "Accent")]
        sm.set_editor_property("static_materials", mats)
        EAL.save_loaded_asset(sm)
        log(f"헬멧 {name} 저장 ({Query.get_num_triangle_i_ds(mesh)} tris)")
    else:
        log(f"헬멧 {name} 실패 {outcome}")
    return sm


def ring_radius_at(radii, z):
    """타원체(radii) 의 높이 z 단면 반지름 (x, y)."""
    k = math.sqrt(max(0.0, 1.0 - (z / radii[2]) ** 2))
    return radii[0] * k, radii[1] * k


def face_opening(brow, mat_id=0):
    """얼굴 창 — 눈썹 위에서 턱까지 둥글게 파인 모양 (상자 대신 타원체로 깎아 모서리가 둥긂)."""
    hl = REF_HEAD_LENGTH / 2
    return ellipsoid((hl + 3.0, 0, brow - 10.5), (11.0, 7.6, 10.5), mat_id)


def helmet_core(mesh, brow, bottom=-9.5):
    """셸(ID 0) + 강조 띠(ID 3) + 목 테두리(ID 2). 원점 = 머리 중심."""
    hw, hl, ht = REF_HEAD_WIDTH / 2, REF_HEAD_LENGTH / 2, REF_ORIGIN_TO_TOP
    out_r = (hl + 3.0, hw + 3.6, ht + 2.8)
    s = shell(out_r, (hl + 1.7, hw + 2.3, ht + 1.5), 0)
    subtract(s, box((0, 0, bottom - 13), (60, 60, 26)))          # 아래 (귀까지 덮음)
    subtract(s, face_opening(brow))
    append(mesh, s)
    stripe = shell((hl + 3.15, 2.2, ht + 2.95), (hl + 2.85, 1.9, ht + 2.65), 3)
    subtract(stripe, box((0, 0, -1 - 13), (60, 60, 26)))
    subtract(stripe, box((hl + 4, 0, brow - 9), (18, 15.0, 18)))
    append(mesh, stripe)
    # 목 테두리: 셸 아래 끝 단면에 딱 맞는 고무 띠
    rx, ry = ring_radius_at(out_r, bottom + 0.4)
    rim = new_mesh()
    Prim.append_torus(rim, unreal.GeometryScriptPrimitiveOptions(), xf((0, 0, bottom + 0.4), scale=(1.0, ry / rx, 1.0)),
                      unreal.GeometryScriptRevolveOptions(), rx - 0.6, 0.75, 64, 10, unreal.GeometryScriptPrimitiveOriginMode.CENTER)
    set_all_mat(rim, 2)
    subtract(rim, face_opening(brow + 1.0))
    append(mesh, rim)
    return out_r


def make_helmets():
    hw, hl, ht = REF_HEAD_WIDTH / 2, REF_HEAD_LENGTH / 2, REF_ORIGIN_TO_TOP
    brow = REF_ORIGIN_TO_BROW + 1.0      # 얼굴 창 윗선 = 눈썹 약간 위

    def visor_shell(out_r, mat_id=1):
        return shell((out_r[0] + 0.9, out_r[1] + 0.7, out_r[2] + 0.7), (out_r[0] + 0.45, out_r[1] + 0.25, out_r[2] + 0.25), mat_id, steps=56)

    # JET — 내린 바이저(셸에 붙은 곡면) + 산소마스크 + 짧은 호스
    m = new_mesh()
    out_r = helmet_core(m, brow)
    visor = visor_shell(out_r)
    intersect(visor, ellipsoid((hl + 5.0, 0, brow - 4.2), (11.0, 10.6, 6.4), 1))
    append(m, visor)
    vtrim = visor_shell((out_r[0] + 0.15, out_r[1] + 0.15, out_r[2] + 0.15), 2)
    intersect(vtrim, ellipsoid((hl + 5.0, 0, brow - 4.2), (11.4, 11.0, 6.9), 2))
    subtract(vtrim, ellipsoid((hl + 5.0, 0, brow - 4.2), (10.6, 10.2, 6.0), 2))
    append(m, vtrim)
    mask = ellipsoid((hl - 1.2, 0, -7.6), (4.8, 4.2, 4.6), 2)
    subtract(mask, ellipsoid((hl - 2.4, 0, -7.6), (4.3, 3.7, 4.1), 2))
    subtract(mask, box((hl - 8.5, 0, -7.6), (12, 20, 20)))
    append(m, mask)
    valve = new_mesh()
    Prim.append_cylinder(valve, unreal.GeometryScriptPrimitiveOptions(), xf((hl + 2.9, 0, -8.6), rot=(0, 90, 0)), 1.5, 1.2, 20, 1, True,
                         unreal.GeometryScriptPrimitiveOriginMode.CENTER)
    set_all_mat(valve, 3)
    append(m, valve)
    hose = new_mesh()
    Prim.append_cylinder(hose, unreal.GeometryScriptPrimitiveOptions(), xf((hl + 1.6, 0, -11.0), rot=(0, 155, 0)), 1.3, 7.0, 16, 6, True,
                         unreal.GeometryScriptPrimitiveOriginMode.BASE)
    set_all_mat(hose, 2)
    append(m, hose)
    finish_static(m, f"{GEAR}/Helmets/SM_FPG_Helmet_JET")

    # OPEN — 바이저를 이마 위로 올림
    m = new_mesh()
    out_r = helmet_core(m, brow)
    visor = visor_shell(out_r)
    intersect(visor, ellipsoid((hl - 0.5, 0, ht + 1.0), (9.0, 10.6, 5.2), 1))
    subtract(visor, box((0, 0, -20), (60, 60, 2 * (brow + 3.0) + 40)))   # 이마 위만
    append(m, visor)
    finish_static(m, f"{GEAR}/Helmets/SM_FPG_Helmet_OPEN")

    # CLASSIC — 가죽 비행모(머리에 붙음) + 귀덮개 + 턱끈 + 이마 고글
    m = new_mesh()
    cap = shell((hl + 1.1, hw + 1.1, ht + 0.9), (hl + 0.3, hw + 0.3, ht + 0.2), 0)
    subtract(cap, box((0, 0, -9.0 - 13), (60, 60, 26)))
    subtract(cap, face_opening(brow))
    append(m, cap)
    for side in (-1, 1):
        cap_y = ring_radius_at((hl + 1.1, hw + 1.1, ht + 0.9), -5.5)[1]
        flap = ellipsoid((0.5, side * (cap_y - 0.2), -5.5), (4.2, 1.5, 5.4), 0)
        append(m, flap)
        strap = new_mesh()
        Prim.append_cylinder(strap, unreal.GeometryScriptPrimitiveOptions(), xf((1.5, side * (hw + 0.6), -10.0), rot=(side * 8, 0, 0)), 0.45, 4.0, 10, 1, True,
                             unreal.GeometryScriptPrimitiveOriginMode.BASE)
        set_all_mat(strap, 2)
        append(m, strap)
        lens = new_mesh()
        Prim.append_cylinder(lens, unreal.GeometryScriptPrimitiveOptions(), xf((hl - 2.2, side * 3.3, brow + 3.6), rot=(0, -70, 0)), 2.2, 1.3, 24, 1, True,
                             unreal.GeometryScriptPrimitiveOriginMode.CENTER)
        set_all_mat(lens, 1)
        append(m, lens)
        ring = new_mesh()
        Prim.append_torus(ring, unreal.GeometryScriptPrimitiveOptions(), xf((hl - 1.7, side * 3.3, brow + 3.8), rot=(0, -70, 0)),
                          unreal.GeometryScriptRevolveOptions(), 2.3, 0.42, 24, 8, unreal.GeometryScriptPrimitiveOriginMode.CENTER)
        set_all_mat(ring, 3)
        append(m, ring)
    band = shell((hl + 1.5, hw + 1.5, ht + 1.3), (hl + 1.0, hw + 1.0, ht + 0.8), 2)
    intersect(band, box((0, 0, brow + 3.4), (40, 40, 1.6), rot=(0, 14, 0)))
    append(m, band)
    finish_static(m, f"{GEAR}/Helmets/SM_FPG_Helmet_CLASSIC")

# ─────────────────────────────────────────────────────────────
# 2) 조종사 메시 · 측정
# ─────────────────────────────────────────────────────────────

def pilot_paths(cs):
    root = f"{BUILT}/{cs}/MHC_{cs}"
    return (f"{root}/Body/SKM_MHC_{cs}_BodyMesh", f"{root}/Face/SKM_MHC_{cs}_FaceMesh", f"{root}/Clothing/MHC_{cs}_Outfits")


def copy_skel(sk):
    m = new_mesh()
    Asset.copy_mesh_from_skeletal_mesh(sk, m, unreal.GeometryScriptCopyMeshFromAssetOptions(), unreal.GeometryScriptMeshReadLOD())
    return m


def bones_of(mesh):
    r = BW.get_all_bones_info(mesh)
    infos = r[1] if isinstance(r, tuple) else r
    return [str(i.name) for i in infos], [i.world_transform for i in infos]


def bone_pos(names, xfs, n):
    return xfs[names.index(n)].translation


def measure_head(face_mesh, names, xfs):
    """얼굴 메시(피부)에서 머리 형상을 잽니다 → (중심 x, 중심 y, 원점 z, 배율, 눈썹 z).
    메타휴먼 메시 공간: +Y 앞, +X 캐릭터 왼쪽, +Z 위."""
    head = bone_pos(names, xfs, "head")
    pts = vec_list(face_mesh)
    top = max(p.z for p in pts)
    skull = [p for p in pts if p.z > top - 5.5]                     # 정수리에서 5.5 cm 아래까지 = 두개골 윗부분
    band = [p for p in pts if head.z + 4.0 < p.z < top - 3.0]       # 귀 위 둘레
    width = max(p.x for p in band) - min(p.x for p in band)
    length = max(p.y for p in band) - min(p.y for p in band)
    cx = (max(p.x for p in skull) + min(p.x for p in skull)) / 2
    cy = (max(p.y for p in band) + min(p.y for p in band)) / 2
    return {"width": width, "length": length, "top": top, "cx": cx, "cy": cy}


def helmet_fit(m):
    scale = max(m["width"] / REF_HEAD_WIDTH, m["length"] / REF_HEAD_LENGTH, 0.85)
    oz = m["top"] - REF_ORIGIN_TO_TOP * scale
    return f"{m['cx'] + 0.0:.2f};{m['cy'] + 0.0:.2f};{oz:.2f};{scale:.3f};90".replace("-0.00", "0.00")


# ─────────────────────────────────────────────────────────────
# 3) 비행복
# ─────────────────────────────────────────────────────────────

def repose_template(tmpl, t_xfs, c_xfs):
    """템플릿 기준 자세 → 조종사 기준 자세 (선형 블렌드 스키닝)."""
    pos = vec_list(tmpl)
    out = []
    for vid, p in enumerate(pos):
        r = BW.get_vertex_bone_weights(tmpl, vid)
        ws = r[1]
        acc = V(0, 0, 0)
        tot = 0.0
        for w in ws:
            if w.weight <= 0:
                continue
            q = c_xfs[w.bone_index].transform_location(t_xfs[w.bone_index].inverse_transform_location(p))
            acc = acc + q * w.weight
            tot += w.weight
        out.append(acc * (1.0 / tot) if tot > 0 else p)
    Edit.set_all_mesh_vertex_positions(tmpl, Lst.convert_array_to_vector_list(out))
    return out


def hand_t(p, b, s):
    """손목(hand 뼈)에서 아래팔 방향으로 잰 거리 — 0 = 손목, +면 손 쪽, −면 팔꿈치 쪽 (cm)."""
    hand, fore = b[f"hand_{s}"], b[f"lowerarm_{s}"]
    d = hand - fore
    d = d * (1.0 / max(d.length(), 1e-3))
    return (p - hand).dot(d)


def side_of(p):
    return "l" if p.x > 0 else "r"


GLOVE_CUFF = 7.0      # 장갑 목이 아래팔을 덮는 길이 (cm)
BOOT_TOP = 16.0       # 부츠 목 높이 (발목 뼈 위 cm)
TROUSER_END = 5.0     # 바짓단 (발목 뼈 위 cm) — 그 아래 템플릿 다리는 지우고 부츠가 덮음


def classify(p, b, collar_z):
    """템플릿 정점 하나를 부위로. None = 지움 (목 위 · 손 · 발 — 손·발은 조종사 자기 피부로 만든 장갑·부츠가 대신함)."""
    if p.z > collar_z:
        return None
    s = side_of(p)
    if abs(p.x) > abs(b[f"hand_{s}"].x) * 0.5 and hand_t(p, b, s) > -1.0:
        return None
    if p.z < b[f"foot_{s}"].z + TROUSER_END:
        return None
    return "suit"


def make_gloves(body, b):
    """조종사 몸 메시의 손(드러난 피부)을 복사해 바깥으로 띄움 — 손가락은 얇게, 손목 위 GLOVE_CUFF 는 소매를 덮게 두껍게."""
    g = new_mesh()
    append(g, body)
    pos = vec_list(g)
    kill = []
    for tid in _triangle_ids(g):
        t = Query.get_triangle_indices(g, tid)[0]
        ps = (pos[t.x], pos[t.y], pos[t.z])
        if not all(abs(p.x) > abs(b[f"hand_{side_of(p)}"].x) * 0.5 and hand_t(p, b, side_of(p)) > -GLOVE_CUFF for p in ps):
            kill.append(tid)
    Edit.delete_triangles_from_mesh(g, _index_list(kill, unreal.GeometryScriptIndexType.TRIANGLE))
    nrm = vertex_normals(g)
    out = []
    for p, n in zip(pos, nrm):
        t = hand_t(p, b, side_of(p))
        off = OFFSET["glove"] if t > 0 else OFFSET["glove"] + (-t / GLOVE_CUFF) * 1.3
        out.append(p + n * off)
    Edit.set_all_mesh_vertex_positions(g, Lst.convert_array_to_vector_list(out))
    Mat.remap_material_i_ds(g, 0, MAT_ID["glove"])
    return g


def make_boots(body, skin, b):
    """발(드러난 피부) 볼록 껍질 → 고르게 다시 깎고 다듬어 둥근 부츠 → 피부 바깥으로 띄움 → 몸에서 가중치 옮김."""
    pts = vec_list(body)
    boots = new_mesh()
    for s in ("l", "r"):
        ankle = b[f"foot_{s}"]
        f = new_mesh()
        append(f, body)
        kill = []
        for tid in _triangle_ids(f):
            t = Query.get_triangle_indices(f, tid)[0]
            if not all(pts[v].z < ankle.z + BOOT_TOP and pts[v].x * ankle.x > 0 for v in (t.x, t.y, t.z)):
                kill.append(tid)
        Edit.delete_triangles_from_mesh(f, _index_list(kill, unreal.GeometryScriptIndexType.TRIANGLE))
        unreal.GeometryScript_MeshRepair.remove_unused_vertices(f)
        hull = new_mesh()
        unreal.GeometryScript_Containment.compute_mesh_convex_hull(f, hull, unreal.GeometryScriptMeshSelection(), unreal.GeometryScriptConvexHullOptions())
        ro = unreal.GeometryScriptRemeshOptions()
        ro.set_editor_property("reproject_to_input_mesh", False)
        uo = unreal.GeometryScriptUniformRemeshOptions()
        uo.set_editor_property("target_type", unreal.GeometryScriptUniformRemeshTargetType.TARGET_EDGE_LENGTH)
        uo.set_editor_property("target_edge_length", 1.0)
        unreal.GeometryScript_Remeshing.apply_uniform_remesh(hull, ro, uo)
        sm = unreal.GeometryScriptIterativeMeshSmoothingOptions()
        sm.set_editor_property("num_iterations", 12)
        sm.set_editor_property("alpha", 0.3)
        Deform.apply_iterative_smoothing_to_mesh(hull, unreal.GeometryScriptMeshSelection(), sm)
        hp, hn = vec_list(hull), vertex_normals(hull)
        Edit.set_all_mesh_vertex_positions(hull, Lst.convert_array_to_vector_list([p + n * 0.8 for p, n in zip(hp, hn)]))
        append(boots, hull)
    # 다듬기로 줄어든 곳만 피부 밖으로
    shrink_wrap(boots, skin, [OFFSET["boot"]] * Query.get_vertex_count(boots), push_only=True, max_dist=6.0)
    unreal.GeometryScript_Materials.enable_material_i_ds(boots)
    Mat.set_material_id_on_triangles(boots, _index_list(_triangle_ids(boots), unreal.GeometryScriptIndexType.TRIANGLE), MAT_ID["boot"])
    BW.copy_bones_from_mesh(body, boots)
    BW.transfer_bone_weights_from_mesh(body, boots, unreal.GeometryScriptTransferBoneWeightsOptions())
    return boots

def tactical_extra(p, b, part):
    if part != "suit":
        return part
    pelvis = b["pelvis"]
    knee_z = (b["calf_l"].z + b["calf_r"].z) / 2
    thigh_x = abs(b["thigh_l"].x)
    if knee_z + 3 < p.z < pelvis.z + 6 and (p.z < pelvis.z - 6 or abs(p.x) < thigh_x * 2.2 + 6):
        if abs(p.x) < 30:
            return "gsuit"
    chest = b["spine_04"]
    if abs(p.z - (chest.z - 3)) < 2.4 and abs(p.x) < 22:                  # 가슴 띠
        return "harness"
    for s in ("l", "r"):
        cl = b[f"clavicle_{s}"]
        if abs(p.x - cl.x * 0.45 - (6.5 if cl.x > 0 else -6.5)) < 2.0 and pelvis.z + 12 < p.z < cl.z + 6:   # 어깨끈
            return "harness"
    return part


def build_wrap_target(body, face, outfit, collar_z):
    """조종사 겉면 = 드러난 피부 + 기본 옷 + 목(얼굴 메시의 목 부분)."""
    s = new_mesh()
    append(s, body)
    append(s, outfit)
    f = new_mesh()
    append(f, face)
    pts = vec_list(f)
    kill = []
    for tid in _triangle_ids(f):
        tri = Query.get_triangle_indices(f, tid)[0]
        z = (pts[tri.x].z + pts[tri.y].z + pts[tri.z].z) / 3
        if z > collar_z + 3.0:
            kill.append(tid)
    if kill:
        Edit.delete_triangles_from_mesh(f, _index_list(kill, unreal.GeometryScriptIndexType.TRIANGLE))
    append(s, f)
    return s


def _triangle_ids(mesh):
    r = Query.get_all_triangle_i_ds(mesh)
    il = r[1] if isinstance(r, tuple) else r
    return list(Lst.convert_index_list_to_array(il))


def vertex_normals(mesh):
    Norm.recompute_normals(mesh, unreal.GeometryScriptCalculateNormalsOptions())
    r = Norm.get_mesh_per_vertex_normals(mesh, True)
    return list(Lst.convert_vector_list_to_array(r[1]))


def shrink_wrap(mesh, target, offsets, pull_limit=5.0, push_only=False, max_dist=None):
    """정점마다 겉면의 가장 가까운 점을 찾아 겉면 + offset 위치로 (안쪽이면 밀고, 가까운 바깥이면 당김)."""
    bvh = Spatial.build_bvh_for_mesh(target)[1]
    opts = unreal.GeometryScriptSpatialQueryOptions()
    pos = vec_list(mesh)
    nrm = vertex_normals(mesh)
    out = []
    moved = 0
    for vid, (p, n) in enumerate(zip(pos, nrm)):
        off = offsets[vid]
        if off is None:
            out.append(p)
            continue
        hit = Spatial.find_nearest_point_on_mesh(target, bvh, p, opts)[1]
        if not hit.valid or (max_dist is not None and (p - hit.position).length() > max_dist):
            out.append(p)
            continue
        fn = Query.get_triangle_face_normal(target, hit.triangle_id)[0]
        if fn.dot(n) < 0.25:
            # 반대쪽을 보는 면(바지 가랑이 안쪽·소매 안감 등) — 따라가지 않음
            out.append(p)
            continue
        d = (p - hit.position).dot(fn)
        if d < off or (not push_only and d - off < pull_limit and (p - hit.position).length() < pull_limit + off):
            q = hit.position + fn * off
            # 법선 방향으로만 옮겨 미끄러짐을 줄임
            out.append(p + n * (q - p).dot(n) if (q - p).dot(n) * (1 if d < off else -1) > 0 else q)
            moved += 1
        else:
            out.append(p)
    Edit.set_all_mesh_vertex_positions(mesh, Lst.convert_array_to_vector_list(out))
    return moved


def smooth(mesh, vids, iterations, alpha):
    if not vids:
        return
    sel = Sel.convert_index_array_to_mesh_selection(mesh, vids, unreal.GeometryScriptMeshSelectionType.VERTICES)[1]
    o = unreal.GeometryScriptIterativeMeshSmoothingOptions()
    o.set_editor_property("num_iterations", iterations)
    o.set_editor_property("alpha", alpha)
    o.set_editor_property("empty_behavior", unreal.GeometryScriptEmptySelectionBehavior.EMPTY_SELECTION)
    Deform.apply_iterative_smoothing_to_mesh(mesh, sel, o)


def used_bones(mesh):
    """메시가 가중치로 쓰는 뼈 + 그 조상. 빌드된 메타휴먼 몸은 잘린 부위의 뼈를 평가하지 않으므로
    (RequiredBones 에서 빠짐) 리더 포즈로 따라가는 옷은 이 뼈들만 써야 합니다 — 아니면 그 정점이 원점으로 쏠림."""
    r = BW.get_all_bones_info(mesh)
    infos = r[1] if isinstance(r, tuple) else r
    parent = [i.parent_index for i in infos]
    used = set()
    for vid in range(Query.get_vertex_count(mesh)):
        for w in BW.get_vertex_bone_weights(mesh, vid)[1]:
            if w.weight > 0:
                used.add(w.bone_index)
    for b in list(used):
        p = parent[b]
        while p >= 0 and p not in used:
            used.add(p)
            p = parent[p]
    return used, parent


def remap_weights(mesh, used, parent):
    fixed = 0
    for vid in range(Query.get_vertex_count(mesh)):
        if not Query.is_valid_vertex_id(mesh, vid):
            continue
        ws = BW.get_vertex_bone_weights(mesh, vid)[1]
        if all(w.bone_index in used for w in ws):
            continue
        acc = {}
        for w in ws:
            b = w.bone_index
            while b not in used and b >= 0:
                b = parent[b]
            acc[max(b, 0)] = acc.get(max(b, 0), 0.0) + w.weight
        out = [unreal.GeometryScriptBoneWeight(bone_index=b, weight=v) for b, v in acc.items()]
        BW.set_vertex_bone_weights(mesh, vid, out)
        fixed += 1
    return fixed


def boundary_loops(mesh):
    """열린 경계 고리들 — [(정점 목록, 바깥 방향 여부)]. 각 고리는 삼각형 안에서의 순서(a→b) 방향."""
    nxt = {}
    count = {}
    for tid in _triangle_ids(mesh):
        t = Query.get_triangle_indices(mesh, tid)[0]
        for a, b in ((t.x, t.y), (t.y, t.z), (t.z, t.x)):
            k = (min(a, b), max(a, b))
            count[k] = count.get(k, 0) + 1
            nxt[(a, b)] = True
    edges = {}
    for (a, b) in nxt:
        if count[(min(a, b), max(a, b))] == 1:
            edges[a] = b            # 삼각형 안의 방향 a→b
    loops, seen = [], set()
    for start in list(edges):
        if start in seen:
            continue
        loop, v = [], start
        while v not in seen and v in edges:
            seen.add(v)
            loop.append(v)
            v = edges[v]
        if len(loop) > 8:
            loops.append(loop)
    return loops


def add_collar(mesh, neck_mesh, b, parts, offsets, front_top, back_top, steps=5, gap=0.9):
    """목 구멍 경계에서 목을 따라 위로 칼라를 올립니다 (앞은 턱 아래, 뒤는 더 높게) + 접힌 끝단 고리.
    칼라 고리는 목 축에서 바깥으로 쏜 광선이 목 피부(얼굴 메시)에 닿는 점 + gap 에 놓습니다 — 감싸기에서 빠짐."""
    loops = boundary_loops(mesh)
    if not loops:
        return [], []
    pos = vec_list(mesh)
    loop = max(loops, key=lambda l: sum(pos[v].z for v in l) / len(l))
    n1, n2 = b["neck_01"], b["head"]
    bvh = Spatial.build_bvh_for_mesh(neck_mesh)[1]
    ropts = unreal.GeometryScriptSpatialQueryOptions()

    def axis(z):
        t = (z - n1.z) / max(n2.z - n1.z, 1e-3)
        return n1 + (n2 - n1) * t

    def neck_point(z, r, fallback):
        c = axis(z)
        o = V(c.x, c.y, z)
        hit = Spatial.find_nearest_ray_intersection_with_mesh(neck_mesh, bvh, o, r, ropts)[1]
        if not hit.hit or hit.ray_parameter > 15:
            return fallback
        return hit.hit_position + r * gap

    new_pos, new_src = [], []
    n = len(loop)
    for k in range(1, steps + 2):
        for i, v in enumerate(loop):
            p = pos[v]
            c = axis(p.z)
            r = V(p.x - c.x, p.y - c.y, 0)
            rl = max(r.length(), 1e-3)
            r = r * (1.0 / rl)
            top = back_top + (front_top - back_top) * max(0.0, r.y)
            if k <= steps:
                t = k / steps
                z = p.z + (top - p.z) * t
                guess = V(c.x + r.x * rl, c.y + r.y * rl, z)
                q = neck_point(z, r, guess)
                # 경계와 이어지도록 처음 고리는 경계점 쪽으로 섞음
                if k == 1:
                    q = q * 0.6 + V(p.x, p.y, z) * 0.4
            else:
                last = new_pos[(steps - 1) * n + i]
                q = last + r * 1.1 + V(0, 0, -1.8)
            new_pos.append(q)
            new_src.append(v)
    res = Edit.add_vertices_to_mesh(mesh, Lst.convert_array_to_vector_list(new_pos))
    ids_l = res[1] if isinstance(res, tuple) else res
    ids = list(Lst.convert_index_list_to_array(ids_l))
    rings = [loop] + [ids[k * n:(k + 1) * n] for k in range(steps + 1)]
    tris = []
    for k in range(len(rings) - 1):
        r0, r1 = rings[k], rings[k + 1]
        for i in range(n):
            a, c = r0[i], r0[(i + 1) % n]
            a1, c1 = r1[i], r1[(i + 1) % n]
            # 기존 삼각형이 a→c 방향이므로 새 면은 c→a
            tris.append(unreal.IntVector(c, a, a1))
            tris.append(unreal.IntVector(c, a1, c1))
    tl = Lst.convert_array_to_triangle_list(tris)
    tl = tl[1] if isinstance(tl, tuple) else tl
    r = Edit.add_triangles_to_mesh(mesh, tl, 0)
    new_tris = list(Lst.convert_index_list_to_array(r[1] if isinstance(r, tuple) else r))
    for nid, src in zip(ids, new_src):
        BW.set_vertex_bone_weights(mesh, nid, BW.get_vertex_bone_weights(mesh, src)[1])
    total = Query.get_vertex_count(mesh)
    while len(parts) < total:
        parts.append("suit")
        offsets.append(None)          # 칼라는 감싸기에서 제외 (위치 계산 끝)
    return new_tris, rings

def fix_lip(mesh, rings, b):
    """칼라 끝단(마지막 고리)을 맨 위 고리 바로 바깥·아래로 다시 놓습니다 (감싸기 뒤)."""
    pos = vec_list(mesh)
    n1 = b["neck_01"]
    top, lip = rings[-2], rings[-1]
    out = list(pos)
    for t, l in zip(top, lip):
        p = pos[t]
        r = V(p.x - n1.x, p.y - n1.y, 0)
        r = r * (1.0 / max(r.length(), 1e-3))
        out[l] = p + r * 1.1 + V(0, 0, -1.8)
    Edit.set_all_mesh_vertex_positions(mesh, Lst.convert_array_to_vector_list(out))


def skin_target(body, face, back_top):
    """피부만 (기본 옷 제외) — 마지막 '뚫림 막기'용. 옷 밑단처럼 법선이 뒤집힌 곳이 없어 믿을 만함."""
    s = new_mesh()
    append(s, body)
    f = new_mesh()
    append(f, face)
    pts = vec_list(f)
    kill = []
    for tid in _triangle_ids(f):
        t = Query.get_triangle_indices(f, tid)[0]
        if (pts[t.x].z + pts[t.y].z + pts[t.z].z) / 3 > back_top + 3.0:
            kill.append(tid)
    if kill:
        Edit.delete_triangles_from_mesh(f, _index_list(kill, unreal.GeometryScriptIndexType.TRIANGLE))
    append(s, f)
    return s


def make_suits_for(cs, tmpl_sk):
    bpath, fpath, opath = pilot_paths(cs)
    body_sk, face_sk, outfit_sk = (unreal.load_asset(p) for p in (bpath, fpath, opath))
    if not body_sk or not face_sk:
        log(f"{cs} 메시 없음 — 건너뜀")
        return None
    body, face = copy_skel(body_sk), copy_skel(face_sk)
    outfit = copy_skel(outfit_sk) if outfit_sk else new_mesh()
    names, c_xfs = bones_of(body)
    b = {n: bone_pos(names, c_xfs, n) for n in ("pelvis", "spine_04", "neck_01", "neck_02", "head", "clavicle_l", "clavicle_r",
                                              "lowerarm_l", "lowerarm_r", "hand_l", "hand_r", "thigh_l", "thigh_r",
                                              "calf_l", "calf_r", "foot_l", "foot_r")}
    head_m = measure_head(face, names, c_xfs)
    front_top, back_top = b["neck_01"].z + 0.5, b["neck_01"].z + 4.5
    neck = new_mesh()
    append(neck, face)
    collar_z = back_top + 4.0
    used, parent = used_bones(body)

    target = build_wrap_target(body, face, outfit, back_top)
    skin = skin_target(body, face, back_top)
    gloves = make_gloves(body, b)
    boots = make_boots(body, skin, b)
    results = {}
    for style in ("COVERALL", "TACTICAL"):
        mesh = copy_skel(tmpl_sk)
        t_names, t_xfs = bones_of(mesh)
        if t_names != names:
            log(f"{cs} 템플릿 뼈 순서가 다름 — 중단")
            return None
        pos = repose_template(mesh, t_xfs, c_xfs)
        parts = []
        for p in pos:
            part = classify(p, b, collar_z)
            if style == "TACTICAL" and part:
                part = tactical_extra(p, b, part)
            parts.append(part)
        offsets = [OFFSET[x] if x else None for x in parts]
        # 1차: 겉면에 맞춤 → 부드럽게 → 2차: 뚫림만 다시 밀기
        shrink_wrap(mesh, target, offsets)
        _, rings = add_collar(mesh, neck, b, parts, offsets, front_top, back_top)
        shrink_wrap(mesh, target, offsets)
        # 기본 옷의 밑단·허리 고무줄 자국을 지우고, 부츠는 발가락 모양을 지움 → 뚫린 곳만 얇게 다시 밀기
        smooth(mesh, [i for i, x in enumerate(parts) if x in ("suit", "gsuit", "harness") and offsets[i] is not None], 20, 0.35)
        thin = [None if o is None else min(o, 0.35) for o in offsets]
        shrink_wrap(mesh, target, thin, push_only=True)
        # 마지막: 피부만 상대로 뚫림 막기 (팔꿈치 안쪽·무릎 위 등 기본 옷 밑단 근처)
        shrink_wrap(mesh, skin, [None if o is None else max(o, 0.5) for o in thin], push_only=True, max_dist=2.5)

        fix_lip(mesh, rings, b)

        # 삼각형: 재질·삭제 — 세 정점 다수결
        delete, by_mat = [], {0: [], 1: [], 2: [], 3: []}
        for tid in _triangle_ids(mesh):
            tri = Query.get_triangle_indices(mesh, tid)[0]
            ps = [parts[tri.x], parts[tri.y], parts[tri.z]]
            if ps.count(None) >= 1:
                delete.append(tid)
                continue
            top = max(set(ps), key=ps.count)
            by_mat[MAT_ID[top]].append(tid)
        # 패치(ID 3): 왼쪽 가슴 · 양 어깨 바깥 작은 사각형
        patch_c = [b["spine_04"] + V(9.0, 0, 3.0), V(b["clavicle_l"].x + 13.0, b["clavicle_l"].y, b["clavicle_l"].z - 9.0),
                   V(b["clavicle_r"].x - 13.0, b["clavicle_r"].y, b["clavicle_r"].z - 9.0)]
        cur = vec_list(mesh)
        for mid in (0,):
            keep = []
            for tid in by_mat[mid]:
                tri = Query.get_triangle_indices(mesh, tid)[0]
                c = (cur[tri.x] + cur[tri.y] + cur[tri.z]) * (1 / 3.0)
                if (abs(c.x - patch_c[0].x) < 3.5 and abs(c.z - patch_c[0].z) < 2.5 and c.y > b["spine_04"].y) or \
                   any(abs(c.x - q.x) < 2.5 and abs(c.z - q.z) < 3.5 for q in patch_c[1:]):
                    by_mat[3].append(tid)
                else:
                    keep.append(tid)
            by_mat[mid] = keep
        for mid, tids in by_mat.items():
            if tids:
                Mat.set_material_id_on_triangles(mesh, _index_list(tids, unreal.GeometryScriptIndexType.TRIANGLE), mid)
        if delete:
            Edit.delete_triangles_from_mesh(mesh, _index_list(delete, unreal.GeometryScriptIndexType.TRIANGLE))
        # 장갑·부츠 (조종사 자기 손·발에서 만든 것 — 뼈 순서 같음)
        append(mesh, gloves)
        append(mesh, boots)
        Norm.set_per_vertex_normals(mesh)          # 새로 붙인 칼라 삼각형까지 법선 다시
        # 뼈 = 조종사 몸 기준 자세 (순서 동일 확인됨 → 가중치 인덱스 그대로)
        BW.copy_bones_from_mesh(body, mesh)
        fixed = remap_weights(mesh, used, parent)
        UV.set_mesh_u_vs_from_box_projection(mesh, 0, xf(scale=(40, 40, 40)), unreal.GeometryScriptMeshSelection(), 2)

        path = f"{GEAR}/Suits/{cs}/SK_FPG_Suit_{cs}_{style}"
        if EAL.does_asset_exist(path):
            EAL.delete_asset(path)
        opts = unreal.GeometryScriptCreateNewSkeletalMeshAssetOptions()
        opts.set_editor_property("use_mesh_bone_proportions", True)
        opts.set_editor_property("enable_recompute_normals", False)
        opts.set_editor_property("enable_recompute_tangents", True)
        sk, outcome = NewAsset.create_new_skeletal_mesh_asset_from_mesh(mesh, body_sk.skeleton, path, opts)
        if not sk:
            log(f"옷 {cs} {style} 실패 {outcome}")
            continue
        base = unreal.load_asset(BASE_MATERIAL)
        sk.set_editor_property("materials", [unreal.SkeletalMaterial(material_interface=base, material_slot_name=n)
                                             for n in ("Fabric", "GlovesBoots", "Gear", "Patch")])
        EAL.save_loaded_asset(sk)
        results[style] = sk
        log(f"옷 {cs} {style} 저장 — 정점 {len(pos)}, 지운 삼각형 {len(delete)}, 가중치 옮긴 정점 {fixed}")
    return head_m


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


def measure_only(cs):
    bpath, fpath, _ = pilot_paths(cs)
    body, face = copy_skel(unreal.load_asset(bpath)), copy_skel(unreal.load_asset(fpath))
    names, xfs = bones_of(body)
    return measure_head(face, names, xfs)


def ensure_skeletal_usage():
    """비행복(스켈레탈 메시)이 런타임에 M_FPG_Surface 인스턴스를 쓰려면 사용 플래그가 미리 켜져 있어야 합니다.
    게임 실행 중에는 재질을 다시 컴파일할 수 없어 플래그가 없으면 기본(체크무늬) 재질로 그려집니다."""
    mat = unreal.load_asset(BASE_MATERIAL)
    if mat and not mat.get_editor_property("used_with_skeletal_mesh"):
        mat.set_editor_property("used_with_skeletal_mesh", True)
        unreal.MaterialEditingLibrary.recompile_material(mat)
        EAL.save_loaded_asset(mat)
        log("M_FPG_Surface 스켈레탈 메시 사용 플래그 켬")


def main():
    ensure_skeletal_usage()
    if not os.environ.get("FPG_GEAR_SKIP_HELMETS"):
        make_helmets()
    tmpl_sk = unreal.load_asset(TEMPLATE_BODY)
    fits = {}
    for cs in PILOTS:
        if ONLY and cs not in ONLY:
            continue
        if os.environ.get("FPG_GEAR_SKIP_SUITS"):
            m = measure_only(cs)
        else:
            m = make_suits_for(cs, tmpl_sk)
        if m:
            fits[cs] = helmet_fit(m)
            log(f"{cs} 머리 {m}")
    write_fits(fits)
    log("완료")


if __name__ == "__main__":
    try:
        main()
    except Exception:  # noqa: BLE001 — 로그로 남기고 에디터는 닫음
        import traceback
        log("오류 " + traceback.format_exc())
    finally:
        if os.environ.get("FPG_GEAR_QUIT"):
            unreal.SystemLibrary.quit_editor()
