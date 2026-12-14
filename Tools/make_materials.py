"""FPG 재질 라이브러리 생성 — Tools/make_materials.ps1 이 언리얼 에디터 커맨드릿으로 실행합니다.

/Game/FPG/Materials 아래 재질을 (다시) 만듭니다. 손으로 고친 재질이 있으면 덮어쓰므로,
재질을 바꾸려면 이 파일을 고치고 다시 돌리십시오 (재질 그래프의 원본 = 이 스크립트).

모든 재질은 인스턴스 메시(ISM)에서도 쓸 수 있게 사용 플래그를 켭니다.
엔진 EmissiveMeshMaterial 은 이 플래그가 없어 인스턴스에서 검은 점이 됐습니다 (docs/06 §6.9).

C++ 쪽 접근: Source/FPG/Core/Visual/FPGMaterials.h — 에셋이 없으면 엔진 기본 재질로 되돌아갑니다.
파라미터 이름 "Color" 는 기존 코드(BasicShapeMaterial 시절)와 호환되도록 그대로 씁니다.
"""

import os

import unreal

PATH = "/Game/FPG/Materials"
AT = unreal.AssetToolsHelpers.get_asset_tools()
MEL = unreal.MaterialEditingLibrary
EAL = unreal.EditorAssetLibrary
MP = unreal.MaterialProperty


def new_material(name):
    full = f"{PATH}/{name}"
    if EAL.does_asset_exist(full):
        EAL.delete_asset(full)
    mat = AT.create_asset(name, PATH, unreal.Material, unreal.MaterialFactoryNew())
    mat.set_editor_property("used_with_instanced_static_meshes", True)
    mat.set_editor_property("used_with_skeletal_mesh", True)   # 조종사 비행복 (D-34)
    try:
        mat.set_editor_property("used_with_nanite", True)   # Blender 건물 모델은 Nanite (D-24)
    except Exception:
        pass
    return mat


def vec(mat, name, rgba, x, y):
    e = MEL.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, x, y)
    e.set_editor_property("parameter_name", name)
    e.set_editor_property("default_value", unreal.LinearColor(*rgba))
    return e


def scal(mat, name, value, x, y):
    e = MEL.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, x, y)
    e.set_editor_property("parameter_name", name)
    e.set_editor_property("default_value", value)
    return e


def node(mat, cls, x, y):
    return MEL.create_material_expression(mat, cls, x, y)


def custom(mat, code, inputs, out_type, x, y):
    """HLSL 커스텀 노드. inputs = [(이름, 연결할 노드, 출력 핀)]"""
    c = node(mat, unreal.MaterialExpressionCustom, x, y)
    c.set_editor_property("code", code)
    c.set_editor_property("output_type", out_type)
    pins = []
    for name, _, _ in inputs:
        ci = unreal.CustomInput()
        ci.set_editor_property("input_name", name)
        pins.append(ci)
    c.set_editor_property("inputs", pins)
    for name, src, pin in inputs:
        MEL.connect_material_expressions(src, pin, c, name)
    return c


def finish(mat, name):
    MEL.layout_material_expressions(mat)
    MEL.recompile_material(mat)
    EAL.save_asset(f"{PATH}/{name}")
    unreal.log(f"FPG material built: {name}")


F3 = unreal.CustomMaterialOutputType.CMOT_FLOAT3
F1 = unreal.CustomMaterialOutputType.CMOT_FLOAT1

# 공용 HLSL — 값 잡음 (텍스처 없이 표면 얼룩·건물별 변화)
# 커스텀 노드 코드는 함수 본문 안에 들어가므로 함수를 정의할 수 없습니다 — 매크로로 넣고 끝에서 해제합니다.
HASH = """
#define fpg_h(p) frac(sin(dot((p), float2(12.9898, 78.233))) * 43758.5453)
"""
UNHASH = """
#undef fpg_h
"""

# 값 잡음 (부드러운 2D) — fpg_h 매크로가 정의된 뒤에 씁니다
VNOISE = """
#define fpg_vn(p) lerp(lerp(fpg_h(floor(p)), fpg_h(floor(p) + float2(1, 0)), smoothstep(0, 1, frac(p).x)), lerp(fpg_h(floor(p) + float2(0, 1)), fpg_h(floor(p) + 1), smoothstep(0, 1, frac(p).x)), smoothstep(0, 1, frac(p).y))
"""
UNVNOISE = """
#undef fpg_vn
"""


# ── M_FPG_Surface — 기체 도장·코인·블록아웃 공용 (금속도·거칠기·가장자리 빛) ─────────
def build_surface():
    n = "M_FPG_Surface"
    m = new_material(n)
    color = vec(m, "Color", (0.8, 0.8, 0.8, 1), -600, 0)
    metal = scal(m, "Metallic", 0.0, -600, 150)
    rough = scal(m, "Roughness", 0.5, -600, 220)
    spec = scal(m, "Specular", 0.5, -600, 290)
    emis = vec(m, "Emissive", (0, 0, 0, 1), -600, 380)
    rim = vec(m, "RimColor", (0, 0, 0, 1), -600, 500)
    rim_pow = scal(m, "RimPower", 4.0, -600, 620)

    MEL.connect_material_property(color, "", MP.MP_BASE_COLOR)
    MEL.connect_material_property(metal, "", MP.MP_METALLIC)
    MEL.connect_material_property(rough, "", MP.MP_ROUGHNESS)
    MEL.connect_material_property(spec, "", MP.MP_SPECULAR)

    # 가장자리 빛 — 하늘 배경에서 기체·코인 윤곽이 읽히도록 (시점과 비스듬한 면만)
    fres = node(m, unreal.MaterialExpressionFresnel, -350, 560)
    MEL.connect_material_expressions(rim_pow, "", fres, "ExponentIn")
    rim_mul = node(m, unreal.MaterialExpressionMultiply, -200, 520)
    MEL.connect_material_expressions(rim, "", rim_mul, "A")
    MEL.connect_material_expressions(fres, "", rim_mul, "B")
    add = node(m, unreal.MaterialExpressionAdd, -80, 420)
    MEL.connect_material_expressions(emis, "", add, "A")
    MEL.connect_material_expressions(rim_mul, "", add, "B")
    MEL.connect_material_property(add, "", MP.MP_EMISSIVE_COLOR)
    finish(m, n)


