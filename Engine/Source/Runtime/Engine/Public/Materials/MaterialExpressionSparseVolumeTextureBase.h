// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Materials/MaterialExpression.h"
#include "UObject/ObjectMacros.h"
#include "Materials/MaterialParameters.h"

#include "MaterialExpressionSparseVolumeTextureBase.generated.h"

class USparseVolumeTexture;
struct FMaterialParameterMetadata;

UCLASS(abstract, hidecategories = Object, MinimalAPI)
class UMaterialExpressionSparseVolumeTextureBase : public UMaterialExpression
{
	GENERATED_BODY()

public:

	/** The Sparse Volume Texture to sample. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = SparseVolumeTexture)
	TObjectPtr<USparseVolumeTexture> SparseVolumeTexture;

	//~ Begin UMaterialExpression Interface
	ENGINE_API virtual UObject* GetReferencedTexture() const override;
	virtual bool CanReferenceTexture() const { return true; }
	//~ End UMaterialExpression Interface
};
