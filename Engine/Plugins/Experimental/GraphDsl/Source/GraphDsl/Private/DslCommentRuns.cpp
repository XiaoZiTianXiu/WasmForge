// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GraphDsl/DslCommentRuns.h"

namespace UE::GraphDsl::CommentRuns
{
	void PartitionRuns(TArrayView<const FDslForm* const> Items,
		TFunctionRef<bool(const FDslForm&)> JoinsRun,
		TArray<FDslCommentRun>& OutRuns, TArray<int32>& OutRunOf)
	{
		OutRuns.Reset();
		OutRunOf.Reset();
		OutRunOf.Reserve(Items.Num());
		TArray<int32> OpenStack; // open run indices, outermost..innermost
		for (int32 Index = 0; Index < Items.Num(); ++Index)
		{
			const FDslForm& Form = *Items[Index];
			if (!Form.LeadingCommentLines.IsEmpty())
			{
				for (FDslCommentHeader& Header : MakeCommentHeaders(Form.LeadingCommentLines, Form.Line))
				{
					/** A depth-N header closes every open run of depth >= N and nests under
					 * the innermost survivor (the ";;" semantics: its run extends to the
					 * next header of depth <= N at the same form level). */
					while (!OpenStack.IsEmpty() && OutRuns[OpenStack.Last()].Header.Depth >= Header.Depth)
					{
						OpenStack.Pop();
					}
					FDslCommentRun Run;
					Run.Header = MoveTemp(Header);
					Run.Parent = OpenStack.IsEmpty() ? INDEX_NONE : OpenStack.Last();
					OpenStack.Push(OutRuns.Add(MoveTemp(Run)));
				}
			}
			if (!OpenStack.IsEmpty() && JoinsRun(Form))
			{
				OutRuns[OpenStack.Last()].Members.Add(Index);
				OutRunOf.Add(OpenStack.Last());
			}
			else
			{
				OutRunOf.Add(INDEX_NONE);
			}
		}
	}
}