# ── M_FPG_Aircraft — 기체 도장. 반광 금속 + 패널 이음매 + 패널마다 다른 톤·거칠기 ──
# (클리어코트는 파이썬 API 가 CustomData 핀을 열어 주지 않아 못 씁니다 — UE 5.8 확인)
# 영화 같은 기체 질감 (2026-12-03): 매끈한 단색 판 대신 "정비 흔적이 있는 금속 동체"로 읽히게.
# 무늬는 기체 로컬 좌표(cm)에 고정 — 기체가 움직여도 이음매가 미끄러지지 않습니다.
def build_aircraft():
    n = "M_FPG_Aircraft"
    m = new_material(n)
    color = vec(m, "Color", (0.3, 0.32, 0.35, 1), -800, 0)
    metal = scal(m, "Metallic", 0.35, -800, 150)
    rough = scal(m, "Roughness", 0.42, -800, 220)
    spec = scal(m, "Specular", 0.55, -800, 290)
    emis = vec(m, "Emissive", (0, 0, 0, 1), -800, 380)
    rim = vec(m, "RimColor", (0, 0, 0, 1), -800, 500)
    rim_pow = scal(m, "RimPower", 4.0, -800, 620)
    lp = node(m, unreal.MaterialExpressionLocalPosition, -800, 840)
    depth = node(m, unreal.MaterialExpressionPixelDepth, -800, 920)

    # 이음매: 동체 길이 방향 140 cm, 폭·높이 방향 95 cm 간격. 멀면(60 m+) 지워서 계단 무늬 방지.
    panel = HASH + """
float2 q = float2(P.x / 140.0, (P.y + P.z * 0.6) / 95.0);
float2 g = abs(frac(q) - 0.5);
float seam = max(smoothstep(0.482, 0.496, g.x), smoothstep(0.484, 0.497, g.y));
float fade = saturate(1.0 - D / 6000.0);
return seam * fade;
""" + UNHASH
    seam = custom(m, panel, [("P", lp, ""), ("D", depth, "")], F1, -450, 840)
    tone = custom(m, HASH + """
float2 id = floor(float2(P.x / 140.0, (P.y + P.z * 0.6) / 95.0));
return fpg_h(id);
""" + UNHASH, [("P", lp, "")], F1, -450, 960)

    base = custom(m, "return C * (0.93 + 0.12 * H) * (1.0 - 0.5 * S);",
                  [("C", color, ""), ("H", tone, ""), ("S", seam, "")], F3, -200, 0)
    rgh = custom(m, "return saturate(R + 0.12 * (H - 0.5) + 0.3 * S);",
                 [("R", rough, ""), ("H", tone, ""), ("S", seam, "")], F1, -200, 220)
    MEL.connect_material_property(base, "", MP.MP_BASE_COLOR)
    MEL.connect_material_property(metal, "", MP.MP_METALLIC)
    MEL.connect_material_property(rgh, "", MP.MP_ROUGHNESS)
    MEL.connect_material_property(spec, "", MP.MP_SPECULAR)

    fres = node(m, unreal.MaterialExpressionFresnel, -450, 560)
    MEL.connect_material_expressions(rim_pow, "", fres, "ExponentIn")
    em = custom(m, "return E + Rm * F;", [("E", emis, ""), ("Rm", rim, ""), ("F", fres, "")], F3, -200, 420)
    MEL.connect_material_property(em, "", MP.MP_EMISSIVE_COLOR)
    finish(m, n)


# ── M_FPG_Glow — 발광 (엔진 분사·항법등·코인 테두리) ─────────────────────────
def build_glow():
    n = "M_FPG_Glow"
    m = new_material(n)
    m.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    color = vec(m, "Color", (1, 1, 1, 1), -400, 0)
    MEL.connect_material_property(color, "", MP.MP_EMISSIVE_COLOR)
    finish(m, n)


# ── M_FPG_Flame — 엔진 화염·애프터버너 (2026-12-06, D-39) ───────────────────────
# 가산 반투명 + 무조명 + 양면. 메시는 FPGAircraftBody::GetFlameMesh (UV.x = 노즐 0 → 꼬리 1, UV.y = 둘레).
# 파라미터: Color(HDR) · Intensity · Fade(꼬리 쪽으로 어두워지는 지수, 0 = 고르게) · Seed(기체마다 다른 일렁임)
# 앞·뒷면이 함께 더해져 덩어리처럼 보이고, 뒤에서 봐도 0.35 밑으로는 어두워지지 않게 합니다 (추격 카메라).
def build_flame():
    n = "M_FPG_Flame"
    m = new_material(n)
    m.set_editor_property("blend_mode", unreal.BlendMode.BLEND_ADDITIVE)
    m.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    m.set_editor_property("two_sided", True)
    color = vec(m, "Color", (1.0, 0.5, 0.15, 1), -700, 0)
    inten = scal(m, "Intensity", 1.0, -700, 120)
    fade = scal(m, "Fade", 1.5, -700, 200)
    seed = scal(m, "Seed", 0.0, -700, 280)
    uv = node(m, unreal.MaterialExpressionTextureCoordinate, -700, 360)
    t = node(m, unreal.MaterialExpressionTime, -700, 440)
    nrm = node(m, unreal.MaterialExpressionVertexNormalWS, -700, 520)
    cam = node(m, unreal.MaterialExpressionCameraVectorWS, -700, 600)
    em = custom(m, HASH + VNOISE + """
float u = saturate(UV.x);
float a = UV.y * 6.2831853;
float along = pow(max(1.0 - u, 0.001), Fd);
float n1 = fpg_vn(float2(u * 7.0 - T * 13.0 + cos(a) * 1.3, sin(a) * 1.3 + S));
float n2 = fpg_vn(float2(u * 19.0 - T * 31.0 + cos(a) * 2.1, sin(a) * 2.1 + S * 1.7));
float flick = 0.55 + 0.6 * n1 + 0.3 * n2;
float facing = 0.35 + 0.65 * pow(saturate(abs(dot(normalize(N), normalize(V)))), 0.7);
return C.rgb * I * along * flick * facing;
""" + UNVNOISE + UNHASH, [("C", color, ""), ("I", inten, ""), ("Fd", fade, ""), ("S", seed, ""), ("UV", uv, ""),
                          ("T", t, ""), ("N", nrm, ""), ("V", cam, "")], F3, -300, 200)
    MEL.connect_material_property(em, "", MP.MP_EMISSIVE_COLOR)
    finish(m, n)


