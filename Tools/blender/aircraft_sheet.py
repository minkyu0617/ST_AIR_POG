"""
FPG 전투기 설계도풍 시안 시트 (D-60, Blender 5.x) — make_aircraft_real.py --sheet 에서 부릅니다.

정면·후면·측면·상면·하면 정사영 + 3/4 투시 한 장을 투명 배경으로 렌더한 뒤
Pillow 로 어두운 설계도 판 위에 배치합니다. 결과: <출력폴더>/_web/_sheet_<ID>.png

문구 규칙: 게임 제목·실존 회사·실존 기체 이름은 넣지 않습니다. 표시 이름(HALCYON 등)과 우리 데이터만 씁니다.
"""
import csv
import math
import os

import bpy
from mathutils import Euler, Vector

import make_aircraft as A

DISPLAY = {   # D-33 표시 이름 · 역할 (D-38 세대)
    "AIRCRAFT_FALCON": ("HALCYON", "균형형 다목적 전투기"),
    "AIRCRAFT_DART": ("STILETTO", "고속 요격 전투기"),
    "AIRCRAFT_BASTION": ("BULWARK", "대형 폭격 전투기"),
    "AIRCRAFT_SENTINEL": ("SENTINEL", "틸트로터 정찰기"),
    "AIRCRAFT_WHISPER": ("MANTIS", "선회 특화 전투기"),
    "AIRCRAFT_COMET": ("NOVA", "부스트 특화 전투기"),
    "AIRCRAFT_VEX": ("BRAVADO", "돌격형 전투기"),
    "AIRCRAFT_ZENITH": ("SOLSTICE", "고고도 전투기"),
    "AIRCRAFT_PHANTOM": ("NOCTURNE", "전익 스텔스기"),
    "AIRCRAFT_ARSENAL": ("WARDEN", "미사일 캐리어"),
    "AIRCRAFT_RAPTOR": ("SERAPH", "제공 전투기"),
}
STATS = [("Speed", "속도"), ("Accel", "가속"), ("Turn", "선회"), ("Durability", "내구"), ("BoostPower", "부스트")]
BG0, BG1 = (30, 33, 37), (14, 16, 19)
INK, DIM, ORANGE = (222, 226, 230), (128, 136, 144), (226, 122, 50)


def _stats(sid):
    p = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "Config", "DataTables", "DT_Aircraft.csv")
    try:
        with open(p, encoding="utf-8-sig") as f:
            for row in csv.DictReader(f):
                if row["Id"] == sid:
                    return {k: int(float(row[k])) for k, _ in STATS}
    except (OSError, KeyError, ValueError):
        pass
    return None


def _glow(sid):
    """노즐 안쪽 주황 발광 원판 (시트 렌더 전용 — 게임은 FPGAircraftBody 불꽃을 씀)."""
    sp = A.SPEC[sid]
    F = A.Frame(sp)
    R = F.d(max(d for d, _ in sp["fus"]))
    xn = F.x(sp["nozy"])
    m = bpy.data.materials.new("Glow")
    m.use_nodes = True
    nt = m.node_tree
    nt.nodes.clear()
    e = nt.nodes.new("ShaderNodeEmission")
    e.inputs["Color"].default_value = (1.0, 0.42, 0.12, 1)
    e.inputs["Strength"].default_value = 18.0
    o = nt.nodes.new("ShaderNodeOutputMaterial")
    nt.links.new(e.outputs[0], o.inputs[0])
    spots = [(xn, F.d(dx), zr * R, r) for dx, zr, r in sp["noz"]]
    spots += [(F.x(y), side * F.d(dx), F.d(z), r) for dx, y, z, r in sp.get("glow", []) for side in ((1, -1) if dx else (1,))]     # 등 위 엔진
    for gx, gy, gz, r in spots:
        bpy.ops.mesh.primitive_circle_add(vertices=24, radius=r * 0.7, fill_type="NGON",
                                          location=(gx + 0.45, gy, gz), rotation=(0, math.radians(90), 0))
        if sp.get("square_noz"):      # 납작한 노즐 안에 들어가게
            bpy.context.object.scale = (0.45, 1.2, 1)
        bpy.context.object.data.materials.append(m)


