# 이미지→3D AI 시험 1회 — TripoSR (D-66 3차, 2026-12-14)

대장 요청 "설치해."(2026-12-14) — 기준점 조정 방식(r1~r14)으로는 시안 얼굴이 안 나와서, 공개 이미지→3D 모델이 쓸 만한지 이 PC 로컬에서 1회 시험.

## 설치 (이 PC만, 외부 업로드·결제 없음)

| 항목 | 값 |
|---|---|
| 위치 | `D:\FPG_ai3d` (폴더째 지우면 원상복구) |
| 코드 | github.com/VAST-AI-Research/TripoSR 커밋 `107cefd` — **MIT** (Copyright 2024 Tripo AI & Stability AI) |
| 가중치 | huggingface.co/stabilityai/TripoSR `model.ckpt` (약 1.7 GB, MIT) — `HF_HOME=D:\FPG_ai3d\hf` |
| 파이썬 | uv 가상환경 `D:\FPG_ai3d\.venv` (CPython 3.12), PyTorch 2.6.0+cu124 |
| 바꾼 것 | ① `torchmcubes`(소스 빌드·CUDA 툴킷 필요) 대신 PyMCubes 를 쓰는 대체 모듈 `TripoSR/torchmcubes.py` ② `tsr/bake_texture.py` 텍스처 굽기의 CPU/GPU 텐서 섞임 버그 2줄 (`.to(device)`, `.cpu()`) ③ transformers 4.35 → 4.44.2 (파이썬 3.12) |
| 실행 | `TripoSR/fpg_run.py <이미지...> --output-dir D:\FPG_ai3d\out --mc-resolution 256 --bake-texture --texture-resolution 1024 --model-save-format obj` (run.py 에 시간·VRAM 출력만 덧붙인 것) |
| 렌더 | `D:\FPG_ai3d\render_views.py` (블렌더 5.3, 직교 정면·3/4·측면·후면) |

## 측정 (RTX 2060 6 GB)

| | 값 |
|---|---|
| 두 장 합계 시간 | 105 초 (모델 추론 1 초 미만/장, 텍스처 굽기 약 38 초/장, 첫 실행 모델 로드 포함) |
| 최대 VRAM | 2.32 GiB |
| 출력 | `D:\FPG_ai3d\out\0\mesh.obj`(전신, 4.4만 꼭짓점, 6.9 MB) · `out\1\mesh.obj`(얼굴, 7.6만 꼭짓점, 12 MB) + 각 `texture.png` 1024² — UV 텍스처 포함 메시. 크기 때문에 커밋 안 함 |

## 결과 (비교: `compare_body_triposr.png`, `compare_face_triposr.png`)

입력: 시안 정면 전신 크롭 `input_jack_front.png`, 얼굴 크롭 `input_jack_face.png` (배경 제거는 TripoSR 기본 rembg).

- **얼굴: 실패.** 전신 결과의 얼굴은 형체가 뭉개진 덩어리(눈·코·입 구분 없음). 얼굴 클로즈업 결과는 정면에서만 시안 사진처럼 보이는데, 실제로는 **사진을 붙인 납작한 판**(측면 두께 거의 0)이고 그 뒤에 따로 떨어진 코·입 모양 덩어리가 생김. 시안 인물처럼 보이는 3D 머리가 아님.
- **몸·옷 실루엣: 대략 쓸 만한 참고 수준.** 자세(헬멧 옆구리, 손 허리), 다리 벌린 폭, 헐렁한 비행복 부피감, 하네스·허벅지 포켓 위치, 등 쪽 모양까지 그럴듯하게 추정함. 하지만 표면은 녹은 듯 뭉개지고, 손·부츠·헬멧 모양이 흐리며, 텍스처는 흐릿하고 어두움. 게임에 그대로 쓸 품질 아님.
- **Mesh to MetaHuman 바탕으로: 못 씀.** 얼굴이 형상으로 나오지 않으므로 메타휴먼에 맞출 기준이 없음. 몸은 옷을 입은 한 덩어리라 메타휴먼 몸 바탕도 안 됨.
- 쓸 수 있는 곳: 비행복 부피·실루엣 비교용 참고 메시 정도.

## 결론

TripoSR(가벼운 단일 이미지 모델)로는 시안 얼굴을 3D 로 만들 수 없음. 같은 계열의 더 큰 모델(TRELLIS.2 등)은 VRAM 16 GB 이상이 필요해 이 PC 에선 못 돌림. 얼굴을 시안처럼 만들려면 사람 손 조각(sculpt) 또는 여러 각도 사진 기반 방식이 필요 — 대장 결정 사항.