# ── M_FPG_Glass — 반투명 (캐노피·후광·차폐막) ──────────────────────────────
def build_glass():
    n = "M_FPG_Glass"
    m = new_material(n)
    m.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    m.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    color = vec(m, "Color", (0.3, 0.6, 1.0, 0.3), -600, 0)
    fres = node(m, unreal.MaterialExpressionFresnel, -600, 200)
    # 가장자리일수록 진하게 — 유리·막의 두께감
    op = custom(m, "return saturate(A * (0.55 + 1.2 * F));",
                [("A", color, "A"), ("F", fres, "")], F1, -300, 150)
    em = custom(m, "return C * (0.8 + 1.6 * F);",
                [("C", color, ""), ("F", fres, "")], F3, -300, 0)
    MEL.connect_material_property(em, "", MP.MP_EMISSIVE_COLOR)
    MEL.connect_material_property(op, "", MP.MP_OPACITY)
    finish(m, n)


# ── M_FPG_Ground — 지면 (2026-12-03 D-25 전면 개편) ─────────────────────────────────────────
# Urban=1 (도심): 도로 위계 — 골목(폭 11 m)이 GridMeters 마다, 대로(폭 28 m, 중앙선·차선·정지선)가 5 칸마다.
#   인도, 횡단보도, 블록 안은 포장·주차장. 도로 배치 공식은 C++ FPGRoadGrid 와 같아야 합니다 (건물·가로수가 피해 감).
# Urban=0 (자연): 풀·마른 풀·맨흙이 섞인 여러 크기의 얼룩 — 바둑판 무늬 없이.
ROAD_HLSL = """
// 격자 좌표 = 월드 m 를 GA 만큼 거꾸로 회전 (C++ FPGRoadGrid::ToLocal 과 같음, D-26)
float2 wpm = WP.xy / 100.0;
float ca = cos(GA), sa = sin(GA);
float2 p = float2(ca * wpm.x + sa * wpm.y, -sa * wpm.x + ca * wpm.y);
float2 G = float2(GX, GY);
float2 MJ = max(float2(MX, MY), 1.0);
float2 t = p / G - 0.5;
float2 k = floor(t + 0.5);
float2 d = abs(p - (k + 0.5) * G);
float2 major = 1.0 - step(0.5, abs(k - MJ * floor(k / MJ)));
float2 rh = lerp(5.5, 14.0, major);
float2 wh = rh + lerp(2.5, 4.5, major);
"""


def build_ground():
    n = "M_FPG_Ground"
    m = new_material(n)
    color = vec(m, "Color", (0.25, 0.27, 0.25, 1), -700, 0)
    wp = node(m, unreal.MaterialExpressionWorldPosition, -700, 150)
    depth = node(m, unreal.MaterialExpressionPixelDepth, -700, 300)
    gx = scal(m, "GridX", 160.0, -900, 400)
    gy = scal(m, "GridY", 160.0, -900, 460)
    mx = scal(m, "MajorX", 5.0, -900, 520)
    my = scal(m, "MajorY", 5.0, -900, 580)
    ga = scal(m, "GridAngle", 0.0, -900, 640)
    urban = scal(m, "Urban", 1.0, -700, 480)
    base = custom(m, HASH + VNOISE + ROAD_HLSL + """
// ── 공통 얼룩 ──
float v1 = fpg_vn(p / 900.0), v2 = fpg_vn(p / 140.0), v3 = fpg_vn(p / 23.0), v4 = fpg_vn(p / 4.0);
float near = saturate(1 - (D - 60000.0) / 80000.0);
float mid = saturate(1 - (D - 150000.0) / 300000.0);

// ── 자연 지면 ──
float dry = smoothstep(0.35, 0.75, v1 * 0.6 + v2 * 0.4);
float3 grass = C * (0.78 + 0.3 * v2 + 0.18 * v3 * mid + 0.12 * v4 * near);
float3 straw = float3(0.42, 0.36, 0.22) * (0.8 + 0.3 * v3);
float L = dot(C, float3(0.3, 0.59, 0.11));
float3 nat = lerp(grass, lerp(grass, straw * (0.6 + L), 0.55), dry * 0.7);
float bare = smoothstep(0.72, 0.82, v2 * 0.55 + v3 * 0.45);
nat = lerp(nat, float3(0.33, 0.26, 0.18) * (0.85 + 0.3 * v4), bare * 0.75);
nat = lerp(nat, nat * 0.72, smoothstep(0.6, 0.85, fpg_vn(p / 60.0 + 17.0)) * 0.6);   // 덤불 그늘

// ── 도심 ──
// 블록 = 도로선 사이 (블록 번호 floor(t) — C++ FPGRoadGrid::Block 과 같음)
float bh = fpg_h(floor(t) + 7.3);
float3 lot = C * (0.8 + 0.25 * bh) * (0.9 + 0.12 * v3 * mid + 0.08 * v4 * near);
// 주차장 블록 (어둡고 주차선)
float park = step(bh, 0.09);
float2 pf = frac(p / float2(2.6, 5.5));
float stall = step(pf.x, 0.06) * step(0.2, pf.y) * saturate(1 - (D - 20000.0) / 20000.0);
lot = lerp(lot, float3(0.13, 0.135, 0.14) * (0.9 + 0.2 * v4) + stall * 0.35, park);
float3 walk = float3(0.46, 0.45, 0.43) * (0.92 + 0.1 * v4) * (1.0 - 0.12 * step(frac(p.x / 1.5) , 0.04) * near) * (1.0 - 0.12 * step(frac(p.y / 1.5), 0.04) * near);
float3 asphalt = float3(0.085, 0.09, 0.095) * (0.85 + 0.25 * v3 + 0.12 * v4 * near);
float inX = step(d.x, rh.x), inY = step(d.y, rh.y);
float onRoad = max(inX, inY);
float inter = inX * inY;
float onWalk = max(step(d.x, wh.x), step(d.y, wh.y)) * (1 - onRoad);
// 차선: 세로 도로(x 축 거리 d.x) 기준 — along = p.y, 가로 도로는 그 반대
float3 white = float3(0.75, 0.75, 0.72), yellow = float3(0.8, 0.62, 0.12);
float mk = 0;
float3 mkc = white;
// 세로 도로
float cxy = inX * (1 - inter);
float cyx = inY * (1 - inter);
float yel = cxy * step(abs(d.x - 0.3), 0.14) + cyx * step(abs(d.y - 0.3), 0.14);              // 중앙 황색 복선
float dashX = cxy * major.x * (step(abs(d.x - 4.6), 0.12) + step(abs(d.x - 9.2), 0.12)) * step(frac(p.y / 12.0), 0.5);
float dashY = cyx * major.y * (step(abs(d.y - 4.6), 0.12) + step(abs(d.y - 9.2), 0.12)) * step(frac(p.x / 12.0), 0.5);
float edge = cxy * step(abs(d.x - (rh.x - 0.7)), 0.1) + cyx * step(abs(d.y - (rh.y - 0.7)), 0.1);
// 횡단보도: 교차로 바로 앞 4 m 띠, 줄무늬는 도로를 가로질러
float zebraX = inX * step(rh.y + 0.8, d.y) * step(d.y, rh.y + 4.8) * step(frac(d.x / 1.0), 0.5);
float zebraY = inY * step(rh.x + 0.8, d.x) * step(d.x, rh.x + 4.8) * step(frac(d.y / 1.0), 0.5);
float stop = inX * step(abs(d.y - (rh.y + 6.0)), 0.25) * step(0.6, d.x) + inY * step(abs(d.x - (rh.x + 6.0)), 0.25) * step(0.6, d.y);
float3 road = asphalt;
road = lerp(road, yellow, saturate(yel) * near);
road = lerp(road, white, saturate(dashX + dashY + edge + zebraX + zebraY + stop) * near * 0.9);
float3 urb = lot;
urb = lerp(urb, walk, onWalk);
urb = lerp(urb, road, onRoad);
// 멀리서는 도로만 선으로, 블록은 평균색으로
float3 avg = lerp(C * 0.85, asphalt, 0.18);
urb = lerp(avg, urb, mid * 0.8 + 0.2 * onRoad);

return lerp(nat, urb, U);
""" + UNVNOISE + UNHASH, [("C", color, ""), ("WP", wp, ""), ("D", depth, ""), ("GX", gx, ""), ("GY", gy, ""), ("MX", mx, ""), ("MY", my, ""), ("GA", ga, ""), ("U", urban, "")], F3, -300, 0)
    rough = custom(m, "return lerp(0.95, 0.88, U);", [("U", urban, "")], F1, -300, 300)
    MEL.connect_material_property(base, "", MP.MP_BASE_COLOR)
    MEL.connect_material_property(rough, "", MP.MP_ROUGHNESS)
    finish(m, n)


