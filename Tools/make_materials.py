"""FPG 재질 라이브러리 생성 — Tools/make_materials.ps1 이 언리얼 에디터 커맨드릿으로 실행합니다.

/Game/FPG/Materials 아래 재질을 (다시) 만듭니다. 손으로 고친 재질이 있으면 덮어쓰므로,
재질을 바꾸려면 이 파일을 고치고 다시 돌리십시오 (재질 그래프의 원본 = 이 스크립트).

모든 재질은 인스턴스 메시(ISM)에서도 쓸 수 있게 사용 플래그를 켭니다.
엔진 EmissiveMeshMaterial 은 이 플래그가 없어 인스턴스에서 검은 점이 됐습니다 (docs/06 §6.9).

C++ 쪽 접근: Source/FPG/Core/Visual/FPGMaterials.h — 에셋이 없으면 엔진 기본 재질로 되돌아갑니다.
파라미터 이름 "Color" 는 기존 코드(BasicShapeMaterial 시절)와 호환되도록 그대로 씁니다.
"""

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


# ── M_FPG_Water — 강·바다. 하늘이 비치도록 낮은 거칠기 + 시간에 따라 흐르는 잔물결 ──
def build_water():
    n = "M_FPG_Water"
    m = new_material(n)
    deep = vec(m, "Color", (0.015, 0.05, 0.08, 1), -700, 0)
    shallow = vec(m, "ShallowColor", (0.07, 0.15, 0.19, 1), -700, 150)   # 2026-12-03 채도 낮춤 — 청록 수영장처럼 보였습니다
    wp = node(m, unreal.MaterialExpressionWorldPosition, -700, 300)
    t = node(m, unreal.MaterialExpressionTime, -700, 420)
    fres = node(m, unreal.MaterialExpressionFresnel, -700, 520)
    base = custom(m, "return lerp(D, S, saturate(F * 1.4));",
                  [("D", deep, ""), ("S", shallow, ""), ("F", fres, "")], F3, -300, 0)
    depth = node(m, unreal.MaterialExpressionPixelDepth, -700, 620)
    # 축과 어긋난 네 방향의 물결 합 — 축 정렬 사인파는 멀리서 바둑판 무늬가 됐습니다 (2026-12-02 촬영).
    # 멀어질수록 잔물결을 줄여 지평선 쪽 반복 무늬(모아레)를 없앱니다.
    nrm = custom(m, """
float2 p = WP.xy / 100.0;
float fade = saturate(1.0 - D / 350000.0);
float2 d1 = float2(0.83, 0.55), d2 = float2(-0.38, 0.92), d3 = float2(0.21, -0.98), d4 = float2(-0.9, -0.43);
float w1 = dot(p, d1) * 0.043 + T * 1.1;
float w2 = dot(p, d2) * 0.067 - T * 1.4;
float w3 = dot(p, d3) * 0.131 + T * 2.0;
float w4 = dot(p, d4) * 0.213 - T * 2.6;
float2 g = d1 * cos(w1) + d2 * cos(w2) * 0.7 + d3 * cos(w3) * 0.45 + d4 * cos(w4) * 0.3;
return normalize(float3(g * 0.07 * fade, 1.0));
""", [("WP", wp, ""), ("T", t, ""), ("D", depth, "")], F3, -300, 300)
    MEL.connect_material_property(base, "", MP.MP_BASE_COLOR)
    MEL.connect_material_property(nrm, "", MP.MP_NORMAL)
    MEL.connect_material_property(scal(m, "Roughness", 0.06, -300, 500), "", MP.MP_ROUGHNESS)
    MEL.connect_material_property(scal(m, "Specular", 0.9, -300, 560), "", MP.MP_SPECULAR)
    finish(m, n)


