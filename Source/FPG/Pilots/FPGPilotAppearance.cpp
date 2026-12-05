#include "Pilots/FPGPilotAppearance.h"

#include "Core/Services/FPGDataRegistry.h"
#include "Core/Services/FPGProfileSave.h"
#include "Core/Types/FPGDataRowTypes.h"
#include "Core/Visual/FPGMaterials.h"

#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ReferenceSkeleton.h"

DEFINE_LOG_CATEGORY_STATIC(LogFPGPilot, Log, All);

namespace
{
	const FName HeadBone = TEXT("head");

	USkeletalMeshComponent* FindNamedSkel(AActor* A, const TCHAR* Name)
	{
		TArray<USkeletalMeshComponent*> Comps;
		A->GetComponents(Comps);
		for (USkeletalMeshComponent* C : Comps) { if (C->GetFName() == Name) { return C; } }
		// 이름이 다르면 메시 에셋 이름으로 (SKM_MHC_<CS>_BodyMesh)
		for (USkeletalMeshComponent* C : Comps)
		{
			const USkeletalMesh* M = C->GetSkeletalMeshAsset();
			if (M && M->GetName().Contains(FString(Name) + TEXT("Mesh"))) { return C; }
		}
		return nullptr;
	}

	/** 기준 자세에서 뼈의 컴포넌트 공간 변환. */
	FTransform RefPoseComponentSpace(const USkeletalMesh* Mesh, FName Bone)
	{
		if (!Mesh) { return FTransform::Identity; }
		const FReferenceSkeleton& Ref = Mesh->GetRefSkeleton();
		int32 Index = Ref.FindBoneIndex(Bone);
		FTransform T = FTransform::Identity;
		while (Index != INDEX_NONE)
		{
			T = T * Ref.GetRefBonePose()[Index];
			Index = Ref.GetParentIndex(Index);
		}
		return T;
	}

	/** DT_Pilot.HelmetFit "X;Y;Z;Scale[;Yaw]" — 헬멧 원점의 Body 컴포넌트 공간 변환 (기준 자세). */
	FTransform HelmetComponentTransform(const FFPGPilotRow* Pilot, const USkeletalMesh* BodyMesh)
	{
		TArray<FString> Parts;
		if (Pilot) { Pilot->HelmetFit.ParseIntoArray(Parts, TEXT(";")); }
		if (Parts.Num() >= 4)
		{
			const double Yaw = Parts.Num() >= 5 ? FCString::Atod(*Parts[4]) : 90.0;
			return FTransform(FRotator(0.0, Yaw, 0.0), FVector(FCString::Atod(*Parts[0]), FCString::Atod(*Parts[1]), FCString::Atod(*Parts[2])),
				FVector(FMath::Max(0.1, FCString::Atod(*Parts[3]))));
		}
		// 맞춤값이 없으면 head 뼈(목 위 끝)에서 위로 9 cm · 앞으로 2 cm 로 추정.
		// 메타휴먼 Body 컴포넌트 공간은 +Y 가 캐릭터 앞입니다 (블루프린트가 −90° 돌려 세움).
		const FVector Head = RefPoseComponentSpace(BodyMesh, HeadBone).GetLocation();
		return FTransform(FRotator(0.0, 90.0, 0.0), Head + FVector(0.0, 2.0, 9.0));
	}

	void Paint(UMeshComponent* C, const FLinearColor Colors[4], bool bHelmet)
	{
		const int32 N = C->GetNumMaterials();
		for (int32 i = 0; i < N; ++i)
		{
			FPGMaterials::FPaint P = FPGMaterials::FPaint::Matte();
			if (bHelmet)
			{
				// 셸 = 도장, 바이저 = 반사 유리, 테두리 = 고무, 강조 = 도장
				if (i == 0 || i == 3) { P = FPGMaterials::FPaint::Paint(); }
				else if (i == 1)      { P = FPGMaterials::FPaint::Canopy(); }
				else                  { P.Roughness = 0.7f; }
			}
			else
			{
				// 원단은 거칠게, 장갑·부츠는 가죽 반광
				P.Roughness = (i == 1) ? 0.55f : 0.9f;
				P.Specular = (i == 1) ? 0.35f : 0.2f;   // 원단은 거의 반사하지 않음
			}
			C->SetMaterial(i, FPGMaterials::MakeSurface(C, Colors[FMath::Min(i, 3)], P));
		}
	}
}