# ── M_FPG_Foliage — 나무·관목 (슬롯 0 잎). 나무마다 톤·채도 차, 아래쪽 그늘 (2026-12-03, D-25) ──
def build_foliage():
    n = "M_FPG_Foliage"
    m = new_material(n)
    color = vec(m, "Color", (0.18, 0.3, 0.12, 1), -700, 0)
    wp = node(m, unreal.MaterialExpressionWorldPosition, -700, 150)
    obj = node(m, unreal.MaterialExpressionObjectPositionWS, -700, 250)
    nws = node(m, unreal.MaterialExpressionVertexNormalWS, -700, 350)
    base = custom(m, HASH + """
float h = fpg_h(floor(OP.xy / 100.0));
float h2 = fpg_h(floor(OP.xy / 100.0) + 3.1);
float3 c = C * (0.72 + 0.5 * h);
c = lerp(c, c * float3(1.25, 1.05, 0.7), h2 * 0.5);          // 일부는 노르스름하게
float up = saturate(N.z * 0.5 + 0.5);
float hz = saturate((WP.z - OP.z) / 900.0);
return c * lerp(0.55, 1.1, up * 0.6 + hz * 0.4);
""" + UNHASH, [("C", color, ""), ("WP", wp, ""), ("OP", obj, ""), ("N", nws, "")], F3, -350, 0)
    MEL.connect_material_property(base, "", MP.MP_BASE_COLOR)
    MEL.connect_material_property(custom(m, "return 0.85;", [], F1, -350, 250), "", MP.MP_ROUGHNESS)
    MEL.connect_material_property(custom(m, "return 0.3;", [], F1, -350, 320), "", MP.MP_SPECULAR)
    finish(m, n)


# ── M_FPG_Water — 강·바다. 너울·물결·물마루, 하늘이 비치는 낮은 거칠기 ─────────────────
def build_water():
    n = "M_FPG_Water"
    m = new_material(n)
    deep = vec(m, "Color", (0.015, 0.05, 0.08, 1), -700, 0)
    shallow = vec(m, "ShallowColor", (0.07, 0.15, 0.19, 1), -700, 150)   # 2026-12-03 채도 낮춤 — 청록 수영장처럼 보였습니다
    wp = node(m, unreal.MaterialExpressionWorldPosition, -700, 300)
    t = node(m, unreal.MaterialExpressionTime, -700, 420)
    fres = node(m, unreal.MaterialExpressionFresnel, -700, 520)
    depth = node(m, unreal.MaterialExpressionPixelDepth, -700, 620)

    # 물결 높이장 — 큰 너울(파장 수백 m) + 바람 물결 + 잔물결. 축과 어긋난 방향들이라 바둑판 무늬가 안 생깁니다.
    # 멀어질수록 작은 물결부터 지워 지평선 쪽 모아레를 없앱니다. (2026-12-03 개선, D-23)
    waves = """
float2 p = WP.xy / 100.0;
float near = saturate(1.0 - D / 120000.0);
float mid = saturate(1.0 - D / 450000.0);
float2 g = 0;
float2 d0 = float2(0.96, 0.28), d1 = float2(0.83, 0.55), d2 = float2(-0.38, 0.92), d3 = float2(0.21, -0.98), d4 = float2(-0.9, -0.43), d5 = float2(0.6, -0.8);
g += d0 * cos(dot(p, d0) * 0.011 + T * 0.5) * 1.6;
g += d1 * cos(dot(p, d1) * 0.043 + T * 1.1) * mid;
g += d2 * cos(dot(p, d2) * 0.067 - T * 1.4) * 0.7 * mid;
g += d3 * cos(dot(p, d3) * 0.131 + T * 2.0) * 0.45 * near;
g += d4 * cos(dot(p, d4) * 0.213 - T * 2.6) * 0.3 * near;
g += d5 * cos(dot(p, d5) * 0.47 + T * 3.4) * 0.18 * near;
return float3(g, 0);
"""
    grad = custom(m, waves, [("WP", wp, ""), ("T", t, ""), ("D", depth, "")], F3, -450, 300)
    nrm = custom(m, "return normalize(float3(G.xy * 0.06, 1.0));", [("G", grad, "")], F3, -200, 300)

    # 흰 물마루 — 바람 물결이 겹치는 곳에 드문드문 (가까울 때만)
    foam = custom(m, HASH + VNOISE + """
float2 p = WP.xy / 100.0 + float2(T * 1.5, T * 0.7);
float n = fpg_vn(p / 9.0) * 0.6 + fpg_vn(p / 2.5) * 0.4;
float crest = saturate(dot(G.xy, float2(0.7, 0.7)) * 0.5);
float near = saturate(1.0 - D / 90000.0);
return smoothstep(0.86, 0.93, n + crest * 0.15) * near * 0.7;
""" + UNVNOISE + UNHASH, [("WP", wp, ""), ("T", t, ""), ("G", grad, ""), ("D", depth, "")], F1, -200, 450)

    base = custom(m, """
float3 c = lerp(Dp, S, saturate(F * 1.4));
c += S * 0.35 * saturate(G.x * 0.4);        // 물마루 쪽이 살짝 밝게 (빛이 투과)
return lerp(c, float3(0.75, 0.78, 0.8), Fo * 0.8);
""", [("Dp", deep, ""), ("S", shallow, ""), ("F", fres, ""), ("G", grad, ""), ("Fo", foam, "")], F3, 0, 0)
    rough = custom(m, "return lerp(0.035, 0.6, Fo);", [("Fo", foam, "")], F1, 0, 500)

    MEL.connect_material_property(base, "", MP.MP_BASE_COLOR)
    MEL.connect_material_property(nrm, "", MP.MP_NORMAL)
    MEL.connect_material_property(rough, "", MP.MP_ROUGHNESS)
    MEL.connect_material_property(scal(m, "Specular", 0.9, 0, 560), "", MP.MP_SPECULAR)
    finish(m, n)


