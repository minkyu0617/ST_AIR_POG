# 전체 지도 사실화: 서울 시안 (D-69)

상태: **대장 확인 대기**. 브랜치 `claude/project-thread-9cdhb0`, main 병합 전.

## 바뀐 것
- `Source/FPG/World/FPGMapCartography.*`: 맵에 세워진 도로·강·공원·건물·산으로 지도 그림을 만듦 (작업 스레드)
- `Source/FPG/UI/FPGFullMapWidget.*`: 지명, 양쪽 본부, 축척, 지도 기호, 왼쪽 정보판
- `Source/FPG/UI/FPGHudWidget.*`, `FPGHUD.cpp`: 지도를 여는 동안 비행 HUD 숨김, 확대 촬영 2장 추가
- `Config/DataTables/DT_MapLayout.csv`: 서울 `Label` 73행

## 확인한 것
- DebugGame 빌드 성공, `validate_data.py` 통과
- 서울 자동 팀전 촬영: `FPG_MAP_3_fullmap`, `FPG_MAP_6_zoom3`, `FPG_MAP_7_zoom7`

## 남은 것
- 시안 확정 뒤 뉴욕·런던·상하이·케냐 지명 추가와 촬영, 우주 맵 처리
- 시나리오 모드 화면 확인, 자동화 테스트, 프레임 측정
- main 병합, 워크트리 삭제