def _cam(name, loc, rot, ortho=None, lens=50):
    c = bpy.data.objects.new(name, bpy.data.cameras.new(name))
    bpy.context.scene.collection.objects.link(c)
    c.location = loc
    c.rotation_euler = rot
    if ortho:
        c.data.type = "ORTHO"
        c.data.ortho_scale = ortho
    else:
        c.data.lens = lens
    c.data.clip_end = 2000
    return c


def _look(loc, target):
    d = Vector(target) - Vector(loc)
    return d.to_track_quat("-Z", "Y").to_euler()


def render_views(o, sid, out_dir):
    for ob in list(bpy.data.objects):
        if ob is not o:
            bpy.data.objects.remove(ob, do_unlink=True)
    sc = bpy.context.scene
    sc.render.engine = "CYCLES"
    sc.cycles.device = "CPU"
    sc.cycles.samples = 40
    sc.cycles.use_denoising = True
    sc.render.film_transparent = True
    sc.view_settings.view_transform = "AgX"
    sc.view_settings.look = "AgX - Medium High Contrast"
    sc.view_settings.exposure = 0.3
    w = bpy.data.worlds.new("Studio")
    w.use_nodes = True
    bg = w.node_tree.nodes["Background"]
    bg.inputs[0].default_value = (0.16, 0.17, 0.18, 1)
    bg.inputs[1].default_value = 1.0
    sc.world = w
    for name, energy, rot in (("Key", 3.2, (50, 0, 35)), ("Rim", 2.2, (-60, 0, 200)), ("Fill", 0.8, (120, 0, -40)), ("Side", 1.6, (80, 0, 0)), ("Under", 0.6, (180, 0, 0))):
        ld = bpy.data.lights.new(name, "SUN")
        ld.energy = energy
        ld.angle = math.radians(3)
        lo = bpy.data.objects.new(name, ld)
        lo.rotation_euler = [math.radians(a) for a in rot]
        sc.collection.objects.link(lo)
    _glow(sid)

    dims = o.dimensions
    big = max(dims.x, dims.y) * 1.06
    far = 200
    views = {   # 이름: (위치, 회전, 정사영 폭, 해상도)
        "side": ((0, -far, 0), Euler((math.radians(90), 0, 0)), dims.x * 1.06, (1800, 700)),
        "front": ((far, 0, 0), Euler((math.radians(90), 0, math.radians(90))), dims.y * 1.06, (1400, 600)),
        "rear": ((-far, 0, 0), Euler((math.radians(90), 0, math.radians(-90))), dims.y * 1.06, (1400, 600)),
        "top": ((0, 0, far), Euler((0, 0, 0)), big, (1600, 1300)),
        "bottom": ((0, 0, -far), Euler((math.radians(180), 0, 0)), big, (1600, 1300)),
    }
    shots = {}
    for name, (loc, rot, ortho, res) in views.items():
        sc.camera = _cam("C_" + name, loc, rot, ortho)
        sc.render.resolution_x, sc.render.resolution_y = res
        p = os.path.join(out_dir, f"_sheet_{sid}_{name}.png")
        sc.render.filepath = p
        bpy.ops.render.render(write_still=True)
        shots[name] = p
    Lm = max(dims.x, dims.y * 1.2)
    hero = (Lm * 0.95, -Lm * 0.85, Lm * 0.38)
    sc.camera = _cam("C_hero", hero, _look(hero, (0.4, 0, -0.3)), lens=55 * min(1.0, 0.56 * Lm / dims.y))      # 날개가 넓은 기체도 화면 안에
    sc.render.resolution_x, sc.render.resolution_y = 2000, 1250
    p = os.path.join(out_dir, f"_sheet_{sid}_hero.png")
    sc.render.filepath = p
    bpy.ops.render.render(write_still=True)
    shots["hero"] = p
    return shots, dims