# ── M_FPG_Terrain — 산. 경사=바위, 완만=식생(Color), 고도 SnowLine 위 = 눈 (2026-12-03, D-23) ──
def build_terrain():
    n = "M_FPG_Terrain"
    m = new_material(n)
    color = vec(m, "Color", (0.3, 0.38, 0.22, 1), -800, 0)
    rock = vec(m, "RockColor", (0.3, 0.28, 0.26, 1), -800, 120)
    snow_line = scal(m, "SnowLine", 100000000.0, -800, 240)
    wp = node(m, unreal.MaterialExpressionWorldPosition, -800, 320)
    nws = node(m, unreal.MaterialExpressionVertexNormalWS, -800, 420)
    depth = node(m, unreal.MaterialExpressionPixelDepth, -800, 520)

    masks = custom(m, HASH + VNOISE + """
float2 p = WP.xy / 100.0;
float n1 = fpg_vn(p / 420.0);
float n2 = fpg_vn(p / 90.0);
float n3 = fpg_vn(p / 18.0);
float slope = saturate(N.z);
float rockM = smoothstep(0.86, 0.66, slope + (n1 - 0.5) * 0.25 + (n3 - 0.5) * 0.08);
float snowM = smoothstep(SL - 20000.0, SL + 12000.0, WP.z + (n1 - 0.5) * 60000.0) * smoothstep(0.3, 0.55, slope + (n2 - 0.5) * 0.2);
return float3(rockM, snowM, n2 * 0.6 + n3 * 0.4);
""" + UNVNOISE + UNHASH, [("WP", wp, ""), ("N", nws, ""), ("SL", snow_line, "")], F3, -450, 300)

    base = custom(m, """
float rockM = Mk.x, snowM = Mk.y, v = Mk.z;
float3 low = C * (0.72 + 0.5 * v);
float3 rk = R * (0.7 + 0.55 * v) * (0.9 + 0.1 * sin(WP.z / 700.0 + v * 5.0));   // 지층 줄무늬
float3 c = lerp(low, rk, rockM);
c = lerp(c, float3(0.82, 0.85, 0.9) * (0.9 + 0.1 * v), snowM);
float fade = saturate((D - 200000.0) / 600000.0);          // 멀면 평균색으로 — 반복 무늬 감춤
return lerp(c, lerp(C, R, 0.45) * 0.9, fade * 0.5);
""", [("Mk", masks, ""), ("C", color, ""), ("R", rock, ""), ("WP", wp, ""), ("D", depth, "")], F3, -150, 0)
    rough = custom(m, "return lerp(lerp(0.92, 0.78, Mk.x), 0.5, Mk.y);", [("Mk", masks, "")], F1, -150, 300)
    MEL.connect_material_property(base, "", MP.MP_BASE_COLOR)
    MEL.connect_material_property(rough, "", MP.MP_ROUGHNESS)
    finish(m, n)


