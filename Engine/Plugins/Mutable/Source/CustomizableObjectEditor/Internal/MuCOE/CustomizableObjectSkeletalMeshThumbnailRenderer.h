// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "ThumbnailRendering/SkeletalMeshThumbnailRenderer.h"

#include "CustomizableObjectSkeletalMeshThumbnailRenderer.generated.h"

UCLASS()
class UCustomizableObjectSkeletalMeshThumbnailRenderer : public USkeletalMeshThumbnailRenderer
{
	GENERATED_BODY()
public:

	void EvictThumbnailScene(const UObject* Object)
	{
		ThumbnailSceneCache.RemoveThumbnailScene(Object);
	}
};
