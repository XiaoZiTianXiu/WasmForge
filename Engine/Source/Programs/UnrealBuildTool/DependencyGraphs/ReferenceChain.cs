// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

global using ReferenceChain = System.Collections.Immutable.ImmutableArray<UnrealBuildTool.DependencyGraphs.DependencyGraphNode>;

using System;
using System.Collections.Generic;
using System.Linq;

namespace UnrealBuildTool.DependencyGraphs;

internal static class ReferenceChainExtensions
{
	extension(ReferenceChain source)
	{
		public ReferenceChain Add(string name) => source.Add(new TextDependencyGraphNode(name));

		public IEnumerable<string> AsNames() =>
			[.. source.Select(static x => x.Name).Where(static x => !String.IsNullOrWhiteSpace(x))];

		public string Format() =>
			String.Join(" -> ", source.AsNames());
	}

	extension(ReferenceChain)
	{
		public static ReferenceChain From(string name) => [new TextDependencyGraphNode(name)];
	}
}
