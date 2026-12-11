"""FPG — 타이틀 화면 배경(키아트) 만들기 (D-56).

대장이 그린 타이틀 시안(SourceArt/UI/TitleMockups/*.png)에는 제목·안내·저작권 글자가 그림에 박혀 있습니다.
게임은 그 글자를 문자열 테이블에서 읽어 직접 그리므로, 여기서 시안의 글자 자리를 지워 배경만 남깁니다.
지운 자리는 주변 색으로 매끈하게 메우고(push-pull), 게임이 같은 자리에 제목·엠블럼·안내를 덮습니다.

⚠️ 임시 배경입니다. 원본이 1408×768 이라 1080p 에서 조금 흐립니다. 최종 키아트(고해상도·글자 없는 원본)가
   생기면 SourceArt/UI/TitleArt/ 의 PNG 만 바꾸고 Tools/import_title_art.ps1 을 다시 돌리면 됩니다.

    py Tools/make_title_art.py
결과: SourceArt/UI/TitleArt/T_FPG_TitleArt_{BATTLE,BATTLE_SHORT,DAWN,SPACE}.png (1920×1080)
필요: Pillow, numpy.
"""
from pathlib import Path

import numpy as np
from PIL import Image, ImageFilter

ROOT = Path(__file__).resolve().parent.parent
SRC = ROOT / 'SourceArt' / 'UI' / 'TitleMockups'
OUT = ROOT / 'SourceArt' / 'UI' / 'TitleArt'

# 시안 좌표(1408×768)에서 지울 사각형: (x0, y0, x1, y1)
# 제목 블록 · 엠블럼 · PRESS START · 저작권 줄 · 오른쪽 아래 반짝이 표시(이미지 생성기 워터마크)
JOBS = {
    # 'text:' 로 시작하는 상자는 상자 전체가 아니라 그 안의 글자 색(남색 면·금색 테)만 지웁니다 —
    # 글자 사이로 보이는 하늘·기체는 남깁니다.
    'BATTLE': ('mockup2_battle_full.png', [
        ('text', 395, 200, 1015, 522),
        (412, 470, 1000, 522),
        (455, 612, 955, 702),
        (500, 718, 905, 755),
        (1225, 615, 1290, 680),
    ]),
    # 약칭 로고(LAF)용 — 시안 ① 의 L.A.F. 자리를 지워, 지운 흔적이 게임의 LAF 글자와 겹치게 함
    'BATTLE_SHORT': ('mockup1_battle_short.png', [
        ('text', 420, 215, 990, 530),
        (395, 476, 1000, 528),
        (455, 612, 955, 702),
        (500, 718, 905, 755),
        (1225, 615, 1290, 680),
    ]),
    'DAWN': ('mockup3_dawn_deck.png', [
        (550, 50, 860, 205),
        (455, 205, 955, 360),
        (530, 622, 878, 698),
        (520, 718, 890, 752),
        (1255, 615, 1325, 690),
    ]),
    'SPACE': ('mockup4_space_deck.png', [
        (550, 50, 860, 205),
        (455, 205, 955, 360),
        (530, 622, 878, 698),
        (520, 718, 890, 752),
        (1255, 615, 1325, 690),
    ]),
}


def push_pull(img: np.ndarray, known: np.ndarray) -> np.ndarray:
    """known=1 인 픽셀만 믿고, 모르는 곳을 거친 해상도 평균으로 메웁니다."""
    h, w, _ = img.shape
    if min(h, w) <= 2:
        k = known[..., None]
        s = (img * k).sum((0, 1)) / max(k.sum(), 1e-6)
        return np.where(k > 0, img, s)
    ph, pw = h + h % 2, w + w % 2
    pi = np.pad(img * known[..., None], ((0, ph - h), (0, pw - w), (0, 0)))
    pk = np.pad(known, ((0, ph - h), (0, pw - w)))
    si = pi.reshape(ph // 2, 2, pw // 2, 2, 3).sum((1, 3))
    sk = pk.reshape(ph // 2, 2, pw // 2, 2).sum((1, 3))
    coarse_known = (sk > 0).astype(np.float64)
    coarse = si / np.maximum(sk, 1e-6)[..., None]
    coarse = push_pull(coarse, coarse_known)
    # 위로 올릴 때 계단이 보이지 않게 부드럽게 키움
    up = np.asarray(Image.fromarray(np.clip(coarse, 0, 255).astype(np.uint8)).resize((pw, ph), Image.BILINEAR)).astype(np.float64)
    up = up[:h, :w]
    k = known[..., None]
    return img * k + up * (1 - k)


def clean(path: Path, boxes) -> Image.Image:
    im = Image.open(path).convert('RGB')
    a = np.asarray(im).astype(np.float64)
    mask = Image.new('L', im.size, 0)
    m = np.zeros(a.shape[:2], np.uint8)
    R, G, B = a[..., 0], a[..., 1], a[..., 2]
    letters = ((R < 105) & (G < 120) & (B < 155) & (B >= R - 5)) | ((R > 140) & (G > 100) & (R - B > 50) & (R - G < 70))
    for box in boxes:
        if box[0] == 'text':
            x0, y0, x1, y1 = box[1:]
            sub = np.zeros_like(m)
            sub[y0:y1, x0:x1] = letters[y0:y1, x0:x1] * 255
            sub = np.asarray(Image.fromarray(sub).filter(ImageFilter.MaxFilter(15)).filter(ImageFilter.MinFilter(3)))
            m = np.maximum(m, sub)
        else:
            x0, y0, x1, y1 = box
            m[y0:y1, x0:x1] = 255
    mask = Image.fromarray(m).filter(ImageFilter.MaxFilter(5))
    known = 1.0 - np.asarray(mask).astype(np.float64) / 255.0
    known = (known > 0.5).astype(np.float64)
    filled = push_pull(a, known)
    # 메운 자리가 밀랍처럼 보이지 않게 약한 입자를 얹고, 경계는 깃털처럼
    rng = np.random.default_rng(7)
    grain = rng.normal(0, 3.0, filled.shape)
    filled = filled + grain * (1 - known)[..., None]
    feather = np.asarray(mask.filter(ImageFilter.GaussianBlur(6))).astype(np.float64)[..., None] / 255.0
    out = a * (1 - feather) + filled * feather
    return Image.fromarray(np.clip(out, 0, 255).astype(np.uint8))


def to_1080p(im: Image.Image) -> Image.Image:
    w, h = im.size
    s = 1080 / h
    big = im.resize((round(w * s), 1080), Image.LANCZOS)
    x = (big.width - 1920) // 2
    return big.crop((x, 0, x + 1920, 1080)).filter(ImageFilter.UnsharpMask(radius=1.2, percent=40, threshold=2))


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    for style, (name, boxes) in JOBS.items():
        img = to_1080p(clean(SRC / name, boxes))
        dst = OUT / f'T_FPG_TitleArt_{style}.png'
        img.save(dst)
        print('wrote', dst.relative_to(ROOT))
        if style == 'DAWN':
            # 부팅 화면(D-58)은 엔진 에셋 시스템보다 먼저 떠서 .uasset 을 못 읽음 → PNG 를 그대로 둠
            boot = ROOT / 'Content' / 'Splash' / 'BootArt.png'
            img.save(boot)
            print('wrote', boot.relative_to(ROOT))


if __name__ == '__main__':
    main()
