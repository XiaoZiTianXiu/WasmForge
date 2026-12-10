// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Interface.h"

#include "SkeletalMeshHalfEdgeBufferAccessor.generated.h"

namespace SkeletalMeshHalfEdgeBufferAccessor
{
	// Asset implementing this interface should add this tag to the asset tags
	// if half edge buffer is required
	ENGINE_API	FName GetHalfEdgeRequirementAssetTagName();
	bool IsHalfEdgeRequired(TSoftObjectPtr<UObject> InAssetSoftPtr);	
}

UINTERFACE()
class USkeletalMeshHalfEdgeBufferAccessor : public UInterface
{
	GENERATED_BODY()
};

class ISkeletalMeshHalfEdgeBufferAccessor
{
	GENERATED_BODY()

public:
	
	virtual bool IsSkeletalMeshHalfEdgeBufferRequired() const = 0;
};


