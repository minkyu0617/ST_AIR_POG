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

	/** 구름 위 플랫폼의 재질 슬롯 */
	enum EPlatformSection : int32 { PlatDeck, PlatHull, PlatTrim, PlatCount };

	/**
	 * 구름 위 부유 플랫폼 — 평평한 갑판 + 아래로 좁아지는 선체 + 테두리 발광띠.
	 * 갑판 윗면 Z=0, 반지름 1 (배치 시 지름으로 스케일). 선체는 Z=-0.5 까지 내려갑니다.
	 */
	FPG_API UStaticMesh* GetPlatform();
}