def render_shape(o, sid, out_dir):
    """형상 확인용: 워크벤치로 몇 초 만에 네 면 + 뒤 3/4 + 앞 3/4."""
    for ob in list(bpy.data.objects):
        if ob is not o:
            bpy.data.objects.remove(ob, do_unlink=True)
    sc = bpy.context.scene
    sc.render.engine = "BLENDER_WORKBENCH"
    sc.display.shading.light = "STUDIO"
    sc.display.shading.show_cavity = True
    sc.display.shading.color_type = "SINGLE"
    sc.render.resolution_x, sc.render.resolution_y = 1000, 600
    d = max(o.dimensions.x, o.dimensions.y) * 1.06
    f = 200
    r = math.radians
    for name, loc, rot, orth in (
            ("side", (0, -f, 0), Euler((r(90), 0, 0)), d), ("front", (f, 0, 0), Euler((r(90), 0, r(90))), d),
            ("rear", (-f, 0, 0), Euler((r(90), 0, r(-90))), d), ("top", (0, 0, f), Euler((0, 0, 0)), d * 1.2)):
        sc.camera = _cam("S_" + name, loc, rot, orth)
        sc.render.filepath = os.path.join(out_dir, f"_shape_{sid}_{name}.png")
        bpy.ops.render.render(write_still=True)
    for name, loc in (("hero", (d, -d * 0.9, d * 0.4)), ("rear34", (-d * 1.1, -d * 0.6, d * 0.35))):
        sc.camera = _cam("S_" + name, loc, _look(loc, (0, 0, 0)), lens=50)
        sc.render.filepath = os.path.join(out_dir, f"_shape_{sid}_{name}.png")
        bpy.ops.render.render(write_still=True)


