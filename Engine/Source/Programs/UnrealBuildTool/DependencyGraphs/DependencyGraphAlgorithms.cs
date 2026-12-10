// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Collections.Concurrent;
using System.Collections.Generic;
using System.Collections.Immutable;
using System.Linq;
using System.Threading.Tasks;
using Microsoft.Extensions.Logging;

namespace UnrealBuildTool.DependencyGraphs;

internal class DependencyGraphAlgorithms
{
	public static async ValueTask FillDirectInwardRefsAsync<TObject, TNode>(
			TObject currentObject,
			DependencyGraphNode inwardRef,
			PartialDependencyGraph<TObject, TNode> partialDependencyGraph,
			ILogger logger)
			where TObject : notnull
			where TNode : notnull, DependencyGraphNode
	{
		TNode info = partialDependencyGraph.ObjectToNode.GetOrAdd(currentObject, key => partialDependencyGraph.MakeNode(key));
		_ = partialDependencyGraph.NodeToObject.TryAdd(info, currentObject);

		lock (info)
		{
			info.DirectInwardRefs.Add(inwardRef);
		}

		if (!partialDependencyGraph.Visited.TryAdd(currentObject, true))
		{
			return;
		}

		await Parallel.ForEachAsync(partialDependencyGraph.GetDirectDependencies(currentObject), async (depObject, cancellationToken) =>
		{
			await FillDirectInwardRefsAsync(depObject, info, partialDependencyGraph, logger);
		});
	}

	public static async Task<DependencyGraph<TObject, TNode>> FinalizePartialDependencyGraphAsync<TObject, TNode>(
		PartialDependencyGraph<TObject, TNode> partialDependencyGraph
	)
		where TObject : notnull
		where TNode : notnull, DependencyGraphNode
	{
		ImmutableArray<TNode> nodes = [.. partialDependencyGraph.NodeToObject.Keys.OrderBy(static x => x.Name)];
		FillShortestPaths(nodes);
		await PruneInwardRefsAsync(nodes);
		await FillInwardRecursiveRefsAsync(nodes);
		FillOutwardRefs(nodes);
		await FillUniqueRefsAsync(nodes, static info => info.RecursiveInwardRefs, static info => info.UniqueInwardRefs);
		await FillUniqueRefsAsync(nodes, static info => info.RecursiveOutwardRefs, static info => info.UniqueOutwardRefs);

		return new(nodes, partialDependencyGraph.ObjectToNode.ToImmutableDictionary(), partialDependencyGraph.NodeToObject.ToImmutableDictionary());
	}

	private static void FillShortestPaths<TNode>(ImmutableArray<TNode> nodes)
			where TNode : DependencyGraphNode
	{
		foreach (DependencyGraphNode info in nodes)
		{
			_ = GetShortestPath(info, []);
		}
	}

	private static ReferenceChain GetShortestPath(DependencyGraphNode info, ImmutableList<DependencyGraphNode> visited)
	{
		if (info.Chain.Length != 0)
		{
			return info.Chain;
		}

		if (info.DirectInwardRefs.Count == 0)
		{
			info.Chain = [info];
			return info.Chain;
		}

		// Prevent infinite recursion for circular deps.
		if (visited.Contains(info))
		{
			return s_arbitrarilyLongArray;
		}

		IEnumerable<ReferenceChain> shortestPathsPerDirectRef =
			[.. info.DirectInwardRefs.Select(x => GetShortestPath(x, visited.Add(info)))];

		ReferenceChain shortestPath = s_arbitrarilyLongArray;
		foreach (ReferenceChain shortestPathForDirectRef in shortestPathsPerDirectRef)
		{
			if (ReferenceChainComparer.Compare(shortestPathForDirectRef, shortestPath) < 0)
			{
				shortestPath = shortestPathForDirectRef;
			}
		}

		info.Chain = shortestPath.Add(info);
		return info.Chain;
	}
	private static Task PruneInwardRefsAsync<TInfo>(ImmutableArray<TInfo> infos)
			where TInfo : DependencyGraphNode
	{
		return Parallel.ForEachAsync(infos, static (info, cancellationToken) =>
		{
			info.DirectInwardRefs.RemoveWhere(dep => dep is not TInfo);
			return ValueTask.CompletedTask;
		});
	}

	private static Task FillInwardRecursiveRefsAsync<TInfo>(ImmutableArray<TInfo> infos)
		where TInfo : DependencyGraphNode
	{
		return Parallel.ForEachAsync(infos, static (info, cancellationToken) =>
		{
			Queue<DependencyGraphNode> queue = new();
			HashSet<DependencyGraphNode> visited = [];

			queue.Enqueue(info);
			visited.Add(info);
			while (queue.Count > 0)
			{
				DependencyGraphNode current = queue.Dequeue();
				foreach (DependencyGraphNode inwardRef in current.DirectInwardRefs)
				{
					if (visited.Add(inwardRef))
					{
						info.RecursiveInwardRefs.Add(inwardRef);
						queue.Enqueue(inwardRef);
					}
				}
			}

			return ValueTask.CompletedTask;
		});
	}

	private static void FillOutwardRefs<TInfo>(ImmutableArray<TInfo> infos)
		where TInfo : DependencyGraphNode
	{
		foreach (DependencyGraphNode a in infos)
		{
			foreach (DependencyGraphNode b in a.RecursiveInwardRefs)
			{
				b.RecursiveOutwardRefs.Add(a);
			}
			foreach (DependencyGraphNode b in a.DirectInwardRefs)
			{
				b.DirectOutwardRefs.Add(a);
			}
		}
	}

	private static async Task FillUniqueRefsAsync<TInfo>(
		ImmutableArray<TInfo> infos,
		Func<DependencyGraphNode, HashSet<DependencyGraphNode>> recursiveAccessor,
		Func<DependencyGraphNode, HashSet<DependencyGraphNode>> uniqueAccessor)
		where TInfo : DependencyGraphNode
	{
		ConcurrentDictionary<DependencyGraphNode, int> referenceCounts = [];
		await Parallel.ForEachAsync(infos, (info, cancellationToken) =>
		{
			HashSet<DependencyGraphNode> recursiveRefs = recursiveAccessor(info);
			foreach (DependencyGraphNode inRef in recursiveRefs)
			{
				referenceCounts.AddOrUpdate(inRef, 1, (_, current) => current + 1);
			}

			return ValueTask.CompletedTask;
		});

		await Parallel.ForEachAsync(infos, (info, cancellationToken) =>
		{
			HashSet<DependencyGraphNode> recursiveRefs = recursiveAccessor(info);
			HashSet<DependencyGraphNode> uniqueRefs = uniqueAccessor(info);
			foreach (DependencyGraphNode inRef in recursiveRefs)
			{
				if (referenceCounts[inRef] == 1)
				{
					uniqueRefs.Add(inRef);
				}
			}

			return ValueTask.CompletedTask;
		});
	}

	private static readonly ReferenceChain s_arbitrarilyLongArray = [.. Enumerable.Repeat<TextDependencyGraphNode>(new(""), 10000)];
}
