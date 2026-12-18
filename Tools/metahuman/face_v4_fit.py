"""D-66 v4 (2026-12-14): 시안 정면·측면 좌표에 맞춰 잭 얼굴 메시(메타휴먼 머리 24,049점)를 직접 변형.
대장 요청 "이미지를 보고 픽셀 단위로 좌표를 만들어두고, 그 좌표대로 얼굴을 조각" → "해줘".

입력: Saved/probe_verts.json (언리얼 probe_verts.py 로 꺼낸 현재 얼굴 꼭짓점: 머리·치아·눈)
출력: Tools/metahuman/data/LANCER_face_v4.bin (float32 xyz — 머리 24049 + 치아 4246 + 왼눈 770 + 오른눈 770)
      Tools/metahuman/data/LANCER_face_v4_ref.json (시안 좌표·변환·오차)
      SourceArt/Pilots/Scenario3D/v4_face/01_ref_points.png, 02_overlay_{before,after}.png
좌표: 언리얼 cm, X 좌우, +Y 얼굴 앞, Z 위. dz = 눈 중심 높이 - z (아래로 +).
시안 픽셀 → cm: 정면은 눈동자 사이 29 px = 모델 눈 사이(6.59 cm), 측면은 눈~턱 높이를 정면과 같게(50 px = 10.5 cm)."""
import json
import os
import sys

import numpy as np
from PIL import Image, ImageDraw

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
REF_PNG = sys.argv[1] if len(sys.argv) > 1 else ""
OUT_DIR = os.path.join(ROOT, "SourceArt/Pilots/Scenario3D/v4_face")
DATA = os.path.join(ROOT, "Tools/metahuman/data")

# ------------------------------------------------------------------ 시안 좌표 (jack_jane_v2_turnaround 1408x768 픽셀)
# 정면 얼굴 크롭 원점 (180, 40), 측면 머리 크롭 원점 (870, 38). 값은 크롭 안 픽셀.
FRONT = {
    "origin": [180, 40], "eye_row": 57, "ipd_px": 29, "mid_x": 62.5,
    # 실루엣(배경과의 경계) 좌·우 x — 행별 자동 추출 (배경과 색 차 > 50), 귀가 보이는 54~72행 포함
    "silhouette": {74: [31, 94], 76: [33, 93], 78: [36, 91], 80: [36, 90], 84: [36, 88], 88: [36, 88],
                   92: [36, 87], 96: [36, 87], 98: [36, 87],
                   56: [28, 96], 60: [28, 96], 64: [28, 96], 68: [28, 96], 72: [30, 95]},
    # 턱선(목 앞 그늘 경계) — 밝은 왼쪽 반을 눈으로 읽고 가운데선 기준 반폭
    "jaw_half": {90: 23.5, 95: 19.5, 100: 12.5},
    "brow_row": 53, "nose_tip_row": 73, "mouth_row": 84, "chin_row": 104,
    "eye_outer_half": 21.5, "mouth_half_smile": 15.5, "nose_half": 7.5, "hairline_row": 25,
}
SIDE = {
    "origin": [870, 38], "eye_row": 57.5, "chin_row": 108,
    # 옆선(얼굴 앞 경계) x — 행별 자동 추출, 얼굴이 왼쪽을 봄 (작을수록 앞)
    "profile": {37: 14, 41: 14, 45: 11, 49: 12, 53: 11, 57: 12, 61: 11, 63: 11, 65: 8, 67: 8, 69: 6, 71: 5, 73: 4,
                75: 5, 77: 6, 79: 10, 81: 11, 83: 11, 85: 11, 87: 12, 89: 13, 91: 13, 93: 13, 95: 14, 97: 13,
                99: 13, 101: 13, 103: 13, 105: 14, 107: 16},
    "nose_tip_row": 73, "subnasale_row": 79, "mouth_row": 84, "lower_lip_row": 88, "mentolabial_row": 94,
    "chin_front_row": 101, "eye_front_x": 15, "tragus": [58, 66],
}


def sstep(a, b, x):
    t = np.clip((x - a) / (b - a), 0.0, 1.0)
    return t * t * (3 - 2 * t)


