// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Graph/GraphHandle.h"

namespace Graph::Algorithms
{
	/** Returns whether we've found what we've wanted to find (i.e. returning true will end the search). */
	using FSearchCallback = TFunction<bool(const FGraphVertexHandle&)>;

	FGraphVertexHandle BFS(const FGraphVertexHandle& Start, FSearchCallback Callback);
	FGraphVertexHandle DFS(const FGraphVertexHandle& Start, FSearchCallback Callback);
}