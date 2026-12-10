// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MeshPartitionTransformerPipeline.h"

#ifdef WITH_EDITOR
#include "MeshPartitionDependencyInterface.h"
#endif // WITH_EDITOR

namespace UE::MeshPartition
{

#if WITH_EDITOR

void UTransformerPipeline::GatherDependencies(MeshPartition::IDependencyInterface& InDependencies) const
{
	for (const TInstancedStruct<UE::MeshPartition::FTransformer>& Transformer : Transformers)
	{
		if (!Transformer.IsValid())
		{
			continue;
		}

		Transformer.Get().GatherDependencies(InDependencies);
	}
}

#endif // WITH_EDITOR

} // namespace UE::MeshPartition
