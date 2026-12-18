"""D-72 v5 디자인 후보 비교 (2026-12-18): Saved/Screenshots/FPG_Pilot_<후보>_v5_*.png →
SourceArt/Pilots/Scenario3D/v5_design/<후보>_front|q34|face.png + v5_candidates.png (잭 A/B/C 위, 제인 A/B/C 아래)."""
import os
from PIL import Image, ImageDraw, ImageFont

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SHOT = os.path.join(ROOT, "Saved", "Screenshots")
OUT = os.path.join(ROOT, "SourceArt", "Pilots", "Scenario3D", "v5_design")
ROWS = [("잭", ["LANCER_A", "LANCER_B", "LANCER_C"]), ("제인", ["HALO_A", "HALO_B", "HALO_C"])]
os.makedirs(OUT, exist_ok=True)
font = None
for f in ("C:/Windows/Fonts/malgunbd.ttf", "C:/Windows/Fonts/malgun.ttf"):
    if os.path.exists(f):
        font = ImageFont.truetype(f, 30)
        break
font = font or ImageFont.load_default()
CW, CH = 480, 600   # 칸 하나 (정면 · 3/4 두 장)
sheet = Image.new("RGB", (CW * 6, (CH + 50) * 2), (24, 24, 26))
d = ImageDraw.Draw(sheet)
for r, (who, names) in enumerate(ROWS):
    for c, n in enumerate(names):
        for k, kind in enumerate(("front", "q34")):
            src = os.path.join(SHOT, f"FPG_Pilot_{n}_v5_{kind}.png")
            if not os.path.exists(src):
                print("없음", src)
                continue
            im = Image.open(src).convert("RGB")
            im.save(os.path.join(OUT, f"{n}_{kind}.png"))
            sheet.paste(im.resize((CW, CH), Image.LANCZOS), ((c * 2 + k) * CW, r * (CH + 50) + 50))
        f = os.path.join(SHOT, f"FPG_Pilot_{n}_v5_face.png")
        if os.path.exists(f):
            Image.open(f).convert("RGB").save(os.path.join(OUT, f"{n}_face.png"))
        d.text((c * 2 * CW + 16, r * (CH + 50) + 8), f"{who} {n[-1]}", fill=(255, 214, 90), font=font)
p = os.path.join(OUT, "v5_candidates.png")
sheet.save(p)
print("saved", p)
