// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Materials/MaterialExpressionExternalCodeBase.h"
#include "MaterialExpressionRuntimeVirtualTextureCustomData.generated.h"

/** 
 * Get the float4 custom material data stored on a Runtime Virtual Texture asset.
 * This only has valid data during the pass that writes to Runtime Virtual Texture Output.
 * In other passes it will return zero.
 */
UCLASS(collapsecategories, hidecategories=Object)
class UMaterialExpressionRuntimeVirtualTextureCustomData : public UMaterialExpressionExternalCodeBase
{
	GENERATED_BODY()

public:
	//~ Begin UMaterialExpression Interface
#if WITH_EDITOR
	virtual void GetCaption(TArray<FString>& OutCaptions) const override;
#endif
	//~ End UMaterialExpression Interface
};
