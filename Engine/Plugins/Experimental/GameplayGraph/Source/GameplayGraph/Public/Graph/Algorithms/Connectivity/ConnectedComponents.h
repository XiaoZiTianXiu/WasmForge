// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Containers/Array.h"
#include "Containers/Set.h"
#include "Graph/GraphHandle.h"

namespace Graph::Algorithms
{
	/**
	 * Given a set of nodes, returns an array of connected components.
	 * Note that any nodes that may be otherwise connected to the input nodes will be ignored
	 * for the output if they are not in the input set.
	 */
	TArray<TSet<FGraphVertexHandle>> FindConnectedComponents(const TSet<FGraphVertexHandle>& StartingSet);

}