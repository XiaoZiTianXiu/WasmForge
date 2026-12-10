// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Graph/VirtualValueBundle_InlineGraph.h"

namespace UE::UAF
{

const FTraitPtr* FVirtualValueBundle_InlineGraph::GetInlineGraph() const
{
	return &TraitPtr;
}

}
