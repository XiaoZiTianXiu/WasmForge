// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Collections.Generic;

namespace UnrealBuildTool.DependencyGraphs;

/// <summary>
/// A node in a dependency graph. Can be used with the algorithms in the DependencyGraphAlgorithms class.
/// </summary>
public abstract class DependencyGraphNode
{
	/// <summary>
	/// The shortest chain of references from any root node to this node.
	/// </summary>
	public ReferenceChain Chain { get; set; } = [];
	/// <summary>
	/// The nodes that reference this node as a direct dependency.
	/// </summary>
	public HashSet<DependencyGraphNode> DirectInwardRefs { get; } = [];
	/// <summary>
	/// All nodes that have this node as a transitive or direct dependency.
	/// </summary>
	public HashSet<DependencyGraphNode> RecursiveInwardRefs { get; } = [];
	/// <summary>
	/// For A to be a unique inward ref of B, nothing else must have an inward ref to A.
	/// Notably, unlike recursive and direct references, unique references are not symmetric.
	/// </summary>
	public HashSet<DependencyGraphNode> UniqueInwardRefs { get; } = [];
	/// <summary>
	/// The nodes that this node references as direct dependencies.
	/// </summary>
	public HashSet<DependencyGraphNode> DirectOutwardRefs { get; } = [];
	/// <summary>
	/// All nodes that are a transitive or direct dependency of this node.
	/// </summary>
	public HashSet<DependencyGraphNode> RecursiveOutwardRefs { get; } = [];
	/// <summary>
	/// For B to be a unique outward ref of A, nothing else must have an outward ref to B.
	/// Notably, unlike recursive and direct references, unique references are not symmetric.
	/// </summary>
	public HashSet<DependencyGraphNode> UniqueOutwardRefs { get; } = [];

	/// <summary>
	/// The name of this node. Used for ensuring consistent reference chains for identical dependency graphs.
	/// </summary>
	public abstract string Name { get; }
}
