// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "InterchangeTextureFactoryNode.h"

#if WITH_ENGINE
#include "Engine/VolumeTexture.h"
#endif


#include "InterchangeVolumeTextureFactoryNode.generated.h"

UCLASS(MinimalAPI, BlueprintType)
class UInterchangeVolumeTextureFactoryNode : public UInterchangeTextureFactoryNode
{
	GENERATED_BODY()

private:
	virtual UClass* GetObjectClass() const override
	{
		return UVolumeTexture::StaticClass();
	}
};
