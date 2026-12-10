# Content/Fonts — 한글 표시 폰트 (D-59)

| 파일 | 폰트 | 쓰는 곳 | 라이선스 |
|---|---|---|---|
| `BlackHanSans-Regular.ttf` | Black Han Sans (검은고딕) | 시나리오 시즌 전환 로딩의 에피소드 제목 | SIL Open Font License 1.1 (폰트 파일 이름표에 명시) |
| `NotoSansKR-Bold.ttf` | Noto Sans KR Bold | 시나리오 시즌 전환 로딩의 시즌 제목 | SIL Open Font License 1.1 (폰트 파일 이름표에 명시) |

- 코드가 파일을 직접 읽음(`FPGLoadingWidget.cpp` `DisplayFont`). 패키징은 `DefaultGame.ini` `DirectoriesToAlwaysStageAsUFS=Fonts`.
- 이 PC 에 설치된 폰트에서 복사함. OFL 은 게임에 넣어 배포해도 되지만 **폰트만 따로 팔면 안 되고, 배포할 때 저작권 표시와 OFL 전문을 함께 넣어야 함**.
- ⚠️ 출시 전 할 일: 공식 배포처(Google Fonts)의 `OFL.txt` 를 여기 두고 크레딧 화면·스토어 고지에 추가. 라이선스 최종 확인은 외부 확인 사항(CLAUDE.md 규칙 4).
