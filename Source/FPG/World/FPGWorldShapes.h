#pragma once

#include "CoreMinimal.h"

class UStaticMesh;

/**
 * 맵 오브젝트용 절차 메시 (2026-12-03, docs/14 D-23) — 엔진 기본 도형(원뿔·원통)으로는 자연스러운 형태가 안 나오는 것.
 *
 * 아트 자리표시라 치수는 코드에 둡니다 (P5 는 밸런스 수치 대상).
 * 메시는 처음 요청 때 만들고 이름별로 캐시합니다.
 */
namespace FPGWorldShapes
{
	/**
	 * 산 — 능선이 있는 방사형 지형. 바닥 반지름 50, 높이 약 100 (단위 무관, 배치 시 바운드로 크기를 맞춥니다).
	 * Seed 마다 능선·봉우리 위치가 다릅니다. 섹션 1개.
	 */
	FPG_API UStaticMesh* GetMountain(uint32 Seed);

	/**
	 * 산 표면 높이 — GetMountain 메시와 같은 공식. X·Y 는 반지름 1 기준(−1~1), 반환은 메시 최고점을 1 로 맞춘 값.
	 * 숲을 경사면에 심을 때 씁니다 (D-25).
	 */
	FPG_API float SampleMountain(uint32 Seed, float X, float Y);

	/** 구름 위 플랫폼의 재질 슬롯 */
	enum EPlatformSection : int32 { PlatDeck, PlatHull, PlatTrim, PlatCount };

	/**
	 * 구름 위 부유 플랫폼 — 평평한 갑판 + 아래로 좁아지는 선체 + 테두리 발광띠.
	 * 갑판 윗면 Z=0, 반지름 1 (배치 시 지름으로 스케일). 선체는 Z=-0.5 까지 내려갑니다.
	 */
	FPG_API UStaticMesh* GetPlatform();

	/**
	 * 소행성 — 울퉁불퉁한 바위 덩어리 (우주 맵, D-36). 중심 원점, 반지름 약 1 (0.7~1.2).
	 * Seed 마다 모양이 다릅니다. 섹션 1개. 충돌 없음 — 충돌은 보이지 않는 구가 맡습니다.
	 */
	FPG_API UStaticMesh* GetAsteroid(uint32 Seed);

	/**
	 * 납작한 고리판 (행성 고리, D-36) — XY 평면, 바깥 반지름 1, 안쪽 반지름 InnerRatio. 위·아래 양면.
	 * 섹션 = 띠 3개 (안쪽·가운데·바깥) — 색을 달리 줘 줄무늬로 보이게.
	 */
	FPG_API UStaticMesh* GetAnnulus(float InnerRatio);
}