def compose(sid, shots, dims, out_dir, scale):
    try:
        from PIL import Image, ImageDraw, ImageFont, ImageFilter
    except ImportError:
        import site, sys
        sys.path.append(site.getusersitepackages())
        from PIL import Image, ImageDraw, ImageFont, ImageFilter
    W, H = 2560, 1440
    im = Image.new("RGB", (W, H))
    px = im.load()
    for y in range(H):        # 세로 그라데이션 + 가장자리 비네트
        t = y / H
        row = tuple(int(BG0[i] * (1 - t) + BG1[i] * t) for i in range(3))
        for x in range(W):
            px[x, y] = row
    d = ImageDraw.Draw(im, "RGBA")
    for x in range(0, W, 64):
        d.line([(x, 0), (x, H)], fill=(255, 255, 255, 9))
    for y in range(0, H, 64):
        d.line([(0, y), (W, y)], fill=(255, 255, 255, 9))

    fonts = {"b": ["C:/Windows/Fonts/malgunbd.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"],
             "r": ["C:/Windows/Fonts/malgun.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"]}

    def font(kind, size):
        f = next((f for f in fonts[kind] if os.path.exists(f)), None)
        return ImageFont.truetype(f, size) if f else ImageFont.load_default()

    def frame(box, title, sub=None):
        x0, y0, x1, y1 = box
        d.rectangle(box, outline=(255, 255, 255, 34), width=2)
        for cx, cy, sx, sy in ((x0, y0, 1, 1), (x1, y0, -1, 1), (x0, y1, 1, -1), (x1, y1, -1, -1)):
            d.line([(cx, cy), (cx + 28 * sx, cy)], fill=(*ORANGE, 220), width=3)
            d.line([(cx, cy), (cx, cy + 28 * sy)], fill=(*ORANGE, 220), width=3)
        d.text((x0 + 22, y0 + 14), title, font=font("b", 34), fill=INK)
        if sub:
            tw = d.textlength(title, font=font("b", 34))
            d.text((x0 + 36 + tw, y0 + 26), sub, font=font("r", 20), fill=DIM)

    def place(name, box, pad=40, top=64):
        src = Image.open(shots[name]).convert("RGBA")
        bb = src.getbbox()
        if not bb:
            return
        src = src.crop(bb)
        x0, y0, x1, y1 = box
        bw, bh = x1 - x0 - pad * 2, y1 - y0 - pad - top
        k = min(bw / src.width, bh / src.height)
        src = src.resize((max(1, int(src.width * k)), max(1, int(src.height * k))), Image.LANCZOS)
        sh = Image.new("RGBA", src.size, (0, 0, 0, 0))
        sh.putalpha(src.getchannel("A").point(lambda a: int(a * 0.55)))
        sh = sh.filter(ImageFilter.GaussianBlur(18))
        ox = x0 + pad + (bw - src.width) // 2
        oy = y0 + top + (bh - src.height) // 2
        im.paste(sh, (ox + 10, oy + 22), sh)
        im.paste(src, (ox, oy), src)

    name, role = DISPLAY.get(sid, (sid, ""))
    L, S, Hh = dims.x * scale, dims.y * scale, dims.z * scale
    # 배치: 위 왼쪽 제목·정면·후면 / 위 오른쪽 3/4 / 아래 왼쪽 측면 / 아래 가운데 상면 / 아래 오른쪽 하면
    M = 36
    title_box = (M, M, 900, 300)
    front_box = (M, 320, 900, 620)
    rear_box = (M, 640, 900, 900)
    hero_box = (920, M, W - M, 900)
    side_box = (M, 920, 1100, H - M)
    top_box = (1120, 920, 1830, H - M)
    bot_box = (1850, 920, W - M, H - M)

    x0, y0, x1, y1 = title_box
    d.rectangle(title_box, outline=(255, 255, 255, 34), width=2)
    d.text((x0 + 30, y0 + 22), name, font=font("b", 92), fill=INK)
    d.text((x0 + 34, y0 + 132), role, font=font("r", 30), fill=ORANGE)
    d.text((x0 + 34, y0 + 178), f"길이 {L:.1f} m   ·   날개폭 {S:.1f} m   ·   높이 {Hh:.1f} m", font=font("r", 24), fill=DIM)
    st = _stats(sid)
    if st:
        f = font("r", 18)
        for i, (k, label) in enumerate(STATS):
            cx = x0 + 34 + i * 165
            d.text((cx, y0 + 222), f"{label} {st[k]}", font=f, fill=INK)
            d.rectangle((cx, y0 + 250, cx + 140, y0 + 256), fill=(255, 255, 255, 30))
            d.rectangle((cx, y0 + 250, cx + int(140 * min(1.0, st[k] / 40)), y0 + 256), fill=(*ORANGE, 230))

    frame(front_box, "FRONT", "정면")
    place("front", front_box, pad=30, top=56)
    frame(rear_box, "REAR", "후면")
    place("rear", rear_box, pad=30, top=56)
    frame(hero_box, "PERSPECTIVE", "3/4 투시")
    place("hero", hero_box, pad=50, top=70)
    frame(side_box, "SIDE", f"측면 · 길이 {L:.1f} m")
    place("side", side_box, pad=40, top=60)
    frame(top_box, "TOP", f"상면 · 날개폭 {S:.1f} m")
    place("top", top_box, pad=30, top=60)
    frame(bot_box, "BOTTOM", "하면")
    place("bottom", bot_box, pad=30, top=60)
    d.text((W - M - 520, H - M + 4), "디자인 시안 v4 · 무광 건메탈 / 주황 정비 표식", font=font("r", 18), fill=DIM)

    p = os.path.join(out_dir, f"_sheet_{sid}.png")
    im.save(p)
    for v in shots.values():
        try:
            os.remove(v)
        except OSError:
            pass
    print("FPG sheet:", p)
    return p


def render_sheet(o, sid, out_dir):
    os.makedirs(out_dir, exist_ok=True)
    shots, dims = render_views(o, sid, out_dir)
    return compose(sid, shots, dims, out_dir, A.EXPORT_SCALE)
