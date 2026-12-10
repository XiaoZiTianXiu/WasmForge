// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "MuCO/CustomizableObjectInstance.h"
#include "UObject/StrongObjectPtr.h"
#include "Templates/SharedPointer.h"

// Forward declarations
class USkeletalMeshComponent;
class UStreamableRenderAsset;

/**
 * Helping class that handles the async update of the provided instance. It will also wait for the mips of it so they get streamed.
 */
class FCustomizableObjectInstanceUpdateUtility : public TSharedFromThis<FCustomizableObjectInstanceUpdateUtility>
{
public:
	
	/**
	 * Updates the provided customizable object instance.
	 * @param InInstance Instance to be compiled
	 * @return True if the update was successful and false otherwise
	 */
	bool UpdateInstance(UCustomizableObjectInstance& InInstance);
	

private:
	
	/**
	 * Callback executed when the instance being updated finishes it's mesh update.
	 * @param Result The result of the updating operation
	 */
	void OnInstanceUpdateResult(const FUpdateContext& Result);

	/**
	 * Releases the forced mip residency of the render assets of the instance, and empties AssetsForcedResident.
	 * You can call this function when no asset has forced residency.
	 */
	void ReleaseForcedResidency();

	/** The instance that is currently being handled by this class. */
	TStrongObjectPtr<UCustomizableObjectInstance> Instance = nullptr;

	/** The components of the Instance that we are currently waiting for their mips to be streamed in */
	TArray<TStrongObjectPtr<USkeletalMeshComponent>> ComponentsBeingUpdated;

	/**
	 * The render assets that we force to be fully resident during the wait for their mips. We keep this list so that we
	 * can release the residency after the wait. If we do not release it, the residency stays for the full run.
	 */
	TArray<TStrongObjectPtr<UStreamableRenderAsset>> AssetsForcedResident;

	/** Flag used to control if we are updating and instance or not. Once it gets set to false then the update gets halted and the program continues */
	bool bIsInstanceBeingUpdated = false;

	/** False if the instance did update successfully, true if it failed */
	bool bInstanceFailedUpdate = false;
};
