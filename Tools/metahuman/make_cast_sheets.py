"""
시나리오 인물 시안 카드 만들기 (2026-12-07, docs/14 D-45 · docs/21).

capture_pilots_mh.ps1 이 찍은 얼굴·전신 사진(Saved/Screenshots/FPG_Pilot_<콜사인>_face/_body.png)에
DT_ScenarioCast.csv 의 이름·직함·상징색과 아래 메모를 붙여 인물 카드와 한 장 모음을 만듭니다.
직함의 부대 토큰은 HAWKS 를 고른 경우로 풉니다 (docs/20 대본과 같음).

사용: py Tools/metahuman/make_cast_sheets.py [출력 폴더]   (기본 SourceArt/Characters/Scenario)
필요: Pillow, 맑은 고딕 (Windows)
"""
import csv
import os
import shutil
import sys

from PIL import Image, ImageDraw, ImageFont

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SHOTS = os.path.join(REPO, "Saved", "Screenshots")
OUT = sys.argv[1] if len(sys.argv) > 1 else os.path.join(REPO, "SourceArt", "Characters", "Scenario")
FONT = "C:/Windows/Fonts/malgun.ttf"
FONT_B = "C:/Windows/Fonts/malgunbd.ttf"

# 콜사인 → (나이·출신, 키, 외형 한 줄, 성격 한 줄). docs/21 §21.2 와 같게 유지.
NOTES = {
    "LANCER": ("25 · 미국", "188cm", "짧은 금발 · 넓고 각진 턱 · 넓은 어깨, 좁은 허리", "2군 말단에서 세계의 영웅까지 — 주인공"),
    "HALO": ("27", "170cm", "풀어 내린 긴 갈색 머리 · 갸름한 턱 · 날씬한 글래머", "잭의 교관. 잭 대신 미사일을 맞는다"),
    "IRONSIDE": ("52", "185cm", "반백 버즈 컷 · 짧은 수염 · 단단한 체격", "말수 적은 부대장. 잭 대신 사격을 맞는다"),
    "DUKE": ("29", "183cm", "짧은 웨이브 · 짧은 수염", "자신만만한 1군 뱅가드 선배"),
    "BOULDER": ("30 · 한국", "186cm", "검은 버즈 컷 · 큰 덩치", "느긋한 헤일스톰. 2군의 버팀목"),
    "PATCH": ("26", "164cm", "짧은 붉은 머리", "정비 담당. 점검표 없이는 못 띄운다"),
    "GRIMM": ("55", "191cm", "숱 적은 잿빛 머리 · 턱수염", "라이벌 부대장. 차갑고 계산적"),
    "BELL": ("61", "180cm", "짧은 흰머리 · 흰 수염 · 넓은 얼굴", "항공군 중장. 잭에게 계급을 달아 준다"),
    "MIRAGE": ("28", "185cm", "흐트러진 짙은 머리 · 도드라진 광대 · 홀쭉한 볼", "제인을 좋아한 작전 장교. 질투로 경로를 넘기고 망명"),
    "WREN": ("26", "162cm", "금발 · 둥글고 부드러운 볼 · 굴곡 있는 체형", "관제 장교. 다니엘을 짝사랑해 그를 따라간다"),
}
ORDER = list(NOTES)
TOKENS = {"{ALLY}": "HAWKS", "{RIVAL}": "EAGLES", "{ALLY_NATION}": "자유 연합", "{RIVAL_NATION}": "북방 동맹"}


def cast():
    rows = {}
    with open(os.path.join(REPO, "Config", "DataTables", "DT_ScenarioCast.csv"), encoding="utf-8-sig") as f:
        for r in csv.DictReader(f):
            t = r["Title"]
            for k, v in TOKENS.items():
                t = t.replace(k, v)
            if r["Callsign"] in rows:   # 망명 뒤 모습(…_X)은 같은 콜사인 — 처음 행(원래 소속)을 씀
                continue
            rows[r["Callsign"]] = dict(name=r["Name"], title=t, color="#" + r["Color"])
    return rows


def fit(img, w, h):
    """가운데를 잘라 w×h 로."""
    s = max(w / img.width, h / img.height)
    img = img.resize((int(img.width * s), int(img.height * s)), Image.LANCZOS)
    x, y = (img.width - w) // 2, (img.height - h) // 2
    return img.crop((x, y, x + w, y + h))


