# 2026-12-11 로딩 화면 문구 문자열 테이블화 (D-27 추가)

## 한 일
- 로딩 화면(`UFPGLoadingWidget`, `UFPGLoadingScreenSubsystem`)의 지도 이름·부제·단계 문구·팁을 코드 안 LOCTEXT 에서 `Content/Strings/FPGStrings.csv` 의 `LOADING_*` 29줄로 옮김 (`FPGUi::Str`).
- 실제 조작과 달랐던 팁 2개 수정 (키 배치 `FFPGKeyBindings` 기준).
  - Q 는 아이템 **바꾸기**, 발사는 마우스 왼쪽 버튼 (이전: "Q 로 사용").
  - 자동 스로틀은 Space 를 **누르고 있는 동안만** 유지 (D-04, 이전: "항상 켜짐").
- "구름 위" 문구 제거 (`LOADING_SUB_NONE` → "시스템을 점검하고 있습니다").
- `docs/14_open_questions.md` D-27 에 추가 기록 (①③ D-58 로 해결, ② 완료, ④ 미결정).

## 확인
- 빌드 FPGEditor Win64 Development 성공.
- `Tools/run_tests.ps1` 자동화 테스트 43개 통과, 데이터 검증 전 규칙 통과.
  - 참고: 출력을 파일로 돌리면 `validate_data.py` 가 cp949 콘솔에서 '—' 를 못 찍어 "실패"로 보임. `PYTHONIOENCODING=utf-8` 로 돌리면 통과.
- `Tools/capture_loading.ps1 -Maps MAP_SEOUL` 촬영: 서울·부제·단계·팁 모두 문자열 테이블 값으로 표시.

## 병합
- GitHub main(a1114d3, b2fb785) 을 먼저 합쳤고 충돌 없음.