# ── M_FPG_Building — 건물. 콘크리트/석재(작은 창) · 유리 커튼월(Color.A < 0.5) 두 외장 ─────
# 2026-12-03 개선 (D-23): 창문은 반사하는 유리(낮은 거칠기·금속)라 하늘이 비칩니다. 층 슬래브 띠, 옥상 색.
def build_building():
    n = "M_FPG_Building"
    m = new_material(n)
    color = vec(m, "Color", (0.35, 0.38, 0.45, 1), -800, 0)
    win = vec(m, "WindowColor", (1.0, 0.78, 0.45, 1), -800, 120)
    strength = scal(m, "WindowStrength", 2.5, -800, 240)
    lit_ratio = scal(m, "LitRatio", 0.35, -800, 300)
    wp = node(m, unreal.MaterialExpressionWorldPosition, -800, 380)
    nws = node(m, unreal.MaterialExpressionVertexNormalWS, -800, 480)
    depth = node(m, unreal.MaterialExpressionPixelDepth, -800, 560)

    # 창문 칸: 콘크리트 3.2 m × 층 4.2 m, 유리 1.6 m × 4.2 m (멀리언만 남김). 지붕(위를 보는 면)은 0.
    win_mask = """
float3 an = abs(N);
if (an.z > 0.6) return 0;
float glass = step(GA, 0.5);
float u = (an.x > an.y) ? WP.y : WP.x;
float2 f = frac(float2(u / lerp(320.0, 160.0, glass), WP.z / 420.0));
float2 lo = lerp(float2(0.22, 0.3), float2(0.05, 0.1), glass);
float2 hi = lerp(float2(0.78, 0.8), float2(0.95, 0.94), glass);
return step(lo.x, f.x) * step(f.x, hi.x) * step(lo.y, f.y) * step(f.y, hi.y);
"""
    mask = custom(m, win_mask, [("WP", wp, ""), ("N", nws, ""), ("GA", color, "A")], F1, -450, 400)

    base = custom(m, HASH + """
float3 an = abs(N);
float glass = step(GA, 0.5);
float2 bid = floor(WP.xy / 1700.0);
float b = 0.82 + 0.3 * fpg_h(bid);
float h = pow(saturate(WP.z / 25000.0), 0.45);
float fade = saturate(1 - (D - 150000.0) / 300000.0);
float3 facade = C * b * lerp(0.62, 1.05, h);
float fl = fpg_h(float2(floor(WP.z / 420.0), bid.x * 7.0 + bid.y));
float3 glassCol = lerp(float3(0.045, 0.06, 0.075), float3(0.1, 0.13, 0.16), fl) * lerp(1.0, 2.2, glass);
float slab = step(frac(WP.z / 420.0), 0.07) * (1.0 - glass * 0.6);
float3 c = lerp(facade, glassCol, M * fade) * (1.0 - 0.22 * slab * fade);
c = lerp(c, lerp(facade * 0.78, glassCol * 1.2, glass * 0.75), 1.0 - fade);
if (an.z > 0.6) c = C * 0.42 * (0.8 + 0.4 * fpg_h(floor(WP.xy / 600.0)));
return c;
""" + UNHASH, [("C", color, ""), ("GA", color, "A"), ("WP", wp, ""), ("N", nws, ""), ("M", mask, ""), ("D", depth, "")], F3, -150, 0)

    rough = custom(m, """
float fade = saturate(1 - (D - 150000.0) / 300000.0);
float glass = step(GA, 0.5);
return lerp(lerp(0.78, 0.3, glass * 0.6), 0.18, M * fade);
""", [("M", mask, ""), ("D", depth, ""), ("GA", color, "A")], F1, -150, 520)
    metal = custom(m, "return M * saturate(1 - (D - 150000.0) / 300000.0) * 0.3;",
                   [("M", mask, ""), ("D", depth, "")], F1, -150, 600)

    emis = custom(m, HASH + """
float3 an = abs(N);
float glass = step(GA, 0.5);
float u = (an.x > an.y) ? WP.y : WP.x;
float2 id = floor(float2(u / lerp(320.0, 160.0, glass), WP.z / 420.0)) + floor(WP.xy / 1700.0) * 13.0;
float h = fpg_h(id);
float lit = step(h, R) * (0.55 + 0.45 * frac(h * 7.13));
float fade = saturate(1 - (D - 150000.0) / 300000.0);
float avg = R * 0.1;
return W * S * lerp(avg * step(an.z, 0.6), M * lit, fade);
""" + UNHASH, [("WP", wp, ""), ("N", nws, ""), ("M", mask, ""), ("D", depth, ""), ("GA", color, "A"),
      ("W", win, ""), ("S", strength, ""), ("R", lit_ratio, "")], F3, -150, 300)

    MEL.connect_material_property(base, "", MP.MP_BASE_COLOR)
    MEL.connect_material_property(emis, "", MP.MP_EMISSIVE_COLOR)
    MEL.connect_material_property(rough, "", MP.MP_ROUGHNESS)
    MEL.connect_material_property(metal, "", MP.MP_METALLIC)
    finish(m, n)


# ── M_FPG_Facade — 모델 건물 외벽 (슬롯 0). 건물별 밝기 차 + 아래쪽 때 + 세로 빗물 얼룩 (2026-12-03, D-24) ──
def build_facade():
    n = "M_FPG_Facade"
    m = new_material(n)
    color = vec(m, "Color", (0.6, 0.58, 0.55, 1), -700, 0)
    wp = node(m, unreal.MaterialExpressionWorldPosition, -700, 150)
    obj = node(m, unreal.MaterialExpressionObjectPositionWS, -700, 250)
    depth = node(m, unreal.MaterialExpressionPixelDepth, -700, 350)
    base = custom(m, HASH + """
float b = 0.86 + 0.28 * fpg_h(floor(OP.xy / 100.0));
float hz = WP.z - OP.z;
float grime = lerp(0.72, 1.0, saturate(hz / 900.0));
float2 sp = float2((WP.x + WP.y) / 90.0, 0);
float streak = 0.9 + 0.1 * fpg_h(floor(sp));
float far = saturate((D - 80000.0) / 200000.0);
return C * b * lerp(grime * streak, 1.0, far);
""" + UNHASH, [("C", color, ""), ("WP", wp, ""), ("OP", obj, ""), ("D", depth, "")], F3, -350, 0)
    rough = custom(m, "return 0.82;", [], F1, -350, 250)
    MEL.connect_material_property(base, "", MP.MP_BASE_COLOR)
    MEL.connect_material_property(rough, "", MP.MP_ROUGHNESS)
    finish(m, n)


# ── M_FPG_Window — 모델 건물 유리 (슬롯 1). 하늘 비치는 반사 유리 + 밤에 칸별로 켜지는 불빛 (2026-12-03, D-24) ──
# 칸(1.6 m × 3.6 m)은 월드 좌표로 나눕니다 — 모델의 실제 창틀과 정확히 맞지 않아도 칸마다 불이 따로 켜져 보이면 충분.
def build_window():
    n = "M_FPG_Window"
    m = new_material(n)
    color = vec(m, "Color", (0.1, 0.14, 0.18, 1), -800, 0)
    win = vec(m, "WindowColor", (1.0, 0.78, 0.45, 1), -800, 120)
    strength = scal(m, "WindowStrength", 2.5, -800, 240)
    lit_ratio = scal(m, "LitRatio", 0.35, -800, 300)
    panel = scal(m, "PanelVariation", 1.0, -800, 340)   # 칸마다 밝기 차 — 랜드마크 매끈한 유리는 낮춤 (D-26)
    wp = node(m, unreal.MaterialExpressionWorldPosition, -800, 380)
    nws = node(m, unreal.MaterialExpressionVertexNormalWS, -800, 480)
    depth = node(m, unreal.MaterialExpressionPixelDepth, -800, 560)
    base = custom(m, HASH + """
float3 an = abs(N);
float u = (an.x > an.y) ? WP.y : WP.x;
float2 id = floor(float2(u / 160.0, WP.z / 360.0));
float v = fpg_h(id * 0.37 + floor(WP.xy / 1700.0));
return C * (1.0 + (v - 0.5) * 0.5 * P);
""" + UNHASH, [("C", color, ""), ("WP", wp, ""), ("N", nws, ""), ("P", panel, "")], F3, -350, 0)
    emis = custom(m, HASH + """
float3 an = abs(N);
float u = (an.x > an.y) ? WP.y : WP.x;
float2 id = floor(float2(u / 160.0, WP.z / 360.0)) + floor(WP.xy / 1700.0) * 13.0;
float h = fpg_h(id);
float lit = step(h, R) * (0.55 + 0.45 * frac(h * 7.13));
float fade = saturate(1 - (D - 150000.0) / 300000.0);
return W * S * lerp(R * 0.12, lit, fade) * step(an.z, 0.6);
""" + UNHASH, [("WP", wp, ""), ("N", nws, ""), ("D", depth, ""), ("W", win, ""), ("S", strength, ""), ("R", lit_ratio, "")], F3, -350, 250)
    MEL.connect_material_property(base, "", MP.MP_BASE_COLOR)
    MEL.connect_material_property(emis, "", MP.MP_EMISSIVE_COLOR)
    MEL.connect_material_property(custom(m, "return 0.12;", [], F1, -350, 450), "", MP.MP_ROUGHNESS)
    MEL.connect_material_property(custom(m, "return 0.35;", [], F1, -350, 520), "", MP.MP_METALLIC)
    MEL.connect_material_property(custom(m, "return 0.9;", [], F1, -350, 590), "", MP.MP_SPECULAR)
    finish(m, n)


