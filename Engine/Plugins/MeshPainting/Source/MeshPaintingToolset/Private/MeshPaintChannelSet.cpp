// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MeshPaintChannelSet.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MeshPaintChannelSet)

FMeshPaintChannelDesc const* UMeshPaintChannelSet::GetChannelDesc(FName InChannelName) const
{
	for (FMeshPaintChannelDesc const& Channel : Channels)
	{
		if (InChannelName == Channel.ChannelName)
		{
			return &Channel;
		}
	}

	return nullptr;
}