def card(cs, info):
    face = os.path.join(SHOTS, f"FPG_Pilot_{cs}_face.png")
    body = os.path.join(SHOTS, f"FPG_Pilot_{cs}_body.png")
    W, H = 1200, 760
    im = Image.new("RGB", (W, H), (14, 16, 20))
    d = ImageDraw.Draw(im)
    col = info["color"]
    d.rectangle((0, 0, W, 10), fill=col)
    if os.path.exists(body):
        im.paste(fit(Image.open(body).convert("RGB"), 420, 720), (20, 30))
    if os.path.exists(face):
        im.paste(fit(Image.open(face).convert("RGB"), 360, 360), (460, 30))
    age, height, look, note = NOTES[cs]
    x = 840
    d.text((x, 30), cs, fill=col, font=ImageFont.truetype(FONT_B, 44))
    d.text((x, 90), info["name"] or "—", fill="white", font=ImageFont.truetype(FONT_B, 34))
    f = ImageFont.truetype(FONT, 20)
    y = 150
    for label, val in (("소속", info["title"]), ("나이", age), ("키", height)):
        d.text((x, y), label, fill=(140, 150, 165), font=f)
        d.text((x + 60, y), val, fill="white", font=f)
        y += 34
    d.rectangle((x, y + 6, x + 300, y + 36), fill=col)
    d.text((x + 8, y + 8), f"상징색 {col.upper()}", fill=(0, 0, 0), font=ImageFont.truetype(FONT_B, 18))
    fb = ImageFont.truetype(FONT, 22)
    d.text((460, 410), "외형", fill=(140, 150, 165), font=f)
    d.text((460, 440), look, fill="white", font=fb)
    d.text((460, 500), "인물", fill=(140, 150, 165), font=f)
    d.text((460, 530), note, fill="white", font=fb)
    d.text((460, 700), "시안 — 메타휴먼 프리셋 바탕 · 옷은 비행복 대용 (docs/21, D-45)",
           fill=(110, 118, 130), font=ImageFont.truetype(FONT, 16))
    return im


def main():
    os.makedirs(OUT, exist_ok=True)
    rows = cast()
    cards = []
    for cs in ORDER:
        for kind in ("face", "body"):
            src = os.path.join(SHOTS, f"FPG_Pilot_{cs}_{kind}.png")
            if os.path.exists(src):
                shutil.copyfile(src, os.path.join(OUT, f"FPG_Scenario_{cs}_{kind}.png"))
            else:
                print(f"없음: {src}")
        im = card(cs, rows[cs])
        im.save(os.path.join(OUT, f"FPG_Scenario_Sheet_{cs}.png"))
        cards.append((cs, rows[cs]))
    # 한 장 모음: 전신 COLS×2
    COLS = (len(cards) + 1) // 2
    W, H, T = 360, 560, 64
    sheet = Image.new("RGB", (W * COLS, (H + T) * 2), (10, 12, 16))
    d = ImageDraw.Draw(sheet)
    fb, f = ImageFont.truetype(FONT_B, 24), ImageFont.truetype(FONT, 16)
    for i, (cs, info) in enumerate(cards):
        x, y = (i % COLS) * W, (i // COLS) * (H + T)
        body = os.path.join(SHOTS, f"FPG_Pilot_{cs}_body.png")
        if os.path.exists(body):
            sheet.paste(fit(Image.open(body).convert("RGB"), W, H), (x, y))
        d.rectangle((x, y + H, x + W, y + H + 4), fill=info["color"])
        d.text((x + 12, y + H + 8), f"{cs}  {info['name']}", fill="white", font=fb)
        d.text((x + 12, y + H + 40), info["title"], fill=(150, 160, 175), font=f)
    sheet.save(os.path.join(OUT, "FPG_Scenario_Cast.png"))
    # 얼굴 모음
    FW = 320
    faces = Image.new("RGB", (FW * COLS, (FW + 40) * 2), (10, 12, 16))
    d = ImageDraw.Draw(faces)
    for i, (cs, info) in enumerate(cards):
        x, y = (i % COLS) * FW, (i // COLS) * (FW + 40)
        face = os.path.join(SHOTS, f"FPG_Pilot_{cs}_face.png")
        if os.path.exists(face):
            faces.paste(fit(Image.open(face).convert("RGB"), FW, FW), (x, y))
        d.text((x + 10, y + FW + 6), f"{cs}  {info['name']}", fill=info["color"], font=fb)
    faces.save(os.path.join(OUT, "FPG_Scenario_Faces.png"))
    print("done ->", OUT)


main()
