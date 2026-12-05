// FPG — 조종사 외형: 메타휴먼 캐릭터 생성 + 헬멧·옷 입히기 (D-32 · D-34).
//
// 홈 화면 조종사 탭(AFPGPilotStudio)이 쓰고, 나중에 조종석·이젝션 연출도 같은 함수로 입힙니다.
//
// 메타휴먼 블루프린트(BP_MHC_<CS>) 구조에 대한 가정 — 메타휴먼 빌드 결과가 바뀌면 여기만 고칩니다.
//   - 몸 스켈레탈 메시 컴포넌트 이름 "Body", 얼굴 "Face"
//   - 머리카락 그룸 컴포넌트 이름에 "Hair" 또는 "Fuzz" (눈썹·수염은 남김)
//   - 그 밖의 스켈레탈 메시 컴포넌트 = 메타휴먼 기본 옷
//
// 장비 메시 규약 (Tools/metahuman/make_pilot_gear.py 가 만듦)
//   - 헬멧: 스태틱 메시. 원점 = 머리 중심, +X 앞, +Z 위, 평균 머리 크기. DT_Pilot.HelmetFit 으로 조종사별 맞춤
//   - 옷:   조종사 체형별 스켈레탈 메시 (몸 스켈레톤 공유) — Body 를 리더 포즈로 따라감
//   - 재질 슬롯 0·1·2 = DT_PilotGear.Color1·2·3, 슬롯 3 = 조종사 개인 색(DT_Pilot.SignatureColor)
//
// 🔴 P8 — 외형 전용. 이 파일에서 기체·전투 값을 읽거나 바꾸지 마십시오.

#pragma once

#include "CoreMinimal.h"

class AActor;
class UWorld;
class UFPGDataRegistry;
struct FFPGPilotOutfit;
struct FFPGPilotRow;

namespace FPGPilotAppearance
{
	/** 장비 컴포넌트 표시 — 다시 입힐 때 이 태그가 붙은 것만 지웁니다. */
	inline FName GearTag() { return FName(TEXT("FPGGear")); }

	/** 메타휴먼 캐릭터를 세웁니다. 클래스를 못 읽으면 nullptr (메타휴먼 에셋이 없는 테스트 환경). */
	FPG_API AActor* SpawnPilot(UWorld* World, const FFPGPilotRow& Pilot, const FTransform& Where);

	/** 헬멧·옷을 입힙니다. 이미 입힌 장비는 벗기고 다시 입힙니다. 에셋이 없는 장비는 건너뜁니다. */
	FPG_API void ApplyOutfit(AActor* Character, FName PilotId, const FFPGPilotOutfit& Outfit, const UFPGDataRegistry* Registry);

	/** "RRGGBB" → 색. "PILOT" 이면 Signature. 빈 값·잘못된 값은 Fallback. */
	FPG_API FLinearColor ParseGearColor(const FString& Value, const FLinearColor& Signature, const FLinearColor& Fallback);

	/** MeshPath 의 {CS} 를 콜사인으로. */
	FPG_API FString ResolveMeshPath(const FString& Pattern, const FString& Callsign);
}
