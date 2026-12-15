# 도시 전체 크기 맵과 실제 지도 같은 전체 지도 (D-69)

대장 요청(2026-12-15): 전체 지도를 구글맵·네이버 지도처럼, 서울은 남산타워를 가운데에 두고 본부를 서울 양 끝에, 다른 맵도 같은 원칙.

## 결과
| 맵 | 가운데 | 본부 RED ↔ BLUE | 본부 사이 | 크기(동서×남북) | 첫 접촉 | 평균 fps |
|---|---|---|---|---|---|---|
| 서울 | N서울타워 | 김포공항 ↔ 고덕 | 34.0 km | 40×34 km | 56.5초 | 61~64 |
| 뉴욕 | 엠파이어 스테이트 빌딩 | 세인트조지(스태튼아일랜드) ↔ 밴 코틀랜드 공원 | 36.4 km | 36×39 km | 60.0초 | 58~62 |
| 런던 | 빅벤 | 트위크넘 스타디움 ↔ 바킹 | 31.7 km | 40×29 km | 52.2초 | 53~55 |
| 상하이 | 동방명주 | 훙차오 공항 ↔ 차오루 | 32.5 km | 40×30 km | 53.6초 | 57~58 |
| 케냐 | 케냐산 (본부 줄은 산 남쪽 5.5 km) | 나쿠루 국립공원 ↔ 메루 초원 | 32.4 km | 40×30 km | 53.4초 | 72~77 |
| 우주 | 소행성대 | 붉은 전진 기지 ↔ 푸른 궤도 요새 | 33.0 km | 40×30 km | 54.6초 | 112~117 |

첫 접촉 = 5:5 봇 자동 팀전에서 적이 처음 3 km 안에 든 시각(`CONTACT` 로그, DebugGame 빌드, 맵마다 3회 이상).

지도 모음 아티팩트: https://claude.ai/artifact/SJdUFvRk2hr8edAwSSgN2D

## 바뀐 것
- `Tools/gen_city_layouts.py` → `Config/DataTables/DT_MapLayout.csv`: 6개 맵 배치와 지명. 위치를 바꾸려면 스크립트를 고치고 다시 실행
- `Source/FPG/World/FPGMapCartography.*`: 맵에 세워진 것으로 지도 그림을 만듦. 도시·초원·우주 색
- `Source/FPG/UI/FPGFullMapWidget.*`: 지명, 양쪽 본부, 축척, 맵별 기호. 팀전에서는 경계 원을 숨김
- `Source/FPG/World/FPGMapDressing.cpp`: 본부 줄에서 먼 곳은 건물을 드문드문
- `Source/FPG/Flight/FPGAircraftPawn.cpp`: 다른 맵을 열 때 서울을 먼저 지었다가 버리던 것을 없앰
- `Source/FPG/Gameplay/FPGTeamMatchDirector.*`: 시험 때 첫 접촉 시각을 `CONTACT` 로그로 남김

## 확인한 것
- DebugGame 빌드, `validate_data.py`, 자동화 테스트 44개 통과
- 6개 맵 자동 팀전과 지도 촬영 (`-FPGMapShot -FPGMapClean`)
- 시나리오: (확인 중)

## 남은 것
- 직접 해 보고 첫 교전까지 시간이 알맞은지 확인
- 도로는 격자라 실제 길 모양과 다름
