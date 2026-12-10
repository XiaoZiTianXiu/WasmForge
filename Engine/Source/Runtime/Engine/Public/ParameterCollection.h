// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*=============================================================================
	ParameterCollection.h: 
=============================================================================*/

#pragma once

#include "CoreMinimal.h"
#include "Misc/Guid.h"
#include "RHI.h"

class FSceneInterface;

/** 
 * Maximum number of parameter collections referenced by a material.  
 * Limited to a fairly low count for now, can be raised later.  
 * D3D11 allows 15 constant buffers per shader, but many are used by code, and there's state setting overhead to setup each one per material being drawn.
 */
static const uint32 MaxNumParameterCollectionsPerMaterial = 2;

/** 
 * Rendering thread mirror of UMaterialParameterCollectionInstance. 
 * Stores data needed to render a material that references a UMaterialParameterCollection.
 */
class FMaterialParameterCollectionInstanceResource
{
public:
	
	/**
	 * Update the contents of this collection's uniform buffer, called from the game thread.  Scene selects
	 * which per-world buffer store owns the buffer, or the global default store when null.
	 */
	void GameThread_UpdateContents(FSceneInterface* Scene, const FGuid& InId, const TArray<FVector4f>& Data, const FName& InOwnerName, bool bCreating);

	UE_DEPRECATED(5.9, "Use version of function that provides an FSceneInterface.")
	void GameThread_UpdateContents(const FGuid& InId, const TArray<FVector4f>& Data, const FName& InOwnerName, bool bCreating);

	/** Destroy, called from the game thread. */
	void GameThread_Destroy();

	FGuid GetId() const 
	{ 
		return Id; 
	}

	FName GetOwnerName() const
	{
		return OwnerName;
	}

	UE_DEPRECATED(5.9, "Class no longer owns its uniform buffer -- they are managed globally and internally by the Scene.  Returns null.")
	FRHIUniformBuffer* GetUniformBuffer() const
	{
		return nullptr;
	}

	FMaterialParameterCollectionInstanceResource();

private:
	~FMaterialParameterCollectionInstanceResource();

	/** Unique identifier for the UMaterialParameterCollection that material shaders were compiled with. */
	FGuid Id;

	FName OwnerName;

	/**
	 * StateId this resource holds a reference to in the global default store, to support reference count updates
	 * when Id changes.  Invalid and ignored for instances stored in a scene.
	 */
	FGuid AttachedSharedId;
	
	void UpdateContents(FSceneInterface* Scene, const FGuid& InId, const TArray<FVector4f>& Data, const FName& InOwnerName, bool bCreating);
};

