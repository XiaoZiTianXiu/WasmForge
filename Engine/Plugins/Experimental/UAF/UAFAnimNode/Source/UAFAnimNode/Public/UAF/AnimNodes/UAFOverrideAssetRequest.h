// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "StructUtils/InstancedStruct.h"
#include "UAF/AnimNodeCore/UAFTransitionDesc.h"

#include "UAFOverrideAssetRequest.generated.h"

namespace UE::UAF
{
	/**
	 * FUAFOverrideAssetRequest
	 *
	 * Write this structure to a UAF variable to control an Override Asset Slot node.
	 *
	 * This is a plain data structure. C++, Blueprint, Verse and the details panel all use it in the same
	 * way: give values to the fields, then write the structure to the variable.
	 *
	 * The node starts a new override when the asset changes, or when RequestId changes. Therefore you set
	 * Asset alone for most requests. You increase RequestId only to play the same asset a second time.
	 *
	 * A structure that has no asset is a stop request, and the node then returns to its fallback pose. A new
	 * structure has no asset, and thus the node plays nothing until you give it one.
	 *
	 * The UAFAnimNode module registers this type with the RigVM registry at start up. You cannot declare a
	 * variable of this type if the module does not register it. The registry examines each member of a
	 * structure, and it refuses the UScriptStruct pointer in FInstancedStruct.
	 */
	USTRUCT(BlueprintType, MinimalAPI)
	struct FUAFOverrideAssetRequest
	{
		GENERATED_BODY()

		// The asset that the node makes an anim node from. A change to this asset starts a new override.
		//
		// Load the asset before you write the request. FUAFAnimNodeFactory must also have a factory for the
		// class of the asset. If it has no factory, the node writes a warning and returns to its fallback
		// pose. A null asset is a stop request.
		//
		// This is a hard reference on purpose. The graph updates on a worker thread and cannot load assets.
		UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Request)
		TObjectPtr<UObject> Asset = nullptr;

		// Increase this number to play the same asset again.
		//
		// You do not need this number for most requests, because a change of asset already starts a new
		// override. Use it only when the asset is the same as the asset that plays now, and you want the
		// node to start it again using the timing settings below.
		UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Request)
		int32 RequestId = 0;

		// Initial position in seconds, applied through the asset node's timeline interface.
		// Zero preserves the factory-created node's initial position (zero for sequence/composite assets).
		// Nodes without timeline initialization support ignore this value.
		// Timing settings are read only when Asset or RequestId changes, not on every update.
		UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Request, meta = (Units = "s"))
		float StartTime = 0.0f;

		// Scales playback using the existing Scale Play Rate node. One preserves the asset's playback rate.
		// Zero pauses time advancement; negative values play backwards from the initial position.
		// StartTime and PlayRate must be finite; otherwise the node treats this as an unplayable request.
		UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Request)
		float PlayRate = 1.0f;

		// The blend that starts this override. If you leave it empty, the node uses its DefaultBlendIn.
		UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Request)
		TInstancedStruct<FUAFTransitionDesc> BlendInOverride;

		// The blend that ends this override. If you leave it empty, the node uses its DefaultBlendOut.
		//
		// The node uses this blend each time that this override ends. The override can reach its last frame,
		// or a new request can stop it. The result is the same blend in both conditions.
		//
		// A stop request does not use its own BlendOutOverride, because a stop request plays no asset. To
		// select the blend that stops an override, set BlendOutOverride on the request that starts that override.
		UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Request)
		TInstancedStruct<FUAFTransitionDesc> BlendOutOverride;

		// Set this flag to blend back to the fallback pose. The blend stops at the last frame of the asset.
		// An asset that loops, and an asset that has no timeline, never blend out automatically.
		// To stop such an asset, write a new request.
		UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Request)
		bool bAutoBlendOut = true;
	};
}