namespace FPGPilotAppearance
{
	FLinearColor ParseGearColor(const FString& Value, const FLinearColor& Signature, const FLinearColor& Fallback)
	{
		const FString V = Value.TrimStartAndEnd();
		if (V.Equals(TEXT("PILOT"), ESearchCase::IgnoreCase)) { return Signature; }
		if (V.Len() != 6) { return Fallback; }
		return FLinearColor(FColor::FromHex(V));
	}

	FString ResolveMeshPath(const FString& Pattern, const FString& Callsign)
	{
		return Pattern.Replace(TEXT("{CS}"), *Callsign, ESearchCase::CaseSensitive);
	}

	AActor* SpawnPilot(UWorld* World, const FFPGPilotRow& Pilot, const FTransform& Where)
	{
		if (!World || Pilot.CharacterClass.IsEmpty()) { return nullptr; }
		UClass* Cls = LoadClass<AActor>(nullptr, *Pilot.CharacterClass);
		if (!Cls)
		{
			UE_LOG(LogFPGPilot, Warning, TEXT("조종사 %s — 캐릭터 클래스를 읽지 못함: %s"), *Pilot.Callsign, *Pilot.CharacterClass);
			return nullptr;
		}
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AActor* A = World->SpawnActor<AActor>(Cls, Where, Params);
		if (!A) { return nullptr; }

		// 미리보기·연출용 — 충돌 없음, 가장 높은 LOD 고정 (카메라가 장면 캡처라 LOD 판정이 주 화면 기준으로 떨어짐)
		A->SetActorEnableCollision(false);
		TArray<USkeletalMeshComponent*> Skels;
		A->GetComponents(Skels);
		for (USkeletalMeshComponent* S : Skels) { S->SetForcedLOD(1); }
		return A;
	}

	void ApplyOutfit(AActor* Character, FName PilotId, const FFPGPilotOutfit& Outfit, const UFPGDataRegistry* Registry)
	{
		if (!Character || !Registry) { return; }
		const FFPGPilotRow* Pilot = Registry->FindPilot(PilotId);
		USkeletalMeshComponent* Body = FindNamedSkel(Character, TEXT("Body"));
		USkeletalMeshComponent* Face = FindNamedSkel(Character, TEXT("Face"));
		if (!Pilot || !Body)
		{
			UE_LOG(LogFPGPilot, Warning, TEXT("조종사 %s — Body 컴포넌트가 없어 장비를 입히지 못함"), *PilotId.ToString());
			return;
		}

		// 1) 이전 장비 벗기기
		TArray<UActorComponent*> Old = Character->GetComponentsByTag(UActorComponent::StaticClass(), GearTag());
		for (UActorComponent* C : Old) { C->DestroyComponent(); }

		const FFPGPilotGearRow* Helmet = Registry->FindPilotGear(Outfit.HelmetId);
		const FFPGPilotGearRow* Suit = Registry->FindPilotGear(Outfit.SuitId);
		const FLinearColor Signature = ParseGearColor(Pilot->SignatureColor, FLinearColor::White, FLinearColor::White);
		auto ColorsOf = [&Signature](const FFPGPilotGearRow* G, FLinearColor Out[4])
		{
			const FLinearColor Grey(0.18f, 0.19f, 0.2f);
			Out[0] = ParseGearColor(G->Color1, Signature, Grey);
			Out[1] = ParseGearColor(G->Color2, Signature, Grey);
			Out[2] = ParseGearColor(G->Color3, Signature, Grey);
			Out[3] = Signature;
		};

		// 2) 옷 — 체형별 스켈레탈 메시, Body 를 따라 움직임
		bool bSuitOn = false;
		if (Suit && !Suit->MeshPath.IsEmpty())
		{
			const FString Path = ResolveMeshPath(Suit->MeshPath, Pilot->Callsign);
			if (USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, *Path, nullptr, LOAD_NoWarn))
			{
				USkeletalMeshComponent* C = NewObject<USkeletalMeshComponent>(Character, NAME_None, RF_Transient);
				C->ComponentTags.Add(GearTag());
				C->SetSkeletalMesh(Mesh);
				C->SetupAttachment(Body);
				C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				C->RegisterComponent();
				Character->AddInstanceComponent(C);
				C->SetLeaderPoseComponent(Body);
				C->SetForcedLOD(1);
				FLinearColor Colors[4];
				ColorsOf(Suit, Colors);
				Paint(C, Colors, false);
				bSuitOn = true;
			}
			else
			{
				UE_LOG(LogFPGPilot, Warning, TEXT("옷 메시 없음: %s (Tools/metahuman/make_pilot_gear.ps1 로 생성)"), *Path);
			}
		}

