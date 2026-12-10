// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Factory/AnimNextAnimGraphBuilder.h"
#include "Graph/AnimNextAnimationGraph.h"
#include "TraitCore/TraitWriter.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimNextAnimGraphBuilder)

uint64 FAnimNextAnimGraphBuilder::GetKey() const
{
	if (CachedKey == 0)
	{
		CachedKey = RecalculateKey();
	}
	return CachedKey;
}

