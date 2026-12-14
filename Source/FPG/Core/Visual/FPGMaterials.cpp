#include "Core/Visual/FPGMaterials.h"

#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"

namespace
{
	const TCHAR* LibraryPath(FPGMaterials::EKind Kind)
	{
		switch (Kind)
		{
		case FPGMaterials::EKind::Surface:  return TEXT("/Game/FPG/Materials/M_FPG_Surface.M_FPG_Surface");
		case FPGMaterials::EKind::Glow:     return TEXT("/Game/FPG/Materials/M_FPG_Glow.M_FPG_Glow");
		case FPGMaterials::EKind::Glass:    return TEXT("/Game/FPG/Materials/M_FPG_Glass.M_FPG_Glass");
		case FPGMaterials::EKind::Water:    return TEXT("/Game/FPG/Materials/M_FPG_Water.M_FPG_Water");
		case FPGMaterials::EKind::Ground:   return TEXT("/Game/FPG/Materials/M_FPG_Ground.M_FPG_Ground");
		case FPGMaterials::EKind::Building: return TEXT("/Game/FPG/Materials/M_FPG_Building.M_FPG_Building");
		case FPGMaterials::EKind::Aircraft: return TEXT("/Game/FPG/Materials/M_FPG_Aircraft.M_FPG_Aircraft");
		case FPGMaterials::EKind::Terrain:  return TEXT("/Game/FPG/Materials/M_FPG_Terrain.M_FPG_Terrain");
		case FPGMaterials::EKind::Facade:   return TEXT("/Game/FPG/Materials/M_FPG_Facade.M_FPG_Facade");
		case FPGMaterials::EKind::Foliage:  return TEXT("/Game/FPG/Materials/M_FPG_Foliage.M_FPG_Foliage");
		case FPGMaterials::EKind::Window:   return TEXT("/Game/FPG/Materials/M_FPG_Window.M_FPG_Window");
		case FPGMaterials::EKind::AircraftTex: return TEXT("/Game/FPG/Materials/M_FPG_AircraftTex.M_FPG_AircraftTex");
		case FPGMaterials::EKind::Flame:    return TEXT("/Game/FPG/Materials/M_FPG_Flame.M_FPG_Flame");
		case FPGMaterials::EKind::Fireball: return TEXT("/Game/FPG/Materials/M_FPG_Fireball.M_FPG_Fireball");
		case FPGMaterials::EKind::Smoke:    return TEXT("/Game/FPG/Materials/M_FPG_Smoke.M_FPG_Smoke");
		}
		return nullptr;
	}

	const TCHAR* FallbackPath(FPGMaterials::EKind Kind)
	{
		switch (Kind)
		{
		case FPGMaterials::EKind::Glow:  return TEXT("/Engine/EngineMaterials/EmissiveMeshMaterial.EmissiveMeshMaterial");
		case FPGMaterials::EKind::Glass:
		case FPGMaterials::EKind::Fireball:
		case FPGMaterials::EKind::Smoke:
		case FPGMaterials::EKind::Flame: return TEXT("/Engine/EngineDebugMaterials/M_SimpleTranslucent.M_SimpleTranslucent");
		default:                         return TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial");
		}
	}

	UMaterialInterface* LoadQuiet(const TCHAR* Path)
	{
		return Path ? Cast<UMaterialInterface>(StaticLoadObject(UMaterialInterface::StaticClass(), nullptr, Path,
			nullptr, LOAD_NoWarn | LOAD_Quiet)) : nullptr;
	}
}

namespace FPGMaterials
{
	UMaterialInterface* Get(EKind Kind)
	{
		if (UMaterialInterface* M = LoadQuiet(LibraryPath(Kind))) { return M; }
		if (Kind == EKind::AircraftTex) { return nullptr; }   // 없으면 부르는 쪽이 단색 기체 재질로 (D-38)
		if (Kind == EKind::Aircraft || Kind == EKind::Facade || Kind == EKind::Window || Kind == EKind::Foliage) { return Get(EKind::Surface); }   // 재질 재생성 전이면 기본 도장
		return LoadQuiet(FallbackPath(Kind));
	}

	bool HasLibrary()
	{
		return LoadQuiet(LibraryPath(EKind::Surface)) != nullptr;
	}

	UMaterialInstanceDynamic* Make(UObject* Outer, EKind Kind, const FLinearColor& Color)
	{
		UMaterialInterface* Base = Get(Kind);
		if (!Base) { return nullptr; }
		UMaterialInstanceDynamic* Mid = UMaterialInstanceDynamic::Create(Base, Outer);
		Mid->SetVectorParameterValue(TEXT("Color"), Color);
		return Mid;
	}

	UMaterialInstanceDynamic* MakeSurface(UObject* Outer, const FLinearColor& Color, const FPaint& Paint, EKind Kind)
	{
		UMaterialInstanceDynamic* Mid = Make(Outer, Kind, Color);
		if (!Mid) { return nullptr; }
		Mid->SetScalarParameterValue(TEXT("Metallic"), Paint.Metallic);
		Mid->SetScalarParameterValue(TEXT("Roughness"), Paint.Roughness);
		Mid->SetScalarParameterValue(TEXT("Specular"), Paint.Specular);
		Mid->SetVectorParameterValue(TEXT("Emissive"), Paint.Emissive);
		Mid->SetVectorParameterValue(TEXT("RimColor"), Paint.Rim);
		Mid->SetScalarParameterValue(TEXT("RimPower"), Paint.RimPower);
		return Mid;
	}
}