# ── M_FPG_AircraftTex — 실사화 기체 (D-38). Blender 에서 구운 텍스처 + 도장·팀 색 바꾸기 ──
# 3D 뷰어 시안(viewer_tpl4.html)과 같은 식: 구운 BaseColor 의 밝기 비율 q = lum / RefLum 을 0.4~1.6 으로 묶어
# 고른 색(PaintColor, 선형)에 곱합니다 → 패널선·때 자국은 살고 색만 바뀝니다. q 가 1.9 를 넘는 밝은 글씨(꼬리 번호)는 원래 색을 거의 유지.
# PaintOn = 0 이면 텍스처 그대로. Body·Wing 슬롯은 개인 도장, Accent 슬롯은 팀전일 때 팀 색에 씁니다.
def tex_param(m, name, default_path, sampler, x, y):
    e = MEL.create_material_expression(m, unreal.MaterialExpressionTextureSampleParameter2D, x, y)
    e.set_editor_property("parameter_name", name)
    e.set_editor_property("texture", unreal.load_asset(default_path))
    e.set_editor_property("sampler_type", sampler)
    return e


def build_aircraft_tex():
    n = "M_FPG_AircraftTex"
    m = new_material(n)
    ST = unreal.MaterialSamplerType
    bc = tex_param(m, "BaseColorTex", "/Engine/EngineResources/DefaultTexture", ST.SAMPLERTYPE_COLOR, -900, 0)
    # 기본 텍스처의 압축 형식이 샘플러와 맞아야 컴파일됩니다 (WhiteSquareTexture 는 Color 라 Linear Grayscale 에서 실패).
    # 가져온 기체 거칠기 텍스처(TC_GRAYSCALE · sRGB 끔)가 있으면 그것을 기본값으로, 없으면 Color 샘플러로.
    rough_default = "/Game/FPG/Textures/Aircraft/T_FPG_AC_AIRCRAFT_FALCON_Roughness"
    if EAL.does_asset_exist(rough_default):
        rg = tex_param(m, "RoughnessTex", rough_default, ST.SAMPLERTYPE_LINEAR_GRAYSCALE, -900, 260)
    else:
        unreal.log_warning("FPG materials: 기체 거칠기 텍스처 없음 — make_aircraft.ps1 임포트 뒤 다시 실행하세요")
        rg = tex_param(m, "RoughnessTex", "/Engine/EngineResources/WhiteSquareTexture", ST.SAMPLERTYPE_COLOR, -900, 260)
    nm = tex_param(m, "NormalTex", "/Engine/EngineMaterials/DefaultNormal", ST.SAMPLERTYPE_NORMAL, -900, 520)
    paint = vec(m, "PaintColor", (0.2, 0.2, 0.2, 1), -900, -260)
    on = scal(m, "PaintOn", 0.0, -900, -160)
    ref = scal(m, "RefLum", 0.25, -900, -100)
    metal = scal(m, "Metallic", 0.05, -900, 760)
    rmul = scal(m, "RoughnessScale", 1.0, -900, 820)
    spec = scal(m, "Specular", 0.5, -900, 880)
    rim = vec(m, "RimColor", (0, 0, 0, 1), -900, 960)
    rim_pow = scal(m, "RimPower", 5.0, -900, 1080)

    base = custom(m, """
float l = dot(B, float3(0.2126, 0.7152, 0.0722));
float q = l / max(Ref, 0.02);
float3 c = P * clamp(q, 0.4, 1.6);
c = q > 1.9 ? lerp(c, B, 0.8) : c;
return lerp(B, c, step(0.5, On));
""", [("B", bc, "RGB"), ("P", paint, ""), ("On", on, ""), ("Ref", ref, "")], F3, -400, 0)
    rgh = custom(m, "return saturate(R * S);", [("R", rg, "R"), ("S", rmul, "")], F1, -400, 260)
    MEL.connect_material_property(base, "", MP.MP_BASE_COLOR)
    MEL.connect_material_property(rgh, "", MP.MP_ROUGHNESS)
    MEL.connect_material_property(nm, "RGB", MP.MP_NORMAL)
    MEL.connect_material_property(metal, "", MP.MP_METALLIC)
    MEL.connect_material_property(spec, "", MP.MP_SPECULAR)
    fres = node(m, unreal.MaterialExpressionFresnel, -400, 960)
    MEL.connect_material_expressions(rim_pow, "", fres, "ExponentIn")
    em = custom(m, "return Rm * F;", [("Rm", rim, ""), ("F", fres, "")], F3, -200, 960)
    MEL.connect_material_property(em, "", MP.MP_EMISSIVE_COLOR)
    finish(m, n)


ONLY = [s.strip().lower() for s in os.environ.get("FPG_MAT_ONLY", "").split(",") if s.strip()]



# ── 폭발·연기 (2026-12-14, D-67) ───────────────────────────────────────────────
# 구 메시 한 개로 "덩어리진 불덩이 · 뭉게 연기" 를 흉내 냅니다 (텍스처·나이아가라 없이).
# 가장자리는 잡음으로 뜯어 공 윤곽이 안 보이게, 잡음은 물체 기준이라 커져도 무늬가 같이 커집니다.
BLOB = """
float3 d = (WP - APos) / max(R, 1.0);
float3 Nn = normalize(N);
// 길게 늘인 연기(Axis ≠ 0)는 길이 방향을 빼고 단면만 봄 — 양끝이 흐려져 점선처럼 끊기던 것 방지
float3 Np = dot(AX.xyz, AX.xyz) > 0.01 ? normalize(Nn - AX.xyz * dot(Nn, AX.xyz) + 1e-4) : Nn;
float f = saturate(dot(Np, normalize(V)));
float n1 = fpg_vn(d.xy * 2.3 + float2(S, T * 0.35));
float n2 = fpg_vn(d.yz * 4.7 + float2(T * 0.6, S * 1.3));
float n3 = fpg_vn(d.zx * 9.1 + float2(S * 2.1, -T * 0.9));
float n = smoothstep(0.12, 0.88, n1 * 0.55 + n2 * 0.3 + n3 * 0.15);
float r = sqrt(saturate(1.0 - f * f));   // 화면에서 본 중심(0) ~ 윤곽(1) — 윤곽을 잡음으로 흐려 공 모양을 숨김
"""


