// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CONodeSkeletalMeshObjectMake.h"
#include "CustomizableObjectNodeComponent.h"
#include "MuR/System.h"

#include "CustomizableObjectNodeComponentMesh.generated.h"

class UMaterialInterface;


UCLASS()
class UCustomizableObjectNodeComponentMesh : public UCustomizableObjectNodeComponent
{
	GENERATED_BODY()

public:
	
	UCustomizableObjectNodeComponentMesh();
	
	// UObject interface
	virtual void BackwardsCompatibleFixup(int32 CustomizableObjectCustomVersion) override;
	
	/** Optional placeholder Skeletal Mesh. */
	UPROPERTY(EditAnywhere, Category = ComponentMesh)
	TObjectPtr<USkeletalMesh> ReferenceSkeletalMesh;

	UPROPERTY()
	TSoftObjectPtr<UMaterialInterface> OverlayMaterial_DEPRECATED;

	UPROPERTY()
	FMutableLODSettings LODSettings_DEPRECATED;

	UPROPERTY()
	int32 NumLODs_DEPRECATED = 1;

	UPROPERTY()
	FEdGraphPinReference SkeletalMeshPin;
	
	UPROPERTY()
	TArray<FEdGraphPinReference> LODPins_DEPRECATED;

	UPROPERTY()
	FEdGraphPinReference OverlayMaterialPin;
};
