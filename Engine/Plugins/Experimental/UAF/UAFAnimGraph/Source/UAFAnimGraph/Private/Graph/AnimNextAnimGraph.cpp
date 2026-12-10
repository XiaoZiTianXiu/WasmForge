// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Graph/AnimNextAnimGraph.h"
#include "Graph/AnimNextGraphInstance.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimNextAnimGraph)

bool FAnimNextAnimGraph::IsEqualForInjectionSiteChange(const FAnimNextAnimGraph& InOther) const
{
	return Asset == InOther.Asset &&
			HostGraph == InOther.HostGraph;
}