# ── M_FPG_Ground — 지면. 큰 얼룩 + 도로 격자(가까울 때만) ─────────────────────
def build_ground():
    n = "M_FPG_Ground"
    m = new_material(n)
    color = vec(m, "Color", (0.25, 0.27, 0.25, 1), -700, 0)
    wp = node(m, unreal.MaterialExpressionWorldPosition, -700, 150)
    depth = node(m, unreal.MaterialExpressionPixelDepth, -700, 300)
    grid = scal(m, "GridMeters", 160.0, -700, 400)
    base = custom(m, HASH + """
float2 p = WP.xy / 100.0;
float2 c = p / 900.0; float2 i = floor(c); float2 f = frac(c); f = f * f * (3 - 2 * f);
float v = lerp(lerp(fpg_h(i), fpg_h(i + float2(1, 0)), f.x), lerp(fpg_h(i + float2(0, 1)), fpg_h(i + 1), f.x), f.y);
float2 c2 = p / 140.0; float2 i2 = floor(c2); float2 f2 = frac(c2); f2 = f2 * f2 * (3 - 2 * f2);
float v2 = lerp(lerp(fpg_h(i2), fpg_h(i2 + float2(1, 0)), f2.x), lerp(fpg_h(i2 + float2(0, 1)), fpg_h(i2 + 1), f2.x), f2.y);
float tint = 0.82 + 0.26 * v + 0.10 * v2;
float2 g = abs(frac(p / G) - 0.5);
float road = 1 - step(0.035, min(g.x, g.y));
float fade = saturate(1 - (D - 120000.0) / 250000.0);
return C * tint * (1 - 0.35 * road * fade);
""" + UNHASH, [("C", color, ""), ("WP", wp, ""), ("D", depth, ""), ("G", grid, "")], F3, -300, 0)
    MEL.connect_material_property(base, "", MP.MP_BASE_COLOR)
    MEL.connect_material_property(scal(m, "Roughness", 0.92, -300, 300), "", MP.MP_ROUGHNESS)
    finish(m, n)


# ── M_FPG_Building — 건물. 층·창문 무늬 + 건물별 밝기 차 + 아래로 갈수록 어둡게 ─────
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

    # 창문 칸: 가로 3.2 m · 층 4.2 m. 지붕(위를 보는 면)에는 창문 없음.
    win_mask = HASH + """
float3 an = abs(N);
if (an.z > 0.6) return 0;
float u = (an.x > an.y) ? WP.y : WP.x;
float2 cell = float2(u / 320.0, WP.z / 420.0);
float2 f = frac(cell);
return step(0.24, f.x) * step(f.x, 0.76) * step(0.3, f.y) * step(f.y, 0.78);
""" + UNHASH
    mask = custom(m, win_mask, [("WP", wp, ""), ("N", nws, "")], F1, -450, 400)

    base = custom(m, HASH + """
float b = 0.78 + 0.4 * fpg_h(floor(WP.xy / 1700.0));
float h = pow(saturate(WP.z / 25000.0), 0.45);
float fade = saturate(1 - (D - 150000.0) / 300000.0);
return C * b * lerp(0.55, 1.08, h) * (1 - 0.28 * M * fade);
""" + UNHASH, [("C", color, ""), ("WP", wp, ""), ("M", mask, ""), ("D", depth, "")], F3, -150, 0)

    emis = custom(m, HASH + """
float3 an = abs(N);
float u = (an.x > an.y) ? WP.y : WP.x;
float2 id = floor(float2(u / 320.0, WP.z / 420.0)) + floor(WP.xy / 1700.0) * 13.0;
float h = fpg_h(id);
float lit = step(h, R) * (0.55 + 0.45 * frac(h * 7.13));
float fade = saturate(1 - (D - 150000.0) / 300000.0);
float avg = R * 0.1;
return W * S * lerp(avg * step(an.z, 0.6), M * lit, fade);
""" + UNHASH, [("WP", wp, ""), ("N", nws, ""), ("M", mask, ""), ("D", depth, ""),
      ("W", win, ""), ("S", strength, ""), ("R", lit_ratio, "")], F3, -150, 300)

    MEL.connect_material_property(base, "", MP.MP_BASE_COLOR)
    MEL.connect_material_property(emis, "", MP.MP_EMISSIVE_COLOR)
    MEL.connect_material_property(scal(m, "Roughness", 0.45, -150, 520), "", MP.MP_ROUGHNESS)
    MEL.connect_material_property(scal(m, "Metallic", 0.15, -150, 580), "", MP.MP_METALLIC)
    finish(m, n)


def main():
    if not EAL.does_directory_exist(PATH):
        EAL.make_directory(PATH)
    for build in (build_surface, build_aircraft, build_glow, build_glass, build_water, build_ground, build_building):
        build()
    unreal.log("FPG materials: all done")


main()
