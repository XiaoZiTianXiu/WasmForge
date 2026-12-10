// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "FastGeoMeshComponent.h"

const FFastGeoElementType FFastGeoMeshComponent::Type(&FFastGeoPrimitiveComponent::Type);

FFastGeoMeshComponent::FFastGeoMeshComponent(int32 InComponentIndex, FFastGeoElementType InType)
	: Super(InComponentIndex, InType)
{
}	

void FFastGeoMeshComponent::Serialize(FArchive& Ar)
{
	Super::Serialize(Ar);

	// Serialize persistent data from FFastGeoMeshComponent
	Ar << OverrideMaterials;
}

#if WITH_EDITOR
void FFastGeoMeshComponent::InitializeFromComponent(UActorComponent* Component)
{
	Super::InitializeFromComponent(Component);

	UMeshComponent* MeshComponent = CastChecked<UMeshComponent>(Component);
	OverrideMaterials = MeshComponent->OverrideMaterials;
}
#endif

void FFastGeoMeshComponent::GetMaterialSlotsOverlayMaterial(TArray<TObjectPtr<UMaterialInterface>>& OutMaterialSlotOverlayMaterials) const
{
	FMeshComponentHelper::GetMaterialSlotsOverlayMaterial(*this, OutMaterialSlotOverlayMaterials);
}

FMaterialRelevance FFastGeoMeshComponent::GetMaterialRelevance(EShaderPlatform InShaderPlatform) const
{
	return FMeshComponentHelper::GetMaterialRelevance(*this, InShaderPlatform);
}
