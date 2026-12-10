// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "NavLogCompactPath.h"
#include "NavLogTypes.h"

namespace NavLogCompactPath
{
	bool IsAnonymousNode(const FNavLogWidgetRef& Node)
	{
		const FString& D = Node.DebugName;
		return D.Contains(TEXT(".cpp(")) || D.Contains(TEXT(".h(")) || D.Contains(TEXT(".inl("));
	}

	void BuildCompactPath(const TArray<FNavLogWidgetRef>& Full, TArray<FNavLogWidgetRef>& Out)
	{
		Out.Reset();
		const int32 N = Full.Num();
		for (int32 i = 0; i < N; ++i)
		{
			const bool bLeaf = (i == N - 1);
			if (bLeaf || !IsAnonymousNode(Full[i]))
			{
				Out.Add(Full[i]);
			}
		}
	}
}
