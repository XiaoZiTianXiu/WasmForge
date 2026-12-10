// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "Materials/Material.h"

#include "PreviewMaterial.generated.h"

UCLASS(MinimalAPI)
class UPreviewMaterial : public UMaterial
{
	GENERATED_UCLASS_BODY()

	//~ Begin UMaterial Interface.
	UNREALED_API virtual FMaterialResource* AllocateResource() override;
	virtual bool IsAsset()  const override  { return false; }
	virtual uint32 GetUsageFlags() const override;
	virtual bool GetUsageByFlag(EMaterialUsage Usage) const override;
	//~ End UMaterial Interface.
};

