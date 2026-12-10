// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNodes/UAFLayerStackScope.h"

#include "AnimNodes/UAFLayerAnimNode.h"
#include "AnimNodes/UAFLayerStackAnimNode.h"
#include "Misc/AssertionMacros.h"

namespace UE::UAF::Layering
{
	FUAFCachedPoseKey FUAFLayerStackScope::MakeLayerInputCachedPoseKey(const int32 LayerIndex) const
	{
		if (!ensureMsgf(LayerNames.IsValidIndex(LayerIndex),
			TEXT("Invalid layer index %d for a layer stack with %d layers. No pose can be cached for it."), LayerIndex, LayerNames.Num()))
		{
			return FUAFCachedPoseKey();
		}

		// The scope lives as long as its layer stack instance, so its address keeps the keys of each instance apart
		return FUAFCachedPoseKey::Private(this, LayerIndex, LayerNames[LayerIndex]);
	}

	void FUAFLayerStackScope::BuildLayerNames(const FUAFLayerConfig& LayerConfig)
	{
		LayerNames.Reset();

		if (!LayerConfig.BaseNodeDesc.IsValid())
		{
			return;
		}

		LayerNames.Reserve(LayerConfig.LayerNodeDescs.Num() + 1);
		LayerNames.Add(LayerConfig.BaseLayerName);
		for (const TInstancedStruct<FUAFDefaultLayerNodeDesc>& LayerNodeDesc : LayerConfig.LayerNodeDescs)
		{
			LayerNames.Add(LayerNodeDesc.IsValid() ? LayerNodeDesc->LayerName : NAME_None);
		}
	}
}
