// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Collections.Generic;

namespace UnrealBuildTool.DependencyGraphs;

internal class ReferenceChainComparer : IComparer<ReferenceChain>
{
	public static int Compare(ReferenceChain a, ReferenceChain b)
	{
		if (a.Length != b.Length)
		{
			return a.Length.CompareTo(b.Length);
		}

		for (int i = 0; i < a.Length; ++i)
		{
			int linkComparison = a[i].Name.CompareTo(b[i].Name, StringComparison.Ordinal);
			if (linkComparison != 0)
			{
				return linkComparison;
			}
		}

		return 0;
	}

	int IComparer<ReferenceChain>.Compare(ReferenceChain a, ReferenceChain b) => Compare(a, b);

	public static ReferenceChainComparer Instance { get; } = new();
}
