"""
시나리오 인물 3D 회전 확인 페이지용 프레임 만들기 (2026-12-08, D-45 3차).

capture_pilots_mh.ps1 -Turn 24 가 찍은 Saved/Screenshots/FPG_Pilot_<콜사인>_turn_NN.png 를
줄여 인물마다 스프라이트 한 장 Saved/CastViewer/<콜사인>.jpg 로 붙이고, 인물 정보(cast.json)를 씁니다.
페이지 원본 Tools/metahuman/cast_viewer/index.html 을 Saved/CastViewer/ 로 복사합니다 (같은 폴더의 프레임·cast.json 을 읽음).
사용: py Tools/metahuman/make_cast_viewer.py
"""
import csv, json, os, shutil, sys
from PIL import Image

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
SHOTS = os.path.join(REPO, "Saved", "Screenshots")
OUT = os.path.join(REPO, "Saved", "CastViewer")
FW, FH, COLS = 400, 500, 6
ORDER = ["LANCER", "HALO", "MIRAGE", "WREN", "IRONSIDE", "DUKE", "BOULDER", "PATCH", "BELL", "GRIMM"]
TOKENS = {"{ALLY}": "HAWKS", "{RIVAL}": "EAGLES", "{ALLY_NATION}": "자유 연합", "{RIVAL_NATION}": "북방 동맹"}

src = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "make_cast_sheets.py"), encoding="utf-8").read()
ns = {}
exec(src[src.index("NOTES = {"):src.index("ORDER = list(NOTES)")], ns)
NOTES = ns["NOTES"]

rows = {}
with open(os.path.join(REPO, "Config", "DataTables", "DT_ScenarioCast.csv"), encoding="utf-8-sig") as f:
    for r in csv.DictReader(f):
        if r["Callsign"] in rows:
            continue
        t = r["Title"]
        for k, v in TOKENS.items():
            t = t.replace(k, v)
        rows[r["Callsign"]] = dict(name=r["Name"], title=t, color="#" + r["Color"])

cast = []
for cs in ORDER:
    # 프레임 24장을 6열 스프라이트 한 장으로 (파일 수를 줄여 올리기 쉽게)
    frames = []
    while os.path.exists(os.path.join(SHOTS, f"FPG_Pilot_{cs}_turn_{len(frames):02d}.png")):
        im = Image.open(os.path.join(SHOTS, f"FPG_Pilot_{cs}_turn_{len(frames):02d}.png")).convert("RGB")
        frames.append(im.resize((FW, FH), Image.LANCZOS))
    n = len(frames)
    if n:
        rows_n = (n + COLS - 1) // COLS
        sheet = Image.new("RGB", (FW * COLS, FH * rows_n))
        for k, im in enumerate(frames):
            sheet.paste(im, ((k % COLS) * FW, (k // COLS) * FH))
        sheet.save(os.path.join(OUT, f"{cs}.jpg"), quality=82)
    age, height, look, note = NOTES[cs]
    cast.append(dict(cs=cs, frames=n, cols=COLS, age=age, height=height, look=look, note=note, **rows[cs]))
    print(cs, n)
with open(os.path.join(OUT, "cast.json"), "w", encoding="utf-8") as f:
    json.dump(cast, f, ensure_ascii=False, indent=1)
shutil.copyfile(os.path.join(os.path.dirname(os.path.abspath(__file__)), "cast_viewer", "index.html"), os.path.join(OUT, "index.html"))
print("done ->", OUT)
