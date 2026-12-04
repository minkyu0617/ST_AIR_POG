"""FPG — Windows 기본 스플래시(Content/Splash/Splash.bmp) 생성.

게임 제목은 문자열 테이블(Content/Strings/FPGStrings.csv 의 GAME_TITLE)에서 읽습니다.
제목을 바꾸면 이 스크립트를 다시 돌리십시오:  py Tools/make_splash.py
필요: Pillow, Windows 기본 글꼴(Segoe UI Bold · 맑은 고딕).
"""
import csv
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parent.parent
STRINGS = ROOT / 'Content' / 'Strings' / 'FPGStrings.csv'
OUT = ROOT / 'Content' / 'Splash' / 'Splash.bmp'


def read_strings():
    with STRINGS.open(encoding='utf-8') as f:
        return {r['Key']: r['SourceString'] for r in csv.DictReader(f)}


def main():
    s = read_strings()
    W, H = 640, 360
    img = Image.new('RGB', (W, H))
    d = ImageDraw.Draw(img)
    top, bot, glow = (7, 20, 38), (30, 72, 120), (255, 200, 140)   # 홈 화면 새벽 하늘 (FPGMenuWidget 배경)
    for y in range(H):
        t = y / (H - 1)
        c = [int(top[i] + (bot[i] - top[i]) * t) for i in range(3)]
        if y > H * 0.72:
            g = (y - H * 0.72) / (H * 0.28) * 0.35
            c = [int(c[i] + (glow[i] - c[i]) * g) for i in range(3)]
        d.line([(0, y), (W, y)], fill=tuple(c))
    bold = ImageFont.truetype('C:/Windows/Fonts/segoeuib.ttf', 44)
    reg = ImageFont.truetype('C:/Windows/Fonts/malgun.ttf', 18)
    d.rectangle([40, 128, 104, 132], fill=(255, 210, 122))
    d.text((38, 140), s['GAME_TITLE'], font=bold, fill=(255, 255, 255))
    d.text((40, 200), s.get('GAME_TAGLINE', ''), font=reg, fill=(255, 210, 122))
    OUT.parent.mkdir(parents=True, exist_ok=True)
    img.save(OUT)
    print(f'{OUT} — {s["GAME_TITLE"]}')


if __name__ == '__main__':
    main()
