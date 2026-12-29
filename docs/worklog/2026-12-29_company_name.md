# 2026-12-29 회사 상호 변경 — 반석엔터테인먼트 → 코드스톤AI (CODESTONE AI)

## 요청

대장: "상호명을 반석엔터테인먼트에서 코드스톤AI로 변경했어. 영문으로는 CODESTONE AI야. 관련해서 변경이 필요한 부분이 있으면 변경해줘."

## 바꾼 것

| 곳 | 전 | 후 |
|---|---|---|
| 타이틀 화면 저작권 줄 (`Content/Strings/FPGStrings.csv` `COPYRIGHT_NOTICE`) | © 2026 반석엔터테인먼트. ALL RIGHTS RESERVED. | © 2026 코드스톤AI. ALL RIGHTS RESERVED. |
| 실행 파일 속성의 회사 (`Config/DefaultGame.ini` `CompanyName`) | 비어 있어 "Epic Games, Inc." 로 표시 | CODESTONE AI |
| 실행 파일 속성의 저작권 (`CopyrightNotice`) | 비어 있어 엔진 기본 안내 문구가 표시 | Copyright 2026 CODESTONE AI. All Rights Reserved. |
| 문서 | `docs/14` D-56 · `FPG.md` 의 옛 상호 | 새 상호와 변경 기록(D-81) |

실행 파일 속성은 영문으로 뒀습니다. 한글 Windows 가 아닌 PC 에서도 글자가 깨지지 않게 하기 위해서입니다.

## 그대로 둔 것

- 폴더·저장소 이름의 `BS_STUDIO` (`C:\Users\82109\git\BS_STUDIO`, `BS_STUDIO/AI_BGM`) — 경로라서 바꾸면 작업 환경이 깨짐
- 지난 작업 기록 `2026-12-09_title_screen.md` — 당시 사실의 기록
- 게임 제목 · LAF 로고 · 코드명 FPG — 상호와 무관

## 확인

- 저장소 파일 1,828개(그림·에셋 포함)를 글자로 검색 — 옛 상호는 문자열 테이블·`FPG.md`·`docs/14`·12-09 작업 기록 네 곳뿐이었음
- 그림 속 글자는 검색으로 잡히지 않음. 부팅 화면 배경은 직접 보고 회사명이 없음을 확인. 스플래시는 게임 제목만 그리는 스크립트(`Tools/make_splash.py`)로 만들어짐
- 세이브: Unreal 엔진 소스를 보면 Windows 에서 `CompanyName` 을 실행 중에 읽는 곳은 터치패드 감도 저장 위치뿐이고, 세이브 파일은 `Saved/SaveGames` 그대로
- PC 빌드 통과, 빌드된 DLL 속성에 CODESTONE AI 표시 확인
- 데이터 검사 통과 · 자동화 테스트 56개 통과
- 타이틀 화면 촬영(`Tools/capture_title.ps1 -Shots BATTLE:FULL`)에서 새 저작권 줄 확인

## 남은 것

- Steam 가입 때 퍼블리셔 이름은 사업자등록증의 상호와 맞춰야 하는지 확인 (`docs/15`). 아직 가입 전이라 바꿀 것은 없음
- "코드스톤AI"·"CODESTONE AI" 의 상표 충돌 여부는 확인하지 않음