def main():
    d = json.load(open(os.path.join(ROOT, "Saved/probe_verts.json")))
    V0 = np.array(d["verts"], dtype=np.float64)
    parts = {"head": (0, 24049), "teeth": (24049, 28295), "eyeL": (28955, 29725), "eyeR": (29725, 30495)}
    P = np.concatenate([V0[a:b] for a, b in parts.values()])
    nH = 24049
    eL, eR = V0[28955:29725], V0[29725:30495]
    ec = (eL.mean(0) + eR.mean(0)) / 2
    zE = ec[2]
    ipd = float(np.linalg.norm(eL.mean(0) - eR.mean(0)))
    LM = np.array(d["lm0"])
    model_eye_chin = float(zE - LM[7][2]) + 0.4
    # r15 교훈: 눈 사이 거리만으로 크기를 맞추면 시안 머리가 모델보다 18% 작게 잡혀 머리 전체가 줄고 아래 얼굴이 짜부라졌음.
    # → 눈 사이 기준 크기와 눈~턱 길이 기준 크기의 평균으로 잡고, 눈 사이 거리도 시안 비율로 옮김.
    s_ipd = ipd / FRONT["ipd_px"]
    s_len = model_eye_chin / (FRONT["chin_row"] - FRONT["eye_row"])
    sF = (s_ipd + s_len) / 2
    ipd_t = FRONT["ipd_px"] * sF
    eye_chin_cm = (FRONT["chin_row"] - FRONT["eye_row"]) * sF
    sS = eye_chin_cm / (SIDE["chin_row"] - SIDE["eye_row"])
    print(f"scale cm/px: ipd {s_ipd:.4f} len {s_len:.4f} -> {sF:.4f}; ipd {ipd:.2f}->{ipd_t:.2f} cm; eye-chin {model_eye_chin:.2f}->{eye_chin_cm:.2f} cm")
    dzF = lambda r: (r - FRONT["eye_row"]) * sF
    dzS = lambda r: (r - SIDE["eye_row"]) * sS

    def measure(Q):
        H = Q[:nH]
        mid = H[np.abs(H[:, 0]) < 0.35]
        def prof(dz, w=0.22):
            m = mid[np.abs(mid[:, 2] - (zE - dz)) < w]
            return float(m[:, 1].max()) if len(m) else np.nan
        def sil(dz, w=0.22, ymin=-99.0, ymax=99.0):
            m = H[(np.abs(H[:, 2] - (zE - dz)) < w) & (H[:, 1] > ymin) & (H[:, 1] < ymax)]
            return float(np.abs(m[:, 0]).max()) if len(m) else np.nan
        return prof, sil

    def smooth_curve(xk, yk, grid, sigma):
        """점들을 잇고 가우스로 매끈하게 — 꺾인 곳이 주름(r15 입가 선)·턱(r15 이마 계단)으로 보였음."""
        y = np.interp(grid, xk, yk)
        h = grid[1] - grid[0]
        k = np.exp(-0.5 * (np.arange(-4 * sigma, 4 * sigma + h, h) / sigma) ** 2); k /= k.sum()
        yp = np.pad(y, len(k) // 2, mode="edge")
        return np.convolve(yp, k, mode="valid")[:len(grid)]

    # ---- 모델 특징 높이 (현재 메시)
    prof0, sil0 = measure(P)
    zs = np.arange(-6, 16, 0.25)
    pr = np.array([prof0(z) for z in zs])
    def argmax_in(a, b):
        m = (zs >= a) & (zs <= b); i = np.nanargmax(np.where(m, pr, -1e9)); return zs[i]
    def argmin_in(a, b):
        m = (zs >= a) & (zs <= b); i = np.nanargmin(np.where(m, pr, 1e9)); return zs[i]
    m_tip = argmax_in(2, 5.5)
    m_sub = argmin_in(m_tip + 0.5, m_tip + 2.5)
    m_ulip = argmax_in(m_sub, m_sub + 2.0)
    m_mouth = argmin_in(m_ulip + 0.25, m_ulip + 1.75)
    m_llip = argmax_in(m_mouth, m_mouth + 1.5)
    m_ment = argmin_in(m_llip + 0.25, m_llip + 2.5)
    m_chinf = argmax_in(m_ment, m_ment + 3.0)
    under = [z for z, y in zip(zs, pr) if z > m_chinf and y < prof0(m_chinf) - 3.0]
    m_chinb = (under[0] - 0.25) if under else m_chinf + 2.0
    model_feat = dict(tip=m_tip, sub=m_sub, ulip=m_ulip, mouth=m_mouth, llip=m_llip, ment=m_ment, chinf=m_chinf, chinb=m_chinb)
    # 옆선만으로는 입술 위치가 흐려서(입 다문 선이 안 패임) 메타휴먼 기준점으로 덮어씀 — 가운데선 기준점 번호
    # 62 코끝 · 63 코밑 · 4 윗입술 · 48 입 다문 선 · 3 아랫입술 · 60 턱 앞 · 7 턱 밑
    LM = np.array(d["lm0"])
    lmdz = lambda i: float(zE - LM[i][2])
    model_feat.update(tip=lmdz(62), sub=lmdz(63), ulip=lmdz(4), mouth=lmdz(48), llip=lmdz(3), chinf=lmdz(60),
                      chinb=lmdz(7) + 0.4)
    ref_feat = dict(tip=dzS(SIDE["nose_tip_row"]), sub=dzS(SIDE["subnasale_row"]), ulip=dzS(82), mouth=dzS(SIDE["mouth_row"]),
                    llip=dzS(SIDE["lower_lip_row"]), ment=dzS(SIDE["mentolabial_row"]), chinf=dzS(SIDE["chin_front_row"]),
                    chinb=dzS(SIDE["chin_row"]))
    print("model feat dz", {k: round(v, 2) for k, v in model_feat.items()})
    print("ref   feat dz", {k: round(v, 2) for k, v in ref_feat.items()})

    # ---- ① 높이 다시 매기기 (눈 0 고정, 이마 위는 그대로, 목 아래로 갈수록 원래대로)
    keys_src = [-8.0, -4.0, -1.5, 0.0]
    keys_dst = [-8.0, -4.0, dzF(FRONT["brow_row"]), 0.0]
    # 입·턱 주름 높이는 뺌 — 시안은 웃는 얼굴이라 입 높이를 믿을 수 없고, 넣었더니 윗입술이 2.35→1.13 cm 로 반토막(입가 가로 주름)
    for k in ("tip", "sub", "chinf", "chinb"):
        keys_src.append(model_feat[k]); keys_dst.append(ref_feat[k])
    shift_end = model_feat["chinb"] - ref_feat["chinb"]
    keys_src += [model_feat["chinb"] + 2.5, 22.0, 40.0]
    keys_dst += [model_feat["chinb"] + 2.5 - shift_end * 0.8, 22.0, 40.0]
    order = np.argsort(keys_src)
    ks, kd = np.array(keys_src)[order], np.array(keys_dst)[order]
    G = np.arange(-12.0, 45.0, 0.05)
    Gd = smooth_curve(ks, kd - ks, G, 0.7)          # 이동량을 매끈하게
    Q = P.copy()
    dz_all = zE - Q[:, 2]
    # 머리 전체를 같이 (r15: 얼굴 앞만 옮겨 뒤와 어긋난 곳이 입가 가로 주름으로 보였음)
    Q[:, 2] = zE - (dz_all + np.interp(dz_all, G, Gd))

    # ---- ②③ 옆선·폭·눈 사이를 한 번에: 목표점의 이동량을 가우스 RBF 로 매끈하게 퍼뜨림
    # (r15·미리보기: 옆선 따로, 폭 비율 따로 하면 경계에서 입가 주름·이마 혹이 생겼음)
    prof1, sil1 = measure(Q)
    H = Q[:nH]
    rows = sorted(SIDE["profile"])
    ref_px = np.array([SIDE["profile"][r] for r in rows], float)
    ref_dz = np.array([dzS(r) for r in rows])
    anchor = [(dz, x) for dz, x in zip(ref_dz, ref_px) if -4.2 <= dz <= -1.2]
    off = np.mean([prof1(dz) + x * sS for dz, x in anchor])
    C, D = [], []
    def pick(mask, key):
        idx = np.nonzero(mask)[0]
        return idx[np.argmax(key[idx])] if len(idx) else None
    midm = np.abs(H[:, 0]) < 0.35
    for dz, x in zip(ref_dz, ref_px):
        i = pick(midm & (np.abs(H[:, 2] - (zE - dz)) < 0.22), H[:, 1])
        if i is not None:
            C.append(H[i]); D.append([0.0, (off - x * sS) - H[i, 1], 0.0])
    srows = sorted(FRONT["silhouette"]); j_rows = sorted(FRONT["jaw_half"])
    temple = {40: [29, 101], 44: [30, 99], 48: [31, 95], 52: [31, 95]}
    sil_t = [(dzF(r), (FRONT["silhouette"][r][1] - FRONT["silhouette"][r][0]) / 2 * sF, -99.0) for r in srows]
    # 미리보기: 귀 높이·관자놀이 목표를 넣으면 귀가 머리에 파묻히고 정수리 모서리에 혹이 생겼음 → 귓불 아래(뺨·턱)만
    sil_t = [t for t in sil_t if t[0] > 5.5]
    sil_t += [(dzF(r), FRONT["jaw_half"][r] * sF, 6.0) for r in sorted(FRONT["jaw_half"])]
    for dz, half, ymin in sil_t:
        band = (np.abs(H[:, 2] - (zE - dz)) < 0.22) & (H[:, 1] > ymin)
        for sg in (1.0, -1.0):
            i = pick(band & (H[:, 0] * sg > 0), H[:, 0] * sg)
            if i is not None:
                C.append(H[i]); D.append([sg * half - H[i, 0], 0.0, 0.0])
    # 눈 사이 거리: 눈알 중심을 옮김 / 눈 둘레 고정점은 따로 안 둠
    base = nH + (parts["teeth"][1] - parts["teeth"][0])
    nEL = parts["eyeL"][1] - parts["eyeL"][0]
    eyes = [(base, base + nEL), (base + nEL, base + 2 * nEL)]
    dxe = (ipd_t - ipd) / 2
    for lo, hi in eyes:
        cen = Q[lo:hi].mean(0); sg = 1.0 if cen[0] > 0 else -1.0
        C.append(cen); D.append([sg * dxe, 0.0, 0.0])
    # 고정점: 목 아래·뒤통수 아래쪽 (변형이 몸 쪽으로 새지 않게)
    rs = np.random.RandomState(3)
    far = np.nonzero(((zE - H[:, 2]) > 19.0))[0]
    for i in rs.choice(far, 40, replace=False):
        C.append(H[i]); D.append([0.0, 0.0, 0.0])
    C, D = np.array(C), np.array(D)
    SIG = float(os.environ.get("FPG_V4_SIGMA", "2.6"))
    def kern(A, B):
        d2 = ((A[:, None, :] - B[None, :, :]) ** 2).sum(-1)
        return np.exp(-d2 / (2 * SIG * SIG))
    K = kern(C, C) + np.eye(len(C)) * 0.05
    W = np.linalg.solve(K, D)
    disp = np.zeros_like(Q)
    for s0 in range(0, len(Q), 4000):
        disp[s0:s0 + 4000] = kern(Q[s0:s0 + 4000], C) @ W
    # 눈알은 통째로 (중심 이동량)
    for lo, hi in eyes:
        disp[lo:hi] = disp[lo:hi].mean(0)
    Q = Q + disp
    print(f"rbf controls {len(C)} sigma {SIG} max disp {np.abs(disp).max():.2f} cm")

    # ---- 귀 붙이기 (r16: 귀가 머리 옆면보다 2.5 cm 튀어나와 얼굴 위쪽이 넓어 보였음)
    # 시안 정면 귀 바깥 반폭 33.5 px(행 97~110) → 약 8.2 cm. 머리 옆면(7.7 cm)에서 튀어나온 만큼을 줄이고 살짝 뒤로 — 귀를 머리 쪽으로 눕히는 효과
    EAR_HALF = 33.5 * sF
    H = Q[:nH]
    dzq = zE - H[:, 2]
    ax = np.abs(H[:, 0])
    XR = 7.7
    out_now = float(ax[(dzq > 0) & (dzq < 4)].max())
    k = float(np.clip((EAR_HALF - XR) / max(out_now - XR, 1e-3), 0.15, 1.0))
    w = sstep(XR, XR + 0.6, ax) * sstep(-3.5, -2.0, dzq) * (1 - sstep(6.5, 8.0, dzq)) * sstep(-6.0, -4.5, H[:, 1]) * (1 - sstep(1.0, 2.5, H[:, 1]))
    excess = np.maximum(ax - XR, 0.0)
    H[:, 0] -= np.sign(H[:, 0]) * excess * (1 - k) * w
    H[:, 1] -= excess * 0.35 * w
    print(f"ears: rim {out_now:.2f} -> target {EAR_HALF:.2f} cm (k {k:.2f})")

    # ---- 얼굴 입체 (r20): 시안 정면·3/4 그림자 — 광대 아래가 패이고 광대가 도드라짐. 모델은 볼이 차서 둥글게 보였음.
    # 좌표 표에 없는 입체라 수치는 눈대중(광대 +1.5 mm, 볼 패임 -3 mm, 아래턱 모서리 +2 mm) — 블렌더 미리보기로 확인
    H = Q[:nH]
    dzq = zE - H[:, 2]
    ax = np.abs(H[:, 0])
    sgn = np.sign(H[:, 0])
    frontish = sstep(0.0, 4.0, H[:, 1])
    def blob(cx, cz, sx, sz):
        return np.exp(-((ax - cx) / sx) ** 2 - ((dzq - cz) / sz) ** 2)
    cheekbone = blob(5.4, 1.9, 1.3, 1.1) * frontish
    hollow = blob(5.0, 5.6, 1.4, 1.5) * frontish
    gonial = blob(6.2, 9.6, 1.2, 1.3) * sstep(-2.0, 1.0, H[:, 1])
    H[:, 0] += sgn * (0.3 * cheekbone - 0.45 * hollow + 0.35 * gonial)   # 미리보기: 절반 값은 거의 안 보였음
    H[:, 1] += 0.22 * cheekbone - 0.35 * hollow
    print("relief: cheekbone/hollow/gonial applied")

    # ---- 오차 표
    def errors(Qx):
        prof, sil = measure(Qx)
        e_prof = [(r, round((off - SIDE["profile"][r] * sS - prof(dzS(r))) * 10, 1)) for r in rows]
        e_sil = [(r, round((((FRONT["silhouette"][r][1] - FRONT["silhouette"][r][0]) / 2) * sF - sil(dzF(r))) * 10, 1)) for r in srows]
        e_jaw = [(r, round((FRONT["jaw_half"][r] * sF - sil(dzF(r), ymin=6.0)) * 10, 1)) for r in j_rows]
        return dict(profile_mm=e_prof, silhouette_mm=e_sil, jaw_mm=e_jaw)
    E0, E1 = errors(P), errors(Q)
    rms = lambda e: round(float(np.sqrt(np.nanmean([v * v for _, v in e]))), 1)
    for k in E0:
        print(f"{k}: before rms {rms(E0[k])} mm -> after rms {rms(E1[k])} mm")

    # ---- 저장
    os.makedirs(OUT_DIR, exist_ok=True)
    Q.astype(np.float32).tofile(os.path.join(DATA, "LANCER_face_v4.bin"))
    json.dump(dict(front=FRONT, side=SIDE, cm_per_px_front=sF, cm_per_px_side=sS, ipd_cm=ipd, eye_center=list(ec),
                   model_feat_dz=model_feat, ref_feat_dz=ref_feat, profile_anchor_y=off,
                   errors_before=E0, errors_after=E1,
                   parts={k: list(v) for k, v in parts.items()}),
              open(os.path.join(DATA, "LANCER_face_v4_ref.json"), "w", encoding="utf-8"), indent=1, default=float)

    if REF_PNG:
        overlays(REF_PNG, P, Q, sF, sS, zE, off, measure)


def overlays(ref_png, P, Q, sF, sS, zE, off, measure):
    ref = Image.open(ref_png).convert("RGB")
    K = 6
    fo, so = FRONT["origin"], SIDE["origin"]
    fcrop = ref.crop((fo[0], fo[1], fo[0] + 130, fo[1] + 130)).resize((780, 780), Image.LANCZOS)
    scrop = ref.crop((so[0], so[1], so[0] + 120, so[1] + 130)).resize((720, 780), Image.LANCZOS)
    # 01: 시안에 찍은 점
    f1, s1 = fcrop.copy(), scrop.copy()
    df, ds = ImageDraw.Draw(f1), ImageDraw.Draw(s1)
    for r, (xl, xr) in FRONT["silhouette"].items():
        for x in (xl, xr):
            df.ellipse([x * K - 4, r * K - 4, x * K + 4, r * K + 4], outline=(0, 255, 255), width=2)
    for r, h in FRONT["jaw_half"].items():
        for x in (FRONT["mid_x"] - h, FRONT["mid_x"] + h):
            df.ellipse([x * K - 4, r * K - 4, x * K + 4, r * K + 4], outline=(255, 0, 255), width=2)
    for key, col in (("brow_row", (255, 255, 0)), ("eye_row", (0, 255, 0)), ("nose_tip_row", (255, 128, 0)), ("mouth_row", (255, 0, 0)), ("chin_row", (0, 128, 255))):
        r = FRONT[key]; df.line([(0, r * K), (780, r * K)], fill=col, width=1); df.text((4, r * K - 12), key, fill=col)
    for r, x in SIDE["profile"].items():
        ds.ellipse([x * K - 4, r * K - 4, x * K + 4, r * K + 4], outline=(0, 255, 255), width=2)
    for key, col in (("eye_row", (0, 255, 0)), ("nose_tip_row", (255, 128, 0)), ("subnasale_row", (255, 200, 0)), ("mouth_row", (255, 0, 0)), ("mentolabial_row", (200, 0, 255)), ("chin_row", (0, 128, 255))):
        r = SIDE[key]; ds.line([(0, r * K), (720, r * K)], fill=col, width=1); ds.text((560, r * K - 12), key, fill=col)
    sheet([f1, s1], ["front: silhouette(cyan) jaw(magenta) feature rows", "side: profile(cyan) feature rows"], os.path.join(OUT_DIR, "01_ref_points.png"))

    # 02: 모델 윤곽을 시안 위에 (빨강) — 정면 실루엣 반폭·측면 옆선
    for tag, X in (("before", P), ("after", Q)):
        prof, sil = measure(X)
        f2, s2 = fcrop.copy(), scrop.copy()
        df, ds = ImageDraw.Draw(f2), ImageDraw.Draw(s2)
        pts_l, pts_r, pts_s = [], [], []
        for r in np.arange(40, 112, 1.0):
            dz = (r - FRONT["eye_row"]) * sF
            w = sil(dz)
            if not np.isnan(w):
                pts_l.append(((FRONT["mid_x"] - w / sF) * K, r * K)); pts_r.append(((FRONT["mid_x"] + w / sF) * K, r * K))
            dzs = (r - SIDE["eye_row"]) * sS
            y = prof(dzs)
            if not np.isnan(y):
                pts_s.append((((off - y) / sS) * K, r * K))
        df.line(pts_l, fill=(255, 40, 40), width=3); df.line(pts_r, fill=(255, 40, 40), width=3)
        ds.line(pts_s, fill=(255, 40, 40), width=3)
        for r, x in SIDE["profile"].items():
            ds.ellipse([x * K - 3, r * K - 3, x * K + 3, r * K + 3], fill=(0, 255, 255))
        for r, (xl, xr) in FRONT["silhouette"].items():
            for x in (xl, xr):
                df.ellipse([x * K - 3, r * K - 3, x * K + 3, r * K + 3], fill=(0, 255, 255))
        sheet([f2, s2], [f"front {tag}: model silhouette (red) vs design (cyan)", f"side {tag}: model profile (red) vs design (cyan)"],
              os.path.join(OUT_DIR, f"02_overlay_{tag}.png"))


def sheet(ims, labels, path):
    W = sum(i.width for i in ims) + 12 * (len(ims) - 1)
    o = Image.new("RGB", (W, max(i.height for i in ims) + 30), "white")
    x = 0
    d = ImageDraw.Draw(o)
    for im, lab in zip(ims, labels):
        o.paste(im, (x, 30)); d.text((x + 6, 8), lab, fill="black"); x += im.width + 12
    o.save(path)
    print("saved", path)


if __name__ == "__main__":
    main()