		// 3) 헬멧 — head 뼈에 붙임. 맞춤값은 기준 자세 기준이라 애니메이션과 무관하게 같은 자리에 앉습니다.
		bool bHelmetOn = false;
		if (Helmet && !Helmet->MeshPath.IsEmpty())
		{
			if (UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *Helmet->MeshPath, nullptr, LOAD_NoWarn))
			{
				const USkeletalMesh* BodyMesh = Body->GetSkeletalMeshAsset();
				const FTransform HelmetCS = HelmetComponentTransform(Pilot, BodyMesh);
				const FTransform HeadCS = RefPoseComponentSpace(BodyMesh, HeadBone);
				UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(Character, NAME_None, RF_Transient);
				C->ComponentTags.Add(GearTag());
				C->SetStaticMesh(Mesh);
				C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				C->SetupAttachment(Body, HeadBone);
				C->SetRelativeTransform(HelmetCS.GetRelativeTransform(HeadCS));
				C->RegisterComponent();
				Character->AddInstanceComponent(C);
				FLinearColor Colors[4];
				ColorsOf(Helmet, Colors);
				Paint(C, Colors, true);
				bHelmetOn = true;
			}
			else
			{
				UE_LOG(LogFPGPilot, Warning, TEXT("헬멧 메시 없음: %s"), *Helmet->MeshPath);
			}
		}

		// 4) 메타휴먼 기본 옷·머리카락 표시
		const bool bHideOutfit = bSuitOn && Suit->HideOutfit;
		const bool bHideHair = bHelmetOn && Helmet->HideHair;

		// 비행복은 목 아래 전신(장갑·부츠 포함)을 덮습니다. 빌드된 메타휴먼 몸은 기본 옷 밑이 잘려 있어
		// 잘린 가장자리가 옷 밖으로 비치므로, 옷을 입으면 몸 피부는 그리지 않습니다.
		// 몸은 리더 포즈(옷·얼굴이 따라감)라 숨겨도 뼈는 계속 갱신해야 합니다.
		Body->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
		Body->SetVisibility(!bSuitOn, /*bPropagateToChildren=*/false);
		TArray<USceneComponent*> Scene;
		Character->GetComponents(Scene);
		for (USceneComponent* C : Scene)
		{
			if (C->ComponentHasTag(GearTag()) || C == Body || C == Face) { continue; }
			const FString N = C->GetName();
			if (Cast<USkeletalMeshComponent>(C)) { C->SetVisibility(!bHideOutfit); }
			else if (N.Contains(TEXT("Hair")) || N.Contains(TEXT("Fuzz"))) { C->SetVisibility(!bHideHair); }
		}
	}
}
