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


BOOT_ART = ROOT / 'Content' / 'Splash' / 'BootArt.png'   # 부팅 화면과 같은 새벽 이착륙장 (D-58, make_title_art.py)


def main():
    s = read_strings()
    W, H = 640, 360
    if BOOT_ART.exists():
        # 창이 뜨기 전 Windows 스플래시도 부팅 화면(FPGStartup)과 같은 그림·제목 배치로 — 넘어갈 때 끊기지 않게
        img = Image.open(BOOT_ART).convert('RGB').resize((W, H), Image.LANCZOS)
        d = ImageDraw.Draw(img)
        f = ImageFont.truetype('C:/Windows/Fonts/segoeui.ttf', 30)
        t = s['GAME_TITLE'].upper()
        w = d.textlength(t, font=f)
        x, y = (W - w) / 2, 76
        d.text((x, y - 1), t, font=f, fill=(255, 255, 255))
        d.text((x, y), t, font=f, fill=(78, 92, 114))
    else:
        img = Image.new('RGB', (W, H))
        d = ImageDraw.Draw(img)
        top, bot = (7, 20, 38), (30, 72, 120)
        for y in range(H):
            t = y / (H - 1)
            d.line([(0, y), (W, y)], fill=tuple(int(top[i] + (bot[i] - top[i]) * t) for i in range(3)))
        bold = ImageFont.truetype('C:/Windows/Fonts/segoeuib.ttf', 44)
        d.text((38, 140), s['GAME_TITLE'], font=bold, fill=(255, 255, 255))
    OUT.parent.mkdir(parents=True, exist_ok=True)
    img.save(OUT)
    print(f'{OUT} - {s["GAME_TITLE"]}')


if __name__ == '__main__':
    main()
