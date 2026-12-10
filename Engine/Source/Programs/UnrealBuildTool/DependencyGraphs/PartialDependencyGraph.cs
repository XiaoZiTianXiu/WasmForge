// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Collections.Concurrent;
using System.Collections.Generic;

namespace UnrealBuildTool.DependencyGraphs;

internal class PartialDependencyGraph<TObject, TNode>
	where TObject : notnull
	where TNode : notnull, DependencyGraphNode
{
	/// <summary>
	/// 
	/// </summary>
	/// <param name="makeNode">A thread-safe function to make a dependency graph node from an object.</param>
	/// <param name="getDirectDependencies">A thread-safe function to get the direct dependencies of an object.</param>
	public PartialDependencyGraph(Func<TObject, TNode> makeNode, Func<TObject, IEnumerable<TObject>> getDirectDependencies)
	{
		MakeNode = makeNode;
		GetDirectDependencies = getDirectDependencies;
	}

	public ConcurrentDictionary<TObject, bool> Visited { get; } = [];
	public ConcurrentDictionary<TObject, TNode> ObjectToNode { get; } = [];
	public ConcurrentDictionary<TNode, TObject> NodeToObject { get; } = [];
	public Func<TObject, TNode> MakeNode { get; }
	public Func<TObject, IEnumerable<TObject>> GetDirectDependencies { get; }
}
