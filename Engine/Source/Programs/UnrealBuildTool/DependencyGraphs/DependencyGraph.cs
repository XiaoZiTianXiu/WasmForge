// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Collections.Immutable;

namespace UnrealBuildTool.DependencyGraphs;

internal record class DependencyGraph<TObject, TNode>(
	ImmutableArray<TNode> Nodes,
	ImmutableDictionary<TObject, TNode> ObjectToNode,
	ImmutableDictionary<TNode, TObject> NodeToObject
)
	where TObject : notnull
	where TNode : notnull, DependencyGraphNode;
