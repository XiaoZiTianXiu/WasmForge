// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "StructUtils/InstancedStruct.h"
#include "Templates/SharedPointer.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNode.h"
#include "UObject/ObjectPtr.h"

#define UE_API UAFANIMNODE_API

class FReferenceCollector;
class UUAFAnimNodeDescAsset;

namespace UE::UAF
{
	// Plays the tree held by a UUAFAnimNodeDescAsset, made by the anim node factory for that asset
	class FUAFAnimNodeDescAssetNode : public FUAFModifierAnimNode
	{
	public:
		UE_API FUAFAnimNodeDescAssetNode(FUAFAnimGraphUpdateContext& Context, const UUAFAnimNodeDescAsset* InAsset);

		UE_API static void AddReferencedObjects(FUAFAnimNode* This, FReferenceCollector& Collector);

#if UAF_TRACE_ENABLED
		UE_API virtual FString GetDebugName() const override;
#endif

	private:
		TObjectPtr<const UUAFAnimNodeDescAsset> Asset;

		// Shared with the asset, so the tree beneath keeps its description even if the asset is destroyed
		TSharedPtr<const TInstancedStruct<FUAFAnimNodeDesc>> NodeDesc;
	};
}

#undef UE_API