def _blob_inputs(m, x=-900):
    wp = node(m, unreal.MaterialExpressionWorldPosition, x, 400)
    op = node(m, unreal.MaterialExpressionActorPositionWS, x, 480)   # 물체 위치 (FX 메시는 액터 원점에 붙음)
    r = node(m, unreal.MaterialExpressionObjectRadius, x, 560)
    nrm = node(m, unreal.MaterialExpressionVertexNormalWS, x, 640)
    cam = node(m, unreal.MaterialExpressionCameraVectorWS, x, 720)
    t = node(m, unreal.MaterialExpressionTime, x, 800)
    ax = vec(m, "Axis", (0, 0, 0, 0), x, 880)   # 길게 늘인 연기의 길이 방향 (월드, 0 = 보통 뭉치)
    return [("AX", ax, ""), ("WP", wp, ""), ("APos", op, ""), ("R", r, ""), ("N", nrm, ""), ("V", cam, ""), ("T", t, "")]


# M_FPG_Fireball — 불덩이: 가운데 흰노랑 → 주황 → 검붉음 → 그을음. Age(0~1) 가 오를수록 식어 검은 연기가 됨.
# 파라미터: Age · Heat(밝기, HDR) · Opacity · Seed
def build_fireball():
    n = "M_FPG_Fireball"
    m = new_material(n)
    m.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    m.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    age = scal(m, "Age", 0.0, -900, 0)
    heat = scal(m, "Heat", 8.0, -900, 80)
    opa = scal(m, "Opacity", 1.0, -900, 160)
    seed = scal(m, "Seed", 0.0, -900, 240)
    ins = _blob_inputs(m)
    common = [("A", age, ""), ("H", heat, ""), ("Opac", opa, ""), ("S", seed, "")] + ins
    em = custom(m, HASH + VNOISE + BLOB + """
float temp = saturate((1.0 - r * 1.05) * (1.25 - A * 1.45) + (n - 0.5) * 1.0);
float3 fire = lerp(float3(0.85, 0.10, 0.02), float3(1.0, 0.42, 0.07), smoothstep(0.12, 0.45, temp));
fire = lerp(fire, float3(1.0, 0.80, 0.45), smoothstep(0.5, 0.8, temp));
fire = lerp(fire, float3(1.0, 0.97, 0.88), smoothstep(0.82, 1.0, temp));
float glow = smoothstep(0.06, 0.32, temp);
float3 soot = float3(0.055, 0.05, 0.045) * (0.55 + 0.9 * n) * (0.8 + 0.4 * saturate(d.z * 0.5 + 0.5));
return lerp(soot, fire * H * (0.35 + 1.8 * temp * temp), glow);
""" + UNVNOISE + UNHASH, common, F3, -400, 0)
    op = custom(m, HASH + VNOISE + BLOB + """
float dens = (1.0 - smoothstep(0.3, 1.0, r + (n - 0.5) * 0.6 + A * 0.12)) * (1.0 - smoothstep(0.78, 1.0, r));
return saturate(dens * Opac);
""" + UNVNOISE + UNHASH, common, F1, -400, 250)
    MEL.connect_material_property(em, "", MP.MP_EMISSIVE_COLOR)
    MEL.connect_material_property(op, "", MP.MP_OPACITY)
    finish(m, n)


# M_FPG_Smoke — 뭉게 연기 (조명 받는 반투명): 위가 밝고 아래가 어둡게, 가장자리 잡음.
# 파라미터: Color(rgb 색, A 불투명도) · Glow(아래쪽 불빛 HDR, 불타는 파편 연기용) · Seed
def build_smoke():
    n = "M_FPG_Smoke"
    m = new_material(n)
    m.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    m.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
    color = vec(m, "Color", (0.6, 0.6, 0.62, 0.6), -900, 0)
    glow = vec(m, "Glow", (0, 0, 0, 1), -900, 120)
    seed = scal(m, "Seed", 0.0, -900, 240)
    ins = _blob_inputs(m)
    common = [("C", color, ""), ("CA", color, "A"), ("G", glow, ""), ("S", seed, "")] + ins
    base = custom(m, HASH + VNOISE + BLOB + """
return C.rgb * (0.5 + 0.5 * saturate(d.z * 0.6 + 0.5)) * (0.75 + 0.5 * n);
""" + UNVNOISE + UNHASH, common, F3, -400, 0)
    em = custom(m, HASH + VNOISE + BLOB + """
return G.rgb * (0.6 + 0.6 * saturate(0.6 - d.z * 0.6)) * (0.6 + 0.6 * n);
""" + UNVNOISE + UNHASH, common, F3, -400, 150)
    op = custom(m, HASH + VNOISE + BLOB + """
float dens = (1.0 - smoothstep(0.05, 1.0, r + (n - 0.5) * 1.05)) * (1.0 - smoothstep(0.75, 1.0, r)) * (0.65 + 0.5 * n);
return saturate(dens * CA);
""" + UNVNOISE + UNHASH, common, F1, -400, 300)
    rough = node(m, unreal.MaterialExpressionConstant, -400, 420)
    rough.set_editor_property("r", 1.0)
    spec = node(m, unreal.MaterialExpressionConstant, -400, 480)
    spec.set_editor_property("r", 0.0)
    MEL.connect_material_property(base, "", MP.MP_BASE_COLOR)
    MEL.connect_material_property(em, "", MP.MP_EMISSIVE_COLOR)
    MEL.connect_material_property(op, "", MP.MP_OPACITY)
    MEL.connect_material_property(rough, "", MP.MP_ROUGHNESS)
    MEL.connect_material_property(spec, "", MP.MP_SPECULAR)
    finish(m, n)


def main():
    if not EAL.does_directory_exist(PATH):
        EAL.make_directory(PATH)
    for build in (build_surface, build_aircraft, build_aircraft_tex, build_glow, build_glass, build_flame, build_fireball, build_smoke, build_water, build_terrain, build_ground, build_building,
                  build_facade, build_window, build_foliage):
        # FPG_MAT_ONLY=flame,glow — 일부만 다시 만들기 (나머지 .uasset 을 건드리지 않음)
        if ONLY and build.__name__[len("build_"):] not in ONLY:
            continue
        build()
    unreal.log("FPG materials: all done")


main()
