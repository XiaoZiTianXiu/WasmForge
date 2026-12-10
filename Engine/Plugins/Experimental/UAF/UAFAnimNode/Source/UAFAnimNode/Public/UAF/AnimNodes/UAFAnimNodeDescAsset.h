// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "StructUtils/InstancedStruct.h"
#include "Templates/SharedPointer.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UObject/Object.h"

#include "UAFAnimNodeDescAsset.generated.h"

#define UE_API UAFANIMNODE_API

/**
 * Lets a description tree built in code play through anything that plays an asset, such as the Override Asset Slot
 * or the Asset Player.
 *
 * The tree is held by shared pointer and never saved. Its owner may only change values in it while no graph using
 * the asset is updating, and never its shape: a different tree needs a new asset, because nodes built from this one
 * reference its tree for as long as they run. Objects the tree references are kept alive by the asset.
 */
UCLASS(MinimalAPI, Transient)
class UUAFAnimNodeDescAsset : public UObject
{
	GENERATED_BODY()

public:
	// Makes an asset that plays the given tree. Game thread only, since the asset is a new UObject.
	[[nodiscard]] static UE_API UUAFAnimNodeDescAsset* Create(TSharedPtr<const TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>> InNodeDesc);

	// Reports the objects the tree references, which reflection cannot reach through the shared pointer
	static UE_API void AddReferencedObjects(UObject* InThis, FReferenceCollector& Collector);

	// The tree nodes are built from. Null for an asset that plays nothing.
	const TSharedPtr<const TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>>& GetNodeDesc() const
	{
		return NodeDesc;
	}

private:
	TSharedPtr<const TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>> NodeDesc;
};

#undef UE_API
